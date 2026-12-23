#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Bake the MakeHuman forefoot onto the MIMIC template (ADR-0647).

MIMIC's toes come from a procedural sculpt (ADR-0642) on a body without modelled toes. The
MakeHuman hm08 base mesh (third_party/makehuman/base.obj.gz, CC0) has artist-modelled feet
with separate toes, pads and nail beds. This tool transfers that forefoot shape onto MIMIC's
own vertices; no MakeHuman vertex or triangle is copied into the engine, only per-position
displacements of MIMIC's existing surface.

Steps, per foot:
  1. MakeHuman body: decimetres -> metres, ground at y = 0, joints = centroids of the
     `joint-*` helper groups; the foot region is Loop-subdivided twice (the base mesh is a
     subdivision cage with ~5 mm toe facets).
  2. Warp MakeHuman into MIMIC's toe frame (ToeField from mimic_rest_export): lateral position
     piecewise-linear between the forefoot edges and toe boundaries; depth heel -> web and
     web -> tip per toe; height scaled by ankle height.
  3. Label both feet: toe 0..4 ahead of the web, 5 the rest of the foot.
  4. Shrink-wrap: each MIMIC position moves a fraction toward the closest point of the warped
     surface with its own label, then is Laplacian-relaxed (relaxation fades over the
     iterations), so vertices slide into clefts instead of folding.
  5. The displacement is blended in from 3.5 cm behind the toe joint line and above 7-11 cm
     height, then smoothed across the blend band; the right foot takes the left's, mirrored.

Usage:
  mimic_rest_export /tmp/rest            (tools/anatomy/review/mimic_rest_export.cpp)
  python3 tools/anatomy/bake_mimic_mh_feet.py --rest /tmp/rest \\
      --out engine/anatomy/src/mimic_mh_feet.inc
