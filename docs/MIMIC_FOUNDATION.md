# MIMIC anatomical foundation: inspection record (Phase 1)

Status: inspection evidence delivered on 2026-12-23 (ADR-0641). **Phase 1 is not complete.** The
defect log below lists open foundational defects (individual toes, landmark detail, natural
asymmetry, texel density, pose contacts) that must be fixed or explicitly accepted before Phase 2
([MIMIC_PHASE2_QUALITY_AND_RESEARCH.md](MIMIC_PHASE2_QUALITY_AND_RESEARCH.md)) begins.

This page answers the "high-fidelity human anatomical foundation" assignment: what the MIMIC
reference body is, how it was inspected, what passed, what failed, and what is still missing.
Everything here is reproducible from the repository; nothing is a hand-picked render.

## The reference asset

The reference is `mimic::generate(mimic::Params{})`: the mean identity of the scan-derived MHR
v1.2.2 body (Apache-2.0, see [MIMIC](MIMIC.md)), with Gamut's sculpted surface, procedural eyes,
mouth interior, lashes, tear line and brows. No hair, clothing or accessories are present (they are
separate, optional layers). Other bodies come from the same topology through identity coefficients,
proportions, girths, per-side girths, face shapes and seeds, so every body keeps vertex
correspondence with the reference.

| Property | Value |
|---|---|
| Height, units, axes | 1.734 m; metres; +Y up, faces +Z, character's left at +X; feet at y = 0 |
| Skin | 19,453 render vertices (split at UV seams), 36,756 triangles, 11 UV islands |
| Whole asset | 43,800 vertices, 68,096 triangles, 19 parts (skin, eye socket, sclera, iris, pupil, cornea, mouth bag, teeth, gums, tongue, lashes, tear line, caruncle, three occlusion shells, brows) |
| Skeleton | 60 joints (Gamut starter layout: spine, limbs with twist joints, 15 finger joints per hand, toes, jaw, eyes) |
| Skinning | 4 influences per vertex, normalised; 962 vertices use all four |
| Generation | about 41 ms per body with eyes and mouth (2-core sandbox, release build) |
| Export | glTF 2.0 binary, about 15 MB, skinned, 58 morph targets (52 ARKit plus 6 pose correctives), 19 materials (one per part), 7 pose clips |

## How to reproduce

```
cmake --build build/rel --target gamut_anatomy
g++ -std=c++23 -O2 -pthread -Iengine/anatomy/include -Iengine/core/include \
    tools/anatomy/review/mimic_inspect.cpp build/rel/engine/anatomy/libgamut_anatomy.a \
    build/rel/engine/core/*.a -o /tmp/mimic_inspect
mkdir -p /tmp/ins && /tmp/mimic_inspect /tmp/ins [preset=ID|seed=N] [ss=2] [size=900]
python3 tools/anatomy/review/check_glb.py /tmp/ins
```

`mimic_inspect` writes `report.md`, `report.json`, `mimic_reference.glb` and PPM renders (one
fixed camera rig and three-point light for every view; close-ups are framed automatically on the
skin dominated by each joint group). `check_glb.py` re-imports the GLB from scratch with numpy and
compares it with the source, then runs the Khronos glTF validator. The regression test
"rest bodies do not pass through themselves or weight the other side (ADR-0641)" checks the mean,
two seeds and the heavy preset in `gamut_anatomy_tests`.

## Deliverables

| # | Deliverable | Where |
|---|---|---|
| 1-4 | Front, back, side and three-quarter views | ![Views](images/mimic/foundation/views.jpg) |
| 5 | Close-up anatomical inspection (face, hands, fingers, feet, toes, sole, shoulder, armpit, elbow, knee, torso, back, pelvis, buttocks) | ![Close-ups](images/mimic/foundation/closeups.jpg) |
| 6 | Wireframe and topology (quad diagonals hidden) | ![Wireframe](images/mimic/foundation/wireframe.jpg) ![Close wireframe](images/mimic/foundation/closewire.jpg) |
| 7-8 | UV layout, anatomical region masks, skeleton | ![UV, regions, skeleton](images/mimic/foundation/uv_regions_skeleton.jpg) |
| 9 | Deformation: A-pose, T-pose, relaxed, contrapposto, stride, squat, reach (pose correctives on; grey ghost = rest) | ![Deformation](images/mimic/foundation/deformation.jpg) |
| 10 | Exported asset | `mimic_reference.glb` from `mimic_inspect`, or `gamut body --model mimic`; not committed (15 MB) |

