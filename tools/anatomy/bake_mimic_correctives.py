#!/usr/bin/env python3
"""Bake MIMIC Human pose correctives from Meta's Momentum Human Rig (MHR) v1.2.2.

MHR (Apache-2.0, https://github.com/facebookresearch/MHR) corrects linear blend skinning with a
small network: per joint, the local rotation relative to MHR's rest pose as a 6D feature
(first two matrix columns minus identity, 125 joints), a sparse linear layer to 3,000 hidden
units, ReLU, and 3,000 corrective blendshapes added to the rest mesh before skinning
(mhr/_model.py MHRPoseCorrectivesModel, mhr/io.py load_pose_dirs_predictor).

This tool writes `engine/anatomy/data/mimic_correctives.bin` so Gamut can evaluate the same
network for any pose of MIMIC's 60-joint starter skeleton (ADR-0621):
  * every MHR joint m is driven by the starter joint that inherits its skin (starter_target),
    so its world rotation relative to MHR rest is W_t(m) D_m, where D_m is the repose of
    bake_mimic.py; its local MHR rotation is then E_m = (W_t(par) D_par R_m)^T (W_t(m) D_m R_m)
    with R_m the MHR rest world rotation. Per joint we store P_m = D_par R_m and C_m = D_m R_m;
  * the blendshapes are carried into MIMIC's rest frame with each vertex's blended repose
    rotation (as bake_mimic.py does for identity shapes), converted to metres, pruned where
    their largest effect over sampled poses is below 0.05 mm, and quantised to int8 per unit.
Modifications relative to MHR are listed in third_party/mhr/NOTICE.

Usage:
  bake_mimic_correctives.py --assets DIR [--out engine/anatomy/data/mimic_correctives.bin] [--fixture]
DIR must contain rig.npz and lod1.npz (or common/rig.npz and lod1/lod1.npz) from the MHR v1.2.2
release assets. Needs NumPy only. Output is byte-for-byte deterministic.
"""
from __future__ import annotations

import argparse
import hashlib
import pathlib
import struct
import sys

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import bake_mimic as bm  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parents[2]
MAGIC = b"GMPC"
VERSION = 1
PRUNE_M = 5e-5  # drop blendshape entries whose largest sampled effect is below 0.05 mm


def find_assets(d: pathlib.Path) -> pathlib.Path:
    """bake_mimic.load_assets expects common/rig.npz and lod1/lod1.npz; accept a flat folder too."""
    if (d / "common/rig.npz").is_file():
        return d
    flat = d / "_layout"
    (flat / "common").mkdir(parents=True, exist_ok=True)
    (flat / "lod1").mkdir(parents=True, exist_ok=True)
    for src, dst in (("rig.npz", "common/rig.npz"), ("lod1.npz", "lod1/lod1.npz")):
        t = flat / dst
        if not t.exists():
            t.symlink_to((d / src).resolve())
    return flat


def features(E: np.ndarray) -> np.ndarray:
    """MHR's 6D feature per joint: first two columns of the local rotation minus identity."""
    f = np.concatenate([E[..., :, 0], E[..., :, 1]], axis=-1)
    f[..., 0] -= 1.0
    f[..., 4] -= 1.0
    return f.reshape(*E.shape[:-3], -1)


def local_rotations(Wt: np.ndarray, target: np.ndarray, tpar: np.ndarray, P: np.ndarray, C: np.ndarray) -> np.ndarray:
    """E_m for joints 2.. given starter world deltas Wt (60 x 3 x 3)."""
    A = Wt[tpar] @ P
    B = Wt[target] @ C
    return np.swapaxes(A, -1, -2) @ B


def starter_fk(layout, SR, local_delta: dict[str, np.ndarray]) -> np.ndarray:
    """World rotation deltas W_g = R_posed_g R_rest_g^T for local rotations applied after rest."""
    names = [l[0] for l in layout]
    par = [l[1] for l in layout]
    Rp = np.zeros((len(names), 3, 3))
    for g, n in enumerate(names):
        Lrest = SR[g] if par[g] < 0 else SR[par[g]].T @ SR[g]
        L = Lrest @ local_delta.get(n, np.eye(3))
        Rp[g] = L if par[g] < 0 else Rp[par[g]] @ L
    return np.einsum("gab,gcb->gac", Rp, SR)


def axis_angle(axis, deg) -> np.ndarray:
    a = np.asarray(axis, dtype=np.float64)
    a = a / np.linalg.norm(a)
    t = np.radians(deg)
    K = np.array([[0, -a[2], a[1]], [a[2], 0, -a[0]], [-a[1], a[0], 0]])
    return np.eye(3) + np.sin(t) * K + (1 - np.cos(t)) * K @ K


# Fixture pose for "MIMIC: pose correctives match the float64 bake reference": local rotations
# (axis in the joint's local frame, degrees) applied after the rest rotation.
FIXTURE_POSE = {
    "LowerLeg.L": ((1, 0, 0), 110.0),
    "UpperLeg.L": ((1, 0, 0), -70.0),
    "LowerArm.R": ((-0.77, 0.0, 0.64), 100.0),
    "Spine": ((1, 0, 0), 25.0),
}
FIXTURE_VERTICES = (0, 6044, 11996, 12000, 12064, 14158, 17000)


