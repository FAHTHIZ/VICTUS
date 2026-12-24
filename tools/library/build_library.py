# SPDX-License-Identifier: Apache-2.0
"""Builds the first-party Gamut Library animation packs (ADR-0279).

    python3 tools/library/build_library.py            # writes library/animations/*.glb + catalogue
    python3 tools/library/build_library.py --check    # rebuilds in memory, compares with the files
    python3 tools/library/build_library.py --sheets out/  # also writes stick-figure contact sheets

Each pack is one GLB: the Gamut Humanoid skeleton (same 60 joint names and rest pose as Mannequin M and
the retired Mannequin F, plus the sockets), a skinned "Gamut Puppet" mannequin so the file previews on its own, and
every clip of the pack as a glTF animation. Apply the clips to any humanoid with an Animator's
`clip_source` (ADR-0075 retargeting by bone name). Clip metadata (loop, tags, description, root
motion, contact frames in descriptions) is in `extras.gamut.clips`.
"""
from __future__ import annotations

import argparse
import hashlib
import importlib
import json
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools", "characters"))

import gltf  # noqa: E402
import humanoid  # noqa: E402
import motion as M  # noqa: E402

PACKS = ("interaction", "reactions", "combat", "locomotion", "emotes")
OUT_DIR = os.path.join(ROOT, "library", "animations")
CATALOGUE = os.path.join(ROOT, "library", "catalogue.json")
PIPELINE_VERSION = 1
TOL = 2e-5


# ---- puppet mesh ------------------------------------------------------------------------------

def _frame(axis):
    a = axis / np.linalg.norm(axis)
    h = np.array([1.0, 0, 0]) if abs(a[0]) < 0.9 else np.array([0, 1.0, 0])
    u = np.cross(a, h)
    u /= np.linalg.norm(u)
    return a, u, np.cross(a, u)


