# SPDX-License-Identifier: Apache-2.0
"""The Gamut Humanoid skeleton, read back from a shipped character GLB (ADR-0279).

The character pipeline (tools/characters) builds the starter mannequins from the MakeHuman base mesh, which
needs the full MakeHuman checkout and minutes of fitting. The Gamut Library only needs the
skeleton: joint names, hierarchy, rest frames and the finger curl axes. All of it is recoverable
from the GLB exactly:

* world rest rotation M_j (glTF space) and position T_j come from the node tree;
* the authoring rest frame is R_auth_j = C^T M_j, where C maps Gamut authoring axes (Z up,
  -Y forward) to glTF (Y up, +Z forward);
* the finger curl axes (anim.Pose.hand_axes) are the rotation axes of the Grip_L / Grip_R clips,
  which curl every phalanx about its own axis.

`check()` regenerates the 41 shipped clips with tools/characters/anim.py through this skeleton
and compares them with the GLB's own keys, so the library's clips are known to land on the
characters exactly as the character pipeline's do.
"""
from __future__ import annotations

import json
import math
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "characters"))

import anim  # noqa: E402  (tools/characters/anim.py)
import gltf  # noqa: E402

C = np.array([[1.0, 0, 0], [0, 0, 1.0], [0, -1.0, 0]])  # authoring -> glTF
DEFAULT_GLB = os.path.join(ROOT, "engine", "project", "data", "characters", "gamut_mannequin_m.glb")


def quat_to_mat(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def read_glb(path):
    data = open(path, "rb").read()
    jlen = struct.unpack("<I", data[12:16])[0]
    j = json.loads(data[20:20 + jlen])
    off = 20 + jlen
    blen = struct.unpack("<I", data[off:off + 4])[0]
    return j, data[off + 8:off + 8 + blen]


def accessor(j, binary, index):
    a = j["accessors"][index]
    v = j["bufferViews"][a["bufferView"]]
    n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}[a["type"]]
    dt = {5126: "<f4", 5123: "<u2", 5125: "<u4", 5121: "u1"}[a["componentType"]]
    start = v.get("byteOffset", 0) + a.get("byteOffset", 0)
    arr = np.frombuffer(binary, dt, a["count"] * n, start)
    return arr.reshape(a["count"], n) if n > 1 else arr


