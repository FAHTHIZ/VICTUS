# Digital humans, character creation, photo-to-3D: research for Gamut

Date: 2026-12-25. Author: research agent `/root/digital_human_researcher`.
Scope: GNM integration, open 3D human/face models, photo/image-to-3D, Blender character tools.
Repo inputs read: `repo /docs/{MIMIC,MIMIC_ROADMAP,DIGITAL_HUMANS,PHOTO_MESH,ENGINE_OWNERSHIP_AND_RESEARCH,KNOWN_LIMITATIONS,THIRD_PARTY_AND_LICENSES,REMOTE_COMPUTE,CHARACTERS}.md`, `tools/anatomy/`, `engine/anatomy`, `engine/human`; GNM clone `the GNM clone`.
Labels: **[verified-local]** = I inspected files/code/weights in this sandbox; **[primary]** = licence/fact read on the project's own repo/model card/site; **[secondary]** = third-party article; **[uncertain]** / **[estimate]** = as stated. Nothing in `the repository` was modified or built.

---

## 0. Executive summary

1. **GNM is the single most relevant new asset for Gamut.** Code and weights are Apache-2.0 (same as Gamut and as MHR), weights are plain `.npz` NumPy arrays, the model is linear (identity + expression blendshapes + LBS), so it fits Gamut's existing "bake offline in NumPy → own binary → C++ runtime" pattern exactly (the same pattern `bake_mimic.py` uses for MHR).
2. **GNM Head** (17,821 verts, 253 identity / 383 expression comps, real teeth/tongue/eyeballs, pose correctives) is a better face/head source than MIMIC's 20 head components; **GNM OpenXR Head** gives 68 named FACS-like shapes that map by name onto ARKit-52 with a small Gamut-owned table.
3. **GNM Prediction** (image/video → GNM params) does **not** use MediaPipe; it ships its own Apache-2.0 TFLite landmark (GLR) and mesh-regressor (GMR) models plus a JAX fitter. It is a clear upgrade path for Gamut's single-view orthographic MediaPipe-478 face fit, as an offline/remote tool (never at runtime).
4. **GNM Body is a preview** (released 2026-12-21): 37k verts, 64 control + 24 twist joints, no pose correctives. Map-able to Gamut's 60-joint Humanoid, but treat as experimental; keep MHR-based MIMIC as the default body.
5. **Licence traps:** SMPL-X and FLAME (except "FLAME 2023 Open", CC-BY-4.0) are non-commercial; Hunyuan3D excludes EU/UK/South Korea; MoGe weights moved to CC-BY-NC-SA; Inria 3DGS and nvdiffrast are non-commercial; Stability SF3D/SPAR3D are revenue-capped; RMBG background removers used by TRELLIS.2/TripoSG demos are non-commercial.
6. **Best commercially-usable photo-to-3D (late 2026):** TRELLIS.2 (MIT), TripoSG (MIT), Step1X-3D (Apache-2.0), TripoSR (MIT, small/fast), SAM 3D Objects/Body (Meta "SAM License": commercial OK, not OSI, trade/military restrictions). Depth: Depth Anything 3 Small/Base (Apache). Multi-view: COLMAP (BSD) + gsplat (Apache) or Meshroom (MPL-2.0). All via Gamut's remote compute (Kaggle T4) or user-run tools, never runtime Python.

---

## 1. Gamut baseline (from repo docs) [verified-local]