def bake(assets: pathlib.Path, fixture: bool = False) -> bytes:
    assets = find_assets(assets)
    rig, lod, _ = bm.load_assets(assets)
    names = [str(n) for n in rig["joint_names"]]
    par = rig["joint_parents"]
    nj = len(names)
    layout = bm.starter_layout()
    snames = [l[0] for l in layout]
    six = {n: i for i, n in enumerate(snames)}
    SP, SQ = bm.starter_world(layout)
    SR = np.array([bm.qmat(q) for q in SQ])
    _, MR = bm.mhr_rest(rig)
    _, arrays = bm.bake(assets)
    D, W, render_pos = arrays[8], arrays[15], arrays[2]
    target = np.array([six[bm.starter_target(n)] for n in names])
    tpar = np.array([target[par[m]] if par[m] >= 0 else target[m] for m in range(nj)])
    P = np.array([(D[par[m]] if par[m] >= 0 else np.eye(3)) @ MR[m] for m in range(nj)])
    C = np.array([D[m] @ MR[m] for m in range(nj)])

    # Check the mapping against MHR's own forward kinematics: Euler-free, the local rotations
    # E chained with the prerotations must reproduce the driven world rotations W_t D R.
    pre = rig["joint_prerotations"].astype(np.float64)
    rng = np.random.default_rng(7)
    for _ in range(3):
        delta = {n: axis_angle(rng.normal(size=3), rng.uniform(-80, 80)) for n in snames}
        Wt = starter_fk(layout, SR, delta)
        E = local_rotations(Wt, target, tpar, P, C)
        Rw = np.zeros((nj, 3, 3))
        for m in range(nj):
            base = Wt[target[m]] @ D[m] @ MR[m]
            Rw[m] = base if par[m] < 0 else Rw[par[m]] @ bm.qmat(pre[m]) @ E[m]
            if np.abs(Rw[m] - base).max() > 1e-9:
                sys.exit(f"corrective joint mapping does not reproduce MHR FK at {names[m]}")

    # Network.
    idx = rig["0.sparse_indices"]
    w1 = rig["0.sparse_weight"].astype(np.float64)
    nh = int(rig["posedirs_sparse_mask"].shape[0])
    W1 = np.zeros((nh, 750))
    W1[idx[0], idx[1]] = w1

    def hidden(Wt):
        f = features(local_rotations(Wt, target, tpar, P, C)[2:])
        return np.maximum(W1 @ f, 0.0)

    h_rest = hidden(np.tile(np.eye(3), (60, 1, 1)))
    # Largest change of each unit over sampled poses (random local rotations up to 100 degrees,
    # plus single-joint bends), used only for pruning.
    act = np.zeros(nh)
    for k in range(600):
        if k % 2 == 0:
            delta = {n: axis_angle(rng.normal(size=3), rng.uniform(0, 100)) for n in snames}
        else:
            n = snames[k // 2 % len(snames)]
            delta = {n: axis_angle(rng.normal(size=3), rng.uniform(60, 140))}
        act = np.maximum(act, np.abs(hidden(starter_fk(layout, SR, delta)) - h_rest))

    # Blendshapes into MIMIC's rest frame (metres).
    lin = np.einsum("vj,jab->vab", W, D)
    Bm = lod["corrective_blendshapes"].astype(np.float64) / 100.0  # (nh, nv, 3)
    out = bytearray()
    out += MAGIC
    out += struct.pack("<5I", VERSION, nj, 125, nh, Bm.shape[1])
    for m in range(nj):
        out += struct.pack("<iBB", int(par[m]), int(target[m]), int(tpar[m]))
        out += P[m].astype("<f4").tobytes() + C[m].astype("<f4").tobytes()
    out += struct.pack("<I", len(w1))
    out += idx[0].astype("<u2").tobytes() + idx[1].astype("<u2").tobytes() + w1.astype("<f4").tobytes()
    entries = 0
    deq = np.zeros_like(Bm) if fixture else None
    for s in range(nh):
        b = np.einsum("vab,vb->va", lin, Bm[s])
        mag = np.abs(b).max(1)
        keep = np.nonzero(mag * max(act[s], 1e-12) > PRUNE_M)[0]
        scale = float(np.abs(b[keep]).max() / 127.0) if len(keep) else 0.0
        q = np.clip(np.round(b[keep] / scale), -127, 127).astype(np.int8) if len(keep) else np.zeros((0, 3), np.int8)
        out += struct.pack("<fI", scale, len(keep))
        out += keep.astype("<u2").tobytes() + q.tobytes()
        entries += len(keep)
        if fixture:
            deq[s, keep] = q.astype(np.float64) * np.float32(scale)
    out += b"GMPE"
    print(f"hidden units {nh}, kept entries {entries}, active units {(act > 0).sum()}, bytes {len(out)}")

    if fixture:
        delta = {n: axis_angle(a, d) for n, (a, d) in FIXTURE_POSE.items()}
        dh = hidden(starter_fk(layout, SR, delta)) - h_rest
        off = np.einsum("s,sva->va", dh, deq)
        exact = np.einsum("s,sva->va", dh, np.einsum("vab,svb->sva", lin, Bm))
        print("fixture pose", FIXTURE_POSE)
        print(f"  max offset {np.abs(off).max() * 1000:.3f} mm, quantisation error {np.abs(off - exact).max() * 1000:.4f} mm")
        off = off[render_pos]  # render vertex order, as in a Body
        top = np.argsort(-np.abs(off).max(1))[:4]
        print("  largest (render)", sorted(int(t) for t in top))
        for v in FIXTURE_VERTICES:
            print(f"  vertex {v:5d} {np.round(off[v], 7).tolist()}")
    return bytes(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--assets", type=pathlib.Path, required=True)
    ap.add_argument("--out", type=pathlib.Path, default=ROOT / "engine/anatomy/data/mimic_correctives.bin")
    ap.add_argument("--fixture", action="store_true", help="print the parity reference used by the C++ test")
    args = ap.parse_args()
    data = bake(args.assets, args.fixture)
    args.out.write_bytes(data)
    print(f"wrote {args.out} ({len(data)} bytes, sha256 {hashlib.sha256(data).hexdigest()})")


if __name__ == "__main__":
    main()
