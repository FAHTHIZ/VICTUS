#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Offline preview renderer for the Vix GLB (ADR-0341): numpy only, no GPU, no Blender.

    python3 tools/library/vix_preview.py library/characters/victus_vix.glb out.png [CLIP@SECONDS]

It reads the GLB back (so the previews show what the file really contains), poses it with the
glTF animation samplers, and rasterises it with a z-buffer: GGX specular with a clearcoat layer,
a studio environment, a shadow map from the key light, emissive glow with bloom and an ACES-style
tone curve, rendered at twice the size and downsampled. It is a preview tool, not the engine's
renderer: lighting is close to, but not the same as, VICTUS Studio's.
"""
from __future__ import annotations

import json
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)

from vix_model import accessor_array, read_glb  # noqa: E402


# ---- scene ----------------------------------------------------------------------------------
def q_to_m(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def slerp(a, b, f):
    d = float(a @ b)
    if d < 0:
        b, d = -b, -d
    if d > 0.9995:
        r = a + f * (b - a)
        return r / np.linalg.norm(r)
    th = math.acos(d)
    return (math.sin((1 - f) * th) * a + math.sin(f * th) * b) / math.sin(th)


class Model:
    def __init__(self, path):
        with open(path, "rb") as fh:
            self.j, self.bin = read_glb(fh.read())
        j = self.j
        self.nodes = j["nodes"]
        self.parent = {c: i for i, n in enumerate(self.nodes) for c in n.get("children", [])}
        self.mats = j["materials"]
        self.prims = []
        for m in j["meshes"]:
            ps = []
            for p in m["primitives"]:
                a = p["attributes"]
                uv = accessor_array(j, self.bin, a["TEXCOORD_0"]).astype(float) if "TEXCOORD_0" in a else None
                ps.append((accessor_array(j, self.bin, a["POSITION"]).astype(float),
                           accessor_array(j, self.bin, a["NORMAL"]).astype(float),
                           uv, accessor_array(j, self.bin, p["indices"]).astype(np.int64).reshape(-1, 3),
                           p["material"]))
            self.prims.append(ps)
        self.anims = {}
        for an in j.get("animations", []):
            chans = []
            for ch in an["channels"]:
                s = an["samplers"][ch["sampler"]]
                chans.append((ch["target"]["node"], ch["target"]["path"],
                              accessor_array(j, self.bin, s["input"]).astype(float),
                              accessor_array(j, self.bin, s["output"]).astype(float)))
            self.anims[an["name"]] = chans
        self.flame = None
        if j.get("images"):
            from io import BytesIO
            from PIL import Image
            v = j["bufferViews"][j["images"][0]["bufferView"]]
            raw = self.bin[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]]
            img = np.asarray(Image.open(BytesIO(raw)).convert("RGB"), float) / 255.0
            self.flame = srgb_to_lin(img[:, img.shape[1] // 2])

    def local(self, clip=None, t=0.0):
        trs = []
        for n in self.nodes:
            trs.append([np.array(n.get("translation", [0, 0, 0]), float), np.array(n.get("rotation", [0, 0, 0, 1]), float),
                        np.array(n.get("scale", [1, 1, 1]), float)])
        if clip:
            for node, path, tin, out in self.anims[clip]:
                t2 = min(max(t, tin[0]), tin[-1])
                k = int(np.searchsorted(tin, t2, side="right") - 1)
                k = min(k, len(tin) - 2)
                f = (t2 - tin[k]) / (tin[k + 1] - tin[k])
                i = {"translation": 0, "rotation": 1, "scale": 2}[path]
                trs[node][i] = slerp(out[k], out[k + 1], f) if i == 1 else out[k] * (1 - f) + out[k + 1] * f
        return trs

    def world(self, clip=None, t=0.0):
        trs = self.local(clip, t)
        mats = [None] * len(self.nodes)

        def get(i):
            if mats[i] is None:
                M = np.eye(4)
                tt, r, s = trs[i]
                M[:3, :3] = q_to_m(r) * s
                M[:3, 3] = tt
                mats[i] = get(self.parent[i]) @ M if i in self.parent else M
            return mats[i]
        return [get(i) for i in range(len(self.nodes))]

    def triangles(self, clip=None, t=0.0, yaw=0.0):
        W = self.world(clip, t)
        Ry = np.eye(4)
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
        Ry[:3, :3] = [[c, 0, s], [0, 1, 0], [-s, 0, c]]
        P, N, UV, T, Mi = [], [], [], [], []
        off = 0
        for i, n in enumerate(self.nodes):
            if "mesh" not in n:
                continue
            M = Ry @ W[i]
            nm = np.linalg.inv(M[:3, :3]).T
            for pos, nrm, uv, tri, mat in self.prims[n["mesh"]]:
                P.append(pos @ M[:3, :3].T + M[:3, 3])
                nn = nrm @ nm.T
                N.append(nn / np.linalg.norm(nn, axis=1, keepdims=True))
                UV.append(uv if uv is not None else np.zeros((len(pos), 2)))
                T.append(tri + off)
                Mi.append(np.full(len(pos), mat))
                off += len(pos)
        return np.concatenate(P), np.concatenate(N), np.concatenate(UV), np.concatenate(T), np.concatenate(Mi)


def srgb_to_lin(c):
    c = np.asarray(c, float)
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def lin_to_srgb(c):
    c = np.clip(c, 0, 1)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)


# ---- rasteriser -----------------------------------------------------------------------------
def look_at(eye, target, up=(0, 1, 0)):
    eye, target = np.asarray(eye, float), np.asarray(target, float)
    f = target - eye
    f /= np.linalg.norm(f)
    r = np.cross(f, up)
    r /= np.linalg.norm(r)
    u = np.cross(r, f)
    V = np.eye(4)
    V[0, :3], V[1, :3], V[2, :3] = r, u, -f
    V[:3, 3] = -V[:3, :3] @ eye
    return V


def raster(sx, sy, sz, tri, attrs, W, H):
    """sx, sy in pixels, sz depth (smaller = nearer). attrs (n, k) interpolated per pixel."""
    depth = np.full((H, W), np.inf)
    out = np.zeros((H, W, attrs.shape[1]))
    a, b, c = tri[:, 0], tri[:, 1], tri[:, 2]
    x0 = np.floor(np.minimum(np.minimum(sx[a], sx[b]), sx[c])).astype(int)
    x1 = np.ceil(np.maximum(np.maximum(sx[a], sx[b]), sx[c])).astype(int)
    y0 = np.floor(np.minimum(np.minimum(sy[a], sy[b]), sy[c])).astype(int)
    y1 = np.ceil(np.maximum(np.maximum(sy[a], sy[b]), sy[c])).astype(int)
    keep = (x1 >= 0) & (y1 >= 0) & (x0 < W) & (y0 < H)
    for t in np.nonzero(keep)[0]:
        ia, ib, ic = a[t], b[t], c[t]
        xa, ya, xb, yb, xc, yc = sx[ia], sy[ia], sx[ib], sy[ib], sx[ic], sy[ic]
        area = (xb - xa) * (yc - ya) - (xc - xa) * (yb - ya)
        if abs(area) < 1e-12:
            continue
        X0, X1, Y0, Y1 = max(x0[t], 0), min(x1[t], W - 1), max(y0[t], 0), min(y1[t], H - 1)
        if X1 < X0 or Y1 < Y0:
            continue
        gx, gy = np.meshgrid(np.arange(X0, X1 + 1) + 0.5, np.arange(Y0, Y1 + 1) + 0.5)
        w0 = ((xb - gx) * (yc - gy) - (xc - gx) * (yb - gy)) / area
        w1 = ((xc - gx) * (ya - gy) - (xa - gx) * (yc - gy)) / area
        w2 = 1 - w0 - w1
        m = (w0 >= -1e-9) & (w1 >= -1e-9) & (w2 >= -1e-9)
        if not m.any():
            continue
        z = w0 * sz[ia] + w1 * sz[ib] + w2 * sz[ic]
        blk = depth[Y0:Y1 + 1, X0:X1 + 1]
        m &= z < blk
        if not m.any():
            continue
        blk[m] = z[m]
        ob = out[Y0:Y1 + 1, X0:X1 + 1]
        ob[m] = (w0[m, None] * attrs[ia] + w1[m, None] * attrs[ib] + w2[m, None] * attrs[ic])
    return depth, out


def project(P, V, fov, W, H):
    pc = P @ V[:3, :3].T + V[:3, 3]
    f = 0.5 * H / math.tan(math.radians(fov) / 2)
    zc = -pc[:, 2]
    return W / 2 + f * pc[:, 0] / zc, H / 2 - f * pc[:, 1] / zc, zc


# ---- shading --------------------------------------------------------------------------------


def material_table(model):
    rows = []
    for m in model.mats:
        pbr = m.get("pbrMetallicRoughness", {})
        base = np.array(pbr.get("baseColorFactor", [1, 1, 1, 1])[:3])
        em = np.array(m.get("emissiveFactor", [0, 0, 0])) * m.get("extensions", {}).get(
            "KHR_materials_emissive_strength", {}).get("emissiveStrength", 1.0)
        cc = m.get("extensions", {}).get("KHR_materials_clearcoat", {})
        rows.append(dict(base=base, metal=pbr.get("metallicFactor", 1.0), rough=pbr.get("roughnessFactor", 1.0),
                         em=em, textured="emissiveTexture" in m, cc=cc.get("clearcoatFactor", 0.0),
                         ccr=cc.get("clearcoatRoughnessFactor", 0.0)))
    return rows


def env_light(d):
    """Studio environment radiance for directions d (..., 3): softbox overhead-front-left, a cool
    strip on the right, warm bounce from below, dark walls."""
    y = d[..., 1]
    base = np.where(y[..., None] > 0, srgb_to_lin([0.20, 0.22, 0.26]) * (0.4 + 0.6 * y[..., None]),
                    srgb_to_lin([0.16, 0.14, 0.13]) * (0.5 - 0.3 * y[..., None]))
    soft = np.clip((d @ np.array([-0.45, 0.78, 0.44]) - 0.72) / 0.2, 0, 1) ** 2 * 7.0
    strip = np.clip((d @ np.array([0.9, 0.25, -0.35]) - 0.86) / 0.1, 0, 1) * 3.0
    return base + soft[..., None] * np.array([1.0, 0.97, 0.92]) + strip[..., None] * np.array([0.75, 0.88, 1.0])


def ggx(NdotH, a):
    a2 = a * a
    return a2 / (math.pi * (NdotH * NdotH * (a2 - 1) + 1) ** 2 + 1e-9)


def shade(G, depth, mats, model, cam_pos, key_dir, shadow, plume_pos):
    H, W = depth.shape
    hit = np.isfinite(depth)
    N = G[..., 0:3]
    N = N / np.maximum(np.linalg.norm(N, axis=-1, keepdims=True), 1e-9)
    Pw = G[..., 3:6]
    mid = np.rint(G[..., 6]).astype(int)
    v = G[..., 7]
    Vd = cam_pos - Pw
    Vd /= np.maximum(np.linalg.norm(Vd, axis=-1, keepdims=True), 1e-9)
    N = np.where((np.einsum("ijk,ijk->ij", N, Vd) < 0)[..., None], -N, N) * 1.0
    out = np.zeros((H, W, 3))
    glow = np.zeros((H, W, 3))
    L = key_dir / np.linalg.norm(key_dir)
    for i, m in enumerate(mats):
        sel = hit & (mid == i)
        if not sel.any():
            continue
        n, vv, p = N[sel], Vd[sel], Pw[sel]
        base = np.broadcast_to(m["base"], n.shape)
        rough = max(m["rough"], 0.04)
        NdotL = np.clip(n @ L, 0, 1)
        NdotV = np.clip(np.einsum("ij,ij->i", n, vv), 1e-3, 1)
        Hh = L + vv
        Hh /= np.linalg.norm(Hh, axis=1, keepdims=True)
        NdotH = np.clip(n @ Hh if False else np.einsum("ij,ij->i", n, Hh), 0, 1)
        f0 = 0.04 * (1 - m["metal"]) + base * m["metal"]
        F = f0 + (1 - f0) * ((1 - NdotV) ** 5)[:, None]
        sh = shadow[sel]
        key = np.array([1.0, 0.96, 0.9]) * 2.1
        diff = base * (1 - m["metal"]) / math.pi * (NdotL * sh)[:, None] * key
        spec = (ggx(NdotH, rough * rough) * 0.25 / (NdotV * 0.5 + 0.5))[:, None] * F * (NdotL * sh)[:, None] * key
        # Image-based light: diffuse from the normal, specular from the reflection, blurred by roughness.
        amb = env_light(n) * 0.55 + env_light(-n) * 0.05
        R = 2 * np.einsum("ij,ij->i", n, vv)[:, None] * n - vv
        refl = env_light(R) * (1 - rough) ** 2 + env_light(n) * (1 - (1 - rough) ** 2)
        col = diff + base * (1 - m["metal"]) * amb * 0.9 + spec + F * refl * 0.9
        if m["cc"] > 0:
            Fc = 0.04 + 0.96 * (1 - NdotV) ** 5
            r2 = max(m["ccr"], 0.03)
            spc = ggx(NdotH, r2 * r2) * 0.25 / (NdotV * 0.5 + 0.5) * NdotL * sh
            col = col * (1 - m["cc"] * Fc)[:, None] + m["cc"] * (Fc[:, None] * env_light(R) * 0.9
                                                                 + (Fc * spc)[:, None] * key * 0.5)
        # Warm light from the thruster on nearby surfaces.
        if plume_pos is not None:
            dvec = plume_pos - p
            dist = np.linalg.norm(dvec, axis=1)
            nl = np.clip(np.einsum("ij,ij->i", n, dvec / dist[:, None]), 0, 1)
            col += base * (1 - m["metal"]) * (nl / (1 + 60 * dist ** 2))[:, None] * np.array([1.0, 0.45, 0.15]) * 0.6
        em = m["em"]
        if m["textured"] and model.flame is not None:
            k = np.clip(np.rint(v[sel] * (len(model.flame) - 1)), 0, len(model.flame) - 1).astype(int)
            em = model.flame[k] * 6.0 * (0.55 + 0.45 * NdotV[:, None])
        col = col + em
        out[sel] = col
        if np.any(m["em"] > 0):
            glow[sel] = np.broadcast_to(em, col.shape) * 0.25
    return out, glow, hit


def aces(x):
    a, b, c, d, e = 2.51, 0.03, 2.43, 0.59, 0.14
    return np.clip((x * (a * x + b)) / (x * (c * x + d) + e), 0, 1)


def floor_and_background(H, W, cam, V, fov, key_dir, shadow_fn, plume_pos, exposure):
    """Ground plane (y = 0) with the key shadow, contact darkening and the thruster's warm pool."""
    f = 0.5 * H / math.tan(math.radians(fov) / 2)
    gy, gx = np.meshgrid(np.arange(H) + 0.5, np.arange(W) + 0.5, indexing="ij")
    dirc = np.stack([(gx - W / 2) / f, -(gy - H / 2) / f, -np.ones_like(gx)], -1)
    Rinv = V[:3, :3].T
    d = dirc @ Rinv.T
    d /= np.linalg.norm(d, axis=-1, keepdims=True)
    top = srgb_to_lin(np.array([0x26, 0x29, 0x30]) / 255)
    low = srgb_to_lin(np.array([0x14, 0x15, 0x18]) / 255)
    sky = low + (top - low) * np.clip(0.5 + d[..., 1:2] * 2.5, 0, 1)
    col = sky * 1.0
    t = -cam[1] / np.minimum(d[..., 1], -1e-6)
    on = d[..., 1] < -1e-4
    P = cam + d * t[..., None]
    r = np.sqrt(P[..., 0] ** 2 + P[..., 2] ** 2)
    floor = srgb_to_lin(np.array([0x3A, 0x3D, 0x45]) / 255) * 0.55
    sh = shadow_fn(P.reshape(-1, 3)).reshape(H, W)
    lit = floor * (0.35 + 0.65 * sh[..., None]) * (1 / (1 + 0.08 * r[..., None] ** 2))
    contact = 1 - 0.55 * np.exp(-(r / 0.26) ** 2)
    lit = lit * contact[..., None]
    if plume_pos is not None:
        dd = np.sqrt((P[..., 0] - plume_pos[0]) ** 2 + (P[..., 2] - plume_pos[2]) ** 2 + plume_pos[1] ** 2)
        lit = lit + np.array([1.0, 0.42, 0.12]) * (0.35 * np.exp(-(dd / 0.22) ** 2))[..., None]
    fade = np.clip(1 - (r - 1.4) / 2.5, 0, 1)[..., None]
    col = np.where(on[..., None], lit * fade + sky * (1 - fade), col)
    return col


