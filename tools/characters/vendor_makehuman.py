#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Vendors the CC0 MakeHuman targets used by the MIMIC human generator (engine/human, ADR-0423).

Downloads, from the pinned upstream commit in third_party/makehuman/README.md:
  * every macro target (universal gender/age/muscle/weight and race gender/age), and
  * the face, head and body detail targets of modeling_modifiers.json (every group except the
    macro-dependent BreastSize/Height/BodyProportions modifiers and genitals), plus the modifier list,
and writes them gzip -9n compressed (byte-reproducible) under third_party/makehuman/targets.
Only assets are fetched; no MakeHuman program code is used.

    python3 tools/characters/vendor_makehuman.py [--check]
"""
import argparse
import gzip
import io
import json
import pathlib
import sys
import urllib.request

COMMIT = "a8bc2d54ff0ac92e78ff71431b1023eda42bf482"
RAW = f"https://raw.githubusercontent.com/makehumancommunity/makehuman/{COMMIT}/makehuman/data"
ROOT = pathlib.Path(__file__).resolve().parents[2] / "third_party" / "makehuman"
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
    return 1 if args.check and missing else 0


if __name__ == "__main__":
    sys.exit(main())
