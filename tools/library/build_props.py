#!/usr/bin/env python3
"""Build the VICTUS Library prop pack: procedural PBR textures + Blender-modelled, animated props.

    python3 tools/library/build_props.py                 # all props, with Cycles previews
    python3 tools/library/build_props.py door_vault,gate_iron
    python3 tools/library/build_props.py --no-previews   # reuse existing preview PNGs
    python3 tools/library/build_props.py --catalogue-only OUT_DIR   # merge an existing Blender output

Pipeline:
  1. textures.py writes tileable 512 px base/normal/ORM sets to a temp dir.
  2. blender_props.py (Blender 4.2+ / 5.x, headless) models each prop, bakes NLA clips, exports a
     GLB with embedded textures and renders a preview.
  3. This script copies GLB/PNG into library/props/ and merges one catalogue entry per prop into
     library/catalogue.json (animation entries are kept).
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
PROPS_DIR = os.path.join(ROOT, "library", "props")
sys.path.insert(0, HERE)
from build_library import _load_catalogue, _save_catalogue  # noqa: E402


def catalogue_entry(m, data, preview):
    clips = sorted(m.get("clips", []), key=lambda c: c["name"])
    entry = {
        "id": f"victus_prop_{m['id']}",
        "name": m["name"],
        "type": "model",
        "category": m["category"],
        "description": m["description"],
        "tags": m["tags"],
        "author": "VICTUS",
        "licence": "CC0-1.0",
        "files": [{"path": f"props/victus_prop_{m['id']}.glb", "bytes": len(data),
                   "md5": hashlib.md5(data).hexdigest(), "sha256": hashlib.sha256(data).hexdigest()}],
        "preview": preview,
        "clips": [c["name"] for c in clips],
        "clipCount": len(clips),
        "triangles": m["triangles"],
        "materials": m.get("materials", []),
        "sockets": m.get("sockets", []),
        "size": m.get("size"),
    }
    if clips:
        entry["seconds"] = round(sum(c["seconds"] for c in clips), 2)
    return entry


def merge(out):
    with open(os.path.join(out, "props_manifest.json")) as fh:
        manifest = json.load(fh)
    os.makedirs(PROPS_DIR, exist_ok=True)
    cat = _load_catalogue()
    by_id = {a["id"]: a for a in cat["assets"]}
    for m in manifest:
        base = f"victus_prop_{m['id']}"
        glb = os.path.join(out, base + ".glb")
        if not os.path.exists(glb):
            continue
        shutil.copyfile(glb, os.path.join(PROPS_DIR, base + ".glb"))
        png = os.path.join(out, base + ".png")
        if os.path.exists(png):
            shutil.copyfile(png, os.path.join(PROPS_DIR, base + ".png"))
        with open(os.path.join(PROPS_DIR, base + ".glb"), "rb") as fh:
            data = fh.read()
        preview = f"props/{base}.png" if os.path.exists(os.path.join(PROPS_DIR, base + ".png")) else None
        by_id[base] = catalogue_entry(m, data, preview)
        print(f"  {base}: {m['triangles']} tris, {len(m.get('clips', []))} clips, {len(data) // 1024} KB")
    cat["assets"] = list(by_id.values())
    _save_catalogue(cat)
    print(f"catalogue: {len(cat['assets'])} assets")


def main(argv):
    if argv[:1] == ["--catalogue-only"]:
        merge(argv[1])
        return 0
    blender = shutil.which("blender")
    if not blender:
        print("blender not found on PATH", file=sys.stderr)
        return 1
    with tempfile.TemporaryDirectory() as tmp:
        tex, out = os.path.join(tmp, "tex"), os.path.join(tmp, "out")
        os.makedirs(out)
        subprocess.check_call([sys.executable, os.path.join(HERE, "textures.py"), tex])
        subprocess.check_call([blender, "-b", "--factory-startup", "--python",
                               os.path.join(HERE, "blender_props.py"), "--", tex, out] + argv)
        merge(out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
