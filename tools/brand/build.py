#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Builds every Gamut brand file in assets/brand/ from the construction below.

The mark is three ribbons around a ring. Each ribbon is a crescent cut from two circles, and its
thin back edge is a third circle that touches the crescent's outer curve at the tip, so the outline
runs from the solid face into the line without a corner. Back edges stop short of the next ribbon,
which is how the ribbons read as passing behind one another. Copy the other two ribbons by
rotating 120 degrees about the centre of the ring.

All numbers are in mark units: the farthest point of the mark is 450 from the ring centre, y points
down. The circles were fitted to the single-colour version on the brand sheet
(source/gamut-brand-sheet.png) and then rounded.

    python3 tools/brand/build.py

Needs numpy, Pillow, shapely and cairosvg. Rebuilding without changing anything here should leave
git clean.
"""
from __future__ import annotations

import io
from pathlib import Path

import cairosvg
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from shapely import affinity
from shapely.geometry import Point, Polygon
from shapely.ops import unary_union

ROOT = Path(__file__).resolve().parents[2]
BRAND = ROOT / "assets/brand"
PNG = BRAND / "png"
FONT = ROOT / "third_party/fonts/inter/Inter-Medium.ttf"

INK = "#0A0B0D"
PAPER = "#F2F2F0"
MUTED = "#8A8F98"
DIM = "#5D626B"

# --- construction ----------------------------------------------------------------------------

FACE_OUTER = (102.0, -66.0, 348.0)   # distance from the ring centre, angle in degrees, radius
FACE_INNER = (596.0, 30.0, 799.0)    # the long, nearly straight inner edge of the face
BACK_RADIUS = 180.0                  # the back edge, tangent to FACE_OUTER at the upper tip
RING_RADIUS = 176.0
WEIGHT = 14.0                        # back edges and ring
CLEARANCE = 9.0                      # gap where a back edge goes under the next ribbon


def _polar(d: float, deg: float) -> np.ndarray:
    a = np.radians(deg)
    return np.array([d * np.cos(a), d * np.sin(a)])


def _rotate(v: np.ndarray, deg: float) -> np.ndarray:
    a = np.radians(deg)
    c, s = np.cos(a), np.sin(a)
    return np.array([c * v[0] - s * v[1], s * v[0] + c * v[1]])


def _intersect(c1, r1, c2, r2):
    d = np.linalg.norm(c2 - c1)
    a = (r1 * r1 - r2 * r2 + d * d) / (2 * d)
    h = np.sqrt(r1 * r1 - a * a)
    m = c1 + a * (c2 - c1) / d
    n = np.array([-(c2 - c1)[1], (c2 - c1)[0]]) / d
    return m + h * n, m - h * n


class Mark:
    """The mark as a shapely geometry plus the circles its outline is made of."""

    def __init__(self, weight: float = WEIGHT, clearance: float = CLEARANCE):
        o, o_r = _polar(*FACE_OUTER[:2]), FACE_OUTER[2]
        i, i_r = _polar(*FACE_INNER[:2]), FACE_INNER[2]
        low, tip = _intersect(o, o_r, i, i_r)
        tip_angle = np.degrees(np.arctan2(*(tip - o)[::-1]))
        b = o + (o_r - BACK_RADIUS) * _polar(1, tip_angle)

        face = Point(*o).buffer(o_r, resolution=2048).difference(Point(*i).buffer(i_r, resolution=4096))
        t = np.radians(np.linspace(tip_angle - 25, tip_angle + 150, 1500))
        unit = np.c_[np.cos(t), np.sin(t)]
        back = Polygon([tuple(p) for p in b + BACK_RADIUS * unit] +
                       [tuple(p) for p in (b + (BACK_RADIUS - weight) * unit)[::-1]])

        faces = [affinity.rotate(face, 120 * k, origin=(0, 0)) for k in range(3)]
        parts = list(faces)
        for k in range(3):
            edge = affinity.rotate(back, 120 * k, origin=(0, 0))
            for j in range(3):
                if j != k:
                    edge = edge.difference(faces[j].buffer(clearance, resolution=256))
            parts += [g for g in getattr(edge, "geoms", [edge]) if g.distance(faces[k]) < 1e-6]
        ring = (Point(0, 0).buffer(RING_RADIUS + weight / 2, resolution=2048)
                .difference(Point(0, 0).buffer(RING_RADIUS - weight / 2, resolution=2048)))
        self.geom = unary_union(parts + [ring])

        self.circles = [(np.zeros(2), RING_RADIUS + weight / 2), (np.zeros(2), RING_RADIUS - weight / 2)]
        for k in range(3):
            r = lambda v: _rotate(v, 120 * k)  # noqa: E731
            self.circles += [(r(o), o_r), (r(i), i_r), (r(b), BACK_RADIUS), (r(b), BACK_RADIUS - weight),
                             (r(o), o_r + clearance), (r(i), i_r - clearance),
                             (r(low), clearance), (r(tip), clearance)]

    def path(self, tol: float = 0.02) -> str:
        """SVG path data using only arcs, by matching each stretch of the outline to its circle."""
        def on(p, c):
            return abs(np.linalg.norm(p - c[0]) - c[1]) < tol

        def ring_d(r) -> str:
            P = np.array(r.coords)[:-1]
            n = len(P)
            seg = [next((j for j, c in enumerate(self.circles) if on(P[i], c) and on(P[(i + 1) % n], c)), None)
                   for i in range(n)]
            start = next((i for i in range(n) if seg[i] != seg[i - 1]), 0)
            idx = [(start + i) % n for i in range(n)]
            d = f"M{P[idx[0]][0]:.2f} {P[idx[0]][1]:.2f}"
            i = 0
            while i < n:
                j = i
                while j + 1 < n and seg[idx[j + 1]] == seg[idx[i]] is not None:
                    j += 1
                s, end = seg[idx[i]], P[(idx[j] + 1) % n]
                if s is None:
                    d += f"L{end[0]:.2f} {end[1]:.2f}"
                else:
                    c, rad = self.circles[s]
                    pts = [P[idx[k]] for k in range(i, j + 1)] + [end]
                    ang = np.unwrap([np.arctan2(*(q - c)[::-1]) for q in pts])
                    sweep = ang[-1] - ang[0]
                    steps = int(np.ceil(abs(sweep) / np.radians(170)))
                    for q in range(1, steps + 1):
                        e = c + rad * _polar(1, np.degrees(ang[0] + sweep * q / steps))
                        d += f"A{rad:.2f} {rad:.2f} 0 0 {1 if sweep > 0 else 0} {e[0]:.2f} {e[1]:.2f}"
                i = j + 1
            return d + "Z"

        return "".join(ring_d(p.exterior) + "".join(ring_d(r) for r in p.interiors)
                       for p in getattr(self.geom, "geoms", [self.geom]))

    def box(self, pad: float = 0.0) -> tuple[float, float, float]:
        """A square around the mark, centred on its bounds: (x, y, side)."""
        x0, y0, x1, y1 = self.geom.bounds
        side = max(x1 - x0, y1 - y0) + 2 * pad
        return (x0 + x1) / 2 - side / 2, (y0 + y1) / 2 - side / 2, side


def mark_svg(mark: Mark, fill: str = "currentColor", pad: float = 0.0, bg: str | None = None,
             rx: float = 0.0) -> str:
    x, y, s = mark.box(pad)
    back = f'<rect x="{x:.1f}" y="{y:.1f}" width="{s:.1f}" height="{s:.1f}" rx="{rx * s:.1f}" fill="{bg}"/>' if bg else ""
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{x:.1f} {y:.1f} {s:.1f} {s:.1f}" role="img" '
            f'aria-label="Gamut"><title>Gamut</title>{back}'
            f'<path fill="{fill}" fill-rule="evenodd" d="{mark.path()}"/></svg>\n')


# --- wordmark --------------------------------------------------------------------------------

WORD_W, WORD_H, WORD_SW = 945, 100, 14


def wordmark_body(colour: str) -> str:
    """GAMUT as on the sheet: square letters with rounded corners and an A without a bar."""
    h = WORD_SW / 2
    g = (f"M134,{h} H{h + 12} A12,12 0 0 0 {h},{h + 12} V{100 - h - 12} A12,12 0 0 0 {h + 12},{100 - h} "
         f"H{134 - h - 12} A12,12 0 0 0 {134 - h},{100 - h - 12} V54 H74")
    a = "M215,108 L275,-2 L335,108"
    m = f"M{415 + h},100 V{h} L480,74 L{545 - h},{h} V100"
    u = f"M{625 + h},0 V{100 - h - 12} A12,12 0 0 0 {625 + h + 12},{100 - h} H{745 - h - 12} A12,12 0 0 0 {745 - h},{100 - h - 12} V0"
    t = f"M825,{h} H945 M885,{h} V100"
    paths = "".join(f'<path d="{d}"/>' for d in (g, a, m, u, t))
    return (f'<clipPath id="wm"><rect width="{WORD_W}" height="{WORD_H}"/></clipPath>'
            f'<g clip-path="url(#wm)" fill="none" stroke="{colour}" stroke-width="{WORD_SW}" '
            f'stroke-miterlimit="8">{paths}</g>')


def wordmark_svg(colour: str = "currentColor") -> str:
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {WORD_W} {WORD_H}" role="img" aria-label="GAMUT">'
            f'<title>GAMUT</title>{wordmark_body(colour)}</svg>\n')


def svg_png(svg: str, width: int, height: int | None = None) -> Image.Image:
    png = cairosvg.svg2png(bytestring=svg.encode(), output_width=width, output_height=height)
    return Image.open(io.BytesIO(png)).convert("RGBA")


def fit(img: Image.Image, size: int) -> Image.Image:
    return img.resize((size, size), Image.LANCZOS)


def tracked(draw: ImageDraw.ImageDraw, xy, text: str, size: int, fill: str, spacing: float = 0.32,
            anchor: str = "middle") -> None:
    """Small capitals with wide letter spacing, the way the sheet sets its labels."""
    font = ImageFont.truetype(str(FONT), size)
    widths = [draw.textlength(c, font=font) for c in text]
    total = sum(widths) + spacing * size * (len(text) - 1)
    x, y = xy
    if anchor == "middle":
        x -= total / 2
    for c, w in zip(text, widths):
        draw.text((x, y), c, font=font, fill=fill)
        x += w + spacing * size


def wordmark_png(colour: str, height: int) -> Image.Image:
    w = round(WORD_W * height / WORD_H)
    return svg_png(wordmark_svg(colour), w, height)


def rounded_tile(size: int, colour: str, radius: float = 0.225) -> Image.Image:
    tile = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(tile)
    d.rounded_rectangle((0, 0, size - 1, size - 1), radius=round(size * radius), fill=colour)
    return tile


def save(img: Image.Image, path: Path) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    img.save(path, optimize=True)



def nested(svg: str, x: float, y: float, w: float, h: float) -> str:
    """Places a standalone SVG inside another one."""
    body = svg.split("<title>Gamut</title>")[-1].split("<title>GAMUT</title>")[-1].rsplit("</svg>", 1)[0]
    vb = svg.split('viewBox="')[1].split('"')[0]
    return f'<svg x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" viewBox="{vb}">{body}</svg>'


def logo_svg(mark: Mark, mark_colour: str, word_colour: str) -> str:
    H, word_h, gap = 440, 68, 40
    word_w = WORD_W * word_h / WORD_H
    W = H + gap + word_w
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W:.1f} {H}" role="img" aria-label="Gamut">'
            f'<title>Gamut</title>{nested(mark_svg(mark, mark_colour), 0, 0, H, H)}'
            f'{nested(wordmark_svg(word_colour), H + gap, (H - word_h) / 2, word_w, word_h)}</svg>\n')


def icon_svg(mark: Mark, scale: float = 0.70) -> str:
    """The app icon: the paper mark on an ink tile with the usual 22.5% corner radius."""
    side = 1000
    m = side * scale
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {side} {side}" role="img" aria-label="Gamut">'
            f'<title>Gamut</title><rect width="{side}" height="{side}" rx="{side * 0.225:.0f}" fill="{INK}"/>'
            f'{nested(mark_svg(mark, PAPER), (side - m) / 2, (side - m) / 2, m, m)}</svg>\n')


def main() -> None:
    mark = Mark()
    small = Mark(weight=26, clearance=14)   # heavier lines for 32 px and below

    (BRAND / "gamut-mark.svg").write_text(mark_svg(mark), encoding="utf-8")
    (BRAND / "gamut-mark-small.svg").write_text(mark_svg(small), encoding="utf-8")
    (BRAND / "gamut-wordmark.svg").write_text(wordmark_svg(), encoding="utf-8")
    (BRAND / "gamut-logo-dark.svg").write_text(logo_svg(mark, PAPER, PAPER), encoding="utf-8")
    (BRAND / "gamut-logo-light.svg").write_text(logo_svg(mark, INK, INK), encoding="utf-8")
    (BRAND / "gamut-icon.svg").write_text(icon_svg(mark), encoding="utf-8")
    fav = icon_svg(small, 0.80)
    (BRAND / "favicon.svg").write_text(fav, encoding="utf-8")

    for name, colour in (("white", PAPER), ("black", INK)):
        for px in (1024, 512, 256):
            save(svg_png(mark_svg(mark, colour), px, px), PNG / f"gamut-mark-{name}-{px}.png")
    save(svg_png(logo_svg(mark, PAPER, PAPER), 1135, 440), PNG / "gamut-logo-dark.png")
    save(svg_png(logo_svg(mark, INK, INK), 1135, 440), PNG / "gamut-logo-light.png")

    icon = svg_png(icon_svg(mark), 1024, 1024)
    for px in (1024, 512, 192):
        save(svg_png(icon_svg(mark if px > 64 else small), px, px), PNG / f"gamut-icon-{px}.png")
    save(svg_png(icon_svg(mark), 180, 180), PNG / "apple-touch-icon.png")
    ico = [svg_png(icon_svg(mark if px > 48 else small, 0.70 if px > 48 else 0.80), px, px)
           for px in (256, 128, 64, 48, 32, 16)]
    ico[0].save(BRAND / "gamut.ico", sizes=[i.size for i in ico], append_images=ico[1:])
    fv = [svg_png(fav, px, px) for px in (48, 32, 16)]
    fv[0].save(BRAND / "favicon.ico", sizes=[i.size for i in fv], append_images=fv[1:])
    del icon

    # Studio start screen (dark UI) and the cards.
    white = svg_png(mark_svg(mark, PAPER), 1024, 1024)
    save(fit(white, 256), ROOT / "editor/data/brand/gamut_mark.png")
    save(social(white), BRAND / "social-preview.png")
    save(splash(white, "STUDIO"), PNG / "studio-splash.png")
    save(splash(white, None), PNG / "game-splash.png")
    print("brand files written")


def social(mark: Image.Image) -> Image.Image:
    W, H = 1280, 640
    c = Image.new("RGBA", (W, H), INK)
    c.alpha_composite(fit(mark, 400), (110, 120))
    wm = wordmark_png(PAPER, 56)
    x = 620
    c.alpha_composite(wm, (x, 244))
    d = ImageDraw.Draw(c)
    tracked(d, (x + 2, 336), "THE FULL SPECTRUM OF", 20, MUTED, spacing=0.22, anchor="start")
    tracked(d, (x + 2, 364), "REAL-TIME CREATION", 20, MUTED, spacing=0.22, anchor="start")
    tracked(d, (x + 2, 414), "OPEN SOURCE  ·  APACHE-2.0", 16, DIM, spacing=0.22, anchor="start")
    return c.convert("RGB")


def splash(mark: Image.Image, suffix: str | None) -> Image.Image:
    W, H = 1280, 720
    c = Image.new("RGBA", (W, H), INK)
    c.alpha_composite(fit(mark, 300), ((W - 300) // 2, 170))
    d = ImageDraw.Draw(c)
    if suffix:
        wm = wordmark_png(PAPER, 36)
        c.alpha_composite(wm, ((W - wm.width) // 2, 532))
        tracked(d, (W / 2, 590), suffix, 20, MUTED, spacing=0.6)
    else:
        tracked(d, (W / 2, 528), "MADE WITH", 16, MUTED, spacing=0.5)
        wm = wordmark_png(PAPER, 32)
        c.alpha_composite(wm, ((W - wm.width) // 2, 562))
    return c.convert("RGB")


if __name__ == "__main__":
    main()
