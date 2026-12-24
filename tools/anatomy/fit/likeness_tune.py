#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Tune a .gbody's face controls towards a reference photo by likeness score (ADR-0683).

Coordinate descent over `face.*` (and optionally other) lines: each control is tried at value +- step,
the design is rendered with mimic_look (`recipe=`), scored against the photo with likeness.py's
MediaPipe landmark metric, and the change is kept when the overall score falls. The step halves after
each pass without an improvement. The best design is written to --out after every improvement, so a
run can be stopped at any time.

    python3 tools/anatomy/fit/likeness_tune.py design.gbody photo.jpg --model face_landmarker.task \\
        --look build/rel/bin/mimic_look --out tuned.gbody [--keys face.nose_width,face.jaw_width] \\
        [--step 0.3] [--passes 3] [--look-args "relic=nova pose=relic dist=1.4 ty=-0.17"]

Only the face is compared, so body lines are left alone unless listed in --keys. The render arguments
must frame the head as the photo does (pose, head turn, distance); the likeness metric removes 2D
position, scale and roll, not yaw.
"""
import argparse
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import likeness  # noqa: E402

# Controls with a -1..1 range (mimic::face_shapes()); others are clamped by the engine.
DEFAULT_RANGE = (-1.0, 1.0)


def parse(text):
    vals = {}
    for line in text.splitlines():
        m = re.match(r"^(face\.[a-z_]+|brow\.[a-z_]+|head_size)\s+(-?[0-9.eE+-]+)\s*$", line)
        if m:
            vals[m.group(1)] = float(m.group(2))
    return vals


def apply(text, vals):
    out = []
    seen = set()
    for line in text.splitlines():
        key = line.split(" ", 1)[0]
        if key in vals:
            out.append(f"{key} {vals[key]:.4g}")
            seen.add(key)
        else:
            out.append(line)
    for k, v in vals.items():
        if k not in seen:
            out.append(f"{k} {v:.4g}")
    return "\n".join(out) + "\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("design")
    ap.add_argument("photo")
    ap.add_argument("--model", required=True)
    ap.add_argument("--look", required=True, help="path to the mimic_look binary")
    ap.add_argument("--out", required=True)
    ap.add_argument("--keys", help="comma-separated lines to tune (default: every face.* line in the design)")
    ap.add_argument("--step", type=float, default=0.3)
    ap.add_argument("--passes", type=int, default=3)
    ap.add_argument("--look-args", default="pose=relic corr=0 light=portrait w=800 h=1000 ss=1 dist=2.0 ty=-0.22 size=512")
    a = ap.parse_args()
    from mediapipe.tasks import python as mpt
    from mediapipe.tasks.python import vision
    det = vision.FaceLandmarker.create_from_options(
        vision.FaceLandmarkerOptions(base_options=mpt.BaseOptions(model_asset_path=a.model), num_faces=1))
    base = open(a.design).read()
    vals = parse(base)
    keys = a.keys.split(",") if a.keys else [k for k in vals if k.startswith("face.")]
    for k in keys:
        vals.setdefault(k, 0.0)
    tmp = tempfile.mkdtemp(prefix="likeness_tune_")

    def evaluate(v):
        g = os.path.join(tmp, "d.gbody")
        with open(g, "w") as f:
            f.write(apply(base, v))
        ppm, png = os.path.join(tmp, "r.ppm"), os.path.join(tmp, "r.png")
        cmd = [a.look, ppm, *shlex.split(a.look_args), f"recipe={g}"]
        if subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode != 0:
            return None
        from PIL import Image
        Image.open(ppm).save(png)
        r = likeness.score(det, png, a.photo)
        return None if r is None else r[0]["all"]

    best = evaluate(vals)
    if best is None:
        sys.exit("no face in the starting render")
    print(json.dumps({"start": round(best, 3)}), flush=True)
    step = a.step
    for p in range(a.passes):
        improved = False
        for k in keys:
            for sgn in (1, -1):
                trial = dict(vals)
                trial[k] = max(DEFAULT_RANGE[0], min(DEFAULT_RANGE[1], vals[k] + sgn * step))
                if trial[k] == vals[k]:
                    continue
                s = evaluate(trial)
                if s is not None and s < best - 0.02:
                    best, vals, improved = s, trial, True
                    with open(a.out, "w") as f:
                        f.write(apply(base, vals))
                    print(json.dumps({"pass": p, "key": k, "value": round(vals[k], 4), "score": round(best, 3)}), flush=True)
                    break
        if not improved:
            step *= 0.5
    with open(a.out, "w") as f:
        f.write(apply(base, vals))
    print(json.dumps({"best": round(best, 3), "values": {k: round(vals[k], 4) for k in keys}}))


if __name__ == "__main__":
    os.environ.setdefault("GLOG_minloglevel", "2")
    main()
