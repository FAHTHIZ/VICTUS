#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Vendors the CC0 MakeHuman targets used by the MIMIC human generator (engine/human, ADR-0423).

Downloads, from the pinned upstream commit in third_party/makehuman/README.md:
  * every macro target (universal gender/age/muscle/weight, race gender/age, height, proportions
    and breast size/firmness), and
  * the face, head and body detail targets of modeling_modifiers.json (every group except the
    genitals), plus the modifier list,
and writes them gzip -9n compressed (byte-reproducible) under third_party/makehuman/targets.
Also vendors the CC0 "Faceunits 01" asset pack (Mika Suominen; the 52 ARKit face shapes as hm08
targets, ADR-0427) from its pinned zip into third_party/makehuman/faceunits.
Only assets are fetched; no MakeHuman program code is used.

    python3 tools/characters/vendor_makehuman.py [--check]
"""
import argparse
import gzip
import hashlib
import io
import json
import pathlib
import sys
import urllib.request
import zipfile

COMMIT = "a8bc2d54ff0ac92e78ff71431b1023eda42bf482"
RAW = f"https://raw.githubusercontent.com/makehumancommunity/makehuman/{COMMIT}/makehuman/data"
ROOT = pathlib.Path(__file__).resolve().parents[2] / "third_party" / "makehuman"
FACEUNITS_URL = "https://files.makehumancommunity.org/functional/faceunits01.zip"
FACEUNITS_SHA256 = "d113107bd7eb59f3af4df6fc0ec29bfcc593f496d0b336aec14f086a80ce7146"
DETAIL_GROUPS = ("head", "forehead", "eyebrows", "neck", "eyes", "nose", "mouth", "ears", "chin", "cheek",
                 "torso", "hip", "stomach", "buttocks", "pelvis", "armslegs", "breast")
GENDERS = ("female", "male")
AGES = ("baby", "child", "young", "old")
LEVELS = ("min", "average", "max")
RACES = ("african", "asian", "caucasian")


def fetch(path):
    with urllib.request.urlopen(f"{RAW}/{path}") as r:
        return r.read()


def gz(data):
    out = io.BytesIO()
    with gzip.GzipFile(fileobj=out, mode="wb", compresslevel=9, mtime=0, filename="") as f:
        f.write(data)
    return out.getvalue()


def wanted(mods):
    files = []
    for g in GENDERS:
        for a in AGES:
            for m in LEVELS:
                for w in LEVELS:
                    files.append((f"macrodetails/universal-{g}-{a}-{m}muscle-{w}weight.target",
                                  f"universal-{g}-{a}-{m}muscle-{w}weight.target"))
            for r in RACES:
                files.append((f"macrodetails/{r}-{g}-{a}.target", f"{r}-{g}-{a}.target"))
            # Height, proportions and breast macros (ADR-0428): "average" levels have no file;
            # upstream has no baby proportions or breasts and no male breasts.
            for m in LEVELS:
                for w in LEVELS:
                    stem = f"{g}-{a}-{m}muscle-{w}weight"
                    for h in ("min", "max"):
                        files.append((f"macrodetails/height/{stem}-{h}height.target", f"{stem}-{h}height.target"))
                    if a == "baby":
                        continue
                    for pr in ("uncommon", "ideal"):
                        files.append((f"macrodetails/proportions/{stem}-{pr}proportions.target",
                                      f"{stem}-{pr}proportions.target"))
                    if g != "female":
                        continue
                    for c in LEVELS:
                        for f in LEVELS:
                            if c == f == "average":
                                continue
                            files.append((f"breast/{stem}-{c}cup-{f}firmness.target", f"{stem}-{c}cup-{f}firmness.target"))
    for group in mods:
        if group["group"] not in DETAIL_GROUPS:
            continue
        for m in group["modifiers"]:
            if "target" not in m:
                continue
            t = m["target"]
            names = [f"{t}-{m['min']}", f"{t}-{m['max']}"] if "min" in m else [t]
            for n in names:
                files.append((f"{group['group']}/{n}.target", f"{n}.target"))
    return files


def vendor_faceunits(check):
    out = ROOT / "faceunits"
    if (out / "faceunits01.json").exists() and len(list(out.glob("*.target.gz"))) == 52:
        return 0
    if check:
        print("missing faceunits")
        return 1
    with urllib.request.urlopen(FACEUNITS_URL) as r:
        data = r.read()
    if hashlib.sha256(data).hexdigest() != FACEUNITS_SHA256:
        sys.exit("faceunits01.zip: SHA-256 mismatch")
    out.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        meta = json.loads(z.read("packs/faceunits01.json"))
        if any(v.get("license") != "CC0" for v in meta.values()):
            sys.exit("faceunits01: an entry is not CC0")
        (out / "faceunits01.json").write_bytes(z.read("packs/faceunits01.json"))
        for n in z.namelist():
            if n.startswith("targets/faceunits/") and n.endswith(".target"):
                (out / (pathlib.PurePosixPath(n).name + ".gz")).write_bytes(gz(z.read(n)))
    print("wrote faceunits")
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true", help="only report missing files")
    args = ap.parse_args()
    mods_raw = fetch("modifiers/modeling_modifiers.json")
    mods = json.loads(mods_raw)
    out = ROOT / "targets"
    out.mkdir(parents=True, exist_ok=True)
    missing = 0
    for src, dst in wanted(mods):
        p = out / (dst + ".gz")
        if p.exists():
            continue
        missing += 1
        if args.check:
            print("missing", p.name)
            continue
        p.write_bytes(gz(fetch(f"targets/{src}")))
        print("wrote", p.name)
    if not args.check:
        (ROOT / "modeling_modifiers.json").write_bytes(mods_raw)
    missing += vendor_faceunits(args.check)
    return 1 if args.check and missing else 0


if __name__ == "__main__":
    sys.exit(main())
