# Technology scan, December 2026

> Author's note: This is a whole-engine look at what to adopt next. It starts from Google's GNM release and also covers digital humans, motion capture, the Studio UI and the rest of the engine. The four detailed reports are in [research/2026-12](research/2026-12/). Each claim there links to its primary source, and anything not verified is marked **[uncertain]**.

Date: 2026-12-25. Every item below was checked against the repo docs ([ROADMAP](../ROADMAP.md), [ENGINE_CRITIQUE](ENGINE_CRITIQUE.md), [KNOWN_LIMITATIONS](KNOWN_LIMITATIONS.md), [STUDIO_GAP_AUDIT](STUDIO_GAP_AUDIT.md)), so items that already ship are not proposed again.

Licence rule: only permissive code and data (Apache-2.0, MIT, BSD, zlib, CC0, CC BY, OFL) ships in the engine. Models under special licences run only as opt-in [remote compute](REMOTE_COMPUTE.md) workloads, with a licence gate the user sees.

## GNM: the answer to "does it help?"

Yes, for heads. [GNM](https://github.com/google/GNM) is a linear, scan-learned parametric model. Its code and weights ([google/gnm-v4](https://huggingface.co/google/gnm-v4)) are Apache-2.0, the same licence class as MHR, which MIMIC is built on.

| Part | Use in Gamut | Status |
|---|---|---|
| GNM Head (OpenXR variant) | A second, higher-detail head with eyes, teeth, gums and tongue. Its 68 FACS shapes have the same names as MHR's, so the 52 ARKit shapes mean the same thing on both models. | **Shipped: ADR-1138**, `gamut::anatomy::gnm` |
| GNM Head (full 253/383 components) | More expressive, but the shape names are not FACS | Later, if the OpenXR head proves too limited |
| GNM Body (preview) | A possible alternative base for MIMIC | Wait: it is a preview and has no pose correctives |
| GNM Prediction (photo/video to parameters) | Fixes the photo face fit's limits (single view, orthographic, shape only; ADR-0670) | Next, as a Kaggle remote-compute job. Its TFLite and JAX models are large (up to 1.9 GB). |

Details, joint maps and measured runtime costs are in [research/2026-12/DIGITAL_HUMANS.md](research/2026-12/DIGITAL_HUMANS.md).

## Prioritised roadmap

Effort: S under 2 weeks, M 2 to 6 weeks, L over 6 weeks. Order follows value to the engine's goals divided by effort and risk.

### Now (small, permissive, high value)

1. **FBX into motion capture.** ufbx is already vendored (ADR-0173). Capture is BVH-only today (ADR-0623). [S]
2. **Studio reskin, not a rebuild.** Dear ImGui stays (ADR-0005). The changes:
   - Fix the token values in `engine/ui/include/gamut/ui/style.hpp`. The accent becomes brand amber `#F7A33A`, field borders get 3:1 contrast and hint text gets 4.5:1 ([WCAG 2.2](https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum)).
   - Reserve amber for primary actions, focus and selection.
   - Add JetBrains Mono for code and data ([JetBrains Mono](https://www.jetbrains.com/lp/mono/), OFL).
   - Replace the hand-drawn icons with [Lucide](https://lucide.dev/license) (ISC).
   - Give the viewport at least 45% of the window by default.

   The 12-step patch plan with exact values is in [STUDIO_UX.md](research/2026-12/STUDIO_UX.md). [S-M]
3. **Foot-contact cleanup and root extraction for captured motion.** This removes sliding feet. [M]
4. **Live Link Face receiver.** It reads ARKit weights from an iPhone over UDP and feeds them to the Expression layer. [S-M]
5. **Clean mocap sample pack.** Uses [CMU](http://mocap.cs.cmu.edu/faqs.php) and [100STYLE](https://www.ianxmason.com/100style/) (CC BY 4.0). [S]
6. **Tracy profiler** behind `GAMUT_TRACY=ON` ([Tracy](https://github.com/wolfpld/tracy/releases), BSD-3). [S]
7. **Dependency refresh.** Moves Luau from 0.747 to 0.751 and glslang from 16.6 to 16.7, and adds the cgltf CVE patterns as fuzz seeds ([cgltf](https://github.com/jkuhlmann/cgltf/releases)). [S]
8. **`gamut head --model gnm` and a Character Creator tab** for GNM Head. [S]

### Next (medium)

9. **Blender bridge.**
   - Gamut side (Apache-2.0): import `.blend` files by running a local Blender's glTF exporter, as [Godot does](https://docs.godotengine.org/en/stable/tutorials/assets_pipeline/importing_3d_scenes/available_formats.html).
   - A separate repo holds a GPL "Send to Gamut" add-on, following [Blender's licence rules](https://www.blender.org/about/license/). [M]
10. **GNM Prediction remote job** (`face.fit.gnm`): multi-image identity and expression from photos. [M-L]
11. **`gamut mocap video.mp4`**: a remote job using [SAM 3D Body](https://github.com/facebookresearch/sam-3d-body). It outputs MHR parameters, so MIMIC takes them directly. It runs under the SAM License, which allows commercial use but must be shown to the user. Local fallback: [MediaPipe](https://github.com/google-ai-edge/mediapipe) (Apache-2.0). Depends on item 3. [L]
12. **Missing glTF material extensions:** transmission, ior, specular, volume, variants and `EXT_mesh_gpu_instancing`. Blender exports these for glass and liquids. [M]
13. **Crash capture** with sentry-native/Crashpad, local-first ([sentry-native](https://blog.sentry.io/sentry-native-sdk-1-0/)). [M]
14. **Studio day-to-day features**, ranked in STUDIO_UX.md §3:
    - find in files;
    - viewport icons for lights, cameras and audio;
    - a notification and background-task centre;
    - luau-lsp hover and go-to-definition;
    - VCS conflict view and blame;
    - an asset size map;
    - data tables and curve assets;
    - a per-draw frame debugger;
    - a device simulator. [S-M each]
15. **Depth Anything 3 Small/Base** (Apache) as an optional depth source for `gamut photo` ([depth-anything-3](https://pypi.org/project/depth-anything-3/)). Classical silhouette inflation stays the default. [S-M]
16. **Gaussian splats:** [KHR_gaussian_splatting](https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Khronos/KHR_gaussian_splatting) and [SPZ](https://github.com/nianticlabs/spz) (MIT) import, with a compute-sorted renderer. Multi-view capture through external [COLMAP](https://colmap.github.io/license.html) (BSD) plus gsplat (Apache). [M]
17. **Steam Audio** for HRTF, reflections and pathing ([Steam Audio](https://github.com/ValveSoftware/steam-audio/releases), Apache-2.0). [M]

### Later (large or waiting on upstream)

18. **SDL 3.6 and a WebGPU web player** once SDL 3.6 ships. It brings GPU timestamps everywhere and compute on the web ([SDL releases](https://github.com/libsdl-org/SDL/releases)). [M]
19. **VAST next stage** with meshoptimizer `clusterlod.h` ([meshoptimizer](https://github.com/zeux/meshoptimizer/releases)). DDGI-style probe GI follows after that. [M-L, L]
20. **GameNetworkingSockets** as a second transport ([releases](https://github.com/ValveSoftware/GameNetworkingSockets/releases)), and FSR 3.1 ported as compute shaders ([FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK)). [M-L]
21. **Anny** for infants, children and older adults ([naver/anny](https://github.com/naver/anny)). Only its Apache/CC0 parts may be used; its SMPL-X topology must be left out. [M]
22. **Image-to-3D remote jobs:**
    - [TRELLIS.2](https://github.com/microsoft/TRELLIS.2) (MIT), with RMBG and nvdiffrast swapped out;
    - [TripoSG](https://github.com/VAST-AI-Research/TripoSG) (MIT).

    Unified chain retargeter, ACL clip compression ([ACL](https://github.com/nfrechette/acl), MIT), active ragdoll, Rhubarb and Audio2Face lip sync. [M-L]

## Do not adopt

These are excluded by licence, verified on each project's own licence page:

- SMPL, SMPL-X and FLAME (except the FLAME 2023 Open release) ([SMPL-X licence](https://smpl-x.is.tue.mpg.de/modellicense.html));
- AMASS, HumanML3D, LAFAN1 and Bandai Namco motion data;
- GVHMR, CameraHMR and PromptHMR;
- [Hunyuan3D](https://github.com/Tencent-Hunyuan/Hunyuan3D-2.1/blob/main/LICENSE) (territory exclusions);
- MoGe weights, Inria 3DGS, nvdiffrast and RMBG;
- Stability models above their revenue cap.

The reasons for each are in the detailed reports.

## Comparison with other engines

- **Studio:** Gamut covers more ground than Defold and approaches Godot. It trails Unity and Unreal on:
  - viewport share;
  - visual hierarchy (orange is used for eight meanings);
  - a monospace font for code and data;
  - find in files;
  - viewport icons;
  - a task centre;
  - data tables;
  - a device simulator.

  Screenshot measurements and per-editor references are in [STUDIO_UX.md](research/2026-12/STUDIO_UX.md) §1.
- **Pipeline:** Godot and Unreal remove the export step from the Blender art loop (`.blend` import, Send to Unreal). Gamut does not yet. This is item 9.
- **Digital humans:** with MIMIC plus GNM Head, Gamut has two permissively licensed, scan-derived human models. For comparison:
  - Unreal's MetaHuman is tied to Unreal's licence;
  - Unity and Godot ship no human model.