def render(model, clip=None, t=0.0, size=(512, 512), yaw=-32.0, pitch=9.0, dist=2.7, fov=27.0,
           target=(0.0, 0.47, 0.0), ss=2, exposure=1.0):
    W, H = size[0] * ss, size[1] * ss
    P, N, UV, T, Mi = model.triangles(clip, t, yaw=0.0)
    mats = material_table(model)
    ya, pa = math.radians(yaw), math.radians(pitch)
    target = np.asarray(target, float)
    cam = target + dist * np.array([math.sin(ya) * math.cos(pa), math.sin(pa), math.cos(ya) * math.cos(pa)])
    V = look_at(cam, target)
    key_dir = np.array([-0.55, 0.85, 0.65])
    key_dir /= np.linalg.norm(key_dir)

    # Shadow map (orthographic along the key light).
    Ls = look_at(target + key_dir * 4, target)
    ext, SM = 1.4, 1024
    lp = P @ Ls[:3, :3].T + Ls[:3, 3]
    lsx, lsy = (lp[:, 0] / ext * 0.5 + 0.5) * SM, (0.5 - lp[:, 1] / ext * 0.5) * SM
    # The flame is light, not matter: it casts no shadow.
    caster = np.array([not mats[i]["textured"] for i in Mi[T[:, 0]]])
    sdepth, _ = raster(lsx, lsy, -lp[:, 2], T[caster], np.zeros((len(P), 1)), SM, SM)

    def shadow_fn(Q, bias=0.012):
        q = Q @ Ls[:3, :3].T + Ls[:3, 3]
        x, y = (q[:, 0] / ext * 0.5 + 0.5) * SM, (0.5 - q[:, 1] / ext * 0.5) * SM
        acc = np.zeros(len(Q))
        for ox in (-1.5, 0, 1.5):
            for oy in (-1.5, 0, 1.5):
                xi = np.clip((x + ox).astype(int), 0, SM - 1)
                yi = np.clip((y + oy).astype(int), 0, SM - 1)
                acc += (-q[:, 2] - bias <= sdepth[yi, xi]) | ~np.isfinite(sdepth[yi, xi])
        return acc / 9

    sx, sy, sz = project(P, V, fov, W, H)
    attrs = np.concatenate([N, P, Mi[:, None].astype(float), UV[:, 1:2]], 1)
    depth, G = raster(sx, sy, sz, T, attrs, W, H)
    hit = np.isfinite(depth)
    sh = np.ones((H, W))
    sh[hit] = shadow_fn(G[hit][:, 3:6] + G[hit][:, 0:3] * 0.01, bias=0.01)

    # Thruster light position: the plume node's world origin pushed down a little.
    names = [n["name"] for n in model.nodes]
    Wm = model.world(clip, t)
    plume_pos = Wm[names.index("Plume")][:3, 3] + Wm[names.index("Plume")][:3, :3] @ np.array([0, -0.12, 0])

    col, glow, hit = shade(G, depth, mats, model, cam, key_dir, sh, plume_pos)
    bg = floor_and_background(H, W, cam, V, fov, key_dir, shadow_fn, plume_pos, exposure)
    img = np.where(hit[..., None], col, bg)
    try:
        from scipy.ndimage import gaussian_filter
        bloom = sum(gaussian_filter(glow, (s * ss, s * ss, 0)) * wgt for s, wgt in ((3, 0.6), (10, 0.5), (24, 0.35)))
        img = img + bloom
    except ImportError:
        pass
    img = lin_to_srgb(aces(img * exposure))
    from PIL import Image
    im = Image.fromarray((img * 255 + 0.5).astype(np.uint8))
    return im.resize(size, Image.LANCZOS) if ss > 1 else im


