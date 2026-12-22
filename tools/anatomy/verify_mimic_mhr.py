#!/usr/bin/env python3
"""Check the MIMIC Human bake against Meta's own MHR PyTorch runtime.

bake_mimic.py reimplements MHR's rest skeleton and linear blend skinning in NumPy so the
bake needs no PyTorch. This script runs MHR's reference code (`mhr._torch_rig.TorchCharacter`
from https://github.com/facebookresearch/MHR) on the same inputs and checks:

  1. MHR's skeleton at zero parameters matches bake_mimic.mhr_rest (positions and rotations).
  2. MHR's skinning, driven by the bake's repose transforms, reproduces the baked neutral
     surface, and the baked identity deltas for random identities within +/-2.5 sigma.

Pose correctives are excluded on both sides (they are not baked; see docs/MIMIC.md).

Usage (needs torch and an MHR source checkout; neither is a Gamut dependency):
  python3 tools/anatomy/verify_mimic_mhr.py --assets DIR --mhr-src MHR_CHECKOUT
Exits non-zero if any error exceeds --tolerance-mm (default 0.5).
"""
from __future__ import annotations

import argparse
import pathlib
import sys

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import bake_mimic  # noqa: E402


def quat_from_mat(m):
    return bake_mimic.mat_to_quat(m)  # (x, y, z, w), as MHR stores quaternions


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--assets", type=pathlib.Path, required=True)
    ap.add_argument("--mhr-src", type=pathlib.Path, required=True)
    ap.add_argument("--tolerance-mm", type=float, default=0.5)
    ap.add_argument("--identities", type=int, default=8)
    args = ap.parse_args()

    sys.path.insert(0, str(args.mhr_src))
    import torch
    from mhr._torch_rig import TorchCharacter

    torch.set_default_dtype(torch.float64)
    ch = TorchCharacter.from_files(args.assets / "common/rig.npz", args.assets / "lod1/lod1.npz", 1)
    ch = ch.double()
    rig = np.load(args.assets / "common/rig.npz")
    worst = 0.0
    ok = True

    # 1. Rest skeleton.
    nparam = ch.parameter_transform.parameter_transform.shape[0]
    state = ch.joint_parameters_to_skeleton_state(torch.zeros(1, nparam, dtype=torch.float64))[0].numpy()
    P, R = bake_mimic.mhr_rest(rig)
    dp = np.abs(state[:, :3] - P).max()
    dr = max(np.abs(bake_mimic.qmat(state[j, 3:7] / np.linalg.norm(state[j, 3:7])) - R[j]).max() for j in range(len(P)))
    print(f"rest skeleton: max position error {dp * 10:.6f} mm, max rotation-matrix error {dr:.2e}")
    ok &= dp * 10 < args.tolerance_mm and dr < 1e-5

    # 2. Repose through MHR's skinning.
    _, arrays = bake_mimic.bake(args.assets)
    V, _tri, _rp, _JP, shapes_r, _o, _q, _reg, D, NP, floor = arrays
    NP = NP.copy()
    nj = len(P)
    st = np.zeros((nj, 8))
    for j in range(nj):
        st[j, 3:7] = quat_from_mat(D[j] @ R[j])  # baked world rotation of joint j
        st[j, 7] = 1.0
    # World translation: v' = NP_j + D_j (v - MP_j) for v at the joint gives NP_j, so the joint
    # state translation is NP_j (in cm, before the floor shift).
    st[:, :3] = (NP + np.array([0.0, floor, 0.0])) * 100.0
    st_t = torch.from_numpy(st)

    rng = np.random.default_rng(7)
    nid = ch.blend_shape.shape_vectors.shape[0]
    cases = [np.zeros(nid)]
    for _ in range(args.identities):
        c = np.zeros(nid)
        c[:45] = rng.uniform(-2.5, 2.5, 45)
        cases.append(c)
    for k, c in enumerate(cases):
        rest = ch.blend_shape(torch.from_numpy(c)[None])
        posed = ch.skin_points(st_t[None], rest)[0].numpy() / 100.0
        posed[:, 1] -= floor
        ours = V + np.einsum("s,sva->va", c[:45], shapes_r[:45])
        err = np.linalg.norm(posed - ours, axis=1).max() * 1000.0
        worst = max(worst, err)
        label = "neutral" if k == 0 else f"identity {k}"
        print(f"{label:11s}: max vertex error {err:.6f} mm")
    ok &= worst < args.tolerance_mm
    print(f"worst {worst:.6f} mm (tolerance {args.tolerance_mm} mm): {'PASS' if ok else 'FAIL'}")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
