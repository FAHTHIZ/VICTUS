# SPDX-License-Identifier: Apache-2.0
"""Head and hull helpers for the basic mannequins (basic.py): a featureless head shell shrink-wrapped
by a quad cube-sphere, convex hull surfaces and Taubin smoothing."""
from __future__ import annotations

import os
from dataclasses import dataclass

import numpy as np
from scipy import ndimage
from scipy.spatial import cKDTree

import fit
import gear
from meshops import Quads, repack_islands, triangulate, vertex_normals



# Face labels of the Armor part (bake masks and per-piece looks).
ARMOR_KINDS = ("plate", "boot", "pod", "core", "helmet", "emblem", "collar")


def _edges(f):
    e = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 3]], f[:, [3, 0]]])
    return np.unique(np.sort(e, 1), axis=0)


def taubin(v, f, mask, iters=12, lam=0.5, mu=-0.53):
    """Volume-preserving Laplacian smoothing (Taubin 1995) of the vertices where mask > 0."""
    e = _edges(f)
    deg = np.bincount(e.reshape(-1), minlength=len(v)).astype(float)
    deg = np.maximum(deg, 1)
    v = v.copy()
    m = mask[:, None]
    for _ in range(iters):
        for k in (lam, mu):
            acc = np.zeros_like(v)
            np.add.at(acc, e[:, 0], v[e[:, 1]])
            np.add.at(acc, e[:, 1], v[e[:, 0]])
            v = v + k * m * (acc / deg[:, None] - v)
    return v


def smooth01(t):
    t = np.clip(t, 0, 1)
    return t * t * (3 - 2 * t)


# ---- head --------------------------------------------------------------------------------


class Head:
    """The featureless head: radial function r(dir) about `c` of the blurred head volume, cut by
    the jaw plane."""

    def __init__(self, J, body_v, body_f, plane, blur=0.013, cell=0.0025):
        self.J = J
        eye = 0.5 * (J["Eye.L"][0] + J["Eye.R"][0])
        self.eye = eye
        self.c = np.array([0.0, eye[1] + 0.078, eye[2] + 0.004])
        self.plane = plane  # (origin, normal pointing down/out of the head)
        tri = triangulate(body_f)
        cen = body_v[tri].mean(1)
        po, pn = plane
        keep = ((cen - po) @ pn < 0.03) & (np.linalg.norm(cen - self.c, axis=1) < 0.2)
        tri = tri[keep]
        # Dense surface samples with normals (signs the distance field).
        a, b, cc = body_v[tri[:, 0]], body_v[tri[:, 1]], body_v[tri[:, 2]]
        fn = np.cross(b - a, cc - a)
        area = 0.5 * np.linalg.norm(fn, axis=1)
        fn /= np.maximum(2 * area[:, None], 1e-12)
        rng = np.random.default_rng(7)
        cnt = np.maximum(1, np.rint(area / (0.0012 ** 2)).astype(int))
        ti = np.repeat(np.arange(len(tri)), cnt)
        r1, r2 = rng.random(len(ti)), rng.random(len(ti))
        s = np.sqrt(r1)
        pts = a[ti] * (1 - s)[:, None] + b[ti] * (s * (1 - r2))[:, None] + cc[ti] * (s * r2)[:, None]
        nrm = fn[ti]
        lo = self.c - 0.16
        n = int(np.ceil(0.32 / cell)) + 1
        g = np.stack(np.meshgrid(*[lo[k] + np.arange(n) * cell for k in range(3)], indexing="ij"), -1).reshape(-1, 3)
        d, nn = cKDTree(pts).query(g, workers=-1)
        inside = ((g - pts[nn]) * nrm[nn]).sum(1) < 0
        occ = (inside & (d < 0.12)).reshape(n, n, n)
        # The nearest sample's normal can mis-sign voxels far from the surface (a detached pocket
        # behind an ear at the grid's edge, which the hull and the hair cards would wrap): keep
        # only the volume connected to the head's centre.
        occ[:3], occ[-3:], occ[:, :3], occ[:, -3:], occ[:, :, :3], occ[:, :, -3:] = (False,) * 6
        lab, _ = ndimage.label(occ)
        ci = tuple(np.clip(np.rint((self.c - lo) / cell).astype(int), 0, n - 1))
        if lab[ci] > 0:
            occ = lab == lab[ci]
        occ = occ.astype(float)
        occ = ndimage.gaussian_filter(occ, blur / cell)
        self.occ, self.lo, self.cell, self.n = occ, lo, cell, n

    def density(self, p):
        idx = ((p - self.lo) / self.cell).T
        o = ndimage.map_coordinates(self.occ, idx, order=1, mode="constant", cval=0.0)
        po, pn = self.plane
        h = (p - po) @ pn  # > 0 below the cut
        return np.minimum(o, 0.5 - h / 0.008)

    def inflated(self, amount):
        return Inflated(self, amount)

    def radius(self, d):
        d = d / np.linalg.norm(d, axis=1, keepdims=True)
        rs = np.linspace(0.01, 0.16, 301)
        P = self.c[None, None, :] + d[:, None, :] * rs[None, :, None]
        D = self.density(P.reshape(-1, 3)).reshape(len(d), len(rs))
        out = D >= 0.5
        # Outermost inside sample, then bisection to the 0.5 level.
        last = len(rs) - 1 - np.argmax(out[:, ::-1], axis=1)
        lo, hi = rs[last], rs[np.minimum(last + 1, len(rs) - 1)]
        for _ in range(16):
            mid = 0.5 * (lo + hi)
            v = self.density(self.c + d * mid[:, None])
            lo = np.where(v >= 0.5, mid, lo)
            hi = np.where(v >= 0.5, hi, mid)
        return 0.5 * (lo + hi)

    def surface(self, d):
        d = d / np.linalg.norm(d, axis=1, keepdims=True)
        return self.c + d * self.radius(d)[:, None]