def capsule(a, b, r0, r1, seg=14, rings=4):
    """Tapered capsule from a to b (radii r0 at a, r1 at b): positions, normals, triangles."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    ax, u, v = _frame(b - a)
    L = float(np.linalg.norm(b - a))
    pos, nrm = [], []
    rows = []
    # Hemisphere at a (south), body, hemisphere at b (north).
    for i in range(rings, 0, -1):
        t = math.pi / 2 * i / rings
        rows.append((a - ax * r0 * math.sin(t), r0 * math.cos(t), -math.sin(t)))
    for i in range(3):
        k = i / 2
        rows.append((a + ax * L * k, r0 + (r1 - r0) * k, 0.0))
    for i in range(1, rings + 1):
        t = math.pi / 2 * i / rings
        rows.append((b + ax * r1 * math.sin(t), r1 * math.cos(t), math.sin(t)))
    for c, r, s in rows:
        for j in range(seg):
            ph = 2 * math.pi * j / seg
            d = u * math.cos(ph) + v * math.sin(ph)
            pos.append(c + d * r)
            n = d * math.sqrt(max(0.0, 1 - s * s)) + ax * s
            nrm.append(n / (np.linalg.norm(n) or 1))
    tri = []
    for i in range(len(rows) - 1):
        for j in range(seg):
            p0, p1 = i * seg + j, i * seg + (j + 1) % seg
            q0, q1 = p0 + seg, p1 + seg
            tri += [(p0, p1, q0), (p1, q1, q0)]
    return np.array(pos), np.array(nrm), np.array(tri)


def ellipsoid(c, radii, axes=np.eye(3), seg=18, rings=10):
    pos, nrm = [], []
    for i in range(rings + 1):
        th = math.pi * i / rings
        for j in range(seg):
            ph = 2 * math.pi * j / seg
            d = np.array([math.sin(th) * math.cos(ph), math.sin(th) * math.sin(ph), math.cos(th)])
            p = axes @ (d * radii)
            n = axes @ (d / radii)
            pos.append(np.asarray(c) + p)
            nrm.append(n / np.linalg.norm(n))
    tri = []
    for i in range(rings):
        for j in range(seg):
            p0, p1 = i * seg + j, i * seg + (j + 1) % seg
            tri += [(p0, p0 + seg, p1), (p1, p0 + seg, p1 + seg)]
    return np.array(pos), np.array(nrm), np.array(tri)


RADII = {"Hips": (0.0, 0.0), "Spine": (0.105, 0.115), "Chest": (0.125, 0.07), "Neck": (0.045, 0.045),
         "UpperArm": (0.05, 0.042), "LowerArm": (0.04, 0.032), "UpperLeg": (0.075, 0.055),
         "LowerLeg": (0.054, 0.04), "Foot": (0.042, 0.036), "Toe": (0.034, 0.028), "Shoulder": (0.04, 0.045),
         "Hand": (0.034, 0.03)}


def puppet(h):
    """Rigid-skinned mannequin built on the rest skeleton (authoring space, Z up)."""
    head = h.head
    names = h.names
    children = {i: [k for k, p in enumerate(h.parent) if p == i] for i in range(len(names))}
    parts = {"Puppet_Shell": [], "Puppet_Joint": [], "Puppet_Accent": []}

    def add(mat, mesh, joint):
        parts[mat].append((mesh, joint))

    def kid(i, prefix):
        for c in children[i]:
            if names[c].startswith(prefix):
                return c
        return children[i][0] if children[i] else None

    for i, n in enumerate(names):
        base = n.split(".")[0]
        if base == "Hips":
            sp = head[kid(i, "Spine")]
            add("Puppet_Shell", ellipsoid((head[i] + sp) / 2 - np.array([0, 0, 0.03]), np.array([0.15, 0.1, 0.1])), i)
            continue
        if base == "Head":
            c = head[i] + np.array([0, -0.01, 0.1])
            add("Puppet_Shell", ellipsoid(c, np.array([0.085, 0.1, 0.12])), i)
            add("Puppet_Accent", ellipsoid(c + np.array([0, -0.07, 0.015]), np.array([0.07, 0.045, 0.035])), i)
            continue
        if base in RADII:
            c = kid(i, "")
            if base == "Chest":
                c = kid(i, "Neck")
            end = head[c] if c is not None else head[i] + (head[i] - head[h.parent[i]]) * 0.6
            if base == "Toe":
                end = head[i] + np.array([0, -0.06, -0.005])
            if base == "Hand":
                mid = kid(i, "Middle")
                end = head[mid] if mid is not None else end
                d = end - head[i]
                add("Puppet_Shell", ellipsoid(head[i] + d * 0.55, np.array([0.045, 0.02, np.linalg.norm(d) * 0.55]),
                                              _basis(d, h, i)), i)
                continue
            r0, r1 = RADII[base]
            if base == "Chest":
                add("Puppet_Shell", ellipsoid(head[i] + (end - head[i]) * 0.45, np.array([0.17, 0.11, 0.2])), i)
                continue
            gap = 0.025 if base not in ("Shoulder", "Foot", "Toe") else 0.0
            d = end - head[i]
            L = np.linalg.norm(d)
            a = head[i] + d / L * min(gap, L * 0.2)
            b = end - d / L * min(gap, L * 0.2)
            add("Puppet_Shell", capsule(a, b, r0, r1), i)
            if base in ("UpperArm", "LowerArm", "UpperLeg", "LowerLeg", "Neck", "Foot"):
                add("Puppet_Joint", ellipsoid(head[i], np.array([r0, r0, r0]) * 0.92, seg=12, rings=6), i)
        elif any(n.startswith(f) for f in ("Thumb", "Index", "Middle", "Ring", "Pinky")):
            c = children[i][0] if children[i] else None
            end = head[c] if c is not None else head[i] + (head[i] - head[h.parent[i]]) * 0.8
            r = 0.011 if not n.startswith("Thumb") else 0.012
            add("Puppet_Shell", capsule(head[i], end, r, r * 0.85, seg=8, rings=2), i)
    return parts


def _basis(d, h, i):
    a = d / np.linalg.norm(d)
    side = np.array([1.0, 0, 0])
    v = np.cross(a, side)
    if np.linalg.norm(v) < 1e-3:
        v = np.array([0, 1.0, 0])
    v /= np.linalg.norm(v)
    u = np.cross(v, a)
    return np.stack([u, v, a], 1)


MATERIALS = {
    "Puppet_Shell": {"name": "Puppet_Shell", "pbrMetallicRoughness": {
        "baseColorFactor": [0.74, 0.76, 0.80, 1.0], "metallicFactor": 0.0, "roughnessFactor": 0.42}},
    "Puppet_Joint": {"name": "Puppet_Joint", "pbrMetallicRoughness": {
        "baseColorFactor": [0.07, 0.075, 0.085, 1.0], "metallicFactor": 0.85, "roughnessFactor": 0.32}},
    "Puppet_Accent": {"name": "Puppet_Accent", "pbrMetallicRoughness": {
        "baseColorFactor": [1.0, 0.42, 0.08, 1.0], "metallicFactor": 0.0, "roughnessFactor": 0.3},
        "emissiveFactor": [1.0, 0.42, 0.08], "extensions": {"KHR_materials_emissive_strength": {"emissiveStrength": 2.0}}},
}


# ---- GLB ---------------------------------------------------------------------------------------

def _copy_skeleton(w, h):
    """Copies Mannequin M's Rig node, joints and sockets (no meshes). Returns joint node indices."""
    src = h.gltf["nodes"]
    keep = {}

    def walk(i, parent):
        n = src[i]
        if "mesh" in n:
            return
        kw = {}
        node = w.node(n["name"], parent=parent, t=n.get("translation"), r=n.get("rotation"), s=n.get("scale"),
                      root=parent is None)
        keep[i] = node
        for c in n.get("children", []):
            walk(c, node)
    root = h.gltf["scenes"][0]["nodes"][0]
    walk(root, None)
    return keep[root], [keep[n] for n in h.joint_nodes]


