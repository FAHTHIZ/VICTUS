#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build the Vix character sheet, do/don't panel, logo lockups, Studio splash and README hero.

All output is plain SVG with no fonts: labels use the small stroke alphabet below, drawn as paths,
with the same 45-degree corners as the wordmark. Run from the repository root after vix.py:

    python3 tools/brand/sheets.py
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import vix  # noqa: E402
from vix import (EMBER, DEEP_EMBER, GRAPHITE, INK, ORANGE, PAPER, SIGNAL, SLATE, f)  # noqa: E402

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


def nested(inner: str, x: float, y: float, size: float, uid: str, box: int = 512) -> str:
    return (f'<svg x="{f(x)}" y="{f(y)}" width="{f(size)}" height="{f(size)}" viewBox="0 0 {box} {box}">'
            f'{vix.defs(uid)}{inner}</svg>')


MARK = (f'<path fill="{ORANGE}" d="{vix.MARK_STEPS}"/><path fill="{EMBER}" d="{vix.MARK_DEPTH}"/>'
        f'<path fill="{DEEP_EMBER}" d="{vix.MARK_BOTTOM}"/><path fill="{ORANGE}" d="{vix.MARK_SLAB}"/>')
WORDMARK = ('<path d="M0 0h5.5L10 14.9 14.5 0H20l-7.25 24h-5.5z"/><path d="M24 0h5v24h-5z"/>'
            '<path d="M38 0h13v5H40l-2 2v10l2 2h11v5H38l-5-5V5z"/><path d="M54 0h20v5h-7.5v19h-5V5H54z"/>'
            '<path d="M77 0h5v17l2 2h6l2-2V0h5v19l-5 5H82l-5-5z"/>'
            '<path d="M106 0h13v5h-11l-2 2v2.5h8l5 5V19l-5 5h-13v-5h11l2-2v-2.5h-8l-5-5V5z"/>')
WORD_W, WORD_H = 119.0, 24.0
INK_TEXT = "#16181D"


def mark(x: float, y: float, s: float) -> str:
    return f'<g transform="translate({f(x)} {f(y)}) scale({f(s)})">{MARK}</g>'


def wordmark(x: float, y: float, s: float, colour: str) -> str:
    return f'<g fill="{colour}" transform="translate({f(x)} {f(y)}) scale({f(s)})">{WORDMARK}</g>'


def logo(x: float, y: float, h: float, colour: str) -> str:
    """Horizontal logo exactly as in victus-logo-*.svg (173 x 32 units), scaled to height h."""
    s = h / 32
    return (f'<g transform="translate({f(x)} {f(y)}) scale({f(s)})"><g transform="scale(.82)">{MARK}</g>'
            f'<g fill="{colour}" transform="translate(53 2.75)">{WORDMARK}</g></g>')


def svg(w: float, h: float, body: str, title: str, desc: str) -> str:
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{f(w)}" height="{f(h)}" viewBox="0 0 {f(w)} {f(h)}" '
            f'role="img" aria-label="{desc}">\n  <title>{title}</title>\n  {body}\n</svg>\n')


# --- character sheet -----------------------------------------------------------------------------

