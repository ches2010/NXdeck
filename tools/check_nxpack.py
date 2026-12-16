#!/usr/bin/env python3
"""check_nxpack.py - validate a .nxpack for the NXdeck `deck` engine (upstream dm).

Usage:
  python tools/check_nxpack.py <file.nxpack>
  python tools/check_nxpack.py --dir <unpacked game dir>

Checks, in order:
  manifest.json (schema 1, 16-hex titleId, engine id, entry present)
  payload/profile.tsv                (upstream runtime build needs it)
  payload/mods/*.patched.bin         (ELF64, little-endian, EM_AARCH64)
  payload/RomFS/                     (warn only: the game will start but read no assets)

Exit code 0 = ready, 1 = at least one error. Warnings do not fail the run.
The same rules are enforced on the device by engine-adapter/nxdeck_dm_adapter.c,
so a pack that passes here is not refused by the guard.
"""
import argparse
import json
import os
import re
import sys
import zipfile

TITLE_RE = re.compile(r"^[0-9A-Fa-f]{16}$")
ELF_MAGIC = b"\x7fELF"


def elf_ok(data):
    if len(data) < 4096:
        return False, "too small to be a rewritten module (%d bytes)" % len(data)
    if not data.startswith(ELF_MAGIC):
        return False, "not an ELF file"
    if data[4] != 2:
        return False, "not ELFCLASS64"
    if data[5] != 1:
        return False, "not little-endian"
    machine = int.from_bytes(data[18:20], "little")
    if machine != 0xB7:
        return False, "machine 0x%x is not AArch64" % machine
    e_type = int.from_bytes(data[16:18], "little")
    if e_type != 3:
        return False, "e_type %d is not ET_DYN" % e_type
    if int.from_bytes(data[56:58], "little") == 0:
        return False, "e_phnum is zero"
    return True, ""


def check(files):
    """files: dict name -> bytes (small) or None (large, skipped)."""
    errors, warnings, notes = [], [], []

    raw = files.get("manifest.json")
    if raw is None:
        errors.append("manifest.json missing")
        return errors, warnings, notes
    try:
        m = json.loads(raw.decode("utf-8"))
    except Exception as e:
        errors.append("manifest.json is not JSON: %s" % e)
        return errors, warnings, notes

    if m.get("schema") != 1:
        errors.append("schema must be 1 (got %r)" % m.get("schema"))
    tid = str(m.get("titleId", ""))
    if not TITLE_RE.match(tid):
        errors.append("titleId must be 16 hex chars (got %r)" % tid)
    else:
        notes.append("titleId %s" % tid)
    if not m.get("engine"):
        errors.append("manifest.engine is empty")
    else:
        notes.append("engine %s" % m.get("engine"))
    entry = m.get("entry", "")
    if entry and entry not in files:
        errors.append("manifest.entry %r is not in the pack" % entry)

    names = list(files)
    prof = [n for n in names if n.endswith("profile.tsv")]
    if not prof:
        errors.append("no profile.tsv (the runtime dm build refuses to start without it)")
    else:
        notes.append("profile: %s (%d bytes)" % (prof[0], len(files[prof[0]] or b"")))

    mods = [n for n in names if n.endswith(".patched.bin")]
    if not mods:
        errors.append("no *.patched.bin module")
    for n in mods:
        data = files[n]
        if data is None:
            notes.append("module %s (large, header not read)" % n)
            continue
        ok, why = elf_ok(data)
        if ok:
            notes.append("module %s: ELF64 aarch64" % n)
        else:
            errors.append("module %s: %s" % (n, why))

    romfs = [n for n in names if "/RomFS/" in n or n.startswith("payload/RomFS/")]
    if not romfs:
        warnings.append("no RomFS/ contents: the guest starts but reads no assets")
    else:
        notes.append("RomFS files: %d" % len(romfs))

    return errors, warnings, notes


def load_zip(path):
    files = {}
    with zipfile.ZipFile(path) as z:
        for info in z.infolist():
            if info.is_dir():
                continue
            if info.file_size > 64 * 1024 * 1024:
                files[info.filename] = None      # too big to hold; header check skipped
            else:
                files[info.filename] = z.read(info.filename)
    return files


def load_dir(path):
    files = {}
    for dirpath, _dirs, names in os.walk(path):
        for n in names:
            full = os.path.join(dirpath, n)
            rel = os.path.relpath(full, path).replace(os.sep, "/")
            if os.path.getsize(full) > 64 * 1024 * 1024:
                files[rel] = None
            else:
                with open(full, "rb") as f:
                    files[rel] = f.read()
    return files


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("pack", nargs="?", help=".nxpack file")
    ap.add_argument("--dir", help="unpacked game directory instead of a pack")
    args = ap.parse_args()
    if not args.pack and not args.dir:
        raise SystemExit("give a .nxpack or --dir <game dir>")

    files = load_dir(args.dir) if args.dir else load_zip(args.pack)
    errors, warnings, notes = check(files)

    print("target:", args.dir or args.pack)
    print("entries:", len(files))
    for n in notes:
        print("  ok   ", n)
    for w in warnings:
        print("  warn ", w)
    for e in errors:
        print("  FAIL ", e)
    print("result:", "READY" if not errors else "REJECT (%d error(s))" % len(errors))
    return 0 if not errors else 1


if __name__ == "__main__":
    sys.exit(main())