def _rest_quat(h, j):
    q = h.gltf["nodes"][h.joint_nodes[j]].get("rotation", [0, 0, 0, 1])
    return np.array(q, float)


def bake(h, rig, c):
    rots, trans, _morphs, times = h.sample(M.sampler(c.motion, rig), c.seconds)
    return rots, trans, times


def write_pack(h, rig, mod, out_path=None):
    pack, clips = mod.PACK, mod.clips()
    names = [c.name for c in clips]
    dup = {n for n in names if names.count(n) > 1}
    if dup:
        raise SystemExit(f"{pack['id']}: duplicate clip names {sorted(dup)}")
    w = gltf.Writer()
    w.j["asset"]["generator"] = "Gamut Library animation pipeline (tools/library)"
    rig_node, joint_nodes = _copy_skeleton(w, h)

    # Mannequin: author-space parts -> glTF space, rigid weights.
    mats = {k: w.material(v) for k, v in MATERIALS.items()}
    w.used_ext.add("KHR_materials_emissive_strength")
    prims = []
    tris = 0
    for mname, items in puppet(h).items():
        P, N, T, J = [], [], [], []
        off = 0
        for (pos, nrm, tri), joint in items:
            P.append(pos)
            N.append(nrm)
            T.append(tri + off)
            J.append(np.full(len(pos), joint))
            off += len(pos)
        if not P:
            continue
        P, N, T, J = np.concatenate(P), np.concatenate(N), np.concatenate(T), np.concatenate(J)
        tris += len(T)
        pos, nrm = gltf.to_gl(P), gltf.to_gl(N)
        tan = np.zeros((len(pos), 4))
        ref = np.where(np.abs(nrm[:, 1:2]) < 0.9, np.array([[0, 1.0, 0]]), np.array([[1.0, 0, 0]]))
        t3 = np.cross(ref, nrm)
        t3 /= np.linalg.norm(t3, axis=1, keepdims=True)
        tan[:, :3], tan[:, 3] = t3, 1.0
        uv = np.stack([0.5 + np.arctan2(pos[:, 0], pos[:, 2]) / (2 * math.pi), pos[:, 1] / 1.8], 1)
        joints = np.zeros((len(pos), 4), np.uint8)
        joints[:, 0] = J
        weights = np.zeros((len(pos), 4), np.uint8)
        weights[:, 0] = 255
        prims.append(w.skinned_primitive(pos, nrm, uv, tan, T, joints, weights, mats[mname]))
    skin = w.skin("GamutHumanoid", joint_nodes, _ibms(h), skeleton=joint_nodes[0])
    body = w.node("Puppet", parent=rig_node)
    w.j["nodes"][body]["mesh"] = w.mesh("GAMUT_Puppet", prims)
    w.j["nodes"][body]["skin"] = skin

    hips = h.index("Hips")
    meta = []
    for c in clips:
        rots, trans, times = bake(h, rig, c)
        ch = []
        for jn, vals in rots.items():
            j = h.index(jn)
            rq = _rest_quat(h, j)
            if np.abs(np.abs(vals @ rq) - 1).max() < TOL:
                continue  # never leaves rest
            if np.abs(vals - vals[0]).max() < TOL:
                ch.append((joint_nodes[j], "rotation", times[[0, -1]], vals[[0, 0]]))
            else:
                ch.append((joint_nodes[j], "rotation", times, vals))
        ch.append((joint_nodes[hips], "translation", times, trans))
        w.animation(c.name, ch)
        meta.append({"name": c.name, "seconds": round(c.seconds, 4), "loop": bool(c.loop), "layer": c.layer,
                     "tags": list(c.tags), "description": c.description,
                     "rootMotion": [round(float(x), 4) for x in c.root_motion]})
    extras = {"gamut": {
        "kind": "animationPack", "pipeline": "tools/library", "pipelineVersion": PIPELINE_VERSION,
        "pack": pack["id"], "displayName": pack["name"], "skeleton": "GamutHumanoid", "joints": len(h.names),
        "fps": 30, "licence": "CC0-1.0", "author": "Gamut", "clips": meta,
        "retarget": "Set an Animator's clip_source to this model (bones match by name, ADR-0075).",
        "preview": {"mesh": "Gamut Puppet", "triangles": int(tris)},
    }}
    data = w.tobytes(extras=extras)
    if out_path:
        with open(out_path, "wb") as fh:
            fh.write(data)
    return data, meta, pack, tris


