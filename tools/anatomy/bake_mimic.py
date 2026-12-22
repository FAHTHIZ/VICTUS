#!/usr/bin/env python3
"""Bake the MIMIC Human base model from Meta's Momentum Human Rig (MHR).

MIMIC Human is Gamut's high-fidelity digital-human base. Its geometry,
identity space, facial expression space and skin weights are derived from
MHR v1.2.2 (Apache-2.0, https://github.com/facebookresearch/MHR). This tool
is the only place that reads MHR data; the engine consumes the baked,
engine-native `engine/anatomy/data/mimic_lod1.bin` and never depends on MHR
naming or file formats at runtime.

Modifications relative to MHR (see third_party/mhr/NOTICE):
  * reposed with MHR's own linear blend skinning from the MHR A-pose into
    Gamut's starter A-pose so every existing Gamut clip drives it unchanged,
    with elbow/knee/finger hinge axes aligned to the starter clip axes;
  * the 127-joint MHR skin remapped to Gamut's 60-joint starter layout,
    pruned to 4 influences and quantised to 8-bit weights;
  * a joint regressor added so the skeleton follows identity changes;
  * centimetres converted to metres, vertices split at UV seams, and
    identity/expression shapes quantised to 16-bit sparse deltas.
Pose-corrective blendshapes and the corrective MLP are not baked (M6).

Usage:
  bake_mimic.py --assets DIR [--out engine/anatomy/data/mimic_lod1.bin]
DIR must contain common/rig.npz and lod1/lod1.npz from the MHR v1.2.2
release assets; both are verified against pinned SHA-256 digests. Output is
byte-for-byte deterministic.
"""
from __future__ import annotations

import argparse
import hashlib
import pathlib
import re
import struct
import sys

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[2]
MHR_VERSION = "v1.2.2"
# SHA-256 of the extracted files from the v1.2.2 release archives
# (archive digests: common e8fa874c..., lod1 2ce8cb91... in mhr-assets-v1.json).
PINNED = {
    "common/rig.npz": "58edb549bda280c0f42a991b5d7f623cf5193c95afc524b252bf0c546de276b7",
    "lod1/lod1.npz": "c49cbd7cb05938c9c650b8f52a267769b23eb3a901c4eba272a66336eedebef4",
}
FORMAT_MAGIC = b"GMIM"
FORMAT_VERSION = 1

# MHR face expression coefficient names (mhr/face_expression.py, v1.x order).
FACE_EXPRESSION_NAMES = (
    "browLowerer_L", "browLowerer_R", "cheekPuff_L", "cheekPuff_R",
    "cheekRaiser_L", "cheekRaiser_R", "cheekSuck_L", "cheekSuck_R",
    "chinRaiser_B", "chinRaiser_T", "dimpler_L", "dimpler_R",
    "eyesClosed_L", "eyesClosed_R", "eyesLookDown_L", "eyesLookDown_R",
    "eyesLookLeft_L", "eyesLookLeft_R", "eyesLookRight_L", "eyesLookRight_R",
    "eyesLookUp_L", "eyesLookUp_R", "innerBrowRaiser_L", "innerBrowRaiser_R",
    "jawDrop", "jawSidewaysLeft", "jawSidewaysRight", "jawThrust",
    "lidTightener_L", "lidTightener_R", "lipCornerDepressor_L",
    "lipCornerDepressor_R", "lipCornerPuller_L", "lipCornerPuller_R",
    "lipFunneler_LB", "lipFunneler_LT", "lipFunneler_RB", "lipFunneler_RT",
    "lipPressor_L", "lipPressor_R", "lipPucker_L", "lipPucker_R",
    "lipStretcher_L", "lipStretcher_R", "lipSuck_LB", "lipSuck_LT",
    "lipSuck_RB", "lipSuck_RT", "lipTightener_L", "lipTightener_R",
    "lipsToward_LB", "lipsToward_LT", "lipsToward_RB", "lipsToward_RT",
    "lowerLipDepressor_L", "lowerLipDepressor_R", "mouthLeft", "mouthRight",
    "noseWrinkler_L", "noseWrinkler_R", "outerBrowRaiser_L",
    "outerBrowRaiser_R", "upperLidRaiser_L", "upperLidRaiser_R",
    "upperLipRaiser_L", "upperLipRaiser_R", "tongueOut", "tongueUp",
    "tongueDown", "tongueLeft", "tongueRight", "tongueWide",
)

