#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build the Vix mascot SVGs (character, poses, views, small icon).

Every file is plain SVG: no fonts, no scripts, no external images. Vix's fins are the two arms of
the VICTUS mark (four pixel steps on the left, the solid slab with its depth face on the right),
so the character always "wears the V". Run from the repository root:

    python3 tools/brand/vix.py            # writes assets/brand/vix/*.svg
"""
from __future__ import annotations

import math
from pathlib import Path

INK = "#131417"
GRAPHITE = "#1C1E22"
STEEL = "#3A3D45"
PAPER = "#F4F1EC"
SHELL_MID = "#E4DDD2"
SHELL_DEEP = "#C9BFB0"
ORANGE = "#F57A2E"
EMBER = "#9A3412"
DEEP_EMBER = "#7C2D12"
SLATE = "#A3A9B5"
SIGNAL = "#5FE0F2"      # Vix's eye and status lights only
SIGNAL_CORE = "#E9FCFF"
GLOW = "#FFD1AE"

LINE = 7.0  # outline width at the 512 px character size

# The mark, on its 51 x 39 grid (see docs/BRAND.md).
MARK_STEPS = "M0 0h12v9h4v9h4v9h4v9H12v-9H8v-9H4V9H0z"
MARK_SLAB = "M36 0h12L36 36H24z"
MARK_DEPTH = "M48 0l3 3-12 36-3-3z"
MARK_BOTTOM = "M24 36h12l3 3H27z"

BODY = ("M256 404 C226 398 142 330 130 240 C122 172 174 128 256 128 "
        "C338 128 390 172 382 240 C370 330 286 398 256 404 Z")
BODY_SHADE = ("M256 404 C286 398 370 330 382 240 C386 206 376 182 356 164 "
              "C364 206 356 268 326 318 C304 356 280 388 256 404 Z")
BODY_LIGHT = "M168 196 C178 164 206 148 236 144 C210 160 194 178 186 206 Z"


def f(v: float) -> str:
    s = f"{v:.2f}".rstrip("0").rstrip(".")
    return "0" if s == "-0" else s


def defs(uid: str) -> str:
    return f"""<defs>
    <linearGradient id="{uid}shell" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="{PAPER}"/><stop offset="0.6" stop-color="{SHELL_MID}"/><stop offset="1" stop-color="{SHELL_DEEP}"/>
    </linearGradient>
    <radialGradient id="{uid}eye" cx="0.5" cy="0.5" r="0.5">
      <stop offset="0" stop-color="{SIGNAL}" stop-opacity="0.55"/><stop offset="1" stop-color="{SIGNAL}" stop-opacity="0"/>
    </radialGradient>
    <linearGradient id="{uid}plume" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="{GLOW}"/><stop offset="0.45" stop-color="{ORANGE}" stop-opacity="0.85"/><stop offset="1" stop-color="{ORANGE}" stop-opacity="0"/>
    </linearGradient>
  </defs>"""


def fins(s: float = 5.4, top: float = 60.0, cx: float = 256.0, left_scale: float = 1.0,
         right_scale: float = 1.0, droop: float = 0.0) -> str:
    """The two arms of the mark, placed so their bottoms tuck behind the body."""
    ox = cx - 24 * s
    sw = f(LINE / s)
    out = []
    # Left arm (steps), optionally scaled about its foot (for 3/4 view) and drooped (sad).
    lt = f"translate({f(ox)} {f(top)}) scale({f(s)})"
    if left_scale != 1.0 or droop:
        lt = (f"translate({f(cx - 40)} {f(top + 30 * s)}) rotate({f(-droop)}) scale({f(left_scale)}) "
              f"translate({f(-(cx - 40))} {f(-(top + 30 * s))}) " + lt)
    out.append(f'<g transform="{lt}" stroke="{INK}" stroke-width="{sw}" stroke-linejoin="round">'
               f'<path fill="{ORANGE}" d="{MARK_STEPS}"/></g>')
    rt = f"translate({f(ox)} {f(top)}) scale({f(s)})"
    if right_scale != 1.0 or droop:
        rt = (f"translate({f(cx + 40)} {f(top + 30 * s)}) rotate({f(droop)}) scale({f(right_scale)}) "
              f"translate({f(-(cx + 40))} {f(-(top + 30 * s))}) " + rt)
    out.append(f'<g transform="{rt}" stroke="{INK}" stroke-width="{sw}" stroke-linejoin="round">'
               f'<path fill="{EMBER}" d="{MARK_DEPTH}"/><path fill="{ORANGE}" d="{MARK_SLAB}"/></g>')
    return "\n  ".join(out)


def plume(cx: float = 256, y: float = 392, length: float = 96, width: float = 26, uid: str = "") -> str:
    if length <= 0:
        return ""
    return (f'<path d="M{f(cx - width)} {f(y)} Q{f(cx)} {f(y + length * 1.9)} {f(cx + width)} {f(y)} Z" '
            f'fill="url(#{uid}plume)"/>')


def shadow(cx: float = 256, y: float = 486, rx: float = 96) -> str:
    return f'<ellipse cx="{f(cx)}" cy="{f(y)}" rx="{f(rx)}" ry="{f(rx * 0.12)}" fill="{INK}" fill-opacity="0.12"/>'


def antenna(x: float = 256, y: float = 128, bend: float = 0.0, lit: bool = True) -> str:
    tipx = x + 34 * math.sin(math.radians(bend))
    tipy = y - 34 * math.cos(math.radians(bend))
    col = ORANGE if lit else SLATE
    stem = f'M{f(x)} {f(y + 4)} Q{f(x)} {f(y - 18)} {f(tipx)} {f(tipy)}'
    # Ink outline with a slate core, so the stem still reads on Ink backgrounds.
    return (f'<path d="{stem}" fill="none" stroke="{INK}" stroke-width="{f(LINE * 1.7)}" stroke-linecap="round"/>'
            f'<path d="{stem}" fill="none" stroke="{SLATE}" stroke-width="{f(LINE * 0.6)}" stroke-linecap="round"/>'
            f'<circle cx="{f(tipx)}" cy="{f(tipy)}" r="12" fill="{col}" stroke="{INK}" stroke-width="{f(LINE * 0.8)}"/>')


def build_lights(lit: int = 4, colour: str = ORANGE, cx: float = 256, y: float = 322) -> str:
    """Four small squares on the chest: the four ways to build. Lit squares show progress or mood."""
    size, gap = 15, 7
    x0 = cx - (4 * size + 3 * gap) / 2
    out = []
    for i in range(4):
        fill = colour if i < lit else SHELL_DEEP
        out.append(f'<rect x="{f(x0 + i * (size + gap))}" y="{f(y - i * 5)}" width="{size}" height="{size}" '
                   f'rx="2" fill="{fill}" stroke="{INK}" stroke-width="3"/>')
    return "".join(out)


def visor(x: float = 160, w: float = 192, y: float = 186, h: float = 86) -> str:
    return (f'<rect x="{f(x)}" y="{f(y)}" width="{f(w)}" height="{f(h)}" rx="{f(h / 2)}" fill="{INK}"/>'
            f'<path d="M{f(x + 22)} {f(y + 16)} Q{f(x + w / 2)} {f(y + 4)} {f(x + w - 22)} {f(y + 16)}" fill="none" '
            f'stroke="{PAPER}" stroke-opacity="0.16" stroke-width="5" stroke-linecap="round"/>')


def eye(kind: str, cx: float = 256, cy: float = 229, uid: str = "", squash: float = 1.0) -> str:
    """Eye shapes. All drawn in Signal cyan on the ink visor."""
    glow = f'<ellipse cx="{f(cx)}" cy="{f(cy)}" rx="{f(44 * squash)}" ry="40" fill="url(#{uid}eye)"/>'
    stroke = f'fill="none" stroke="{SIGNAL_CORE}" stroke-width="11" stroke-linecap="round" stroke-linejoin="round"'
    if kind == "neutral":
        return (glow + f'<rect x="{f(cx - 15 * squash)}" y="{f(cy - 23)}" width="{f(30 * squash)}" height="46" '
                f'rx="{f(15 * squash)}" fill="{SIGNAL_CORE}"/>'
                f'<circle cx="{f(cx + 5 * squash)}" cy="{f(cy - 11)}" r="5" fill="#FFFFFF"/>')
    if kind == "happy":
        return glow + f'<path d="M{f(cx - 24)} {f(cy + 10)} Q{f(cx)} {f(cy - 30)} {f(cx + 24)} {f(cy + 10)}" {stroke}/>'
    if kind == "focus":
        return (glow + f'<rect x="{f(cx - 22)}" y="{f(cy - 8)}" width="44" height="20" rx="10" fill="{SIGNAL_CORE}"/>')
    if kind == "thinking":
        ex, ey = cx + 16, cy - 6
        return (glow + f'<rect x="{f(ex - 14)}" y="{f(ey - 20)}" width="28" height="42" rx="14" fill="{SIGNAL_CORE}"/>'
                f'<rect x="{f(ex - 20)}" y="{f(ey - 28)}" width="40" height="16" fill="{INK}"/>'
                f'<circle cx="{f(ex + 5)}" cy="{f(ey - 4)}" r="4.5" fill="#FFFFFF"/>')
    if kind == "sad":
        return (glow + f'<path d="M{f(cx - 15)} {f(cy - 2)} L{f(cx + 15)} {f(cy - 12)} V{f(cy + 12)} '
                f'a15 15 0 0 1 -30 0 Z" fill="{SIGNAL_CORE}"/>'
                f'<path d="M{f(cx + 30)} {f(cy + 18)} q6 10 0 16 q-6 -6 0 -16 z" fill="{SIGNAL}"/>')
    if kind == "error":
        return (f'<ellipse cx="{f(cx)}" cy="{f(cy)}" rx="44" ry="40" fill="{ORANGE}" fill-opacity="0.18"/>'
                f'<path d="M{f(cx - 16)} {f(cy - 16)} L{f(cx + 16)} {f(cy + 16)} M{f(cx + 16)} {f(cy - 16)} '
                f'L{f(cx - 16)} {f(cy + 16)}" fill="none" stroke="{ORANGE}" stroke-width="11" stroke-linecap="round"/>')
    if kind == "star":
        pts = []
        for i in range(10):
            r = 26 if i % 2 == 0 else 11
            a = math.radians(-90 + i * 36)
            pts.append(f"{f(cx + r * math.cos(a))} {f(cy + r * math.sin(a))}")
        return glow + f'<path d="M{" L".join(pts)} Z" fill="{SIGNAL_CORE}" stroke-linejoin="round"/>'
    raise ValueError(kind)


def hand(x: float, y: float, r: float = 20) -> str:
    """A floating round mitten, like the hands of many cartoon robots: no arms to draw or break."""
    return (f'<circle cx="{f(x)}" cy="{f(y)}" r="{f(r)}" fill="{PAPER}" stroke="{INK}" stroke-width="{f(LINE)}"/>'
            f'<path d="M{f(x - r * 0.45)} {f(y - r * 0.35)} q{f(r * 0.3)} {f(-r * 0.3)} {f(r * 0.7)} {f(-r * 0.25)}" '
            f'fill="none" stroke="#FFFFFF" stroke-width="4" stroke-linecap="round"/>')


def body(uid: str) -> str:
    return (f'<path d="{BODY}" fill="url(#{uid}shell)" stroke="{INK}" stroke-width="{f(LINE)}" stroke-linejoin="round"/>'
            f'<path d="{BODY_SHADE}" fill="{SHELL_DEEP}" fill-opacity="0.75"/>'
            f'<path d="{BODY_LIGHT}" fill="#FFFFFF" fill-opacity="0.7"/>'
            f'<path d="{BODY}" fill="none" stroke="{INK}" stroke-width="{f(LINE)}" stroke-linejoin="round"/>')


def wrap(inner: str, title: str, desc: str, w: int = 512, h: int = 512, uid: str = "v") -> str:
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}" role="img" '
            f'aria-label="{desc}">\n  <title>{title}</title>\n  {defs(uid)}\n  {inner}\n</svg>\n')


def front(pose: str = "neutral", uid: str = "v") -> str:
    """Front view in a pose. Returns inner SVG for a 512 x 512 box."""
    parts: list[str] = []
    tilt, droop, bend = 0.0, 0.0, 0.0
    eye_kind, lit, light_col, plume_len, lift = "neutral", 4, ORANGE, 96, 0.0
    hands: list[tuple[float, float]] = [(104, 330), (408, 330)]
    extras_back: list[str] = []
    extras_front: list[str] = []
    if pose == "happy":
        eye_kind, tilt, hands, lift = "happy", -6, [(100, 300), (412, 300)], -6
    elif pose == "thinking":
        eye_kind, tilt, bend = "thinking", 5, 18
        hands = [(196, 384), (408, 340)]
        for i, (dx, dy, r) in enumerate([(392, 140, 9), (420, 106, 12), (456, 66, 16)]):
            extras_front.append(f'<circle cx="{dx}" cy="{dy}" r="{r}" fill="{PAPER}" stroke="{INK}" stroke-width="5"/>')
        lit = 2
    elif pose == "building":
        eye_kind, tilt, lit = "focus", -4, 2
        hands = [(112, 352), (376, 340)]
        # A wrench from the right hand down to the bolt on an orange pixel block.
        bx, by = 448, 414  # bolt
        hx, hy = 376, 340  # hand
        ang = math.degrees(math.atan2(bx - hx, by - hy))
        L = math.hypot(bx - hx, by - hy) + 6
        extras_front.append(
            f'<g stroke="{INK}" stroke-width="6" stroke-linejoin="round">'
            f'<rect x="414" y="426" width="62" height="52" rx="4" fill="{ORANGE}"/>'
            f'<path d="M414 426 l12 -12 h62 l-12 12 z" fill="{GLOW}"/><path d="M476 426 l12 -12 v52 l-12 12 z" fill="{EMBER}"/>'
            f'<rect x="{bx - 9}" y="{by - 6}" width="18" height="10" rx="2" fill="{SLATE}"/></g>')
        extras_front.append(
            f'<g transform="translate({hx} {hy}) rotate({f(-ang)})" stroke="{INK}" stroke-width="6" stroke-linejoin="round">'
            f'<rect x="-7" y="0" width="14" height="{f(L - 20)}" rx="6" fill="{SLATE}"/>'
            f'<path d="M-17 {f(L - 26)} h34 v22 h-9 v-12 h-16 v12 h-9 z" fill="{SLATE}"/></g>')
        for (x1, y1, x2, y2) in [(474, 396, 484, 380), (490, 404, 504, 394), (418, 400, 406, 388)]:
            extras_front.append(f'<path d="M{x1} {y1} L{x2} {y2}" stroke="{ORANGE}" stroke-width="6" stroke-linecap="round"/>')
    elif pose == "sad":
        eye_kind, tilt, droop, bend, lit, plume_len, lift = "sad", 4, 7, 50, 1, 40, 16
        hands = [(160, 396), (352, 396)]
    elif pose == "error":
        eye_kind, tilt, droop, bend, lit, light_col, plume_len, lift = "error", -3, 8, -40, 1, ORANGE, 30, 18
        hands = [(98, 356), (414, 356)]
        extras_back.append(f'<g fill="{SLATE}" fill-opacity="0.55"><circle cx="196" cy="104" r="18"/>'
                           f'<circle cx="170" cy="76" r="13"/><circle cx="206" cy="66" r="10"/></g>')
    elif pose == "celebrating":
        eye_kind, tilt, lift, plume_len = "star", -4, -16, 120
        hands = [(92, 170), (420, 170)]
        conf = [(64, 80, ORANGE, 20), (120, 40, SIGNAL, -15), (420, 40, ORANGE, 35), (470, 110, PAPER, -25),
                (40, 220, PAPER, 10), (478, 240, SIGNAL, 25), (200, 24, PAPER, 30), (330, 20, ORANGE, -10),
                (30, 140, EMBER, 0), (500, 180, EMBER, 15)]
        for (x, y, c, r) in conf:
            extras_back.append(f'<rect x="{x - 8}" y="{y - 8}" width="16" height="16" fill="{c}" stroke="{INK}" '
                               f'stroke-width="3" transform="rotate({r} {x} {y})"/>')
    parts.append(shadow(rx=96 if lift <= 0 else 104))
    parts.extend(extras_back)
    g = [plume(y=392, length=plume_len, uid=uid), fins(droop=droop), body(uid), visor(), eye(eye_kind, uid=uid),
         build_lights(lit, light_col), antenna(bend=bend)]
    parts.append(f'<g transform="translate(0 {f(lift)}) rotate({f(tilt)} 256 270)">' + "\n  ".join(g) + "</g>")
    for (x, y) in hands:
        parts.append(hand(x, y + lift))
    parts.extend(extras_front)
    return "\n  ".join(p for p in parts if p)


def three_quarter(uid: str = "v") -> str:
    """Turned towards the viewer's right: the visor, eye, lights and antenna slide right and narrow,
    the near side of the shell shows as a shaded band, and the far fin shrinks and drops behind."""
    sx = 0.9
    near_side = ("M134 236 C130 300 170 360 236 398 C206 360 186 300 184 236 C184 196 196 166 218 146 "
                 "C170 160 136 190 134 236 Z")
    g = [plume(cx=266, y=392, uid=uid),
         fins(left_scale=1.04, right_scale=0.72),
         f'<g transform="translate(256 0) scale({sx} 1) translate(-256 0)">{body(uid)}</g>',
         f'<clipPath id="{uid}tq"><path d="{BODY}" transform="translate(256 0) scale({sx} 1) translate(-256 0)"/></clipPath>'
         f'<path d="{near_side}" fill="{SHELL_DEEP}" fill-opacity="0.5" clip-path="url(#{uid}tq)"/>'
         f'<path d="{BODY}" transform="translate(256 0) scale({sx} 1) translate(-256 0)" fill="none" stroke="{INK}" '
         f'stroke-width="{f(LINE / sx)}" stroke-linejoin="round"/>',
         visor(x=214, w=150, y=188, h=82),
         eye("neutral", cx=300, uid=uid, squash=0.8),
         build_lights(4, ORANGE, cx=300),
         antenna(x=272)]
    return "\n  ".join([shadow(), "<g>" + "\n  ".join(g) + "</g>", hand(118, 338, r=22), hand(402, 326, r=16)])


def side(uid: str = "v") -> str:
    """Profile facing right. Fins sweep back as one stepped silhouette with the slab behind it."""
    prof = ("M300 392 C262 400 200 352 186 272 C176 206 206 140 262 132 C316 126 352 170 352 236 "
            "C352 310 336 376 300 392 Z")
    prof_shade = "M300 392 C262 400 200 352 186 272 C182 246 184 222 190 200 C200 280 240 352 300 392 Z"
    s = 4.4
    fx, fy = 236.0, 200.0  # foot of the near fin, hidden inside the head
    # Far fin: the slab, mirrored so it sweeps back, darker because it is on the far side.
    far = (f'<g transform="translate({f(fx + 84 + 30 * s * 0.9)} {f(fy - 36 * s * 0.9)}) scale({f(-s * 0.9)} {f(s * 0.9)})" '
           f'stroke="{INK}" stroke-width="{f(LINE / s / 0.9)}" stroke-linejoin="round">'
           f'<path fill="{DEEP_EMBER}" d="{MARK_DEPTH}"/><path fill="{EMBER}" d="{MARK_SLAB}"/></g>')
    # Near fin: the steps, which already sweep up and back.
    near = (f'<g transform="translate({f(fx - 18 * s)} {f(fy - 36 * s)}) scale({f(s)})" '
            f'stroke="{INK}" stroke-width="{f(LINE / s)}" stroke-linejoin="round">'
            f'<path fill="{ORANGE}" d="{MARK_STEPS}"/></g>')
    vis = (f'<path d="M318 188 C342 190 356 208 358 232 C360 256 348 272 326 274 L314 274 C324 246 324 214 318 188 Z" '
           f'fill="{INK}"/>'
           f'<ellipse cx="346" cy="232" rx="9" ry="20" fill="url(#{uid}eye)"/>'
           f'<rect x="340" y="212" width="11" height="40" rx="5.5" fill="{SIGNAL_CORE}"/>')
    g = [plume(cx=284, y=388, uid=uid), far, near,
         f'<path d="{prof}" fill="url(#{uid}shell)" stroke="{INK}" stroke-width="{f(LINE)}" stroke-linejoin="round"/>',
         f'<path d="{prof_shade}" fill="{SHELL_DEEP}" fill-opacity="0.7"/>',
         f'<path d="{prof}" fill="none" stroke="{INK}" stroke-width="{f(LINE)}" stroke-linejoin="round"/>',
         vis, antenna(x=286, y=132, bend=10)]
    return "\n  ".join([shadow(cx=272), "<g>" + "\n  ".join(g) + "</g>", hand(372, 340)])


def small(uid: str = "s") -> str:
    """Small-size Vix for 16-64 px: no antenna, hands, plume, lights or gradients; heavier outline."""
    s = 6.4
    ox = 256 - 24 * s
    line = 16
    fins_ = (f'<g transform="translate({f(ox)} 40) scale({s})" stroke="{INK}" stroke-width="{f(line / s)}" '
             f'stroke-linejoin="round"><path fill="{ORANGE}" d="{MARK_STEPS}"/>'
             f'<path fill="{EMBER}" d="{MARK_DEPTH}"/><path fill="{ORANGE}" d="{MARK_SLAB}"/></g>')
    bodyp = ("M256 470 C222 462 110 380 100 268 C92 190 160 140 256 140 C352 140 420 190 412 268 "
             "C402 380 290 462 256 470 Z")
    return "\n  ".join([fins_,
                        f'<path d="{bodyp}" fill="{PAPER}" stroke="{INK}" stroke-width="{line}" stroke-linejoin="round"/>',
                        f'<rect x="146" y="214" width="220" height="112" rx="56" fill="{INK}"/>',
                        f'<rect x="230" y="232" width="52" height="76" rx="26" fill="{SIGNAL_CORE}"/>'])


POSES = {
    "neutral": "Vix, the VICTUS mascot: a small hovering scout drone whose two fins are the arms of the VICTUS V",
    "happy": "Vix happy: eye closed in a smile, hands up",
    "thinking": "Vix thinking: eye glancing up, antenna bent, hand under its chin, thought bubbles",
    "building": "Vix building: focused eye, turning a bolt on an orange block with a wrench",
    "sad": "Vix sad: drooping fins and antenna, low eye with a tear, weak thruster",
    "error": "Vix error: an orange X eye, one build light, a small puff of smoke",
    "celebrating": "Vix celebrating: star eye, hands raised, pixel confetti, strong thruster",
}


def main() -> None:
    root = Path(__file__).resolve().parents[2]
    out = root / "assets/brand/vix"
    out.mkdir(parents=True, exist_ok=True)
    for pose, desc in POSES.items():
        name = "vix.svg" if pose == "neutral" else f"vix-{pose}.svg"
        title = "Vix, the VICTUS mascot" if pose == "neutral" else f"Vix, {pose}"
        (out / name).write_text(wrap(front(pose), title, desc), encoding="utf-8")
    (out / "vix-three-quarter.svg").write_text(
        wrap(three_quarter(), "Vix, three-quarter view", "Vix turned a quarter to the right"), encoding="utf-8")
    (out / "vix-side.svg").write_text(
        wrap(side(), "Vix, side view", "Vix in profile facing right, fins swept back"), encoding="utf-8")
    (out / "vix-small.svg").write_text(
        wrap(small(), "Vix, small", "Vix simplified for sizes from 16 to 64 pixels", uid="s"), encoding="utf-8")


if __name__ == "__main__":
    main()
