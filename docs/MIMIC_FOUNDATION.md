# MIMIC anatomical foundation: inspection record (Phase 1)

> Author's note: An inspection record, written like one: what was checked, what passed and what is
> still wrong. It is not a showcase, and none of the renders are cherry-picked.

Status: inspection evidence delivered on 2026-12-23 (ADR-0641). **Phase 1 is not complete.** The
defect log below lists open foundational defects (individual toes, landmark detail, natural
asymmetry, texel density, pose contacts) that must be fixed or explicitly accepted before Phase 2 (the quality pass described in
[the MIMIC roadmap](MIMIC_ROADMAP.md)) begins.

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
| Sliver triangles (min angle < 5°) | 44 of 53,496 on the mean body (re-measured 2026-12-24 after ADR-0651): 30 at the mouth corners, 10 at the canthi, 2 on the pubic midline, 2 on the toes | warn |
| Quad structure | 90.3 % of triangles pair into quads; 83.8 % of vertices are valence 4 after pairing | pass |
| Winding | outward (signed volume 0.0842 m³) | pass |
| Vertex normals vs surface | 19,453 of 19,453 within 60° (was 19,401: fixed, see ADR-0641) | pass |
| UV seams | normals continuous across seams | pass |
| UVs | 0 outside 0..1, 0 folded, 0 zero-area, 1 overlapping texel at 2048², 92 % of the square used; the left hand's island is mirrored (tangent.w carries handedness) | pass |
| Texel density spread (90th/10th percentile per triangle) | 3.80-4.11 across presets (3.84 mean body); counts the many small triangles of the refined toes, nails and nipples | informational |
| Texel density spread by surface area (ADR-0664) | 2.51-2.58: the head and hands get about 2.5× the body's texels per metre, by design | accepted |
| Texel density per region (area median at 4096²) | mean body: head and neck 5079 px/m, hands 5384, legs 2363, torso 2066, feet 1812, arms 1767; the four body regions within 1.34× of each other, every region's own spread 1.33-1.84 | pass |
| Skin weights | all sum to 1; 0 vertices weighted to the other side's joints (was 54: fixed) | pass |
| Skeleton | left/right mirror error 0.0 mm; 60 of 60 joints inside the skin; `anatomy::validate` clean | pass |
| Left/right asymmetry | mean body and presets 0.02 mm (symmetric by design); with `asymmetry` 1 (Generate) face mirror RMS 0.63-0.99 mm over seeds 1-12 (ADR-0648) | pass (was warn, D4) |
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

## Per-preset inspection (2026-12-23, after ADR-0644)

Run with `mimic_inspect OUT preset=ID size=300` on the 2-core sandbox. All presets have 27,409 skin
render vertices and 52,340 skin triangles, 0 non-manifold or degenerate triangles, 0 rest
self-intersections, all normals within 60°, 0 folded UV triangles, 1 overlapping UV texel at 2048²,
60 of 60 joints inside the skin, and no cross-side weights. Generation times are medians of 15 runs.
Relaxed and contrapposto pairs are re-measured after ADR-0649 (arms fitted to the hips) with the
same self-intersection test; the earlier values are in brackets.

| Preset | Height | Slivers | Texel spread | Relaxed pairs | Contrapposto pairs | Squat pairs (volume) | Reach min squash | `generate()` |
|---|---|---|---|---|---|---|---|---|
| mean | 1.734 m | 73 | 3.81 | 138 (was 156) | 137 (was 402) | 860 (-2.6 %) | 0.02× | 31 ms |
| average_male | 1.770 m | 67 | 3.78 | 148 | 134 (was 355) | 867 (-2.7 %) | 0.06× | not measured |
| average_female | 1.640 m | 90 | 3.97 | 142 (was 687) | 137 (was 841) | 872 (-2.5 %) | 0.08× | 35 ms |
| slim_female | 1.670 m | 92 | 3.91 | 107 | 88 (was 359) | 687 (+1.0 %) | 0.11× | not measured |
| heavy_female | 1.630 m | 95 | 4.02 | 143 (was 1,132) | 140 (was 704) | 1,024 (-5.4 %) | 0.06× | 48-49 ms (budget 50) |

