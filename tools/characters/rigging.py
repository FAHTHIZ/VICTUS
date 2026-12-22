# SPDX-License-Identifier: Apache-2.0
"""Rigging helpers shared by the character build scripts: the Gamut Humanoid skeleton in glTF
space, 4-influence weight packing, finger bend axes and seam-welded normals."""
from __future__ import annotations

import numpy as np

import fit
import gltf

def log(*a):
    print(*a, flush=True)


def top4(W):
    idx = np.argsort(-W, axis=1)[:, :4]
    rows = np.arange(len(W))[:, None]
    w = W[rows, idx]
    w = np.clip(w, 0, None)
    s = w.sum(1, keepdims=True)
    w = np.where(s > 1e-9, w / np.maximum(s, 1e-9), np.array([[1.0, 0, 0, 0]]))
    idx = np.where(w > 0, idx, 0)
    # 8-bit normalised weights that sum to exactly 255 (the largest absorbs the rounding).
    q = np.rint(w * 255).astype(np.int64)
    q[:, 0] += 255 - q.sum(1)
    return idx.astype(np.uint8), q.astype(np.uint8)


C = np.array([[1.0, 0, 0], [0, 0, 1.0], [0, -1.0, 0]])  # authoring -> glTF


def bone_rotation(head, tail):
    """Rest orientation with local +Y along the bone and zero roll (Blender's convention)."""
    n = tail - head
    n = n / np.linalg.norm(n)
    y = np.array([0, 1.0, 0])
    c = float(n @ y)
    if c < -0.9999:
        # Pointing straight forward (-Y): 180 degrees about Z, then the small remainder.
        R180 = np.diag([-1.0, -1.0, 1.0])
        return fit.rot_between(-y, n) @ R180
    return fit.rot_between(y, n)


class Skeleton:
    def __init__(self, body: fit.Body):
        self.names = [n for n, _, _, _ in body.joints]
        self.parent = [None if p is None else self.names.index(p) for _, p, _, _ in body.joints]
        self.head = np.array([h for _, _, h, _ in body.joints])
        self.tail = np.array([t for _, _, _, t in body.joints])
        self.R_auth = [bone_rotation(h, t) for h, t in zip(self.head, self.tail)]
        self.M = [C @ R for R in self.R_auth]  # world rotation in glTF space
        self.T = gltf.to_gl(self.head)
        self.local_r, self.local_t = [], []
        for j, p in enumerate(self.parent):
            if p is None:
                self.local_r.append(self.M[j])
                self.local_t.append(self.T[j])
            else:
                self.local_r.append(self.M[p].T @ self.M[j])
                self.local_t.append(self.M[p].T @ (self.T[j] - self.T[p]))

    def inverse_bind(self):
        out = []
        for j in range(len(self.names)):
            W = np.eye(4)
            W[:3, :3] = self.M[j]
            W[:3, 3] = self.T[j]
            out.append(np.linalg.inv(W).T.reshape(-1))  # column-major
        return out

    def local_from_delta(self, j, d_auth):
        """Node rotation for a delta rotation expressed in authoring (armature) axes."""
        R = self.R_auth[j]
        basis = R.T @ d_auth @ R
        return self.local_r[j] @ basis


def quat_to_mat(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def _thumb_dorsal(L, t):
    h1, h3 = L.J[f"Thumb1.{t}"][0], L.J[f"Thumb3.{t}"][0]
    ax = h3 - h1
    ax /= np.linalg.norm(ax)
    d = L.hands[t]["dorsal"]
    # The thumbnail faces away from the palm, rotated ~70 degrees toward the index finger side.
    i1 = L.J[f"Index1.{t}"][0]
    toward = i1 - h1
    toward -= ax * (toward @ ax)
    toward /= np.linalg.norm(toward)
    out = -toward * math.cos(math.radians(20)) + d * math.sin(math.radians(20))
    out -= ax * (out @ ax)
    return out / np.linalg.norm(out)


def hand_axes(sk: Skeleton, L):
    axes = {}
    for t in ("L", "R"):
        palm = -L.hands[t]["dorsal"]
        thumb_palm = -_thumb_dorsal(L, t)
        for f in ("Thumb", "Index", "Middle", "Ring", "Pinky"):
            for j in (1, 2, 3):
                n = f"{f}{j}.{t}"
                i = sk.names.index(n)
                d = sk.tail[i] - sk.head[i]
                d /= np.linalg.norm(d)
                pn = thumb_palm if f == "Thumb" else palm
                a = np.cross(d, pn)
                axes[n] = a / np.linalg.norm(a)
    return axes


def _seam_normals(r, n):
    g = getattr(r, "group", None)
    g = r.src if g is None else g
    acc = np.zeros((g.max() + 1, 3))
    np.add.at(acc, g, n)
    acc = acc[g]
    return acc / np.maximum(np.linalg.norm(acc, axis=1, keepdims=True), 1e-12)
