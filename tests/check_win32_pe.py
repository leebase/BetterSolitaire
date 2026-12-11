#!/usr/bin/env python3
import argparse
import os
import struct
import sys

ALLOWED_SYSTEM_DLLS = {
    "kernel32.dll",
    "msvcrt.dll",
    "ucrtbase.dll",
    "ntdll.dll",
    "advapi32.dll",
}

ALLOWED_GUI_SYSTEM_DLLS = ALLOWED_SYSTEM_DLLS | {
    "user32.dll",
    "gdi32.dll",
    "gdiplus.dll",
    "comctl32.dll",
    "shell32.dll",
    "ole32.dll",
    "winmm.dll",
}


def rva_to_offset(rva, sections):
    for vaddr, vsize, raw_off, raw_size in sections:
        span = max(vsize, raw_size)
        if vaddr <= rva < vaddr + span:
            return raw_off + (rva - vaddr)
    raise ValueError(f"Unmapped RVA 0x{rva:x}")


def rva_to_file_section_offset(rva, sections, file_len, min_bytes=1):
    for vaddr, _vsize, raw_off, raw_size in sections:
        if raw_size == 0:
            continue
        if vaddr <= rva < vaddr + raw_size:
            rel = rva - vaddr
            off = raw_off + rel
            sec_end = min(raw_off + raw_size, file_len)
            if off + min_bytes <= sec_end:
                return off, sec_end
            raise ValueError(f"RVA 0x{rva:x} exceeds file-backed section bounds")
    raise ValueError(f"Unmapped or non-file-backed RVA 0x{rva:x}")


def read_cstr_bounded(data, off, sec_end):
    end = data.find(b"\x00", off, sec_end)
    if end < 0:
        raise ValueError(f"Unterminated string at file offset 0x{off:x}")
    return data[off:end].decode("ascii", errors="replace")


def parse_imports_bounded(data, import_rva, import_size, sections):
    dlls = []
    if import_rva == 0 or import_size == 0:
        return dlls
    imp_off, sec_end = rva_to_file_section_offset(import_rva, sections, len(data), min_bytes=20)
    limit = min(sec_end, imp_off + import_size)
    while imp_off + 20 <= limit:
        orig_first_thunk, _ts, _fwd_chain, name_rva, first_thunk = struct.unpack_from("<IIIII", data, imp_off)
        if orig_first_thunk == 0 and name_rva == 0 and first_thunk == 0:
            break
        name_off, name_sec_end = rva_to_file_section_offset(name_rva, sections, len(data), min_bytes=1)
        dlls.append(read_cstr_bounded(data, name_off, name_sec_end))
        imp_off += 20
    return dlls


def parse_delay_imports_bounded(data, delay_rva, delay_size, sections):
    dlls = []
    if delay_rva == 0 or delay_size == 0:
        return dlls
    off, sec_end = rva_to_file_section_offset(delay_rva, sections, len(data), min_bytes=32)
    limit = min(sec_end, off + delay_size)
    while off + 32 <= limit:
        attrs, sz_name, hmod, iat, int_rva, bound_iat, unload_iat, ts = struct.unpack_from("<IIIIIIII", data, off)
        if attrs == 0 and sz_name == 0 and hmod == 0 and iat == 0 and int_rva == 0 and bound_iat == 0 and unload_iat == 0 and ts == 0:
            break
        if sz_name != 0:
            name_off, name_sec_end = rva_to_file_section_offset(sz_name, sections, len(data), min_bytes=1)
            dlls.append(read_cstr_bounded(data, name_off, name_sec_end))
        else:
            dlls.append("<unnamed-delay-load>")
        off += 32
    return dlls


def scan_leaked_paths(data, checkout_dir):
    needles = [
        "/Users/",
        "C:\\Users\\",
        "worktrees/bettersolitaire",
        "projects/bettersolitaire",
    ]
    if checkout_dir:
        abs_dir = os.path.abspath(checkout_dir)
        needles.append(abs_dir)
        needles.append(abs_dir.replace("/", "\\"))

    leaks = []
    seen = set()
    for n in needles:
        if not n or n in seen:
            continue
        seen.add(n)
        b_ascii = n.encode("utf-8", errors="ignore")
        b_utf16 = n.encode("utf-16le", errors="ignore")
        if b_ascii and b_ascii in data:
            leaks.append(f"ASCII:{n}")
        if b_utf16 and b_utf16 in data:
            leaks.append(f"UTF-16LE:{n}")
    return leaks


