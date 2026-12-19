#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Regenerates engine/player/src/victus_icon_png.inc (the default window icon, ADR-0433) and
assets/brand/victus.ico (the Windows executable icon) from the brand PNGs."""
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[2]


def main() -> None:
    data = (ROOT / "assets/brand/png/victus-icon-192.png").read_bytes()
    lines = [", ".join(f"0x{b:02x}" for b in data[i:i + 16]) for i in range(0, len(data), 16)]
    (ROOT / "engine/player/src/victus_icon_png.inc").write_text(
        "// SPDX-License-Identifier: Apache-2.0\n"
        "// Generated from assets/brand/png/victus-icon-192.png (the default window icon, ADR-0433).\n"
        "// Regenerate: python3 tools/brand/embed_icon.py\n" + ",\n".join(lines) + "\n")
    try:
        from PIL import Image
    except ImportError:
        print("Pillow not installed: victus.ico not regenerated")
        return
    src = Image.open(ROOT / "assets/brand/png/victus-icon-1024.png").convert("RGBA")
    src.save(ROOT / "assets/brand/victus.ico", sizes=[(256, 256), (128, 128), (64, 64), (48, 48), (32, 32), (16, 16)])


if __name__ == "__main__":
    main()
