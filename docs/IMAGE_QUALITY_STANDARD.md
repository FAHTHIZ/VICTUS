# Gamut image-quality standard

> Author's note: Every engine says its anti-aliasing is "clean". Very few say how they would know.
> This page is the bar Gamut holds itself to: image quality is a measured, versioned, regression-gated
> property of the engine, with the numbers published per preset and per GPU, including the bad ones.

Status: the measurement side is in place (`gamut_artifact_gpu_tests`, [RENDERING_ARTIFACTS.md](RENDERING_ARTIFACTS.md));
hardware coverage is one physical GPU (NVIDIA Tesla T4) plus software rasterisers. Claims below are limited to what
those runs show.

## What users are frustrated with

Temporal anti-aliasing and temporal upscalers are now the default in almost every engine, and the complaints are
consistent and specific:

- **Softness and smearing in motion.** Digital Foundry's review of TAA calls out reduced clarity in motion and ghosting
  that persists even in DLSS-class reconstruction ([Digital Foundry](https://www.digitalfoundry.net/articles/digitalfoundry-2024-temporal-anti-aliasing-a-blessing-or-a-curse)).
  A whole community exists around turning it off ([r/FuckTAA, "why do people hate TAA"](https://www.reddit.com/r/FuckTAA/comments/19awl4q/why_do_people_hate_taa/)),
  with particular frustration at 1080p, where upscaling leaves too few pixels to reconstruct from
  ([r/FuckTAA, 1080p](https://www.reddit.com/r/FuckTAA/comments/1hfs1xo/taa_and_upscaling_like_dlss_have_ruined_1080p/)).
- **Ghost trails** behind moving objects, particles and anything without motion vectors. Epic's own TSR documentation
  states that translucency has no velocities and that bad motion vectors make TSR's flicker analysis ghost
  ([Unreal Engine TSR](https://dev.epicgames.com/documentation/unreal-engine/temporal-super-resolution-in-unreal-engine?lang=en-US)).
- **Thin geometry breaking up** (fences, wires, foliage): Unreal ships a separate thin-geometry mode for it
  ([UE thin geometry detection](https://dev.epicgames.com/documentation/unreal-engine/thin-geometry-detection-with-temporal-super-resolution?lang=en-US)),
  and FSR 2 introduced per-pixel locks for the same reason ([AMD FSR 2, GDC 2022](https://gpuopen.com/download/GDC_FidelityFX_Super_Resolution_2_0.pdf)).
- **The previous shot bleeding into a camera cut**: FSR 2 and DLSS both rely on the application setting a reset flag
  ([FSR 2 manual](https://gpuopen.com/manuals/fidelityfx_sdk/techniques/super-resolution-temporal/)), and AMD's own Unreal
  plugin lists integration-dependent artifacts as known issues ([FSR 2 UE plugin](https://gpuopen.com/learn/ue-fsr2/)).

These are the artifact classes of the TAA survey by Yang et al. ([A Survey of Temporal Antialiasing Techniques](http://behindthepixels.io/assets/files/TemporalAA.pdf)):
ghosting and temporal lag, blur, residual aliasing and shimmer.

## How others measure it

| Who | What they measure | Where it lives |
|---|---|---|
| Arm (Arm ASR, NSS) | PSNR, temporal PSNR, SSIM, STRRED, FLIP over captured datasets, per frame ([Arm ASR, Vulkanised 2025](https://vulkan.org/user/pages/09.events/vulkanised-2025/T24-Sergio-Alapont-Arm-ArmASR.pdf), [Arm NSS white paper](https://documentation-service.arm.com/static/689b3f7546f4553a68909a78)) | Internal IQ workflow; charts in talks |
| k-DOP clipping (SIGGRAPH Asia 2024) | Shimmer as mean FLIP between still frames, ghosting as FLIP against the unjittered truth ([ACM](https://dl.acm.org/doi/full/10.1145/3681758.3697996)) | Paper tables |
| Intel CGVQM | Learned video-quality metric for rendering artifacts ([Tom's Hardware](https://www.tomshardware.com/video-games/pc-gaming/intel-releases-new-tool-to-measure-gaming-image-quality-in-real-time-ai-tool-measures-impact-of-upscalers-frame-gen-others-computer-graphics-video-quality-metric-now-available-on-github)) | Standalone tool |
| Epic (TSR) | Visualisation modes and a temporal-quality guide for artists ([UE temporal quality guide](https://dev.epicgames.com/community/learning/tutorials/mjo7/unreal-engine-temporal-quality-guide)) | Manual inspection |
| pmndrs upscaler (three.js) | A checklist: static convergence, shimmer, detail, ghost trails, disocclusion, thin features, transparency, camera cuts ([pmndrs bench notes](https://github.com/pmndrs/upscaler/blob/main/bench/docs/THREE-TEMPORAL-COMPARISON.md)) | Review checklist |

What is good there: perceptual and temporal metrics, reference comparisons, artifact-specific scenes.
What is missing from all of them, as far as public material shows: **numbers that live in the engine's own CI, per
quality preset and render scale, with pass/fail gates, tagged with the GPU and driver they ran on, and comparable
across commits.** Vendor numbers come from vendor datasets; engine documentation describes knobs, not measured residue.

## The Gamut standard

A rendering change in Gamut is held to these rules (enforced by `gamut_artifact_gpu_tests` and
`tools/render/artifact_report.py`; the definitions are in [RENDERING_ARTIFACTS.md](RENDERING_ARTIFACTS.md)):

1. **Artifact-specific metrics, not one score.** Ghost residue behind movers, disocclusion residue, lock excess after
   a background change, history leak after a cut, coverage of sub-pixel geometry, frame-to-frame flicker of the error,
   fine-detail energy against a supersampled reference, reflection stability. One averaged PSNR hides exactly the
   artifacts players see.
2. **Against a supersampled truth.** Every scene is also rendered at 4x resolution per axis without temporal
   accumulation and box-filtered in linear light; results are distances to that, not "looks sharper".
3. **Every preset, both scales.** Low, Medium, High and Ultra at native and half render scale
   (`GAMUT_ARTIFACT_CONFIGS=full`); CI runs the High-native / Low-half pair in a few minutes on a software rasteriser.
4. **Before and after inside the same run.** Each fix keeps its old behaviour reachable behind a setting (or a
   recorded baseline from the previous revision), so the improvement is measured, not remembered.
5. **No hiding.** A fix that lowers one metric by sharpening, blurring or simply dropping history must not raise
   the converged error or flicker elsewhere; the report flags regressions in every metric, not just the target.
6. **Hardware-tagged.** Results record the GPU, driver and back end (`device`, `revision`); the report refuses to
   compare runs from different devices. Software-rasteriser runs are never presented as hardware results.
7. **Remaining artifacts are published**, with their numbers, in [KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md).

## Where Gamut is ahead, and where it is not

Ahead (measured, reproducible by anyone with the repository):

- An open, metric-based artifact regression suite that ships with the engine and runs in its CI. We are not aware of
  another engine or upscaler that publishes per-preset artifact residues from its own CI.
- Camera cuts: the runtime tells the renderer when the primary camera entity changes, so a cut between two cameras
  leaks **0** of the previous shot (measured against an explicit reset), without the application having to remember a
  reset flag. Without that signal the same cut leaked a mean of 9.6 levels (0-255) into the first frame.
- Orthographic and perspective cameras share the same disocclusion handling.

Not ahead (yet), stated plainly:

- No neural reconstruction; quality at half render scale is below what DLSS/XeSS-class upscalers are reported to reach.
- Translucent surfaces still have no motion vectors (the same limitation Unreal documents); they rely on the reactive
  mask.
- Sub-pixel fences keep about 75 % (High, native) and 60 % (Low, half scale) of their true coverage.
- One physical GPU has been measured. Everything else in the device matrix is untested.

The current numbers are in [RENDERING_ARTIFACTS.md](RENDERING_ARTIFACTS.md); the hardware runs are in
[HARDWARE_VALIDATION.md](HARDWARE_VALIDATION.md).
