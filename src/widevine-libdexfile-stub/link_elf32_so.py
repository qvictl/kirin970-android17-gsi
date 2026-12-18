#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""
Minimal standalone ELF32 ET_DYN linker for the 32-bit ARM libdexfile.so stub.

Why a dedicated emitter? Many host environments with Clang + AArch64 cross-tools
do not ship an armv7a Bionic sysroot/linker, while this stub has zero external
DT_NEEDED dependencies and zero relocations. Emitting the ET_DYN directly from
Clang's relocatable ELF32 object guarantees:
  - e_flags = EF_ARM_EABI_VER5 | EF_ARM_SOFT_FLOAT (0x05000200)
  - Classic SysV DT_HASH compatible with Bionic 32-bit linker
  - DT_SONAME = libdexfile.so, zero DT_NEEDED entries
  - Exact Thumb/ARM and .rodata symbol exports
"""

import argparse
import struct
from pathlib import Path


def align(val: int, boundary: int) -> int:
    """Round val up to the next multiple of power-of-two boundary."""
    return (val + boundary - 1) & ~(boundary - 1)


def elf_hash(name: bytes) -> int:
    """Compute classic SysV ELF symbol hash."""
    h = 0
    for b in name:
        h = (h << 4) + b
        g = h & 0xF0000000
        if g:
            h ^= g >> 24
        h &= ~g
    return h & 0xFFFFFFFF


def link_elf32_so(obj_path: Path, out_path: Path, soname: str) -> None:
    """Convert a self-contained ELF32 ARM object into a minimal shared object."""
    obj = obj_path.read_bytes()
    if obj[:4] != b"\x7fELF" or obj[4] != 1 or obj[5] != 1:
        raise SystemExit(f"{obj_path}: expected little-endian ELF32 object")

    e_shoff, _e_flags, _ehsize, _phent, _phnum, e_shentsize, e_shnum, e_shstrndx = (
        struct.unpack_from("<IIHHHHHH", obj, 32)
    )
    shdrs = [
        struct.unpack_from("<IIIIIIIIII", obj, e_shoff + i * e_shentsize)
        for i in range(e_shnum)
    ]
    shstr = obj[shdrs[e_shstrndx][4] : shdrs[e_shstrndx][4] + shdrs[e_shstrndx][5]]

    def sname(idx: int) -> str:
        end = shstr.find(b"\x00", idx)
        return shstr[idx:end].decode()

    sec_map = {sname(s[0]): (i, s) for i, s in enumerate(shdrs)}
    for k, (_idx, sh) in sec_map.items():
        if k.startswith(".rel") and k not in (".rel.ARM.exidx", ".rel.eh_frame"):
            if sh[5] != 0:
                raise SystemExit(f"Unexpected non-empty relocation section {k}")

    text_idx, text_sh = sec_map[".text"]
    text_bytes = obj[text_sh[4] : text_sh[4] + text_sh[5]]

    rodata_idx = -1
    rodata_bytes = b""
    for rk in (".rodata", ".bss", ".data"):
        if rk in sec_map and sec_map[rk][1][5] > 0:
            idx, sh = sec_map[rk]
            rodata_idx = idx
            rodata_bytes = (b"\x00" * sh[5]) if rk == ".bss" else obj[sh[4] : sh[4] + sh[5]]
            break

    _, sym_sh = sec_map[".symtab"]
    str_sh = shdrs[sym_sh[6]]
    symstr = obj[str_sh[4] : str_sh[4] + str_sh[5]]

    exports = []
    for i in range(sym_sh[5] // 16):
        st_name, st_value, st_size, st_info, _st_other, st_shndx = struct.unpack_from(
            "<IIIBBH", obj, sym_sh[4] + i * 16
        )
        if (st_info >> 4) == 1 and st_shndx in (text_idx, rodata_idx):
            end = symstr.find(b"\x00", st_name)
            exports.append((symstr[st_name:end].decode(), st_value, st_size, st_info, st_shndx))

    if not exports:
        raise SystemExit(f"{obj_path}: no exported symbols found")

    dynstr = bytearray(b"\x00")
    soname_off = len(dynstr)
    dynstr.extend(soname.encode() + b"\x00")
    sym_name_offs = []
    for name, *_ in exports:
        sym_name_offs.append(len(dynstr))
        dynstr.extend(name.encode() + b"\x00")

    nsyms = 1 + len(exports)
    nbucket = 17
    buckets = [0] * nbucket
    chains = [0] * nsyms
    for idx, (name, *_) in enumerate(exports, start=1):
        b = elf_hash(name.encode()) % nbucket
        if buckets[b] == 0:
            buckets[b] = idx
        else:
            cur = buckets[b]
            while chains[cur] != 0:
                cur = chains[cur]
            chains[cur] = idx

    hash_bytes = (
        struct.pack("<II", nbucket, nsyms)
        + struct.pack(f"<{nbucket}I", *buckets)
        + struct.pack(f"<{nsyms}I", *chains)
    )

    ehdr_size, phdr_size, nphdrs = 52, 32, 3
    dynsym_off = 0x100
    hash_off = align(dynsym_off + nsyms * 16, 4)
    dynstr_off = align(hash_off + len(hash_bytes), 4)
    text_off = align(dynstr_off + len(dynstr), 16)
    rodata_off = align(text_off + len(text_bytes), 16)
    rx_filesz = rodata_off + len(rodata_bytes)
    if rx_filesz > 0x1000:
        raise SystemExit(f"RX segment exceeds single 4 KiB page: {rx_filesz}")

    rw_off, rw_vaddr = 0x1000, 0x1000
    dyn_entries = [
        (14, soname_off),       # DT_SONAME
        (4, hash_off),          # DT_HASH
        (5, dynstr_off),        # DT_STRTAB
        (6, dynsym_off),        # DT_SYMTAB
        (10, len(dynstr)),      # DT_STRSZ
        (11, 16),               # DT_SYMENT
        (30, 0x8),              # DT_FLAGS = DF_BIND_NOW
        (0, 0),                 # DT_NULL
    ]
    dynamic_bytes = b"".join(struct.pack("<Ii", t, v) for t, v in dyn_entries)

    dynsym_bytes = bytearray(b"\x00" * 16)
    for i, (_name, st_val, st_sz, st_info, st_shndx) in enumerate(exports):
        vaddr = (text_off + st_val) if st_shndx == text_idx else (rodata_off + st_val)
        shndx = 4 if st_shndx == text_idx else 5
        dynsym_bytes += struct.pack("<IIIBBH", sym_name_offs[i], vaddr, st_sz, st_info, 0, shndx)

    shstrtab = bytearray(b"\x00")
    sh_off_names = []
    for sec_name in ("", ".dynsym", ".hash", ".dynstr", ".text", ".rodata", ".dynamic", ".shstrtab"):
        sh_off_names.append(len(shstrtab))
        shstrtab.extend(sec_name.encode() + b"\x00")

    shstr_file_off = rw_off + align(len(dynamic_bytes), 16)
    shdr_table_off = align(shstr_file_off + len(shstrtab), 4)
    buf = bytearray(shdr_table_off + 8 * 40)

    # e_flags = 0x05000200 (EF_ARM_EABI_VER5 | EF_ARM_SOFT_FLOAT)
    e_ident = b"\x7fELF\x01\x01\x01" + b"\x00" * 9
    buf[0:ehdr_size] = struct.pack(
        "<16sHHIIIIIHHHHHH",
        e_ident, 3, 40, 1, 0, ehdr_size, shdr_table_off, 0x05000200,
        ehdr_size, phdr_size, nphdrs, 40, 8, 7,
    )

    buf[ehdr_size : ehdr_size + nphdrs * phdr_size] = b"".join([
        struct.pack("<IIIIIIII", 1, 0, 0, 0, rx_filesz, rx_filesz, 5, 0x1000),
        struct.pack("<IIIIIIII", 1, rw_off, rw_vaddr, rw_vaddr, len(dynamic_bytes), len(dynamic_bytes), 6, 0x1000),
        struct.pack("<IIIIIIII", 2, rw_off, rw_vaddr, rw_vaddr, len(dynamic_bytes), len(dynamic_bytes), 6, 4),
    ])

    buf[dynsym_off : dynsym_off + len(dynsym_bytes)] = dynsym_bytes
    buf[hash_off : hash_off + len(hash_bytes)] = hash_bytes
    buf[dynstr_off : dynstr_off + len(dynstr)] = dynstr
    buf[text_off : text_off + len(text_bytes)] = text_bytes
    if rodata_bytes:
        buf[rodata_off : rodata_off + len(rodata_bytes)] = rodata_bytes
    buf[rw_off : rw_off + len(dynamic_bytes)] = dynamic_bytes
    buf[shstr_file_off : shstr_file_off + len(shstrtab)] = shstrtab

    buf[shdr_table_off : shdr_table_off + 8 * 40] = b"".join([
        struct.pack("<IIIIIIIIII", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0),
        struct.pack("<IIIIIIIIII", sh_off_names[1], 11, 2, dynsym_off, dynsym_off, len(dynsym_bytes), 3, 1, 4, 16),
        struct.pack("<IIIIIIIIII", sh_off_names[2], 5, 2, hash_off, hash_off, len(hash_bytes), 1, 0, 4, 4),
        struct.pack("<IIIIIIIIII", sh_off_names[3], 3, 2, dynstr_off, dynstr_off, len(dynstr), 0, 0, 1, 0),
        struct.pack("<IIIIIIIIII", sh_off_names[4], 1, 6, text_off, text_off, len(text_bytes), 0, 0, 16, 0),
        struct.pack("<IIIIIIIIII", sh_off_names[5], 1, 2, rodata_off, rodata_off, len(rodata_bytes), 0, 0, 16, 0),
        struct.pack("<IIIIIIIIII", sh_off_names[6], 6, 3, rw_vaddr, rw_off, len(dynamic_bytes), 3, 0, 4, 8),
        struct.pack("<IIIIIIIIII", sh_off_names[7], 3, 0, 0, shstr_file_off, len(shstrtab), 0, 0, 1, 0),
    ])

    out_path.write_bytes(buf)
    print(f"Linked {out_path} ({len(buf)} bytes, {len(exports)} exports)")


def main() -> None:
    parser = argparse.ArgumentParser(description="Build standalone ARM32 ET_DYN libdexfile.so stub")
    parser.add_argument("object", type=Path, help="Input ELF32 relocatable object (.o)")
    parser.add_argument("output", type=Path, help="Output shared object (.so)")
    parser.add_argument("--soname", default="libdexfile.so", help="DT_SONAME string")
    args = parser.parse_args()
    link_elf32_so(args.object, args.output, args.soname)


if __name__ == "__main__":
    main()
