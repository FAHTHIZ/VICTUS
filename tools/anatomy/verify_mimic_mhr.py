#!/usr/bin/env python3
"""Check the MIMIC Human bake against Meta's own MHR PyTorch runtime.

bake_mimic.py reimplements MHR's rest skeleton and linear blend skinning in NumPy so the
bake needs no PyTorch. This script runs MHR's reference code (`mhr._torch_rig.TorchCharacter`
from https://github.com/facebookresearch/MHR) on the same inputs and checks:

  1. MHR's skeleton at zero parameters matches bake_mimic.mhr_rest (positions and rotations).
  2. MHR's skinning, driven by the bake's repose transforms, reproduces the baked neutral
     surface, and the baked identity deltas for random identities within +/-2.5 sigma.
  3. MHR's parameter transform and skeleton under the 68 proportion parameters (at their limits
     and random values inside them, with and without identities) against the baked proportion
     bases plus the exact hand scale the runtime applies: vertices and starter joints.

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
    V, _tri, _rp, _JP, shapes_r, _o, _q, _reg, D, NP, floor = arrays[:11]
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

    # 3. Proportions (MHR model parameters 136..203) with identities: MHR's own parameter
    # transform, skeleton and skinning, reposed with the bake's transforms, against the baked
    # linear proportion bases. Covers the exact translation channels and the linearised 2^s
    # hand scales at random values inside MHR's limits.
    prop_v, prop_j, prop_range, seg = arrays[11], arrays[12], arrays[13], arrays[14]
    par = rig["joint_parents"]
    names = [str(n) for n in rig["joint_names"]]
    jx = {n: i for i, n in enumerate(names)}
    snames = [l[0] for l in bake_mimic.starter_layout()]
    nmodel = ch.parameter_transform.parameter_transform.shape[1]
    worst_p = worst_j = 0.0
    pnames = [str(n) for n in rig["parameter_names"][bake_mimic.PROPORTION_FIRST:bake_mimic.PROPORTION_FIRST + 68]]

    def is_hand_child(n, side):
        return n.endswith("." + side) and any(n.startswith(f) for f in ("Thumb", "Index", "Middle", "Ring", "Pinky"))
    for k in range(args.identities + 2):
        mp = np.zeros(nmodel)
        pv = np.array([rng.uniform(lo, hi) if k else (hi if hi > 0 else 0.0) for lo, hi in prop_range])
        mp[bake_mimic.PROPORTION_FIRST:bake_mimic.PROPORTION_FIRST + len(pv)] = pv
        c = np.zeros(nid)
        if k > 1:
            c[:45] = rng.uniform(-2.5, 2.5, 45)
        jp = ch.model_parameters_to_joint_parameters(torch.from_numpy(mp)[None])
        sk = ch.joint_parameters_to_skeleton_state(jp)[0].numpy()
        Pm = sk[:, :3] / 100.0
        N2 = np.zeros_like(Pm)
        for j in range(nj):
            pj = par[j]
            N2[j] = Pm[j] if pj < 0 else N2[pj] + seg[pj] @ (Pm[j] - Pm[pj])
        st2 = np.zeros((nj, 8))
        for j in range(nj):
            q = sk[j, 3:7] / np.linalg.norm(sk[j, 3:7])
            st2[j, 3:7] = quat_from_mat(D[j] @ bake_mimic.qmat(q))
            st2[j, 7] = sk[j, 7]
        st2[:, :3] = N2 * 100.0
        rest = ch.blend_shape(torch.from_numpy(c)[None])
        posed = ch.skin_points(torch.from_numpy(st2)[None], rest)[0].numpy() / 100.0
        posed[:, 1] -= floor
        ours = V + np.einsum("s,sva->va", c[:45], shapes_r[:45]) + np.einsum("p,pva->va", pv, np.array(prop_v))
        J_ref = np.array([N2[jx[bake_mimic.starter_source(n)]] for n in snames])
        J_ours = np.array([NP[jx[bake_mimic.starter_source(n)]] for n in snames]) + np.array([0.0, floor, 0.0]) \
            + np.einsum("p,pja->ja", pv, np.array(prop_j))
        # Exact hand scale (what mimic.cpp does): scale the hand subtree about the wrist.
        hand_w = arrays[16]
        sl = {n: i for i, n in enumerate(snames)}
        hand_e = arrays[17]
        for side, kname, hw, he in (("L", "scale_l_hands", hand_w[0], hand_e[0]), ("R", "scale_r_hands", hand_w[1], hand_e[1])):
            kk = 2.0 ** pv[pnames.index(kname)]
            w8 = np.round(hw * 255.0) / 255.0
            wrist = J_ours[sl["Hand." + side]].copy()
            wrist_v = wrist - np.array([0.0, floor, 0.0])  # vertices are floor-shifted, joints are not
            ours = ours + (kk - 1.0) * (w8[:, None] * (ours - wrist_v) + he.astype(np.float32))
            for i, n in enumerate(snames):
                if is_hand_child(n, side):
                    J_ours[i] = wrist + kk * (J_ours[i] - wrist)
        jerr = np.linalg.norm(J_ref - J_ours, axis=1).max() * 1000.0
        err = np.linalg.norm(posed - ours, axis=1).max() * 1000.0
        worst_p, worst_j = max(worst_p, err), max(worst_j, jerr)
        label = "limits" if k == 0 else ("proportions" if k == 1 else "prop+ident")
        print(f"{label:11s} {k}: max vertex error {err:.4f} mm, max joint error {jerr:.4f} mm")
    ok &= worst_p < args.tolerance_mm and worst_j < args.tolerance_mm
    print(f"proportions: worst vertex {worst_p:.4f} mm, worst joint {worst_j:.4f} mm (tolerance {args.tolerance_mm} mm)")
    print(f"worst {worst:.6f} mm (tolerance {args.tolerance_mm} mm): {'PASS' if ok else 'FAIL'}")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
