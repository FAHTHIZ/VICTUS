#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Vix, the VICTUS mascot, as a 3D animated model for the VICTUS Library (ADR-0341).

    python3 tools/library/vix_model.py              # writes library/characters/victus_vix.glb,
                                                    # its previews and the catalogue entry
    python3 tools/library/vix_model.py --check      # fail if a rebuild differs from the committed GLB
    python3 tools/library/vix_model.py --validate   # structural checks of the committed GLB only
    python3 tools/library/vix_model.py --no-previews

The model follows the 2D character sheet (assets/brand/vix/vix-character-sheet.svg, built by
tools/brand/vix.py): every proportion below is read from the sheet's 512 px drawing and scaled by
`K` metres per pixel, so the 3D Vix and the 2D Vix match. Geometry is generated in numpy and
written with the deterministic GLB writer of the character pipeline (tools/characters/gltf.py):
no Blender, no external files, and the bytes depend only on this script.

Node tree (glTF: Y up, +Z forward, +X is Vix's left):

    Vix                       root on the ground, carries extras.victus
      Body                    shell and visor; hovers 0.49 m up
        Eye                   emissive Signal-cyan eye; pivot inside the head, so rotating it
                              slides the eye across the visor and scaling Y blinks
        Fin_Steps, Fin_Slab   the two arms of the VICTUS mark, pivots at their feet
        Antenna > Antenna_Tip
        Hand_L, Hand_R        floating mittens (Socket_Hand_R holds tools)
        Light_1 .. Light_4    the four chest build lights
        Plume                 thruster flame, pivot at its root, scale Y to lengthen
        Socket_Head
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import struct
import sys
import zlib

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools", "characters"))

import gltf  # noqa: E402

ASSET_ID = "victus_vix"
REL_GLB = "characters/victus_vix.glb"
REL_PREVIEW = "characters/victus_vix.png"
REL_SHEET = "characters/victus_vix_clips.png"
LIB = os.path.join(ROOT, "library")
# The Hello Vix sample ships its own copy (projects only load assets from their assets/ folder).
SAMPLE_GLB = os.path.join(ROOT, "samples", "hello_vix", "assets", "models", "victus_vix.glb")
FPS = 30
PIPELINE_VERSION = 1

# ---- proportions from the 512 px sheet drawing ---------------------------------------------
K = 0.56 / 252.0          # metres per sheet pixel: the shell is 252 px (0.56 m) wide
GROUND = 486.0            # sheet y of the ground shadow
BODY_SVG_Y = 266.0        # sheet y of the Body pivot
BODY_Y = (GROUND - BODY_SVG_Y) * K
DEPTH = 0.86              # shell depth / width
FIN_Z = -0.035            # fins sit just behind the centre plane


def lx(x):
    return (x - 256.0) * K


def ly(y):
    return (BODY_SVG_Y - y) * K


# ---- palette (sRGB hex -> linear factors) -------------------------------------------------
def lin(hexcol):
    c = np.array([int(hexcol[i:i + 2], 16) / 255.0 for i in (1, 3, 5)])
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


PALETTE = {"paper": "#F4F1EC", "ink": "#131417", "graphite": "#1C1E22", "slate": "#A3A9B5",
           "orange": "#F57A2E", "ember": "#9A3412", "signal": "#5FE0F2", "glow": "#FFD1AE",
           "deep_ember": "#7C2D12"}


def _mat(name, col, metallic, rough, emissive=None, strength=1.0, clearcoat=None, emissive_tex=None):
    m = {"name": name, "pbrMetallicRoughness": {
        "baseColorFactor": [round(float(x), 5) for x in lin(PALETTE[col])] + [1.0],
        "metallicFactor": metallic, "roughnessFactor": rough}}
    if emissive:
        m["emissiveFactor"] = [round(float(x), 5) for x in lin(PALETTE[emissive])]
        if emissive_tex is not None:
            m["emissiveFactor"] = [1.0, 1.0, 1.0]
            m["emissiveTexture"] = {"index": emissive_tex}
        if strength != 1.0:
            m.setdefault("extensions", {})["KHR_materials_emissive_strength"] = {"emissiveStrength": strength}
    if clearcoat:
        m.setdefault("extensions", {})["KHR_materials_clearcoat"] = {
            "clearcoatFactor": clearcoat[0], "clearcoatRoughnessFactor": clearcoat[1]}
    return m


# ---- small geometry kit -------------------------------------------------------------------
class Mesh:
    def __init__(self):
        self.P, self.N, self.UV, self.T = [], [], [], []
        self.n = 0

    def add(self, P, N, T, UV=None):
        P, N = np.asarray(P, float).reshape(-1, 3), np.asarray(N, float).reshape(-1, 3)
        T = np.asarray(T, np.int64).reshape(-1, 3)
        ln = np.linalg.norm(N, axis=1, keepdims=True)
        if (ln == 0).any():
            raise ValueError("zero-length normal")
        N = N / ln
        # Wind every triangle counter-clockwise around its vertex normals.
        a, b, c = P[T[:, 0]], P[T[:, 1]], P[T[:, 2]]
        g = np.cross(b - a, c - a)
        flip = np.einsum("ij,ij->i", g, N[T].sum(1)) < 0
        T = T.copy()
        T[flip] = T[flip][:, [0, 2, 1]]
        # Drop degenerate triangles (pole fans).
        T = T[np.linalg.norm(g, axis=1) > 1e-14]
        self.P.append(P)
        self.N.append(N)
        self.UV.append(np.zeros((len(P), 2)) if UV is None else np.asarray(UV, float).reshape(-1, 2))
        self.T.append(T + self.n)
        self.n += len(P)
        return self

    def arrays(self):
        return (np.concatenate(self.P), np.concatenate(self.N), np.concatenate(self.UV), np.concatenate(self.T))


def param_surface(fn, nu, nv, wrap_v=True, outward=None):
    """Grid over u in [0,1] (rows) and v in [0,1) or [0,1] (columns) with finite-difference normals."""
    vs = np.arange(nv) / nv if wrap_v else np.linspace(0, 1, nv)
    us = np.linspace(0, 1, nu)
    U, V = np.meshgrid(us, vs, indexing="ij")
    P = fn(U, V)
    e = 1e-4
    Uc = np.clip(U, 2e-3, 1 - 2e-3)
    du = fn(np.minimum(Uc + e, 1), V) - fn(np.maximum(Uc - e, 0), V)
    dv = fn(Uc, V + e) - fn(Uc, V - e) if wrap_v else fn(Uc, np.minimum(V + e, 1)) - fn(Uc, np.maximum(V - e, 0))
    N = np.cross(du, dv)
    if outward is not None:
        s = np.sign(np.einsum("ijk,ijk->ij", N, P - outward).sum())
        N = N * (s if s != 0 else 1)
    cols = nv if wrap_v else nv - 1
    tri = []
    for i in range(nu - 1):
        for j in range(cols):
            j2 = (j + 1) % nv
            a, b, c, d = i * nv + j, i * nv + j2, (i + 1) * nv + j, (i + 1) * nv + j2
            tri += [(a, c, b), (b, c, d)]
    UV = np.stack([V, U], -1)
    return P.reshape(-1, 3), N.reshape(-1, 3), np.array(tri), UV.reshape(-1, 2)


def bezier(p, t):
    p = np.asarray(p, float)
    t = np.asarray(t, float)[..., None]
    if len(p) == 3:
        return (1 - t) ** 2 * p[0] + 2 * (1 - t) * t * p[1] + t ** 2 * p[2]
    return (1 - t) ** 3 * p[0] + 3 * (1 - t) ** 2 * t * p[1] + 3 * (1 - t) * t ** 2 * p[2] + t ** 3 * p[3]


# The shell outline of vix.py (BODY), right half, as two cubic segments in sheet pixels.
SHELL_SEGS = [((256, 128), (338, 128), (390, 172), (382, 240)), ((382, 240), (370, 330), (286, 398), (256, 404))]


def shell_profile(n=400):
    pts = np.concatenate([bezier(SHELL_SEGS[0], np.linspace(0, 1, n)), bezier(SHELL_SEGS[1], np.linspace(0, 1, n))[1:]])
    return lx(pts[:, 0]), ly(pts[:, 1])  # radius, height (height decreasing)


_PR, _PY = shell_profile()


def shell_r(y):
    """Shell half-width at body height y (profile heights are decreasing, so flip for interp)."""
    return np.interp(y, _PY[::-1], _PR[::-1])


def shell_point(x, y, lift=0.0):
    """Front shell surface over (x, y), pushed `lift` metres along the surface normal."""
    r = shell_r(y)
    z = DEPTH * np.sqrt(np.maximum(r * r - x * x, 1e-10))
    h = 1e-5
    dr = (shell_r(y + h) - shell_r(y - h)) / (2 * h)
    n = np.stack([x, -r * dr, z / DEPTH ** 2], -1)
    n = n / np.linalg.norm(n, axis=-1, keepdims=True)
    return np.stack([x, y, z], -1) + n * np.asarray(lift)[..., None], n


def shell_mesh():
    seg_t = 40

    def fn(U, V):
        # u runs top -> bottom over both segments; v around (0 = front).
        s = U * 2
        p = np.where((s < 1)[..., None], bezier(SHELL_SEGS[0], np.clip(s, 0, 1)),
                     bezier(SHELL_SEGS[1], np.clip(s - 1, 0, 1)))
        r, y = lx(p[..., 0]), ly(p[..., 1])
        th = V * 2 * math.pi
        return np.stack([r * np.sin(th), y, DEPTH * r * np.cos(th)], -1)

    P, N, T, UV = param_surface(fn, 2 * seg_t + 1, 72, outward=np.array([0, ly(266), 0]))
    return P, N, T, UV


def stadium(cx, cy, w, h, n):
    """Boundary of a rounded rectangle whose short side is fully round (pill), counter-clockwise."""
    rad = min(w, h) / 2
    hx, hy = w / 2 - rad, h / 2 - rad
    out = []
    quarter = n // 4
    for k, (ox, oy, a0) in enumerate(((hx, hy, 0), (-hx, hy, 90), (-hx, -hy, 180), (hx, -hy, 270))):
        for i in range(quarter):
            a = math.radians(a0 + 90 * i / quarter)
            out.append((cx + ox + rad * math.cos(a), cy + oy + rad * math.sin(a)))
    return np.array(out)


def visor_mesh():
    """Ink visor: a raised pill wrapped onto the shell front (sheet rect 160,186 192x86 rx 43)."""
    x0, x1, y0, y1 = lx(160), lx(352), ly(272), ly(186)
    cy, hh, rad = (y0 + y1) / 2, (y1 - y0) / 2, (y1 - y0) / 2
    hw_flat = (x1 - x0) / 2 - rad
    top_lift, sink = 0.007, -0.004

    def domain(U, V):
        y = y0 + (y1 - y0) * U
        hw = hw_flat + np.sqrt(np.maximum(rad * rad - (y - cy) ** 2, 0))
        return (2 * V - 1) * hw, y

    def top(U, V):
        x, y = domain(U, V)
        # Round the visor's lip: the last few millimetres of the top surface fall to the shell.
        ex = 1 - np.abs(2 * V - 1)
        ey = 1 - np.abs(2 * U - 1)
        edge = np.minimum(ex * (x1 - x0) / 2 / 0.012, ey * hh / 0.012)
        lift = sink + (top_lift - sink) * np.sqrt(np.clip(edge, 0, 1) * (2 - np.clip(edge, 0, 1)))
        return shell_point(x, y, lift)[0]

    return param_surface(top, 24, 64, wrap_v=False, outward=np.array([0, cy, 0]))


def eye_shape(cy_svg=229.0):
    """Pill eye (sheet 30 x 46 px), domed, in Eye-node space (node at the eye's height, z = 0)."""
    ey = ly(cy_svg)
    bound = stadium(0, 0, 30 * K, 46 * K, 64)

    def fn(U, V):
        rho = U
        a = V * len(bound)
        i0 = np.floor(a).astype(int) % len(bound)
        i1 = (i0 + 1) % len(bound)
        f = (a - np.floor(a))[..., None]
        b = bound[i0] * (1 - f) + bound[i1] * f
        x, y = rho * b[..., 0], rho * b[..., 1]
        dome = -0.003 + 0.010 * np.sqrt(np.clip(1 - rho ** 2, 0, 1))
        p, _ = shell_point(x, y + ey, 0.007 + dome)
        return p - np.array([0, ey, 0])

    return param_surface(fn, 10, 64, outward=np.array([0, 0, 0]))


def rounded_box(hx, hy, hz, e=0.28, nu=14, nv=24):
    """Superellipsoid with exponent e (0 = box, 1 = ellipsoid)."""
    def spow(x, p):
        return np.sign(x) * np.abs(x) ** p

    def fn(U, V):
        phi = (U - 0.5) * math.pi
        th = V * 2 * math.pi
        cp, sp = np.cos(phi), np.sin(phi)
        return np.stack([hx * spow(cp, e) * spow(np.cos(th), e), hy * spow(sp, e),
                         hz * spow(cp, e) * spow(np.sin(th), e)], -1)

    return param_surface(fn, nu, nv, outward=np.zeros(3))


def ellipsoid(rx, ry, rz, nu=18, nv=32):
    return rounded_box(rx, ry, rz, e=1.0, nu=nu, nv=nv)


def lathe(profile_r, profile_y, nv=32, center=(0.0, 0.0, 0.0)):
    r, y = np.asarray(profile_r, float), np.asarray(profile_y, float)

    def fn(U, V):
        rr = np.interp(U, np.linspace(0, 1, len(r)), r)
        yy = np.interp(U, np.linspace(0, 1, len(y)), y)
        th = V * 2 * math.pi
        return np.stack([rr * np.sin(th), yy, rr * np.cos(th)], -1) + np.asarray(center)

    return param_surface(fn, len(r), nv, outward=np.array([0, float(np.mean(y)), 0]) + np.asarray(center))


def tube(points, radius, nv=16):
    """Round tube along a polyline, closed with hemispherical-ish caps (small parts only)."""
    pts = np.asarray(points, float)
    n = len(pts)
    P, N = [], []
    for i in range(n):
        d = pts[min(i + 1, n - 1)] - pts[max(i - 1, 0)]
        d /= np.linalg.norm(d)
        a = np.cross(d, [1.0, 0, 0])
        a /= np.linalg.norm(a)
        b = np.cross(d, a)
        for j in range(nv):
            t = 2 * math.pi * j / nv
            nn = a * math.cos(t) + b * math.sin(t)
            P.append(pts[i] + radius * nn)
            N.append(nn)
    T = []
    for i in range(n - 1):
        for j in range(nv):
            j2 = (j + 1) % nv
            q = [i * nv + j, i * nv + j2, (i + 1) * nv + j, (i + 1) * nv + j2]
            T += [(q[0], q[2], q[1]), (q[1], q[2], q[3])]
    return np.array(P), np.array(N), np.array(T)


# ---- fins: the VICTUS mark extruded -------------------------------------------------------
MARK_STEPS = [(0, 0), (12, 0), (12, 9), (16, 9), (16, 18), (20, 18), (20, 27), (24, 27), (24, 36), (12, 36),
              (12, 27), (8, 27), (8, 18), (4, 18), (4, 9), (0, 9)]
MARK_SLAB = [(36, 0), (48, 0), (36, 36), (24, 36)]
FIN_SCALE, FIN_TOP = 5.4, 60.0


def mark_to_body(p):
    p = np.asarray(p, float)
    return np.stack([lx(256 - 24 * FIN_SCALE + FIN_SCALE * p[..., 0]), ly(FIN_TOP + FIN_SCALE * p[..., 1])], -1)


def _ccw(poly):
    a = 0.5 * np.sum(poly[:, 0] * np.roll(poly[:, 1], -1) - np.roll(poly[:, 0], -1) * poly[:, 1])
    return poly if a > 0 else poly[::-1]


def _inset(poly, d):
    out = []
    n = len(poly)
    for i in range(n):
        p0, p1, p2 = poly[i - 1], poly[i], poly[(i + 1) % n]
        e1, e2 = p1 - p0, p2 - p1
        n1 = np.array([-e1[1], e1[0]]) / np.linalg.norm(e1)   # left normal = inside for CCW
        n2 = np.array([-e2[1], e2[0]]) / np.linalg.norm(e2)
        m = n1 + n2
        out.append(p1 + d * m / (1 + n1 @ n2))
    return np.array(out)


def _ear_clip(poly):
    idx = list(range(len(poly)))
    tris = []

    def inside(p, a, b, c):
        def s(p1, p2, p3):
            return (p1[0] - p3[0]) * (p2[1] - p3[1]) - (p2[0] - p3[0]) * (p1[1] - p3[1])
        d1, d2, d3 = s(p, a, b), s(p, b, c), s(p, c, a)
        return not ((d1 < -1e-12 or d2 < -1e-12 or d3 < -1e-12) and (d1 > 1e-12 or d2 > 1e-12 or d3 > 1e-12))

    guard = 0
    while len(idx) > 3 and guard < 10000:
        guard += 1
        for k in range(len(idx)):
            i0, i1, i2 = idx[k - 1], idx[k], idx[(k + 1) % len(idx)]
            a, b, c = poly[i0], poly[i1], poly[i2]
            if (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]) <= 1e-12:
                continue
            if any(inside(poly[j], a, b, c) for j in idx if j not in (i0, i1, i2)):
                continue
            tris.append((i0, i1, i2))
            idx.pop(k)
            break
    tris.append(tuple(idx))
    return tris


