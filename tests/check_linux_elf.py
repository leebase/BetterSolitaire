#!/usr/bin/env python3
"""Strict ELF64 x86-64 binary & glibc 2.31 ABI auditor for BetterSolitaire."""
from __future__ import annotations

import argparse
import os
import re
import struct
import sys

ALLOWED_DT_NEEDED = {
    "libc.so.6",
    "libm.so.6",
    "libdl.so.2",
    "libpthread.so.0",
}

MAX_GLIBC_VERSION = (2, 31, 999)


def read_cstr(data: bytes, off: int, max_end: int) -> str:
    end = data.find(b"\x00", off, max_end)
    if end < 0:
        raise ValueError(f"Unterminated string at offset 0x{off:x}")
    return data[off:end].decode("ascii", errors="replace")


def parse_version_tuple(name: str) -> tuple[int, ...] | None:
    if not name.startswith("GLIBC_"):
        return None
    ver_str = name[len("GLIBC_") :]
    if ver_str == "PRIVATE":
        return None
    parts = ver_str.split(".")
    if not parts or not all(p.isdigit() for p in parts):
        return None
    return tuple(int(p) for p in parts)


def vaddr_to_offset(vaddr: int, pt_loads: list[tuple[int, int, int, int]]) -> int:
    for p_vaddr, p_offset, p_filesz, _p_memsz in pt_loads:
        if p_vaddr <= vaddr < p_vaddr + p_filesz:
            return p_offset + (vaddr - p_vaddr)
    raise ValueError(f"Unmapped ELF virtual address 0x{vaddr:x}")


def scan_leaked_paths(data: bytes, checkout_dir: str) -> list[str]:
    needles = [
        "/Users/",
        "/opt/homebrew/",
        "worktrees/bettersolitaire",
        "projects/bettersolitaire",
    ]
    if checkout_dir:
        abs_dir = os.path.abspath(checkout_dir)
        needles.append(abs_dir)
    leaks: list[str] = []
    seen = set()
    for n in needles:
        if not n or n in seen:
            continue
        seen.add(n)
        b = n.encode("utf-8", errors="ignore")
        if b and b in data:
            leaks.append(n)
    return leaks


