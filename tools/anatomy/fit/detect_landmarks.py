#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Detect MediaPipe face landmarks and ARKit blendshape scores on an image for the MIMIC photo fit
(ADR-0670). Writes the text format tools/anatomy/fit/photo_fit reads:

    size W H
    p X Y          (478 lines, pixels, MediaPipe order)
    expr NAME W    (ARKit blendshape scores, optional)

    python3 tools/anatomy/fit/detect_landmarks.py photo.png photo.landmarks --model face_landmarker.task
"""
import argparse
import os


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("out")
    ap.add_argument("--model", required=True)
    a = ap.parse_args()
    import mediapipe as mp
    from mediapipe.tasks import python as mpt
    from mediapipe.tasks.python import vision
    det = vision.FaceLandmarker.create_from_options(vision.FaceLandmarkerOptions(
        base_options=mpt.BaseOptions(model_asset_path=a.model), num_faces=1, output_face_blendshapes=True))
    img = mp.Image.create_from_file(a.image)
    r = det.detect(img)
    if not r.face_landmarks:
        raise SystemExit("no face found")
    with open(a.out, "w") as f:
        f.write(f"size {img.width} {img.height}\n")
        for p in r.face_landmarks[0]:
            f.write(f"p {p.x * img.width:.3f} {p.y * img.height:.3f}\n")
        for b in r.face_blendshapes[0]:
            if b.category_name != "_neutral":
                f.write(f"expr {b.category_name} {b.score:.4f}\n")
    print(f"{len(r.face_landmarks[0])} landmarks -> {a.out}")


if __name__ == "__main__":
    os.environ.setdefault("GLOG_minloglevel", "2")
    main()
