# SPDX-License-Identifier: Apache-2.0
"""The VICTUS basic mannequins, Mannequin M and Mannequin F (docs/CHARACTERS.md#basic-mannequins).

Low-cost stand-ins in the spirit of Unreal's Manny and Quinn: one skinned primitive, one material,
no subdivision, a smooth featureless head and segmented joints, on the same 60-joint skeleton and
41-clip library as Orion and Nova, so every clip, controller, ragdoll map, socket and script that
works on the Frame characters works on them. Use them for crowds, prototypes, mobile and
low-tier hardware, retargeting previews and anywhere the armoured characters cost too much.

Usage (same environment as build_characters.py):
  python tools/characters/basic.py [--out engine/project/data/characters] [--only mannequin_m|mannequin_f]
                                   [--size 1.0] [--no-ao]
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import sys
import time
from dataclasses import dataclass

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import anim  # noqa: E402
import bake  # noqa: E402
import build_characters as bc  # noqa: E402
import fit  # noqa: E402
import gltf  # noqa: E402
import mh  # noqa: E402
from mannequin import Head, HullSurface, head_quads, smooth01, taubin, _unit  # noqa: E402
from meshops import Quads, renderable, repack_islands, tangents  # noqa: E402

PIPELINE_VERSION = 1
TEXTURE_SIZE = 1024


@dataclass
class Look:
    shell: tuple  # linear base colour of the shell
    joint: tuple  # linear base colour of the joint rings
    accent: tuple  # chest mark
    rough: float
    joint_rough: float


SPECS = {
    "mannequin_m": fit.Spec("mannequin_m", "MannequinM",
                            mh.Macro(gender=1.0, muscle=0.62, weight=0.50, african=1 / 3, asian=1 / 3, caucasian=1 / 3),
                            skull_top=1.80, profile="VictusHumanoid.MannequinM", head_scale=0.92, leg_scale=1.02,
                            neck_scale=0.92),
    "mannequin_f": fit.Spec("mannequin_f", "MannequinF",
                            mh.Macro(gender=0.0, muscle=0.55, weight=0.40, african=1 / 3, asian=1 / 3, caucasian=1 / 3),
                            skull_top=1.70, profile="VictusHumanoid.MannequinF", head_scale=0.92, leg_scale=1.04,
                            neck_scale=0.90),
}
DISPLAY = {"mannequin_m": "Mannequin M", "mannequin_f": "Mannequin F"}
LOOKS = {
    "mannequin_m": Look(shell=(0.50, 0.50, 0.52), joint=(0.035, 0.036, 0.040), accent=(0.80, 0.22, 0.04),
                        rough=0.42, joint_rough=0.62),
    "mannequin_f": Look(shell=(0.52, 0.50, 0.49), joint=(0.035, 0.036, 0.040), accent=(0.80, 0.22, 0.04),
                        rough=0.42, joint_rough=0.62),
}

# Joint rings: (joint whose head is the ring centre, radius in metres).
RINGS = [("UpperArm", 0.075), ("LowerArm", 0.050), ("Hand", 0.038),
         ("LowerLeg", 0.065), ("Foot", 0.050)]
FINGERS = ("Thumb", "Index", "Middle", "Ring", "Pinky")
NECK_CUT = [None]  # set by geometry(): the height of the head/body join


class _Landmarks:
    """The subset of mannequin_materials.Landmarks the skeleton and socket code reads."""

    def __init__(self, body: fit.Body):
        J = {n: (np.asarray(h), np.asarray(t)) for n, _, h, t in body.joints}
        self.J = J
        self.eL, self.eR = J["Eye.L"][0], J["Eye.R"][0]
        self.eye_mid = 0.5 * (self.eL + self.eR)
        self.hands = {}
        for t, side in (("L", 1.0), ("R", -1.0)):
            i1, p1, wr, m1 = J[f"Index1.{t}"][0], J[f"Pinky1.{t}"][0], J[f"Hand.{t}"][0], J[f"Middle1.{t}"][0]
            n = np.cross(i1 - p1, m1 - wr)
            n /= np.linalg.norm(n)
            if n[0] * side < 0:
                n = -n
            self.hands[t] = {"dorsal": n, "wrist": wr}


def geometry(body: fit.Body):
    """One quad mesh: the smoothed body below the jaw plus a smooth featureless head; weights."""
    J = {n: (np.asarray(h), np.asarray(t)) for n, _, h, t in body.joints}
    names = [j[0] for j in body.joints]
    obj = body.obj
    faces = obj.group_faces("body")
    fpos = np.array([[c[0] for c in obj.faces[i]] for i in faces])
    q_all = Quads(body.v, fpos, obj.vt.copy() * np.array([1.0, -1.0]) + np.array([0.0, 1.0]),
                  np.array([[c[1] for c in obj.faces[i]] for i in faces]))
    q, used = q_all.subset(np.arange(len(faces)))
    W = body.weights[used]
    v = q.v
    hand_d = np.min([np.linalg.norm(v - J[f"Hand.{t}"][0], axis=1) for t in ("L", "R")], axis=0)
    q = Quads(taubin(v, q.f, smooth01((hand_d - 0.03) / 0.05), iters=16), q.f, q.uv, q.fuv)

    # Feet: smoothed into a simple sock shape (no toes), as a test mannequin's feet are.
    foot_z = max(J["Foot.L"][0][2], J["Foot.R"][0][2]) + 0.02
    fmask = 1.0 - smooth01((q.v[:, 2] - foot_z) / 0.03)
    q = Quads(taubin(q.v, q.f, fmask, iters=40), q.f, q.uv, q.fuv)

    # Jaw plane (as mannequin.assemble): the body keeps the faces below it; the head is the convex
    # hull of the blurred head above it (a smooth egg with a soft brow and chin, as the helmet is
    # built), and the neck rises into its flat underside.
    jaw_tip = J["Jaw"][1]
    back = J["Head"][0] + np.array([0, 0.10, -0.012])
    po = jaw_tip + np.array([0, 0.0, 0.004])
    tdir = _unit(back - po)
    pn = _unit(np.cross(np.cross(tdir, np.array([0, 0, -1.0])), tdir))
    if pn[2] > 0:
        pn = -pn
    c = q.v[q.f].mean(1)
    keep = np.where((c - po) @ pn > 0.004)[0]
    bq, bused = q.subset(keep)
    bW = W[bused]
    head = Head(J, body.v, fpos, (po, pn), blur=0.016)
    hull = HullSurface(head, lambda d: np.full(len(d), 0.0015))
    hq = head_quads(hull, n=22)
    hW = np.zeros((len(hq.v), W.shape[1]))
    hW[:, names.index("Head")] = 1.0
    NECK_CUT[0] = (po, pn)

    nb = len(bq.v)
    merged = Quads(np.concatenate([bq.v, hq.v]), np.concatenate([bq.f, hq.f + nb]),
                   np.concatenate([bq.uv, hq.uv]), np.concatenate([bq.fuv, hq.fuv + len(bq.uv)]))
    merged = repack_islands(merged)
    return merged, np.concatenate([bW, hW]), J


def maps(tx, P, N, J, look: Look, seed):
    """Satin shell, graphite joint rings with a recessed seam, segmented fingers, a chest mark."""
    n = len(P)
    ring = np.zeros(n)
    seam = np.zeros(n)
    for jn, rad in RINGS:
        for t in ("L", "R") if jn != "Neck" else ("",):
            key = f"{jn}.{t}" if t else jn
            d = np.linalg.norm(P - J[key][0], axis=1)
            ring = np.maximum(ring, 1.0 - smooth01((d - rad) / 0.004))
            seam = np.maximum(seam, np.exp(-((d - rad) / 0.0016) ** 2))
    # Neck collar: the neck just under the head's flat underside.
    neck = J["Neck"][0]
    po, pn = NECK_CUT[0]
    near_neck = 1.0 - smooth01((np.linalg.norm(P[:, :2] - neck[:2], axis=1) - 0.085) / 0.01)
    h = (P - po) @ pn
    ring = np.maximum(ring, near_neck * (1.0 - smooth01((h - 0.030) / 0.003)))
    seam = np.maximum(seam, near_neck * np.exp(-((h - 0.030) / 0.0016) ** 2))
    # Waist ring at the Spine joint, torso only.
    zs = J["Spine"][0][2]
    torso = 1.0 - smooth01((np.abs(P[:, 0]) - 0.17) / 0.02)
    dz = np.abs(P[:, 2] - zs)
    ring = np.maximum(ring, torso * (1.0 - smooth01((dz - 0.022) / 0.004)))
    seam = np.maximum(seam, torso * np.exp(-((dz - 0.022) / 0.0016) ** 2))
    # Finger segments: a fine groove at every knuckle (the finger bones read on the surface).
    for t in ("L", "R"):
        for f in FINGERS:
            for k in (1, 2, 3):
                d = np.linalg.norm(P - J[f"{f}{k}.{t}"][0], axis=1)
                seam = np.maximum(seam, 0.8 * np.exp(-(d / 0.0035) ** 2) * (d < 0.012))
    # Chest mark: a small V above the sternum.
    chest = J["Chest"][0]
    front = (P[:, 1] < chest[1] - 0.05) & (N[:, 1] < -0.3)
    u = P[:, 0]
    w = P[:, 2] - (chest[2] + 0.11)
    arm = np.abs(np.abs(u) - (w + 0.035) * 0.45) < 0.0055
    vmark = front & arm & (w > -0.035) & (w < 0.018) & (np.abs(u) < 0.03)

    noise = bake.fbm(P, 90.0, octaves=3, seed=seed) - 0.5
    shell = np.array(look.shell)[None, :] * (1.0 + 0.04 * noise[:, None])
    col = shell * (1 - ring[:, None]) + np.array(look.joint)[None, :] * ring[:, None]
    col = np.where(vmark[:, None], np.array(look.accent)[None, :], col)
    col *= (1.0 - 0.6 * seam)[:, None]
    rough = look.rough * (1 - ring) + look.joint_rough * ring + 0.03 * noise
    ribs = ring * 0.00025 * np.sin(P[:, 2] * 2 * math.pi / 0.004)
    height = -0.0009 * seam + ribs + 0.00004 * noise
    return {"color": col, "rough": rough[:, None], "metal": np.zeros((n, 1)), "cavity": (1.0 - 0.45 * seam)[:, None],
            "height": height}


def build_one(key, out_dir, size_scale, ao):
    t0 = time.time()
    spec = SPECS[key]
    look = LOOKS[key]
    bc.log(f"{spec.name}: fitting")
    body = fit.build(spec)
    q, W, J = geometry(body)
    r = renderable(q)
    r.nrm = bc._seam_normals(r, r.nrm)
    r.tan = tangents(r.pos, r.nrm, r.uv, r.tri)
    bc.log(f"{spec.name}: {len(r.tri)} triangles, texturing")
    size = int(TEXTURE_SIZE * size_scale)
    tx = bake.rasterize(r, size)
    P = tx.interp(r.pos)
    N = tx.interp(r.nrm)
    N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
    seed = int(hashlib.sha256(key.encode()).hexdigest()[:6], 16) % 10000
    m = maps(tx, P, N, J, look, seed)
    mask = tx.mask()
    occl = bake.bake_ao(r, size, samples=32, distance=0.10) if ao else np.ones((size, size))
    tex = {
        "baseColor": ("image/jpeg", bake.jpeg(bake.linear_to_srgb(bake.dilate(tx.image(m["color"]), mask, 16)), 93)),
        "normal": ("image/jpeg", bake.jpeg(bake.dilate(tx.image(bake.encode_normal(bake.height_to_normal(tx, m["height"])), 0.5),
                                                       mask, 16), 95)),
    }
    orm = np.stack([occl * tx.image(m["cavity"], 1.0)[..., 0], tx.image(m["rough"], 0.5)[..., 0],
                    tx.image(m["metal"], 0.0)[..., 0]], 2)
    tex["orm"] = ("image/jpeg", bake.jpeg(bake.dilate(orm, mask, 16), 93))

    sk = bc.Skeleton(body)
    L = _Landmarks(body)
    path = os.path.join(out_dir, f"victus_{key}.glb")
    data, clips = export(spec, sk, L, r, W, tex, path)
    bc.log(f"{spec.name}: {path} {len(data) / 1e6:.2f} MB, {len(r.tri)} triangles, {len(sk.names)} joints, "
           f"{len(clips)} clips, {time.time() - t0:.0f}s")
    return {"file": os.path.basename(path), "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
            "triangles": int(len(r.tri)), "joints": len(sk.names), "blendShapes": 0, "clips": len(clips)}


def export(spec, sk, L, r, W, tex, out_path):
    w = gltf.Writer()
    name = spec.name
    rig = w.node("Rig", root=True)
    body_node = w.node(f"{name}_Body", parent=rig)
    w.node("Socket.Root", parent=rig)
    joint_nodes = []
    for j, n in enumerate(sk.names):
        p = sk.parent[j]
        joint_nodes.append(w.node(n, parent=rig if p is None else joint_nodes[p], t=sk.local_t[j],
                                  r=gltf.quat_from_matrix(sk.local_r[j])))

    def socket(sname, joint, pos_auth, R_world_gl=None):
        j = sk.names.index(joint)
        Rw = np.eye(3) if R_world_gl is None else R_world_gl
        w.node(sname, parent=joint_nodes[j], t=sk.M[j].T @ (gltf.to_gl(pos_auth) - sk.T[j]),
               r=gltf.quat_from_matrix(sk.M[j].T @ Rw))

    J = L.J
    top = float(r.pos[np.abs(r.pos[:, 0]) < 0.02][:, 2].max())
    socket("Socket.Head", "Head", np.array([0, J["Head"][0][1], top]))
    socket("Socket.Face", "Head", L.eye_mid + np.array([0, -0.03, 0]))
    chest_z = J["Chest"][0][2] + 0.08
    sv = r.pos[np.abs(r.pos[:, 2] - chest_z) < 0.02]
    socket("Socket.Back", "Chest", np.array([0, sv[np.abs(sv[:, 0]) < 0.05][:, 1].max() + 0.02, chest_z]))
    for t, s in (("L", 1), ("R", -1)):
        wr, m1 = J[f"Hand.{t}"][0], J[f"Middle1.{t}"][0]
        along = (m1 - wr) / np.linalg.norm(m1 - wr)
        palm = -L.hands[t]["dorsal"]
        palm = palm - along * (palm @ along)
        palm /= np.linalg.norm(palm)
        Ra = np.stack([np.cross(along, palm), along, palm], 1)
        socket(f"Socket.Hand.{t}", f"Hand.{t}", wr + (m1 - wr) * 0.75 + palm * 0.025, bc.C @ Ra)
        hips = J["Hips"][0]
        hv = r.pos[(np.abs(r.pos[:, 2] - (hips[2] - 0.02)) < 0.015) & (np.abs(r.pos[:, 0]) < 0.25)]
        socket(f"Socket.Hip.{t}", "Hips", np.array([s * (np.abs(hv[:, 0]).max() + 0.01), hips[1], hips[2] - 0.02]))

    ti = {k: w.texture(w.image(f"{name}_Shell_{k}", data, mime)) for k, (mime, data) in tex.items()}
    mat = w.material({"name": f"{name}_Shell",
                      "pbrMetallicRoughness": {"baseColorTexture": {"index": ti["baseColor"]},
                                               "metallicRoughnessTexture": {"index": ti["orm"]},
                                               "metallicFactor": 1.0, "roughnessFactor": 1.0},
                      "normalTexture": {"index": ti["normal"]}, "occlusionTexture": {"index": ti["orm"]}})
    idx, wts = bc.top4(W[r.src])
    prim = w.skinned_primitive(gltf.to_gl(r.pos), gltf.to_gl(r.nrm), r.uv, gltf.to_gl_tangent(r.tan), r.tri, idx, wts, mat)
    w.j["nodes"][body_node]["mesh"] = w.mesh(f"{name}_Body", [prim])
    skin = w.skin(f"{name}_Skeleton", joint_nodes, sk.inverse_bind(), skeleton=joint_nodes[0])
    w.j["nodes"][body_node]["skin"] = skin

    hips = sk.names.index("Hips")
    il, ir, ia = sk.names.index("UpperLeg.L"), sk.names.index("LowerLeg.L"), sk.names.index("Foot.L")
    lengths = anim.Body(float(np.linalg.norm(sk.head[ir] - sk.head[il])), float(np.linalg.norm(sk.head[ia] - sk.head[ir])))
    axes = bc.hand_axes(sk, L)
    arm_rest = {}
    for side, t in ((1, "L"), (-1, "R")):
        d = sk.head[sk.names.index(f"LowerArm.{t}")] - sk.head[sk.names.index(f"UpperArm.{t}")]
        arm_rest[side] = math.degrees(math.atan2(abs(d[0]), -d[2]))
    clip_meta = []
    for cname, seconds, fn, loop in anim.CLIPS:
        frames = max(2, int(round(seconds * anim.FPS)) + 1)
        times = np.linspace(0, seconds, frames)
        rots, locs = {}, []
        for i in range(frames):
            p = anim.Pose(axes, arm_rest)
            fn(lengths, p, i / (frames - 1))
            for jn, qv in p.q.items():
                rots.setdefault(jn, [None] * frames)[i] = qv
            locs.append(p.loc.copy())
        channels = []
        for jn, qs in rots.items():
            j = sk.names.index(jn)
            vals = np.array([gltf.quat_from_matrix(sk.local_from_delta(
                j, np.eye(3) if qv is None else bc.quat_to_mat(qv / np.linalg.norm(qv)))) for qv in qs])
            for k in range(1, len(vals)):
                if vals[k] @ vals[k - 1] < 0:
                    vals[k] = -vals[k]
            channels.append((joint_nodes[j], "rotation", times, vals))
        locs = np.array(locs)
        if np.abs(locs).max() > 1e-7 or cname in ("Idle", "Walk", "Run", "Jump", "Fall", "Land", "Interact"):
            channels.append((joint_nodes[hips], "translation", times, sk.local_t[hips][None, :] + gltf.to_gl(locs)))
        if not channels:
            # Face-only clips drive blend shapes the mannequins do not have: keep them as a still
            # Jaw channel so the shared controller's Face layer finds every clip it names.
            j = sk.names.index("Jaw")
            channels.append((joint_nodes[j], "rotation", times[[0, -1]],
                             np.array([gltf.quat_from_matrix(sk.local_r[j])] * 2)))
        w.animation(cname, channels)
        clip_meta.append({"name": cname, "seconds": seconds, "loop": bool(loop),
                          "layer": "Face" if cname in anim.FACE_ONLY else "Full"})

    extras = {"victus": {
        "kind": "character", "pipeline": "tools/characters/basic.py", "pipelineVersion": PIPELINE_VERSION,
        "character": spec.key, "displayName": DISPLAY[spec.key], "profile": spec.profile,
        "skeleton": "VictusHumanoid", "coreJoints": 21, "joints": len(sk.names),
        "height": float(r.pos[:, 2].max()), "skullTop": top, "look": "basic",
        "materials": ["Shell"], "blendShapes": [], "equipment": [], "clips": clip_meta,
        "sockets": ["Socket.Root", "Socket.Head", "Socket.Face", "Socket.Back", "Socket.Hand.L", "Socket.Hand.R",
                    "Socket.Hip.L", "Socket.Hip.R"],
        "provenance": {"baseMesh": "MakeHuman hm08 (CC0 1.0), third_party/makehuman; smoothed, featureless head",
                       "macro": spec.macro.__dict__},
    }}
    data = w.tobytes(extras=extras)
    with open(out_path, "wb") as fh:
        fh.write(data)
    return data, clip_meta


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", default=os.path.join(os.path.dirname(__file__), "..", "..", "engine", "project", "data", "characters"))
    ap.add_argument("--only", choices=sorted(SPECS))
    ap.add_argument("--size", type=float, default=1.0)
    ap.add_argument("--no-ao", action="store_true")
    a = ap.parse_args(argv)
    os.makedirs(a.out, exist_ok=True)
    report = {k: build_one(k, a.out, a.size, not a.no_ao) for k in ([a.only] if a.only else sorted(SPECS))}
    if not a.only and a.size == 1.0 and not a.no_ao:
        with open(os.path.join(a.out, "mannequins.build.json"), "w") as fh:
            json.dump({"pipelineVersion": PIPELINE_VERSION, "characters": report}, fh, indent=2, sort_keys=True)
            fh.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
