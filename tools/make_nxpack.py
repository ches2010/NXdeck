#!/usr/bin/env python3
"""make_nxpack.py - build a .nxpack test pack for NXDeck (schema 1).

Usage:
  python tools/make_nxpack.py --demo --out nxdeck-test.nxpack
  python tools/make_nxpack.py --demo --out nxdeck-aot.nxpack \
      --title-id 0100DEAD00000003 --name "NXDeck AOT Test" --engine aottest
  python tools/make_nxpack.py --dir <pack_root> --out <file.nxpack>

--dir expects the pack layout: manifest.json, payload/..., optional icon.png.
The produced .nxpack is a plain zip whose root holds manifest.json.
Generated packs are test data only; do not commit them to the repository.
"""
import argparse
import json
import os
import re
import tempfile
import zipfile

TITLE_RE = re.compile(r"^[0-9A-Fa-f]{16}$")


def validate(root):
    mp = os.path.join(root, "manifest.json")
    if not os.path.isfile(mp):
        raise SystemExit("manifest.json missing")
    with open(mp, encoding="utf-8") as f:
        m = json.load(f)
    if m.get("schema") != 1:
        raise SystemExit("schema must be 1")
    if not TITLE_RE.match(str(m.get("titleId", ""))):
        raise SystemExit("titleId must be 16 hex chars")
    for key in ("name", "version", "engine", "entry"):
        if not m.get(key):
            raise SystemExit("manifest missing field: " + key)
    if not os.path.isfile(os.path.join(root, m["entry"])):
        raise SystemExit("manifest entry file missing: " + m["entry"])
    return m


def pack(root, out):
    validate(root)
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for dirpath, _dirs, files in os.walk(root):
            for name in files:
                full = os.path.join(dirpath, name)
                rel = os.path.relpath(full, root).replace(os.sep, "/")
                z.write(full, rel)
    print("wrote", out, os.path.getsize(out), "bytes")


def make_demo(root, title_id="0100DEAD00000001", name="NXDeck Test Game",
              engine="nxdemo", version="1.0.0"):
    os.makedirs(os.path.join(root, "payload", "data"), exist_ok=True)
    with open(os.path.join(root, "payload", "program.bin"), "wb") as f:
        f.write(b"NXDEMO" + bytes(56))
    with open(os.path.join(root, "payload", "data", "readme.txt"), "w", encoding="utf-8") as f:
        f.write("NXDeck test pack data\nengine=" + engine + "\n")
    for d in ("mods", "RomFS"):
        os.makedirs(os.path.join(root, "payload", d), exist_ok=True)
        with open(os.path.join(root, "payload", d, ".keep"), "w", encoding="utf-8") as f:
            f.write("")
    try:
        from PIL import Image, ImageDraw
        colors = {"nxdemo": (31, 111, 235), "vkdemo": (90, 200, 250), "aottest": (74, 222, 128),
                  "deck": (168, 85, 247)}
        base = colors.get(engine, (31, 111, 235))
        img = Image.new("RGB", (128, 128), (18, 34, 55))
        d = ImageDraw.Draw(img)
        for y in range(128):
            t = y / 127.0
            d.line([(0, y), (128, y)],
                   fill=tuple(int(c * (0.35 + 0.65 * t)) for c in base))
        d.rectangle([14, 14, 114, 114], outline=(255, 255, 255), width=5)
        d.rectangle([46, 46, 82, 82], fill=base)
        img.save(os.path.join(root, "icon.png"))
    except Exception:
        # icon is optional per docs/PACK.md; never fail a pack for it
        pass
    manifest = {
        "schema": 1,
        "titleId": title_id,
        "name": name,
        "version": version,
        "engine": engine,
        "entry": "payload/program.bin",
        "data": "payload/data",
    }
    with open(os.path.join(root, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--dir", help="pack root layout folder")
    ap.add_argument("--out", required=True, help="output .nxpack path")
    ap.add_argument("--demo", action="store_true", help="generate a ready test pack")
    ap.add_argument("--title-id", default="0100DEAD00000001", help="16 hex chars")
    ap.add_argument("--name", default="NXDeck Test Game")
    ap.add_argument("--engine", default="nxdemo", help="engine id routed via nx_engine_ids()")
    args = ap.parse_args()
    if args.demo:
        tmp = tempfile.mkdtemp()
        make_demo(tmp, args.title_id, args.name, args.engine)
        pack(tmp, args.out)
    else:
        if not args.dir:
            raise SystemExit("--dir is required (or use --demo)")
        pack(args.dir, args.out)


if __name__ == "__main__":
    main()