def extrude(poly2, thickness, bevel, pivot, z0):
    """Chamfered prism: returns {'cap': (P,N,T), 'side': (P,N,T)} in pivot space (flat shaded)."""
    poly = _ccw(np.asarray(poly2, float))
    inner = _inset(poly, bevel)
    tris = _ear_clip(inner)
    zf, zb = z0 + thickness / 2, z0 - thickness / 2
    piv = np.array([pivot[0], pivot[1], 0.0])
    cap_P, cap_N, cap_T, side_P, side_N, side_T = [], [], [], [], [], []

    def quad(dst, a, b, c, d, hint):
        P, N, T = dst
        nn = np.cross(b - a, d - a)
        nn /= np.linalg.norm(nn)
        if nn @ hint < 0:
            nn = -nn
        base = len(P)
        P += [a, b, c, d]
        N += [nn] * 4
        T += [(base, base + 1, base + 2), (base, base + 2, base + 3)]

    for z, s in ((zf, 1), (zb, -1)):
        base = len(cap_P)
        for p in inner:
            cap_P.append(np.array([p[0], p[1], z]))
            cap_N.append(np.array([0, 0, s], float))
        cap_T += [(base + a, base + b, base + c) if s > 0 else (base + a, base + c, base + b) for a, b, c in tris]
    caps = (cap_P, cap_N, cap_T)
    sides = (side_P, side_N, side_T)
    n = len(poly)
    for i in range(n):
        j = (i + 1) % n
        o0, o1, i0, i1 = poly[i], poly[j], inner[i], inner[j]
        f = lambda p, z: np.array([p[0], p[1], z])  # noqa: E731
        e = (o1 - o0) / np.linalg.norm(o1 - o0)
        out2 = np.array([e[1], -e[0], 0.0])        # right of a CCW edge = outside
        # front chamfer, wall, back chamfer
        quad(caps, f(i0, zf), f(o0, zf - bevel), f(o1, zf - bevel), f(i1, zf), out2 + [0, 0, 1])
        quad(sides, f(o0, zf - bevel), f(o0, zb + bevel), f(o1, zb + bevel), f(o1, zf - bevel), out2)
        quad(caps, f(o0, zb + bevel), f(i0, zb), f(i1, zb), f(o1, zb + bevel), out2 - [0, 0, 1])
    out = {}
    for k, (P, N, T) in (("cap", caps), ("side", sides)):
        out[k] = (np.array(P) - piv, np.array(N), np.array(T))
    return out