def character_sheet() -> str:
    W, H = 1800, 1360
    b = [f'<rect width="{W}" height="{H}" fill="{PAPER}"/>']
    # header
    b.append(mark(64, 52, 1.7))
    b.append(label("VIX", 170, 54, 48, INK_TEXT, weight=0.18))
    b.append(label("THE VICTUS MASCOT - CHARACTER SHEET", 172, 120, 18, SLATE_DARK))
    b.append(label("FINS = THE TWO ARMS OF THE V", W - 64, 62, 18, INK_TEXT, "end"))
    b.append(label("4 STEPS (2D) + 1 SOLID SLAB (3D)", W - 64, 96, 18, SLATE_DARK, "end"))
    b.append(f'<path d="M64 160 H{W - 64}" stroke="{INK}" stroke-opacity="0.15" stroke-width="2"/>')
    # row 1: turnaround + small
    y1, cs = 190, 400
    views = [("FRONT", vix.front("neutral", "a")), ("THREE-QUARTER", vix.three_quarter("b")), ("SIDE", vix.side("c"))]
    for i, (name, inner) in enumerate(views):
        x = 64 + i * 420
        b.append(f'<rect x="{x}" y="{y1}" width="{cs}" height="{cs + 50}" rx="18" fill="#FFFFFF" fill-opacity="0.6"/>')
        b.append(nested(inner, x, y1 + 6, cs, "abc"[i]))
        b.append(label(name, x + cs / 2, y1 + cs + 14, 20, INK_TEXT, "middle"))
    # small sizes
    x = 64 + 3 * 420
    w = W - 64 - x
    b.append(f'<rect x="{x}" y="{y1}" width="{w}" height="{cs + 50}" rx="18" fill="{INK}"/>')
    small = vix.small("s")
    sx = x + 28
    for sz in (64, 48, 32, 24, 16):
        b.append(nested(small, sx, y1 + 150 - sz / 2, sz, f"s{sz}"))
        b.append(label(str(sz), sx + sz / 2, y1 + 200, 14, SLATE, "middle"))
        sx += sz + 22
    b.append(label("SMALL VARIANT", x + w / 2, y1 + 40, 20, PAPER, "middle"))
    b.append(label("16 TO 64 PX", x + w / 2, y1 + 72, 14, SLATE, "middle"))
    for j, line in enumerate(["NO ANTENNA, HANDS,", "PLUME OR LIGHTS.", "HEAVIER OUTLINE,", "FLAT FILLS."]):
        b.append(label(line, x + w / 2, y1 + 262 + j * 30, 14, SLATE, "middle"))
    b.append(label("VIX-SMALL.SVG", x + w / 2, y1 + cs + 14, 14, ORANGE, "middle"))
    # row 2: expressions
    y2, ps = 690, 270
    poses = ["happy", "thinking", "building", "sad", "error", "celebrating"]
    gap = (W - 128 - 6 * ps) / 5
    for i, pose in enumerate(poses):
        x = 64 + i * (ps + gap)
        b.append(f'<rect x="{f(x)}" y="{y2}" width="{ps}" height="{ps + 44}" rx="16" fill="#FFFFFF" fill-opacity="0.6"/>')
        b.append(nested(vix.front(pose, f"p{i}"), x, y2 + 4, ps, f"p{i}"))
        b.append(label(pose, x + ps / 2, y2 + ps + 10, 18, INK_TEXT, "middle"))
    # row 3: palette + construction notes
    y3 = 1050
    b.append(label("PALETTE", 64, y3, 18, INK_TEXT))
    sw = [(ORANGE, "ORANGE", "#F57A2E", "FINS, LIGHTS"), (EMBER, "EMBER", "#9A3412", "SLAB DEPTH"),
          (PAPER, "PAPER", "#F4F1EC", "SHELL, HANDS"), ("#C9BFB0", "SHELL SHADE", "#C9BFB0", "SHELL SHADOW"),
          (INK, "INK", "#131417", "OUTLINE, VISOR"), (SIGNAL, "SIGNAL", "#5FE0F2", "EYE ONLY")]
    for i, (c, n, hx, use) in enumerate(sw):
        x = 64 + i * 190
        b.append(f'<rect x="{x}" y="{y3 + 36}" width="170" height="90" rx="12" fill="{c}" stroke="{INK}" stroke-width="3"/>')
        b.append(label(n, x, y3 + 142, 14, INK_TEXT))
        b.append(label(hx, x, y3 + 166, 14, SLATE_DARK))
        b.append(label(use, x, y3 + 190, 12, SLATE_DARK))
    nx = 64 + 6 * 190 + 40
    b.append(label("RULES OF THUMB", nx, y3, 18, INK_TEXT))
    notes = ["ONE EYE. NO MOUTH: THE EYE AND THE", "FINS CARRY EVERY EMOTION.",
             "OUTLINE IS INK, 7 PX AT 512 PX.", "HANDS FLOAT, THEY NEVER ATTACH.",
             "4 CHEST LIGHTS = 4 WAYS TO BUILD.", "VIX ILLUSTRATES, THE MARK IDENTIFIES."]
    for j, line in enumerate(notes):
        b.append(label(line, nx, y3 + 40 + j * 34, 15, SLATE_DARK))
    return svg(W, H, "\n  ".join(b), "Vix character sheet",
               "Vix character sheet: front, three-quarter and side views, small sizes, six expressions and the palette")


