# SPDX-License-Identifier: Apache-2.0
"""Contact sheets of library clips for review: a strip of frames per clip, side and front views,
drawn as a skeleton over the ground line (no Blender needed). Used while authoring the packs and
by `build_library.py --sheets`."""
from __future__ import annotations

import numpy as np
from PIL import Image, ImageDraw

BONE = (230, 120, 40)
LEFT = (60, 160, 240)
RIGHT = (240, 80, 90)


def _segments(rig):
    segs = []
    for j, p in enumerate(rig.parent):
        if p is None:
            continue
        n = rig.names[j]
        if n.startswith(("Thumb", "Index", "Middle", "Ring", "Pinky", "Eye", "Jaw")) and not n.endswith(("1.L", "1.R")):
            pass
        col = LEFT if n.endswith(".L") else RIGHT if n.endswith(".R") else BONE
        segs.append((p, j, col))
    return segs


def frames(h, rig, fn, seconds, count):
    out = []
    for i in range(count):
        p = h.pose()
        fn(h.body, p, i / max(1, count - 1))
        _D, P = rig.fk(p)
        out.append(np.array(P))
    return out


def draw_strip(h, rig, name, fn, seconds, count=8, cell=130):
    poses = frames(h, rig, fn, seconds, count)
    W, H = cell * count, cell * 2 + 18
    img = Image.new("RGB", (W, H), (24, 26, 30))
    d = ImageDraw.Draw(img)
    d.text((4, 2), f"{name}  {seconds:.2f}s", fill=(235, 235, 235))
    segs = _segments(rig)
    scale = cell / 2.3
    for i, P in enumerate(poses):
        for row, (ax, sgn) in enumerate(((1, -1.0), (0, 1.0))):  # side view: -Y right; front: X
            ox, oy = i * cell + cell / 2, 18 + row * cell + cell - 8
            d.line([(i * cell + 4, oy), (i * cell + cell - 4, oy)], fill=(80, 80, 90))
            cx = P[0, ax] if False else 0.0
            for a, b, col in segs:
                pa, pb = P[a], P[b]
                d.line([(ox + sgn * (pa[ax] - cx) * scale, oy - pa[2] * scale),
                        (ox + sgn * (pb[ax] - cx) * scale, oy - pb[2] * scale)], fill=col, width=2)
            hd = P[rig.idx("Head")]
            r = 0.1 * scale
            hx, hy = ox + sgn * (hd[ax] - cx) * scale, oy - (hd[2] + 0.1) * scale
            d.ellipse([hx - r, hy - r, hx + r, hy + r], outline=BONE, width=2)
    return img


def sheet(h, rig, clips, path, count=8):
    strips = [draw_strip(h, rig, n, fn, s, count) for n, s, fn in clips]
    W = max(s.width for s in strips)
    img = Image.new("RGB", (W, sum(s.height for s in strips)), (24, 26, 30))
    y = 0
    for s in strips:
        img.paste(s, (0, y))
        y += s.height
    img.save(path)
    return path