# ---- assembly -----------------------------------------------------------------------------
def build_parts():
    """Returns {node: {material: Mesh}} and rest transforms {node: (parent, t)}."""
    parts = {}

    def put(node, mat, P, N, T, UV=None):
        parts.setdefault(node, {}).setdefault(mat, Mesh()).add(P, N, T, UV)

    P, N, T, UV = shell_mesh()
    put("Body", "Vix_Shell", P, N, T)
    P, N, T, UV = visor_mesh()
    put("Body", "Vix_Visor", P, N, T)

    rest = {"Vix": (None, (0, 0, 0)), "Body": ("Vix", (0, BODY_Y, 0))}

    # Eye: node at the eye's height on the head's axis; the mesh sits on the visor in front.
    P, N, T, UV = eye_shape()
    put("Eye", "Vix_Eye", P, N, T)
    rest["Eye"] = ("Body", (0, ly(229), 0))

    # Fins.
    for node, poly, thick, piv_mark, mats in (("Fin_Steps", MARK_STEPS, 0.036, (17, 33), ("Vix_Fin", "Vix_Fin")),
                                              ("Fin_Slab", MARK_SLAB, 0.10, (31, 33), ("Vix_Fin", "Vix_Fin_Depth"))):
        poly_b = mark_to_body(poly)
        piv = mark_to_body(piv_mark)
        ex = extrude(poly_b, thick, 0.006, piv, 0.0)
        # Sweep each fin back from its foot, like ears, so the V reads in depth.
        yaw = math.radians(-14 if node == "Fin_Steps" else 14)
        Ry = np.array([[math.cos(yaw), 0, math.sin(yaw)], [0, 1, 0], [-math.sin(yaw), 0, math.cos(yaw)]])
        for k, mat in (("cap", mats[0]), ("side", mats[1])):
            P, N, T = ex[k]
            put(node, mat, P @ Ry.T, N @ Ry.T, T)
        rest[node] = ("Body", (piv[0], piv[1], FIN_Z))

    # Antenna: stem from the crown, orange tip ball as a child node.
    base_y, tip_y = ly(132), ly(96)
    stem = np.stack([np.zeros(9), np.linspace(0, tip_y - base_y, 9), np.zeros(9)], -1)
    P, N, T = tube(stem, 0.012, 14)
    put("Antenna", "Vix_Graphite", P, N, T)
    P, N, T, UV = ellipsoid(0.012, 0.012, 0.012, 8, 14)
    put("Antenna", "Vix_Graphite", P, N, T)
    rest["Antenna"] = ("Body", (0, base_y, 0.004))
    P, N, T, UV = ellipsoid(15 * K, 15 * K, 15 * K, 14, 24)
    put("Antenna_Tip", "Vix_Tip", P, N, T)
    rest["Antenna_Tip"] = ("Antenna", (0, tip_y - base_y, 0))

    # Hands: soft mittens, slightly flattened, with a graphite cuff ring on the body side.
    for node, x in (("Hand_R", 104), ("Hand_L", 408)):
        r = 23 * K
        P, N, T, UV = ellipsoid(r * 0.94, r, r * 0.92, 16, 28)
        put(node, "Vix_Shell", P, N, T)
        side = -1 if node == "Hand_R" else 1
        ring = np.stack([np.full(25, -side * r * 0.70), 0.62 * r * np.cos(np.linspace(0, 2 * math.pi, 25)),
                         0.62 * r * np.sin(np.linspace(0, 2 * math.pi, 25))], -1)
        P, N, T = tube(ring[:-1].tolist() + [ring[0].tolist(), ring[1].tolist()], 0.0055, 10)
        put(node, "Vix_Graphite", P, N, T)
        rest[node] = ("Body", (lx(x), ly(330), 0.05))

    # Chest build lights: four rounded squares stepping up to Vix's left, on the shell.
    size, gap = 15, 7
    x0 = 256 - (4 * size + 3 * gap) / 2
    for i in range(4):
        cx, cy = x0 + i * (size + gap) + size / 2, 322 - i * 5 + size / 2
        p, n = shell_point(np.array(lx(cx)), np.array(ly(cy)), 0.0)
        P, N, T, UV = rounded_box(size / 2 * K, size / 2 * K, 0.007, e=0.3, nu=10, nv=20)
        R = _frame_from_normal(n)
        put(f"Light_{i + 1}", "Vix_Light", P @ R.T, N @ R.T, T)
        rest[f"Light_{i + 1}"] = ("Body", tuple(float(v) for v in p))

    # Plume: the sheet's quadratic flame (half width 26 px, tip 91 px below its root).
    t = np.linspace(0, 0.5, 18)
    q = bezier(((230, 392), (256, 574), (282, 392)), t)
    pr = np.concatenate([[0.0], lx(256) - lx(q[:, 0])])
    py = np.concatenate([[0.012], ly(q[:, 1]) - ly(392)])
    P, N, T, UV = lathe(pr, py, 28)
    # v along the flame (0 at the root, 1 at the tip) for the emissive gradient.
    UV = np.stack([np.full(len(P), 0.5), np.clip(-P[:, 1] / (ly(392) - ly(483)), 0, 1)], -1)
    put("Plume", "Vix_Plume", P, N, T, UV)
    rest["Plume"] = ("Body", (0, ly(392), 0))

    rest["Socket_Head"] = ("Body", (0, ly(128), 0))
    rest["Socket_Hand_R"] = ("Hand_R", (0, 0, 0))
    return parts, rest