def audit_elf(elf_path: str, checkout_dir: str) -> None:
    with open(elf_path, "rb") as f:
        data = f.read()

    if len(data) < 64 or data[:4] != b"\x7fELF":
        raise ValueError(f"{elf_path}: Not an ELF binary")

    ei_class, ei_data, ei_version = data[4], data[5], data[6]
    if ei_class != 2 or ei_data != 1 or ei_version != 1:
        raise ValueError(f"{elf_path}: Expected ELF64 LSB (class={ei_class}, data={ei_data})")

    e_type, e_machine, e_ver = struct.unpack_from("<HHI", data, 16)
    if e_type not in (2, 3):  # ET_EXEC or ET_DYN (PIE)
        raise ValueError(f"{elf_path}: Unexpected e_type={e_type}")
    if e_machine != 0x3E:  # EM_X86_64
        raise ValueError(f"{elf_path}: Expected EM_X86_64 (0x3E), got 0x{e_machine:x}")
    if e_ver != 1:
        raise ValueError(f"{elf_path}: Unexpected ELF version {e_ver}")

    _e_entry, e_phoff, e_shoff, _e_flags, _e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx = (
        struct.unpack_from("<QQQIHHHHHH", data, 24)
    )
    if e_phoff == 0 or e_phnum == 0 or e_phentsize < 56:
        raise ValueError(f"{elf_path}: Missing program headers")
    if e_shoff == 0 or e_shnum == 0 or e_shentsize < 64:
        raise ValueError(f"{elf_path}: Missing section headers")

    # Parse program headers
    pt_loads: list[tuple[int, int, int, int]] = []
    interp = None
    dynamic_off = None
    dynamic_size = 0
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        p_type, _p_flags, p_offset, p_vaddr, _p_paddr, p_filesz, p_memsz, _p_align = struct.unpack_from(
            "<IIQQQQQQ", data, off
        )
        if p_type == 1:  # PT_LOAD
            pt_loads.append((p_vaddr, p_offset, p_filesz, p_memsz))
        elif p_type == 3:  # PT_INTERP
            interp = data[p_offset : p_offset + p_filesz].rstrip(b"\x00").decode("ascii", errors="replace")
        elif p_type == 2:  # PT_DYNAMIC
            dynamic_off = p_offset
            dynamic_size = p_filesz

    if interp != "/lib64/ld-linux-x86-64.so.2":
        raise ValueError(f"{elf_path}: Unexpected PT_INTERP {interp!r} (expected '/lib64/ld-linux-x86-64.so.2')")
    if dynamic_off is None or dynamic_size == 0:
        raise ValueError(f"{elf_path}: Missing PT_DYNAMIC (expected dynamically linked ELF)")

    # Parse section headers to get SHT_STRTAB / SHT_DYNSYM / SHT_GNU_verneed
    sections = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link, sh_info, sh_addralign, sh_entsize = (
            struct.unpack_from("<IIQQQQIIQQ", data, off)
        )
        sections.append((sh_name, sh_type, sh_addr, sh_offset, sh_size, sh_link, sh_info))

    # Parse PT_DYNAMIC entries
    dt_needed_offs: list[int] = []
    dt_strtab_va = None
    dt_strsz = 0
    dt_verneed_va = None
    dt_verneednum = 0
    has_rpath = False
    has_runpath = False

    for pos in range(dynamic_off, dynamic_off + dynamic_size, 16):
        d_tag, d_val = struct.unpack_from("<qQ", data, pos)
        if d_tag == 0:  # DT_NULL
            break
        elif d_tag == 1:  # DT_NEEDED
            dt_needed_offs.append(d_val)
        elif d_tag == 5:  # DT_STRTAB
            dt_strtab_va = d_val
        elif d_tag == 10:  # DT_STRSZ
            dt_strsz = d_val
        elif d_tag == 15:  # DT_RPATH
            has_rpath = True
        elif d_tag == 29:  # DT_RUNPATH
            has_runpath = True
        elif d_tag == 0x6FFFFFFE:  # DT_VERNEED
            dt_verneed_va = d_val
        elif d_tag == 0x6FFFFFFF:  # DT_VERNEEDNUM
            dt_verneednum = d_val

    if has_rpath or has_runpath:
        raise ValueError(f"{elf_path}: Forbidden DT_RPATH/DT_RUNPATH found")
    if dt_strtab_va is None or dt_strsz == 0:
        raise ValueError(f"{elf_path}: Missing DT_STRTAB / DT_STRSZ")

    dynstr_off = vaddr_to_offset(dt_strtab_va, pt_loads)
    dynstr_end = min(len(data), dynstr_off + dt_strsz)

    needed_libs = [read_cstr(data, dynstr_off + o, dynstr_end) for o in dt_needed_offs]
    print(f"ELF64 x86-64 PT_INTERP: {interp}")
    print(f"DT_NEEDED ({len(needed_libs)}):")
    for lib in needed_libs:
        print(f"  - {lib}")
        if lib not in ALLOWED_DT_NEEDED:
            raise ValueError(f"{elf_path}: Forbidden DT_NEEDED library '{lib}' (allowed: {sorted(ALLOWED_DT_NEEDED)})")
    if not needed_libs:
        raise ValueError(f"{elf_path}: Empty DT_NEEDED")

    # Audit DT_VERNEED symbol versions
    glibc_versions: list[str] = []
    if dt_verneed_va is not None and dt_verneednum > 0:
        vn_off = vaddr_to_offset(dt_verneed_va, pt_loads)
        cur = vn_off
        for _ in range(dt_verneednum):
            vn_version, vn_cnt, vn_file, vn_aux, vn_next = struct.unpack_from("<HHIII", data, cur)
            if vn_version != 1:
                raise ValueError(f"{elf_path}: Unexpected Elf64_Verneed version {vn_version}")
            lib_name = read_cstr(data, dynstr_off + vn_file, dynstr_end)
            aux = cur + vn_aux
            for _a in range(vn_cnt):
                _vna_hash, _vna_flags, _vna_other, vna_name, vna_next = struct.unpack_from("<IHHII", data, aux)
                vname = read_cstr(data, dynstr_off + vna_name, dynstr_end)
                if "PRIVATE" in vname.upper():
                    raise ValueError(f"{elf_path}: Forbidden private symbol version '{vname}' in {lib_name}")
                vt = parse_version_tuple(vname)
                if vt is not None:
                    glibc_versions.append(vname)
                    vt3 = (vt + (0, 0, 0))[:3]
                    if vt3 > MAX_GLIBC_VERSION:
                        raise ValueError(
                            f"{elf_path}: Symbol version '{vname}' exceeds baseline GLIBC_2.31 ({lib_name})"
                        )
                elif vname.startswith("GLIBC_"):
                    raise ValueError(f"{elf_path}: Unrecognized GLIBC version '{vname}' in {lib_name}")
                if vna_next == 0:
                    break
                aux += vna_next
            if vn_next == 0:
                break
            cur += vn_next

    print(f"GLIBC versions referenced (max <= 2.31): {sorted(set(glibc_versions))}")

    leaks = scan_leaked_paths(data, checkout_dir)
    if leaks:
        raise ValueError(f"{elf_path}: Leaked host/checkout paths in binary: {leaks}")

    print("ELF64 AUDIT PASSED (x86_64, ld-linux-x86-64.so.2, allowlisted DT_NEEDED, 0 RPATH/RUNPATH, <= GLIBC_2.31, 0 host path leaks).")


def main() -> int:
    ap = argparse.ArgumentParser(description="Audit cross-compiled x86_64 Linux ELF binary.")
    ap.add_argument("elf_path", help="Path to BetterSolitaire ELF executable")
    ap.add_argument("--checkout-dir", default=".", help="Checkout dir to verify absent from binary")
    args = ap.parse_args()
    audit_elf(args.elf_path, args.checkout_dir)
    return 0


if __name__ == "__main__":
    sys.exit(main())