# ---------------------------------------------------------------- math ----

def qmul(a, b):
    x1, y1, z1, w1 = a
    x2, y2, z2, w2 = b
    return np.array([
        w1 * x2 + x1 * w2 + y1 * z2 - z1 * y2,
        w1 * y2 - x1 * z2 + y1 * w2 + z1 * x2,
        w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2,
        w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2,
    ])


def qrot(q, v):
    q = q / np.linalg.norm(q)
    a = q[:3]
    c = np.cross(a, v)
    return v + 2.0 * (q[3] * c + np.cross(a, c))


def qmat(q):
    return np.stack([qrot(q, e) for e in np.eye(3)], axis=1)


def mat_to_quat(m):
    t = np.trace(m)
    if t > 0:
        s = np.sqrt(t + 1.0) * 2
        q = [(m[2, 1] - m[1, 2]) / s, (m[0, 2] - m[2, 0]) / s, (m[1, 0] - m[0, 1]) / s, 0.25 * s]
    elif m[0, 0] > m[1, 1] and m[0, 0] > m[2, 2]:
        s = np.sqrt(1.0 + m[0, 0] - m[1, 1] - m[2, 2]) * 2
        q = [0.25 * s, (m[0, 1] + m[1, 0]) / s, (m[0, 2] + m[2, 0]) / s, (m[2, 1] - m[1, 2]) / s]
    elif m[1, 1] > m[2, 2]:
        s = np.sqrt(1.0 + m[1, 1] - m[0, 0] - m[2, 2]) * 2
        q = [(m[0, 1] + m[1, 0]) / s, 0.25 * s, (m[1, 2] + m[2, 1]) / s, (m[0, 2] - m[2, 0]) / s]
    else:
        s = np.sqrt(1.0 + m[2, 2] - m[0, 0] - m[1, 1]) * 2
        q = [(m[0, 2] + m[2, 0]) / s, (m[1, 2] + m[2, 1]) / s, 0.25 * s, (m[1, 0] - m[0, 1]) / s]
    q = np.array(q)
    return q / np.linalg.norm(q)


def slerp_mat(a, b, t):
    qa, qb = mat_to_quat(a), mat_to_quat(b)
    if np.dot(qa, qb) < 0:
        qb = -qb
    d = np.clip(np.dot(qa, qb), -1, 1)
    th = np.arccos(d)
    if th < 1e-6:
        q = qa
    else:
        q = (np.sin((1 - t) * th) * qa + np.sin(t * th) * qb) / np.sin(th)
    return qmat(q / np.linalg.norm(q))


def unit(v):
    return v / np.linalg.norm(v)


def min_rot(a, b):
    """Smallest rotation matrix taking unit direction a onto b."""
    a, b = unit(a), unit(b)
    v = np.cross(a, b)
    c = float(np.dot(a, b))
    if np.linalg.norm(v) < 1e-12:
        return np.eye(3)
    k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + k + k @ k * (1.0 / (1.0 + c))


def frame(d, h):
    """Orthonormal frame with Y along d and X as close as possible to h."""
    y = unit(d)
    x = unit(h - np.dot(h, y) * y)
    z = np.cross(x, y)
    return np.stack([x, y, z], axis=1)


# ------------------------------------------------------------ starter ----

def starter_layout():
    txt = (ROOT / "engine/anatomy/src/layout.inc").read_text()
    pat = re.compile(r'\{"([^"]+)", (-?\d+), \{([^}]*)\}, \{([^}]*)\}, \{([^}]*)\}\}')
    out = []
    for m in pat.finditer(txt):
        f = lambda s: np.array([float(x.strip().rstrip("f")) for x in s.split(",")])
        out.append((m.group(1), int(m.group(2)), f(m.group(3)), f(m.group(4)), f(m.group(5))))
    if len(out) != 60:
        sys.exit(f"layout.inc: expected 60 joints, parsed {len(out)}")
    return out