def _frame_from_normal(n):
    z = np.asarray(n, float).reshape(3)
    z = z / np.linalg.norm(z)
    x = np.cross([0, 1.0, 0], z)
    x /= np.linalg.norm(x)
    y = np.cross(z, x)
    return np.stack([x, y, z], 1)


NODE_ORDER = ["Vix", "Body", "Eye", "Fin_Steps", "Fin_Slab", "Antenna", "Antenna_Tip", "Hand_R", "Hand_L",
              "Light_1", "Light_2", "Light_3", "Light_4", "Plume", "Socket_Head", "Socket_Hand_R"]
ANIMATED = ["Body", "Eye", "Fin_Steps", "Fin_Slab", "Antenna", "Antenna_Tip", "Hand_R", "Hand_L",
            "Light_1", "Light_2", "Light_3", "Light_4", "Plume"]


# ---- animation ----------------------------------------------------------------------------
def quat_euler(x=0.0, y=0.0, z=0.0):
    """Degrees, applied X then Y then Z (q = qz * qy * qx), as glTF [x, y, z, w]."""
    def q(axis, a):
        h = math.radians(a) / 2
        v = [0.0, 0.0, 0.0]
        v[axis] = math.sin(h)
        return np.array(v + [math.cos(h)])
    return qmul(q(2, z), qmul(q(1, y), q(0, x)))


def qmul(a, b):
    x1, y1, z1, w1 = a
    x2, y2, z2, w2 = b
    return np.array([w1 * x2 + x1 * w2 + y1 * z2 - z1 * y2, w1 * y2 - x1 * z2 + y1 * w2 + z1 * x2,
                     w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2, w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2])


def ease(x):
    x = min(max(x, 0.0), 1.0)
    return x * x * (3 - 2 * x)


def env(t, a, b, c, d):
    """0 before a, eases to 1 by b, holds, eases back to 0 between c and d."""
    if t <= a or t >= d:
        return 0.0
    if t < b:
        return ease((t - a) / (b - a))
    if t <= c:
        return 1.0
    return 1.0 - ease((t - c) / (d - c))


TAU = 2 * math.pi


class Pose(dict):
    """node -> {'t': (dx,dy,dz), 'r': (rx,ry,rz) degrees, 's': (sx,sy,sz)} offsets from rest."""

    def at(self, node):
        return self.setdefault(node, {"t": [0.0, 0.0, 0.0], "r": [0.0, 0.0, 0.0], "s": [1.0, 1.0, 1.0]})

    def move(self, node, t=None, r=None, s=None):
        p = self.at(node)
        if t is not None:
            p["t"] = [a + b for a, b in zip(p["t"], t)]
        if r is not None:
            p["r"] = [a + b for a, b in zip(p["r"], r)]
        if s is not None:
            p["s"] = [a * b for a, b in zip(p["s"], s)]
        return self


def hover(p, t, period, amp=0.022, sway=1.6, hands=True):
    """The base float every clip builds on: a slow bob with the hands, antenna and flame lagging."""
    w = TAU / period
    p.move("Body", t=(0, amp * math.sin(w * t), 0), r=(0, 0, sway * math.sin(w * t * 1 + 0.6)))
    if hands:
        for h, ph in (("Hand_R", 0.9), ("Hand_L", 1.3)):
            p.move(h, t=(0, -0.6 * amp * math.sin(w * t - ph), 0.004 * math.sin(w * t)))
    p.move("Antenna", r=(0, 0, -2.5 * math.sin(w * t - 0.8)))
    p.move("Plume", s=(1 + 0.04 * math.sin(4 * w * t), 1 - 0.10 * math.sin(w * t) + 0.05 * math.sin(6 * w * t),
                       1 + 0.04 * math.sin(4 * w * t)))


def blink(p, t, at, length=0.16):
    if at <= t <= at + length:
        k = math.sin(math.pi * (t - at) / length)
        p.move("Eye", s=(1 + 0.15 * k, 1 - 0.9 * k, 1))


def clip_idle(t, T):
    p = Pose()
    hover(p, t, T)
    blink(p, t, 1.9)
    p.move("Eye", r=(0, 6 * math.sin(TAU * t / T) * env(t, 0.2, 0.6, 1.2, 1.6), 0))
    p.move("Fin_Steps", r=(0, 0, 1.2 * math.sin(TAU * t / T - 1.0)))
    p.move("Fin_Slab", r=(0, 0, -1.2 * math.sin(TAU * t / T - 1.0)))
    return p


def clip_happy(t, T):
    p = Pose()
    ph = TAU * t / T
    b = abs(math.sin(ph))                      # two hops per cycle
    p.move("Body", t=(0, 0.09 * b, 0), r=(0, 0, 4 * math.sin(ph)),
           s=(1 + 0.05 * (1 - b) ** 4, 1 - 0.06 * (1 - b) ** 4, 1 + 0.05 * (1 - b) ** 4))
    p.move("Eye", s=(1.25, 0.42, 1), t=(0, 0.012, 0))      # squinting smile
    p.move("Fin_Steps", r=(0, 0, 10 + 6 * math.sin(2 * ph)))
    p.move("Fin_Slab", r=(0, 0, -10 - 6 * math.sin(2 * ph)))
    for h, sgn in (("Hand_R", -1), ("Hand_L", 1)):
        p.move(h, t=(sgn * 0.03, 0.10 + 0.05 * math.sin(2 * ph - 0.8), 0.05))
    p.move("Antenna", r=(0, 0, -8 * math.sin(2 * ph - 1.2)))
    p.move("Antenna_Tip", s=(1.1, 1.1, 1.1))
    p.move("Plume", s=(1.1, 1.25 - 0.35 * b, 1.1))
    for i in range(4):
        k = 1 + 0.25 * max(0.0, math.sin(2 * ph - i * 0.9))
        p.move(f"Light_{i + 1}", s=(k, k, 1))
    return p


