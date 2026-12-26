#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Single source of truth for the Gamut identity mark and wordmark geometry.

The mark itself is the owner's artwork, extracted pixel for pixel from
assets/brand/source/GAMUT-LOGO-SHEET.png by tools/brand/identity_mark.py (it is never redrawn).
This module composes that exact mark with the GAMUT wordmark into the lockups:

    python3 tools/brand/identity_mark.py       # cut the mark and its variants from the sheet
    python3 tools/brand/gamut_mark.py --png    # write the lockup SVGs and PNGs (needs rsvg-convert)

Fragments are placed on a 200 x 200 unit grid.
"""
from __future__ import annotations

import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BRAND = ROOT / "assets" / "brand"

# Palette from the approved logo sheet.
INK = "#0A0B0D"
INK_2 = "#1A1C20"
INK_3 = "#2B2D33"
AMBER = "#F7A33A"
AMBER_LIGHT = "#FFC766"
AMBER_DEEP = "#D9661A"
AMBER_EMBER = "#9C3F0E"
PAPER = "#F4F1EC"

IDENTITY = BRAND / "identity"
_CACHE: dict[tuple[str, int], str] = {}


def _data_uri(name: str, px: int) -> str:
    """The exact mark, cut from the owner's sheet by identity_mark.py, as a PNG data URI."""
    key = (name, px)
    if key not in _CACHE:
        import base64
        import io
        from PIL import Image
        src = IDENTITY / name
        if not src.exists():
            sys.exit(f"{src} missing: run python3 tools/brand/identity_mark.py first")
        im = Image.open(src).convert("RGBA").resize((px, px), Image.LANCZOS)
        buf = io.BytesIO()
        im.save(buf, "PNG", optimize=True)
        _CACHE[key] = "data:image/png;base64," + base64.b64encode(buf.getvalue()).decode()
    return _CACHE[key]


def _image(name: str, px: int = 512) -> str:
    return f'<image width="200" height="200" href="{_data_uri(name, px)}"/>'


def f(v: float) -> str:
    s = f"{v:.2f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


# The mark is never redrawn: every fragment below embeds the exact artwork from the sheet on the
# 200-unit grid (the signatures are kept so lockups and sheets.py compose it as before).
def mark_body(uid: str = "gm", glow: bool = True, glass_alpha: float = 0.72) -> str:
    del uid, glow, glass_alpha
    return _image("gamut_identitymark_transparent.png")


def mark_on_light(uid: str = "ml") -> str:
    del uid
    return _image("gamut_identitymark_light_transparent.png")


def mark_mono(colour: str = "currentColor") -> str:
    light = colour.upper() in (PAPER, "#FFFFFF", "CURRENTCOLOR")
    return _image("gamut_mark_mono_light.png" if light else "gamut_mark_mono_dark.png", 256)


def mark_outline(colour: str = "currentColor") -> str:
    del colour
    return _image("gamut_mark_outline.png", 256)


def mark_solid(fill: str = AMBER, cut: str = INK) -> str:
    del fill, cut
    return _image("gamut_mark_amber_solid.png", 256)


# Wordmark: GAMUT on a 24-unit cap height, 5-unit strokes, 45-degree corners (120 x 24) -----------
WORDMARK = (
    '<path d="M5 0h15v5H7L5 7v10l2 2h8v-4h-5v-5h10v14H5l-5-5V5z"/>'
    '<path fill-rule="evenodd" d="M29 0h10l5 5v19h-5v-9H29v9h-5V5zM31 5h6l2 2v3H29V7z"/>'
    '<path d="M48 0h6l6 8 6-8h6v24h-5V8l-7 8.5L53 8v16h-5z"/>'
    '<path d="M76 0h5v17l2 2h6l2-2V0h5v19l-5 5H81l-5-5z"/>'
    '<path d="M100 0h20v5h-7.5v19h-5V5H100z"/>'
)
WORDMARK_W, WORDMARK_H = 120.0, 24.0


def svg(w: float, h: float, body: str, title: str = "Gamut", vb: str | None = None,
        px: tuple[int, int] | None = None) -> str:
    vb = vb or f"0 0 {f(w)} {f(h)}"
    pw, ph = px or (int(w), int(h))
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{vb}" width="{pw}" height="{ph}" '
            f'role="img" aria-label="{title}"><title>{title}</title>{body}</svg>\n')


def place(body: str, x: float, y: float, size: float) -> str:
    """Place a 200-unit mark fragment at (x, y) with the given side length."""
    return f'<g transform="translate({f(x)} {f(y)}) scale({f(size / 200.0)})">{body}</g>'


def wordmark(x: float, y: float, s: float, colour: str) -> str:
    return f'<g fill="{colour}" transform="translate({f(x)} {f(y)}) scale({f(s)})">{WORDMARK}</g>'


def logo(dark: bool) -> str:
    # mark 64 tall, wordmark 28 tall, 16 gap
    col = PAPER if dark else INK
    s = 28 / WORDMARK_H
    body = place(mark_body("lg") if dark else mark_on_light(), 0, 0, 64) + wordmark(84, 18, s, col)
    w = 84 + WORDMARK_W * s + 6  # 6 units of clear space after the T
    return svg(w, 64, body, px=(int(4 * w), 256))


