#!/usr/bin/env python3
import struct
import sys

ALLOWED_SYSTEM_DLLS = {
    "kernel32.dll",
    "msvcrt.dll",
    "ucrtbase.dll",
    "ntdll.dll",
    "advapi32.dll",
}


def rva_to_offset(rva, sections):
    for vaddr, vsize, raw_off, raw_size in sections:
        span = max(vsize, raw_size)
        if vaddr <= rva < vaddr + span:
            return raw_off + (rva - vaddr)
    raise ValueError(f"Unmapped RVA 0x{rva:x}")


def main():
    if len(sys.argv) != 2:
        print("Usage: check_win32_pe.py <exe-path>", file=sys.stderr)
        sys.exit(2)

    data = open(sys.argv[1], "rb").read()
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

    # PE32+: DataDirectory starts at opt_off + 112; entry 1 is Import Table (RVA, Size)
    import_rva, import_size = struct.unpack_from("<II", data, opt_off + 112 + 8)

    sec_off = opt_off + opt_hdr_size
    sections = []
    for i in range(num_sections):
        entry_off = sec_off + i * 40
        vsize, vaddr, raw_size, raw_off = struct.unpack_from("<IIII", data, entry_off + 8)
        sections.append((vaddr, vsize, raw_off, raw_size))

    dlls = []
    if import_rva != 0 and import_size != 0:
        imp_off = rva_to_offset(import_rva, sections)
        while True:
            orig_first_thunk, ts, fwd_chain, name_rva, first_thunk = struct.unpack_from("<IIIII", data, imp_off)
            if orig_first_thunk == 0 and name_rva == 0 and first_thunk == 0:
                break
            name_off = rva_to_offset(name_rva, sections)
            end = data.index(b"\x00", name_off)
            dll_name = data[name_off:end].decode("ascii", errors="replace")
            dlls.append(dll_name)
            imp_off += 20

    print(f"PE32+ x86_64 imports for {sys.argv[1]}:")
    bad = []
    for d in dlls:
        print(f"  - {d}")
        dl = d.lower()
        if dl not in ALLOWED_SYSTEM_DLLS and not dl.startswith("api-ms-win-crt-"):
            bad.append(d)

    if not dlls:
        raise ValueError("Empty PE import table (expected KERNEL32.dll / CRT)")
    if bad:
        print(f"FAIL: Non-system DLL imports found: {bad}", file=sys.stderr)
        sys.exit(1)

    print("PE import check PASSED (only standard Windows system DLLs).")


if __name__ == "__main__":
    main()