def clip_wave(t, T):
    p = Pose()
    hover(p, t, T, amp=0.015)
    up = env(t, 0.0, 0.45, T - 0.5, T)
    wave = math.sin(TAU * 1.5 * (t - 0.45) / 1.5) if 0.45 <= t <= T - 0.5 else 0.0
    # Right hand rises beside the head and swings side to side; the body leans into it.
    p.move("Hand_R", t=(0.02 * up + 0.07 * wave * up, 0.30 * up, 0.08 * up), r=(0, 0, 25 * wave * up))
    p.move("Body", r=(0, -8 * up, -5 * up))
    p.move("Eye", s=(1 + 0.2 * up, 1 - 0.55 * up, 1), t=(0, 0.01 * up, 0))
    p.move("Fin_Steps", r=(0, 0, 6 * up * math.sin(TAU * t / 0.75)))
    p.move("Antenna", r=(0, 0, 6 * wave * up))
    return p


def clip_thinking(t, T):
    p = Pose()
    hover(p, t, T, amp=0.012, sway=0.6)
    w = TAU * t / T
    # Right hand under the "chin", head tilted, eye glancing up-left and up-right, antenna ticking.
    p.move("Hand_R", t=(0.17, 0.09, 0.20), r=(0, 0, 10))
    p.move("Hand_L", t=(-0.02, -0.06, 0.02))
    p.move("Body", r=(4, 6 * math.sin(w), 8))
    p.move("Eye", r=(-6, 18 * math.sin(w), 0), s=(0.9, 0.82, 1))
    p.move("Antenna", r=(0, 0, -10 + 6 * math.sin(3 * w)))
    p.move("Antenna_Tip", s=[1 + 0.15 * max(0.0, math.sin(3 * w))] * 3)
    p.move("Fin_Steps", r=(0, 0, 3 * math.sin(w)))
    p.move("Fin_Slab", r=(0, 0, -5))
    for i in range(4):
        k = 1 + 0.3 * max(0.0, math.sin(4 * w - i * 1.2))
        p.move(f"Light_{i + 1}", s=(k, k, 1))
    return p


def clip_celebrate(t, T):
    p = Pose()
    hover(p, t, T, amp=0.01)
    jump = env(t, 0.15, 0.55, 0.95, 1.5)
    spin = ease((t - 0.35) / 0.9) * 360 if t > 0.35 else 0.0
    crouch = env(t, 0.0, 0.15, 0.15, 0.35) - 0.6 * env(t, 1.35, 1.55, 1.55, 1.85)
    p.move("Body", t=(0, 0.28 * jump - 0.04 * crouch, 0), r=(0, spin, 0),
           s=(1 + 0.06 * crouch, 1 - 0.08 * crouch, 1 + 0.06 * crouch))
    up = env(t, 0.1, 0.45, 1.4, T)
    for h, sgn in (("Hand_R", -1), ("Hand_L", 1)):
        p.move(h, t=(sgn * 0.06 * up, 0.42 * up, 0.04 * up),
               r=(0, 0, sgn * 20 * up * math.sin(TAU * t / 0.4)))
    p.move("Eye", s=(1 + 0.3 * up, 1 - 0.5 * up, 1), t=(0, 0.012 * up, 0))
    p.move("Fin_Steps", r=(0, 0, 18 * up))
    p.move("Fin_Slab", r=(0, 0, -18 * up))
    p.move("Plume", s=(1 + 0.3 * jump, 1 + 1.1 * jump, 1 + 0.3 * jump))
    p.move("Antenna_Tip", s=[1 + 0.4 * up] * 3)
    for i in range(4):
        k = 1 + 0.45 * env(t, 0.5 + 0.12 * i, 0.6 + 0.12 * i, 1.2, 1.5)
        p.move(f"Light_{i + 1}", s=(k, k, 1.2))
    return p


def clip_sad(t, T):
    p = Pose()
    w = TAU * t / T
    p.move("Body", t=(0, -0.06 + 0.012 * math.sin(w), 0), r=(10 + 1.5 * math.sin(w), 0, 0))
    for h, sgn in (("Hand_R", -1), ("Hand_L", 1)):
        p.move(h, t=(-sgn * 0.04, -0.07 + 0.008 * math.sin(w - 1), 0.03))
    p.move("Eye", t=(0, -0.012, 0), r=(8, 0, 0), s=(0.9, 0.7 + 0.04 * math.sin(2 * w), 1))
    p.move("Fin_Steps", r=(0, 0, 22 + 2 * math.sin(w - 0.6)))
    p.move("Fin_Slab", r=(0, 0, -22 - 2 * math.sin(w - 0.6)))
    p.move("Antenna", r=(18, 0, 0))
    p.move("Antenna_Tip", s=(0.85, 0.85, 0.85))
    p.move("Plume", s=(0.8, 0.55 + 0.06 * math.sin(3 * w), 0.8))
    for i in range(4):
        k = 0.6 if i else 1.0      # one light left on
        p.move(f"Light_{i + 1}", s=(k, k, 0.6))
    return p


def clip_error(t, T):
    p = Pose()
    hover(p, t, T, amp=0.008)
    shake = env(t, 0.02, 0.12, 0.85, T - 0.05)
    s = math.sin(TAU * t / 0.12)
    p.move("Body", t=(0.012 * s * shake, -0.02 * shake, 0), r=(0, 4 * s * shake, 7 * s * shake))
    p.move("Eye", s=(1 + 0.35 * shake, 1 - 0.75 * shake, 1), r=(0, -8 * s * shake, 0))
    p.move("Antenna", r=(0, 0, 14 * math.sin(TAU * t / 0.09) * shake))
    p.move("Antenna_Tip", s=[1 - 0.3 * shake] * 3)
    p.move("Fin_Steps", r=(0, 0, 8 * shake + 4 * s * shake))
    p.move("Fin_Slab", r=(0, 0, -8 * shake - 4 * s * shake))
    for h, sgn in (("Hand_R", -1), ("Hand_L", 1)):
        p.move(h, t=(sgn * 0.03 * shake, 0.03 * shake * math.sin(TAU * t / 0.12 + sgn), 0.0))
    sputter = 0.5 + 0.5 * math.sin(TAU * t / 0.07)
    p.move("Plume", s=(1, 1 - 0.6 * shake * sputter, 1))
    for i in range(4):
        on = 1.0 if (int(t / 0.1) + i) % 2 == 0 or shake < 0.5 else 0.55
        p.move(f"Light_{i + 1}", s=(on, on, 1))
    return p