# ---- outputs --------------------------------------------------------------------------------
SHEET = [("Idle_Hover", 0.75), ("Happy_Bounce", 0.5), ("Wave", 1.0), ("Thinking", 0.75), ("Celebrate", 1.3),
         ("Sad_Droop", 0.75), ("Error_Shake", 0.53), ("Fly_Forward", 0.25), ("Turn_Left", 0.45),
         ("Turn_Right", 0.45)]


def _draw_label(im, text, cx, y, size, colour):
    sys.path.insert(0, os.path.join(ROOT, "tools", "brand"))
    from PIL import ImageDraw
    from sheets import ADVANCE, GLYPHS, SPACE, text_width
    d = ImageDraw.Draw(im)
    u = size / 6
    x = cx - text_width(text, size) / 2
    wdt = max(1, int(round(size * 0.16)))
    for ch in text.upper():
        if ch == " ":
            x += SPACE * u
            continue
        for line in GLYPHS[ch]:
            pts = [(x + px * u, y + py * u) for px, py in line]
            d.line(pts, fill=colour, width=wdt, joint="curve")
            for p in (pts[0], pts[-1]):
                d.ellipse([p[0] - wdt / 2, p[1] - wdt / 2, p[0] + wdt / 2, p[1] + wdt / 2], fill=colour)
        x += ADVANCE * u


