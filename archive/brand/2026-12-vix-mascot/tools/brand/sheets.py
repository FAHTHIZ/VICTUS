#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build the README hero, the Studio splash and the game splash around the exact Gamut mark.

The layouts follow the "Application examples" on the owner's logo sheet
(assets/brand/source/GAMUT-LOGO-SHEET.png): Engine About Screen (mark, GAMUT, REAL-TIME 3D ENGINE),
Studio Splash (mark over GAMUT STUDIO) and Game Splash (mark over MADE WITH GAMUT). The mark is
the exact artwork cut from the sheet (tools/brand/identity_mark.py), never redrawn. Labels use
the small stroke alphabet below, drawn as paths, so the SVGs need no fonts.

    python3 tools/brand/identity_mark.py && python3 tools/brand/sheets.py --png
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gamut_mark as gm  # noqa: E402  (the exact mark and the wordmark live there)

# Palette from the logo sheet.
INK = gm.INK            # #0A0B0D
INK_2 = gm.INK_2        # #1A1C20
INK_3 = gm.INK_3        # #2B2D33
AMBER = gm.AMBER        # #F7A33A
AMBER_LIGHT = gm.AMBER_LIGHT
PAPER = gm.PAPER
SLATE = "#A3A9B5"
f = gm.f

# Stroke alphabet on a 4 x 6 grid (y down). Each glyph is a list of polylines.
O_ = [(1, 0), (3, 0), (4, 1), (4, 5), (3, 6), (1, 6), (0, 5), (0, 1), (1, 0)]
P_ = [(0, 6), (0, 0), (3, 0), (4, 1), (4, 2), (3, 3), (0, 3)]
GLYPHS: dict[str, list[list[tuple[float, float]]]] = {
    "A": [[(0, 6), (0, 2), (2, 0), (4, 2), (4, 6)], [(0, 3.5), (4, 3.5)]],
    "B": [[(0, 3), (3, 3), (4, 2), (4, 1), (3, 0), (0, 0), (0, 6), (3, 6), (4, 5), (4, 4), (3, 3)]],
    "C": [[(4, 0), (1, 0), (0, 1), (0, 5), (1, 6), (4, 6)]],
    "D": [[(0, 0), (3, 0), (4, 1), (4, 5), (3, 6), (0, 6), (0, 0)]],
    "E": [[(4, 0), (0, 0), (0, 6), (4, 6)], [(0, 3), (3, 3)]],
    "F": [[(4, 0), (0, 0), (0, 6)], [(0, 3), (3, 3)]],
    "G": [[(4, 1), (3, 0), (1, 0), (0, 1), (0, 5), (1, 6), (4, 6), (4, 3), (2, 3)]],
    "H": [[(0, 0), (0, 6)], [(4, 0), (4, 6)], [(0, 3), (4, 3)]],
    "I": [[(1, 0), (3, 0)], [(2, 0), (2, 6)], [(1, 6), (3, 6)]],
    "J": [[(4, 0), (4, 5), (3, 6), (1, 6), (0, 5)]],
    "K": [[(0, 0), (0, 6)], [(4, 0), (0, 3.5)], [(1.4, 2.6), (4, 6)]],
    "L": [[(0, 0), (0, 6), (4, 6)]],
    "M": [[(0, 6), (0, 0), (2, 3), (4, 0), (4, 6)]],
    "N": [[(0, 6), (0, 0), (4, 6), (4, 0)]],
    "O": [O_],
    "P": [P_],
    "Q": [O_, [(2.5, 4.5), (4, 6)]],
    "R": [P_, [(2, 3), (4, 6)]],
    "S": [[(4, 0), (1, 0), (0, 1), (0, 2), (1, 3), (3, 3), (4, 4), (4, 5), (3, 6), (0, 6)]],
    "T": [[(0, 0), (4, 0)], [(2, 0), (2, 6)]],
    "U": [[(0, 0), (0, 5), (1, 6), (3, 6), (4, 5), (4, 0)]],
    "V": [[(0, 0), (2, 6), (4, 0)]],
    "W": [[(0, 0), (1, 6), (2, 3), (3, 6), (4, 0)]],
    "X": [[(0, 0), (4, 6)], [(4, 0), (0, 6)]],
    "Y": [[(0, 0), (2, 3), (4, 0)], [(2, 3), (2, 6)]],
    "Z": [[(0, 0), (4, 0), (0, 6), (4, 6)]],
    "0": [O_],
    "1": [[(1, 1), (2, 0), (2, 6)], [(1, 6), (3, 6)]],
    "2": [[(0, 1), (1, 0), (3, 0), (4, 1), (4, 2), (0, 6), (4, 6)]],
    "3": [[(0, 0), (4, 0), (2, 2.5), (3, 2.5), (4, 3.5), (4, 5), (3, 6), (0, 6)]],
    "4": [[(3, 6), (3, 0), (0, 4), (4, 4)]],
    "5": [[(4, 0), (0, 0), (0, 3), (3, 3), (4, 4), (4, 5), (3, 6), (0, 6)]],
    "6": [[(4, 0), (1, 0), (0, 1), (0, 5), (1, 6), (3, 6), (4, 5), (4, 4), (3, 3), (0, 3)]],
    "7": [[(0, 0), (4, 0), (1.5, 6)]],
    "8": [[(1, 3), (0, 2), (0, 1), (1, 0), (3, 0), (4, 1), (4, 2), (3, 3), (1, 3), (0, 4), (0, 5), (1, 6),
           (3, 6), (4, 5), (4, 4), (3, 3)]],
    "9": [[(4, 3), (1, 3), (0, 2), (0, 1), (1, 0), (3, 0), (4, 1), (4, 5), (3, 6), (0, 6)]],
    "/": [[(0, 6), (4, 0)]],
    "'": [[(2, 0), (2, 1.6)]],
    "-": [[(1, 3), (3, 3)]],
    ".": [[(2, 5.7), (2, 6)]],
    ",": [[(2, 5.4), (1.6, 6.6)]],
    "+": [[(2, 1.5), (2, 4.5)], [(0.5, 3), (3.5, 3)]],
    "#": [[(1, 1), (1, 5)], [(3, 1), (3, 5)], [(0, 2.3), (4, 2.3)], [(0, 3.7), (4, 3.7)]],
    "=": [[(0.5, 2.2), (3.5, 2.2)], [(0.5, 3.8), (3.5, 3.8)]],
    ":": [[(2, 1.8), (2, 2.1)], [(2, 4.9), (2, 5.2)]],
    "(": [[(3, 0), (2, 1), (2, 5), (3, 6)]],
    ")": [[(1, 0), (2, 1), (2, 5), (1, 6)]],
}
ADVANCE, SPACE = 5.6, 3.6


