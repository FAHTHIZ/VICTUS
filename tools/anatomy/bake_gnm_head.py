#!/usr/bin/env python3
"""Bake the GNM Head (OpenXR variant) into Gamut's engine-native head model.

GNM (Generative aNthropometric Model, https://github.com/google/GNM) is Google's
parametric 3D head and body model, learned from consented 3D scans. Code and
weights are Apache-2.0 (third_party/gnm/NOTICE). This tool is the only place
that reads GNM data; the engine consumes the baked
`engine/anatomy/data/gnm_head.bin` and never runs GNM code or depends on its
file layout at run time (ADR-1138).

The OpenXR variant is used because its 68 expression shapes are named FACS
action units (the same set as MHR's, so MIMIC's ARKit recipes apply) instead of
the 383 unnamed localized components of the research variant.

Modifications relative to GNM v4.0 `gnm_openxr_head.npz`:
  * vertices split at UV seams (GNM stores UVs per triangle corner);
  * triangles grouped by mesh component (skin, eyes, teeth and gums, tongue);
  * identity shapes quantised to 8 bits per (component, axis) scale;
  * expression shapes stored sparse (vertices moving more than 2 um) as 16-bit deltas;
  * the all-zero pose-corrective regressor and the vertex groups are dropped;
  * joints renamed to Gamut's layout names (Neck, Head, Eye.L, Eye.R).

Usage:
  bake_gnm_head.py --weights gnm_openxr_head.npz [--out engine/anatomy/data/gnm_head.bin]
                   [--reference tests/data/anatomy/gnm_head_reference.bin]
Download the weights from https://huggingface.co/google/gnm-v4 (v4_0/). The file is
checked against a pinned SHA-256. `--reference` needs the `gnm` Python package
(`pip install -e <GNM checkout>`) and writes GNM's own outputs for a few parameter
sets, which gamut_anatomy_tests compare the C++ evaluator against. Output is
byte-for-byte deterministic.
"""
from __future__ import annotations

import argparse
import hashlib
import pathlib
import struct
import sys

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[2]
GNM_VERSION = "4.0"
PINNED_SHA256 = "92b12b276fa9612c529ff58ff68847691ba31ec3551f498f8f7e32a5dc544229"  # v4_0/gnm_openxr_head.npz
FORMAT_MAGIC = b"GGNM"
FORMAT_VERSION = 1
SPARSE_THRESHOLD = 2e-6  # metres: expression deltas below this are dropped
JOINT_NAMES = {"neck": "Neck", "head": "Head", "left_eye": "Eye.L", "right_eye": "Eye.R"}
COMPONENTS = ("skin", "left_eye", "right_eye", "upper_teeth_and_gums", "lower_teeth_and_gums", "tongue")
REFERENCE_MAGIC = b"GGNR"
REFERENCE_STRIDE = 7  # every 7th source vertex is stored in the reference