def stacked(dark: bool) -> str:
    col = PAPER if dark else INK
    s = 28 / WORDMARK_H
    w = WORDMARK_W * s
    body = place(mark_body("st") if dark else mark_on_light(), (w - 96) / 2, 0, 96) + wordmark(0, 116, s, col)
    return svg(w, 144, body, px=(int(w * 4), 576))


def icon(bg: str, uid: str) -> str:
    body = f'<rect width="200" height="200" rx="44" fill="{bg}"/>' + place(mark_body(uid), 20, 20, 160)
    return svg(200, 200, body, px=(512, 512))


def favicon() -> str:
    # small sizes: no blur, stronger glass, slightly tighter crop
    body = place(mark_body("fv", glow=False, glass_alpha=0.95), -8, -8, 216)
    return svg(200, 200, body, px=(32, 32))


def social_preview(w: int = 1280, h: int = 640) -> str:
    """Repository social preview / website og image: the exact mark, the wordmark and the four ways to build."""
    sx = w / 1280.0
    s = 28 / WORDMARK_H
    steps = [("Behaviours", INK_3, PAPER, 432, 56, 230), ("Visual scripting", "#3A2A1F", PAPER, 416, 72, 230),
             ("Luau", "#6B3E14", PAPER, 400, 88, 230), ("C++ and native plugins", AMBER, INK, 384, 104, 302)]
    x = 120
    blocks = []
    for label, fill, ink, y, hh, ww in steps:
        blocks.append(f'<rect x="{x}" y="{y}" width="{ww}" height="{hh}" rx="6" fill="{fill}"/>'
                      f'<text x="{x + 22}" y="467" fill="{ink}">{label}</text>')
        x += ww + 16
    body = (f'<rect width="1280" height="640" fill="{INK}"/><rect y="584" width="1280" height="56" fill="{INK_2}"/>'
            + place(mark_body("sp"), 112, 72, 152) + wordmark(296, 112, s * 2.6, PAPER)
            + '<g font-family="Noto Sans, Lato, Helvetica, Arial, sans-serif">'
            f'<text x="120" y="296" fill="{PAPER}" font-size="40" font-weight="600">One engine, from no-code to native C++.</text>'
            '<text x="120" y="344" fill="#A3A9B5" font-size="26">Open-source C++20 game engine and editor for 2D, 3D and 2.5D games.</text>'
            '<g font-size="21" font-weight="600">' + "".join(blocks) + "</g>"
            '<text x="120" y="620" fill="#7D8390" font-size="20">github.com/FenXtD/gamut</text>'
            '<text x="1160" y="620" fill="#7D8390" font-size="20" text-anchor="end">Apache-2.0</text></g>')
    del sx
    return svg(1280, 640, body, title="Gamut", px=(w, h))


def main(render_png: bool) -> None:
    BRAND.mkdir(parents=True, exist_ok=True)
    out = {
        "gamut-mark-flat.svg": svg(200, 200, mark_body(), px=(512, 512)),
        "gamut-mark-mono.svg": svg(200, 200, mark_mono(), px=(512, 512)),
        "gamut-avatar.svg": svg(200, 200, f'<rect width="200" height="200" fill="{INK}"/>' + place(mark_body("av"), 20, 20, 160), px=(512, 512)),
        "gamut-logo-dark.svg": logo(True),
        "gamut-logo-light.svg": logo(False),
        "gamut-logo-stacked-dark.svg": stacked(True),
        "gamut-logo-stacked-light.svg": stacked(False),
        "social-preview.svg": social_preview(),
        "gamut-wordmark.svg": svg(WORDMARK_W, WORDMARK_H, wordmark(0, 0, 1, "currentColor"), px=(480, 96)),
    }
    for name, text in out.items():
        (BRAND / name).write_text(text)
    print(f"wrote {len(out)} SVG masters to {BRAND.relative_to(ROOT)}")
    if render_png:
        render()


PNGS = [
    ("gamut-logo-dark.svg", "gamut-logo-dark.png", 1024),
    ("gamut-logo-light.svg", "gamut-logo-light.png", 1024),
    ("gamut-logo-stacked-dark.svg", "gamut-logo-stacked-dark.png", 640),
    ("gamut-logo-stacked-light.svg", "gamut-logo-stacked-light.png", 640),
]


def render() -> None:
    exe = shutil.which("rsvg-convert")
    if not exe:
        sys.exit("rsvg-convert not found (apt install librsvg2-bin)")
    png = BRAND / "png"
    png.mkdir(exist_ok=True)
    for src, dst, w in PNGS:
        subprocess.check_call([exe, "-w", str(w), str(BRAND / src), "-o", str(png / dst)])
    subprocess.check_call([exe, "-w", "1280", "-h", "640", str(BRAND / "social-preview.svg"), "-o", str(BRAND / "social-preview.png")])
    from PIL import Image
    og = Image.open(BRAND / "social-preview.png").convert("RGB").resize((1200, 600), Image.LANCZOS)
    canvas = Image.new("RGB", (1200, 630), (10, 11, 13))
    canvas.paste(og, (0, 15))
    web = ROOT / "website/assets/img"
    if web.is_dir():
        canvas.save(web / "og.jpg", quality=90)
    print(f"rendered {len(PNGS)} lockup PNGs (mark, icon and favicon files come from identity_mark.py)")


if __name__ == "__main__":
    main("--png" in sys.argv)