def clip_fly(t, T):
    p = Pose()
    w = TAU * t / T
    p.move("Body", t=(0, 0.05 + 0.012 * math.sin(w), 0), r=(22 + 2 * math.sin(w), 0, 2.5 * math.sin(w + 0.5)))
    for h, sgn, ph in (("Hand_R", -1, 0.0), ("Hand_L", 1, 1.2)):
        p.move(h, t=(sgn * 0.02, -0.03 + 0.012 * math.sin(w - ph), -0.12), r=(-25, 0, 0))
    p.move("Fin_Steps", r=(-20, 0, 6 + 2 * math.sin(2 * w)))
    p.move("Fin_Slab", r=(-20, 0, -6 - 2 * math.sin(2 * w)))
    p.move("Antenna", r=(-24 + 3 * math.sin(2 * w), 0, 0))
    p.move("Eye", t=(0, 0.008, 0), r=(-4, 0, 0))
    p.move("Plume", s=(1.08 + 0.04 * math.sin(6 * w), 1.75 + 0.15 * math.sin(4 * w), 1.08 + 0.04 * math.sin(6 * w)))
    return p


def make_turn(sign):
    def clip(t, T):
        p = Pose()
        hover(p, t, T, amp=0.01)
        k = ease(t / T)
        lean = math.sin(math.pi * t / T)
        p.move("Body", r=(0, sign * 90 * k, -sign * 9 * lean))
        # The eye looks into the turn first, then recentres.
        p.move("Eye", r=(0, sign * 20 * env(t, 0.0, 0.15, 0.35, 0.7), 0))
        p.move("Fin_Steps", r=(0, 0, sign * 6 * lean))
        p.move("Fin_Slab", r=(0, 0, sign * 6 * lean))
        p.move("Antenna", r=(0, 0, sign * 12 * lean))
        for h in ("Hand_R", "Hand_L"):
            p.move(h, t=(0, 0, -0.03 * lean))
        return p
    return clip


CLIPS = [
    # name, seconds, loop, function, tags, description, root motion (m/s forward), root yaw (deg)
    ("Idle_Hover", 3.0, True, clip_idle, ("idle", "hover"),
     "Floats on its thruster with a slow bob; hands and antenna lag behind, the eye glances and blinks.", 0, 0),
    ("Happy_Bounce", 1.0, True, clip_happy, ("happy", "emote", "bounce"),
     "Two hops per cycle with a squash on each landing, smiling squint, fins flapping, hands up.", 0, 0),
    ("Wave", 2.4, False, clip_wave, ("greeting", "emote", "wave"),
     "Raises the right hand beside the head, waves three times and lowers it; starts and ends at rest.", 0, 0),
    ("Thinking", 3.0, True, clip_thinking, ("thinking", "emote", "idle"),
     "Hand under the visor, head tilted, eye glancing up from side to side, antenna and build lights ticking.", 0, 0),
    ("Celebrate", 2.0, False, clip_celebrate, ("celebrate", "emote", "jump", "victory"),
     "Crouches, jumps and spins once with both hands up, fins flared, thruster roaring and the build lights "
     "popping in turn; lands back at rest.", 0, 0),
    ("Sad_Droop", 3.0, True, clip_sad, ("sad", "emote", "idle"),
     "Sinks and slumps forward, fins drooped, antenna bent, eye low, thruster weak; one build light left.", 0, 0),
    ("Error_Shake", 1.2, False, clip_error, ("error", "emote", "shake"),
     "Shudders side to side with the eye squeezed, antenna buzzing, thruster sputtering and the lights "
     "blinking; starts and ends at rest.", 0, 0),
    ("Fly_Forward", 1.0, True, clip_fly, ("fly", "locomotion", "move"),
     "Pitched forward 22 degrees in flight, fins and antenna swept back, hands trailing, long flame. In place; "
     "move the entity forward (about 3 m/s).", 3.0, 0),
    ("Turn_Left", 0.8, False, make_turn(1), ("turn", "locomotion"),
     "Turns 90 degrees left on the spot, banking into the turn (root yaw +90): the body ends turned, so "
     "rotate the entity by +90 degrees when the clip ends.", 0, 90),
    ("Turn_Right", 0.8, False, make_turn(-1), ("turn", "locomotion"),
     "Turns 90 degrees right on the spot, banking into the turn (root yaw -90): the body ends turned, so "
     "rotate the entity by -90 degrees when the clip ends.", 0, -90),
]


def bake_clip(fn, seconds, loop, rest):
    n = int(round(seconds * FPS))
    times = np.arange(n + 1) / FPS
    times[-1] = seconds
    tracks = {node: {"t": [], "r": [], "s": []} for node in ANIMATED}
    for t in times:
        pose = fn(float(t), seconds)
        for node in ANIMATED:
            off = pose.get(node, {"t": [0, 0, 0], "r": [0, 0, 0], "s": [1, 1, 1]})
            base_t = np.asarray(rest[node][1], float)
            tracks[node]["t"].append(base_t + np.asarray(off["t"]))
            tracks[node]["r"].append(quat_euler(*off["r"]))
            tracks[node]["s"].append(np.asarray(off["s"], float))
    out = {}
    for node, tr in tracks.items():
        T_, R_, S_ = np.array(tr["t"]), np.array(tr["r"]), np.array(tr["s"])
        for i in range(1, len(R_)):           # keep quaternions on one hemisphere
            if R_[i] @ R_[i - 1] < 0:
                R_[i] = -R_[i]
        if loop:
            # The motion functions are periodic in the clip length; prove it, then make the seam exact.
            for name, a in (("translation", T_), ("scale", S_)):
                err = np.abs(a[-1] - a[0]).max()
                if err > 1e-6:
                    raise SystemExit(f"{fn.__name__}: {node} {name} is not periodic (seam error {err:.2e})")
            if abs(abs(float(R_[-1] @ R_[0])) - 1) > 1e-9:
                raise SystemExit(f"{fn.__name__}: {node} rotation is not periodic")
            T_[-1], S_[-1] = T_[0], S_[0]
            R_[-1] = R_[0] if R_[-1] @ R_[0] > 0 else -R_[0]
        out[node] = (T_, R_, S_)
    return times, out


# ---- PNG (emissive gradient for the flame) -------------------------------------------------
def png_bytes(rgb):
    h, w, _ = rgb.shape
    raw = b"".join(b"\x00" + rgb[y].astype(np.uint8).tobytes() for y in range(h))

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def flame_gradient():
    """4 x 64 sRGB strip: hot core at the root, orange, then deep ember at the tip (v = 0 -> 1)."""
    stops = [(0.0, "#FFF4E8"), (0.18, "#FFD1AE"), (0.5, "#F57A2E"), (0.85, "#C2410C"), (1.0, "#7C2D12")]
    img = np.zeros((64, 4, 3))
    for y in range(64):
        v = y / 63
        for (a, ca), (b, cb) in zip(stops, stops[1:]):
            if a <= v <= b:
                f = (v - a) / (b - a)
                c0 = np.array([int(ca[i:i + 2], 16) for i in (1, 3, 5)])
                c1 = np.array([int(cb[i:i + 2], 16) for i in (1, 3, 5)])
                img[y, :] = np.rint(c0 * (1 - f) + c1 * f)
                break
    return png_bytes(img)