## Inspection results (mean body)

| Check | Result | Verdict |
|---|---|---|
| Units, orientation, bounds | 1.734 m, +Y up, +Z forward, left at +X | pass |
| Skin holes | 120 boundary edges: the eye and mouth openings, closed by the socket and mouth cavity parts | expected |
| Non-manifold edges, degenerate triangles | 0, 0 | pass |
| Sliver triangles (min angle < 5°) | 73 of 36,756 (mean minimum angle 36.4°) | warn |
| Quad structure | 90.3 % of triangles pair into quads; 83.8 % of vertices are valence 4 after pairing | pass |
| Winding | outward (signed volume 0.0842 m³) | pass |
| Vertex normals vs surface | 19,453 of 19,453 within 60° (was 19,401: fixed, see ADR-0641) | pass |
| UV seams | normals continuous across seams | pass |
| UVs | 0 outside 0..1, 0 folded, 0 zero-area, 1 overlapping texel at 2048², 92 % of the square used; the left hand's island is mirrored (tangent.w carries handedness) | pass |
| Texel density spread (90th/10th percentile) | 3.94 | **FAIL** |
| Skin weights | all sum to 1; 0 vertices weighted to the other side's joints (was 54: fixed) | pass |
| Skeleton | left/right mirror error 0.0 mm; 60 of 60 joints inside the skin; `anatomy::validate` clean | pass |
| Left/right asymmetry | mean 0.02 mm: mirror-symmetric (seed 7: 0.01 mm) | warn (defect D4) |
| Rest self-intersections | 0 triangle pairs (was 108 at the lips plus armpit and groin pairs on random bodies: fixed) | pass |
| Export re-import | counts, bounds, joint names, order, hierarchy, rest positions (0.001 mm), weights, joint indices, normals, UVs match | pass |
| Khronos glTF validator 2.0.0-dev.3.10 | 0 errors, 0 warnings (was 22 warnings: fixed), 28 infos | pass |

### Deformation (pose presets with correctives)

| Pose | Volume | Max stretch | Max squash | Self-intersecting pairs | Verdict |
|---|---|---|---|---|---|
| A-pose | +0.0 % | 1.00× | 1.00× | 0 | pass |
| T-pose | +0.1 % | 2.65× | 0.73× | 0 | warn |
| Relaxed | -1.0 % | 1.65× | 0.33× | 156 (upper arm against chest) | warn |
| Contrapposto | -1.1 % | 1.70× | 0.29× | 402 (hand on hip, arm against chest) | FAIL |
| Stride | -1.7 % | 2.34× | 0.12× | 173 | warn |
| Squat | -2.6 % | 4.16× | 0.09× | 860 (calf against thigh, buttocks) | FAIL |
| Reach | -1.1 % | 4.95× | 0.02× | 96 (armpit) | warn |

Many of the posed pairs are real contact (an arm resting on the chest, a calf pressed on a thigh)
that a skinned surface cannot resolve without a contact deformer; they are still counted as
failures because the surfaces pass through each other instead of flattening.

## Fixed in this pass (ADR-0641)

1. **Cross-side weights.** Scan-derived weights let a few limb joints reach past the midline (5-11 %
   `Shoulder.R` on the left of the neck base, `UpperLeg.R` in the gluteal cleft). Contralateral limb
   weight now fades into the nearest midline ancestor between 1.5 and 3.5 cm off the midline: 54 → 0
   vertices.
2. **Lip interpenetration.** The teeth conform pushed the lip margins through each other (108
   intersecting pairs). `seal_lips` labels upper and lower lip by geodesic distance from the margins,
   clamps them to the seam, then untangles by local smoothing: 0 pairs.
3. **Body contacts at rest.** Random and heavy bodies had armpit and groin intersections. A
   body-wide pass (dense-grid broad phase, exact triangle tests) pushes facing pairs apart by half the
   penetration plus 0.1 mm and smooths crumples. It runs in `generate()` only.