class Humanoid:
    """Rest skeleton of a Gamut Humanoid profile in the form tools/characters/anim.py expects."""

    def __init__(self, glb=DEFAULT_GLB):
        j, binary = read_glb(glb)
        self.gltf, self.bin = j, binary
        skin = j["skins"][0]
        self.joint_nodes = list(skin["joints"])
        self.names = [j["nodes"][n]["name"] for n in self.joint_nodes]
        parent_of = {}
        for i, n in enumerate(j["nodes"]):
            for c in n.get("children", []):
                parent_of[c] = i
        node_index = {n: i for i, n in enumerate(self.joint_nodes)}
        self.parent = [node_index.get(parent_of.get(n)) for n in self.joint_nodes]
        self.local_r, self.local_t = [], []
        for n in self.joint_nodes:
            node = j["nodes"][n]
            self.local_r.append(quat_to_mat(node.get("rotation", [0, 0, 0, 1])))
            self.local_t.append(np.array(node.get("translation", [0, 0, 0]), float))
        self.M, self.T = [], []
        for k in range(len(self.names)):
            p = self.parent[k]
            if p is None:
                self.M.append(self.local_r[k])
                self.T.append(self.local_t[k])
            else:
                self.M.append(self.M[p] @ self.local_r[k])
                self.T.append(self.M[p] @ self.local_t[k] + self.T[p])
        self.R_auth = [C.T @ m for m in self.M]
        self.head = np.array([C.T @ t for t in self.T])  # authoring space
        self.extras = j.get("extras", {}).get("gamut", {})
        self.blend_shapes = list(self.extras.get("blendShapes", []))
        self.hand_axes = self._hand_axes()
        self.arm_rest = {}
        for side, t in ((1, "L"), (-1, "R")):
            d = self.head[self.index(f"LowerArm.{t}")] - self.head[self.index(f"UpperArm.{t}")]
            self.arm_rest[side] = math.degrees(math.atan2(abs(d[0]), -d[2]))
        il, ik, ia = self.index("UpperLeg.L"), self.index("LowerLeg.L"), self.index("Foot.L")
        self.body = anim.Body(float(np.linalg.norm(self.head[ik] - self.head[il])),
                              float(np.linalg.norm(self.head[ia] - self.head[ik])))

    def index(self, name):
        return self.names.index(name)

    def local_from_delta(self, j, d_auth):
        R = self.R_auth[j]
        return self.local_r[j] @ (R.T @ d_auth @ R)

    def delta_from_local(self, j, local):
        R = self.R_auth[j]
        return R @ (self.local_r[j].T @ local) @ R.T

    def clip(self, name):
        for a in self.gltf["animations"]:
            if a["name"] == name:
                out = {}
                for ch in a["channels"]:
                    s = a["samplers"][ch["sampler"]]
                    out[(ch["target"]["node"], ch["target"]["path"])] = (
                        accessor(self.gltf, self.bin, s["input"]), accessor(self.gltf, self.bin, s["output"]))
                return out
        raise KeyError(name)

    def _hand_axes(self):
        axes = {}
        for side in ("L", "R"):
            grip = self.clip(f"Grip_{side}")
            for f in ("Thumb", "Index", "Middle", "Ring", "Pinky"):
                for k in (1, 2, 3):
                    n = f"{f}{k}.{side}"
                    j = self.index(n)
                    q = grip[(self.joint_nodes[j], "rotation")][1][0]
                    d = self.delta_from_local(j, quat_to_mat(q))
                    # Rotation axis of d (skew-symmetric part).
                    a = np.array([d[2, 1] - d[1, 2], d[0, 2] - d[2, 0], d[1, 0] - d[0, 1]])
                    axes[n] = a / np.linalg.norm(a)
        return axes

    def pose(self):
        return anim.Pose(self.hand_axes, self.arm_rest)

    # ---- sampling --------------------------------------------------------------------------------

    def sample(self, fn, seconds, fps=anim.FPS):
        """Runs an anim.py-style sampler and returns glTF-ready channels:
        ({joint: (frames, 4) local rotations}, (frames, 3) Hips translation, {morph: weights}, times)."""
        frames = max(2, int(round(seconds * fps)) + 1)
        times = np.linspace(0, seconds, frames)
        rots, locs, morphs = {}, [], {}
        for i in range(frames):
            p = self.pose()
            fn(self.body, p, i / (frames - 1))
            for jn, q in p.q.items():
                rots.setdefault(jn, [None] * frames)[i] = q
            locs.append(p.loc.copy())
            for k, v in p.morph.items():
                morphs.setdefault(k, np.zeros(frames))[i] = v
        out = {}
        for jn, qs in rots.items():
            j = self.index(jn)
            vals = []
            for q in qs:
                d = np.eye(3) if q is None else quat_to_mat(q / np.linalg.norm(q))
                vals.append(gltf.quat_from_matrix(self.local_from_delta(j, d)))
            vals = np.array(vals)
            for k in range(1, len(vals)):
                if vals[k] @ vals[k - 1] < 0:
                    vals[k] = -vals[k]
            out[jn] = vals
        hips = self.index("Hips")
        trans = self.local_t[hips][None, :] + gltf.to_gl(np.array(locs))
        return out, trans, morphs, times


def check(glb=DEFAULT_GLB, tol=2e-4):
    """Regenerates every shipped clip and returns the worst rotation/translation error."""
    h = Humanoid(glb)
    worst = 0.0
    for name, seconds, fn, _loop in anim.CLIPS:
        rots, trans, _m, _t = h.sample(fn, seconds)
        ref = h.clip(name)
        for jn, vals in rots.items():
            key = (h.joint_nodes[h.index(jn)], "rotation")
            if key not in ref:
                continue
            r = ref[key][1]
            dots = np.abs(np.sum(r * vals, axis=1))
            worst = max(worst, float(np.max(1 - np.minimum(dots, 1.0))))
        key = (h.joint_nodes[h.index("Hips")], "translation")
        if key in ref:
            worst = max(worst, float(np.max(np.abs(ref[key][1] - trans))))
    return worst, worst < tol


if __name__ == "__main__":
    w, ok = check()
    print(f"worst error {w:.3g}: {'OK' if ok else 'MISMATCH'}")
    sys.exit(0 if ok else 1)
