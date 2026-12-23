#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Likeness score between a MIMIC render and a reference photo (ADR-0670).

Detects MediaPipe landmarks on both images, aligns the render's landmarks to the photo's with a 2D
similarity (Umeyama), and reports the weighted RMS distance in percent of the photo's eye spacing,
per region and overall. Lower is closer. A side-by-side sheet with both landmark sets can be
written with --sheet.

    python3 tools/anatomy/fit/likeness.py render.png photo.png --model face_landmarker.task [--sheet out.png]
"""
import argparse
import json
import os
import sys

import numpy as np

REGIONS = {
    "eyes": [249, 263, 362, 373, 374, 380, 381, 382, 384, 385, 386, 387, 388, 390, 398, 466,
             7, 33, 133, 144, 145, 153, 154, 155, 157, 158, 159, 160, 161, 163, 173, 246],
    "brows": [276, 282, 283, 285, 293, 295, 296, 300, 334, 336, 46, 52, 53, 55, 63, 65, 66, 70, 105, 107],
    "nose": [1, 2, 4, 5, 6, 19, 45, 48, 64, 94, 97, 98, 115, 168, 195, 197, 220, 275, 278, 294, 326, 327, 344, 440],
    "lips": [0, 13, 14, 17, 37, 39, 40, 61, 78, 80, 81, 82, 84, 87, 88, 91, 95, 146, 178, 181, 185, 191, 267, 269,
             270, 291, 308, 310, 311, 312, 314, 317, 318, 321, 324, 375, 402, 405, 409, 415],
    "oval": [10, 21, 54, 58, 67, 93, 103, 109, 127, 132, 136, 148, 149, 150, 152, 162, 172, 176, 234, 251, 284, 288,
             297, 323, 332, 338, 356, 361, 365, 377, 378, 379, 389, 397, 400, 454],
}


def detect(det, path):
    import mediapipe as mp
    img = mp.Image.create_from_file(path)
    r = det.detect(img)
    if not r.face_landmarks:
        return None
    return np.array([[p.x * img.width, p.y * img.height] for p in r.face_landmarks[0][:468]])


def umeyama(src, dst):
    ms, md = src.mean(0), dst.mean(0)
    a, b = src - ms, dst - md
    u, s, vt = np.linalg.svd(b.T @ a / len(src))
    d = np.sign(np.linalg.det(u @ vt))
    S = np.diag([1, d])
    R = u @ S @ vt
    scale = np.trace(np.diag(s) @ S) / (a ** 2).sum(1).mean()
    return lambda p: (scale * (R @ (p - ms).T)).T + md


def score(det, render, photo):
    a, b = detect(det, render), detect(det, photo)
    if a is None or b is None:
        return None
    keys = sorted({i for v in REGIONS.values() for i in v})
    T = umeyama(a[keys], b[keys])
    aa = T(a)
    eye = np.linalg.norm(b[263] - b[33])
    out = {k: float(np.sqrt(((aa[v] - b[v]) ** 2).sum(1).mean()) / eye * 100) for k, v in REGIONS.items()}
    out["all"] = float(np.sqrt(((aa[keys] - b[keys]) ** 2).sum(1).mean()) / eye * 100)
    return out, aa, b


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("render")
    ap.add_argument("photo")
    ap.add_argument("--model", required=True)
    ap.add_argument("--sheet")
    a = ap.parse_args()
    from mediapipe.tasks import python as mpt
    from mediapipe.tasks.python import vision
    det = vision.FaceLandmarker.create_from_options(
        vision.FaceLandmarkerOptions(base_options=mpt.BaseOptions(model_asset_path=a.model), num_faces=1))
    r = score(det, a.render, a.photo)
    if r is None:
        print(json.dumps({"error": "no face"}))
        sys.exit(1)
    s, aa, b = r
    print(json.dumps({k: round(v, 2) for k, v in s.items()}))
    if a.sheet:
        from PIL import Image, ImageDraw
        im = Image.open(a.photo).convert("RGB")
        d = ImageDraw.Draw(im)
        for p, q in zip(aa, b):
            d.line([*q, *p], fill=(255, 255, 0))
            d.ellipse([q[0] - 1.5, q[1] - 1.5, q[0] + 1.5, q[1] + 1.5], fill=(0, 255, 0))
            d.ellipse([p[0] - 1.5, p[1] - 1.5, p[0] + 1.5, p[1] + 1.5], fill=(255, 0, 0))
        im.save(a.sheet)


if __name__ == "__main__":
    os.environ.setdefault("GLOG_minloglevel", "2")
    main()