| Area | Current state |
|---|---|
| MIMIC Human (ADR-0610) | Baked offline by `tools/anatomy/bake_mimic.py` from Meta MHR v1.2.2 (`rig.npz`/`lod1.npz`, SHA-pinned) into `engine/anatomy/data/mimic_lod1.bin` (5.7 MB); runtime never parses MHR. 45 identity comps (body 0-19, head 20-39, hands 40-44), 72 FACS → 52 ARKit, 68 proportion params, 60-joint starter skeleton, joint regressor, sparse 16-bit deltas; ~44 ms/body, ~270 ms expressions on 2 cores; matches MHR runtime to 0.0004 mm. Eyes/teeth/tongue/lashes are procedural original geometry; correctives in `mimic_correctives.bin`. MHR licence recorded in Gamut docs as Apache-2.0 (not re-verified this session; see https://github.com/facebookresearch/MHR). |
| Photo face fit (ADR-0670) | `mimic::fit_photo` uses 478 MediaPipe Face Mesh landmarks (`tools/anatomy/fit/detect_landmarks.py`, `face_landmarker.task`), scaled orthographic camera, single view, identity shape only; `likeness_tune.py` (ADR-0683) render-and-score loop; not exposed in Creator. |
| `gamut photo` (ADR-0264) | Classical: Poisson silhouette inflation + shading relief, no ML. Docs recommend COLMAP/Meshroom for real replicas. |
| engine/human | MakeHuman hm08 CC0 assets, faceunits01 CC0 (52 ARKit). MakeHuman app code (AGPL) not used. |
| Ownership policy | Own data contracts; bake offline; no Python at runtime; third parties are import paths. |
| Humanoid skeleton (CHARACTERS.md) | 60 joints: 21 core (Hips, Spine, Chest, Neck, Head, Shoulder/UpperArm/LowerArm/Hand L/R, UpperLeg/LowerLeg/Foot/Toe L/R) + per side UpperArmTwist, LowerArmTwist, UpperLegTwist, Thumb/Index/Middle/Ring/Pinky 1-3, + Jaw, Eye.L, Eye.R. A-pose 40°, Y-up, +Z forward, 4 influences (bytes). |
| Remote compute (ADR-0508) | `gamut::compute`: JobSpec/Job/Scheduler, content-hashed jobs, every output hash verified, weights pinned by URL + BLAKE2b in `tools/compute/worker/gamut_worker.py`; Kaggle (2× T4) works, Colab not yet; every remote workload must have a local fallback. Existing workloads: `probe`, `texture.upscale` (Real-ESRGAN), `image.compare`, `engine.test`. |

---

## 2. GNM (Google) in detail

### 2.1 Provenance and licence
- Repo `the GNM clone`: `LICENSE` Apache-2.0, `pyproject.toml` package `google-gnm` 3.0.0, Python ≥ 3.12 [verified-local].
- Weights: Hugging Face `google/gnm-v4` (`v4_0/`), card says `license: apache-2.0` — https://huggingface.co/google/gnm-v4 , https://huggingface.co/google/gnm-v4/raw/main/v4_0/README.md [primary]. Also mirrored on Kaggle (`google/gnm-v4`).
- Timeline (repo news) [verified-local]: Head tech report 2026-07-28 (arXiv 2607.23687); Prediction 2026-12-17; Body preview 2026-12-21.
- Prediction model cards (`gnm/prediction/models/cards/glr_head_v4_0.md`, `gmr_head_v4_0.md`): weights Apache-2.0; trained on consented multi-view studio captures + synthetic data [verified-local]. Cards list biometric identification/surveillance as out of scope (also noted by https://github.com/smk762/argus-mask/issues/314 [secondary]).
- Third-party report of Google's comparison: GNM 0.748 mm vs FLAME 0.971 mm scan-to-mesh error on Google's test — https://www.openlux.ai/ai-news/939 [secondary; not independently verified].

### 2.2 Weight files [verified-local, SHA-256 matched HF README]

| File | Size | SHA-256 (prefix) |
|---|---|---|
| `gnm_head.npz` | 53.8 MB | `89bfb586…` |
| `gnm_openxr_head.npz` | 33.6 MB | `92b12b27…` |
| `gnm_body.npz` | 78.7 MB | `262c7a3f…` |

Downloaded copies are at `a local download directory`.

### 2.3 Data format [verified-local]
- Plain deflate-compressed `.npz` of `float32` / `int32` / unicode arrays; **no pickle needed**, readable by NumPy alone (or by a ~200-line C++ zip+npy reader if ever wanted, but recommendation is to bake).
- Schema in `gnm/shape/gnm_data_schema.py`. Keys: `template_vertex_positions`, `template_joint_positions`, `vertex_identity_basis` (I,V,3), `joint_identity_basis`, `expression_basis` (E,V,3), `names`, `joint_parent_indices`, `skinning_weights` (J,V), `quads`, `triangles`, `quad_uvs`, `triangle_uvs`, `mesh_component_names`, `mirror_indices`, `joint_regressor`, optional `pose_correctives_regressor` (9J, 3V), `bone_aligned_template_joint_orientations`, `rotation_frame`, `vertex_groups`, `deformation_rig/*` (`joint_names`, `skinning_weights`, `control_joint_indices`, `twist_driver_indices`, `twist_fractions`), `skeletal_pca_mapping`.
- UVs: UDIM tiles computed at runtime from vertex groups — 1001 skin, 1002-1005 L/R eye interior/exterior, 1006 teeth+gums, 1007 tongue. A bake can flatten these into Gamut's own UV layout/material slots.

### 2.4 Model contents [verified-local]

| | GNM Head | GNM OpenXR Head | GNM Body (preview) |
|---|---|---|---|
| Vertices | 17,821 | 17,821 | 37,105 |
| Faces | 17,662 quads / 35,324 tris | same | 37,000 quads / 74,000 tris |
| Identity comps | 253 (170 head, 3 eyeball, 80 teeth) | 126 | 352 (61 `skel_*` per-bone length scales, 100 body, 100 face residual, 80 teeth, 8 hand, 3 eyes) |
| Expression comps | 383 regional PCA (100 L eye, 100 R eye, 150 lower face, 32 tongue, 1 pupils) | **68 named semantic shapes** (`XR_ANDROID_face_tracking`) | same 383 PCA |
| Joints | 4: neck, head, left_eye, right_eye (jaw is in the expression basis, no jaw joint) | 4 | 64 control + 24 twist helpers = 88, swing-twist, bone-aligned frames |
| Pose correctives | yes (36 × 53,463) | — | **none yet** |
| Skinning | LBS | LBS | ≤5 influences/vertex (mean ≈1.6-2) |
| Units/frame | metres, Y-up | same | metres, Y-up, ground y=0, template height 1.708 m |
| Uncompressed fp32 | ~150 MB | — | ~373 MB (identity 157 MB + expression 170 MB) |
| Sparsity | identity 72 % non-zero, expression 19 % non-zero (mean 3,437 verts/component) | — | expression 9 % non-zero |

Head identity is **not** interchangeable with Body identity (different topology/bases).

### 2.5 Joint mapping GNM Body → Gamut 60-joint Humanoid [verified-local joint names; mapping is my proposal]

| Gamut | GNM Body | Note |
|---|---|---|
| Hips | hips | |
| Spine | spine_1 | |
| Chest | spine_2 + spine_3 | merge (bake combined weights) |
| Neck / Head | neck / head | |
| Eye.L / Eye.R | left/right eye | |
| Jaw | — | **synthesize** (as MIMIC does): place at regressed TMJ point, derive weights from lower-face/teeth vertex groups, or drive jaw purely via expression shapes |
| Shoulder.L/R | *_shoulder | |
| UpperArm / LowerArm / Hand | *_arm / *_elbow / *_hand | |
| UpperArmTwist / LowerArmTwist | arm/elbow twist helpers | collapse 24 helpers → Gamut's 3 per side by summing weights |
| UpperLegTwist | leg twist helpers | |
| UpperLeg / LowerLeg / Foot / Toe | *_leg / *_knee / *_foot / *_toe_base | knee twist helpers fold into LowerLeg (Gamut has no LowerLegTwist) |
| Thumb/Index/Middle/Ring/Pinky 1-3 | *_{finger}_1..3 | drop `_4` tips (unweighted) |

Then repose to Gamut A-pose 40° and quantise to 4 byte-weights per vertex (GNM allows 5 → renormalise top 4), exactly the steps `bake_mimic.py` already does for MHR.

### 2.6 Expressions → ARKit / OpenXR
- **OpenXR Head variant** carries 68 named shapes in `XrFaceParameterIndicesANDROID` order (brow_lowerer_l/r … tongue_down) [verified-local]; the enum (68 entries, indices 0-67) is defined by Khronos — https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrFaceParameterIndicesANDROID.html , https://registry.khronos.org/OpenXR/specs/1.1/man/html/XR_FACE_PARAMETER_COUNT_ANDROID.html [primary]; Android reference images per shape: https://developer.android.com/develop/xr/jetpack-xr-sdk/arcore/face [primary].
- **PCA(383) → OpenXR(68)**: learned TFLite MLP (2.58 MiB; `eyes_look_*` outputs masked to 0; HF `google/gnm-expression-mapper-v4`) — card https://github.com/google/gnm/blob/main/gnm/shape/conversion/models/cards/v4/openxr_expression_mapper.md [primary].
- **OpenXR → PCA**: closed-form regularised least squares \( t = (T^\top T + \lambda I)^{-1} T^\top S\,s \) in `gnm/shape/conversion/expression_basis_conversion.py` [verified-local]. Pure linear algebra → can be run once in NumPy at bake time.
- **ARKit-52 mapping**: no official table from Google. Name-based mapping is mostly 1:1 (jaw_drop→jawOpen, lips_toward→mouthClose, lip_corner_puller_l/r→mouthSmileLeft/Right, brow_lowerer→browDown, upper_lid_raiser→eyeWide, lid_tightener→eyeSquint, eyes_closed→eyeBlink, tongue_out→tongueOut); bilateral/quad channels average or fan out (mouthPucker, mouthFunnel ×4, browInnerUp, cheekPuff) — https://face-rigging.com/resources/gnm-perception-stack [secondary], and an independent read of the same npz reports "all 52 ARKit shapes map by name; 8 OpenXR channels have no ARKit source (tongue_left/right/up/down, cheek_suck_l/r, lip_tightener_l/r)" — https://github.com/smk762/argus-mask/issues/314 [secondary]. ARKit 52 names: https://docs.unity3d.com/Packages/com.unity.xr.arkit-face-tracking@3.1/api/UnityEngine.XR.ARKit.ARKitBlendShapeLocation.html [primary].
  - **[uncertain]** ARKit `mouthRollUpper/Lower` ← lip_suck_*; `cheekSquint` ← cheek_raiser; `mouthShrugUpper/Lower` ← chin_raiser_t/b; `mouthLowerDown` ← lower_lip_depressor; `mouthUpperUp` ← upper_lip_raiser; `noseSneer` ← nose_wrinkler; `eyeLookIn/Out` from eyes_look_left/right per eye (sign depends on side). These are judgement calls; Gamut should own and test the table (`tools/anatomy/gnm_arkit_map.json`), and verify visually with the existing likeness/render harness.
- Corroboration that a GNM jaw_drop moves lower teeth ~17 mm and tongue ~14 mm (real mouth interior) — https://github.com/smk762/argus-mask/issues/314 [secondary]. This is something MIMIC currently fakes with procedural teeth/tongue.

### 2.7 Runtime cost [verified-local timings; sizes are estimates]
NumPy dense fp32, 2-core sandbox, one evaluation:

| Op | Head | Body |
|---|---|---|
| identity (all comps) | 1.8 ms | 4.8 ms |
| expression (all comps) | 2.7 ms | 5.3 ms |

C++ with sparse deltas (as MIMIC) should be same order or faster; expressions are usually applied as GPU morph targets anyway. **[estimate]** Sparse int16-quantised bake: head ~10-20 MB, body ~30-40 MB (all comps), dropping a lot with fewer comps (e.g. 80-comp head identity + 68 OpenXR shapes ≈ a few MB). Recommend shipping a truncated component set in-engine (like MIMIC's 45) and keeping full bases only in the offline fitter.

### 2.8 GNM Prediction (image/video → params) [verified-local unless cited]
- Pipeline: GLR landmark model → GMR mesh regressor (init) → JAX fitter → OpenXR mapper. Official description: https://raw.githubusercontent.com/google/GNM/main/gnm/prediction/README.md [primary].
- Models:
  - GLR: 729 dense 2D landmarks + per-point sigmas; `vit_large` (~1.6 GB TFLite, TIPSv2 ViT-L) and `edge_xxs` (~33 MB TFLite, 448×448 uint8). HF `google/glr-v4`; Kaggle `google/glr-v4/tfLite/...`.
  - GMR: `vit_large` ~1.9 GB TFLite, 252×252 ROI, outputs identity (253), expression (383), rotations (4×3), translation (3). HF `google/gmr-v4`.
  - Fitter (`FirstOrderFitter`, JAX/optax): PnP init, shape/expression priors, eyeball collision, sticky lips, temporal smoothing; scenarios: single image, multiple images of the same person (shared identity), video. Optional camera intrinsics (perspective, not orthographic).
- Dependencies: `ai-edge-litert`, `jax`, `optax`, `chex`, `tensorflow`, `mitsuba`/`drjit` (visualisation only), `mediapy`/ffmpeg.
- **No MediaPipe**: face detection (`IterativeDetector`, `SlidingWindowDetector`) is built on GLR itself; grep for mediapipe/blazeface/retinaface found nothing.
- For comparison, Gamut's current MediaPipe Face Landmarker bundle (BlazeFace + FaceMesh V2 478 pts + Blendshape V2) is Apache-2.0 per its model cards — https://developers.google.com/edge/mediapipe/solutions/vision/face_landmarker [primary], with a maintainer statement that .task bundles and weights can be used and redistributed commercially — https://github.com/google-ai-edge/mediapipe/issues/6438 [primary-ish: maintainer comment in issue]. So both paths are licence-clean; GNM is the more accurate one.
- Where it can run: `edge_xxs` GLR (33 MB) is small enough for CPU and could even be run from C++ via LiteRT later; `vit_large` GLR/GMR (1.6-1.9 GB) belong on Kaggle T4 via `gamut::compute` or a user's own GPU. **[estimate]** single-image fit with vit_large on a T4: seconds to tens of seconds; not measured here (no GPU in sandbox).

---

## 3. Parametric human/face models compared

| Model | Licence (primary source) | Commercial? | Notes for Gamut |
|---|---|---|---|
| **GNM v4** (Google) | Apache-2.0 code + weights — https://huggingface.co/google/gnm-v4 | **Yes** | Head mature, Body preview; Prediction stack Apache; linear, bake-friendly. |
| **MHR v1.2.2** (Meta) | Apache-2.0 per Gamut `THIRD_PARTY_AND_LICENSES.md` — https://github.com/facebookresearch/MHR (not re-read this session) | Yes | Current MIMIC source; 127 joints, 7 LODs (MIMIC_ROADMAP); also the body model inside SAM 3D Body — https://www.libreyolo.com/docs/models/sam-3d-body [secondary]. |
| **SMPL-X** (MPI) | Non-commercial research only, no redistribution — https://smpl-x.is.tue.mpg.de/modellicense.html ; commercial via Meshcapade (SME commercial ~€75k/yr) — https://meshcapade.com/assets/body-models | **No** (FLAG) | "SMPL-X Body" (no shape blendshapes) is CC-BY-4.0 — https://smpl-x.is.tue.mpg.de/bodylicense.html — but without shape space it is of little use for creation. Many research tools (LHM, etc.) depend on SMPL-X → indirectly tainted. |
| **FLAME** (MPI) | 2017/2019/2020/2023 non-commercial — https://flame.is.tue.mpg.de/modellicense.html ; **FLAME 2023 Open** under CC-BY-4.0 (released 11/2025, excludes pornographic use) — https://flame.is.tue.mpg.de/ | Only "2023 Open" (FLAG on others) | GNM reportedly beats FLAME on Google's test (§2.1). CC-BY requires attribution; the extra use restriction makes it not a plain CC-BY in practice **[uncertain, check exact terms before use]**. |
| **Anny** (NAVER Labs) | Code Apache-2.0; data mpfb2 CC0, faceunits01 CC0, "soma" topology Apache (from SOMA-X); optional smplx topology is non-commercial — https://github.com/naver/anny , https://europe.naverlabs.com/blog/anny-a-free-to-use-3d-human-parametric-model-for-all-ages/ , paper https://arxiv.org/html/2511.03589v2 | **Yes** (avoid smplx topology) | Infant→elder age range, MakeHuman-based (same CC0 data Gamut's engine/human already uses), PyTorch, PyPI `anny` 0.6.2. Good source for children/elderly that MHR/GNM do not cover well. |
| **MakeHuman / MPFB2 assets** | Assets CC0; MakeHuman app AGPL, MPFB2 code GPL-3 — https://github.com/makehumancommunity/mpfb2/blob/master/LICENSE.md , https://static.makehumancommunity.org/about/license.html | Assets yes | Already used by Gamut as CC0 import path. |
| **MetaHuman** (Epic) | EULA; grant is to the user, Unreal-centric (per Gamut MIMIC_ROADMAP) | Not redistributable by Gamut | Interop only via user's own export. |

---

## 4. Photo/image-to-3D (objects and humans), late 2026

### 4.1 Single-image → 3D object generators

| Model | Licence | Commercial | Runs where | Notes |
|---|---|---|---|---|
| **TRELLIS.2** (Microsoft) | MIT code + weights — https://github.com/microsoft/TRELLIS.2 , https://huggingface.co/microsoft/TRELLIS.2-4B | Yes, **but** deps: nvdiffrast (NVIDIA non-commercial — https://github.com/NVlabs/nvdiffrast/blob/main/LICENSE.txt , FLAG), DINOv3 gated licence, RMBG-2.0 CC-BY-NC (FLAG; NVIDIA's NIM uses BiRefNet MIT instead — https://build.nvidia.com/microsoft/trellis.2/modelcard) | Linux/CUDA, 4B params; T4 16 GB is tight **[uncertain whether it fits a T4; likely needs fp16 + low res or larger GPU]** | Best quality open model with PBR GLB output. Run as user-invoked remote job; replace bg-removal with BiRefNet and avoid nvdiffrast-based texture baking for commercial use. |
| **TripoSG** (VAST) | MIT code + weights (DINOv2 Apache; demo RMBG-1.4 non-commercial, replaceable) — https://github.com/VAST-AI-Research/TripoSG | Yes | CUDA GPU | Shape only (texturing separate). |
| **TripoSR** (Stability + Tripo) | MIT code + weights — https://github.com/VAST-AI-Research/TripoSR/blob/main/LICENSE , https://huggingface.co/stabilityai/TripoSR | Yes | <0.5 s on GPU (paper https://arxiv.org/html/2403.02151), feasible on T4 and even CPU (slow) | Older/lower quality but small; good "fast preview" candidate, possibly ONNX-exportable **[uncertain]**. |
| **Step1X-3D** (StepFun) | Apache-2.0 — https://github.com/stepfun-ai/Step1X-3D | Yes | 27-29 GB VRAM for geometry+texture (README) → not T4 | Reuses Hunyuan3D 2.0 rasteriser code — check that code's licence before redistributing **[uncertain]**. |
| **SAM 3D Objects** (Meta) | "SAM License" (2025-11-19): royalty-free, use/distribute/modify incl. commercial; must ship licence; no reverse-engineering; Trade-Controls & military/weapons exclusions; gated HF access — https://huggingface.co/facebook/sam-3d-objects/blob/main/LICENSE , https://github.com/facebookresearch/sam-3d-objects | Yes with conditions (not OSI) | GPU | Strong on cluttered real photos; human-preference wins vs prior models (~80% vs Hunyuan3D 2.0 per https://charonhub.deeplearning.ai/issue-330/ [secondary]). Outputs mesh/Gaussian splat with layout. |
| **Hunyuan3D 2.1** (Tencent) | Tencent community licence: **excludes EU, UK, South Korea** (incl. outputs), >1M MAU needs licence, no training other models — https://github.com/Tencent-Hunyuan/Hunyuan3D-2.1/blob/main/LICENSE | **FLAG — avoid** | | Territory exclusion is incompatible with a worldwide Apache engine. |
| **SF3D / SPAR3D** (Stability) | Stability AI Community License: free under $1M annual revenue, registration for commercial — https://github.com/Stability-AI/stable-fast-3d/blob/main/LICENSE.md , https://stability.ai/license | Conditional (FLAG) | | Fast, UV-unwrapped output; acceptable only as a user-opt-in tool. |

### 4.2 Single-image → 3D human
| Model | Licence | Notes |
|---|---|---|
| **SAM 3D Body** (Meta) | SAM License (as above) — https://github.com/facebookresearch/sam-3d-body/blob/main/LICENSE , https://huggingface.co/facebook/sam-3d-body-dinov3 | Outputs **MHR** parameters → directly compatible with Gamut's MIMIC (same body model). Best near-term "photo → posed MIMIC body" path, run remotely. |
| **GNM Prediction** | Apache-2.0 | Head/face only today (body prediction not released). |
| **LHM / LHM++** (Alibaba Tongyi) | Code Apache-2.0 — https://github.com/aigc3d/LHM , https://github.com/aigc3d/LHM-plusplus ; HF card lists cc-by-4.0 — https://huggingface.co/3DAIGC/LHM/blob/main/README.md | Produces animatable **3D Gaussians** driven by **SMPL-X** skeleton → requires SMPL-X model files (non-commercial, FLAG). LHM-0.5B needs ≥18 GB VRAM (app.py). Not recommended. |

### 4.3 Depth / geometry foundation models
| Model | Licence | Notes |
|---|---|---|
| **Depth Anything 3** | Code Apache; DA3-SMALL/BASE/METRIC-LARGE/MONO-LARGE Apache-2.0; LARGE/GIANT/NESTED CC-BY-NC — https://pypi.org/project/depth-anything-3/ | C++/ggml port `depth-anything.cpp` MIT — https://raw.githubusercontent.com/localai-org/depth-anything.cpp/master/README.md ; ONNX export — https://huggingface.co/SpatialHub/depth-anything-3-onnx . Use only the Apache variants. |
| Depth Anything V2 | Small Apache-2.0; Base/Large/Giant CC-BY-NC — https://github.com/DepthAnything/Depth-Anything-V2 **[from memory, not re-read this session]** | Superseded by DA3. |
| **MoGe / MoGe-2** | Code MIT; weights moved ~2026-12-11 to `microsoft/*` under **CC-BY-NC-SA 4.0** — https://github.com/microsoft/MoGe/blob/main/README.md , https://github.com/microsoft/MoGe/issues/183 , https://huggingface.co/microsoft/moge-2-vitl-normal | FLAG — non-commercial. |
| **VGGT** | Code commercial-friendly; only **VGGT-1B-Commercial** checkpoint is commercial (gated, no military); original weights non-commercial — https://github.com/facebookresearch/vggt , https://huggingface.co/facebook/VGGT-1B-Commercial | Feed-forward multi-view camera + depth; useful to initialise photogrammetry. |

### 4.4 Multi-view photogrammetry / splats
| Tool | Licence | Notes |
|---|---|---|
| **COLMAP** | New BSD (deps separately licensed) — https://colmap.github.io/license.html | 4.x has GLOMAP global mapper built in and textured mesh output (per https://www.meshy.ai/blog/free-photogrammetry-software [secondary]). Best SfM base. |
| **Meshroom / AliceVision** | MPL-2.0 — listed in https://streetvisit.com/kit/photogrammetry-software/ [secondary] | Full GUI pipeline, CUDA. |
| openMVG | MPL-2.0 | SfM library. |
| **OpenMVS** | AGPL-3.0 [secondary, same sources] | FLAG for bundling; fine as user-installed external tool. |
| **gsplat** (Nerfstudio) | Apache-2.0 — https://arxiv.org/abs/2409.06765 | Gaussian splat training; T4-friendly. |
| Inria 3DGS reference | Non-commercial — https://github.com/graphdeco-inria/gaussian-splatting/blob/main/LICENSE.md | FLAG. |

---

## 5. Blender character tools

| Tool | Licence/price | What Gamut can learn / interoperate |
|---|---|---|
| **MPFB2** (MakeHuman for Blender) | Code GPL-3; assets CC0 — https://github.com/makehumancommunity/mpfb2/blob/master/LICENSE.md , https://extensions.blender.org/add-ons/mpfb/ | Same CC0 data as Gamut engine/human; its `game_engine` rig and MHCLO clothing fitting are good references. Interop: import MPFB glTF exports; don't vendor GPL code. Other projects follow exactly this "GPL tool only at bake time, CC0 outputs" pattern — https://github.com/devantler-tech/world-at-ruin/issues/24 [secondary]. |
| **Rigify** | Bundled with Blender (GPL) | Metarig naming/conventions; Gamut can offer a Rigify-DEF → Gamut Humanoid retarget map. |
| **Auto-Rig Pro** | Paid ($25+), Superhive — https://superhivemarket.com/categories/rigging-scripts-and-addons | De facto game-export pipeline (Unity/Unreal mannequin conversion) — https://blendatlas.com/articles/character-rigging-in-blender [secondary]. Support its export bone names as an import preset. |
| **Faceit** | Paid ($78+) — same marketplace | Generates 52 ARKit shape keys on arbitrary heads — https://www.strayspark.studio/blog/best-blender-rigging-addons-2026 [secondary]. Confirms ARKit-52 is the interchange standard; Gamut should accept ARKit-named morph targets on any imported head. |
| **Human Generator** | Paid ($68+) | Rigged, clothed realistic humans; licence restricts redistribution of its content **[uncertain, not read]**; interop only via user's glTF/FBX. |
| CGDive Shape Key Gen / BlenRig | Paid / free | Same ARKit pattern. |

Takeaway: don't bundle any of these. Make Gamut's import side robust for (a) glTF with ARKit-named morphs, (b) Rigify/ARP/MPFB/Mixamo bone-name presets → Gamut 60 joints, and (c) OpenXR-68 names (new, from GNM / Android XR).

---

## 6. Recommendations (prioritised)

| # | Integration | Effort | Risk | Why |
|---|---|---|---|---|
| **P1** | `tools/anatomy/bake_gnm.py`: NumPy-only, SHA-pinned `gnm_head.npz` + `gnm_openxr_head.npz` → Gamut-owned sparse int16 `gnm_head_lod*.bin` (truncated identity set, 68 OpenXR shapes + Gamut-made ARKit-52 derived shapes via the name table in §2.6; 4-joint skin + synthesized Jaw; correctives optional). Use as a high-detail head option for MIMIC (region transfer of head shape onto MIMIC neck seam) and as a standalone "digital head". Add Apache NOTICE + `THIRD_PARTY_AND_LICENSES.md` row. | M (1-2 weeks) | Low licence; medium technical (neck seam blend with MHR body) | Real teeth/tongue/eyes, richer expressions; follows existing bake pattern exactly. |
| **P2** | Offline/remote **GNM Prediction fit**: new `tools/anatomy/fit/gnm_predict.py` + `gamut::compute` workload `face.fit.gnm` (Kaggle T4; vit_large GLR/GMR pinned by BLAKE2b; local fallback = edge_xxs GLR on CPU + existing MediaPipe fit). Outputs GNM params → retargeted to MIMIC/GNM head; supports multi-image shared identity and perspective intrinsics. | M-L | Medium (JAX/TF deps only in tool; ~3.5 GB model download) | Fixes the documented limits of ADR-0670 (single view, orthographic, shape only). |
| **P3** | `photo.body` remote workload with **SAM 3D Body** → MHR params → MIMIC directly (same model). Ship SAM License text with the worker; user-run only. | M | Medium (non-OSI licence, gated download per user) | Photo → posed full body with zero model retargeting. |
| **P4** | Evaluate **GNM Body preview** as an alternative MIMIC base (map 64→60, merge spine_2/3, collapse twists, synthesize Jaw; keep MHR correctives since GNM Body has none). Behind an experimental flag. | L | High (preview may change; no correctives) | Unified head+body with GNM face quality; wait for a non-preview release before defaulting. |
| **P5** | **Anny** as an age-range source (infant/child/elder) baked to Gamut format from Apache/CC0 parts only (exclude smplx topology). | M | Low | Fills age gap; shares MakeHuman CC0 lineage with engine/human. |
| **P6** | `gamut photo --depth-png` fed by **Depth Anything 3 Small/Base** (Apache), via ggml/ONNX tool or remote job; keep the classical inflation path as default/fallback. | S-M | Low | Big quality jump for single-photo relief without leaving permissive licences. |
| **P7** | Image→3D object remote workloads: `mesh.from_image` with **TRELLIS.2** (swap RMBG→BiRefNet, avoid nvdiffrast texture path or document it as non-commercial), **TripoSG**/**TripoSR** as lighter options; results come back as GLB into the normal import path. | M | Medium (VRAM on T4, dependency licences) | Commercially clean generative assets. |
| **P8** | Multi-view: document/automate **COLMAP → gsplat** (and optional Meshroom) as external user-installed tools producing meshes/splats Gamut imports; never bundle OpenMVS/Inria 3DGS. | S | Low | Matches PHOTO_MESH.md recommendation. |
| **P9** | Import presets: ARKit-52 and OpenXR-68 morph names, Rigify/ARP/MPFB/Mixamo bone maps → Gamut Humanoid. | S | Low | Blender interop without GPL/commercial code. |

**Do not adopt:** SMPL-X/FLAME (non-open versions), LHM (needs SMPL-X), Hunyuan3D (territory exclusion), MoGe weights, VGGT non-commercial weights, Inria 3DGS, nvdiffrast-dependent steps, RMBG-1.4/2.0, DA3 Large/Giant, Stability models unless the user opts in.

## 7. Open questions / not verified
- MHR licence text re-read (relied on Gamut's own docs).
- Depth Anything V2 per-size licences (from memory).
- Whether TRELLIS.2 fits a 16 GB T4.
- GNM Prediction wall time on T4 (no GPU here).
- Sparse bake sizes (estimates only).
- ARKit rows marked [uncertain] in §2.6 need visual validation.
- Human Generator content licence terms.
- FLAME 2023 Open exact use restrictions.
