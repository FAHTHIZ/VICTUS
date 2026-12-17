#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Validate the first-party vegetation pack and its VICTUS Asset Store entries."""
from __future__ import annotations

import json
import math
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PACK_ROOT = ROOT / "library" / "vegetation"
PACK_FILE = PACK_ROOT / "catalogue.json"
STORE_FILE = ROOT / "library" / "catalogue.json"


def fail(message: str) -> None:
    raise SystemExit(f"vegetation validation: {message}")


def safe_file(base: Path, relative: str) -> Path:
    rel = Path(relative)
    if not relative or rel.is_absolute() or ".." in rel.parts:
        fail(f"unsafe asset path: {relative!r}")
    path = (base / rel).resolve()
    if not path.is_relative_to(base.resolve()):
        fail(f"asset path escapes its library folder: {relative!r}")
    if not path.is_file():
        fail(f"missing asset file: {path.relative_to(ROOT)}")
    return path


def validate_obj(path: Path) -> int:
    vertices: list[tuple[float, float, float]] = []
    triangles = 0
    for line_no, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.partition("#")[0].strip()
        if not line:
            continue
        fields = line.split()
        if fields[0] == "v":
            if len(fields) < 4:
                fail(f"{path.relative_to(ROOT)}:{line_no}: vertex needs x y z")
            try:
                xyz = tuple(float(v) for v in fields[1:4])
            except ValueError:
                fail(f"{path.relative_to(ROOT)}:{line_no}: invalid vertex")
            if not all(math.isfinite(v) for v in xyz):
                fail(f"{path.relative_to(ROOT)}:{line_no}: non-finite vertex")
            vertices.append(xyz)
        elif fields[0] == "f":
            if len(fields) < 4:
                fail(f"{path.relative_to(ROOT)}:{line_no}: face needs at least three vertices")
            for token in fields[1:]:
                try:
                    index = int(token.split("/", 1)[0])
                except ValueError:
                    fail(f"{path.relative_to(ROOT)}:{line_no}: invalid face index {token!r}")
                if index == 0 or (index > 0 and index > len(vertices)) or (index < 0 and -index > len(vertices)):
                    fail(f"{path.relative_to(ROOT)}:{line_no}: face index out of range: {index}")
            triangles += len(fields) - 3
    if len(vertices) < 3 or triangles < 1:
        fail(f"{path.relative_to(ROOT)}: OBJ has no usable triangle geometry")
    return triangles


def validate_svg(path: Path) -> None:
    try:
        root = ET.parse(path).getroot()
    except ET.ParseError as exc:
        fail(f"{path.relative_to(ROOT)}: invalid SVG: {exc}")
    if root.tag.rsplit("}", 1)[-1] != "svg":
        fail(f"{path.relative_to(ROOT)}: root element is not svg")
    if root.find(".//{*}script") is not None:
        fail(f"{path.relative_to(ROOT)}: scripts are not allowed in library SVGs")
    for node in root.iter():
        for key, value in node.attrib.items():
            if key.rsplit("}", 1)[-1] == "href" and ("://" in value or value.startswith("data:")):
                fail(f"{path.relative_to(ROOT)}: external or embedded href is not allowed")
            if "url(" in value and "url(#" not in value:
                fail(f"{path.relative_to(ROOT)}: external CSS URL is not allowed")


def main() -> int:
    try:
        pack = json.loads(PACK_FILE.read_text(encoding="utf-8"))
        store = json.loads(STORE_FILE.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        fail(f"cannot read catalogues: {exc}")
    if pack.get("format") != "victus-vegetation-pack" or pack.get("version") != 1:
        fail("unsupported vegetation catalogue format/version")
    if store.get("format") != "victus-library":
        fail("first-party Asset Store catalogue has an unexpected format")

    seen: set[str] = set()
    store_assets = {item.get("id"): item for item in store.get("assets", [])}
    checked_models = checked_cards = 0
    for asset in pack.get("assets", []):
        asset_id = asset.get("id", "")
        if not asset_id or asset_id in seen:
            fail(f"missing or duplicate species asset id: {asset_id!r}")
        seen.add(asset_id)
        if asset.get("licence") != "CC0-1.0":
            fail(f"{asset_id}: starter pack assets must declare CC0-1.0")
        relative = asset.get("file", "")
        fmt = asset.get("format", "").lower()
        path = safe_file(PACK_ROOT, relative)
        if fmt == "obj" and asset.get("type") == "model":
            if validate_obj(path) <= 0:
                fail(f"{asset_id}: OBJ has no triangles")
            store_entry = store_assets.get(asset_id)
            if not store_entry or store_entry.get("type") != "model":
                fail(f"{asset_id}: OBJ model is missing from the first-party Asset Store catalogue")
            expected = f"vegetation/{relative}"
            store_paths = [f.get("path") for f in store_entry.get("files", [])]
            if expected not in store_paths:
                fail(f"{asset_id}: Asset Store catalogue does not reference {expected}")
            if store_entry.get("licence") != "CC0-1.0":
                fail(f"{asset_id}: Asset Store licence does not match the source pack")
            checked_models += 1
        elif fmt == "svg" and asset.get("type") == "sprite-source":
            validate_svg(path)
            checked_cards += 1
        else:
            fail(f"{asset_id}: unsupported type/format combination {asset.get('type')!r}/{fmt!r}")
    if checked_models < 1 or checked_cards < 1:
        fail("expected at least one OBJ model and one SVG card source")
    print(f"vegetation assets OK: {checked_models} OBJ models, {checked_cards} SVG card sources")
    return 0


if __name__ == "__main__":
    sys.exit(main())