Correction: an inspection earlier on 2026-12-23 reported 70 slivers, 182 overlapping UV texels and
2 bad normals on the female presets. That run used a library build that still held a parked sliver
experiment (D10), not the committed code. The table above is from clean builds.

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
| D1 | **Fixed (ADR-0642): toes.** The forefoot was a mitten. It is now refined at load to about 2 mm edges and sculpted into five toes with clefts, a plantar web and rounded tips ([toes.jpg](images/mimic/foundation/toes.jpg)); the clefts are pinched, not cut through; nails are D3 (ADR-0643). ADR-0647 reshapes the toes from the MakeHuman CC0 forefoot, so they read as separate rounded digits ([mh_feet.jpg](images/mimic/foundation/mh_feet.jpg)); toes 4-5 are somewhat crumpled | "toes" close-up, `MIMIC: the feet have five sculpted toes` | MHR's LOD1 forefoot has about 7 mm edges and no toe separation | Deeper clefts if close-ups need them |
| D2 | **Soft anatomical landmarks.** Partly fixed by ADR-0645 (24 features at 1-2 cm scale, faded by soft-tissue depth; [landmarks.jpg](images/mimic/foundation/landmarks.jpg)). ADR-0646 adds the navel and the nipple-areola complexes on refined patches, with Navel, Nipple, Areola and Landmarks sliders ([micro_detail.jpg](images/mimic/foundation/micro_detail.jpg)). ADR-0652 adds the areola pigment; ADR-0654 the linea alba, costal margin, epigastric hollow, ASIS, inguinal groove, gluteal fold and cleft and a masculine pectoral edge ([torso_landmarks.jpg](images/mimic/foundation/torso_landmarks.jpg)). ADR-0658 adds the tendinous intersections ([abdomen.jpg](images/mimic/foundation/abdomen.jpg)). ADR-0661 adds the knuckles; ADR-0662 adds fine relief to the baked normal map (serratus and oblique slips, hand extensor tendons; [fine_relief.jpg](images/mimic/foundation/fine_relief.jpg)) and a flank pad and iliac furrow. Still open: other tendons and veins, motion response. Clavicles, scapulae, spinal furrow, patellae, malleoli, knuckles and tendons barely read | "shoulder", "back", "knee" close-ups | The mean of a scan population averages landmarks away; LOD1 density | Landmark-driven detail deltas tied to joints and body fat, so they fade on heavy bodies |
| D3 | **Fixed (ADR-0643): nails.** Every finger and toe has a nail plate on the skin surface: the fingertips are refined once more, the plate is raised 0.15 mm with a 0.25 mm fold groove, and the skin bake paints the nail bed, lunula, free edge and a glossy roughness ([nails.jpg](images/mimic/foundation/nails.jpg)); toenails are blocky at the foot's texel density (D5) | "fingers" close-up, `MIMIC: fingertips carry glossy nail plates` | Not modelled | A separate nail mesh with free-edge thickness for macro close-ups (with D9) |
| D4 | **Fixed (ADR-0648): mirror symmetry.** Mean and seeds were symmetric to 0.02 mm. `Params::asymmetry` now adds a seeded left-right pattern: per-side face shapes blended at the midline (face mirror RMS 0.63-0.99 mm at strength 1, the adult mean is 0.63 mm), a dominant arm (right in about 9 of 10) and small leg and bust differences ([asymmetry.jpg](images/mimic/foundation/asymmetry.jpg)). `random()` turns it on; presets stay symmetric | asymmetry row | The MHR identity space is symmetric | Leg length stays symmetric (MHR's leg proportions drive both legs together) |
| D5 | **Accepted (ADR-0664): texel density.** The 3.8-4.1 spread was a per-triangle percentile, dominated by the refined patches' many small triangles. By surface area it is 2.5, and that is the face and hands getting about 2.5× the body's density by design; the body regions (torso, arms, legs, feet) are within 1.34× of each other, and each region's own spread is at most 1.84 | texel rows (`mimic_inspect`) | The UV layout gives the face and hands priority; the arms and feet are 25 % below the legs | Rebalance the arm and foot islands up to the legs' density if a 4K map shows the difference; keep the face priority |
| D6 | Pose contacts | deformation table | Linear blend skinning plus correctives; no contact deformer | Contact flattening in the corrective path; an interface request for a runtime corrective deformer |
| D7 | Extreme squash in Reach (0.02×) and Squat (0.09×) | deformation table | Twist-joint and shoulder weights collapse small edges | Weight smoothing around the shoulder and knee; pose correctives tuned on edge squash |
| D8 | **Partly fixed (ADR-0791): render subdivision.** No separate high-resolution sculpt or retopology, but `subdivide()` gives a smooth level 1 or 2 render mesh from the cage (measurements kept, blend shapes mapped) | this page | One scan-derived mesh still carries all sculpted detail | The forefoot subdivision (D1) and landmark detail (D2) can be baked into normal maps for a high/low pair |
| D9 | **Partly fixed (ADR-0790): female external genitalia, opt-in.** The groin stays MHR's smooth surface by default; `genitals.vulva` (adult bodies, 140 cm and taller) refines it to 0.6-10 mm edges and sculpts the mons, labia majora and minora, cleft, vestibule, clitoral hood and glans, perineum and anal verge to published adult dimensions, with pigment and mucosa in the skin bake | "pelvis" close-up, `mimic genitals:` cases | MHR's surface | No pubic hair, no male genitalia, no pose response, no internal anatomy |
| D10 | **Partly fixed (ADR-0651, ADR-0663): slivers.** 67-97 sliver triangles per preset, all at the eye and mouth corners, created at generation by the lid fit and lip seal. Lid edges under 0.8 mm are now spread over the eye surface after the conformance: average male 69 -> 44, average female 92 -> 46, heavy female 97 -> 56, with lid clearance, blink and eye-region shapes unchanged. A relaxation of the lip-corner slivers was tried and rejected (ADR-0663): most of them are fans whose three vertices lie on the seam line, which no surface move can open while the seal holds. Left: 28-30 at the mouth corners and 8-18 caps at the canthi | sliver row, per-preset table, `MIMIC: lid edges are spread` | The lid conformance stacks rows on the same patch of eye surface; the lip seal clamps rows to the seam line | Change the commissure topology (fewer template rows reaching the seam, so the seal has no rows to stack); flips for the canthus caps |
| D11 | **Fixed (ADR-0723): face shapes are symmetric.** The face could differ per side only through the asymmetry pattern (ADR-0648). `Params::face_side` now sets any face shape per side (left `face + face_side`, right `face - face_side`, up to 0.5), saved as `face_side.<name>` ([face_side.jpg](images/mimic/face_side_2026-12-24.jpg)); the eyeball size stays shared and the Creator has no per-side sliders yet | KNOWN_LIMITATIONS | Controls are defined on both sides at once | Per-side controls on top of ADR-0648's per-side face pass |
| D12 | **Partly fixed (ADR-0644): female chest form.** The female presets had shallow, wide, low mounds (the bust point 2.2 cm in front of the sternum), no breast form and no inframammary fold. They now have a teardrop profile: a straight upper pole, a convex lower pole, a fold, and 4.0-4.6 cm of projection on the average, slim and athletic presets (3.1 cm heavy; since ADR-0646 the mound is centred on the nipple), inside the published 4.3 ± 1.1 cm ([female_chest.jpg](images/mimic/foundation/female_chest.jpg)). ADR-0652 removes a ridge that ran from each nipple to the fold (the bust gate) and paints the areolae ([areola.jpg](images/mimic/foundation/areola.jpg)). ADR-0657 adds a Breast ptosis slider ([ptosis.jpg](images/mimic/foundation/ptosis.jpg)). ADR-0724 smooths the refined chest (ADR-0687) off MHR's template facets, which had shaded as ridges across the lower poles ([chest_facets.jpg](images/mimic/chest_facets_2026-12-24.jpg)). Still open: a coarser fold underside and lateral breast, no firmness or posture response, a fixed cleavage gap | `MIMIC: female presets carry a breast projection in the published range`, three-quarter views | MHR's identity space barely moves the bust; the old dome and a 0.2 frame drive | Local chest refinement (as for the toes) so the fold and lower pole are smooth (tried 2026-12-24: one more 1-to-4 pass over 8.5 cm around each nipple, appended after the foot table's positions, added creases on the lower pole instead of removing facets, so the bust's surface-distance gate and normal mask need rework first); firmness and ptosis controls; soft-tissue gravity through ADR-0625 |
| D13 | **Fixed (ADR-0650): lower belly.** Slim and athletic females carried the lower belly 1.3-1.6 cm ahead of the lower ribs (average female 2.3 cm). A new Lower belly control (`Params::belly`) flattens the front midline towards a pubis-to-ribs chord; presets slim -0.7, athletic -0.8, average -0.5 now lead by +0.1, -0.2 and +1.1 cm, navel depth 19.3, 22.7 and 28.1 cm, hips unchanged ([belly.jpg](images/mimic/foundation/belly.jpg)) | `female_chest.jpg` side views, `belly.jpg` | MHR's mean and `frame` recipe carry the population's abdomen; the presets only set frame, fullness and muscle | Flank and posture response (Phase 2) |
| D14 | **Fixed (ADR-0649): arms onto the hips.** Relaxed and contrapposto intersected much more on female presets (average female 687 and 841 pairs, heavy female 1,132 relaxed; mean 156 and 402). `anatomy::pose(body, id)` now opens each hanging arm, by 0-13° on the presets, until the forearm and hand clear the hips and thighs by 4 mm: average female 142 and 137, heavy female 143 and 140, mean 138 and 137 ([pose_fit.jpg](images/mimic/foundation/pose_fit.jpg)). The remaining pairs are at the armpits, elbows and groin (D6) | per-preset table | The relaxed pose was the same arm angle for every body | D6 contact work for the rest |

## Not claimed

- Photorealism. The renders are untextured inspection renders with a neutral grey material.
- Production readiness. The body is Experimental in [KNOWN_LIMITATIONS](KNOWN_LIMITATIONS.md).
- Animation correctness beyond the seven pose presets. Correctives are applied in
  `mimic::skin_corrected` and the exported pose clips, not to arbitrary runtime animation.
