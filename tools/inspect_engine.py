#!/usr/bin/env python3
"""inspect_engine.py - pre-flight check for a candidate NXDeck engine .so.

Reads the ELF directly (no target toolchain, no execution) and answers the
only question that matters before wiring an upstream artifact into NXDeck:

  - is it an aarch64 ELF64 shared object?
  - does it export nx_engine_get_api() (mandatory ABI v1 entry point)?
  - does it export nx_engine_ids() / nx_engine_stats() (optional)?
  - does any program header ask for W+X (forbidden by the carrier)?

Usage:
  python tools/inspect_engine.py libS2AEngine.so [more.so ...]

This tool is a gate, not a loader: it never runs guest code and never
extracts or copies game data.
"""
import os
import struct
import sys

EM_AARCH64 = 183
PT_DYNAMIC = 2
PF_W = 2
PF_X = 1
SHT_DYNSYM = 11
SHT_STRTAB = 3
DT_NEEDED = 1
DT_SONAME = 14

MANDATORY = ("nx_engine_get_api",)
OPTIONAL = ("nx_engine_ids", "nx_engine_stats")


def _u16(b, o): return struct.unpack_from("<H", b, o)[0]
def _u32(b, o): return struct.unpack_from("<I", b, o)[0]
def _u64(b, o): return struct.unpack_from("<Q", b, o)[0]


def inspect(path):
    with open(path, "rb") as f:
        blob = f.read()
    result = {
        "path": path,
        "size": len(blob),
        "elf": None, "machine": None, "type": None,
        "wx_segments": 0, "needed": [], "soname": "",
        "symbols": {}, "verdict": "REJECT", "reasons": [],
    }
    if len(blob) < 64 or blob[:4] != b"\x7fELF":
        result["reasons"].append("not an ELF file")
        return result
    result["elf"] = blob[4]
    result["machine"] = _u16(blob, 18)
    e_type = _u16(blob, 16)
    result["type"] = e_type
    phoff, phentsize, phnum = _u64(blob, 32), _u16(blob, 54), _u16(blob, 56)
    shoff, shentsize, shnum = _u64(blob, 40), _u16(blob, 58), _u16(blob, 60)
    if blob[4] != 2 or result["machine"] != EM_AARCH64 or e_type != 3:
        result["reasons"].append("not an aarch64 ELF64 shared object (ET_DYN)")
    dyn = None
    for i in range(phnum):
        off = phoff + i * phentsize
        if off + 56 > len(blob):
            break
        p_type, p_flags = _u32(blob, off), _u32(blob, off + 4)
        if p_flags & PF_W and p_flags & PF_X:
            result["wx_segments"] += 1
        if p_type == PT_DYNAMIC:
            dyn = (_u64(blob, off + 8), _u64(blob, off + 32))  # offset, memsz

    # dynamic strings (for DT_NEEDED / DT_SONAME)
    if dyn is not None:
        doff, dsize = dyn
        strtab_off = None
        entries = []
        for i in range(min(dsize // 16, 4096)):
            o = doff + i * 16
            tag, val = struct.unpack_from("<qQ", blob, o)
            if tag == 0:
                break
            entries.append((tag, val))
            if tag == 5:  # DT_STRTAB is a vaddr; sections below resolve names instead
                pass
        # prefer section headers: exact file offsets, no vaddr->offset math needed
        strtab_blob = b""
        for i in range(shnum):
            o = shoff + i * shentsize
            if o + 64 > len(blob):
                break
            sh_type, sh_offset, sh_size = _u32(blob, o + 4), _u64(blob, o + 24), _u64(blob, o + 32)
            if sh_type == SHT_STRTAB and sh_offset + sh_size <= len(blob):
                strtab_blob = blob[sh_offset:sh_offset + sh_size]
                break
        for tag, val in entries:
            if not strtab_blob or val >= len(strtab_blob):
                continue
            name = strtab_blob[val:].split(b"\x00", 1)[0].decode("utf-8", "replace")
            if tag == DT_NEEDED:
                result["needed"].append(name)
            elif tag == DT_SONAME:
                result["soname"] = name
    # dynamic symbol names
    names = set()
    for i in range(shnum):
        o = shoff + i * shentsize
        if o + 64 > len(blob):
            break
        sh_type, sh_offset, sh_size, sh_link, sh_entsize = (
            _u32(blob, o + 4), _u64(blob, o + 24), _u64(blob, o + 32),
            _u32(blob, o + 40), _u64(blob, o + 56))
        if sh_type != SHT_DYNSYM or sh_entsize == 0:
            continue
        so = shoff + sh_link * shentsize
        if so + 64 > len(blob):
            continue
        str_off, str_size = _u64(blob, so + 24), _u64(blob, so + 32)
        if str_off + str_size > len(blob):
            continue
        strings = blob[str_off:str_off + str_size]
        for k in range(sh_size // sh_entsize):
            so2 = sh_offset + k * sh_entsize
            if so2 + 24 > len(blob):
                break
            name_off = _u32(blob, so2)
            if name_off >= len(strings):
                continue
            names.add(strings[name_off:].split(b"\x00", 1)[0].decode("utf-8", "replace"))
    for name in MANDATORY + OPTIONAL:
        result["symbols"][name] = name in names
    for name in MANDATORY:
        if not result["symbols"][name]:
            result["reasons"].append("missing export: " + name)
    if result["wx_segments"]:
        result["reasons"].append("has W+X program header (forbidden)")
    if not result["reasons"]:
        result["verdict"] = "READY"
    return result


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    bad = 0
    for path in argv[1:]:
        r = inspect(path)
        print("%-40s %-6s elf=%s machine=%s type=%s wx=%d" % (
            os.path.basename(path), r["verdict"], r["elf"], r["machine"], r["type"], r["wx_segments"]))
        print("  exports:", ", ".join("%s=%s" % (k, v) for k, v in r["symbols"].items()))
        print("  soname=%s needed=%s" % (r["soname"] or "-", ",".join(r["needed"]) or "-"))
        for reason in r["reasons"]:
            print("  REJECT:", reason)
        bad += 1 if r["verdict"] != "READY" else 0
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