def main():
    ap = argparse.ArgumentParser(description="Verify x86_64 PE32+ executable headers and imports.")
    ap.add_argument("exe_path", help="Path to PE32+ .exe")
    ap.add_argument("--gui", action="store_true", help="Enable strict Win32 GUI subsystem, delay-load, and path leak checks")
    ap.add_argument("--checkout-dir", default=".", help="Checkout path to verify is absent from binary")
    args = ap.parse_args()

    with open(args.exe_path, "rb") as f:
        data = f.read()
    if data[:2] != b"MZ":
        raise ValueError("Not a PE/MZ executable")

    pe_off = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe_off : pe_off + 4] != b"PE\x00\x00":
        raise ValueError("Missing PE signature")

    coff_off = pe_off + 4
    machine, num_sections, _, _, _, opt_hdr_size, _ = struct.unpack_from("<HHIIIHH", data, coff_off)
    if machine != 0x8664:
        raise ValueError(f"Unexpected COFF machine 0x{machine:x} (expected x86_64 0x8664)")

    opt_off = coff_off + 20
    magic = struct.unpack_from("<H", data, opt_off)[0]
    if magic != 0x20B:
        raise ValueError(f"Unexpected PE optional header magic 0x{magic:x} (expected PE32+ 0x20B)")

    subsystem = struct.unpack_from("<H", data, opt_off + 68)[0]
    num_rvas = struct.unpack_from("<I", data, opt_off + 108)[0]

    # PE32+: DataDirectory starts at opt_off + 112; entry 1 is Import Table, entry 13 is Delay Import Descriptor
    import_rva, import_size = struct.unpack_from("<II", data, opt_off + 112 + 8) if num_rvas > 1 else (0, 0)
    delay_rva, delay_size = struct.unpack_from("<II", data, opt_off + 112 + 13 * 8) if num_rvas > 13 else (0, 0)

    sec_off = opt_off + opt_hdr_size
    sections = []
    for i in range(num_sections):
        entry_off = sec_off + i * 40
        vsize, vaddr, raw_size, raw_off = struct.unpack_from("<IIII", data, entry_off + 8)
        sections.append((vaddr, vsize, raw_off, raw_size))

    if args.gui:
        if subsystem != 2:
            print(f"FAIL: Expected GUI subsystem (2), got {subsystem}", file=sys.stderr)
            sys.exit(1)
        dlls = parse_imports_bounded(data, import_rva, import_size, sections)
        delay_dlls = parse_delay_imports_bounded(data, delay_rva, delay_size, sections)
        allowlist = ALLOWED_GUI_SYSTEM_DLLS
    else:
        dlls = []
        if import_rva != 0 and import_size != 0:
            imp_off = rva_to_offset(import_rva, sections)
            while True:
                orig_first_thunk, _ts, _fwd_chain, name_rva, first_thunk = struct.unpack_from("<IIIII", data, imp_off)
                if orig_first_thunk == 0 and name_rva == 0 and first_thunk == 0:
                    break
                name_off = rva_to_offset(name_rva, sections)
                end = data.index(b"\x00", name_off)
                dlls.append(data[name_off:end].decode("ascii", errors="replace"))
                imp_off += 20
        delay_dlls = []
        allowlist = ALLOWED_SYSTEM_DLLS

    print(f"PE32+ x86_64 imports for {args.exe_path} (Subsystem={subsystem}):")
    bad = []
    for d in dlls:
        print(f"  - {d}")
        dl = d.lower()
        if dl not in allowlist and not dl.startswith("api-ms-win-crt-"):
            bad.append(d)

    if not dlls:
        raise ValueError("Empty PE import table (expected KERNEL32.dll / CRT)")
    if bad:
        print(f"FAIL: Non-system DLL imports found: {bad}", file=sys.stderr)
        sys.exit(1)

    if args.gui:
        if delay_dlls:
            print(f"FAIL: Unexpected delay-load imports found: {delay_dlls}", file=sys.stderr)
            sys.exit(1)
        leaks = scan_leaked_paths(data, args.checkout_dir)
        if leaks:
            print(f"FAIL: Leaked host/checkout paths in binary: {leaks}", file=sys.stderr)
            sys.exit(1)
        print("PE GUI check PASSED (Subsystem=2, system DLLs only, 0 delay-load, 0 leaked host paths).")
    else:
        print("PE import check PASSED (only standard Windows system DLLs).")


if __name__ == "__main__":
    main()