def sha256(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


class Writer:
    def __init__(self) -> None:
        self.parts: list[bytes] = []

    def u32(self, v: int) -> None:
        self.parts.append(struct.pack("<I", int(v)))

    def i32(self, v: int) -> None:
        self.parts.append(struct.pack("<i", int(v)))

    def f32(self, v: float) -> None:
        self.parts.append(struct.pack("<f", float(v)))

    def name(self, s: str) -> None:
        b = s.encode("ascii")
        assert len(b) < 256
        self.parts.append(struct.pack("<B", len(b)) + b)

    def array(self, a: np.ndarray, dtype: str) -> None:
        self.parts.append(np.ascontiguousarray(a, dtype=np.dtype(dtype).newbyteorder("<")).tobytes())

    def bytes(self) -> bytes:
        return b"".join(self.parts)


def split_seams(triangles: np.ndarray, triangle_uvs: np.ndarray):
    """One render vertex per distinct (source vertex, uv) pair, in first-use order."""
    key_to_render: dict[tuple[int, int, int], int] = {}
    render_src: list[int] = []
    render_uv: list[tuple[float, float]] = []
    out = np.empty_like(triangles, dtype=np.uint32)
    q = np.round(triangle_uvs.astype(np.float64) * (1 << 20)).astype(np.int64)
    for t in range(triangles.shape[0]):
        for c in range(3):
            v = int(triangles[t, c])
            key = (v, int(q[t, c, 0]), int(q[t, c, 1]))
            r = key_to_render.get(key)
            if r is None:
                r = len(render_src)
                key_to_render[key] = r
                render_src.append(v)
                render_uv.append((float(triangle_uvs[t, c, 0]), float(triangle_uvs[t, c, 1])))
            out[t, c] = r
    return out, np.asarray(render_src, np.uint32), np.asarray(render_uv, np.float32)


def bake(weights: pathlib.Path) -> tuple[bytes, dict]:
    d = np.load(weights)
    assert str(d["version"]) == GNM_VERSION and str(d["variant"]) == "openxr_head", "unexpected GNM file"
    assert float(np.abs(d["pose_correctives_regressor"]).max()) == 0.0, "pose correctives are not baked"
    tv = d["template_vertex_positions"].astype(np.float32)
    nsrc = tv.shape[0]
    tris = d["triangles"].astype(np.int64)
    tuv = d["triangle_uvs"].astype(np.float32)

    # Component of each triangle: the component every corner belongs to.
    groups = list(d["vertex_group_names"])
    comp_of_vertex = np.full(nsrc, -1, np.int64)
    for ci, name in enumerate(COMPONENTS):
        mask = d["vertex_groups"][groups.index(name)] > 0.5
        assert np.all(comp_of_vertex[mask] == -1), "overlapping components"
        comp_of_vertex[mask] = ci
    assert np.all(comp_of_vertex >= 0), "vertex outside every component"
    tri_comp = comp_of_vertex[tris[:, 0]]
    assert np.all(comp_of_vertex[tris] == tri_comp[:, None]), "triangle spans components"
    order = np.argsort(tri_comp, kind="stable")
    tris, tuv, tri_comp = tris[order], tuv[order], tri_comp[order]
    # glTF/Gamut: v = 0 at the top of the image; GNM UVs have v = 0 at the bottom.
    tuv = tuv.copy()
    tuv[..., 1] = 1.0 - tuv[..., 1]
    render_tris, render_src, render_uv = split_seams(tris, tuv)

    # Winding: Gamut wants counter-clockwise from outside. Check on the skin at the face front.
    skin = tri_comp == 0
    a, b, c = tv[tris[skin, 0]], tv[tris[skin, 1]], tv[tris[skin, 2]]
    n = np.cross(b - a, c - a)
    centre = tv[comp_of_vertex == 0].mean(0)
    outward = float(np.sum(np.einsum("ij,ij->i", n, (a + b + c) / 3 - centre)))
    flipped = outward < 0
    if flipped:
        render_tris = render_tris[:, [0, 2, 1]]

    w = Writer()
    w.parts.append(FORMAT_MAGIC)
    nid = d["vertex_identity_basis"].shape[0]
    nex = d["expression_basis"].shape[0]
    nj = d["template_joint_positions"].shape[0]
    for v in (FORMAT_VERSION, nsrc, render_src.size, render_tris.shape[0], nid, nex, nj, len(COMPONENTS)):
        w.u32(v)
    w.array(tv, "f4")
    w.array(render_src, "u4")
    w.array(render_uv, "f4")
    w.array(render_tris, "u4")
    for ci, name in enumerate(COMPONENTS):
        idx = np.nonzero(tri_comp == ci)[0]
        w.name(name)
        w.u32(int(idx[0]))
        w.u32(int(idx.size))
    for j in range(nj):
        w.name(JOINT_NAMES[str(d["joint_names"][j])])
        w.i32(int(d["joint_parent_indices"][j]))
    w.array(d["template_joint_positions"], "f4")
    w.array(d["joint_identity_basis"], "f4")  # [nid][nj][3]
    sw = d["skinning_weights"].astype(np.float32)  # [nj][nsrc]
    w.array(sw.T, "f4")  # [nsrc][nj]

    # Identity: dense int8 with one scale per (component, axis).
    basis = d["vertex_identity_basis"].astype(np.float64)
    worst = 0.0
    for i in range(nid):
        w.name(str(d["identity_names"][i]))
        scale = np.maximum(np.abs(basis[i]).max(axis=0), 1e-12) / 127.0
        q = np.clip(np.round(basis[i] / scale), -127, 127).astype(np.int8)
        worst = max(worst, float(np.abs(q * scale - basis[i]).max()))
        w.array(scale, "f4")
        w.array(q, "i1")

    # Expressions: sparse int16 with one scale per shape.
    ebasis = d["expression_basis"].astype(np.float64)
    kept = 0
    for e in range(nex):
        w.name(str(d["expression_names"][e]))
        idx = np.nonzero(np.linalg.norm(ebasis[e], axis=1) > SPARSE_THRESHOLD)[0].astype(np.uint32)
        delta = ebasis[e][idx]
        scale = max(float(np.abs(delta).max()) if idx.size else 0.0, 1e-12) / 32767.0
        w.f32(scale)
        w.u32(idx.size)
        w.array(idx, "u4")
        w.array(np.clip(np.round(delta / scale), -32767, 32767).astype(np.int16), "i2")
        kept += idx.size
    stats = {
        "source_vertices": nsrc,
        "render_vertices": int(render_src.size),
        "triangles": int(render_tris.shape[0]),
        "identity": nid,
        "expressions": nex,
        "identity_quantisation_max_m": worst,
        "expression_entries": kept,
        "winding_flipped": flipped,
    }
    return w.bytes(), stats


def reference(weights: pathlib.Path) -> bytes:
    from gnm.shape import gnm_numpy  # noqa: PLC0415  (optional dependency)

    model = gnm_numpy.GNM.from_custom_file(str(weights))
    rng = np.random.default_rng(1138)
    cases = []
    nid, nex, nj = model.identity_dim, model.expression_dim, model.num_joints
    cases.append((np.zeros(nid), np.zeros(nex), np.zeros((nj, 3)), np.zeros(3)))
    cases.append((rng.normal(0, 1, nid), np.zeros(nex), np.zeros((nj, 3)), np.zeros(3)))
    cases.append((rng.normal(0, 1.5, nid), rng.uniform(0, 1, nex), np.zeros((nj, 3)), np.zeros(3)))
    rot = rng.normal(0, 0.25, (nj, 3))
    cases.append((rng.normal(0, 1, nid), rng.uniform(0, 0.6, nex), rot, np.array([0.01, -0.02, 0.03])))
    w = Writer()
    w.parts.append(REFERENCE_MAGIC)
    w.u32(len(cases))
    w.u32(nid)
    w.u32(nex)
    w.u32(nj)
    w.u32(REFERENCE_STRIDE)
    for identity, expression, rotations, translation in cases:
        verts = np.asarray(model(identity=identity.astype(np.float32), expression=expression.astype(np.float32),
                                 rotations=rotations.astype(np.float32), translation=translation.astype(np.float32)))
        w.array(identity, "f4")
        w.array(expression, "f4")
        w.array(rotations, "f4")
        w.array(translation, "f4")
        w.array(verts[::REFERENCE_STRIDE], "f4")
    return w.bytes()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--weights", type=pathlib.Path, required=True, help="gnm_openxr_head.npz (GNM v4.0)")
    ap.add_argument("--out", type=pathlib.Path, default=ROOT / "engine/anatomy/data/gnm_head.bin")
    ap.add_argument("--reference", type=pathlib.Path, help="also write GNM's own outputs for the C++ tests")
    ap.add_argument("--no-verify", action="store_true", help="skip the pinned SHA-256 check")
    args = ap.parse_args()
    if not args.no_verify:
        got = sha256(args.weights)
        if got != PINNED_SHA256:
            print(f"error: {args.weights} has SHA-256 {got}, expected {PINNED_SHA256}", file=sys.stderr)
            return 1
    data, stats = bake(args.weights)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(data)
    print(f"wrote {args.out} ({len(data):,} bytes)")
    for k, v in stats.items():
        print(f"  {k}: {v}")
    if args.reference:
        ref = reference(args.weights)
        args.reference.parent.mkdir(parents=True, exist_ok=True)
        args.reference.write_bytes(ref)
        print(f"wrote {args.reference} ({len(ref):,} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
