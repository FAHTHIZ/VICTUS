# SPDX-License-Identifier: Apache-2.0
"""Bakes the Gamut Anatomy template (ADR-0600) from the two starter mannequins.

    python3 tools/anatomy/bake_template.py

Mannequin M is the template topology. Mannequin F is carried onto it: every template vertex is
moved by the rest-pose skeleton difference (linear blend over its own skin weights), then snapped
to the nearest Mannequin F surface sample that belongs to the same bone region and faces the same
way. The resulting per-vertex displacement (the "sex" target) is smoothed over the template's
edges and written with the template to engine/anatomy/data/template.bin, which the engine embeds.

Layout (little endian): magic 'GANT', u32 version, u32 vertex count V, u32 index count I,
u32 joint count J, then V*3 f32 positions (M), V*3 f32 F displacement, V*2 f32 uv,
V*4 u8 joints, V*4 u8 weights (sum 255), I u32 indices, J*(u8 name length + name bytes).
"""
from __future__ import annotations

import json
import struct
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree

ROOT = Path(__file__).resolve().parents[2]
CHARS = ROOT / "engine/project/data/characters"
OUT = ROOT / "engine/anatomy/data/template.bin"
LAYOUT = ROOT / "engine/anatomy/src/layout.inc"

_COMP = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
_N = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


