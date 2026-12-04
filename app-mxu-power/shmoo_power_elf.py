#!/usr/bin/env python3
"""Make an mhs-script shmoo copy of a prebuilt Atlas MXU power image (penguin26-atlas-mxu-power-dataflow kit).

The kit images (silicon/mxu0-ws.elf, silicon/mxu1-ws.elf, silicon/idle.elf) already set UART0 to 115200 baud from glossy's sys_clk_freq,
which scripts/shmoo/run.sh writes over JTAG. Two things differ from what run.sh and mhs-script expect, and this changes
only those, in a copy (the kit is never modified):

1. Verdict markers. mhs-script (mhs_scripts/dut.py) looks for "Test failed" / "All tests passed" on UART0. The image's
   verdict strings are rewritten in place at the same length (idle.elf has no output to compare, so no MISMATCH):
     "\\npower: DONE FAIL\\n"    -> "\\nFAIL Test failed\\n"     (every failure: checks, timeout, bad config, traps)
     "power: DONE MISMATCH\\n"  -> "MISMATCH Test failed\\n"   (output hash differs, e.g. an injected run)
     "power: DONE EXACT\\n"     -> "All tests passed\\n"       (checks passed and the output matched npu_model)
   Nothing else in the image changes, so every check the image makes (staged-data hash, Atlas retired count, the
   +/-5% cycle window, the output hash) still applies.

2. A `seconds` symbol, which run.sh requires and writes. The image does fixed work (about 12.0e9 cycles, so its run
   time is 12.0e9 / clock), so the symbol is absolute and points at an unused scratchpad word the image never reads.
   It is appended to the symbol table here (binutils objcopy refuses to rewrite these images), so the program
   headers and every loaded byte other than the three strings are unchanged; the script checks that.

Usage: shmoo_power_elf.py --sha256 <expected input digest> <kit.elf> <out.elf>
"""
import argparse
import hashlib
import os
import struct
import sys

PATCHES = [  # (old, new, required)
    (b"\npower: DONE FAIL\n\0", b"\nFAIL Test failed\n\0", True),
    (b"power: DONE MISMATCH\n\0", b"MISMATCH Test failed\n\0", False),  # absent in idle.elf
    (b"power: DONE EXACT\n\0", b"All tests passed\n\0\0", True),
]
SECONDS_ADDR = 0x0800EFD8  # 8 bytes just below the image's config block (0x0800EFE4); no section or segment uses it
MARKERS = (b"All tests passed", b"Test failed")


def die(msg):
    sys.exit(f"shmoo_power_elf: {msg}")


def elf_tables(data):
    """Return ({section name: (addr, offset, size)}, [(vaddr, memsz)] of PT_LOAD segments) for an ELF64 LE image."""
    if data[:6] != b"\x7fELF\x02\x01":
        die("not an ELF64 little-endian file")
    phoff, shoff = struct.unpack_from("<QQ", data, 0x20)
    phentsize, phnum, shentsize, shnum, shstrndx = struct.unpack_from("<HHHHH", data, 0x36)
    shdrs = [struct.unpack_from("<IIQQQQIIQQ", data, shoff + i * shentsize) for i in range(shnum)]
    strtab_off = shdrs[shstrndx][4]
    sections = {}
    for name, _, _, addr, off, size, *_ in shdrs:
        end = data.index(b"\0", strtab_off + name)
        sections[data[strtab_off + name:end].decode()] = (addr, off, size)
    loads = []
    for i in range(phnum):
        kind, _, _, vaddr, _, _, memsz, _ = struct.unpack_from("<IIQQQQQQ", data, phoff + i * phentsize)
        if kind == 1:
            loads.append((vaddr, memsz))
    return sections, loads


def loaded_bytes(data):
    """Concatenated file contents of every PT_LOAD segment, as OpenOCD's load_image writes them."""
    phoff, = struct.unpack_from("<Q", data, 0x20)
    phentsize, phnum = struct.unpack_from("<HH", data, 0x36)
    out = b""
    for i in range(phnum):
        kind, _, off, vaddr, _, filesz, _, _ = struct.unpack_from("<IIQQQQQQ", data, phoff + i * phentsize)
        if kind == 1:
            out += struct.pack("<QQ", vaddr, filesz) + bytes(data[off:off + filesz])
    return out