def starter_world(layout):
    P, Q = [], []
    for name, parent, tm, _tf, r in layout:
        if parent < 0:
            Q.append(r)
            P.append(tm)
        else:
            Q.append(qmul(Q[parent], r))
            P.append(P[parent] + qrot(Q[parent], tm))
    return np.array(P), np.array(Q)


# ---------------------------------------------------------------- MHR ----

def mhr_rest(rig):
    off = rig["joint_offsets"].astype(np.float64)
    pre = rig["joint_prerotations"].astype(np.float64)
    par = rig["joint_parents"]
    n = len(off)
    P = np.zeros((n, 3))
    R = np.zeros((n, 3, 3))
    for j in range(n):
        p = par[j]
        if p < 0:
            P[j], R[j] = off[j], qmat(pre[j])
        else:
            R[j] = R[p] @ qmat(pre[j])
            P[j] = P[p] + R[p] @ off[j]
    return P, R


def starter_target(mhr_name: str) -> str:
    """Starter joint that inherits an MHR joint's skin weights."""
    n = mhr_name
    if n in ("body_world", "root", "c_spine0"):
        return "Hips"
    if n == "c_spine1":
        return "Spine"
    if n in ("c_spine2", "c_spine3"):
        return "Chest"
    if n.startswith("c_neck"):
        return "Neck"
    if n in ("c_head", "c_head_null"):
        return "Head"
    if n.startswith("c_jaw") or n.startswith("c_teeth") or n.startswith("c_tongue"):
        return "Jaw"
    side = {"l": "L", "r": "R"}.get(n[:1])
    if side is None or n[1] != "_":
        raise KeyError(n)
    b = n[2:]
    s = "." + side
    if b == "eye" or b == "eye_null":
        return "Eye" + s
    if b == "clavicle":
        return "Shoulder" + s
    if b in ("uparm", "uparm_twist0_proc", "uparm_twist1_proc"):
        return "UpperArm" + s
    if b.startswith("uparm_twist"):
        return "UpperArmTwist" + s
    if b in ("lowarm", "lowarm_twist1_proc", "lowarm_twist2_proc"):
        return "LowerArm" + s
    if b.startswith("lowarm_twist") or b == "wrist_twist":
        return "LowerArmTwist" + s
    if b in ("wrist", "pinky0"):
        return "Hand" + s
    if b in ("upleg", "upleg_twist0_proc", "upleg_twist1_proc", "upleg_twist2_proc"):
        return "UpperLeg" + s
    if b.startswith("upleg_twist"):
        return "UpperLegTwist" + s
    if b.startswith("lowleg"):
        return "LowerLeg" + s
    if b in ("foot", "talocrural", "subtalar", "transversetarsal"):
        return "Foot" + s
    if b == "ball":
        return "Toe" + s
    m = re.fullmatch(r"(thumb|index|middle|ring|pinky)(\d|_null)", b)
    if m:
        f = m.group(1).capitalize()
        k = m.group(2)
        if f == "Thumb":
            idx = {"0": 1, "1": 1, "2": 2, "3": 3, "_null": 3}[k]
        else:
            idx = {"1": 1, "2": 2, "3": 3, "_null": 3}[k]
        return f"{f}{idx}{s}"
    raise KeyError(n)


# Starter joint -> MHR joint that defines its rest position.
def starter_source(name: str) -> str:
    base, _, side = name.partition(".")
    s = side.lower()
    fixed = {"Hips": "root", "Spine": "c_spine1", "Chest": "c_spine2", "Neck": "c_neck",
             "Head": "c_head", "Jaw": "c_jaw"}
    if base in fixed:
        return fixed[base]
    m = {
        "Eye": "eye", "Shoulder": "clavicle", "UpperArm": "uparm",
        "UpperArmTwist": "uparm_twist2_proc", "LowerArm": "lowarm",
        "LowerArmTwist": "lowarm_twist3_proc", "Hand": "wrist", "UpperLeg": "upleg",
        "UpperLegTwist": "upleg_twist3_proc", "LowerLeg": "lowleg", "Foot": "foot", "Toe": "ball",
    }
    if base in m:
        return f"{s}_{m[base]}"
    f = re.fullmatch(r"(Thumb|Index|Middle|Ring|Pinky)(\d)", base)
    return f"{s}_{f.group(1).lower()}{f.group(2)}"