def _ibms(h):
    out = []
    for j in range(len(h.names)):
        W = np.eye(4)
        W[:3, :3] = h.M[j]
        W[:3, 3] = h.T[j]
        out.append(np.linalg.inv(W).T.reshape(-1))
    return out


def catalogue_entry(pack, meta, rel, data, tris, preview):
    return {
        "id": f"gamut_{pack['id']}",
        "name": f"Gamut Animations: {pack['name']}",
        "type": "animation",
        "category": pack.get("category", "Animation"),
        "description": pack["description"],
        "tags": pack["tags"],
        "author": "Gamut",
        "licence": "CC0-1.0",
        "files": [{"path": rel, "bytes": len(data), "md5": hashlib.md5(data).hexdigest(),
                   "sha256": hashlib.sha256(data).hexdigest()}],
        "preview": preview,
        "clips": [m["name"] for m in meta],
        "clipCount": len(meta),
        "seconds": round(sum(m["seconds"] for m in meta), 2),
        "triangles": tris,
    }


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true", help="fail if the committed files differ from a rebuild")
    ap.add_argument("--sheets", help="write stick-figure contact sheets to this directory")
    ap.add_argument("--packs", nargs="*", default=list(PACKS))
    ap.add_argument("--no-previews", action="store_true")
    args = ap.parse_args(argv)
    h = humanoid.Humanoid()
    rig = M.Rig(h)
    os.makedirs(OUT_DIR, exist_ok=True)
    entries = []
    total = 0
    bad = []
    for name in args.packs:
        mod = importlib.import_module(f"packs.{name}")
        rel = f"animations/gamut_{mod.PACK['id']}.glb"
        path = os.path.join(ROOT, "library", rel)
        data, meta, pack, tris = write_pack(h, rig, mod, None)
        if args.check:
            if not os.path.exists(path) or open(path, "rb").read() != data:
                bad.append(rel)
        else:
            with open(path, "wb") as fh:
                fh.write(data)
        preview_rel = f"animations/gamut_{mod.PACK['id']}.png"
        if not args.check and not args.no_previews:
            render_preview(path, os.path.join(ROOT, "library", preview_rel), PREVIEWS[name])
        if args.sheets:
            import contact_sheet as CS
            os.makedirs(args.sheets, exist_ok=True)
            items = [(c.name, c.seconds, M.sampler(c.motion, rig)) for c in mod.clips()]
            for i in range(0, len(items), 10):
                CS.sheet(h, rig, items[i:i + 10], os.path.join(args.sheets, f"{name}_{i // 10:02d}.png"), 8)
        entries.append(catalogue_entry(pack, meta, rel, data, tris, preview_rel))
        total += len(meta)
        print(f"{rel}: {len(meta)} clips, {len(data) / 1e6:.2f} MB")
    if bad:
        print("out of date (run tools/library/build_library.py):", *bad)
        return 1
    print(f"{total} clips in {len(entries)} packs")
    if not args.check and set(args.packs) == set(PACKS):
        cat = _load_catalogue()
        cat["assets"] = [a for a in cat.get("assets", []) if a.get("type") != "animation"] + entries
        _save_catalogue(cat)
    return 0