SLATE_DARK = "#4A4F59"


# --- do / don't ----------------------------------------------------------------------------------

def dos_donts() -> str:
    W, H = 1800, 880
    b = [f'<rect width="{W}" height="{H}" fill="{PAPER}"/>']
    b.append(label("VIX: DO AND DON'T", 64, 48, 30, INK_TEXT, weight=0.17))
    cell = 260
    gap = (W - 128 - 6 * cell) / 5

    def tile(i: int, row: int, inner: str, uid: str, cap1: str, cap2: str, ok: bool, bg: str = "#FFFFFF") -> None:
        x = 64 + i * (cell + gap)
        y = 130 + row * 370
        b.append(f'<rect x="{f(x)}" y="{y}" width="{cell}" height="{cell}" rx="16" fill="{bg}"/>')
        b.append(inner if inner.startswith("<g") and "nested" in uid else nested(inner, x + 10, y + 10, cell - 20, uid))
        tag = ORANGE if ok else "#B42318"
        if ok:
            b.append(f'<path d="M{f(x + 18)} {y + 30} l10 10 l20 -22" fill="none" stroke="{tag}" stroke-width="7" '
                     f'stroke-linecap="round" stroke-linejoin="round"/>')
        else:
            b.append(f'<path d="M{f(x + 20)} {y + 14} l22 22 M{f(x + 42)} {y + 14} l-22 22" fill="none" stroke="{tag}" '
                     f'stroke-width="7" stroke-linecap="round"/>')
        b.append(label(cap1, x, y + cell + 18, 15, INK_TEXT))
        b.append(label(cap2, x, y + cell + 44, 13, SLATE_DARK))

    b.append(label("DO", 64, 100, 18, ORANGE))
    tile(0, 0, vix.front("neutral", "d0"), "d0", "USE ON PAPER", "OR WHITE", True)
    tile(1, 0, vix.front("happy", "d1"), "d1", "USE ON INK", "OUTLINE STAYS INK", True, bg=GRAPHITE)
    tile(2, 0, vix.front("building", "d2"), "d2", "TELL A STORY", "LESSONS, EMPTY STATES", True)
    tile(3, 0, vix.small("d3"), "d3", "GO SMALL", "USE VIX-SMALL BELOW 64", True)
    # mark next to Vix, separated
    x = 64 + 4 * (cell + gap)
    b.append(f'<rect x="{f(x)}" y="130" width="{cell}" height="{cell}" rx="16" fill="#FFFFFF"/>')
    b.append(nested(vix.front("neutral", "d4"), x + 6, 150, 150, "d4"))
    b.append(logo(x + 26, 320, 30, INK_TEXT))
    b.append(f'<path d="M{f(x + 18)} 160 l10 10 l20 -22" fill="none" stroke="{ORANGE}" stroke-width="7" '
             f'stroke-linecap="round" stroke-linejoin="round"/>')
    b.append(label("PAIR WITH THE LOGO", x, 130 + cell + 18, 15, INK_TEXT))
    b.append(label("SEPARATE, NOT FUSED", x, 130 + cell + 44, 13, SLATE_DARK))
    tile(5, 0, vix.front("celebrating", "d5"), "d5", "KEEP SPACE", "CONFETTI IS PIXELS", True)

    b.append(label("DON'T", 64, 470, 18, "#B42318"))
    blue = vix.front("neutral", "e0").replace(f'fill="{ORANGE}"', 'fill="#3B82F6"').replace(f'fill="{EMBER}"', 'fill="#1E3A8A"')
    tile(0, 1, blue, "e0", "RECOLOUR THE FINS", "THEY ARE THE MARK", False)
    real_eye = vix.eye
    vix.eye = lambda kind, **kw: (  # type: ignore[assignment]
        f'<rect x="200" y="206" width="30" height="46" rx="15" fill="{vix.SIGNAL_CORE}"/>'
        f'<rect x="282" y="206" width="30" height="46" rx="15" fill="{vix.SIGNAL_CORE}"/>'
        f'<path d="M226 300 q30 24 60 0" fill="none" stroke="{INK}" stroke-width="8" stroke-linecap="round"/>')
    two = vix.front("neutral", "e1")
    vix.eye = real_eye
    tile(1, 1, two, "e1", "ADD EYES OR A MOUTH", "ONE EYE, ALWAYS", False)
    squash = f'<g transform="translate(0 110) scale(1 0.62)">{vix.front("neutral", "e2")}</g>'
    tile(2, 1, squash, "e2", "STRETCH OR SQUASH", "SCALE EVENLY", False)
    flat = vix.front("neutral", "e3").replace(f'stroke="{INK}"', 'stroke="none"')
    tile(3, 1, flat, "e3", "DROP THE OUTLINE", "IT VANISHES ON INK", False, bg=GRAPHITE)
    # Vix in place of the mark
    x = 64 + 4 * (cell + gap)
    b.append(f'<rect x="{f(x)}" y="500" width="{cell}" height="{cell}" rx="16" fill="#FFFFFF"/>')
    b.append(nested(vix.small("e4"), x + 16, 590, 64, "e4"))
    b.append(wordmark(x + 86, 608, 1.3, INK_TEXT))
    b.append(f'<path d="M{f(x + 20)} 514 l22 22 M{f(x + 42)} 514 l-22 22" fill="none" stroke="#B42318" '
             f'stroke-width="7" stroke-linecap="round"/>')
    b.append(label("REPLACE THE MARK", x, 500 + cell + 18, 15, INK_TEXT))
    b.append(label("APP ICONS USE THE V", x, 500 + cell + 44, 13, SLATE_DARK))
    busy = (f'<rect width="512" height="512" fill="#7C3AED"/><path d="M0 512 L512 0 V512 Z" fill="#F59E0B"/>'
            f'{vix.front("sad", "e5")}')
    tile(5, 1, busy, "e5", "BUSY BACKGROUNDS", "USE A SOLID PANEL", False)
    return svg(W, H, "\n  ".join(b), "Vix do and don't", "Examples of correct and incorrect use of Vix")