def render_all(glb, preview_png, sheet_png, brand_png=None):
    from PIL import Image
    model = Model(glb)
    im = render(model, "Idle_Hover", 0.75, (512, 512))
    im.save(preview_png, optimize=True)
    print("wrote", os.path.relpath(preview_png, ROOT))
    cw, chh, cols = 320, 360, 5
    sheet = Image.new("RGB", (cw * cols, chh * 2), (0x1C, 0x1E, 0x22))
    for k, (clip, t) in enumerate(SHEET):
        yaw = -32.0
        if clip == "Fly_Forward":
            yaw = -70.0
        tile = render(model, clip, t, (cw, cw), yaw=yaw, dist=2.9)
        x, y = (k % cols) * cw, (k // cols) * chh
        sheet.paste(tile, (x, y))
        _draw_label(sheet, clip.replace("_", " "), x + cw / 2, y + cw + 12, 18, (0xF4, 0xF1, 0xEC))
    sheet.save(sheet_png, optimize=True)
    print("wrote", os.path.relpath(sheet_png, ROOT))
    if brand_png:
        hero = render(model, "Wave", 1.05, (1024, 1024), yaw=-24.0, dist=2.55)
        hero.save(brand_png, optimize=True)
        print("wrote", os.path.relpath(brand_png, ROOT))


if __name__ == "__main__":
    args = sys.argv[1:]
    m = Model(args[0])
    clip, t = None, 0.0
    if len(args) > 2:
        clip, t = args[2].split("@")[0], float(args[2].split("@")[1])
    render(m, clip, t).save(args[1])