PREVIEWS = {
    "interaction": ["Door_Push_Open_R@0.45", "Lever_Pull_Down@0.5", "Pickup_Floor@0.45", "Carry_Box_Walk@0.3",
                    "Sit_Chair_Idle@0.5"],
    "reactions": ["Hit_Head_Front_Heavy@0.15", "Stagger_Back@0.4", "Knockdown_Back@0.35", "Electrocuted_Loop@0.4",
                  "Getup_Face_Down@0.55"],
    "combat": ["Punch_Cross@0.36", "Kick_Roundhouse@0.46", "Sword_Overhead@0.5", "Bow_Aim_Loop@0.5",
               "Rifle_Aim_Idle@0.3"],
    "locomotion": ["Walk_Casual@0.1", "Run_Forward@0.3", "Jump_Running@0.45", "Walk_Sneak@0.3", "Vault_Low@0.4"],
    "emotes": ["Wave@0.5", "Cheer@0.6", "Dance_Disco_Point@0.2", "Bow@0.5", "Thumbs_Up@0.5"],
}


def render_preview(glb, png, shots):
    """Cycles render of posed Gamut Puppets (tools/library/blender_preview.py); needs Blender."""
    import shutil
    import subprocess
    blender = os.environ.get("BLENDER") or shutil.which("blender")
    if not blender:
        print("  (no Blender: preview not rendered)")
        return
    script = os.path.join(HERE, "blender_preview.py")
    r = subprocess.run([blender, "-b", "--factory-startup", "-P", script, "--", glb, png, *shots],
                       capture_output=True, text=True)
    if r.returncode != 0 or not os.path.exists(png):
        raise SystemExit(f"preview render failed for {glb}:\n{r.stdout[-2000:]}\n{r.stderr[-2000:]}")
    _compress_png(png)


def _compress_png(png):
    from PIL import Image
    im = Image.open(png).convert("RGB")
    im.save(png, optimize=True)


def _load_catalogue():
    if os.path.exists(CATALOGUE):
        with open(CATALOGUE) as fh:
            return json.load(fh)
    return {"format": "gamut-library", "version": 1, "name": "Gamut Library",
            "description": "First-party CC0 assets built by the Gamut asset pipelines (tools/library).",
            "assets": []}


def _save_catalogue(cat):
    cat["assets"].sort(key=lambda a: (a.get("type", ""), a["id"]))
    with open(CATALOGUE, "w") as fh:
        json.dump(cat, fh, indent=1)
        fh.write("\n")


if __name__ == "__main__":
    sys.exit(main())