class Glb:
    def __init__(self, path: Path):
        b = path.read_bytes()
        jl = struct.unpack_from("<I", b, 12)[0]
        self.j = json.loads(b[20 : 20 + jl])
        bl = struct.unpack_from("<I", b, 20 + jl)[0]
        self.bin = b[28 + jl : 28 + jl + bl]

    def acc(self, i: int) -> np.ndarray:
        a = self.j["accessors"][i]
        v = self.j["bufferViews"][a["bufferView"]]
        dt = np.dtype(_COMP[a["componentType"]])
        n = _N[a["type"]]
        stride = v.get("byteStride", dt.itemsize * n)
        off = v.get("byteOffset", 0) + a.get("byteOffset", 0)
        raw = np.frombuffer(self.bin, np.uint8, count=stride * (a["count"] - 1) + dt.itemsize * n, offset=off)
        out = np.lib.stride_tricks.as_strided(raw.view(np.uint8), (a["count"], n * dt.itemsize), (stride, 1))
        out = np.ascontiguousarray(out).view(dt).reshape(a["count"], n)
        if a.get("normalized"):
            out = out.astype(np.float32) / float(np.iinfo(dt).max)
        return out

    def world(self) -> dict[int, np.ndarray]:
        nodes = self.j["nodes"]
        parent = {c: i for i, n in enumerate(nodes) for c in n.get("children", [])}

        def local(n):
            m = np.eye(4)
            if "matrix" in n:
                return np.array(n["matrix"]).reshape(4, 4).T
            x, y, z, w = n.get("rotation", [0, 0, 0, 1])
            r = np.array(
                [
                    [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                    [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                    [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
                ]
            )
            m[:3, :3] = r * np.array(n.get("scale", [1, 1, 1]))
            m[:3, 3] = n.get("translation", [0, 0, 0])
            return m

        cache: dict[int, np.ndarray] = {}

        def w(i):
            if i not in cache:
                cache[i] = (w(parent[i]) if i in parent else np.eye(4)) @ local(nodes[i])
            return cache[i]

        return {i: w(i) for i in range(len(nodes))}


def load(name: str):
    g = Glb(CHARS / f"gamut_mannequin_{name}.glb")
    prim = g.j["meshes"][0]["primitives"][0]
    at = prim["attributes"]
    skin = g.j["skins"][0]
    names = [g.j["nodes"][n]["name"] for n in skin["joints"]]
    world = g.world()
    mesh_node = next(i for i, n in enumerate(g.j["nodes"]) if n.get("mesh") == 0)
    mw = world[mesh_node]
    pos = g.acc(at["POSITION"]).astype(np.float64) @ mw[:3, :3].T + mw[:3, 3]
    nrm = g.acc(at["NORMAL"]).astype(np.float64) @ mw[:3, :3].T
    nrm /= np.linalg.norm(nrm, axis=1, keepdims=True) + 1e-12
    return {
        "pos": pos,
        "nrm": nrm,
        "uv": g.acc(at["TEXCOORD_0"]).astype(np.float32),
        "joints": g.acc(at["JOINTS_0"]).astype(np.int64),
        "weights": g.acc(at["WEIGHTS_0"]).astype(np.float64),
        "idx": g.acc(prim["indices"]).reshape(-1).astype(np.uint32),
        "names": names,
        "bind": np.stack([world[n] for n in skin["joints"]]),
        "local": [
            (g.j["nodes"][n].get("translation", [0, 0, 0]), g.j["nodes"][n].get("rotation", [0, 0, 0, 1]))
            for n in skin["joints"]
        ],
        "parent": [
            next((skin["joints"].index(p) for p, nd in enumerate(g.j["nodes"])
                  if n in nd.get("children", []) and p in skin["joints"]), -1)
            for n in skin["joints"]
        ],
    }


def sample_surface(m, per_tri=6, seed=7):
    """Dense samples on the F surface with their normal and dominant joint."""
    rng = np.random.default_rng(seed)
    f = m["idx"].reshape(-1, 3)
    a, b, c = (m["pos"][f[:, k]] for k in range(3))
    u = rng.random((len(f), per_tri, 2))
    flip = u.sum(-1) > 1
    u[flip] = 1 - u[flip]
    w0 = 1 - u[..., 0] - u[..., 1]
    pts = w0[..., None] * a[:, None] + u[..., 0, None] * b[:, None] + u[..., 1, None] * c[:, None]
    n = np.cross(b - a, c - a)
    n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-12
    dom = dominant(m)[f[:, 0]]
    pts = np.concatenate([pts.reshape(-1, 3), m["pos"]])
    nn = np.concatenate([np.repeat(n, per_tri, 0), m["nrm"]])
    dd = np.concatenate([np.repeat(dom, per_tri), dominant(m)])
    return pts, nn, dd


def dominant(m):
    return m["joints"][np.arange(len(m["joints"])), m["weights"].argmax(1)]


def region(names):
    """Joint -> coarse region so a vertex only snaps to its own limb."""
    out = []
    for n in names:
        side = n[-2:] if n.endswith((".L", ".R")) else ""
        if any(n.startswith(p) for p in ("Thumb", "Index", "Middle", "Ring", "Pinky", "Hand")):
            out.append("hand" + side)
        elif any(n.startswith(p) for p in ("UpperArm", "LowerArm", "Shoulder")):
            out.append("arm" + side)
        elif any(n.startswith(p) for p in ("UpperLeg", "LowerLeg", "Foot", "Toe")):
            out.append("leg" + side)
        elif n in ("Head", "Jaw", "Eye.L", "Eye.R", "Neck"):
            out.append("head")
        else:
            out.append("torso")
    return out


def edges(idx):
    f = idx.reshape(-1, 3)
    e = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
    e = np.unique(np.sort(e, 1), axis=0)
    return e


def laplace(x, e, n, iters, lam=0.5):
    deg = np.maximum(np.bincount(e.reshape(-1), minlength=n), 1).astype(float)[:, None]
    for _ in range(iters):
        acc = np.zeros_like(x)
        np.add.at(acc, e[:, 0], x[e[:, 1]])
        np.add.at(acc, e[:, 1], x[e[:, 0]])
        x = x + lam * (acc / deg - x)
    return x


def main():
    M, F = load("m"), load("f")
    assert M["names"] == F["names"], "the mannequins must share one skeleton"
    J = len(M["names"])
    # Rest-pose retarget: x_F ~ sum_b w_b * B_F[b] @ inv(B_M[b]) @ x_M.
    T = np.einsum("bij,bjk->bik", F["bind"], np.linalg.inv(M["bind"]))
    ph = np.concatenate([M["pos"], np.ones((len(M["pos"]), 1))], 1)
    moved = np.zeros_like(M["pos"])
    for k in range(4):
        moved += M["weights"][:, k, None] * np.einsum("vij,vj->vi", T[M["joints"][:, k]], ph)[:, :3]
    moved /= M["weights"].sum(1, keepdims=True)

    pts, nn, dd = sample_surface(F)
    reg = np.array(region(M["names"]))
    want = reg[dominant(M)]
    have = reg[dd]
    target = moved.copy()
    for r in np.unique(want):
        vi = np.nonzero(want == r)[0]
        si = np.nonzero(have == r)[0]
        tree = cKDTree(pts[si])
        dist, nb = tree.query(moved[vi], k=24)
        cand = si[nb]
        agree = np.einsum("vkc,vc->vk", nn[cand], M["nrm"][vi]) > 0.3
        # First agreeing neighbour (neighbours come sorted by distance); fall back to the nearest.
        first = np.where(agree.any(1), agree.argmax(1), 0)
        target[vi] = pts[cand[np.arange(len(vi)), first]]
    delta = target - M["pos"]
    e = edges(M["idx"])
    delta = laplace(delta, e, len(delta), 6)
    err = np.linalg.norm(M["pos"] + delta - target, axis=1)
    print(f"template: {len(M['pos'])} vertices, {len(M['idx']) // 3} triangles, {J} joints")
    print(f"F target: mean |d| {np.linalg.norm(delta, axis=1).mean() * 1000:.1f} mm, "
          f"smoothing residual mean {err.mean() * 1000:.2f} mm, max {err.max() * 1000:.1f} mm")

    w = M["weights"] / M["weights"].sum(1, keepdims=True)
    wq = np.floor(w * 255 + 0.5).astype(np.int64)
    wq[np.arange(len(wq)), wq.argmax(1)] += 255 - wq.sum(1)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    with OUT.open("wb") as fh:
        fh.write(b"GANT")
        fh.write(struct.pack("<IIII", 1, len(M["pos"]), len(M["idx"]), J))
        fh.write(M["pos"].astype("<f4").tobytes())
        fh.write(delta.astype("<f4").tobytes())
        fh.write(M["uv"].astype("<f4").tobytes())
        fh.write(M["joints"].astype(np.uint8).tobytes())
        fh.write(wq.astype(np.uint8).tobytes())
        fh.write(M["idx"].astype("<u4").tobytes())
        for n in M["names"]:
            b = n.encode()
            fh.write(bytes([len(b)]) + b)
    print(f"wrote {OUT.relative_to(ROOT)} ({OUT.stat().st_size} bytes)")
    f3 = lambda v: "{" + ", ".join(f"{x:.5f}f" for x in v) + "}"
    rows = [
        "// Generated by tools/anatomy/bake_template.py from the starter mannequins; do not edit.",
        "// The 60-joint layout: parent, rest translation for M and F, rest rotation.",
        f"inline constexpr int kLayoutJoints = {J};",
        "struct LayoutJoint { const char* name; int parent; float t_m[3]; float t_f[3]; float r[4]; };",
        "inline constexpr LayoutJoint kLayout[kLayoutJoints] = {",
    ]
    for i, n in enumerate(M["names"]):
        rows.append(f'    {{"{n}", {M["parent"][i]}, {f3(M["local"][i][0])}, {f3(F["local"][i][0])}, {f3(M["local"][i][1])}}},')
    rows.append("};")
    LAYOUT.write_text("\n".join(rows) + "\n")
    print(f"wrote {LAYOUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
