"""Procedural, tileable PBR texture sets for the VICTUS Library props (ADR-0280).

Every set is generated from a fixed seed with numpy, so a rebuild is reproducible:

    base colour (sRGB JPEG), normal (JPEG, OpenGL / glTF convention, +Y up) and ORM (R occlusion,
    G roughness, B metallic, the glTF metallicRoughness layout with occlusion in red).

    python3 tools/library/textures.py OUT_DIR [--size 512] [--only wood_planks,brass]

Materials are deliberately physically plausible: dielectric base colours stay inside
30-240 sRGB, metals have metallic 1 with base colours from measured reflectance (steel,
iron, brass), and roughness carries the wear (scratches, grime, polish on edges of use).
"""
from __future__ import annotations

import argparse
import os

import numpy as np
from PIL import Image

# ---- tileable noise ----------------------------------------------------------------------------


def _lattice(rng, n):
    return rng.random((n, n), dtype=np.float64)


def value_noise(size, cells, rng, sx=1.0, sy=1.0):
    """Tileable smooth value noise in [0,1]; `cells` lattice cells across the tile."""
    cx = max(1, int(round(cells * sx)))
    cy = max(1, int(round(cells * sy)))
    g = rng.random((cy, cx))
    y = (np.arange(size) + 0.5) / size * cy
    x = (np.arange(size) + 0.5) / size * cx
    y0 = np.floor(y).astype(int)
    x0 = np.floor(x).astype(int)
    fy = y - y0
    fx = x - x0
    fy = fy * fy * (3 - 2 * fy)
    fx = fx * fx * (3 - 2 * fx)
    y1 = (y0 + 1) % cy
    x1 = (x0 + 1) % cx
    y0 %= cy
    x0 %= cx
    a = g[np.ix_(y0, x0)]
    b = g[np.ix_(y0, x1)]
    c = g[np.ix_(y1, x0)]
    d = g[np.ix_(y1, x1)]
    fx = fx[None, :]
    fy = fy[:, None]
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy


def fbm(size, cells, rng, octaves=5, gain=0.5, sx=1.0, sy=1.0):
    total = np.zeros((size, size))
    amp = 1.0
    norm = 0.0
    for o in range(octaves):
        total += amp * value_noise(size, cells * (2 ** o), rng, sx, sy)
        norm += amp
        amp *= gain
    return total / norm


def ridged(size, cells, rng, octaves=4, sx=1.0, sy=1.0):
    n = fbm(size, cells, rng, octaves, 0.5, sx, sy)
    return 1.0 - np.abs(n * 2 - 1)


def scratches(size, rng, count, length=(0.03, 0.2), width=1):
    """Thin random line scratches (tile-wrapped) as a 0..1 mask."""
    m = np.zeros((size, size))
    for _ in range(count):
        x, y = rng.random(2) * size
        ang = rng.random() * np.pi
        ln = rng.uniform(*length) * size
        steps = int(ln)
        t = np.arange(steps)
        xs = (x + np.cos(ang) * t).astype(int) % size
        ys = (y + np.sin(ang) * t).astype(int) % size
        fade = np.sin(np.linspace(0, np.pi, steps)) * rng.uniform(0.4, 1.0)
        for w in range(width):
            np.maximum.at(m, ((ys + w) % size, xs), fade)
    return m


def blur(a, r=1):
    out = a.copy()
    for _ in range(r):
        out = (out + np.roll(out, 1, 0) + np.roll(out, -1, 0) + np.roll(out, 1, 1) + np.roll(out, -1, 1)) / 5
    return out