# ---- GLB ----------------------------------------------------------------------------------
def build():
    parts, rest = build_parts()
    w = gltf.Writer()
    w.j["asset"]["generator"] = "VICTUS Library Vix pipeline (tools/library/vix_model.py)"
    w.j["asset"]["copyright"] = "CC0-1.0, VICTUS"
    w.used_ext.update({"KHR_materials_emissive_strength", "KHR_materials_clearcoat"})
    flame_tex = w.texture(w.image("Vix_Flame_Gradient", flame_gradient(), "image/png"))
    mats = {
        "Vix_Shell": _mat("Vix_Shell", "paper", 0.0, 0.32, clearcoat=(0.6, 0.12)),
        "Vix_Visor": _mat("Vix_Visor", "ink", 0.0, 0.08, clearcoat=(1.0, 0.03)),
        "Vix_Eye": _mat("Vix_Eye", "signal", 0.0, 0.2, emissive="signal", strength=6.0),
        "Vix_Fin": _mat("Vix_Fin", "orange", 0.0, 0.38, clearcoat=(0.3, 0.2)),
        "Vix_Fin_Depth": _mat("Vix_Fin_Depth", "ember", 0.0, 0.45),
        "Vix_Graphite": _mat("Vix_Graphite", "graphite", 0.7, 0.32),
        "Vix_Tip": _mat("Vix_Tip", "orange", 0.0, 0.3, emissive="orange", strength=1.5),
        "Vix_Light": _mat("Vix_Light", "orange", 0.0, 0.3, emissive="orange", strength=3.0),
        "Vix_Plume": _mat("Vix_Plume", "orange", 0.0, 0.6, emissive="orange", strength=5.0,
                          emissive_tex=flame_tex),
    }
    mat_index = {k: w.material(v) for k, v in mats.items()}

    nodes, tris, bounds = {}, 0, []
    world = {}
    for name in NODE_ORDER:
        parent, t = rest[name]
        idx = w.node(name, parent=None if parent is None else nodes[parent], t=np.asarray(t, float),
                     root=parent is None)
        nodes[name] = idx
        world[name] = (np.zeros(3) if parent is None else world[parent]) + np.asarray(t, float)
        if name in parts:
            prims = []
            for mname in sorted(parts[name]):
                P, N, UV, T = parts[name][mname].arrays()
                tris += len(T)
                bounds.append(P + world[name])
                attrs = {"POSITION": w.accessor(P, target=gltf.ARRAY, minmax=True),
                         "NORMAL": w.accessor(N, target=gltf.ARRAY)}
                if "emissiveTexture" in mats[mname]:      # only the flame is textured
                    attrs["TEXCOORD_0"] = w.accessor(UV, target=gltf.ARRAY)
                itype = gltf.USHORT if len(P) <= 65535 else gltf.UINT
                prims.append({"attributes": attrs,
                              "indices": w.accessor(T.reshape(-1), itype, target=gltf.ELEMENT),
                              "material": mat_index[mname], "mode": 4})
            w.j["nodes"][idx]["mesh"] = w.mesh(f"{name}_Mesh", prims)

    meta = []
    for name, seconds, loop, fn, tags, desc, speed, yaw in CLIPS:
        times, tracks = bake_clip(fn, seconds, loop, rest)
        ch = []
        for node in ANIMATED:
            T_, R_, S_ = tracks[node]
            for path, vals in (("translation", T_), ("rotation", R_), ("scale", S_)):
                if np.abs(vals - vals[0]).max() < 1e-7:
                    ch.append((nodes[node], path, times[[0, -1]], vals[[0, 0]]))
                else:
                    ch.append((nodes[node], path, times, vals))
        w.animation(name, ch)
        m = {"name": name, "seconds": seconds, "loop": loop, "tags": list(tags), "description": desc}
        if speed:
            m["rootMotion"] = [0.0, 0.0, float(speed)]
        if yaw:
            m["rootYaw"] = float(yaw)
        meta.append(m)

    allp = np.concatenate(bounds)
    lo, hi = allp.min(0), allp.max(0)
    size = [round(float(hi[0] - lo[0]), 3), round(float(hi[2] - lo[2]), 3), round(float(hi[1] - lo[1]), 3)]
    extras = {"kind": "character", "category": "Characters", "pipeline": "tools/library/vix_model.py",
              "pipelineVersion": PIPELINE_VERSION, "fps": FPS, "licence": "CC0-1.0", "author": "VICTUS",
              "clips": meta, "sockets": ["Socket_Hand_R", "Socket_Head"],
              "source": "assets/brand/vix/vix-character-sheet.svg", "triangles": int(tris)}
    w.j["nodes"][nodes["Vix"]]["extras"] = {"victus": json.dumps(extras)}
    data = w.tobytes()
    return data, {"triangles": int(tris), "materials": sorted(mats), "clips": meta, "size": size}


# ---- validation ---------------------------------------------------------------------------
COMP = {5126: ("<f4", 4), 5123: ("<u2", 2), 5125: ("<u4", 4), 5121: ("u1", 1)}
NCOMP = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


def read_glb(data):
    magic, version, length = struct.unpack_from("<III", data, 0)
    assert magic == 0x46546C67 and version == 2 and length == len(data), "bad GLB header"
    jl, jt = struct.unpack_from("<II", data, 12)
    assert jt == 0x4E4F534A and jl % 4 == 0, "bad JSON chunk"
    j = json.loads(data[20:20 + jl])
    bl, bt = struct.unpack_from("<II", data, 20 + jl)
    assert bt == 0x004E4942 and 28 + jl + bl == len(data), "bad BIN chunk"
    return j, data[28 + jl:28 + jl + bl]


def accessor_array(j, binc, i):
    a = j["accessors"][i]
    v = j["bufferViews"][a["bufferView"]]
    dt, size = COMP[a["componentType"]]
    n = NCOMP[a["type"]]
    off = v.get("byteOffset", 0) + a.get("byteOffset", 0)
    assert off + a["count"] * n * size <= v.get("byteOffset", 0) + v["byteLength"], f"accessor {i} overruns its view"
    assert v.get("byteOffset", 0) + v["byteLength"] <= len(binc), f"view of accessor {i} overruns the buffer"
    arr = np.frombuffer(binc, dt, a["count"] * n, off)
    return arr.reshape(a["count"], n) if n > 1 else arr


def validate(data):
    """Structural checks; returns a list of problems (empty when the file is good)."""
    bad = []
    j, binc = read_glb(data)
    if j["asset"].get("version") != "2.0":
        bad.append("asset.version is not 2.0")
    if j["buffers"][0]["byteLength"] > len(binc):
        bad.append("buffer longer than the BIN chunk")
    names = [n["name"] for n in j["nodes"]]
    for need in NODE_ORDER:
        if need not in names:
            bad.append(f"missing node {need}")
    # Every node reachable once from the scene.
    seen = []

    def walk(i):
        seen.append(i)
        for c in j["nodes"][i].get("children", []):
            walk(c)
    for r in j["scenes"][j["scene"]]["nodes"]:
        walk(r)
    if sorted(seen) != list(range(len(j["nodes"]))):
        bad.append("node tree is not a single tree covering every node")
    for m in j["meshes"]:
        for p in m["primitives"]:
            pos = accessor_array(j, binc, p["attributes"]["POSITION"])
            acc = j["accessors"][p["attributes"]["POSITION"]]
            if not (np.allclose(acc["min"], pos.min(0), atol=1e-6) and np.allclose(acc["max"], pos.max(0), atol=1e-6)):
                bad.append(f"{m['name']}: POSITION min/max do not match the data")
            nrm = accessor_array(j, binc, p["attributes"]["NORMAL"])
            if np.abs(np.linalg.norm(nrm, axis=1) - 1).max() > 1e-4:
                bad.append(f"{m['name']}: normals are not unit length")
            idx = accessor_array(j, binc, p["indices"])
            if idx.max() >= len(pos) or len(idx) % 3:
                bad.append(f"{m['name']}: index out of range or not triangles")
            if not np.isfinite(pos).all():
                bad.append(f"{m['name']}: non-finite positions")
            if p["material"] >= len(j["materials"]):
                bad.append(f"{m['name']}: material index out of range")
    root = next(n for n in j["nodes"] if n["name"] == "Vix")
    meta = json.loads(root["extras"]["victus"])
    clip_meta = {c["name"]: c for c in meta["clips"]}
    anims = {a["name"]: a for a in j["animations"]}
    if set(clip_meta) != set(anims):
        bad.append("extras.victus.clips and the glTF animations differ")
    for name, a in anims.items():
        targets = set()
        for ch in a["channels"]:
            node, path = ch["target"]["node"], ch["target"]["path"]
            if node >= len(j["nodes"]) or path not in ("translation", "rotation", "scale"):
                bad.append(f"{name}: bad channel target {node}/{path}")
                continue
            targets.add((node, path))
            s = a["samplers"][ch["sampler"]]
            tin = accessor_array(j, binc, s["input"])
            out = accessor_array(j, binc, s["output"])
            if len(tin) != len(out):
                bad.append(f"{name}: sampler input/output counts differ")
            if np.any(np.diff(tin) <= 0):
                bad.append(f"{name}: key times not increasing")
            ia = j["accessors"][s["input"]]
            if abs(ia["min"][0] - tin.min()) > 1e-6 or abs(ia["max"][0] - tin.max()) > 1e-6:
                bad.append(f"{name}: input accessor min/max wrong")
            if abs(float(tin[-1]) - clip_meta.get(name, {}).get("seconds", -1)) > 1e-4 and len(tin) > 2:
                bad.append(f"{name}: last key is not at the clip length")
            if path == "rotation" and np.abs(np.linalg.norm(out, axis=1) - 1).max() > 1e-5:
                bad.append(f"{name}: non-unit quaternion on node {j['nodes'][node]['name']}")
            if not np.isfinite(out).all():
                bad.append(f"{name}: non-finite key values")
            if clip_meta.get(name, {}).get("loop"):
                if path == "rotation":
                    err = 1 - abs(float(out[0] @ out[-1]))
                else:
                    err = float(np.abs(out[0] - out[-1]).max())
                if err > 1e-6:
                    bad.append(f"{name}: loop seam on {j['nodes'][node]['name']}.{path} ({err:.2e})")
        want = {(names.index(n), p) for n in ANIMATED for p in ("translation", "rotation", "scale")}
        if targets != want:
            bad.append(f"{name}: does not key every animated node")
    return bad