def text_width(s: str, size: float) -> float:
    u = size / 6
    w = sum(SPACE if c == " " else ADVANCE for c in s.upper()) - (ADVANCE - 4)
    return w * u


def label(s: str, x: float, y: float, size: float, colour: str, anchor: str = "start", weight: float = 0.16) -> str:
    """Draw capitals as stroked paths. (x, y) is the top-left (or top-centre / top-right) of the text."""
    u = size / 6
    if anchor == "middle":
        x -= text_width(s, size) / 2
    elif anchor == "end":
        x -= text_width(s, size)
    d = []
    cx = x
    for ch in s.upper():
        if ch == " ":
            cx += SPACE * u
            continue
        for line in GLYPHS[ch]:
            d.append("M" + " L".join(f"{f(cx + px * u)} {f(y + py * u)}" for px, py in line))
        cx += ADVANCE * u
    return (f'<path d="{" ".join(d)}" fill="none" stroke="{colour}" stroke-width="{f(size * weight)}" '
            f'stroke-linecap="round" stroke-linejoin="round"/>')


def mark(x: float, y: float, size: float) -> str:
    """The exact Gamut mark, size x size, top-left at (x, y)."""
    return gm.place(gm.mark_body(), x, y, size)


def wordmark(x: float, y: float, height: float, colour: str) -> str:
    s = height / gm.WORDMARK_H
    return f'<g fill="{colour}" transform="translate({f(x)} {f(y)}) scale({f(s)})">{gm.WORDMARK}</g>'


def wordmark_width(height: float) -> float:
    return gm.WORDMARK_W * height / gm.WORDMARK_H


def svg(w: float, h: float, body: str, title: str, desc: str) -> str:
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{f(w)}" height="{f(h)}" viewBox="0 0 {f(w)} {f(h)}" '
            f'role="img" aria-label="{desc}">\n  <title>{title}</title>\n  {body}\n</svg>\n')