"""
import argparse
import gzip
import json
import pathlib

import numpy as np
import scipy.sparse as sp
from scipy.spatial import cKDTree

ROOT = pathlib.Path(__file__).resolve().parents[2]
ITERATIONS, STEP, RELAX = 60, 0.35, 0.8
RELAX_MIN = float(__import__('os').environ.get('RELAX_MIN', '0.5'))
BLEND_BACK, BLEND_FULL = 0.045, 0.01  # m behind the toe joint: no transfer / full transfer
HEIGHT_FULL, HEIGHT_NONE = 0.07, 0.11
LABEL_BACK = float(__import__('os').environ.get('LABEL_BACK', '0.004'))


def load_makehuman(path):
    V, F, groups, g = [], [], {}, None
    for line in gzip.open(path, "rt"):
        if line.startswith("v "):
            V.append([float(x) for x in line.split()[1:4]])
        elif line.startswith("g "):
            g = line.split()[1]
        elif line.startswith("f "):
            idx = [int(t.split("/")[0]) - 1 for t in line.split()[1:]]
            groups.setdefault(g, []).extend(idx)
            if g == "body":
                F.extend([idx[0], idx[k], idx[k + 1]] for k in range(1, len(idx) - 1))
    V = np.array(V) * 0.1
    F = np.array(F)
    V[:, 1] -= V[np.unique(F)][:, 1].min()
    J = {k[6:]: V[np.unique(v)].mean(0) for k, v in groups.items() if k.startswith("joint-")}
    return V, F, J


def loop_subdivide(V, F):
    """One Loop subdivision step (boundary edges: midpoints, boundary vertices kept)."""
    E = np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), axis=1)
    U, inv, cnt = np.unique(E, axis=0, return_inverse=True, return_counts=True)
    inv = inv.reshape(3, -1).T
    opp = np.concatenate([F[:, 2], F[:, 0], F[:, 1]])
    osum = np.zeros((len(U), 3))
    np.add.at(osum, inv.T.reshape(-1), V[opp])
    inner = cnt == 2
    mid = 0.5 * (V[U[:, 0]] + V[U[:, 1]])
    mid[inner] = 0.375 * (V[U[inner, 0]] + V[U[inner, 1]]) + 0.125 * osum[inner]
    n = len(V)
    nb = np.zeros((n, 3))
    val = np.zeros(n)
    np.add.at(nb, U[:, 0], V[U[:, 1]])
    np.add.at(nb, U[:, 1], V[U[:, 0]])
    np.add.at(val, U[:, 0], 1)
    np.add.at(val, U[:, 1], 1)
    bnd = np.zeros(n, bool)
    bnd[U[~inner].reshape(-1)] = True
    k = np.maximum(val, 1)
    beta = np.where(k == 3, 3 / 16, 3 / (8 * k))
    Vn = V.copy()
    m = ~bnd & (val > 0)
    Vn[m] = (1 - k[m, None] * beta[m, None]) * V[m] + beta[m, None] * nb[m]
    a, b, c = F[:, 0], F[:, 1], F[:, 2]
    ab, bc, ca = inv[:, 0] + n, inv[:, 1] + n, inv[:, 2] + n
    F2 = np.concatenate([np.c_[a, ab, ca], np.c_[b, bc, ab], np.c_[c, ca, bc], np.c_[ab, bc, ca]])
    return np.vstack([Vn, mid]), F2


def makehuman_foot(V, F, J, side):
    sx, p = (1, "l") if side == 0 else (-1, "r")
    tipj = [J[f"{p}-toe-{k}-{3 if k == 1 else 4}"] for k in range(1, 6)]
    cx = np.array([t[0] for t in tipj]) * sx
    foot = (V[:, 1] < 0.05) & (np.abs(V[:, 0] * sx - cx.mean()) < 0.08) & (V[:, 2] > 0.05)
    q = V[foot]
    u, s = q[:, 0] * sx, q[:, 2]
    bins = np.arange(cx[0] - 0.02, cx[4] + 0.02, 0.001)
    low = q[:, 1] < 0.03
    cont = np.array([s[low & (np.abs(u - b) < 0.0007)].max() if (low & (np.abs(u - b) < 0.0007)).any() else -1.0 for b in bins])
    tips = np.array([cont[np.abs(bins - cx[k]) < 0.004].max() for k in range(5)])
    webs = np.array([cont[(bins > cx[k] + 0.002) & (bins < cx[k + 1] - 0.002)].min() for k in range(4)])
    zm = np.mean([J[f"{p}-toe-{k}-1"][2] for k in range(1, 6)])
    m = np.abs(s - zm) < 0.005
    heel = V[(V[:, 1] < 0.03) & (np.abs(V[:, 0] * sx - cx.mean()) < 0.06), 2].min()
    edges = np.r_[u[m].min(), 0.5 * (cx[:-1] + cx[1:]), u[m].max()]
    mtp = np.array([J[f"{p}-toe-{k}-1"][2] for k in range(1, 6)])
    # Touching toes hide a cleft from the plan contour (MakeHuman's 2-3 cleft reads 41 mm ahead
    # of the joints against 24-29 mm elsewhere): cap each web at the median joint-to-web depth.
    pair = 0.5 * (mtp[:-1] + mtp[1:])
    webs = np.minimum(webs, pair + np.median(webs - pair) + 0.003)
    return dict(cx=cx, tips=tips, webs=webs, edges=edges, heel=heel, ankle=J[f"{p}-ankle"], mtp=mtp)


def extrap(x, xs, ys):
    y = np.interp(x, xs, ys)
    y += np.where(x < xs[0], (x - xs[0]) * (ys[1] - ys[0]) / (xs[1] - xs[0]), 0)
    y += np.where(x > xs[-1], (x - xs[-1]) * (ys[-1] - ys[-2]) / (xs[-1] - xs[-2]), 0)
    return y


def toe_web(w):
    return np.array([w[0]] + [0.5 * (w[k - 1] + w[k]) for k in range(1, 4)] + [w[3]])


def binned(y, s, u, gs, gu, top):
    """Per (s, u) bin: the lowest (sole) or highest (dorsum) y; empty bins filled from neighbours."""
    i = np.clip(np.searchsorted(gs, s) - 1, 0, len(gs) - 2)
    j = np.clip(np.searchsorted(gu, u) - 1, 0, len(gu) - 2)
    G = np.full((len(gs) - 1, len(gu) - 1), np.nan)
    for a, b, v in zip(i, j, y):
        if np.isnan(G[a, b]) or (v > G[a, b] if top else v < G[a, b]):
            G[a, b] = v
    for _ in range(40):
        if not np.isnan(G).any():
            break
        P = np.pad(G, 1, constant_values=np.nan)
        nb = np.stack([P[:-2, 1:-1], P[2:, 1:-1], P[1:-1, :-2], P[1:-1, 2:]])
        with np.errstate(all="ignore"):
            cnt = np.isfinite(nb).sum(0)
            fill = np.where(cnt > 0, np.nansum(nb, 0) / np.maximum(cnt, 1), np.nan)
        G = np.where(np.isnan(G), fill, G)
    K = np.array([0.25, 0.5, 0.25])
    for _ in range(2):
        G = np.apply_along_axis(lambda r: np.convolve(np.pad(r, 1, mode="edge"), K, "valid"), 0, G)
        G = np.apply_along_axis(lambda r: np.convolve(np.pad(r, 1, mode="edge"), K, "valid"), 1, G)
    return G, i, j


def fit_heights(yH, sH, uH, PM, sM, uM, wM, e):
    """Maps MakeHuman's sole-to-dorsum height at each forefoot (s, u) onto MIMIC's (the two feet
    stand differently: MakeHuman's ball and toe joints sit lower), toes taking the map at their
    web so they keep MakeHuman's own proportions; faded out over the midfoot."""
    gs = np.arange(-0.10, 0.012, 0.004)
    gu = np.arange(e[0] - 0.012, e[-1] + 0.016, 0.004)
    sc = np.minimum(sH, -0.004)
    keepH = (yH < 0.09) & (sH < 0.008)
    keepM = (PM[:, 1] < 0.09) & (sM < 0.008)
    out = []
    for top in (False, True):
        GM, _, _ = binned(PM[keepM, 1], sM[keepM], uM[keepM], gs, gu, top)
        GH, _, _ = binned(yH[keepH], sH[keepH], uH[keepH], gs, gu, top)
        i = np.clip(np.searchsorted(gs, sc) - 1, 0, len(gs) - 2)
        j = np.clip(np.searchsorted(gu, uH) - 1, 0, len(gu) - 2)
        out.append((GM[i, j], GH[i, j]))
    (mlo, hlo), (mhi, hhi) = out
    k = (mhi - mlo) / np.maximum(hhi - hlo, 0.005)
    # Ahead of the joint line only the sole offset applies: the toes keep MakeHuman's heights.
    k = 1 + (k - 1) * np.clip(-sH / 0.02, 0, 1)
    y2 = mlo + (yH - hlo) * k
    g = np.clip((sH + 0.08) / 0.04, 0, 1) * np.clip((0.10 - yH) / 0.02, 0, 1)
    g = g * g * (3 - 2 * g)
    return yH + (y2 - yH) * g


def warp(mV, M, T, P, side, PS):
    """MakeHuman's foot in MIMIC's toe frame: similarity-like, so the toes keep MakeHuman's
    proportions. Lateral: the forefoot edges onto MIMIC's; depth: heel and toe joint line onto
    MIMIC's (one scale, so toe length follows foot length); height: ankle ratio, then the
    per-(s, u) sole/dorsum fit behind the toes."""
    sx = 1 if side == 0 else -1
    mtp, f, l = (np.array(T[k]) for k in ("mtp", "f", "l"))
    e = np.array(T["edge"])
    foot = (P[:, 1] < 0.13) & (np.abs(P[:, 0] - mtp[0]) < 0.09)
    sM, uM = (P - mtp) @ f, (P - mtp) @ l
    heelm = sM[foot & (P[:, 1] < 0.03)].min()
    uH, sH, y = mV[:, 0] * sx, mV[:, 2], mV[:, 1]
    au = (e[-1] - e[0]) / (M["edges"][-1] - M["edges"][0])
    u2 = e[0] + (uH - M["edges"][0]) * au
    mt = M["mtp"].mean()
    ks = -heelm / (mt - M["heel"])
    s2 = (sH - mt) * ks
    eH = e[0] + (M["edges"] - M["edges"][0]) * au           # MakeHuman toe boundaries, MIMIC u
    cH = 0.5 * (eH[:-1] + eH[1:])
    wHm = toe_web((M["webs"] - mt) * ks)                     # webs per toe, MIMIC s
    W = mtp + np.outer(u2, l) + np.outer(s2, f)
    W[:, 1] = y * T["foot"][1] / M["ankle"][1]
    ps = PS[(np.abs(PS[:, 0] - mtp[0]) < 0.09) & (PS[:, 1] < 0.13)]
    W[:, 1] = fit_heights(W[:, 1], s2, u2, ps, (ps - mtp) @ f, (ps - mtp) @ l, None, e)
    labH = np.where(s2 > np.interp(u2, cH, wHm) - LABEL_BACK, np.clip(np.searchsorted(eH, u2) - 1, 0, 4), 5)
    labM = np.where(sM > np.interp(uM, cH, wHm) - LABEL_BACK, np.clip(np.searchsorted(eH, uM) - 1, 0, 4), 5)
    return W, foot, labH, labM, sM


def surface_samples(W, tris, n=24, seed=0):
    r = np.random.default_rng(seed)
    a, b = r.random((n, 1)), r.random((n, 1))
    m = a + b > 1
    a[m], b[m] = 1 - a[m], 1 - b[m]
    S = (W[tris[:, 0]][None] * (1 - a - b)[:, None] + W[tris[:, 1]][None] * a[:, None] + W[tris[:, 2]][None] * b[:, None]).reshape(-1, 3)
    return np.vstack([S, W[np.unique(tris)]])


def bake(rest, mh_path):
    blob = pathlib.Path(rest + ".bin").read_bytes()
    nv, nt = np.frombuffer(blob[:8], np.uint32)
    P = np.frombuffer(blob[8:8 + 12 * nv], np.float32).reshape(-1, 3).astype(float)
    T = np.frombuffer(blob[8 + 12 * nv:], np.uint32).reshape(-1, 3)
    D = json.loads(pathlib.Path(rest + ".json").read_text())
    assert D["positions"] == nv and all(t["ok"] for t in D["toes"])
    mV, mF, J = load_makehuman(mh_path)
    keep = mF[mV[mF][:, :, 1].max(1) < 0.2]
    used, remap = np.unique(keep, return_inverse=True)
    mV, mF = mV[used], remap.reshape(-1, 3)
    for _ in range(2):
        mV, mF = loop_subdivide(mV, mF)

    rows = np.r_[T[:, 0], T[:, 1], T[:, 2], T[:, 1], T[:, 2], T[:, 0]]
    cols = np.r_[T[:, 1], T[:, 2], T[:, 0], T[:, 0], T[:, 1], T[:, 2]]
    A = sp.csr_matrix((np.ones(len(rows)), (rows, cols)), shape=(nv, nv))
    A.data[:] = 1
    deg = np.maximum(np.asarray(A.sum(1)).ravel(), 1)[:, None]

    low = T[P[T][:, :, 1].max(1) < 0.13]
    PS = surface_samples(P, low, n=12, seed=1)
    active = np.zeros(nv, bool)
    label = np.full(nv, -1)
    blend = np.zeros(nv)
    trees = {}
    for side in (0, 1):
        M = makehuman_foot(mV, mF, J, side)
        W, foot, labH, labM, sM = warp(mV, M, D["toes"][side], P, side, PS)
        near = (W[mF][:, :, 1].max(1) < 0.16) & (np.abs(W[mF][:, :, 0].mean(1) - P[foot, 0].mean()) < 0.1)
        tlab = labH[mF].max(1)
        for L in range(6):
            tris = mF[near & ((tlab == L) | ((L == 5) & (labH[mF].min(1) == 5)))]
            S = surface_samples(W, tris)
            trees[(side, L)] = (cKDTree(S), S)
        idx = np.where(foot)[0]
        h = np.clip((HEIGHT_NONE - P[idx, 1]) / (HEIGHT_NONE - HEIGHT_FULL), 0, 1)
        g = np.clip((sM[idx] + BLEND_BACK) / (BLEND_BACK - BLEND_FULL), 0, 1)
        active[idx] = h > 0
        label[idx] = labM[idx] + 10 * side
        blend[idx] = (h * h * (3 - 2 * h)) * (g * g * (3 - 2 * g))

    Q = P.copy()
    act = active[:, None]
    for it in range(ITERATIONS):
        tgt = Q.copy()
        for (side, L), (tree, S) in trees.items():
            s = np.where(label == L + 10 * side)[0]
            if len(s):
                tgt[s] = S[tree.query(Q[s])[1]]
        Q = np.where(act, Q + STEP * (tgt - Q), Q)
        lam = RELAX_MIN + (RELAX - RELAX_MIN) * (1 - it / ITERATIONS)
        Q = np.where(act, Q + lam * ((A @ Q) / deg - Q), Q)
    d = (Q - P) * blend[:, None]
    band = (blend > 0) & (blend < 1)
    for _ in range(6):
        d[band] = 0.5 * d[band] + 0.5 * ((A @ d) / deg)[band]
    # The template is mirror-symmetric to under 1 mm: the right foot takes the left foot's displacement,
    # mirrored, so the transfer adds no asymmetry (D4 is a separate, seeded field).
    right = np.where((P[:, 0] < 0) & (np.abs(d).max(1) > 0))[0]
    tree = cKDTree(P * [-1, 1, 1])
    dist, mate = tree.query(P[right])
    assert dist.max() < 1e-3, f"unmirrored right-foot position ({dist.max() * 1000:.3f} mm)"
    d[right] = d[mate] * [-1, 1, 1]
    return int(nv), d


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--rest", required=True, help="mimic_rest_export output prefix")
    ap.add_argument("--makehuman", default=str(ROOT / "third_party/makehuman/base.obj.gz"))
    ap.add_argument("--out", default=str(ROOT / "engine/anatomy/src/mimic_mh_feet.inc"))
    args = ap.parse_args()
    nv, d = bake(args.rest, args.makehuman)
    um = np.round(d * 1e6).astype(int)
    sel = np.where(np.abs(um).max(1) > 0)[0]
    assert np.abs(um).max() < 32767
    mm = np.linalg.norm(d[sel], axis=1) * 1000
    lines = [
        "// SPDX-License-Identifier: Apache-2.0",
        "// Generated by tools/anatomy/bake_mimic_mh_feet.py (ADR-0647); do not edit.",
        "// MakeHuman hm08 forefoot (CC0, third_party/makehuman) shrink-wrapped onto the toe-sculpted",
        "// MIMIC rest template: rest position index and displacement in micrometres.",
        f"// {len(sel)} positions, median {np.median(mm):.2f} mm, max {mm.max():.2f} mm.",
        f"constexpr std::uint32_t kMhFeetPositions = {nv}u;",
        "constexpr MhFootPoint kMhFeet[] = {",
    ]
    lines += [f"{{{i}u, {um[i, 0]}, {um[i, 1]}, {um[i, 2]}}}," for i in sel]
    lines.append("};")
    pathlib.Path(args.out).write_text("\n".join(lines) + "\n")
    print(f"{len(sel)} positions, median {np.median(mm):.2f} mm, max {mm.max():.2f} mm -> {args.out}")


if __name__ == "__main__":
    main()