def validate_khronos(path):
    """Runs the Khronos glTF-Validator through Node when it is installed (npm i gltf-validator)."""
    import shutil
    import subprocess
    node = shutil.which("node")
    if not node:
        return None
    script = ("const v=require('gltf-validator');const fs=require('fs');"
              "v.validateBytes(new Uint8Array(fs.readFileSync(process.argv[1]))).then(r=>{"
              "console.log(JSON.stringify(r.issues));}).catch(e=>{console.error(e);process.exit(2);});")
    env = dict(os.environ)
    for cand in (os.environ.get("GLTF_VALIDATOR_DIR", ""), "/tmp/gv/node_modules"):
        if cand and os.path.isdir(os.path.join(cand, "gltf-validator")):
            env["NODE_PATH"] = cand
    r = subprocess.run([node, "-e", script, path], capture_output=True, text=True, env=env)
    if r.returncode != 0:
        return None
    return json.loads(r.stdout)


# ---- catalogue ----------------------------------------------------------------------------
DESCRIPTION = ("Vix, the VICTUS mascot, as a low-poly animated 3D character matching the brand character sheet: "
               "Paper shell, Ink visor with an emissive Signal-cyan eye, the two arms of the VICTUS mark as fins, "
               "antenna, floating hands, four chest build lights and a thruster flame. Node animation (no skin) "
               "on Body, Eye, Fin_Steps, Fin_Slab, Antenna, Hand_L/R, Light_1-4 and Plume. "
               "Clips: Idle_Hover, Happy_Bounce, Wave, Thinking, Celebrate, Sad_Droop, Error_Shake, Fly_Forward, "
               "Turn_Left, Turn_Right.")


def catalogue_entry(data, info):
    clips = info["clips"]
    return {
        "id": ASSET_ID, "name": "Vix (VICTUS Mascot)", "type": "model", "category": "Characters",
        "description": DESCRIPTION,
        "tags": ["vix", "mascot", "robot", "character", "victus", "brand", "animated", "hover", "cute"],
        "author": "VICTUS", "licence": "CC0-1.0",
        "files": [{"path": REL_GLB, "bytes": len(data), "md5": hashlib.md5(data).hexdigest(),
                   "sha256": hashlib.sha256(data).hexdigest()}],
        "preview": REL_PREVIEW,
        "clips": [c["name"] for c in clips], "clipCount": len(clips),
        "triangles": info["triangles"], "materials": info["materials"],
        "sockets": ["Socket_Hand_R", "Socket_Head"], "size": info["size"],
        "seconds": round(sum(c["seconds"] for c in clips), 2),
    }


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true", help="fail if a rebuild differs from the committed GLB")
    ap.add_argument("--validate", action="store_true", help="only validate the committed GLB")
    ap.add_argument("--no-previews", action="store_true")
    args = ap.parse_args(argv)
    path = os.path.join(LIB, REL_GLB)

    if args.validate:
        with open(path, "rb") as fh:
            data = fh.read()
        bad = validate(data)
        if not os.path.exists(SAMPLE_GLB) or open(SAMPLE_GLB, "rb").read() != data:
            bad.append("samples/hello_vix/assets/models/victus_vix.glb differs from the library GLB "
                       "(run tools/library/vix_model.py)")
        issues = validate_khronos(path)
        if issues is not None:
            print(f"Khronos glTF-Validator: {issues['numErrors']} errors, {issues['numWarnings']} warnings")
            bad += [f"Khronos {m['code']} {m.get('pointer', '')}: {m['message']}"
                    for m in issues["messages"] if m["severity"] == 0]
        for b in bad:
            print("error:", b)
        print(f"{REL_GLB}: {'ok' if not bad else f'{len(bad)} problem(s)'}")
        return 1 if bad else 0

    data, info = build()
    bad = validate(data)
    if bad:
        for b in bad:
            print("error:", b)
        return 1
    if args.check:
        same = all(os.path.exists(p) and open(p, "rb").read() == data for p in (path, SAMPLE_GLB))
        print(f"{REL_GLB}: {'up to date' if same else 'out of date (run tools/library/vix_model.py)'}")
        return 0 if same else 1

    for out in (path, SAMPLE_GLB):
        os.makedirs(os.path.dirname(out), exist_ok=True)
        with open(out, "wb") as fh:
            fh.write(data)
    issues = validate_khronos(path)
    if issues is not None:
        print(f"Khronos glTF-Validator: {issues['numErrors']} errors, {issues['numWarnings']} warnings, "
              f"{issues['numInfos']} infos, {issues['numHints']} hints")
        for m in issues["messages"]:
            if m["severity"] <= 1:
                print("  ", m["code"], m.get("pointer", ""), m["message"])
        if issues["numErrors"]:
            return 1
    if not args.no_previews:
        import vix_preview
        vix_preview.render_all(path, os.path.join(LIB, REL_PREVIEW), os.path.join(LIB, REL_SHEET))

    from build_library import CATALOGUE, _load_catalogue
    cat = _load_catalogue()
    entry = catalogue_entry(data, info)
    # Replace in place, or insert at the sorted (type, id) slot, leaving the
    # order of every other entry untouched so the diff is only Vix.
    ids = [a["id"] for a in cat["assets"]]
    if ASSET_ID in ids:
        cat["assets"][ids.index(ASSET_ID)] = entry
    else:
        key = (entry["type"], entry["id"])
        at = next((i for i, a in enumerate(cat["assets"]) if (a.get("type", ""), a["id"]) > key), len(ids))
        cat["assets"].insert(at, entry)
    with open(CATALOGUE, "w") as fh:
        json.dump(cat, fh, indent=1)
        fh.write("\n")
    print(f"{REL_GLB}: {info['triangles']} triangles, {len(info['clips'])} clips, {len(data) / 1024:.0f} KB, "
          f"size {info['size']} m")
    return 0


if __name__ == "__main__":
    sys.exit(main())
