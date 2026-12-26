#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Regenerates engine/player/src/gamut_icon_png.inc, the player's default window icon, from
assets/brand/png/gamut-icon-192.png. Run it after tools/brand/build.py."""
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[2]


def main() -> None:
    data = (ROOT / "assets/brand/png/gamut-icon-192.png").read_bytes()
    lines = [", ".join(f"0x{b:02x}" for b in data[i:i + 16]) for i in range(0, len(data), 16)]
    (ROOT / "engine/player/src/gamut_icon_png.inc").write_text(
        "// SPDX-License-Identifier: Apache-2.0\n"
        "// Generated from assets/brand/png/gamut-icon-192.png (the default window icon, ADR-0433).\n"
        "// Regenerate: python3 tools/brand/embed_icon.py\n" + ",\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