def add_abs_symbol(data, name, value, size):
    """Append a global absolute object symbol: copy .symtab and .strtab, extended, and the section header table to the
    end of the file and point the ELF header and those two section headers at the copies. Loaded data is untouched."""
    shoff, = struct.unpack_from("<Q", data, 0x28)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x3A)
    shdrs = [list(struct.unpack_from("<IIQQQQIIQQ", data, shoff + i * shentsize)) for i in range(shnum)]
    symtab = [h for h in shdrs if h[1] == 2]  # SHT_SYMTAB
    if len(symtab) != 1:
        die("expected one symbol table")
    sym = symtab[0]
    strtab = shdrs[sym[6]]  # sh_link
    old_str = bytes(data[strtab[4]:strtab[4] + strtab[5]])
    new_str = old_str + name.encode() + b"\0"
    entry = struct.pack("<IBBHQQ", len(old_str), (1 << 4) | 1, 0, 0xFFF1, value, size)  # GLOBAL OBJECT, SHN_ABS
    new_sym = bytes(data[sym[4]:sym[4] + sym[5]]) + entry

    def append(blob, align):
        data.extend(b"\0" * (-len(data) % align))
        off = len(data)
        data.extend(blob)
        return off
    strtab[4], strtab[5] = append(new_str, 1), len(new_str)
    sym[4], sym[5] = append(new_sym, 8), len(new_sym)
    new_shoff = append(b"".join(struct.pack("<IIQQQQIIQQ", *h) for h in shdrs), 8)
    struct.pack_into("<Q", data, 0x28, new_shoff)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--sha256", required=True, help="expected SHA-256 of the input image (from the kit's AGENTS.md)")
    p.add_argument("input")
    p.add_argument("output")
    a = p.parse_args()

    data = bytearray(open(a.input, "rb").read())
    digest = hashlib.sha256(data).hexdigest()
    if digest != a.sha256.lower():
        die(f"{a.input} has SHA-256 {digest}, expected {a.sha256} (kit changed? update the pin after checking it)")

    sections, loads = elf_tables(data)
    if ".rodata" not in sections:
        die("no .rodata section")
    _, ro_off, ro_size = sections[".rodata"]
    for marker in MARKERS:
        if marker in data:
            die(f"input already contains {marker!r}")
    applied = []
    for old, new, required in PATCHES:
        assert len(old) == len(new)
        hits = [i for i in range(ro_off, ro_off + ro_size - len(old) + 1) if data.startswith(old, i)]
        if not required and not hits and old not in data:
            continue
        applied.append((old, new))
        if len(hits) != 1 or data.count(old) != 1:
            die(f"expected exactly one {old!r} in .rodata, found {len(hits)}")
        data[hits[0]:hits[0] + len(old)] = new
    for addr, size in [(v[0], v[2]) for v in sections.values()] + loads:
        if size and addr < SECONDS_ADDR + 8 and SECONDS_ADDR < addr + size:
            die(f"seconds address 0x{SECONDS_ADDR:x} overlaps the image at 0x{addr:x} (+{size})")

    original = open(a.input, "rb").read()
    add_abs_symbol(data, "seconds", SECONDS_ADDR, 8)

    # Same program headers and loaded bytes as the kit image, except the three strings.
    expect = bytearray(original)
    for old, new in applied:
        i = expect.index(old)
        expect[i:i + len(old)] = new
    if loaded_bytes(data) != loaded_bytes(expect):
        die("loaded image differs from the kit image beyond the verdict strings")
    if data[:0x28] + data[0x30:0x40] != expect[:0x28] + expect[0x30:0x40]:  # only e_shoff may move
        die("ELF header differs from the kit image beyond the section header offset")
    for marker in MARKERS:  # "Test failed" is in both the FAIL and the MISMATCH string
        want = sum(new.count(marker) for _, new in applied)
        if data.count(marker) != want:
            die(f"expected {want} of {marker!r} in the output, found {data.count(marker)}")
    tmp = a.output + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, a.output)


if __name__ == "__main__":
    main()