# --- lockups, splash, hero -----------------------------------------------------------------------

def stacked(dark: bool) -> str:
    # Mark centred over the wordmark, one step (9 units) apart; units of the mark grid.
    s = 1.12
    mw, mh = 51 * s, 39 * s
    W = WORD_W + 18
    H = 9 + mh + 9 + WORD_H + 9
    col = PAPER if dark else INK_TEXT
    body = mark((W - mw) / 2 + 1.5 * s, 9, s) + wordmark(9, 9 + mh + 9, 1, col)
    return svg(W, H, body, "VICTUS", "VICTUS stacked logo").replace(
        f'width="{f(W)}" height="{f(H)}"', f'width="{f(W * 3)}" height="{f(H * 3)}"')


def vix_lockup(dark: bool) -> str:
    W, H = 1200, 400
    col = PAPER if dark else INK_TEXT
    b = [nested(vix.front("happy", "L"), 30, 20, 360, "L"),
         f'<path d="M420 110 V290" stroke="{SLATE}" stroke-opacity="0.5" stroke-width="3"/>',
         logo(470, 152, 96 * 32 / 32 * 0.98, col)]
    return svg(W, H, "\n  ".join(b), "VICTUS with Vix", "Vix, the VICTUS mascot, beside the VICTUS logo")


