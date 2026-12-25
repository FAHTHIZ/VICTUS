#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compares two rendering-artifact results files (docs/RENDERING_ARTIFACTS.md).

  python3 tools/render/artifact_report.py BASELINE.json CURRENT.json [--out report.md]
                                          [--fail-on-regression] [--tolerance 0.10]
  python3 tools/render/artifact_report.py CURRENT.json            # summary of one run

Both files are what gamut_artifact_gpu_tests writes to test_output/artifacts/artifacts.json
(schema gamut.artifacts.v1). Rows are matched on (scene, variant, preset, scale). Every metric
has a direction: errors, flicker and ghost residue are better lower; PSNR and SSIM higher; ratios
(coverage, detail) best at 1.0. A change counts as a regression only if it is worse by more than
the relative tolerance and an absolute floor, so run-to-run noise does not fail CI.

Results from different devices are never compared silently: the report prints both device
strings and --fail-on-regression refuses to gate across devices (a lavapipe baseline says
nothing about a T4 run).
"""
import argparse
import json
import sys

HIGHER = ("psnr", "ssim")
RATIO = ("ratio",)  # coverage_ratio, detail_ratio_*: best at 1.0
# cut_mae/cut_excess/cut_ghost_max/prev_shot describe the first frames after a camera cut. A
# correct reset makes them *worse* than a leaking one (a history-less frame is aliased, while a
# leak blends in an anti-aliased previous shot that may resemble the new one): `leak_*`, the
# difference to an explicit reset, is the gated metric (docs/RENDERING_ARTIFACTS.md D1).
INFO = ("path.", "mem.", "water_pixels", "planar_reflection", "reference_step",
        "cut_mae", "cut_excess", "cut_ghost_max", "prev_shot")
FLOOR = 0.25  # display units / ratio points below which a change is noise


def kind(metric):
    if metric.startswith(INFO) or metric in INFO:
        return "info"
    if metric.startswith("perf."):
        return "perf"
    if any(metric.startswith(h) or metric.endswith(h) for h in HIGHER):
        return "higher"
    if any(r in metric for r in RATIO):
        return "ratio"
    return "lower"


def badness(metric, v):
    k = kind(metric)
    if k == "higher":
        return -v
    if k == "ratio":
        return abs(v - 1.0)
    return v


def floor_for(metric):
    k = kind(metric)
    if k == "ratio":
        return 0.02
    if k == "higher":
        return 0.005 if "ssim" in metric else 0.3
    if "ghost_residue" in metric or "ghost_energy" in metric:
        return 0.005
    return FLOOR


def load(path):
    with open(path, encoding="utf-8") as f:
        d = json.load(f)
    if d.get("schema") != "gamut.artifacts.v1":
        sys.exit("%s: not a gamut.artifacts.v1 file" % path)
    rows = {}
    for r in d["records"]:
        rows[(r["scene"], r["variant"], r["preset"], r["scale"])] = r["metrics"]
    return d, rows


def fmt(v):
    return ("%.4f" % v) if abs(v) < 10 else ("%.2f" % v)


def summary(d, rows):
    out = ["# Rendering artifact results", "", "- device: `%s`" % d.get("device"),
           "- revision: `%s`" % d.get("revision"), "- rows: %d" % len(rows), ""]
    out += ["| scene | variant | preset | scale | key metrics |", "|---|---|---|---|---|"]
    for (s, v, p, sc), m in sorted(rows.items()):
        keys = [k for k in sorted(m) if kind(k) not in ("info",)][:8]
        out.append("| %s | %s | %s | %s | %s |" % (s, v, p, sc, ", ".join("%s=%s" % (k, fmt(m[k])) for k in keys)))
    return "\n".join(out) + "\n"


def compare(base, cur, tol):
    (bd, brows), (cd, crows) = base, cur
    same_device = bd.get("device") == cd.get("device")
    lines = ["# Rendering artifact comparison", "",
             "- baseline: `%s` on `%s`" % (bd.get("revision"), bd.get("device")),
             "- current: `%s` on `%s`" % (cd.get("revision"), cd.get("device")), ""]
    if not same_device:
        lines += ["> Different devices: differences mix renderer changes with hardware/driver changes.", ""]
    improved, regressed, perf = [], [], []
    for key in sorted(set(brows) & set(crows)):
        b, c = brows[key], crows[key]
        for metric in sorted(set(b) & set(c)):
            k = kind(metric)
            if k == "info" or b[metric] < 0 or c[metric] < 0:
                continue
            row = (key, metric, b[metric], c[metric])
            if k == "perf":
                perf.append(row)
                continue
            db, dc = badness(metric, b[metric]), badness(metric, c[metric])
            delta = dc - db
            if abs(delta) <= max(floor_for(metric), tol * abs(db)):
                continue
            (regressed if delta > 0 else improved).append(row)

    def table(title, items):
        if not items:
            return ["## %s" % title, "", "None.", ""]
        t = ["## %s" % title, "", "| scene / variant | preset @ scale | metric | before | after |", "|---|---|---|---|---|"]
        for (s, v, p, sc), metric, x, y in items:
            t.append("| %s / %s | %s @ %s | %s | %s | %s |" % (s, v, p, sc, metric, fmt(x), fmt(y)))
        return t + [""]

    lines += table("Regressions", regressed)
    lines += table("Improvements", improved)
    lines += table("Performance (informational)", perf)
    missing = sorted(set(brows) - set(crows))
    added = sorted(set(crows) - set(brows))
    if missing:
        lines += ["## Rows missing from current", ""] + ["- %s" % "/".join(map(str, k)) for k in missing] + [""]
    if added:
        lines += ["## New rows", ""] + ["- %s" % "/".join(map(str, k)) for k in added] + [""]
    return "\n".join(lines), regressed, same_device


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="+")
    ap.add_argument("--out")
    ap.add_argument("--tolerance", type=float, default=0.10)
    ap.add_argument("--fail-on-regression", action="store_true")
    a = ap.parse_args()
    if len(a.files) == 1:
        text, rc = summary(*load(a.files[0])), 0
    else:
        text, regressed, same = compare(load(a.files[0]), load(a.files[1]), a.tolerance)
        rc = 0
        if a.fail_on_regression:
            if not same:
                sys.stderr.write("refusing to gate: baseline and current ran on different devices\n")
                rc = 2
            elif regressed:
                rc = 1
    if a.out:
        with open(a.out, "w", encoding="utf-8") as f:
            f.write(text)
    else:
        sys.stdout.write(text)
    return rc


if __name__ == "__main__":
    sys.exit(main())