4. **Stale normals at the lid and lip margins.** The base normals counted the hidden eye and mouth
   cover triangles, and the lip seal moved vertices without updating their normals, so 52 margin
   vertices shaded inside out. The eye fit and mouth pass now refresh normals from the skin alone.
5. **glTF validator warnings.** Weights that quantise to zero kept their joint index, and the skinned
   mesh node sat under the character root; both fixed in the GLB writer.
6. **Inspector correctness.** The UV check counted the mirrored left-hand island as 4,986 "flipped"
   triangles; it now counts folds within an island. The normal check now uses skin faces only.
7. **Solver speed.** The measurement solve's calibration now builds skin-only bodies: the heavy
   preset solve went from 1.5 s to 0.53 s.

## Defect log (open)

| ID | Defect | Evidence | Cause | Next step |
|---|---|---|---|---|
| D1 | **Fixed (ADR-0642): toes.** The forefoot was a mitten. It is now refined at load to about 2 mm edges and sculpted into five toes with clefts, a plantar web and rounded tips ([toes.jpg](images/mimic/foundation/toes.jpg)); the clefts are pinched, not cut through; nails are D3 (ADR-0643) | "toes" close-up, `MIMIC: the feet have five sculpted toes` | MHR's LOD1 forefoot has about 7 mm edges and no toe separation | Deeper clefts if close-ups need them |
| D2 | **Soft anatomical landmarks.** Clavicles, scapulae, spinal furrow, patellae, malleoli, knuckles and tendons barely read | "shoulder", "back", "knee" close-ups | The mean of a scan population averages landmarks away; LOD1 density | Landmark-driven detail deltas tied to joints and body fat, so they fade on heavy bodies |
| D3 | **Fixed (ADR-0643): nails.** Every finger and toe has a nail plate on the skin surface: the fingertips are refined once more, the plate is raised 0.15 mm with a 0.25 mm fold groove, and the skin bake paints the nail bed, lunula, free edge and a glossy roughness ([nails.jpg](images/mimic/foundation/nails.jpg)); toenails are blocky at the foot's texel density (D5) | "fingers" close-up, `MIMIC: fingertips carry glossy nail plates` | Not modelled | A separate nail mesh with free-edge thickness for macro close-ups (with D9) |
| D4 | **Mirror symmetry.** Mean and seeds are symmetric to 0.02 mm | asymmetry row | The MHR identity space is symmetric; only `girth_side` breaks it | Seeded low-amplitude asymmetry field (face and limbs), on by default, off for symmetric workflows |
| D5 | Texel density spread 3.94 | texel row, UV layout | The face and hands get more UV area per metre than the torso (by design for detail, but uneven elsewhere) | Measure per region; rebalance islands, keeping the face's priority explicit |
| D6 | Pose contacts | deformation table | Linear blend skinning plus correctives; no contact deformer | Contact flattening in the corrective path; an interface request for a runtime corrective deformer |
| D7 | Extreme squash in Reach (0.02×) and Squat (0.09×) | deformation table | Twist-joint and shoulder weights collapse small edges | Weight smoothing around the shoulder and knee; pose correctives tuned on edge squash |
| D8 | No separate high-resolution sculpt or retopology | this page | One scan-derived mesh serves as both | The forefoot subdivision (D1) and landmark detail (D2) can be baked into normal maps for a high/low pair |
| D9 | The groin is a smooth, non-explicit surface | "pelvis" close-up | MHR's surface | Recorded as a scope decision, not hidden; revisit with the region masks |
| D10 | 73 sliver triangles | sliver row | Scan topology around the eye and mouth openings | Edge flips at load where they do not cross a UV seam |
| D11 | Face shapes are symmetric | KNOWN_LIMITATIONS | Controls are defined on both sides at once | Per-side face controls after D4 |

## Not claimed

- Photorealism. The renders are untextured inspection renders with a neutral grey material.
- Production readiness. The body is Experimental in [KNOWN_LIMITATIONS](KNOWN_LIMITATIONS.md).
- Animation correctness beyond the seven pose presets. Correctives are applied in
  `mimic::skin_corrected` and the exported pose clips, not to arbitrary runtime animation.