def splash() -> str:
    W, H = 1280, 720
    b = [f'<rect width="{W}" height="{H}" fill="{INK}"/>']
    # faint pixel-step pattern down the left
    for i in range(10):
        b.append(f'<rect x="{-40 + i * 44}" y="{i * 66}" width="132" height="99" fill="{GRAPHITE}"/>')
    b.append(nested(vix.front("building", "S"), 790, 150, 420, "S"))
    b.append(logo(120, 270, 84, PAPER))
    b.append(label("STUDIO", 120 + 53 * 84 / 32, 380, 34, ORANGE, weight=0.17))
    b.append(label("ONE ENGINE, FROM NO-CODE TO NATIVE C++", 122, 470, 18, SLATE))
    # loading bar made of four steps
    for i in range(4):
        fill = ORANGE if i < 3 else GRAPHITE
        b.append(f'<rect x="{122 + i * 64}" y="{560 - i * 0}" width="56" height="12" rx="2" fill="{fill}"/>')
    b.append(label("OPEN-SOURCE, APACHE-2.0", W - 64, H - 54, 14, SLATE, "end"))
    return svg(W, H, "\n  ".join(b), "VICTUS Studio", "VICTUS Studio splash screen with Vix building")


def readme_hero() -> str:
    W, H = 1280, 420
    b = [f'<rect width="{W}" height="{H}" rx="24" fill="{INK}"/>']
    for i in range(7):
        b.append(f'<rect x="{830 + i * 52}" y="{-30 + i * 72}" width="156" height="110" fill="{GRAPHITE}"/>')
    b.append(logo(80, 116, 92, PAPER))
    b.append(label("MAKE A WHOLE GAME, 2D OR 3D, WITHOUT WRITING CODE.", 84, 262, 18, PAPER))
    b.append(label("THEN GROW INTO LUAU AND C++ ON THE SAME ENGINE.", 84, 298, 18, SLATE))
    b.append(nested(vix.front("happy", "H"), 900, 20, 380, "H"))
    return svg(W, H, "\n  ".join(b), "VICTUS", "VICTUS logo with Vix the mascot waving")


def main() -> None:
    root = Path(__file__).resolve().parents[2]
    brand = root / "assets/brand"
    (brand / "vix/vix-character-sheet.svg").write_text(character_sheet(), encoding="utf-8")
    (brand / "vix/vix-dos-and-donts.svg").write_text(dos_donts(), encoding="utf-8")
    (brand / "victus-logo-stacked-light.svg").write_text(stacked(False), encoding="utf-8")
    (brand / "victus-logo-stacked-dark.svg").write_text(stacked(True), encoding="utf-8")
    (brand / "victus-vix-lockup-light.svg").write_text(vix_lockup(False), encoding="utf-8")
    (brand / "victus-vix-lockup-dark.svg").write_text(vix_lockup(True), encoding="utf-8")
    (brand / "studio-splash.svg").write_text(splash(), encoding="utf-8")
    (brand / "readme-hero.svg").write_text(readme_hero(), encoding="utf-8")
    if "--png" in sys.argv:
        render(root)


# PNG renders committed next to the SVGs (width in px). Uses rsvg-convert when present, else cairosvg.
RENDERS = [
    ("assets/brand/vix/vix.svg", "assets/brand/png/vix-512.png", 512),
    ("assets/brand/vix/vix-small.svg", "assets/brand/png/vix-small-64.png", 64),
    ("assets/brand/vix/vix-character-sheet.svg", "assets/brand/png/vix-character-sheet.png", 1800),
    ("assets/brand/vix/vix-dos-and-donts.svg", "assets/brand/png/vix-dos-and-donts.png", 1800),
    ("assets/brand/victus-vix-lockup-light.svg", "assets/brand/png/victus-vix-lockup-light.png", 1200),
    ("assets/brand/victus-vix-lockup-dark.svg", "assets/brand/png/victus-vix-lockup-dark.png", 1200),
    ("assets/brand/victus-logo-stacked-light.svg", "assets/brand/png/victus-logo-stacked-light.png", 600),
    ("assets/brand/victus-logo-stacked-dark.svg", "assets/brand/png/victus-logo-stacked-dark.png", 600),
    ("assets/brand/studio-splash.svg", "assets/brand/png/studio-splash.png", 1280),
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
