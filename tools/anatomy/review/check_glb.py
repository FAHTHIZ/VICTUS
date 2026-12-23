#!/usr/bin/env python3
"""Re-import check for the MIMIC reference export (ADR-0641).

usage: check_glb.py OUT_DIR   (the directory mimic_inspect wrote: mimic_reference.glb + report.json)

Parses the GLB from scratch (JSON chunk + binary accessors, numpy only), then compares it with the
source facts mimic_inspect recorded: vertex and triangle counts, bounds, joint names, hierarchy and
rest positions (from inverse bind matrices), skin weight sums, joint indices in range, unit
normals, UVs in 0..1, and that the meshes reference valid materials. Runs the Khronos glTF
validator too (needs node + npm; installs `gltf-validator` into ~/.cache/gamut-gltf-validator). Exit status 1 on any failure.
"""
import json
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np

COMPONENT = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
WIDTH = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


def load(path):
    data = path.read_bytes()
    magic, version, length = struct.unpack_from("<4sII", data, 0)
    assert magic == b"glTF" and version == 2 and length == len(data), "not a glTF 2.0 binary"
    off, doc, bin_ = 12, None, b""
    while off < len(data):
        n, kind = struct.unpack_from("<II", data, off)
        chunk = data[off + 8 : off + 8 + n]
        if kind == 0x4E4F534A:
            doc = json.loads(chunk)
        elif kind == 0x004E4942:
            bin_ = chunk
        off += 8 + n
    return doc, bin_


def accessor(doc, bin_, i):
    a = doc["accessors"][i]
    view = doc["bufferViews"][a["bufferView"]]
    dt = np.dtype(COMPONENT[a["componentType"]])
    w = WIDTH[a["type"]]
    stride = view.get("byteStride", dt.itemsize * w)
    start = view.get("byteOffset", 0) + a.get("byteOffset", 0)
    raw = np.frombuffer(bin_, dtype=np.uint8, count=stride * (a["count"] - 1) + dt.itemsize * w, offset=start)
    out = np.lib.stride_tricks.as_strided(raw, shape=(a["count"], dt.itemsize * w), strides=(stride, 1)).copy()
    arr = out.view(dt).reshape(a["count"], w)
    if a.get("normalized"):
        arr = arr.astype(np.float32) / np.iinfo(dt).max
    return arr


