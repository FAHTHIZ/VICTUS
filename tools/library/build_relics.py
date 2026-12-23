#!/usr/bin/env python3
"""Builds the MIMIC relics (ADR-0674) into the Gamut Library.

A relic is a finished MIMIC character -- an embedded .gbody recipe plus a relic-local outfit --
exported as one skinned glTF with its face shapes, the body pose clips and a "Pose_Display" clip.

    python3 tools/library/build_relics.py              # build every relic, preview and catalogue entry
    python3 tools/library/build_relics.py --no-preview
    python3 tools/library/build_relics.py --build build/rel --size 1024

Needs a configured release build (`cmake --build build/rel --target gamut_anatomy`).
"""
from __future__ import annotations

import argparse
import glob
import hashlib
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)

from build_library import _compress_png, _load_catalogue, _save_catalogue  # noqa: E402

RELICS = {
    "nova": {
        "name": "Nova",
        "description": ("Original CC0 MIMIC relic: a stylised cyber-street heroine with a black glossy bob, "
                        "winged liner, wire glasses, choker, chain necklace and earrings, a cropped "
                        "leather jacket with VICTUS patch, halter top with strap harness, low-rise leather "
                        "pants and fingerless gloves. One skinned glTF (MIMIC skeleton) with face shapes, "
                        "body pose clips and Pose_Display; generated from an embedded .gbody recipe."),
        "tags": ["relic", "character", "mimic", "humanoid", "female", "rigged", "skinned", "leather",
                 "cyberpunk", "face-shapes"],
    },
}


def _run(cmd, **kw):
    print("+", " ".join(cmd), flush=True)
    return subprocess.run(cmd, check=True, cwd=ROOT, **kw)


def _tool(build, src, out):
    libs = [os.path.join(build, "engine", "anatomy", "libgamut_anatomy.a")]
    libs += sorted(glob.glob(os.path.join(build, "engine", "core", "*.a")))
    _run(["g++", "-std=c++23", "-O2", "-pthread", "-Iengine/anatomy/include", "-Iengine/core/include",
          src, *libs, "-o", out])
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--build", default=os.path.join(ROOT, "build", "rel"))
    ap.add_argument("--size", type=int, default=1024, help="texture size of the exported relic")
    ap.add_argument("--no-preview", action="store_true")
    ap.add_argument("relics", nargs="*", default=list(RELICS))
    args = ap.parse_args(argv)

    _run(["cmake", "--build", args.build, "--target", "gamut_anatomy", "-j2"])
    tmp = os.path.join(args.build, "relics")
    os.makedirs(tmp, exist_ok=True)
    make = _tool(args.build, "tools/anatomy/relics/make_relic.cpp", os.path.join(tmp, "make_relic"))
    look = None if args.no_preview else _tool(args.build, "tools/anatomy/review/mimic_look.cpp",
                                              os.path.join(tmp, "mimic_look"))
    out_dir = os.path.join(ROOT, "library", "relics")
    os.makedirs(out_dir, exist_ok=True)
    cat = _load_catalogue()
    for rid in args.relics:
        meta = RELICS[rid]
        aid = f"gamut_relic_{rid}"
        glb = os.path.join(out_dir, aid + ".glb")
        info = json.loads(_run([make, rid, glb, str(args.size)], capture_output=True, text=True).stdout)
        preview = None
        png = os.path.join(out_dir, aid + ".png")
        if look:
            pnm = os.path.join(tmp, aid + ".pnm")
            _run([look, pnm, f"relic={rid}", "pose=relic", "corr=0", "bg=city", "light=portrait", "dist=1.6",
                  "ty=-0.22", "yaw=-8", "pitch=2", "w=480", "h=600", "ss=2", f"size={args.size}"])
            from PIL import Image
            Image.open(pnm).convert("RGB").save(png)
            _compress_png(png)
        if os.path.exists(png):
            preview = os.path.relpath(png, os.path.join(ROOT, "library"))
        with open(glb, "rb") as fh:
            data = fh.read()
        entry = {
            "id": aid, "name": meta["name"], "type": "model", "category": "Relics",
            "description": meta["description"], "tags": meta["tags"], "author": "Gamut", "licence": "CC0-1.0",
            "files": [{"path": os.path.relpath(glb, os.path.join(ROOT, "library")), "bytes": len(data),
                       "md5": hashlib.md5(data).hexdigest(), "sha256": hashlib.sha256(data).hexdigest()}],
            "triangles": info["triangles"], "vertices": info["vertices"], "textures": info["textures"],
        }
        if preview:
            entry["preview"] = preview
        if "clips" in info:
            entry["clips"] = info["clips"]
        cat["assets"] = [a for a in cat["assets"] if a["id"] != aid] + [entry]
        print(f"{aid}: {len(data) / 1e6:.2f} MB, {info['triangles']} triangles")
    _save_catalogue(cat)
    return 0


if __name__ == "__main__":
    sys.exit(main())