class Inflated:
    """The head's radial surface pushed out along each direction by amount(dir) metres: the
    helmet, the visor glass and the glyphs are built on it."""

    def __init__(self, base, amount):
        self.base, self.amount, self.c = base, amount, base.c

    def surface(self, d):
        d = d / np.linalg.norm(d, axis=1, keepdims=True)
        a = self.amount(d) if callable(self.amount) else self.amount
        return self.c + d * (self.base.radius(d) + a)[:, None]


class HullSurface:
    """The convex hull of a radial surface, pushed out by amount(dir): helmets have no
    concavities (no nose, lips or eye sockets showing through)."""

    def __init__(self, base, amount, n=40):
        self.c, self.amount = base.c, amount
        pts = base.surface(gear.cube_sphere(n).v)
        self.eq = gear._hull(pts, 0.0)

    def radius(self, d):
        return gear._ray_exit(self.eq, self.c, d)

    def surface(self, d):
        d = d / np.linalg.norm(d, axis=1, keepdims=True)
        return self.c + d * (self.radius(d) + self.amount(d))[:, None]


class RadialMesh:
    """A star-shaped surface about c given by mesh vertices: the radius toward any direction is a
    Gaussian-weighted blend of the nearest vertex directions (smooth at the glyph scale)."""

    def __init__(self, c, v, offset=0.0):
        self.c = c
        rel = v - c
        self.r = np.linalg.norm(rel, axis=1) + offset
        self.tree = cKDTree(rel / np.linalg.norm(rel, axis=1, keepdims=True))

    def surface(self, d):
        d = d / np.linalg.norm(d, axis=1, keepdims=True)
        dist, idx = self.tree.query(d, k=12)
        w = np.exp(-(dist / max(float(np.median(dist[:, 3])), 1e-6)) ** 2)
        r = (w * self.r[idx]).sum(1) / w.sum(1)
        return self.c + d * r[:, None]


def head_quads(head, n=22):
    sph = gear.cube_sphere(n)
    e = _edges(sph.f)
    deg = np.bincount(e.reshape(-1), minlength=len(sph.v)).astype(float)
    p = head.surface(sph.v)
    for _ in range(12):  # even out the quads over the surface
        acc = np.zeros_like(p)
        np.add.at(acc, e[:, 0], p[e[:, 1]])
        np.add.at(acc, e[:, 1], p[e[:, 0]])
        p = head.surface(p + 0.5 * (acc / deg[:, None] - p) - head.c)
    return gear._orient_outward(Quads(p, sph.f, sph.uv, sph.fuv), head.c)


# ---- plate regions -----------------------------------------------------------------------


def _unit(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v)


def _front(d):
    """Unit normal of the plane containing bone direction d and the X axis, pointing backwards
    (+Y), so `(p - o) . n < 0` selects the front half of a limb."""
    n = _unit(np.cross(d, [1.0, 0, 0]))
    return n if n[1] > 0 else -n