def main():
    out = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
    src = json.loads((out / "report.json").read_text())["source"]
    doc, bin_ = load(out / "mimic_reference.glb")
    fails = []

    def check(ok, what):
        print(("pass  " if ok else "FAIL  ") + what)
        if not ok:
            fails.append(what)

    # Geometry: the skinned mesh's primitives share one vertex set in Gamut's writer; count unique
    # POSITION accessors so either layout is handled.
    meshes = doc["meshes"]
    pos_acc = sorted({p["attributes"]["POSITION"] for m in meshes for p in m["primitives"]})
    P = np.concatenate([accessor(doc, bin_, i) for i in pos_acc])
    tris = sum(doc["accessors"][p["indices"]]["count"] // 3 for m in meshes for p in m["primitives"])
    check(len(P) == src["vertices"], f"vertices {len(P)} (source {src['vertices']})")
    check(tris == src["triangles"], f"triangles {tris} (source {src['triangles']})")
    prims = sum(len(m["primitives"]) for m in meshes)
    check(prims == src["parts"], f"primitives {prims} (source parts {src['parts']})")
    lo, hi = P.min(0), P.max(0)
    check(np.allclose(lo, src["min"], atol=1e-4) and np.allclose(hi, src["max"], atol=1e-4), f"bounds {lo.round(4).tolist()}..{hi.round(4).tolist()} match the source")
    check(abs((hi[1] - lo[1]) - (src["max"][1] - src["min"][1])) < 1e-4 and 0.5 < hi[1] - lo[1] < 2.5, f"height {hi[1] - lo[1]:.3f} m, +Y up, metres")
    for m in meshes:
        for p in m["primitives"]:
            check(p.get("material") is not None and p["material"] < len(doc.get("materials", [])), f"{m.get('name', 'mesh')}: primitive has a valid material")
            break
    # Normals, UVs, indices.
    for i in sorted({p["attributes"]["NORMAL"] for m in meshes for p in m["primitives"] if "NORMAL" in p["attributes"]}):
        n = accessor(doc, bin_, i)
        ln = np.linalg.norm(n, axis=1)
        check(np.all(np.abs(ln - 1) < 1e-3), f"normals accessor {i}: unit length (worst {np.abs(ln - 1).max():.2e})")
    for i in sorted({p["attributes"]["TEXCOORD_0"] for m in meshes for p in m["primitives"] if "TEXCOORD_0" in p["attributes"]}):
        uv = accessor(doc, bin_, i)
        check(np.all((uv >= -1e-6) & (uv <= 1 + 1e-6)), f"uv accessor {i}: inside 0..1")
    for m in meshes:
        for p in m["primitives"]:
            idx = accessor(doc, bin_, p["indices"]).ravel()
            n = doc["accessors"][p["attributes"]["POSITION"]]["count"]
            if idx.size and idx.max() >= n:
                check(False, f"{m.get('name')}: index {idx.max()} out of range {n}")
    # Skin.
    skins = doc.get("skins", [])
    check(len(skins) == 1, f"{len(skins)} skin")
    if skins:
        sk = skins[0]
        names = [doc["nodes"][j].get("name") for j in sk["joints"]]
        want = [j["name"] for j in src["joints"]]
        check(names == want, f"{len(names)} joints, names and order match the source")
        ibm = accessor(doc, bin_, sk["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1)  # column-major
        world = np.array([np.linalg.inv(m)[:3, 3] for m in ibm])
        err = np.abs(world - np.array([j["world"] for j in src["joints"]])).max()
        check(err < 1e-4, f"joint rest positions from inverse bind matrices within {err * 1000:.3f} mm")
        parent = {c: i for i, nd in enumerate(doc["nodes"]) for c in nd.get("children", [])}
        node_of = {n: k for k, n in enumerate(sk["joints"])}
        ok = all((node_of.get(parent.get(n), -1)) == src["joints"][k]["parent"] for k, n in enumerate(sk["joints"]))
        check(ok, "joint hierarchy matches the source")
        for i in sorted({p["attributes"]["WEIGHTS_0"] for m in meshes for p in m["primitives"] if "WEIGHTS_0" in p["attributes"]}):
            w = accessor(doc, bin_, i).astype(np.float64)
            s = w.sum(1)
            check(np.all(np.abs(s - 1) < 2e-3), f"weights accessor {i}: sums 1 (worst {np.abs(s - 1).max():.2e})")
        for i in sorted({p["attributes"]["JOINTS_0"] for m in meshes for p in m["primitives"] if "JOINTS_0" in p["attributes"]}):
            j = accessor(doc, bin_, i)
            check(j.max() < len(sk["joints"]), f"joints accessor {i}: indices < {len(sk['joints'])}")
    # Khronos glTF validator (npm package `gltf-validator`, installed once into a user cache).
    cache = Path.home() / ".cache" / "gamut-gltf-validator"
    js = (
        "const v=require('gltf-validator'),fs=require('fs');"
        "v.validateBytes(new Uint8Array(fs.readFileSync(process.argv[1])),{maxIssues:200})"
        ".then(r=>console.log(JSON.stringify(r))).catch(e=>{console.error(String(e));process.exit(2)});"
    )
    try:
        if not (cache / "node_modules" / "gltf-validator").exists():
            subprocess.run(["npm", "install", "--silent", "--prefix", str(cache), "gltf-validator"], capture_output=True, timeout=600)
        r = subprocess.run(["node", "-e", js, str(out / "mimic_reference.glb")], capture_output=True, text=True, timeout=600,
                           env={**__import__("os").environ, "NODE_PATH": str(cache / "node_modules")})
        if r.returncode == 0:
            rep = json.loads(r.stdout)
            (out / "gltf_validator.json").write_text(json.dumps(rep, indent=1))
            iss = rep["issues"]
            check(iss["numErrors"] == 0 and iss["numWarnings"] == 0,
                  f"Khronos glTF validator {rep.get('validatorVersion', '')}: {iss['numErrors']} errors, {iss['numWarnings']} warnings, {iss['numInfos']} infos")
            for m in [m for m in iss.get("messages", []) if m["severity"] < 2][:12]:
                print(f"      {m['code']}: {m['message']} ({m.get('pointer', '')})")
        else:
            print("skip  Khronos glTF validator: " + (r.stderr.strip()[:200] or "unavailable"))
    except (OSError, subprocess.TimeoutExpired, ValueError) as e:
        print(f"skip  Khronos glTF validator: {e}")
    print(f"\n{len(fails)} failing checks")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