# ---------------------------------------------------------------- bake ----

def sha256(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def load_assets(assets: pathlib.Path):
    for rel, digest in PINNED.items():
        p = assets / rel
        if not p.exists():
            sys.exit(f"missing {p}; download MHR {MHR_VERSION} assets (see docs/MIMIC.md)")
        got = sha256(p)
        if got != digest:
            sys.exit(f"{p}: sha256 {got} does not match pinned {digest}")
    return np.load(assets / "common/rig.npz"), np.load(assets / "lod1/lod1.npz"), dict(PINNED)


def bake(assets: pathlib.Path, report: bool = False) -> bytes:
    rig, lod, file_digests = load_assets(assets)
    names = [str(n) for n in rig["joint_names"]]
    par = rig["joint_parents"]
    nj = len(names)
    ix = {n: i for i, n in enumerate(names)}

    layout = starter_layout()
    snames = [l[0] for l in layout]
    sparent = [l[1] for l in layout]
    six = {n: i for i, n in enumerate(snames)}
    SP, SQ = starter_world(layout)
    SR = np.array([qmat(q) for q in SQ])

    MP, MR = mhr_rest(rig)
    MP = MP / 100.0  # cm -> m

    base = lod["base_shape"].astype(np.float64) / 100.0
    shapes = lod["shape_vectors"].astype(np.float64) / 100.0
    skin_i = lod["skin_indices"]
    skin_w = lod["skin_weights"].astype(np.float64)
    faces = lod["faces"].astype(np.int64)
    tfaces = lod["texcoord_faces"].astype(np.int64)
    uvs = lod["texcoords"].astype(np.float64)
    nv = len(base)

    # ---- repose deltas D_j (world rotation about each joint) ------------
    D = np.tile(np.eye(3), (nj, 1, 1))
    clip_axis = {
        # Signed flex axes in starter joint-local frames, measured from the
        # starter clips (elbow, knee, finger curl); mirrored per side below.
        "LowerArm": np.array([-0.77, 0.0, 0.64]),
    }

    def s_world(name):
        return SP[six[name]], SR[six[name]]

    def flex_world_starter(name, local_r):
        _, R = s_world(name)
        return R @ local_r

    def mdir(a, b):
        return unit(MP[ix[b]] - MP[ix[a]])

    def sdir(a, b):
        return unit(SP[six[b]] - SP[six[a]])

    for side in ("l", "r"):
        S = "." + side.upper()
        # Clip axes were measured on the right side; the left mirrors local Z.
        mir = np.array([1.0, 1.0, -1.0]) if side == "l" else np.ones(3)
        # Elbow: flex axis maps forearm toward the front.
        h_s = flex_world_starter("LowerArm" + S, clip_axis["LowerArm"] * mir)
        d_up_m, d_lo_m = mdir(f"{side}_uparm", f"{side}_lowarm"), mdir(f"{side}_lowarm", f"{side}_wrist")
        h_m = unit(np.cross(d_up_m, d_lo_m))
        d_up_s, d_lo_s = sdir("UpperArm" + S, "LowerArm" + S), sdir("LowerArm" + S, "Hand" + S)
        D[ix[f"{side}_uparm"]] = frame(d_up_s, h_s) @ frame(d_up_m, h_m).T
        D[ix[f"{side}_lowarm"]] = frame(d_lo_s, h_s) @ frame(d_lo_m, h_m).T
        # Hand: wrist -> middle knuckle, oriented by the knuckle line
        # (index1 - pinky1). Both rigs define it the same way, so the palm
        # ends up facing the thigh exactly as on the starter mannequin.
        fingers = ("index", "middle", "ring", "pinky")
        lat_m = MP[ix[f"{side}_index1"]] - MP[ix[f"{side}_pinky1"]]
        lat_s = SP[six["Index1" + S]] - SP[six["Pinky1" + S]]
        d_hand_m = mdir(f"{side}_wrist", f"{side}_middle1")
        d_hand_s = sdir("Hand" + S, "Middle1" + S)
        R_hand = frame(d_hand_s, lat_s) @ frame(d_hand_m, lat_m).T
        D[ix[f"{side}_wrist"]] = R_hand
        D[ix[f"{side}_pinky0"]] = R_hand
        for f in fingers:
            F = f.capitalize()
            for k in (1, 2, 3):
                nxt = f"{side}_{f}{k + 1}" if k < 3 else f"{side}_{f}_null"
                d_m = mdir(f"{side}_{f}{k}", nxt)
                if k < 3:
                    d_s = sdir(f"{F}{k}" + S, f"{F}{k + 1}" + S)
                else:
                    d_s = SR[six[f"{F}3" + S]][:, 1]
                D[ix[f"{side}_{f}{k}"]] = frame(d_s, lat_s) @ frame(d_m, lat_m).T
            D[ix[f"{side}_{f}_null"]] = D[ix[f"{side}_{f}3"]]
        # Thumb: smallest rotation that carries each hand-relative segment
        # onto the starter segment, chained from the hand.
        prev = R_hand
        for k, mk in ((1, "thumb1"), (2, "thumb2"), (3, "thumb3")):
            nxt = f"{side}_thumb{k + 1}" if k < 3 else f"{side}_thumb_null"
            d_m = prev @ mdir(f"{side}_{mk}", nxt)
            d_s = sdir(f"Thumb{k}" + S, f"Thumb{k + 1}" + S) if k < 3 else SR[six["Thumb3" + S]][:, 1]
            prev = min_rot(d_m, d_s) @ prev
            D[ix[f"{side}_{mk}"]] = prev
        D[ix[f"{side}_thumb0"]] = slerp_mat(R_hand, D[ix[f"{side}_thumb1"]], 0.5)
        D[ix[f"{side}_thumb_null"]] = D[ix[f"{side}_thumb3"]]
        # Legs: knee hinge is the starter knee axis for both rigs.
        h_knee = flex_world_starter("LowerLeg" + S, np.array([1.0, 0.0, 0.0]))
        for mj, a, b, sa, sb in ((f"{side}_upleg", f"{side}_upleg", f"{side}_lowleg", "UpperLeg" + S, "LowerLeg" + S),
                                 (f"{side}_lowleg", f"{side}_lowleg", f"{side}_foot", "LowerLeg" + S, "Foot" + S),
                                 (f"{side}_foot", f"{side}_foot", f"{side}_ball", "Foot" + S, "Toe" + S)):
            D[ix[mj]] = frame(sdir(sa, sb), h_knee) @ frame(mdir(a, b), h_knee).T
        D[ix[f"{side}_ball"]] = D[ix[f"{side}_foot"]]
        for extra in ("talocrural", "subtalar", "transversetarsal"):
            D[ix[f"{side}_{extra}"]] = D[ix[f"{side}_foot"]]

    # Twist joints: rigid with their bone, forearm twists blend toward the hand.
    explicit = set(i for i in range(nj) if not np.allclose(D[i], np.eye(3)))
    for j in range(nj):
        n = names[j]
        if j in explicit:
            continue
        m = re.fullmatch(r"([lr])_lowarm_twist(\d)_proc", n)
        if m or re.fullmatch(r"[lr]_wrist_twist", n):
            side = n[0]
            a, b = MP[ix[f"{side}_lowarm"]], MP[ix[f"{side}_wrist"]]
            t = np.clip(np.dot(MP[j] - a, b - a) / np.dot(b - a, b - a), 0, 1)
            D[j] = slerp_mat(D[ix[f"{side}_lowarm"]], D[ix[f"{side}_wrist"]], t)
        elif par[j] >= 0:
            D[j] = D[par[j]]

    # Positions: propagate with the bone (non-twist) rotation of the parent.
    seg = np.zeros_like(D)
    NP = np.zeros_like(MP)
    for j in range(nj):
        twist = "twist" in names[j]
        p = par[j]
        seg[j] = seg[p] if (twist and p >= 0) else D[j]
        NP[j] = MP[j] if p < 0 else NP[p] + seg[p] @ (MP[j] - MP[p])

    # ---- skin the reposed mesh -----------------------------------------
    W = np.zeros((nv, nj))
    np.add.at(W, (np.repeat(np.arange(nv), skin_i.shape[1]), skin_i.ravel()), skin_w.ravel())
    W /= W.sum(1, keepdims=True)
    # v' = sum_j w_j (NP_j + D_j (v - MP_j))
    V = np.zeros((nv, 3))
    lin = np.zeros((nv, 3, 3))
    for j in np.nonzero(W.sum(0) > 0)[0]:
        w = W[:, j:j + 1]
        V += w * (NP[j] + (base - MP[j]) @ D[j].T)
        lin += w[:, :, None] * D[j][None]
    floor = V[:, 1].min()
    V[:, 1] -= floor
    NP[:, 1] -= floor
    shapes_r = np.einsum("vab,svb->sva", lin, shapes)

    # ---- remap skin to the starter layout -------------------------------
    T = np.zeros((nj, 60))
    for j, n in enumerate(names):
        T[j, six[starter_target(n)]] = 1.0
    SW = W @ T
    order = np.argsort(-SW, axis=1, kind="stable")[:, :4]
    top = np.take_along_axis(SW, order, 1)
    top /= top.sum(1, keepdims=True)
    q = np.floor(top * 255.0 + 0.5).astype(np.int64)
    for v in range(nv):
        diff = 255 - q[v].sum()
        q[v, 0] += diff
    q = np.clip(q, 0, 255)
    order = np.where(q > 0, order, 0)

    # ---- joint rest positions and regressor -----------------------------
    JP = np.array([NP[ix[starter_source(n)]] for n in snames])
    regress = []
    for k, n in enumerate(snames):
        p = sparent[k]
        wj = SW[:, k]
        if n.startswith("Eye"):
            d = np.linalg.norm(V - JP[k], axis=1)
            cand = np.nonzero(d < 0.022)[0]
        else:
            ring = (wj > 0.1) & ((SW[:, p] > 0.1) if p >= 0 else (wj > 0.1))
            cand = np.nonzero(ring)[0]
            if len(cand) < 12:
                cand = np.nonzero(wj > 0.05)[0]
        d = np.linalg.norm(V[cand] - JP[k], axis=1)
        cand = cand[np.argsort(d, kind="stable")[:192]]
        X = V[cand]
        # Minimum-norm affine weights: sum w = 1, sum w x = joint.
        A = np.vstack([X.T, np.ones(len(cand))])
        b = np.append(JP[k], 1.0)
        w = A.T @ np.linalg.solve(A @ A.T + 1e-12 * np.eye(4), b)
        regress.append((cand, w))
        err = np.abs(X.T @ w - JP[k]).max()
        if err > 1e-6:
            sys.exit(f"regressor for {n} does not reproduce rest joint ({err})")

    # ---- UV seam split ---------------------------------------------------
    pairs = np.stack([faces.ravel(), tfaces.ravel()], 1)
    uniq, inv = np.unique(pairs, axis=0, return_inverse=True)
    render_pos = uniq[:, 0]
    render_uv = uvs[uniq[:, 1]]
    tri = inv.reshape(-1, 3)
    # Outward winding check (signed volume must be positive).
    a, b, c = V[faces[:, 0]], V[faces[:, 1]], V[faces[:, 2]]
    vol = np.einsum("ij,ij->i", a, np.cross(b, c)).sum() / 6.0
    if vol <= 0:
        tri = tri[:, [0, 2, 1]]

    # ---- serialise -----------------------------------------------------
    out = bytearray()
    out += FORMAT_MAGIC
    nshapes = shapes_r.shape[0]
    out += struct.pack("<7I", FORMAT_VERSION, nv, len(render_pos), len(tri), 60, 45, nshapes - 45)
    out += V.astype("<f4").tobytes()
    out += np.ascontiguousarray(order.astype(np.uint8)).tobytes()
    out += np.ascontiguousarray(q.astype(np.uint8)).tobytes()
    out += render_pos.astype("<u4").tobytes()
    out += render_uv.astype("<f4").tobytes()
    out += tri.astype("<u4").tobytes()
    for k in range(60):
        cand, w = regress[k]
        out += struct.pack("<I", len(cand))
        out += cand.astype("<u4").tobytes()
        out += w.astype("<f4").tobytes()
    id_names = [f"body{i:02d}" for i in range(20)] + [f"head{i:02d}" for i in range(20)] + [f"hand{i:02d}" for i in range(5)]
    all_names = id_names + list(FACE_EXPRESSION_NAMES)
    if len(all_names) != nshapes:
        sys.exit(f"expected {len(all_names)} shapes, found {nshapes}")
    stats = []
    for s in range(nshapes):
        dlt = shapes_r[s]
        mag = np.abs(dlt).max(1)
        keep = np.nonzero(mag > 2e-6)[0]
        scale = max(np.abs(dlt[keep]).max() / 32767.0, 1e-9) if len(keep) else 1e-9
        qd = np.clip(np.round(dlt[keep] / scale), -32767, 32767).astype("<i2")
        nm = all_names[s].encode()
        out += struct.pack("<B", len(nm)) + nm
        out += struct.pack("<fI", scale, len(keep))
        out += keep.astype("<u4").tobytes()
        out += qd.tobytes()
        stats.append((all_names[s], len(keep), float(np.abs(dlt).max())))
    out += b"GMIE"

    if report:
        h = V[:, 1].max()
        print(f"vertices {nv} render {len(render_pos)} triangles {len(tri)} height {h:.4f} m")
        print("asset digests", file_digests)
        for k, n in enumerate(snames):
            print(f"  {n:16s} {JP[k].round(4)} regress {len(regress[k][0])}")
        print("shape stats (name, nonzero, max m):", stats[:3], stats[45:48])
        print(f"bytes {len(out)}")
    return bytes(out), (V, tri, render_pos, JP, shapes_r, order, q, regress, D, NP, floor)


# Identity and sample indices of the C++ parity test ("MIMIC: the C++ generator matches the float64
# bake reference"). The reference is computed here before int16 quantisation.
FIXTURE_IDENTITY = {0: 1.5, 3: -1.0, 20: 2.0, 41: 1.0}
FIXTURE_VERTICES = (0, 1234, 5000, 9876, 12000, 15555, 19000)
FIXTURE_JOINTS = (0, 4, 8, 58)


def print_fixture(arrays):
    V, _tri, render_pos, _JP, shapes_r, _order, _q, regress = arrays[:8]
    Vi = V.copy()
    for k, c in FIXTURE_IDENTITY.items():
        Vi += c * shapes_r[k]
    floor = Vi[:, 1].min()
    Vi[:, 1] -= floor
    print("parity fixture identity", FIXTURE_IDENTITY)
    for i in FIXTURE_VERTICES:
        print(f"  vertex {i:5d} {np.round(Vi[render_pos[i]], 6).tolist()}")
    for j in FIXTURE_JOINTS:
        cand, w = regress[j]
        print(f"  joint  {j:5d} {np.round(Vi[cand].T @ w, 6).tolist()}")
    print(f"  height {Vi[:, 1].max():.6f}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--assets", type=pathlib.Path, required=True)
    ap.add_argument("--out", type=pathlib.Path, default=ROOT / "engine/anatomy/data/mimic_lod1.bin")
    ap.add_argument("--report", action="store_true")
    ap.add_argument("--fixture", action="store_true",
                    help="print the float64 parity reference used by tests/anatomy/mimic_tests.cpp")
    args = ap.parse_args()
    data, arrays = bake(args.assets, args.report)
    if args.fixture:
        print_fixture(arrays)
    args.out.write_bytes(data)
    print(f"wrote {args.out} ({len(data)} bytes, sha256 {hashlib.sha256(data).hexdigest()})")


if __name__ == "__main__":
    main()