def readme_hero() -> str:
    """README banner, the sheet's Engine About Screen: the mark large, GAMUT, REAL-TIME 3D ENGINE."""
    W, H = 1280, 520
    b = [f'<rect width="{W}" height="{H}" rx="24" fill="{INK}"/>',
         f'<rect x="1" y="1" width="{W - 2}" height="{H - 2}" rx="23" fill="none" stroke="{INK_3}" stroke-width="2"/>']
    b.append(mark(70, 60, 400))
    x = 520
    b.append(wordmark(x, 150, 96, PAPER))
    b.append(label("REAL-TIME 3D ENGINE", x + 4, 272, 30, AMBER, weight=0.17))
    b.append(f'<rect x="{x + 4}" y="330" width="{f(wordmark_width(96) - 4)}" height="2" fill="{INK_3}"/>')
    b.append(label("MAKE A WHOLE GAME, 2D OR 3D, WITHOUT CODE.", x + 4, 362, 17, PAPER))
    b.append(label("THEN GROW INTO LUAU AND C++ ON THE SAME ENGINE.", x + 4, 394, 17, SLATE))
    return svg(W, H, "\n  ".join(b), "Gamut", "The Gamut identity mark beside the GAMUT wordmark, real-time 3D engine")


def splash() -> str:
    """Gamut Studio splash, the sheet's Studio Splash: the mark centred over GAMUT STUDIO."""
    W, H = 1280, 720
    b = [f'<rect width="{W}" height="{H}" fill="{INK}"/>']
    size = 300
    b.append(mark((W - size) / 2, 110, size))
    wh = 54
    ww = wordmark_width(wh)
    gap = 26
    sw = text_width("STUDIO", 46)
    x0 = (W - (ww + gap + sw)) / 2
    b.append(wordmark(x0, 460, wh, PAPER))
    b.append(label("STUDIO", x0 + ww + gap, 464, 46, AMBER, weight=0.19))
    for i in range(4):  # loading bar in four steps (behaviours, visual scripting, Luau, C++)
        fill = AMBER if i < 3 else INK_3
        b.append(f'<rect x="{f(W / 2 - 128 + i * 64)}" y="576" width="56" height="8" rx="2" fill="{fill}"/>')
    b.append(label("OPEN-SOURCE, APACHE-2.0", W - 48, H - 44, 13, SLATE, "end"))
    return svg(W, H, "\n  ".join(b), "Gamut Studio", "Gamut Studio splash screen: the Gamut mark over GAMUT STUDIO")


def game_splash() -> str:
    """Startup card for exported games, the sheet's Game Splash: the mark over MADE WITH GAMUT."""
    W, H = 1280, 720
    b = [f'<rect width="{W}" height="{H}" fill="{INK}"/>']
    size = 260
    b.append(mark((W - size) / 2, 170, size))
    b.append(label("MADE WITH", W / 2, 470, 20, SLATE, "middle"))
    wh = 40
    b.append(wordmark((W - wordmark_width(wh)) / 2, 506, wh, PAPER))
    return svg(W, H, "\n  ".join(b), "Made with Gamut", "Made with Gamut: the Gamut mark over the wordmark")


def main() -> None:
    root = Path(__file__).resolve().parents[2]
    brand = root / "assets/brand"
    (brand / "studio-splash.svg").write_text(splash(), encoding="utf-8")
    (brand / "game-splash.svg").write_text(game_splash(), encoding="utf-8")
    (brand / "readme-hero.svg").write_text(readme_hero(), encoding="utf-8")
    if "--png" in sys.argv:
        render(root)


# PNG renders committed next to the SVGs (width in px). Uses rsvg-convert when present, else cairosvg.
RENDERS = [
    ("assets/brand/studio-splash.svg", "assets/brand/png/studio-splash.png", 1280),
    ("assets/brand/game-splash.svg", "assets/brand/png/game-splash.png", 1280),
    ("assets/brand/readme-hero.svg", "assets/brand/png/readme-hero.png", 1280),
]


def render(root: Path) -> None:
    import shutil
    import subprocess
    for src, dst, width in RENDERS:
        if shutil.which("rsvg-convert"):
            subprocess.run(["rsvg-convert", "-w", str(width), str(root / src), "-o", str(root / dst)], check=True)
        else:
            import cairosvg  # type: ignore[import-not-found]
            cairosvg.svg2png(url=str(root / src), write_to=str(root / dst), output_width=width)


if __name__ == "__main__":
    main()