def normal_from_height(h, strength):
    dx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * 0.5 * strength
    dy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * 0.5 * strength
    # Image rows go down; glTF normal maps are +Y up (OpenGL), so the row gradient flips.
    n = np.stack([-dx, dy, np.ones_like(h)], -1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    return n * 0.5 + 0.5


def cavity_ao(h, r=3, k=2.5):
    return np.clip(1 - np.maximum(blur(h, r) - h, 0) * k, 0, 1)


def mix(a, b, t):
    t = t[..., None] if np.ndim(t) == 2 else t
    return a * (1 - t) + b * t


def rgb(*c):
    return np.array(c, dtype=np.float64) / 255.0


def plank_pattern(size, rng, planks, vertical=True):
    """Plank id per pixel, gap mask and per-plank offsets."""
    coord = np.arange(size) / size
    u = np.tile(coord[None, :], (size, 1)) if vertical else np.tile(coord[:, None], (1, size))
    pid = np.floor(u * planks).astype(int)
    frac = u * planks - pid
    gap = np.clip(1 - np.minimum(frac, 1 - frac) * planks * size / 2.5 / size * 6, 0, 1)
    return pid, gap ** 2


# ---- material recipes --------------------------------------------------------------------------
# Each returns (base_rgb float HxWx3 linear-ish sRGB values 0..1, height 0..1, rough 0..1,
# metal 0..1, ao 0..1, normal strength).


def wood(size, rng, light, dark, planks=0, ring_freq=22.0, rough=(0.55, 0.75), vertical=True, knots=6):
    s = size
    y, x = np.mgrid[0:s, 0:s] / s
    along, across = (y, x) if vertical else (x, y)
    # Long grain: low-frequency warp of the ring coordinate plus streaks stretched along the board.
    warp = fbm(s, 2, rng, 3, 0.45, sx=0.5 if vertical else 1, sy=1 if vertical else 0.5)
    pid = np.zeros((s, s), int)
    gap = np.zeros((s, s))
    if planks:
        pid, gap = plank_pattern(s, rng, planks, vertical)
    offs = rng.random(max(planks, 1) + 1)
    phase = across * ring_freq * (1 + offs[pid] * 0.3) + warp * 1.3 + offs[pid] * 13
    ring = np.sin(phase * np.pi * 2) * 0.5 + 0.5
    ring = ring ** 4
    streak = fbm(s, 48, rng, 3, sx=1 if vertical else 0.04, sy=0.04 if vertical else 1)
    fine = fbm(s, 96, rng, 2, sx=1 if vertical else 0.08, sy=0.08 if vertical else 1)
    tone = 0.3 * ring + 0.5 * streak + 0.2 * fine
    # knots: dark elliptical swirls
    for _ in range(knots):
        kx, ky = rng.random(2)
        dxk = np.minimum(np.abs(x - kx), 1 - np.abs(x - kx))
        dyk = np.minimum(np.abs(y - ky), 1 - np.abs(y - ky))
        if vertical:
            d = np.sqrt((dxk * 3.0) ** 2 + (dyk * 1.1) ** 2)
        else:
            d = np.sqrt((dxk * 1.1) ** 2 + (dyk * 3.0) ** 2)
        tone = np.maximum(tone, np.clip(1 - d * 18, 0, 1) ** 1.5 * 0.9)
    plank_tint = (offs[pid] - 0.5) * 0.18
    base = mix(rgb(*light), rgb(*dark), np.clip(tone + plank_tint[...], 0, 1))
    base = mix(base, rgb(30, 20, 14), gap * 0.85)
    height = 1 - tone * 0.25 - gap * 0.9 - fine * 0.1
    r = rough[0] + (rough[1] - rough[0]) * (fine * 0.6 + ring * 0.4) + gap * 0.2
    return base, height, np.clip(r, 0, 1), np.zeros((s, s)), cavity_ao(height, 2, 3), 1.6


def painted_metal(size, rng, paint, under=(105, 108, 112), wear=0.35, rough=0.42, dents=True):
    s = size
    chip_n = fbm(s, 6, rng, 6)
    edge = ridged(s, 4, rng, 4)
    chips = np.clip((chip_n * 0.7 + edge * 0.3 - (1 - wear * 0.45)) * 9, 0, 1)
    scr = scratches(s, rng, 60, (0.02, 0.12)) * 0.8
    grime = fbm(s, 3, rng, 5)
    pbase = rgb(*paint) * (0.92 + fbm(s, 24, rng, 3)[..., None] * 0.12)
    pbase = mix(pbase, pbase * 0.6, np.clip(grime - 0.55, 0, 1) * 1.5)
    steel = rgb(*under) * (0.85 + fbm(s, 64, rng, 2)[..., None] * 0.2)
    bare = np.clip(chips + scr * 0.7, 0, 1)
    base = mix(pbase, steel, bare)
    orange = fbm(s, 90, rng, 2)
    height = 0.6 + orange * 0.03 - bare * 0.25
    if dents:
        height -= blur(np.clip(fbm(s, 5, rng, 3) - 0.62, 0, 1), 4) * 0.8
    r = rough + orange * 0.08 + grime * 0.12 - bare * 0.12
    metal = bare
    return base, height, np.clip(r, 0.05, 1), metal, cavity_ao(height, 2, 1.5), 3.0


def brushed_metal(size, rng, color, rough=0.32, anis=True, smudge=0.15):
    s = size
    streak = fbm(s, 64, rng, 4, sx=0.02, sy=1) if anis else fbm(s, 32, rng, 4)
    smudges = fbm(s, 4, rng, 5)
    scr = scratches(s, rng, 120, (0.01, 0.06))
    base = rgb(*color) * (0.94 + streak[..., None] * 0.1 - smudges[..., None] * smudge * 0.3)
    height = streak * 0.15 - scr * 0.2
    r = rough + streak * 0.08 + smudges * smudge + scr * 0.1
    return base, height, np.clip(r, 0.05, 1), np.ones((s, s)), np.ones((s, s)), 1.2


def cast_iron(size, rng, rust=0.4):
    s = size
    pits = np.clip(fbm(s, 48, rng, 3) - 0.6, 0, 1) * 3
    rust_m = np.clip((fbm(s, 5, rng, 6) - (1 - rust * 0.6)) * 5, 0, 1)
    rust_c = mix(rgb(110, 52, 28), rgb(160, 88, 44), fbm(s, 30, rng, 3))
    iron = rgb(58, 58, 60) * (0.85 + fbm(s, 40, rng, 3)[..., None] * 0.3)
    base = mix(iron, rust_c, rust_m)
    height = 0.5 - pits * 0.3 + rust_m * 0.1 + fbm(s, 70, rng, 2) * 0.1
    r = 0.55 + rust_m * 0.35 + pits * 0.1
    metal = 1 - rust_m
    return base, height, np.clip(r, 0, 1), metal, cavity_ao(height, 2, 2), 3.0


def brass(size, rng):
    s = size
    tarnish = np.clip((fbm(s, 4, rng, 5) - 0.45) * 2.2, 0, 1)
    base = mix(rgb(222, 178, 92), rgb(130, 112, 62), tarnish * 0.7)
    scr = scratches(s, rng, 80, (0.01, 0.05))
    r = 0.22 + tarnish * 0.3 + scr * 0.1
    return base, -scr * 0.2, np.clip(r, 0, 1), np.ones((s, s)), np.ones((s, s)), 1.0


def concrete(size, rng, tint=(150, 148, 142)):
    s = size
    n = fbm(s, 6, rng, 6)
    pores = np.clip(fbm(s, 120, rng, 2) - 0.68, 0, 1) * 4
    stains = np.clip(fbm(s, 3, rng, 5) - 0.5, 0, 1)
    base = rgb(*tint) * (0.82 + n[..., None] * 0.3 - stains[..., None] * 0.4 - pores[..., None] * 0.3)
    height = n * 0.4 - pores * 0.6
    r = 0.82 + n * 0.1 + pores * 0.08
    return base, height, np.clip(r, 0, 1), np.zeros((s, s)), cavity_ao(height, 2, 3), 2.5


def stone(size, rng, tint=(128, 122, 112), moss=0.0):
    s = size
    n = fbm(s, 4, rng, 7)
    cracks = np.clip(ridged(s, 5, rng, 4) - 0.82, 0, 1) * 6
    speck = fbm(s, 160, rng, 2)
    base = rgb(*tint) * (0.7 + n[..., None] * 0.5 + (speck[..., None] - 0.5) * 0.2)
    base = mix(base, rgb(70, 64, 58), cracks * 0.6)
    if moss:
        mm = np.clip((fbm(s, 6, rng, 5) - (1 - moss)) * 5, 0, 1)
        base = mix(base, rgb(76, 92, 46), mm * 0.85)
    height = n * 0.8 - cracks * 0.6 + speck * 0.1
    r = 0.78 + n * 0.15
    return base, height, np.clip(r, 0, 1), np.zeros((s, s)), cavity_ao(height, 3, 3), 4.0


def rubber(size, rng, color=(32, 32, 34)):
    s = size
    n = fbm(s, 80, rng, 2)
    base = rgb(*color) * (0.9 + n[..., None] * 0.2)
    return base, n * 0.2, 0.85 + n * 0.1, np.zeros((s, s)), np.ones((s, s)), 1.0


def fabric(size, rng, color, weave=96):
    s = size
    y, x = np.mgrid[0:s, 0:s] / s
    w = (np.sin(x * weave * np.pi * 2) * np.sin(y * weave * np.pi * 2)) * 0.5 + 0.5
    n = fbm(s, 10, rng, 4)
    base = rgb(*color) * (0.8 + w[..., None] * 0.15 + n[..., None] * 0.15)
    return base, w * 0.5 + n * 0.2, 0.9 + w * 0.08, np.zeros((s, s)), cavity_ao(w, 1, 1), 1.5


def tile_grid(size, rng, color, grout=(70, 70, 70), tiles=4):
    s = size
    y, x = np.mgrid[0:s, 0:s] / s
    fx = (x * tiles) % 1
    fy = (y * tiles) % 1
    g = np.clip(1 - np.minimum(np.minimum(fx, 1 - fx), np.minimum(fy, 1 - fy)) * tiles * 40, 0, 1)
    n = fbm(s, 8, rng, 4)
    base = mix(rgb(*color) * (0.92 + n[..., None] * 0.12), rgb(*grout), g)
    return base, 1 - g * 0.8 + n * 0.05, 0.3 + g * 0.6 + n * 0.1, np.zeros((s, s)), cavity_ao(1 - g, 2, 2), 3.0


RECIPES = {
    "wood_planks": lambda s, r: wood(s, r, (176, 120, 72), (104, 62, 34), planks=5),
    "wood_door_oak": lambda s, r: wood(s, r, (150, 98, 56), (82, 48, 26), ring_freq=14, knots=2),
    "wood_crate": lambda s, r: wood(s, r, (206, 170, 120), (148, 110, 68), planks=0, ring_freq=30, rough=(0.7, 0.9), knots=4, vertical=False),
    "wood_dark": lambda s, r: wood(s, r, (110, 70, 44), (52, 30, 18), ring_freq=18, rough=(0.35, 0.55), knots=1),
    "wood_painted_teal": lambda s, r: painted_metal(s, r, (54, 110, 112), under=(150, 108, 66), wear=0.3, rough=0.55, dents=False),
    "steel_painted_green": lambda s, r: painted_metal(s, r, (82, 104, 86)),
    "steel_painted_grey": lambda s, r: painted_metal(s, r, (128, 132, 136), wear=0.25),
    "steel_painted_yellow": lambda s, r: painted_metal(s, r, (214, 168, 38), wear=0.45),
    "steel_painted_red": lambda s, r: painted_metal(s, r, (150, 36, 30), wear=0.3),
    "steel_painted_blue": lambda s, r: painted_metal(s, r, (44, 74, 118), wear=0.3),
    "steel_brushed": lambda s, r: brushed_metal(s, r, (196, 198, 200)),
    "steel_dark": lambda s, r: brushed_metal(s, r, (92, 94, 98), rough=0.45, anis=False, smudge=0.25),
    "iron_cast": lambda s, r: cast_iron(s, r, 0.35),
    "iron_rusty": lambda s, r: cast_iron(s, r, 0.85),
    "brass": lambda s, r: brass(s, r),
    "concrete": lambda s, r: concrete(s, r),
    "stone_granite": lambda s, r: stone(s, r, (124, 120, 116)),
    "stone_sandstone": lambda s, r: stone(s, r, (182, 150, 110)),
    "stone_mossy": lambda s, r: stone(s, r, (110, 110, 104), moss=0.45),
    "rubber": lambda s, r: rubber(s, r),
    "fabric_red": lambda s, r: fabric(s, r, (142, 38, 40)),
    "fabric_grey": lambda s, r: fabric(s, r, (96, 98, 104)),
    "tile_white": lambda s, r: tile_grid(s, r, (222, 222, 216)),
}


def generate(name, size=512, seed=None):
    rng = np.random.default_rng(seed if seed is not None else (abs(hash_name(name)) % (2 ** 32)))
    base, height, rough, metal, ao, strength = RECIPES[name](size, rng)
    base = np.clip(base, 0, 1)
    height = np.asarray(height, dtype=np.float64)
    if height.ndim == 0:
        height = np.full((size, size), float(height))
    rough = np.broadcast_to(np.asarray(rough, dtype=np.float64), (size, size))
    n = normal_from_height(height, strength * size / 128)
    orm = np.stack([ao, rough, metal], -1)
    to8 = lambda a: Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8))
    return to8(base), to8(n), to8(orm)


def hash_name(name):
    h = 2166136261
    for c in name.encode():
        h = ((h ^ c) * 16777619) & 0xFFFFFFFF
    return h


def write_set(name, out_dir, size=512):
    os.makedirs(out_dir, exist_ok=True)
    b, n, o = generate(name, size)
    paths = {}
    for key, img in (("base", b), ("normal", n), ("orm", o)):
        p = os.path.join(out_dir, f"{name}_{key}.jpg")
        img.save(p, quality=92 if key == "normal" else 90, optimize=True)
        paths[key] = p
    return paths


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--size", type=int, default=512)
    ap.add_argument("--only", default="")
    a = ap.parse_args()
    names = [n for n in a.only.split(",") if n] or list(RECIPES)
    for n in names:
        write_set(n, a.out, a.size)
        print(n)


if __name__ == "__main__":
    main()
