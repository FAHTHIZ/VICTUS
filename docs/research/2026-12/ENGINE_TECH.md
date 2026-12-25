# Gamut engine-wide technology scan (2026-12-25)

Scope: rendering, assets, daily-dev tools, AI-assisted authoring, audio, physics, networking, web, dependency currency. Excludes digital humans, mocap/animation and editor UI. Repo read from the shallow clone at `the repository` (read only, not built). Every external claim has an inline primary-source link; items I could not confirm are marked **[uncertain]**.

## The one structural constraint that shapes everything

Gamut's RHI is SDL_GPU plus a GLES back end (`engine/rhi/src/rhi_sdl.cpp`, `rhi_gles.cpp`). The RHI decision record in `docs/TECHNOLOGY_DECISIONS.md` (line ~46, "Risks / gaps") says: "bindless/ray tracing/mesh shaders are not available through SDL_GPU... a native backend would then be added behind the same RHI." So:

- Anything that needs native `VkDevice`/`ID3D12Device` handles (DLSS, XeSS, FSR 4 DLLs, hardware RT, mesh shaders) is expensive for Gamut.
- Anything that is compute shaders plus storage buffers (Gaussian splats, GPU cluster culling, probe GI, FSR 3.1 shader source, clouds) is a good fit.
- SDL 3.6 is the multiplier: the beta (preview-3.5.2, 19 Dec 2026, "fairly close to what we're shipping as SDL 3.6.0 next month") adds timestamp and occlusion queries, storage writes in vertex/fragment shaders, buffer<->texture copies and **a WebGPU back end for the GPU API** ([SDL releases](https://github.com/libsdl-org/SDL/releases)). Gamut already builds against it behind `GAMUT_SDL_PREVIEW=ON` (`cmake/GamutDependencies.cmake` line 35; ROADMAP gap 2, ADR-0500).

## Top 15, ranked

Ranking = value to Gamut's two stated goals (anyone can make a game; one engine 2D to photoreal) and the critique's ranked gaps (`docs/ENGINE_CRITIQUE.md`: no download, no web link, no real-hardware evidence), divided by effort and risk. Effort: S < 2 weeks, M 2-6 weeks, L > 6 weeks (one experienced engineer).

| # | Recommendation | Licence | Value | Effort | Risk |
|---|---|---|---|---|---|
| 1 | Move to SDL 3.6.0 when it ships; then a WebGPU web player via SDL_GPU | zlib (SDL) | Very high | M | Medium |
| 2 | Replace/harden cgltf (4 open CVEs) and finish glTF material extensions | MIT | High | S-M | Low |
| 3 | Blender bridge: `.blend` import via headless Blender + a GPL "Send to Gamut" add-on | Gamut side Apache-2.0; add-on GPL-3.0+ | Very high | M | Low (licence handled by separation) |
| 4 | Tracy profiler integration | BSD-3-Clause | High | S | Low |
| 5 | Out-of-process crash capture (sentry-native / Crashpad, local-first) | MIT / Apache-2.0 | High | M | Low-Med |
| 6 | 3D Gaussian splatting: KHR_gaussian_splatting + SPZ import, compute-sorted render | MIT (spz), spec Khronos | High | M | Medium |
| 7 | VAST: adopt meshoptimizer `clusterlod.h` patterns + GPU cut/culling on SDL_GPU compute | MIT | High | M-L | Medium |
| 8 | World-space diffuse GI: DDGI-style probe volume updated on GPU | Own code (paper technique) | High | L | Medium-High |
| 9 | Steam Audio for HRTF, reflections and pathing | Apache-2.0 | Medium-High | M | Low |
| 10 | GameNetworkingSockets as a second transport (encryption, ICE P2P) + WebSocket/WebRTC for web | BSD-3-Clause | Medium-High | M-L | Medium |
| 11 | FSR 3.1 upscaler as ported compute shaders (not the DLL SDK) | MIT | Medium | M | Medium |
| 12 | Routine dependency refresh (Luau, glslang, SPIRV-Cross, SDL) + CI-gated bump bot | n/a | Medium | S | Low |
| 13 | Slang as the shader authoring language (offline first) | Apache-2.0 WITH LLVM-exception | Medium | L | Medium |
| 14 | Local ONNX Runtime for tools (texture upscaling, PBR map estimation) instead of Kaggle-only | MIT | Medium | M | Low-Med |
| 15 | Commercially-safe generative authoring (FLUX.1 schnell textures, TRELLIS.2 image-to-3D) via Remote Compute | Apache-2.0 / MIT (verify deps) | Medium | M | Medium (legal/provenance) |

Honourable mentions (not top 15): MaterialX import (#16), volumetric clouds with multiple scattering (#17), KTX-Software for writing KTX2 (#18), OpenUSD via a tools-only importer (#19), plugin hot reload (#20). Discussed at the end.

---

### 1. SDL 3.6.0 and a WebGPU web player

- What: SDL 3.6 adds timestamp/occlusion queries, vertex/fragment storage writes, GPU buffer<->texture copies and a WebGPU driver for SDL_GPU ([SDL 3.5.2 beta notes](https://github.com/libsdl-org/SDL/releases)). The WebGPU driver began as an experimental PR that noted SPIR-V->WGSL support was still needed in SDL_shadercross ([SDL PR #16020](https://github.com/libsdl-org/SDL/pull/16020)). Dawn's `emdawnwebgpu` is the maintained Emscripten `webgpu.h` implementation ([Dawn emdawnwebgpu README](https://dawn.googlesource.com/dawn/+/refs/heads/main/src/emdawnwebgpu/pkg/README.md)).
- Browser reach: WebGPU is on by default in Chrome/Edge (Windows, macOS, ChromeOS, Android 12+), Firefox on Windows and Apple-silicon macOS, and Safari 26 on macOS/iOS/iPadOS/visionOS 26; Firefox on Linux/Android and much of Chrome-on-Linux are still gaps ([gpuweb implementation status](https://github.com/gpuweb/gpuweb/wiki/Implementation-Status), [web.dev](https://web.dev/blog/webgpu-supported-major-browsers)). So keep WebGL 2 as the fallback.
- Gamut today: default pin SDL 3.4.22, opt-in preview 3.5.2 (`cmake/GamutDependencies.cmake` lines 35-43; `docs/THIRD_PARTY_AND_LICENSES.md`). Web export is WebGL 2 via the GLES back end, single-threaded, no compute (`docs/WEB.md`, ADR-0902). ROADMAP gap 2 waits on 3.6.0 for GPU timings in every build.
- Value: per-pass GPU timings by default (ROADMAP #2 closes), occlusion queries for the occlusion system, and on the web the same SDL_GPU renderer with compute instead of the reduced GLES path (SSGI, VAST, splats on web). Directly attacks critique gap 2 (shareable link).
- Effort: S for the native pin move (already CI'd in the `sdl-preview` lane); M for WebGPU (WGSL shader path: Tint from Dawn, naga, or Slang's WGSL target; a JSPI/ASYNCIFY review).
- Risk: SDL WebGPU driver is new **[uncertain: maturity of the merged driver; verify in 3.6.0 release notes]**; WGSL translation of Gamut's GLSL surface shaders at runtime is the hard part.

### 2. cgltf advisories and glTF extension coverage

- What: cgltf 1.15 (Feb 2026) is still the latest release ([cgltf releases](https://github.com/jkuhlmann/cgltf/releases)). NVD lists several overflow/out-of-bounds bugs "through 1.15", e.g. [CVE-2026-32845](https://nvd.nist.gov/vuln/detail/cve-2026-32845) (sparse accessor validation), [CVE-2026-75148](https://nvd.nist.gov/vuln/detail/cve-2026-75148) (non-sparse bounds check) and [CVE-2026-112019](https://nvd.nist.gov/vuln/detail/cve-2026-112019) (sparse values cursor).
- Gamut today: `docs/KNOWN_LIMITATIONS.md` ("Third-party advisories") says four open advisories, no upstream fix; Gamut validates accessors and unpacks sparse data itself. Extensions handled in `engine/assets`/importers: texture_transform, lights_punctual, texture_basisu, unlit, draco, meshopt, webp, quantization, sheen, diffuse_transmission, clearcoat, anisotropy, emissive_strength. **Not referenced anywhere in `engine/`**: `KHR_materials_transmission`, `_volume`, `_ior`, `_specular`, `_iridescence`, `_dispersion`, `_variants`, `KHR_animation_pointer`, `EXT_mesh_gpu_instancing`, `KHR_gaussian_splatting` (checked with `rg`).
- Recommendation: (a) keep the own validation layer, add the three CVE patterns as fuzz seeds in the nightly fuzz lane (ROADMAP "Untrusted input"), and track an upstream fix or carry a minimal patch like the existing `gamut_patch_stb_vorbis`; (b) map transmission/ior/specular/volume into the PBR material (Blender's exporter emits these for glass and liquids), `EXT_mesh_gpu_instancing` into retained instance groups, `KHR_materials_variants` into material slots.
- Value: security of the main import path; much better Blender/Sketchfab fidelity (glass, liquids, scattered props).
- Effort: S (fuzz seeds + patch), M for the material set. Risk: low.

### 3. Blender bridge

- How others do it: Godot imports `.blend` by "calling Blender to export to glTF in a transparent manner (requires Blender to be installed)" ([Godot 4.8 docs](https://docs.godotengine.org/en/stable/tutorials/assets_pipeline/importing_3d_scenes/available_formats.html)). Epic ships the Send to Unreal add-on, "a one-click solution for sending assets from Blender to Unreal Engine" with LODs, origins and batch export ([Send to Unreal](https://epicgames.github.io/BlenderTools/send2ue/)). Unity imports `.blend` by running Blender's FBX export in the background **[uncertain: not re-read today]**.
- Licence: published Blender add-ons that call `bpy` must be GPL; software outside Blender that only executes Blender and exchanges data may be licensed freely ([Blender licence](https://www.blender.org/about/license/), [Blender FAQ](https://www.blender.org/support/faq/)). Blender's Extensions Platform requires GPL-3.0-or-later for add-ons ([Blender manual](https://docs.blender.org/manual/en/latest/advanced/extensions/licenses.html)).
- Gamut today: Studio rejects `.blend` with "Export it as glTF (.glb) or FBX - Blender: File > Export > glTF 2.0" (`editor/src/import_files.cpp`, `unsupported_reason`). Blender is used only as a build tool (`tools/characters/bake.py`, `tools/library/blender_props.py`; bpy 5.0.1 in THIRD_PARTY table).
- Recommendation: two parts. (1) Apache-2.0 side: `.blend` importer that finds a local Blender (Preferences path), runs `blender -b file.blend --python-expr` with the stock glTF exporter into the import cache, then the normal glTF path, re-importing on file change (the background import queue from ADR-0575 already exists). The tiny export script is passed as data and kept GPL-separate. (2) A separate repo `gamut-blender` (GPL-3.0-or-later) add-on: "Send to Gamut" exporting selected collections to a project's `assets/`, with LOD naming, collision naming conventions (`UCX_`-style), and optional live-link over a local socket to Studio for transform/material sync.
- Value: removes the most common first-hour friction for artists (critique gap 1/6 audience). Effort: M. Risk: low if separation is kept; document it in THIRD_PARTY rule 10.

### 4. Tracy profiler

- What: frame/timeline profiler with memory call stacks, locks, GPU zones. Latest 0.15.1 (18 Dec 2026) ([Tracy releases](https://github.com/wolfpld/tracy/releases)); 0.13 added LLM assistance and GDK/ROCm support ([Tracy 0.13](https://github.com/wolfpld/tracy/releases/tag/v0.13.0)). BSD-3-Clause.
- Gamut today: in-engine profiler and Frame Debugger with per-pass GPU times (ADR-0500, ADR-0565); Tracy is listed only as a candidate (`docs/THIRD_PARTY_AND_LICENSES.md` candidate table; option (c) in TECHNOLOGY_DECISIONS line ~668). The critique says "no documented workflow for external GPU capture tools".
- Recommendation: forward the existing zone macros to Tracy under `GAMUT_TRACY=ON` (off by default, never in shipped players), plus allocator hooks for the `gamut_alloc_tracking` build. GPU zones are hard through SDL_GPU (Tracy wants native command buffers), so post SDL 3.6 timestamp results as manual GPU zones.
- Value: pro programmers get the tool they already know; long-session and memory-leak investigation the in-engine profiler cannot do. Effort: S. Risk: low (client is header + one .cpp).

### 5. Out-of-process crash capture

- What: sentry-native 1.0 replaces Crashpad with its own out-of-process "Native" backend on desktop ([Sentry blog, Nov 2026](https://blog.sentry.io/sentry-native-sdk-1-0/)); MIT. Crashpad (Apache-2.0) remains the reference out-of-process minidump writer.
- Gamut today: ADR-0072 chose an in-process handler; KNOWN_LIMITATIONS: "heap corruption or a destroyed stack can prevent a report; there are no minidumps... Windows and macOS handlers... not run against a real crash... Android reports have no stack frames." ADR-0072 explicitly leaves room for a future out-of-process handler writing next to the existing bundle.
- Recommendation: keep the local-first, privacy-explicit bundle. Add an optional out-of-process minidump writer (Crashpad or sentry-native with no DSN = local only), symbol upload tooling in `tools/crash`, and let a game opt into a self-hosted or Sentry DSN. Note: the new sentry backend is brand new **[uncertain: Android/iOS coverage and maturity vs Crashpad]**.
- Value: real crash data from the hardware-validation campaign (ROADMAP gap 1). Effort: M. Risk: low-medium (one more helper executable to ship per platform).

### 6. 3D Gaussian splatting

- What: `KHR_gaussian_splatting` is "Complete, Ratified by the Khronos Group", defining splats as mesh primitives with position, rotation, scale, opacity and SH ([Khronos glTF repo](https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Khronos/KHR_gaussian_splatting)). Niantic's `.spz` is about 10x smaller than PLY, C++ library, MIT ([spz repo](https://github.com/nianticlabs/spz), [LICENSE v3.0.0](https://github.com/nianticlabs/spz/blob/v3.0.0/LICENSE)). PlayCanvas's SOG v3 is ~15-20x smaller than PLY ([SOG spec](https://developer.playcanvas.com/user-manual/gaussian-splatting/formats/sog/)). Unity has MIT community packages reading PLY/SOG/SPZ/GLB with GPU sorting and WebGL 2 ([UnitySplats](https://github.com/arloopa/UnitySplats), [gsplat-unity](https://github.com/wuyize25/gsplat-unity)).
- Gamut today: nothing (`rg "gaussian splat|KHR_gaussian_splatting|.spz"` finds only terrain "splat maps"). Closest is `gamut photo` (single-image mesh, ADR-0264).
- Recommendation: import PLY, SPZ and glTF+KHR_gaussian_splatting into a `.vsplat` cooked asset; render with a compute radix sort + instanced quads in the transparent pass on SDL_GPU; CPU sort fallback for GLES/web-WebGL; lighting is baked into SH so treat as unlit background/hero props, with depth for compositing. Later: SH order LOD, chunked streaming.
- Value: photoreal environments from phone scans, which matches the "photoreal body-cam" goal and is a visible differentiator for an open engine. Effort: M. Risk: medium (sorting cost on mobile; mixing with TAA/DOF).

### 7. VAST next stage: clusterlod.h and GPU selection

- What: meshoptimizer 1.0 introduced `clusterlod.h`, a single-header Nanite-like cluster hierarchy builder maintained alongside the library ([meshoptimizer v1.0 post](https://meshoptimizer.org/v1.html)); v1.3 (25 Sep 2026) is latest and adds voxel remeshing and normal generation ([releases](https://github.com/zeux/meshoptimizer/releases)).
- Gamut today: meshoptimizer v1.3 pinned (current). VAST is own code on `buildMeshlets`/`partitionClusters`/`simplifyWithAttributes` (`gamut/render/virtual_geometry.hpp`, ADR-0700-0704); CPU linear cut 0.3-0.8 ms per 30k clusters, shadows draw the unculled cut (`docs/VAST.md`).
- Recommendation: diff Gamut's hierarchy builder against `clusterlod.h` (its group partitioning and error metric are maintained by the library author; adopt or borrow), use v1.3 voxel remeshing for aggregate far LODs/HLOD (city-scale ROADMAP item), then stage 5: compute-shader cut + hierarchical culling with indirect draws on SDL_GPU (no mesh shaders needed).
- Value: high for film-quality assets and city scale. Effort: M-L. Risk: medium (indirect draw limits through SDL_GPU; needs real GPUs).

### 8. World-space diffuse GI (radiance cache)

- What: options in 2026: DDGI-style probe volumes with temporal hysteresis (Majercik et al. 2019; already cited in Gamut's ADRs), AMD FidelityFX Brixelizer GI (sparse distance fields + GI, open source in FidelityFX SDK 1.1.4, D3D12/Vulkan) ([GPUOpen Brixelizer GI](https://gpuopen.com/fidelityfx-brixelizer/)), radiance cascades ([radiance-cascades.com](https://radiance-cascades.com/); shipped in at least one open engine, [Plasma docs](https://docs.plasmagameengine.com/manual/graphics/lighting/radiance-cascades)). Godot is still evolving SDFGI (HDDAGI PR open, [godot#119869](https://github.com/godotengine/godot/pull/119869)).
- Gamut today: SSGI on High/Ultra with TAA only (ADR-0564), baked lightmaps + SH9 probes (ADR-0122/0133); ROADMAP Rendering: "still open: a world-space radiance cache so off-screen light persists". ENGINE_COMPONENT_MATRIX lists options (a) DDGI with compute RT against a software BVH, (b) re-capture probes with raster cubemaps.
- Recommendation: start with (b)-style incremental probe relight: reuse the existing probe grid, re-render a few probes per frame as low-res cubemaps, add DDGI depth moments for leak control, and feed SSGI misses from it. Defer Brixelizer (needs native API + HLSL port).
- Value: high for the photoreal goal, fixes GI shifting as the camera turns. Effort: L. Risk: medium-high (performance on mobile; needs physical GPUs).

### 9. Steam Audio

- What: full SDK and plugins under Apache-2.0 since 2024 ([Steam Audio open source announcement](https://steamcommunity.com/games/596420/announcements/detail/7745698166044243233)); latest 4.8.1 ([releases](https://github.com/ValveSoftware/steam-audio/releases)); 4.7.0 added raw access to reflection/reverb results ([4.7.0](https://github.com/ValveSoftware/steam-audio/releases/tag/v4.7.0)).
- Gamut today: miniaudio 0.11.26; ADR-0096 copies Steam Audio's material presets but implements occlusion itself; KNOWN_LIMITATIONS: "no diffraction... no reflections, propagation or portals... no HRTF."
- Recommendation: optional `gamut_audio_steam` module behind the existing audio interface: HRTF binaural first (biggest headphone win), then baked reflections/pathing using the existing acoustic materials and Jolt geometry.
- Value: medium-high for first-person and photoreal games. Effort: M. Risk: low (binary size; embree/IPP optional deps **[uncertain: which deps are optional in 4.8]**).

### 10. Networking: GameNetworkingSockets

- What: Valve's GNS v1.6.1 (Oct 2026) adds proper iOS support; v1.6.0 took the native ICE P2P client out of beta with no external deps ([GNS releases](https://github.com/ValveSoftware/GameNetworkingSockets/releases)). BSD-3-Clause **[uncertain: Gamut's own matrix flags "unverified licence detail"; repo LICENSE should be re-read]**.
- Gamut today: ENet 1.3.18 + Monocypher + noise-c (2023 commit) for encryption; ENGINE_COMPONENT_MATRIX: "no NAT traversal/relay/lobby", crypto protocol flagged against CONTRIBUTING rules; web has no networking (`docs/WEB.md`).
- Recommendation: add GNS as a second `Transport` (encrypted reliable/unreliable lanes, ICE P2P, optional Steam Datagram Relay when built with Steamworks), keep ENet for LAN/simple cases; for web add a WebSocket (and later WebRTC data channel) transport against the same interface.
- Value: real-world multiplayer (NAT) and removes own crypto glue. Effort: M-L (GNS pulls OpenSSL/libsodium or bcrypt). Risk: medium (build complexity, Android/web differences).

### 11. Upscaling: FSR 3.1 shader port, not vendor DLLs

- Licences: AMD FSR SDK 2.4.0 "Redstone" is open source, MIT, and bundles FSR 2.3.4, FSR 3.1.6, FSR Upscaling 4.1.2 and frame generation, for DX12/Vulkan ([GPUOpen FSR SDK manual](https://gpuopen.com/manuals/fsr_sdk/getting-started/), [FidelityFX-SDK repo](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK)). NVIDIA Streamline core is MIT but `nvngx_dlss.dll` is under the proprietary RTX/NGX SDK EULA (summarised by a project that integrated both, [openOMSI upscaler licensing](https://openomsi.org/docs/upscaler-third-party-licensing/)). XeSS 2 ships closed Windows binaries with no-reverse-engineering terms ([Tom's Hardware](https://www.tomshardware.com/pc-components/gpus/intel-finally-releases-the-xess-2-0-sdk-for-developers-technology-still-gated-by-closed-source-barriers)).
- Gamut today: own TAA/TAAU (ADR-0188, ADR-0187 reactive masks); SDL_GPU exposes no native device handles for SDK integration **[uncertain: SDL 3.6 may expose native handle properties; verify]**.
- Recommendation: port the FSR 3.1 upscaler shaders (MIT HLSL/GLSL) into Gamut's compute passes behind the existing upscaler interface as a "FSR" quality option; leave DLSS/XeSS/FSR4 for a future native back end, distributed by the user, never bundled.
- Value: medium (Gamut already has TAAU; FSR 3.1 is a well-understood baseline). Effort: M. Risk: medium (porting effort, reactive/transparency masks must match).

### 12. Dependency currency and advisories

Checked against upstream today:

| Dep | Gamut pin | Latest found | Action |
|---|---|---|---|
| SDL3 | 3.4.22 (+3.5.2 preview) | 3.4.22 stable; 3.6.0 due "next month" ([SDL](https://github.com/libsdl-org/SDL/releases)) | Move on 3.6.0 (#1) |
| Luau | 0.747 | 0.751, 18 Dec 2026 ([Luau](https://github.com/luau-lang/luau/releases)) | Bump |
| glslang | 16.6.0 | 16.7.0, 1 Dec 2026 ([glslang](https://github.com/KhronosGroup/glslang/releases/tag/16.7.0)) | Bump (also the matrix notes this) |
| cgltf | 1.15 | 1.15, CVEs open ([cgltf](https://github.com/jkuhlmann/cgltf/releases)) | See #2 |
| Jolt | 5.7.0 | 5.7.0, 14 Nov 2026, always deterministic now ([Jolt](https://github.com/jrouwe/JoltPhysics/releases)) | Current |
| meshoptimizer | 1.3 | 1.3 ([releases](https://github.com/zeux/meshoptimizer/releases)) | Current |
| zstd | 1.6.0 | 1.6.0, early release for a CVE ([zstd](https://github.com/meta/zstd/releases/tag/v1.6.0)) | Current; keep (fixes CVE) |
| HarfBuzz | 15.2.0 | 15.2.0 ([Debian tracker](https://tracker.debian.org/pkg/harfbuzz)) | Current |
| Basis Universal | v2_50 | v2.50 current, v2.6 planned ([release notes](https://github.com/BinomialLLC/basis_universal/wiki/Release-Notes)) | Current |
| ufbx | v0.25.0 | v0.25.0 tag exists ([ufbx](https://github.com/ufbx/ufbx/tree/v0.25.0)) | Current |
| RenderDoc header | v1.x API 1.6/1.7 | RenderDoc v1.47, 31 Oct 2026 ([renderdoc.org](https://renderdoc.org/builds)) | Header fine; test with 1.47 |
| noise-c | 2023-12 commit | unmaintained-looking **[uncertain]** | Retire with #10 |

Not checked today: SPIRV-Cross, astcenc, Draco, libwebp, Recast, ENet, Box2D, miniaudio, Dear ImGui (`tools/deps/gamut_deps.py osv` already runs weekly). Recommendation: a scheduled bump PR per dependency, gated by the full suite. Effort S, risk low.

### 13. Slang shading language

- What: Khronos-hosted, monthly releases (v2026.23, 26 Nov 2026) ([Slang releases](https://github.com/shader-slang/slang/releases/tag/v2026.23)); MaterialX added a Slang generator ([Khronos news](https://www.khronos.org/news/tags/tag/slang)). Targets SPIR-V, HLSL/DXIL, MSL, WGSL, GLSL. Apache-2.0 with LLVM exception **[uncertain: re-read LICENSE before adoption]**. SDL_GPU users already pair Slang with SDL_shadercross ([example](https://cedmundo.com/slang-sdl3-example-part-1/)).
- Gamut today: GLSL -> glslang -> SPIR-V -> SPIRV-Cross (MSL/ESSL) + DXC for DXIL (`engine/shadercompiler`, ADR-0035); D3D12 runs only precompiled shaders (critique).
- Recommendation: offline-first: author new built-in shaders in Slang for its modules/generics and WGSL output (helps #1); keep runtime GLSL for user surface shaders until Slang's runtime size and compile speed are measured.
- Value: medium (one source for 5 targets, fixes D3D12 runtime gap long-term). Effort: L. Risk: medium (rewrite, binary size).

### 14. ONNX Runtime for local ML tooling

- What: MIT, monthly releases, latest v1.32.0 (13 Nov 2026), plus a separate WebGPU plugin EP ([ORT releases](https://github.com/microsoft/onnxruntime/releases)).
- Gamut today: AI texture upscaling only on Kaggle (Real-ESRGAN, BSD-3, weights pinned by hash) with a local bicubic fallback (`docs/REMOTE_COMPUTE.md`, ADR-0508). `engine/ai` is gameplay AI (behaviour trees), no ML runtime.
- Recommendation: Studio/tool-only ORT (CPU + DirectML/CoreML/CUDA EPs) to run Real-ESRGAN (exported to ONNX) locally, and the same pipeline for normal-from-height and de-lighting models with clear provenance. Do not ship ORT in players until a runtime ML feature exists (e.g. neural texture decode).
- Value: removes the Kaggle wait for a common task. Effort: M. Risk: low-medium (binary size ~10s of MB, model licences per model).

### 15. Commercially-safe generative authoring (via Remote Compute)

- Candidates with permissive licences: FLUX.1 [schnell] weights are Apache-2.0 ([BFL licence file](https://github.com/black-forest-labs/flux/blob/main/model_licenses/LICENSE-FLUX1-schnell)) for text-to-texture (tileable via circular padding); TRELLIS.2-4B is MIT for image-to-3D ([Hugging Face](https://huggingface.co/microsoft/TRELLIS.2-4B), [LICENSE](https://github.com/microsoft/TRELLIS.2/blob/main/LICENSE)). Avoid Hunyuan3D: its licence excludes the EU, UK and South Korea ([Hunyuan3D-2.1 licence](https://huggingface.co/tencent/Hunyuan3D-2.1/blob/main/LICENSE)).
- Caveats: TRELLIS-family pipelines have historically depended on rasterisers with non-commercial licences (e.g. nvdiffrast) **[uncertain: check TRELLIS.2's dependency licences]**; training-data provenance of any image model is unresolved legally, so outputs should carry `provenance.json` like Asset Store installs (ADR-0174) and be labelled AI-generated.
- Recommendation: new Remote Compute workloads `texture.generate` (FLUX schnell, colour maps only; derive normal/ORM with deterministic tools) and `model.from_image` (TRELLIS.2), both opt-in, with licence text and model hash recorded.
- Value: medium (prototype art for beginners). Effort: M (worker side mostly). Risk: medium (legal perception, model availability on T4 VRAM).

---

## Honourable mentions

- **MaterialX import** (#16): v1.39.6 (2 Dec 2026), OpenPBR Surface support since 1.39.0 ([MaterialX 1.39.6](https://github.com/AcademySoftwareFoundation/MaterialX/releases/tag/v1.39.6), [1.39.0](https://github.com/AcademySoftwareFoundation/MaterialX/releases/tag/v1.39.0)); Khronos has a MaterialX <-> glTF procedurals converter ([glTF-MaterialX-Converter](https://github.khronos.org/glTF-MaterialX-Converter/)). Gamut has no MaterialX reference at all. Useful for `.mtlx` -> `.vmat` baking in tools; M effort, low urgency.
- **Volumetric clouds with multiple scattering** (#17): Gamut has a ray-marched cloud layer with procedural noise (ADR-0111) and cloud shadows; ROADMAP wants multiple scattering. Own implementation following Schneider (HZD) / Hillaire (Frostbite), both already cited in Gamut's ADRs; the 3D texture upload fix makes baked Perlin-Worley volumes possible now. M effort.
- **KTX-Software** (#18): v4.4.2 stable, v5.0.0-rc2 pre-release ([KTX-Software releases](https://github.com/KhronosGroup/KTX-Software/releases)); Gamut reads KTX2/Basis but rejects cube maps, arrays and raw GPU-format KTX2 (KNOWN_LIMITATIONS). Use for writing/validating KTX2 in the cooker. S-M.
- **OpenUSD** (#19): v26.11.1 (Oct 2026) ([AOUSD forum](https://forum.aousd.org/c/general/announcements/5)); licence is a modified Apache-2.0 **[uncertain: re-read LICENSE.txt]** and the build is heavy. Only as a tools-side importer; low priority for Gamut's audience.
- **C++ hot reload** (#20): Live++ is commercial **[uncertain: pricing not verified]**; Superluminal is €289/seat/year for business ([Superluminal pricing](https://superluminal.eu/pricing/)), so document it, do not depend on it. Plugin DLL reload over the existing C ABI (ROADMAP Modding) is the open-source route.
- **Localisation** is already solid (String Tables, CSV/PO/XLIFF, CLDR plurals, pseudo-loc: ADR-0561/0562/1002); the gaps are RTL/CJK pseudo-loc and the untranslated Studio. No new tech needed.
- **Physics**: Jolt 5.7.0 is current and now always deterministic ([indietooling summary](https://indietooling.com/posts/jolt-physics-5-7)); check Gamut's build flags no longer pass the removed determinism/`std::vector` options.

## What I did not verify

- SDL 3.6 native-handle exposure and the exact state of the merged WebGPU driver.
- Licence texts of GNS, Slang, OpenUSD, Steam Audio optional deps and TRELLIS.2 dependencies (marked inline).
- Unity's `.blend` import mechanism and Live++ pricing.
- Versions of SPIRV-Cross, astcenc, Draco, libwebp, Recast, ENet, Box2D, miniaudio, Dear ImGui.
