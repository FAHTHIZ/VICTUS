#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Single source of truth for the Gamut identity mark and wordmark geometry.

The mark is an abstract faceted glass hexagonal cube with a luminous amber, interwoven
(pinwheel) core around a dark central cavity. It contains no letters. Every exported file in
assets/brand/ is generated from the geometry below, so the mark is identical everywhere.

    python3 tools/brand/gamut_mark.py          # write the SVG masters
    python3 tools/brand/gamut_mark.py --png    # also render PNG exports (needs rsvg-convert)

The geometry lives on a 200 x 200 unit grid centred at (100, 100).
"""
from __future__ import annotations

import math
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

C = 100.0
R_OUTER = 96.0   # outer glass hexagon
R_GLASS = 74.0   # inner edge of the glass facets
R_CORE = 58.0    # outer edge of the amber ribbons
R_CAVITY = 30.0  # dark central cavity
TWIST = 22.0     # degrees: how far each ribbon's inner edge leads its outer edge (the interweave)
GLASS_TWIST = 0.0


def f(v: float) -> str:
    s = f"{v:.2f}".rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


def hexpt(r: float, deg: float) -> tuple[float, float]:
    a = math.radians(deg - 90.0)  # pointy-top
    return C + r * math.cos(a), C + r * math.sin(a)


def poly(points) -> str:
    return "M" + " ".join(f"{f(x)} {f(y)}" for x, y in points) + "Z"


def corners(r: float, twist: float = 0.0):
    return [hexpt(r, 60.0 * i + twist) for i in range(6)]


# Facets -----------------------------------------------------------------------------------------
def glass_facets():
    """Six outer facets between the outer hexagon and a slightly twisted inner one, each split in
    two triangles so the glass reads as cut, not flat."""
    o, g = corners(R_OUTER), corners(R_GLASS, GLASS_TWIST)
    out = []
    for i in range(6):
        j = (i + 1) % 6
        out.append(poly([o[i], o[j], g[i]]))
        out.append(poly([o[j], g[j], g[i]]))
    return out


def ribbons():
    """Six ribbon segments. Each segment's inner edge is rotated by TWIST so consecutive segments
    fold over each other like interwoven bands; alternating light/dark faces give the depth."""
    o, n = corners(R_CORE), corners(R_CAVITY, TWIST)
    segs = []
    for i in range(6):
        j = (i + 1) % 6
        segs.append(poly([o[i], o[j], n[j], n[i]]))
    # The fold: a thin bright bevel along each ribbon's leading edge.
    bevels = []
    for i in range(6):
        j = (i + 1) % 6
        lerp = lambda a, b, t: (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)
        bevels.append(poly([o[i], lerp(o[i], o[j], 0.16), lerp(n[i], n[j], 0.16), n[i]]))
    return segs, bevels


def cavity():
    return poly(corners(R_CAVITY, TWIST))


def outline_edges():
    o, g = corners(R_OUTER), corners(R_GLASS, GLASS_TWIST)
    d = poly(o)
    for i in range(6):
        d += f"M{f(o[i][0])} {f(o[i][1])}L{f(g[i][0])} {f(g[i][1])}"
        j = (i + 1) % 6
        d += f"M{f(o[j][0])} {f(o[j][1])}L{f(g[i][0])} {f(g[i][1])}"
    d += poly(g)
    # the cube's three visible edges, meeting behind the core
    for i in (1, 3, 5):
        q = hexpt(R_CORE + 4.0, 60.0 * i)
        d += f"M{f(g[i][0])} {f(g[i][1])}L{f(q[0])} {f(q[1])}"
    return d


RIBBON_FILLS = [AMBER_LIGHT, AMBER_DEEP, AMBER, AMBER_EMBER, AMBER, AMBER_DEEP]
GLASS_FILLS = ["#3A3D45", "#23252B", "#4A4D56", "#1E2025", "#34373F", "#2A2C32"]


def mark_body(uid: str = "gm", glow: bool = True, glass_alpha: float = 0.72) -> str:
    """Full-colour mark as an SVG fragment on the 200-unit grid."""
    facets = glass_facets()
    segs, bevels = ribbons()
    b = [
        "<defs>",
        f'<radialGradient id="{uid}-core" cx="50%" cy="50%" r="50%">'
        f'<stop offset="0" stop-color="{AMBER_LIGHT}" stop-opacity=".95"/>'
        f'<stop offset=".55" stop-color="{AMBER}" stop-opacity=".55"/>'
        f'<stop offset="1" stop-color="{AMBER_DEEP}" stop-opacity="0"/></radialGradient>',
        f'<linearGradient id="{uid}-glass" x1="0" y1="0" x2="1" y2="1">'
        f'<stop offset="0" stop-color="#FFFFFF" stop-opacity=".22"/>'
        f'<stop offset=".5" stop-color="#FFFFFF" stop-opacity=".04"/>'
        f'<stop offset="1" stop-color="#FFFFFF" stop-opacity=".16"/></linearGradient>',
        f'<radialGradient id="{uid}-cav" cx="50%" cy="50%" r="50%">'
        f'<stop offset="0" stop-color="#050506"/><stop offset="1" stop-color="{INK_2}"/></radialGradient>',
    ]
    if glow:
        b.append(f'<filter id="{uid}-blur" x="-30%" y="-30%" width="160%" height="160%">'
                 '<feGaussianBlur stdDeviation="7"/></filter>')
    b.append("</defs>")
    # glass body
    for i, d in enumerate(facets):
        b.append(f'<path d="{d}" fill="{GLASS_FILLS[i // 2]}" fill-opacity="{f(glass_alpha if i % 2 == 0 else glass_alpha * 0.8)}"/>')
    b.append(f'<path d="{poly(corners(R_GLASS, GLASS_TWIST))}" fill="{INK}" fill-opacity=".55"/>')
    # inner glow
    if glow:
        b.append(f'<circle cx="100" cy="100" r="{f(R_CORE + 6)}" fill="url(#{uid}-core)" filter="url(#{uid}-blur)"/>')
    # ribbons
    for i, d in enumerate(segs):
        b.append(f'<path d="{d}" fill="{RIBBON_FILLS[i]}"/>')
    for d in bevels:
        b.append(f'<path d="{d}" fill="{AMBER_LIGHT}" fill-opacity=".55"/>')
    b.append(f'<path d="{cavity()}" fill="url(#{uid}-cav)"/>')
    # glass highlights and edges
    b.append(f'<path d="{poly(corners(R_OUTER))}" fill="url(#{uid}-glass)"/>')
    b.append(f'<path d="{outline_edges()}" fill="none" stroke="#FFFFFF" stroke-opacity=".28" stroke-width="1.2" stroke-linejoin="round"/>')
    b.append(f'<path d="{poly(corners(R_CORE))}" fill="none" stroke="{AMBER_LIGHT}" stroke-opacity=".7" stroke-width="1.2" stroke-linejoin="round"/>')
    return "".join(b)


def mark_mono(colour: str = "currentColor") -> str:
    segs, _ = ribbons()
    b = [f'<path fill="{colour}" fill-rule="evenodd" d="{poly(corners(R_OUTER))}{poly(corners(R_GLASS, GLASS_TWIST))}"/>']
    for i, d in enumerate(segs):
        b.append(f'<path d="{d}" fill="{colour}" fill-opacity="{f(1.0 if i % 2 == 0 else 0.7)}"/>')
    return "".join(b)


def mark_outline(colour: str = "currentColor") -> str:
    segs, _ = ribbons()
    d = outline_edges() + "".join(segs)
    return f'<path d="{d}" fill="none" stroke="{colour}" stroke-width="2.4" stroke-linejoin="round"/>'


def mark_solid(fill: str = AMBER, cut: str = INK) -> str:
    segs, _ = ribbons()
    b = [f'<path d="{poly(corners(R_OUTER))}" fill="{fill}"/>']
    b.append(f'<path d="{poly(corners(R_GLASS, GLASS_TWIST))}" fill="{cut}" fill-opacity=".18"/>')
    for i, d in enumerate(segs):
        b.append(f'<path d="{d}" fill="{cut}" fill-opacity="{f(0.85 if i % 2 == 0 else 0.6)}"/>')
    b.append(f'<path d="{cavity()}" fill="{fill}"/>')
    return "".join(b)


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
    body = place(mark_body("lg"), 0, 0, 64) + wordmark(84, 18, s, col)
    return svg(84 + WORDMARK_W * s, 64, body, px=(int(4 * (84 + WORDMARK_W * s)), 256))


def stacked(dark: bool) -> str:
    col = PAPER if dark else INK
    s = 28 / WORDMARK_H
    w = WORDMARK_W * s
    body = place(mark_body("st"), (w - 96) / 2, 0, 96) + wordmark(0, 116, s, col)
    return svg(w, 144, body, px=(int(w * 4), 576))


def icon(bg: str, uid: str) -> str:
    body = f'<rect width="200" height="200" rx="44" fill="{bg}"/>' + place(mark_body(uid), 20, 20, 160)
    return svg(200, 200, body, px=(512, 512))


def favicon() -> str:
    # small sizes: no blur, stronger glass, slightly tighter crop
    body = place(mark_body("fv", glow=False, glass_alpha=0.95), -8, -8, 216)
    return svg(200, 200, body, px=(32, 32))


def main(render_png: bool) -> None:
    BRAND.mkdir(parents=True, exist_ok=True)
    out = {
        "gamut-mark.svg": svg(200, 200, mark_body(), px=(512, 512)),
        "gamut-mark-flat.svg": svg(200, 200, mark_body("fl", glow=False, glass_alpha=0.95), px=(512, 512)),
        "gamut-mark-mono.svg": svg(200, 200, mark_mono(), px=(512, 512)),
        "gamut-mark-mono-light.svg": svg(200, 200, mark_mono(PAPER), px=(512, 512)),
        "gamut-mark-mono-dark.svg": svg(200, 200, mark_mono(INK), px=(512, 512)),
        "gamut-mark-outline.svg": svg(200, 200, mark_outline(PAPER), px=(512, 512)),
        "gamut-mark-amber-solid.svg": svg(200, 200, mark_solid(), px=(512, 512)),
        "gamut-icon.svg": icon(INK, "ic"),
        "gamut-icon-light.svg": icon("#FFFFFF", "il"),
        "gamut-avatar.svg": svg(200, 200, f'<rect width="200" height="200" fill="{INK}"/>' + place(mark_body("av"), 30, 30, 140), px=(512, 512)),
        "favicon.svg": favicon(),
        "gamut-logo-dark.svg": logo(True),
        "gamut-logo-light.svg": logo(False),
        "gamut-logo-stacked-dark.svg": stacked(True),
        "gamut-logo-stacked-light.svg": stacked(False),
        "gamut-wordmark.svg": svg(WORDMARK_W, WORDMARK_H, wordmark(0, 0, 1, "currentColor"), px=(480, 96)),
    }
    for name, text in out.items():
        (BRAND / name).write_text(text)
    print(f"wrote {len(out)} SVG masters to {BRAND.relative_to(ROOT)}")
    if render_png:
        render()


PNGS = [
    ("gamut-mark.svg", "gamut-mark-1024.png", 1024),
    ("gamut-mark.svg", "gamut-mark-512.png", 512),
    ("gamut-mark.svg", "gamut-mark-256.png", 256),
    ("gamut-icon.svg", "gamut-icon-1024.png", 1024),
    ("gamut-icon.svg", "gamut-icon-512.png", 512),
    ("gamut-icon.svg", "gamut-icon-192.png", 192),
    ("gamut-icon-light.svg", "gamut-icon-light-512.png", 512),
    ("gamut-icon.svg", "apple-touch-icon.png", 180),
    ("gamut-avatar.svg", "gamut-avatar-512.png", 512),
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
    # Studio start-screen mark: 150 px wide, centred on a transparent 160 x 160 canvas.
    tmp = png / "_studio.png"
    subprocess.check_call([exe, "-w", "150", str(BRAND / "gamut-mark.svg"), "-o", str(tmp)])
    try:
        from PIL import Image
        im = Image.open(tmp).convert("RGBA")
        canvas = Image.new("RGBA", (160, 160), (0, 0, 0, 0))
        canvas.paste(im, ((160 - im.width) // 2, (160 - im.height) // 2), im)
        canvas.save(ROOT / "editor" / "data" / "brand" / "gamut_mark.png", optimize=True)
        icon1024 = Image.open(png / "gamut-icon-1024.png").convert("RGBA")
        icon1024.save(BRAND / "gamut.ico", sizes=[(256, 256), (128, 128), (64, 64), (48, 48), (32, 32), (16, 16)])
        fav = Image.open(png / "gamut-icon-192.png").convert("RGBA")
        fav.save(BRAND / "favicon.ico", sizes=[(48, 48), (32, 32), (16, 16)])
    finally:
        tmp.unlink(missing_ok=True)
    print(f"rendered {len(PNGS)} PNGs, the Studio mark and the .ico files")


if __name__ == "__main__":
    main("--png" in sys.argv)
