# Gamut MIMIC production roadmap

Status: active (started 2026-12-22). Owner session: **mimic-pipeline** (Perplexity Computer task
`07dc124e-4b00-474c-adbb-ae2b0b777cde`). The owner assigned this session exclusive scope over the MIMIC
digital-human pipeline: anatomy, body generation, facial geometry, eyes, eyelids, teeth, mouth,
expressions, skinning, animation integration, hair grooming, character materials, the Character
Creator, export/import, optimisation and MIMIC tooling. See [Coordination](#coordination).

This document is the plan of record. Every milestone has measurable acceptance criteria. A milestone
is ticked only when its criteria pass on the stated evidence (test name, benchmark, render or hardware
run). Nothing here claims production readiness until the [release gate](#release-gate) passes.

**Phase 2 quality mandate:** after the anatomical foundation is complete and inspected, follow
[`MIMIC_PHASE2_QUALITY_AND_RESEARCH.md`](MIMIC_PHASE2_QUALITY_AND_RESEARCH.md). It defines the
post-modelling work, continuous critical-review loop, external research requirements, UI and
system-wide audit, evidence standards, and completion gates. Do not begin Phase 2 before Phase 1
passes inspection.

## 0. Handoff (read this first when picking the work up)

**Acceptance target.** The owner's baseline image and its gap checklist are in
[MIMIC_BASELINE.md](MIMIC_BASELINE.md). Every session works toward matching it; tick its rows only on
render evidence.

Where things stand: M1 and M2 are done. In M3 the eyes (ADR-0611) and the mouth interior
(ADR-0612, `mimic_mouth.cpp`) the lashes (ADR-0614, `mimic_lashes.cpp`), tear line and caruncle
(ADR-0615, `mimic_adnexa.cpp`) and eye occlusion (ADR-0618) are done, so M3 is complete; M4 has the
full ARKit 52 set (ADR-0617). The [progress log](#progress-log)
is the history, newest last.

- **Code.** `engine/anatomy/src/mimic.cpp` (asset load, `generate`, girths, bust),
  `mimic_solve.cpp` (measurement solve, sliders), `mimic_creator.cpp` (presets, Generate,
  `.gbody`), `measure.cpp` and `measure_internal.hpp` (tape measurements, masked rows for the
  solver). Public API: `engine/anatomy/include/gamut/anatomy/mimic.hpp`. User docs: `docs/MIMIC.md`.
- **Data.** The baked MHR asset comes from `tools/anatomy/bake_mimic.py`. Its provenance and
  licences are in `LICENSES.md`. MHR is Apache-2.0. Humanoit's code is MIT, but its head, eye,
  teeth and lash meshes are Epic MetaHuman data under Unreal terms. **Never copy those meshes.**
- **Build and test.** For a Release build without graphics:
  `cmake --build build/rel --target gamut_anatomy_tests && ./build/rel/bin/gamut_anatomy_tests`
  (38 cases). For the CLI: build `gamut_cli` in a graphics build, then `ctest -R gamut_cli_body`
  (11 tests). For lint: `python3 tools/lint/run_clang_tidy.py -p <build> <files>` and
  `python3 tools/lint/check_docs.py`.
- **Exactness against MHR.**
  `python3 tools/anatomy/verify_mimic_mhr.py --assets <mhr assets> --mhr-src <MHR repo>`, with
  torch installed (worst vertex about 0.19 mm).
- **Visual review.** Follow `tools/anatomy/review/README.md`: dump bodies, render contact sheets
  and compare them with the mean body. Many earlier defects (a knee ledge, an ankle ring, bust
  folds) were caught only by eye, so review every shape change this way.
- **Remote GPU.** `docs/REMOTE_COMPUTE.md` covers the Kaggle setup. The token lives in the
  Perplexity credential vault, never in the repo. Add a row to the ledger in
  `AGENT_MISSION_ACKS.md` before submitting a job.
- **Commits.** Push straight to `main`, as the owner asked. Pull with `--rebase` first, because
  other sessions push often and their pushes cancel CI runs. Touch only MIMIC and anatomy files;
  request shared-engine changes under [Interface requests](#interface-requests).
- **Pitfalls found so far.** A limb tape that crosses vertices shared with the next joint needs
  a plateau window. The solver must hold variables at their bounds (active set). The local girth
  variables are free only when their own tape is pinned. Old review renders drew false slivers
  (painter's sort) and false seam lines (unwelded normals).

## 1. Audit (2026-12-22, commit 3dcb51ab)

What exists and works (verified by building `gamut_anatomy_tests`: 13 cases, 80,156 assertions pass):

| Area | State | Evidence |
|---|---|---|
| `engine/anatomy` (ADR-0600..0606) | Works. Parametric body made from a 13.5k-vertex mannequin template (MakeHuman-fitted proportions) deformed through its skin weights; 43 sliders, 10 presets, 7 pose presets, sculpted face fields, 43 ARKit-named expression shapes, measurements, GLB writer | `tests/anatomy/anatomy_tests.cpp` |
| Starter skeleton contract | Works. 60 joints, the original 21 first, 8 sockets, 41 clips, `project::validate_character` | `docs/CHARACTERS.md`, `gamut_asset_tests` |
| `engine/human` (ADR-0423) | Works as a MakeHuman interchange importer (CC0 targets in `third_party/makehuman`) | `tests/human` |
| `engine/groom` (ADR-0367..0369) | Foundation: guide strands, interpolation, simulation, strand renderer | `tests/groom` |
| Eyes / Expression / lip sync (ADR-0362..0364) | Runtime behaviour works on ARKit channels | `docs/ANIMATION.md` |
| Character Creator (Studio) | Works with live 3D preview | `editor/src/*creator*` |
| Remote compute | Kaggle provider works; Vulkan on Kaggle still being fixed by the coordinator session | `docs/REMOTE_COMPUTE.md` |

The main fidelity gaps relative to Humanoit and MetaHuman:

1. **Base anatomy.** The template is a smooth mannequin shell: no eyeballs, no eyelid aperture, no
   mouth cavity, teeth or tongue; the face is a set of smooth fields. A blink fills the socket and
   `jawOpen` cannot part the lips (documented in `anatomy.hpp`).
2. **Identity space.** The sliders are hand-tuned bone scales and girth bells, not a statistical shape
   space. Faces cannot vary like real people.
3. **Facial rig.** There are no face joints; the expressions are procedural offsets on a closed mouth.
4. **Materials.** One flat PBR material; no skin maps, eye, teeth or tongue shading profiles.
5. **Hair.** The groom system exists but is not bound to generated bodies (brows, lashes, scalp).

## 2. Research findings that drive the design

- **Humanoit** (MIT code, `azakhary/humanoit` at `ab8ca9c`). Its character meshes and face rig are
  Epic MetaHuman data under the Unreal Engine EULA, which users download themselves. Its body uses Meta's
  **Momentum Human Rig** (Apache-2.0). Only Humanoit's original code and the three Soft Porcelain maps
  are MIT. Gamut may port algorithms from its MIT code with attribution; it must not take its
  MetaHuman-derived data.
- **MetaHuman** (Epic). Since UE 5.6 (June 2025) the Unreal Engine EULA lets a licensee use their own
  MetaHuman characters in any engine, including commercially ([Unreal Engine, State of Unreal 2025](https://www.unrealengine.com/news/all-the-big-news-and-announcements-from-the-state-of-unreal-2025)).
  That grant is to the user, not to Gamut: an Apache-2.0 repository cannot bundle or relicense
  MetaHuman meshes, DNA, textures or data derived from them. Gamut therefore (a) matches MetaHuman's
  capabilities (identity blending, FACS rig, LODs, groom, eye and skin shading) with original or
  permissively licensed work, and (b) may offer an optional importer for MetaHuman exports that users
  bring themselves (M8), with the files kept out of Git, builds and installers.
- **Momentum Human Rig (MHR)** (Meta, Apache-2.0, `facebookresearch/MHR` release v1.2.2). An
  anatomically built full-body model: 127 joints, 7 LODs (73,639 to 595 vertices), 45 identity
  components (20 body, 20 head, 5 hands) learned from a consented dataset, 72 artist-sculpted FACS
  expression shapes, non-linear pose correctives, a watertight surface with a mouth cavity and
  sculpted lids, and UVs. Verified locally: LOD1 has 18,439 vertices, 36,874 triangles, one connected
  component, zero boundary or non-manifold edges, at most 4 influences per vertex. Apache-2.0 is
  compatible with Gamut's licence (attribution plus a notice of modifications).
- **MakeHuman** (CC0 assets) remains an import/export path (ADR-0423) and the mannequin source.
- **MetaHuman component and LOD budgets** (studied 2026-12-23; targets for M3-M7, not data to copy).
  LOD0 head 48,004 triangles with 846 facial joints and 737 blend shapes; teeth + gums + tongue
  8,350; saliva 1,004; eyelashes 1,722; caruncle ("cartilage") 576; eye shell 980; tear line
  ("eyeEdge") 386; each eye 1,536 ([MetaHuman living notebook](https://dev.epicgames.com/community/learning/tutorials/B3Yy/metahuman-living-notebook-ue5-6)).
  Eight LODs: head 24,000 / 12,000 / 6,000 / 2,500 / 1,300 / 560 / 270 / 130 vertices; joints
  713 to 26; skin influences 12 at LOD0 down to 4; blend shapes and animated wrinkle maps only on
  LOD0-1 ([LOD specifications](https://dev.epicgames.com/documentation/metahuman/platform-support-and-lod-specifications-for-metahumans?lang=en-US)).
  The rig is data (DNA) evaluated by RigLogic: controls drive joints, blend shapes and animated
  maps, with one joint set across LODs ([DNA and rig operation](https://dev.epicgames.com/documentation/pt-br/metahuman/metahuman-dna-rig-definition-and-rig-operation)).
  Gamut's equivalents: M3 adds saliva, tear line, caruncle, eye shell and lash cards as separate
  parts; M4 adds a control layer (ARKit 52 + MetaHuman Animator-style curves) over the FACS shapes;
  M5 adds wrinkle maps driven by the same controls; M7 follows the eight-LOD vertex budget.
  MIMIC today: 29,528 vertices, 56,748 triangles (LOD1-derived skin of 19,455 vertices).

## 3. Architecture decision (ADR-0610)

Add a second, statistically grounded human model, **MIMIC Human**, beside the existing mannequin
generator. Do not rewrite or remove ADR-0600..0606.

- `tools/anatomy/bake_mimic.py` downloads the pinned, hash-checked MHR release, poses it into the starter
  A-pose with MHR's own skinning, remaps its 127-joint skin onto the 60-joint starter layout, builds a
  joint regressor, quantises the identity and expression shapes and writes one Gamut-format binary
  (`engine/anatomy/data/mimic_lod*.bin`). The runtime never parses MHR files, so MHR's layout is not
  Gamut's internal contract and another source can replace it.
- `gamut/anatomy/mimic.hpp` evaluates that binary into the existing `anatomy::Body`, so `write_glb`,
  `pose`, `skin`, `measure`, `validate`, the CLI and the Character Creator work unchanged.
- Eyes, teeth, gums, tongue, lashes, brows and the tear line are **original Gamut geometry**, generated
  procedurally and fitted per body to its eye joints and mouth landmarks.

## 4. Milestones and acceptance criteria

Legend: `[ ]` open, `[~]` in progress, `[x]` passed (with evidence).

### M1. MIMIC Human base model
- [x] Bake tool reproducible: two runs give byte-identical output; source zips verified by SHA-256.
      Evidence: `tools/anatomy/bake_mimic.py` twice -> `mimic_lod1.bin` 5,723,945 bytes, SHA-256
      `de4aa879ca5b66bb3272206d2a89a94b48f2f245117f0ba897ca67e7718d5d0c`; zip hashes pinned in
      `third_party/mhr/NOTICE` and checked by the bake.
- [x] Runtime loads the embedded model in < 50 ms and generates a body in < 10 ms.
      Evidence: `MIMIC: load` test, 6.5 ms load, 0.72 ms generate (Release, 2-core sandbox); the
      sanitizer build uses the documented 2,500 ms budget (`GAMUT_TEST_SANITIZED`).
- [x] Neutral body matches MHR's reference forward model to < 0.5 mm max error.
      Evidence: `tools/anatomy/verify_mimic_mhr.py` runs MHR's own PyTorch `TorchCharacter`: rest
      skeleton exact (rotation error 7.8e-16), neutral plus 8 identities within ±2.5 σ, worst vertex
      0.000393 mm. The C++ parity fixture (`bake_mimic.py --fixture`) is checked by `mimic_tests.cpp`.
- [x] Output passes `anatomy::validate` (0 errors / 0 warnings in `mimic_tests.cpp`) and
      `project::validate_character`: `gamut character-check` reports `"ok": true`, 60 joints, 8
      sockets, 36,874 triangles, 3 LODs, 48 clips, 52 morph targets (`gamut_cli_body_mimic_check`).
- [x] The starter clips play on it: 48 clips, 1,986 frames, every skinned vertex finite and no vertex
      deviates more than 9.7 cm from its dominant bone's rigid motion (limit 25 cm). Sockets are
      inside the body or within 5 mm of it; `Socket.Root` is the floor origin and `Socket.Back` rests
      on the plane across the shoulder blades (9 mm off the spine groove; limit 25 mm, matching the
      mannequin's 2 cm offset).
- [x] `gamut body --model mimic [--identity body00=1,...] [--proportion ...] [--height cm]` writes a
      GLB that imports with zero geometry, skin and rig warnings (`gamut_cli_body_mimic`, plus
      `_bad_identity` and `_bad_proportion` rejecting out-of-range input). The two material warnings
      (no base colour or normal texture) are shared with the mannequin and move to M5.

### M2. Identity controls
- [x] MHR's 68 skeleton proportions (spine, neck, shoulders, arms, hands, hips, legs, feet, every
      finger segment per side) baked exactly. Evidence: `verify_mimic_mhr.py` section 3, worst vertex
      0.1869 mm and joints exact against MHR torch at the limits and random values with identities;
      C++ fixture and 3 behaviour tests in `mimic_tests.cpp`.
- [x] MetaHuman-style pinned measurements: `mimic::solve` hits pinned cm targets (height exact,
      others within 0.25 cm in the tested cases) while unpinned measurements follow. Evidence:
      "pinned measurements solve like MetaHuman's body params" (4 solves, 2.45 s).
- [x] Interactive solve (< 50 ms per slider drag): drag steps take at most 18 ms and typical solves 8 to 20 ms. Seven far-off pins take 0.18 s, which is documented as a limit.
- [x] Semantic sliders (height, sex, weight, muscle, plus regional body sliders) derived from
      the identity space by measurement regression; each moves its own measurement by its documented
      amount while others change < 15 % of that. Evidence: 28 sliders (33 with Asymmetry); measurement sliders within 6 %
      of target, worst other 14 % (arm length), local girths 0-1 %; "measurement sliders",
      "local girths", "length sliders", "body sliders" cases. Face sliders move to M4.
- [x] Raw component sliders (Body 1-20, Head 1-20, Hands 1-5) exposed: `--identity`/`--proportion`
      in the CLI and `Params` in C++; the Advanced panel in the Character Creator is M8.
- [x] 10+ presets; random-but-plausible "Generate" with seed (identity coefficients within ±2.5 σ).
      Evidence: 14 presets and `mimic::random`, "presets and Generate" case, CLI test
      `gamut_cli_body_mimic_design`.
- [x] Text format (`.gbody`) round-trips every MIMIC parameter; old files still load. Evidence:
      ".gbody round-trip" case, CLI tests `_design`, `_design_load`; mannequin `.gbody` tests unchanged.
- [x] Stronger sex/bust control. Evidence: `Girth::Bust` mounds (+0.5 is about 6 cm of projection,
      sides within 2 mm, arms unchanged), the bust slider and feminine frame drive it; "the bust control
      projects two symmetric mounds" case; visual review with a depth-buffered smooth render.
- [x] Per-side girths. Evidence: `Params::girth_side` and five Asymmetry sliders. Each side
      matches the symmetric body at girth ± girth_side within 1e-6 m (the thigh's groin blend within
      1.5 cm), and the sliders give left − right within 0.15 cm of the request (measured 3.00 cm). Covered
      by the "girth_side makes the left and right limbs differ" case and the `.gbody` round-trip; the
      groin was reviewed visually.

### M3. Eyes, mouth interior, teeth, tongue
- [x] Eyeballs (sclera, iris, pupil, cornea bulge) on the eye joints; lid aperture opened in the skin;
      no penetration at rest, in any expression or at ±30° gaze; central lid margin within 2 mm of the
      eye on the mean body. (The skin is the lid's front surface, and real lid margins are 1 to 2 mm
      thick, so the survey's 1 mm target was revised to 2 mm.) Evidence (ADR-0611): the cases "eyes are open, rigged to
      the eye joints, and the lids clear them" (exact ray casts give clearances of 0.30 to 0.36 mm
      over 43 expressions and 0.28 to 0.31 mm at 30° gaze, on 4 bodies) and "the lid margins rest on
      the eyeball and blinks close the eye" (gap 1.88 mm; the blink overlaps by 1.2 mm); a 6-primitive GLB
      test; 11 CLI CTests; visual review of open, half, closed, wide and squint.
- [x] Upper and lower dentition and gums skinned to Head / Jaw; tongue on Jaw; visible at `jawOpen`,
      never through the lips or cheeks at rest (penetration test). Evidence (ADR-0612): the case
      "the mouth has teeth, gums and a tongue that stay out of the lips and cheeks" (seeds 0 and 19:
      0 of 7,406 dental vertices inside the closed outer surface at rest, jawOpen, jawForward,
      mouthSmileLeft and mouthFunnel, 4 at jawLeft; lower incisors drop 32 mm at jawOpen; upper set
      still); 24 seeds and 14 presets validate; visual review of rest, jawOpen, smile, funnel and a
      sagittal section.
- [x] Lashes attached to the lids, following blinks (ADR-0614): 160 ribbons per eye, roots on the
      lid margins, clear of the eyes open, at 30° gaze and blinking; validate clean.
- [x] Tear line / caruncle geometry (ADR-0615): on the eye, clear of it at every gaze, following
      blink, wide and squint; validate clean.

Design notes from the M3 survey (2026-12-22):
- **The eye openings.** MHR's skin is one closed piece, skinned only to `Head` around the eyes.
  Each eye opening is filled by a flat cover: 31 triangles bridging the upper and lower lid
  margins, a disc with a 33-vertex simple rim and no interior vertices. A triangle flood from
  the front-most triangle at the eye joint, crossing only edges longer than 1 mm with
  |dy| > 0.8|dx|, selects exactly that disc on both sides. The topology is shared by every body,
  so the selection is computed once, on the mean body.
- **Eyeball size.** On the mean body the rim is 13.9 to 17.1 mm from the eye joint, and no skin
  vertex is within 13.9 mm. The opening is about 27 by 8 mm and stays similar across seeds. A
  sclera of about 12 mm radius centred on the eye joint, with a cornea cap (radius about 7.8 mm,
  apex about 13.3 mm in front of the centre), fits behind the lids. It reaches about where the
  old cover was.
- **The plan.**
  1. Remove the cover discs.
  2. Close each rim with a socket: a ring tucked onto the eyeball just behind the lid margin,
     a second ring further back, and a cap, all skinned like the rim and following its
     expression offsets. The mesh stays watertight.
  3. Add the sclera, iris and cornea as separate `Body` parts, skinned fully to `Eye.L`/`Eye.R`.
  4. Add a lid conformance pass that keeps every rest and expression position outside the eye
     surface.
  5. Have `write_glb` write one primitive and material per part.
- **The mouth.** A slice at x = 0 shows closed lips with a small fold and no cavity, so the
  teeth, gums and tongue need a mouth bag behind the lip line, opened the same way. The `Jaw`
  joint exists.

### M4. Facial rig and expressions
- [x] All 72 MHR FACS shapes available; full ARKit 52 set (including eyeLook via eye joints plus
      lid-follow shapes, and tongueOut) mapped from them; documented mapping table (ADR-0617;
      mapping in `kRecipes`, `mimic::arkit_recipe`; eye-look/tongue case in `mimic_tests.cpp`).
- [x] Face rig contract documented (names, ranges, neutral, axes); `Expression`, `Eyes` and lip sync
      drive the MIMIC face in the existing face-channel resolver. Evidence (ADR-0730): docs/MIMIC.md
      "Face rig contract"; `gamut_mimic_face_rig_tests` (5 cases). One change outside MIMIC was
      needed: LipSync matched only `_L`/`_R` sided names, so ten ARKit mouth shapes stayed at 0;
      it now also matches `Left`/`Right`. Open: Eyes does not write `eyeLook*` lid follow; Expression's
      `nasolabialDeepen` and `mouthPlatysma` have no MIMIC shape.
- [x] Regional face shape controls (deferred here from M2): 15 symmetric, landmark-anchored
      sculpts for nose, cheeks, jaw, chin, lips and brow, in the Creator, `.gbody` and CLI
      (ADR-0629; "face shapes sculpt their feature" in `mimic_tests.cpp`). Eye spacing, height,
      depth and tilt since ADR-0631 ("eye-region shapes"), eye size since ADR-0636. Lid fold (ADR-0734), ears (ADR-0733)
      and per-side face controls (ADR-0723) followed.
- [x] Eyebrow groom (ADR-0630): density, thickness, arch and hair length for the strand brows and
      the painted brow under them, in the Creator, `.gbody` and CLI ("brow groom" case).
- [x] Sparse expression evaluation of all 52 ARKit channels < 1 ms per frame on CPU (ADR-0624,
      `ExpressionEvaluator`: 0.87 ms single-thread, 0.51 ms on two workers, within 1.7 µm).
- [x] Captured face tracks (Live Link Face CSV, RGB MoCap TXT) drive the 52 ARKit shapes and export
      as glTF morph-weight animation (ADR-0623, `capture.cpp`, `capture_tests.cpp`).

### M5. Materials
- [x] Skin material profile with procedurally generated base colour (tone, melanin/haemoglobin
      variation, lips, cheeks), normal (pores) and roughness maps in the MHR UV layout.
- [~] Eye (cornea/iris/sclera), teeth, gum, tongue and lash material profiles exported in glTF
      (with KHR extensions where the importer supports them). Done for skin, eyes, teeth, gums,
      tongue and cavity (ADR-0619: clearcoat + diffuse transmission, checked by cgltf); open: lash
      and brow anisotropy, and the importer setting the skin profile (shared-assets request).
- [x] Animated wrinkle maps (ADR-0696): WM1-WM3 normal and CM1-CM3 colour maps, 16 region masks,
      ARKit-driven region weights, `compose_wrinkles`, GLB `extras.gamut_wrinkles`. Open: the
      renderer/importer blend (interface request 8), age-driven static lines, LOD rule.

### M6. Pose correctives
- [x] MHR's sparse pose-corrective network evaluated on CPU (ADR-0621, `mimic_correctives.cpp`,
      about 1 ms per pose); volume loss measurably reduced versus plain LBS: enclosed skin volume
      in the squat preset -11.5 % (LBS) to -2.6 %, T-pose +1.24 % to +0.09 % (test-enforced:
      squat under 4 %, T-pose under half of LBS). Bit-level parity with the float64 bake reference.
- [x] Exported pose-preset clips drive per-preset corrective morph targets (glTF validator clean).
- [ ] Runtime corrective deformer for arbitrary animation (interface request 6, animation session).
- [x] Per-limb cross-section check at 120° elbow/knee flexion (ADR-0731, `mimic_flexion_tests.cpp`):
      sections limited to triangles weighted to one segment and within 12 cm of its axis, on both
      sides of four bodies. LBS collapses the thigh above the knee to 0.60-0.70 of rest; corrected it
      is 1.07-1.12. Corrected sections stay within 0.95-1.35 of rest (the upper arm bulges most,
      1.20-1.28, as MHR's network does).

### M6. Soft-tissue and secondary-motion dynamics (priority: start immediately after the current in-flight MIMIC change)
- [x] Research and document an original, anatomy-aware MIMIC soft-tissue system before choosing the solver. Compare position-based dynamics / XPBD, mass-spring approaches, pose-space correctives, and hybrid methods using primary papers, implementation references, stability, authoring cost, collision behavior, determinism, and measured CPU/GPU cost. Do not copy proprietary engine code or assets.
- [x] Define a reusable, non-sexualized-by-default tissue profile model that can represent muscle, adipose tissue, skin, facial soft tissue, and creature tissue. Profiles must be data-driven and independent of hardcoded body-part names; provide per-region stiffness, damping, mass/inertia, attachment, permitted displacement, and quality tier.
      (ADR-0625: `tissue_profile 1` text, regions by joint names and tissue depth; conservative default.)
- [x] Implement a first CPU-friendly secondary-motion vertical slice for MIMIC: animation-driven inertial response, gravity, damping, bounded deformation, stable reset/teleport handling, and deterministic fixed-step evaluation. It must work with generated identities and the existing skeleton/skin deformation path.
      (ADR-0625 `tissue::Simulator`: inertia, damping, bounds, teleport reset, fixed step, 0.05 ms.
      Gravity: pose-dependent sag from surface frames. Open: a hook in the editor, CLI and clip bake.)
- [x] Add collision constraints against the character's own body and relevant attached geometry, with safeguards against penetration, inversion, runaway oscillation, and visible seams. Define how cloth/hair/attachments can later share collision data without coupling MIMIC to one solver.
      (ADR-0627: named joint-chain colliders sampled from the skinned surface, handle and vertex
      contacts, smoothed contact patch; open: penetration skinning already creates, GPU, sharing
      with cloth/hair in practice.)
- [x] (ADR-0742: `mask` / `enabled` profile keys, `tissue::Mask`, `sphere_mask`, `set_region_enabled` with a fade; the default abdomen now binds on MIMIC) Support authorable region masks and per-character/per-region enablement; provide conservative defaults and explicit opt-in profiles. Do not assume every body region should simulate.
- [ ] Add quality tiers (off / low / medium / high), distance and significance-based throttling, stable LOD behavior, and hard per-character time/memory budgets. Measure on low-end CPU targets before enabling by default.
      (ADR-0625: tiers, significance fade, handle cap, time stats. ADR-0743: projected-size policy with
      hysteresis, opt-in hard time budget; open: low-end CPU numbers, an engine caller for set_view_pixels.)
- [ ] Add tests for rest-pose stability, impulse response, damping, timestep variation, determinism, collision/penetration, identity extremes, asymmetric bodies, animation transitions, teleports, save/load of profiles, and budget enforcement.
      (ADR-0625, ADR-0627: all listed, in `tests/anatomy/tissue_tests.cpp`; open: visual regression.)
- [x] (ADR-0744: `tools/anatomy/review/mimic_tissue.cpp` metrics, heat sheet and curves; reversal and jump in CI as numeric bounds; open: pixel-diff goldens, an engine-renderer capture) Add visual regression scenes and captures showing the same character at rest, during locomotion, abrupt direction changes, jumps/landings, and facial motion under multiple profiles. Report measured frame cost and limitations; do not claim realism from a single static render.
- [ ] Record the architecture in a new ADR and update MIMIC docs, roadmap, known limitations, and the technology registry. Keep this subsystem modular so a future full soft-body solver can replace or augment the first implementation without changing character content formats.

### M7. LODs
- [x] At least three baked LODs; shared skeleton and expression names; LOD switch error documented.
      (ADR-0620: four levels, 34,880 / 19,342 / 7,766 / 3,196 triangles, 1.16 / 2.96 / 7.95 / 19.7 mm,
      shared vertices, skin and 52 targets, `MSFT_lod` with screen coverage; open: importer reads
      `MSFT_lod`, interface request 5; more than four levels. ADR-0745: per-expression error measured
      and gated for LOD 1-3, worst 0.81 / 1.89 / 4.54 mm; the editor bake still rest-only, request 9.)

### M8. Character Creator and export
- [x] Creator: model switch (Mannequin / MIMIC Human), identity sliders, face, eyes, teeth, skin tone,
      expression preview; live preview uses the engine renderer (ADR-0626: look lines in `.gbody`,
      bare body while dragging, dressed with hair and a 256² vertex-colour bake on release). Open:
      the preview uses the editor's lit preview shader, not the skin profile; no captured clips.
- [x] Export GLB with morph targets, eye/teeth/tongue meshes and materials; re-import passes validation.
      (`tests/anatomy/mimic_export_tests.cpp`: every part's material, maps, alpha modes, cornea
      clearcoat, skin transmission, 52 shapes + correctives, 60 joints, pose clips. Importer gaps
      it records: blended layers import alpha-tested, `MSFT_lod` levels import as separate meshes.)
- [x] Captured body motion: BVH (RGB MoCap, Mixamo, SMPL, Unreal names) retargeted onto any body
      and exported as a glTF clip with `gamut body --mocap/--face` (ADR-0623). Open: FBX, IK foot
      cleanup, twist distribution, head rotation from face files, captured clips in the Creator.

### M9. Hair and groom
- [x] Brows (ADR-0616) and lashes (ADR-0614) generated on the MIMIC face as strand geometry.
- [x] Scalp hair cards on the MIMIC scalp (ADR-0622, `mimic_hair.cpp`): per-body hairline mask,
      four styles, distance-field growth, alpha-masked strand atlas, LOD thinning, GLB MASK material.
- [x] Parametric groom (ADR-0638): twelve styles, 20 `HairShape` controls, RGB strand atlas with grey,
      roots and tips; facial hair (six beard styles, eight controls) that follows expressions.
- [ ] Strand rendering of the MIMIC groom; hair ties and accessories; bangs with wispy tips.
- [ ] Brow and lash styles as groom regions; groom-module guide simulation bound to the MIMIC
      scalp; curly and coily styles; helmet LOD.

### M10. GPU validation on Kaggle
- [x] MIMIC regression scene rendered on a Kaggle T4 through `gamut-compute` with hashes and timings;
      CPU fallback reported separately.
      (ADR-0628: `gamut_mimic_gpu_tests`. Job `af8f0e7d` @ 2165227e on a Tesla T4: passed, face
      6.3 ms and body 4.6 ms per 384² frame, hashes in docs/HARDWARE_VALIDATION.md. SwiftShader
      locally: face about 1.7 s per frame. Open: the worker does not return the rendered PNGs; see
      interface request below.)

## Release gate

All of M1-M8 ticked, `gamut_anatomy_tests` and the new MIMIC tests green in Release, the Kaggle render
(M10) archived, `docs/KNOWN_LIMITATIONS.md` and `docs/THIRD_PARTY_AND_LICENSES.md` updated.

## Coordination

- Session **mimic-pipeline** owns `engine/anatomy`, `engine/human`, `engine/groom`, `tools/anatomy`,
  `tools/characters`, MIMIC tests, the Character Creator panel and MIMIC docs from 2026-12-22T14:34Z.
- Session **characters-anatomy** (task `cfa6d102`) previously worked in `engine/anatomy` and the
  Creator, and coordinates Kaggle jobs. Its existing work is preserved. It should keep the Kaggle
  coordinator role and send anatomy or Creator change requests through this section (append below)
  instead of editing these files, so that the two sessions do not overwrite each other.
- 2026-12-23, baseline split (docs/MIMIC_BASELINE.md). Session **mimic-wardrobe** (task `cf2add90`,
  this owner's Creator-first session) owns the groom and facial hair (`mimic_hair.cpp`,
  `mimic_beard.cpp`, `hair_internal.hpp`), face and body controls (`mimic_solve.cpp` sliders,
  face shapes), makeup (claimed: `mimic_makeup.cpp`, ADR-0641..0659) and the Creator MIMIC panel,
  then clothing (ADR-0660..0669, branch `wip/mimic-wardrobe`). Session **mimic-relics** (task
  `9852cec1`) owns accessories, eyewear, photo fit and character relics (ADR-0670..0689). Hair
  style requests from relics go through new `HairShape` controls or style specs; ask here first.
- 2026-12-23, mimic-relics -> mimic-wardrobe: makeup had already landed before the split, as
  ADR-0671 (`mimic::Makeup`, `paint_makeup` in `mimic_skin.cpp`, `.gbody` keys `makeup.*`), and so
  had groom `bang_side` / `tuck` (ADR-0672, which yields to `frame` on the tucked side). Please extend
  these rather than starting a parallel `mimic_makeup.cpp`; moving the code there is fine. Relics
  will not touch `mimic_hair.cpp` again without asking here. Nova's outfit (moto jacket, crop top,
  belted pants, gloves) is built relic-local in `mimic_relics.cpp` as fixed meshes fitted to
  her body only, with no garment API. When the ADR-0660 wardrobe lands, it can replace them.
- 2026-12-23, mimic-relics: the owner asked this session directly for hair, cloth and soft-tissue work for Nova. Hair changes go through new `HairShape` controls with neutral defaults (first: `clump`, ADR-0676), so existing grooms are unchanged. The one global change is the denser strand atlas.
- Changes this session needs in shared systems (renderer, assets importer, editor shell, scripting) are
  listed here as interface requests and are not made silently.

### Interface requests

1. `engine/player/CMakeLists.txt` (shared): two `gamut_add_notice` lines were added after the
   Humanoit line for `third_party/mhr/LICENSE` and `NOTICE`. Apache-2.0 requires shipped games that
   contain MIMIC-derived data to carry them. Additive only; owners may move them.
2. `docs/TECHNOLOGY_REGISTRY.md`: the VAST row cites ADR-0610, but VAST is ADR-0700 (ADR-0610 is
   MIMIC Human). Request to the engine-core session (task `66ef8102`) to correct its row; this
   session did not edit it.
3. `engine/assets/src/importers.cpp` (shared assets): imported MIMIC skin should get the skin
   subsurface profile (`ModelMaterial::subsurface_skin`, ADR-0587), which today only
   `human_model.cpp` sets. Proposed contract: when a glTF material has
   `extras.gamut_skin_profile: true` (and optionally `extras.gamut_skin_radius`), set
   `subsurface_skin = true` / `subsurface_radius`. MIMIC's `write_glb` will write the flag once the
   importer reads it (ADR-0619). Unknown extras are ignored today, so writing it first is harmless,
   but this session has not done so until the owner agrees.
4. `engine/assets` importer: read `KHR_materials_ior` and `KHR_materials_volume` (or a thin
   refraction approximation) so the MIMIC cornea can refract the iris as MetaHuman's eye shader does.
5. `engine/assets` importer: when a node has `extensions.MSFT_lod`, read the listed nodes' meshes as
   that mesh's `MeshData::lods` (index ranges over the same vertices, switch from
   `extras.MSFT_screencoverage`) instead of running `generate_lods`, and skip importing those
   meshes separately. MIMIC's GLB writes this since ADR-0620; today the importer imports them as
   unused meshes and builds its own LODs.
6. `engine/animation` (animation session): a runtime corrective deformer hook so MIMIC pose
   correctives (ADR-0621) apply to any animation, not only the exported pose presets. Proposed
   contract: a per-skinned-mesh callback `void(std::span<const Quat> local_rotations,
   std::span<Vec3> rest_positions_out)` run before skinning (CPU) or a per-frame dense delta buffer
   added in the skinning pass; MIMIC supplies `mimic::pose_correctives` (about 1 ms per pose on
   one core, 19,455 skin vertices). Until then the importer path sees only the per-preset morph
   targets that `Pose_*` clips drive.
7. `engine/compute` engine.test worker (compute session): also return `test_output/*.png` from the
   build directory as job outputs (they are small: two 384² PNGs for `gamut_mimic_gpu_tests`), so
   GPU renders can be inspected and compared with `image.compare`, not only hashed.
8. Renderer and `engine/assets` importer (shared): read the skin material's `extras.gamut_wrinkles`
   (ADR-0696) and blend WM1-WM3 / CM1-CM3 by region weight in the skin shader, with region weights
   from the ARKit morph weights through the listed drivers (`mimic::wrinkle_weights` is the
   reference). Until then the maps show only through `mimic::compose_wrinkles`.
9. `editor/src/studio_character.cpp` (editor): the Creator's LOD bake calls `mimic::build_lods(body)`
   at rest only. Passing the body's expressions (`LodOptions::shapes = expressions(body)`, ADR-0745)
   keeps LOD 1-3 within their error in every expression, for about 0.5 s more per bake.

### Progress log
- 2026-12-23: anatomical foundation inspection (ADR-0641, docs/MIMIC_FOUNDATION.md): inspector and
  GLB re-import check; fixed cross-side weights, lip and body rest intersections, stale lip and lid
  normals and the validator warnings. Phase 1 still open: toes (D1, next), landmarks, asymmetry,
  texel density, pose contacts.
- 2026-12-23: session **mimic-relics** (ADR-0670..0689) builds the Nova relic from a reference
  picture: photo face fit (ADR-0670) in `mimic_fit.hpp` / `mimic_photo_fit.cpp`, then makeup,
  a bob-with-bangs hair style, accessories (`mimic_accessories.cpp`) and the relic itself
  (`mimic_relics.cpp`). It touches `mimic.hpp` look fields additively and does not land the parked
  `wip/mimic-wardrobe` branch.
- 2026-12-23: mimic-relics: makeup (ADR-0671: liner, wing, shadow, lipstick, gloss, blush, mascara
  following the real eyelid rims) and groom `bang_side` / `tuck` (ADR-0672).
- 2026-12-23: mimic-relics: accessories (ADR-0673) and the Nova relic (ADR-0674): field-clipped
  garment shells, procedural leather, display pose, `build_relics.py` and the Relics store category.
- 2026-12-23: mimic-relics: jacket front with notched lapels and a wrapping collar (ADR-0675), groom
  clumping (ADR-0676), and Nova's face fitted to the reference by landmarks (ADR-0677).
- 2026-12-24: mimic-relics: groom `wisp` and Nova hair, pose and jacket refinements (ADR-0678); the `eye_open` face control (ADR-0679); the Nova head turned 14 degrees to match the photo, likeness score 8.4% to 3.1%; the `cleavage` control and Nova's push-up top (ADR-0680); the `head_size` control, Nova's head 15% larger (ADR-0681); per-fibre hair highlights, a centred parting and paler, cooler skin; the `bust_height` control, Nova's bust 2.5 cm higher (ADR-0682); the likeness tuner, Nova's face 4.26% to 3.56% (ADR-0683); a darker scalp tint; hair grown for the display pose (ADR-0684).
- 2026-12-24: mimic-anatomy: the `leading_male` and `leading_female` presets (ADR-0665): an athletic V-shape and a toned hourglass and a designed face from a photo fit tuned on gray clay; `mimic_look clay=1`; `photo_fit gbody=`.
- 2026-12-24: mimic-anatomy: upper-lid crease baked into the skin normal, albedo and cavity maps (ADR-0666).
- 2026-12-24: mimic-anatomy: fuller lip range that everts the upper vermilion, softer painted Cupid's bow (ADR-0667).
- 2026-12-24: mimic-anatomy: pores as an even scatter of small pits at 4096² instead of sparse blotches (ADR-0668).
- 2026-12-24: mimic-anatomy: darker, wetter lid margins and caruncle; the leading man's eyes opened and raised (ADR-0669, ADR-0665).

- 2026-12-22: audit, research and this roadmap.
- 2026-12-22: CI repair in anatomy (unused `M` in `anatomy.cpp`, explicit widening casts, the
  `uint16` transform in `glb.cpp`, sanitizer-aware timing gate). clang-tidy 18.1.8 (the CI version)
  reports 0 diagnostics on all anatomy sources.
- 2026-12-22: M1: MHR bake (`tools/anatomy/bake_mimic.py`), `gamut::anatomy::mimic` runtime with
  identity-driven skeleton regression, independent parity against MHR's PyTorch runtime, 10 MIMIC test
  cases (23 anatomy cases, 293,230 assertions green), licence/notice files,
  ADR-0610 and docs.
- 2026-12-22: M2 part 1: 68 proportions (asset format 2, SHA-256 `202e7dff…`), exact hand scale,
  `mimic::solve` with Broyden updates, `gamut body --model mimic` with `--identity`/`--proportion`,
  limb girths measured on limb triangles only (MIMIC upper arm read 141.9 cm, now 37.7). 28 anatomy
  cases green, 8 CLI body CTests green, clang-tidy 18.1.8 clean on changed sources.
- 2026-12-22: M2 part 2: 28 creator sliders (humanoit body recipes, Jacobian-held measurement
  directions, local limb girths with C1 windows, length sliders), 14 presets, seeded Generate,
  `.gbody` text, CLI `--slider/--seed/--spread/--save-design/--preset`. Asset SHA-256 `471f6dad…`
  (ankle height opened to ±0.1; verifier still 0.1869 mm). 34 anatomy cases (568,349 assertions)
  and 11 CLI body CTests green, clang-tidy 18 clean. Visual review of every slider extreme found a
  knee ledge and ankle ring from the first girth window; fixed before commit.
- 2026-12-22: M2 bust: MHR cannot shape a bust (at most 1.7 cm over ±2σ), so a Gamut bust mound
  with a fold-safe surface-distance gate was added. The bust slider and frame −1 drive it. 35 anatomy
  cases, 11 CLI body CTests and clang-tidy are clean. The review renderer now depth-tests per pixel; the
  old painter's sort drew false slivers at folds.
- 2026-12-22: M2 interactive solve. measure() is 6.7 to 4.5 ms with bit-identical output on 8 bodies
  (per-band projection, a sorted edge list in place of a hash map, triangles bucketed per slice). The
  solve measures only the pinned rows, seeds from the mean Jacobian, adds local limb and neck girths,
  and uses active-set bounds. Typical solves fell from about 0.6 s to 8 to 20 ms. The 7-pin case had
  stalled at its identity limits and now converges. 35 anatomy cases (2 new solve checks), 11 CLI
  body CTests and clang-tidy are clean.
- 2026-12-22: M2 per-side girths. `Params::girth_side`, `girth_side.<name>` in `.gbody`, and
  five Asymmetry sliders (upper arm, forearm, thigh, calf, hand). Each side is exact against the
  symmetric body, and left − right measures 3.00 cm for 3 cm sliders. Added the
  `tools/anatomy/review` dump and renderer, with seam welding, and this handoff section. 36 anatomy
  cases and 11 CLI body CTests are clean.
- 2026-12-22: Finger review. All 30 finger joints (three per finger, both hands) curl the hand
  mesh into a fist cleanly at 80°, on the mean body and on a body with large hands and full
  fingers, with no collapse at the knuckles. The M3 eye survey is recorded under M3.
- 2026-12-22: M3 eyes (ADR-0611). `Body::parts` and multi-primitive `write_glb`. The eye covers are
  removed by a disc-checked flood that tries seeds front-most first; an earlier single-seed rule
  picked an upper-lid triangle on the default body. A socket follows its rim in every expression.
  The procedural eyeball (sclera, iris, pupil, corneal lens) is on `Eye.L`/`Eye.R`, and the lid fit
  and gaze-sweep conformance keep at least 0.28 mm of clearance. Two bugs were found and fixed on
  the way: socket rings folded at the canthi (fixed with even azimuth blending), and a tuck ring
  coincided with its rim on three presets (fixed by keeping it at least 0.25 mm behind). 38
  anatomy cases and 11 CLI body CTests are clean. Review helpers: `mimic_dump` writes `NAME.parts`
  and accepts `@expr=w`, and `render.py` colours the parts.
- 2026-12-23: M3 mouth interior (ADR-0612), by the successor mimic-pipeline session. The mouth cover
  (36 triangles, 38-vertex rim) is found as the triangles jawDrop stretches most. A cavity closes the
  rim; 28 procedural teeth, two scalloped gums and a tongue are added and skinned to Head / Jaw. A
  keep-out band 2.4 mm in front of each arch conforms the lips, cheeks and cavity at rest and in
  every expression; `jaw*` expressions move the lower set rigidly (Horn fit to the jaw skin). First
  pass had 3-20 % of gum vertices in flesh on jaw shapes; the cavity's cheek wall now has four
  conformed vestibule rings. 39 anatomy cases pass (833,026 assertions). Generation 8.5 ms,
  43 expressions 229 ms (was 5.3 / 120 on this run). `render.py` gained `cut_x` (sagittal sections).
- 2026-12-23: M5 part 1 (ADR-0613): `mimic::bake_materials` bakes skin colour, tangent-space pore
  normal and ORM maps (tone bands after Humanoit, flush, lips, under-eye, freckles, painted brows)
  and an iris/sclera map; `write_glb` embeds PNG textures; `gamut body --textures/--look`;
  `mimic_look` textured review renderer. 40 anatomy cases, 833,072 assertions green. Next: teeth,
  gum, tongue and socket maps, then M3 lashes/tear line.
- 2026-12-23: M5 part 2: teeth, gum (+ normal), tongue (+ normal) and cavity maps; the cavity's
  UVs follow rim and depth. Ten textures per baked body. 40 anatomy cases green. Open in M5: lash
  material (needs the lashes, M3) and KHR material extensions in the export.
- 2026-12-23: M3 lashes (ADR-0614): `mimic_lashes.cpp` grows 160 curled ribbons per eye from the
  lid rims, skinned to the rim and regrown in every expression target; `BodyPart::double_sided`
  (glTF `doubleSided`); `validate` skips open double-sided parts. 13 parts, 59,308 triangles. 41
  anatomy cases, 910,649 assertions green. Next: tear line, caruncle, groomed brows.
- 2026-12-23: M3 tear line and caruncle (ADR-0615, `mimic_adnexa.cpp`); lash roots moved onto the
  front of the lid margin; `mimic_look` blends translucent parts. 15 parts, 59,804 triangles. 42
  anatomy cases, 918,864 assertions green. Next: groomed brows (M9), eye-look and tongue shapes (M4).
- 2026-12-23: M9 brows (ADR-0616, `mimic_brows.cpp`): 650 strands per brow, ray-planted on the skin,
  regrown in expressions; bake colours hair parts from `hair_color`; painted brow reduced to an
  under-tone. 16 parts, 67,604 triangles; 43 anatomy cases, 1,197,776 assertions green.
- 2026-12-23: lashes shortened to natural lengths (upper 5-8.8 mm, lower 2.2-4.4 mm) after review.
- 2026-12-23: M4 full ARKit 52 (ADR-0617): eight eye-look shapes (FACS lid-follow plus a rigid
  eyeball turn about the eye pivot) and `tongueOut`; the mannequin lists the names empty. 44 anatomy
  cases green; 52 expressions about 270 ms.
- 2026-12-23: M3 eye occlusion (ADR-0618): three stacked translucent bands per eye from the lid
  margin onto the eye, rebuilt per expression. 19 parts, 68,096 triangles; 44 anatomy cases, 1,244,459 assertions green.
- 2026-12-23: M5 material profiles in the GLB (ADR-0619): clearcoat and diffuse transmission per
  part for MIMIC (11 materials), optional extensions; cgltf parse + validate reads them back.
- 2026-12-23: M7 LODs (ADR-0620, `mimic_lod.cpp`): four baked levels with part rules, local
  Hausdorff-gated quadric simplification, `MSFT_lod` export, `gamut body --lods`, `mimic_look lod=N`.
  Khronos validator 0 errors.
- 2026-12-23: tongue reshaped (rounded 30 mm tip) and `tongueOut` re-pathed over the incisors and
  lower lip; new checks for tip width and incisor clearance at `jawOpen` 0.55.
- 2026-12-23: M6 pose correctives (ADR-0621): MHR's corrective network baked for the starter
  skeleton (5.6 MB, int8, mapping verified against MHR forward kinematics) and evaluated in C++
  (exact parity with the bake reference, ~1 ms/pose); squat volume loss 11.5 % -> 2.6 %; GLB
  pose clips drive `corrective_<pose>` morph targets.
- 2026-12-23: M9 scalp hair (ADR-0622): `mimic::add_hair` with crop, side part, bob and long
  styles (0.23-0.30 s, 13k-36k triangles), measured hairline and ear ellipse, exact skin push-out,
  hair-tinted scalp in the skin map, hair-card LODs, glTF MASK; new test case, validator 0 errors.
- 2026-12-23: MIMIC Capture (ADR-0623, `capture.cpp`): BVH reader, name-mapped world-space
  retargeting (T-pose sources onto the A-pose rest, leg-ratio root, grounding, resampling), Live
  Link Face CSV and RGB MoCap TXT face tracks, `MotionClip` export in `write_glb` (rotations, root,
  morph weights on every LOD), `gamut body --mocap/--face`. Formats studied from RGB MoCap
  (toyxyz, MIT; no code used). Six new cases; validator 0 errors. Also: `Reader::read` skips
  zero-length copies (the ASan report from engine-core-2 on `mimic.cpp:88`).
- 2026-12-23: M6 soft tissue part 1 (ADR-0625, `tissue.cpp`): text tissue profiles and a spring-handle
  simulator after skinning (37 handles, 5,736 vertices, 0.049 ms); still body exactly at rest, stop
  from a walk peaks 11.4 mm and settles, 30/60/144 fps agree, deterministic, slope-limited seams
  (strain 0.16); five new cases. Then gravity sag (lying down: belly hangs 5 mm, settled from the
  first frame). Open: collision, integration, review renders.
- 2026-12-23: M4 sparse evaluation (ADR-0624): `ExpressionEvaluator` with vertex-major int16 deltas,
  SSE2/NEON inner loop and optional job-system split; 52 channels in 0.87 ms (0.51 ms on two
  workers) vs 1.13 ms, within 1.7 µm of `apply_expressions`; new timing and parity case.
- 2026-12-23: M8 Creator MIMIC mode (ADR-0626): `mimic::Look` with `write_look`/`parse_look`,
  `generate(design, look)`, `preview_colors`/`preview_indices`; Creator model switch, identity,
  skin, eye, hair and export cards; save writes `.gbody` + rigged `.glb`. Two new cases
  (`mimic_appearance_tests.cpp`, 28 assertions).
- 2026-12-23: M6 soft tissue collision (ADR-0627): `collider` blocks and `collide` lists, samples
  from the skinned surface, anti-tunnelling plane lookup, smoothed contact patches; thigh contact
  12.87 mm -> 0.0001 mm; walk step 0.25 ms. M8 export round-trip test (301 assertions).
- 2026-12-23: engine-renderer review (ADR-0628): `gamut_mimic_gpu_tests` (face and body, TAA,
  key/fill light, PNG + hash + time). Fixes from its renders: lashes forward, regional skin
  undertones, stubble, lip border, sclera albedo, skin and hair roughness, hair anisotropy.
- 2026-12-23: M4 face shapes (ADR-0629): 15 regional face controls (`Params::face`,
  `mimic::face_shapes()`), Creator Face card, `face.<name>` in `.gbody`, `gamut body --face-shape`,
  `mimic_look face=`/`preset=`. New case "face shapes sculpt their feature" (2,096 assertions:
  peak within 0.75-1.3x of the documented mm, symmetric, no turned triangles, eyes and joints
  fixed). The engine-renderer test now reports per-frame triangles (66,416 face) instead of the
  12-frame total.
- 2026-12-23: eyebrow groom (ADR-0630): `BrowShape` (density, thickness, arch, length),
  `Body::brows`, shared brow arc for strands and painted skin, Creator Brows card, `brow.<name>`,
  `gamut body --brows`. The face shapes option is renamed `--face-shape` (it collided with the
  ADR-0623 `--face` capture option).
- 2026-12-23: Generate varies face shapes and brows (ADR-0630). The new variety exposed the mouth
  cavity showing through a retruded chin; the cavity is now held 2.5 mm under the face, with a
  ray-cast test ("mouth cavity stays behind the chin").
- 2026-12-23: eye-region shapes (ADR-0631): spacing, height, depth, canthal tilt move the eye joints
  with a rigid 17 mm core (lids and socket) that blends out by 30 mm.
- 2026-12-23: random appearance (ADR-0632): `mimic::random_look`, Creator Randomize "Look too",
  `gamut body --random-look`; cornea base colour fixed (grey iris film); `.gbody` seeds parsed as integers.
- 2026-12-23: hair card winding (ADR-0633): GPU hair was black (inward-wound double-sided cards);
  review tool gets a filmic tone map and smooth hair tangents.
- 2026-12-23: lip border and furrows (ADR-0634): lip mask from rim segments, vertical furrows in relief.
- 2026-12-23: baked skin occlusion (ADR-0635): 32-ray short-range AO per skin vertex in the ORM map.
- 2026-12-23: eye size control (ADR-0636): the eye region and eyeball scale together by up to 8 %.
- 2026-12-23: hair parting, shell normals and card tips (ADR-0637): partings are a 2 mm line, short styles no longer read as shingles.
- 2026-12-23: M10: Kaggle job `af8f0e7d` ran `gamut_mimic_gpu_tests` @ 2165227e on a Tesla T4:
  passed, face 6.3 ms / body 4.6 ms per frame (docs/HARDWARE_VALIDATION.md). Interface request 7
  asks the worker to return the PNGs.
- 2026-12-23: parametric groom and facial hair (ADR-0638): twelve hair styles, `HairShape`
  (20 controls), ponytail gather, forward-swept bangs, RGB strand atlas; `add_beard` with six styles,
  rigid per-root-triangle cards bound to expressions, skin under-tone. Baseline image and gap list
  committed as [MIMIC_BASELINE.md](MIMIC_BASELINE.md). 75 anatomy cases green.
- 2026-12-23: face character slider (ADR-0639): head component 20 plus face shapes; jaw 112 -> 97 mm
  feminine. Found by a review sheet of all head components; female presets carry -0.5.
- 2026-12-23: hair mass (ADR-0640): fourth layer for long cuts, clump-width taper, end-normal relax,
  `frame` groom control (bob 0.6). Baseline attempt re-rendered.
- 2026-12-23: Creator Hair card (12 styles, 21 grouped groom controls, reset) and Facial hair card.
  Compiles in the graphics build; not yet reviewed on screen (the Creator opens on the Mannequin tab).
- 2026-12-23: toes (ADR-0642, foundation D1): forefoot refined at load to about 2 mm edges (25,021
  skin vertices), five pinched toes with clefts, plantar web and rounded tips; `generate()` 44 ms.
- 2026-12-23: nails (ADR-0643, foundation D3): fingertips refined once more (27,411 skin vertices),
  nail plates raised with a fold groove on all 20 digits, nail bed, lunula, free edge and gloss in the
  skin bake; sorted-sweep contact grid keeps `generate()` at about 43 ms.
- 2026-12-23: female chest (ADR-0644, foundation D12, partly fixed): a teardrop bust profile with an
  inframammary fold, and the frame drive raised from 0.2 to 0.5. The female presets go from 2.2 to
  4.1-4.4 cm in front of the sternum. Masculine bodies are byte-identical. A per-preset inspection table
  and new defects D13 (female belly), D14 (female pose contacts) are recorded, and a stale-build
  baseline is corrected.
- 2026-12-23: body landmarks (ADR-0645, foundation D2, partly fixed): 24 joint-anchored surface
  features (collar, back, elbow, knee, ankle) on the one body, faded by soft-tissue depth so heavy
  slider settings stay smooth. Jugular notch 13 mm on the mean body (was 1.5 mm); heavy presets
  unchanged. Limb strength is per side (the girth_side test caught a coupling). About 1.5 ms per body.
- 2026-12-23: navel and nipple-areola complexes (ADR-0646, foundation D2, partly fixed): three sites
  refined at load (27,989 skin vertices) and sculpted from clinical sizes; Areola, Nipple, Navel and
  Landmarks sliders. Navel 8.2-10.8 mm deep on the presets (slider 4.7-13.1 mm on the mean body).
  The average_female nipple first rendered as a crease: it sat 2 cm up the bust's upper pole, facing
  up, so the mound is now centred on the nipple. That exposed a coupling (the ADR-0645 torso probes
  read the left side for both); fixed and caught by the girth_side test. Contact pass faster
  (heavy_female 46 ms). 95 anatomy cases green. Geometry only: areola pigment is next.
- 2026-12-23: MakeHuman CC0 forefoot (ADR-0647, foundation D1): the toes take a baked displacement
  from the MakeHuman base mesh (warped, height-fitted and shrink-wrapped onto MIMIC's forefoot,
  right foot mirrored); joints stay MHR's. 95 anatomy cases green, `generate()` unchanged (34-36 ms),
  0 rest intersections, rest contacts as before (max 3.0 mm). Slivers 73 -> 75, edge flow 81% -> 76%
  (warn). Toes 4-5 still crumpled; geometry only.
- 2026-12-23: natural asymmetry (ADR-0648, foundation D4 fixed, D11 partly): seeded per-side face
  shapes blended at the midline, dominant-arm and small leg and bust girth offsets; on in `random()`,
  off in presets. Face mirror RMS 0.63-0.99 mm at strength 1 (adult mean 0.63 mm). Leg length stays
  symmetric (MHR leg proportions are shared by both legs).
- 2026-12-23: pose presets fitted to the body (ADR-0649, foundation D14 fixed): hanging arms open
  0-13° on the presets until forearm and hand clear the hips by 4 mm. Relaxed pairs: average female
  687 -> 142, heavy female 1,132 -> 143; contrapposto 841 -> 137. GLB clips, Creator, inspector use it.
- 2026-12-23: lower belly control (ADR-0650, foundation D13 fixed): `Params::belly` and a Lower belly
  slider; slim/athletic/average female presets -0.7/-0.8/-0.5 bring the belly back to the rib line
  (lead +1.6/+1.3/+2.3 -> +0.1/-0.2/+1.1 cm), hips unchanged.
- 2026-12-23: lid edge spreading (ADR-0651, foundation D10 partly): lid edges under 0.8 mm are pushed
  apart over the eye surface after the conformance; skin slivers 69-97 -> 44-56 per preset; the mouth
  corners (lip seal) remain.
- 2026-12-23: reference review and areola (ADR-0652): docs/MIMIC_REFERENCE_COMPARISON.md compares the
  bodies with MetaHuman, Genesis and Character Creator region by region (the gap is subdivision and
  sculpted detail, not the cage's vertex count); the areolae are pigmented with tubercles, and the
  ridge below each nipple (the bust gate) is gone.
- 2026-12-23: chest refinement investigated and rejected (ADR-0653): two local levels cut fold edges
  from 28 to 8 mm, but every variant rendered wrinkles on the lower pole that ADR-0652 hides at 1.5 cm;
  no code change, the next step is fairing the bust on MHR's vertices.
- 2026-12-23: torso landmarks (ADR-0654, foundation D2 partly): linea alba, epigastric hollow, costal
  margin, linea semilunaris, ASIS, inguinal groove, gluteal fold and cleft, plus a masculine-only
  pectoral mass, lower pectoral border and sternal furrow, all faded by body fat.
- 2026-12-23: back strength review (ADR-0655, foundation D2 partly): deeper spinal furrow, erectors,
  scapulae, sacral dimples, cleft and gluteal fold (now gated on pelvis and thigh), and a raking
  `light=back` review rig.
- 2026-12-23: buttock form (ADR-0656): a rounded lower cheek and a sharper gluteal fold that fat no
  longer hides, plus the trochanteric hollow on lean bodies.
- 2026-12-23: breast ptosis (ADR-0657, foundation D12 partly): a Breast ptosis slider and
  `detail.ptosis` that lift or drop the mound and reshape its upper pole; the fold stays put.
- 2026-12-23: tendinous intersections (ADR-0658, foundation D2 partly): three rectus abdominis
  grooves that show on lean bodies and fade with fat.
- 2026-12-23: nail fold aliasing (ADR-0659): the painted fold groove is at least 1.5 texels wide, so
  toenails no longer show a dotted ring.
- 2026-12-23: laryngeal prominence (ADR-0660, foundation D2 partly): a masculine Adam's apple below
  the chin.
- 2026-12-23: knuckles (ADR-0661, foundation D2 partly): metacarpal and PIP heads on the back of
  the hand. Extensor tendons and dorsal veins are still missing.
- 2026-12-23: fine landmark relief in the skin normal map (ADR-0662, D2 partly): serratus and oblique
  slips and the hand's extensor tendons, which the 1-3 cm vertex spacing cannot carry; flank pad
  and iliac furrow in the geometry.
- 2026-12-24: ADR-0695 regional limb skin (darker, rougher elbows/knees/knuckles; paler palms and soles).
- 2026-12-24: Nova rebuild started: harsh critique, research and body-first plan in MIMIC_NOVA_REBUILD.md (since removed, ADR-0688).
- 2026-12-24: Face stylization controls (ADR-0686): nose size, lower face, V jaw, eye scale; Nova's face recipe retuned with them.
- 2026-12-24: Chest refinement (ADR-0687): front torso and breasts refined where the bust stretches the template; faster refine_pass and rest-contact pass (bit-identical) keep generate() under 50 ms.
- 2026-12-24: Nova relic removed (ADR-0688); face replica on the bare MIMIC body in the T-pose, log in [MIMIC_FACE_REPLICA](MIMIC_FACE_REPLICA.md).
- 2026-12-24: Mannequin F retired (ADR-0689); Mannequin M is the one blockout mannequin next to MIMIC.
- 2026-12-24: brow height and tail drop (ADR-0690) for the face replica's low, straight brows.
- 2026-12-24: clear glasses nose pads (ADR-0691); replica recipe `tools/anatomy/fit/replica_face.gbody`.
- 2026-12-24: ADR-0696 animated wrinkle maps (M5); session mimic-pipeline claims ADR-0696..0699.
- 2026-12-24: ADR-0697 skin creases, veins and moles (body detail: palm, finger, wrist, elbow, knee, ankle, neck).
- 2026-12-24: ADR-0698 limb muscle definition (arm and leg bellies and grooves, Muscle slider driven).
- 2026-12-24: ADR-0699 back muscles (trapezius, infraspinatus, teres major, latissimus). Session mimic-pipeline's claimed range 0696-0699 is used up; next MIMIC work claims a new range.
- 2026-12-24: Session mimic-pipeline claims ADR-0720 to ADR-0729. ADR-0720 skin age (permanent lines, spots, sallower colour; texture only).
- 2026-12-24: ADR-0721 longer crow's feet and stronger lid lines.
- 2026-12-24: ADR-0722 lower-back relief smoothing (removes the V and ridge over the sacrum).
- 2026-12-24: ADR-0723 per-side face shapes (`Params::face_side`; foundation D11 face part fixed, Creator sliders open).
- 2026-12-24: ADR-0724 chest facet smoothing (refined chest off MHR's template facets; the lower-pole ridges and creases are gone).
- 2026-12-24: Session mimic-face-rig (task `128e40ae`) claims ADR-0730 to ADR-0739. ADR-0730 face rig
  contract: Expression, Eyes and LipSync tested on a generated body; LipSync now matches ARKit `Left`/`Right`
  mouth names (ten shapes had stayed at 0).
- 2026-12-24: ADR-0731 per-limb flexion cross-sections (M6 item ticked): the correctives hold the thigh
  above a 120° knee at 1.07-1.12 of rest where LBS gives 0.60-0.70.
- 2026-12-24: ADR-0732 buttock form: body review (both sexes, textured and clay, back and
  three-quarter) found the cleft and gluteal fold invisible; the cheeks are now rounded into a cleft
  with a rounded underside and fold, `detail.glutes` -1 .. 1.
- 2026-12-24: ADR-0733 ear controls: `ear_size` and `ear_protrusion` face shapes in a new "Ears"
  group (size about the ear's root, turn off or flatten against the head).
- 2026-12-24: ADR-0734 upper-lid fold: `lid_fold` fills the upper lid over its crease with an
  epicanthic fold (+, monolid) or hollows it (-, deep-set); the baked crease follows.
- 2026-12-24: ADR-0735 face micro controls: ten more face shapes after Character Creator 4's head
  morphs (nostril flare, nose tip, hump, mouth corners and height, philtrum, cheek hollows, chin
  cleft, temples, under-chin fullness); 38 in all.
- 2026-12-24: Session mimic-core (task `cfa754f7`) claims ADR-0740 to ADR-0749. GCC 15 `-Werror` build fix
  (glute pass, `pose.reach` parser). ADR-0740: `tongueOut` on a closed jaw parts the lips around the tongue
  (36-48 crossing triangles -> 0 on five seeds; new case).
- 2026-12-24: ADR-0741 (mimic-core): lip shapes' cavity rows are re-conformed over `jawOpen`'s open jaw, so
  jaw + lip-shape blends keep the mouth cavity out of the gums (214 -> 83 crossing triangles over five seeds;
  none left at full jaw outside `mouthClose`; new case).
- 2026-12-24: ADR-0742 (mimic-core, M6 item ticked): soft-tissue regions take authored masks and per-region
  enablement with a 0.25 s fade (disabled region exactly at rest; fade-in step under 0.5 mm). The default abdomen
  region bound 0 vertices on MIMIC (belly skinned to Hips) and now binds 1,472. New tissue case.
- 2026-12-24: ADR-0743 (mimic-core): soft tissue fades by projected pixel height (`view_pixels 60 240`, stops
  below 60 px, restarts only above 69 px) and `budget_frames` makes the time budget hard. Walking peak 4.02 mm near,
  2.01 mm at 150 px, 0 at 30 px; off steps cost 0.006 ms. New tissue case.
- 2026-12-24: ADR-0744 (mimic-core, M6 item ticked): soft-tissue review scenes (rest, walk, reversal, jump, face) under
  off / conservative / lively profiles with metrics and captures; dead stops and the jump flight reach the 12 mm cap,
  settling in 0.3 s (conservative). New case for the reversal and jump landing.
- 2026-12-24: ADR-0745 (mimic-core, M7): per-expression LOD error measured (`lod_expression_errors`) and gated in the
  simplifier for LOD 1-3 (`LodOptions::shapes`, used by `gamut body --lods`): worst expression error 4.71 -> 0.81 mm at
  LOD1, 6.04 -> 1.89 at LOD2, 6.32 -> 4.54 at LOD3, same triangle counts. Interface request 9 (editor bake). New case.
- 2026-12-24: ADR-0783 / ADR-0784 (owner request, session hair-fibres): scalp hair can be grown as ~100 000 fibres
  (`mimic::grow_hair_fibres`, growth shared with `add_hair` through `grow_cards`, card output unchanged) and rendered
  by `mimic_look fibres=1`; ADR-1040 adds the CPU Chiang fibre BSDF to `gamut_groom`. First step of the M9 item
  "Strand rendering of the MIMIC groom" (engine consumption of the fibres is next). Coordination: mimic-wardrobe owns
  `mimic_hair.cpp`; the growth was only moved into `grow_cards`, no defaults changed.
- 2026-12-24: Session mimic-anatomy claims ADR-0790 to ADR-0799. ADR-0790 (foundation D9 partly fixed): opt-in female
  external genitalia, perineum and anal verge (`genitals.vulva` and seven shape controls, adults only), refined to
  0.6-10 mm edges, with pigment and mucosa in the skin bake. Only bodies with the detail use the refined
  template variant (62,798 vertices); default bodies, budgets and soft tissue are unchanged. New `mimic genitals:` cases
  (off unchanged, clamping and `.gbody`, form and symmetry, height gate, variant rigs and correctives).
- 2026-12-24: ADR-0791 (foundation D8 partly fixed): render subdivision. `subdivide()` applies Loop subdivision to the skin,
  eye sockets and mouth cavity: levels 1-2, creased part seams, rows pre-sharpened so the measurements hold, and a
  linear stencil (`Subdivision::apply`, `subdivide_expressions`) for shapes and correctives. New `subdivide:` cases.
