# Engine component inventory and ownership matrix

**Date:** 2026-12-19. **Repository state:** `main` at `0f245a04`. **Method:** three parallel audits of the live tree (graphics and content; characters, simulation and media; foundation, authoring and delivery), each reading the implementation, public API, tests, CI and pinned dependencies and comparing them with upstream releases and other engines through primary sources (release notes, source, documentation). Model: the orchestrating agent ran on Claude Opus 5.5, and the three audit sub-agents ran on the default model with web search. The audits were read-only: they ran no builds, tests or benchmarks, so claims marked unverified or [U] remain hypotheses until code, tests or captures confirm them (see [AGENTS.md](../AGENTS.md) and [Engine ownership and component research](ENGINE_OWNERSHIP_AND_RESEARCH.md)).

This is the first deliverable of the ownership programme. Update it as evidence arrives; do not treat a row as settled because it is written here.

## Combined priorities (normal-user impact first)

| # | Finding | Size | State (2026-12-19) |
|---|---------|------|--------------------|
| 1 | `main` CI has not been green since 2026-11-30, and no release has been tagged, so there are no downloadable binaries | M | CI fixed: run 50453127103 (`9c53d6ee`) passed every job on Linux, Windows and macOS (macOS Debug still running at the time of writing); main runs are no longer cancelled by later pushes. Release dry run 50450903614 built Linux and Windows; no release is tagged yet |
| 2 | The packaged Studio's Samples page was empty | S | Fixed (samples are found beside `bin/`) |
| 3 | Studio fails silently when it cannot start (for example, without Vulkan) | S | Fixed: startup failures show a dialog with the reason and what to try (`fail_startup`, `editor::startup_error_text`), and the Studio is a GUI executable on Windows (ADR-0433) |
| 4 | Security pin bumps: Monocypher 4.0.3 (Ed25519 timing leak), zstd 1.6.0, ufbx 0.25.0, SDL 3.4.22, stb | S each | Monocypher, zstd, SDL, ufbx (with FBX/OBJ fuzz cases) and stb (`21866938`, stb_image 2.34) done |
| 5 | D3D12 is unusable because no DXIL is generated, so Windows runs on Vulkan only, and docs claim D3D12 | L | Open |
| 6 | No GPU tests on Windows CI (mesa-dist-win lavapipe is the candidate) | S/M | Open |
| 7 | Fixed-step physics has no render interpolation, so motion judders on screens that are not 60 Hz | M | Fixed (ADR-0432) |
| 8 | The MIMIC human had no route into a project | M | `.mhm` files now import as rigged models (ADR-0431); the Studio creator panel is open |
| 9 | Export defaulted to uncompressed textures; 3D material textures still default to `none` | M | Export default fixed (ADR-0429); the import default is open |
| 10 | No 2D navigation; no user audio buses; no sequencer video export; no cross-platform export templates | M-L | 2D navigation done (ADR-0440); video export from the CLI (ADR-0436, no Studio button yet); audio buses and cross-platform export templates open |
| 11 | Studio did not follow OS display scaling and had no UI to restore earlier scene saves | S | Fixed (ADR-0430 for scene versions) |
| 12 | `engine/net/src/secure.cpp` uses a homegrown NX-style handshake | M | Done (ADR-0467): Noise_NX_25519_ChaChaPoly_BLAKE2b through noise-c, checked against the cacophony vector; the unreliable-key composition still wants specialist review |

## Workstream: Graphics and content

- Workstream: engine/rhi, engine/render, engine/shadercompiler, tools/shaders, engine/assets, engine/text, engine/ui
- Repo inspected: the repository at HEAD `0f245a04` (read-only; no builds, no tests run, no git writes). Ownership-doc baseline referenced: `2c6d16a`.
- Date / access date for every URL below: **2026-12-19**.
- Model/tools: running on the session's default model with web search and fetch tools (plus read-only shell/`rg` and `gh api` queries against public GitHub repos).
- Evidence rules: "tested" means a test exists in the tree (file + case names/counts); I did NOT run any test or benchmark. Upstream versions come from GitHub releases/tags API or the vendor's release page on the access date. Anything not confirmed from a primary source is labelled **UNVERIFIED**.

---

### 1. Matrix

| Component | Purpose | Implemented & tested (evidence) | Key deps (pinned → latest upstream) | Maturity | Biggest gap vs best-in-class | Ownership decision | Priority |
|---|---|---|---|---|---|---|---|
| engine/rhi (SDL_GPU backend) | Thin VICTUS RHI over SDL_GPU: Vulkan (Linux/Windows/Android), Metal (Apple); GLES 3.0 fallback (`rhi_gles.cpp`, ADR-0144) | `rhi.hpp` 470 lines, `rhi_sdl.cpp` 1310, `rhi_gles.cpp` 1544. Tests: `tests/render/gpu_*_tests.cpp` (e.g. `gpu_device_loss_tests` 3, `gpu_gles_tests` 13, `gpu_texture_compression_tests` 1), `device_class_tests.cpp` (already classifies `direct3d12 (Microsoft Basic Render Driver)`). CI: Linux lavapipe with `VICTUS_REQUIRE_GPU=1`; Windows runs **no** GPU tests | SDL3 **3.4.20** (Zlib) → **3.4.22** (2026-12-01) | Usable on Vulkan/lavapipe + CI virtual Apple GPU; Windows rendering never executed in CI | **No D3D12**: no DXIL produced; `rhi_sdl.cpp:323` requests only `SPIRV|MSL`, so SDL never picks D3D12. Windows PCs without a Vulkan ICD cannot render. No GPU timestamps (SDL_GPU API limitation) | Own interface + retain backend (SDL_GPU) | **P0** (DXIL/D3D12), P1 (bump) |
| engine/render | Scene renderer (PBR, shadows, post, sprites, lightmaps, skinning, strands), render graph | `scene_renderer.cpp` 6735 lines; 382 `TEST_CASE`s in ~90 files under `tests/render/` (golden-image via NVIDIA FLIP `image_compare`) | meshoptimizer **v1.3** (MIT, current); xatlas `f700c779` (MIT, upstream last push 2024-06-16, 0 commits ahead); NVIDIA FLIP `d3ab02a4` (BSD-3, 2 commits behind main) | Usable for tested paths; all results on lavapipe / virtual GPUs; physical-device readiness unproven | No per-pass GPU timing; no dynamic GI; no shader/pipeline pre-warm strategy comparable to Godot 4.4 ubershaders | Own | P1 |
| engine/shadercompiler | Runtime GLSL→SPIR-V (glslang), SPIR-V→MSL/ESSL (SPIRV-Cross), reflection for project surface shaders | `shader_compiler.cpp` 248 lines; `tests/render/shader_compiler_tests.cpp` (3), `gpu_surface_shader_tests` (4), `gpu_hot_reload_tests` (1) | glslang **16.6.0** (BSD-3/mixed) → **16.7.0** (2026-12-01); SPIRV-Cross **vulkan-sdk-1.4.363.0** (Apache-2.0) → **vulkan-sdk-1.4.370.0** (commit 2026-12-02). HLSL backends disabled (`VictusDependencies.cmake:381,412`) | Functional; ADR-0035 risks open | No DXIL/HLSL output; compiles on render thread; **no disk shader cache**, no async compile | Own interface + retain glslang/SPIRV-Cross; add DXC (Extend upstream) | P0 (DXIL), P1 (cache) |
| tools/shaders | Offline builtin shader build: glslangValidator→SPIR-V, spirv-cross→MSL 2.1 / GLSL ES 3.00, committed `builtin_shaders.cpp` (~76k lines), `--check` hash gate | `compile_shaders.py` 340 lines; 68 shader sources in `engine/render/shaders/`; CI `--check` | same as above; DXC not pinned yet (ADR-0003 names "DXC v1.9.2609 linux"). DXC latest **v1.10.2611** (2026-12-02) | Solid, reproducible | No DXIL column in generated table although `ShaderDesc::dxil` span already exists | Own | **P0** |
| engine/assets — import | glTF (cgltf), FBX/OBJ (ufbx, ADR-0173), images (stb_image), import queue (ADR-0189) | `importers.cpp` 1253, `fbx_import.cpp` 766; `tests/assets/` 123 cases (`asset_tests` 26, `fbx_import_tests` 8, `import_queue` 4); `tests/robustness/parser_fuzz_tests.cpp` 16 cases (glTF, cooked, images, FBX binary/ASCII and OBJ since 2026-12-19) | cgltf **v1.15** (MIT) = latest tag (2025-02-09), 4 open 2026 CVEs mitigated locally; ufbx **v0.25.0** (MIT/Unlicense, bumped from v0.23.1 on 2026-12-19); stb `9600522d` (2026-11-12) → 22 commits behind incl. stb_image BMP/GIF/empty-image fixes | Usable; defensive validation (`validate_accessors()`, commit `0a6be3c`) | glTF: Draco primitives skipped (`importers.cpp:812`); no `EXT/KHR_meshopt_compression`, `KHR_texture_transform`, `KHR_texture_basisu`, `EXT_texture_webp`; unknown required extensions rejected (`:1209-1213`) | Retain intentionally (cgltf, ufbx, stb) + own validation layer | P1 |
| engine/assets — cook/cache/compression | Cooked format v15, shared cooked cache (ADR-0189/`shared_cooked_cache_dir`), BC1/BC3/BC7/ASTC4x4/ASTC6x6 codecs | `cooked.cpp`, `texture_compression.cpp`; `texture_compression_tests` 9; `gpu_texture_compression_tests` 1 | bc7enc_rdo `b9438627` (MIT/Unlicense, = upstream head, last push 2026-07-31); astcenc **5.7.1** (Apache-2.0, current) | Works, but **default `compression = "none"`** (`importers.hpp:61`) | Normal users ship uncompressed textures (~5.6 MB GPU per 1K RGBA8 map with mips; 3D template export 73 MB vpak per KNOWN_LIMITATIONS); no BC4/BC5 for normal/ORM; no KTX2/Basis | Own (pipeline) + retain codecs | **P0/P1** |
| engine/assets — streaming/residency | Async loader, LRU residency budget (ADR-0088), mip streaming, mobile auto budget | `async_loader` 6 tests; residency tests in `tests/assets` | — | Usable, basic | No virtual texturing / sampler feedback (Unreal SVT); no texture-budget warning at export | Own | P2 |
| engine/text | HarfBuzz shaping + SheenBidi bidi + stb_truetype scanline rasteriser → RGBA8 bitmap glyph atlas (ADR-0224) | `text.cpp` 749 lines; `tests/text/text_tests.cpp` 14 (incl. deterministic corrupted-font fuzz) | HarfBuzz **15.2.0** (MIT-Modern-Variant, current); SheenBidi **3.0.0** (Apache-2.0) → **v3.1.0** (2026-12-06, Unicode 18) | Usable for Latin/Cyrillic/Greek/Arabic/Bengali | No SDF/MSDF (blurry when scaled/3D); **no CJK font, no system-font fallback**; atlas RGBA8 (4× memory of R8) | Own layout/atlas, retain HarfBuzz/SheenBidi | P1 |
| engine/ui | Dear ImGui docking context rendered through VICTUS RHI (editor/debug UI); in-game UI is `engine/gameui` | `ui_context.cpp` 335, `theme.cpp` 95; `tests/render/gpu_ui_tests.cpp` (1), `tests/editor/studio_ux_tests.cpp`, `asset_store_tests.cpp` | Dear ImGui **v1.93.0-docking** `b916186e` (MIT) → **v1.93.1** (2026-11-26; 107 commits between pin and v1.93.1-docking) | Usable for editor | Editor text via ImGui's own font path (no HarfBuzz shaping/bidi in editor UI — see notes); few UI tests | Retain intentionally (ImGui) | P2 |

---

### 2. Per-component notes

#### 2.1 engine/rhi — SDL_GPU backend, and why D3D12 is not used

- **Root cause (code):** `rhi_sdl.cpp:323` sets `formats = SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL` and the device-create properties set only the SPIR-V and MSL shader booleans. SDL picks a driver whose shader formats overlap with the ones the app requests, so `direct3d12` is never a candidate. `create_shader` (~lines 599-609) tries SPIR-V, then MSL, then fails with "has no bytecode for backend". `ShaderDesc`/`ComputePipelineDesc` already have a `std::span<const uint8_t> dxil` field that is never filled. This matches ADR-0003 (`docs/TECHNOLOGY_DECISIONS.md` ~l.33-42): "D3D12 requires DXIL (not yet generated) so Windows currently uses SDL_GPU's Vulkan driver."
- **What SDL_GPU D3D12 needs:** per [SDL_CreateGPUShader](https://wiki.libsdl.org/SDL3/SDL_CreateGPUShader), DXBC/DXIL shaders must use fixed register spaces: vertex textures/samplers `t/s` space0 and uniforms `b` space1; fragment `t/s` space2 and `b` space3; samplers first, then storage textures, then storage buffers in consecutive registers (SPIR-V uses sets 0/1 vertex, 2/3 fragment). In SDL 3.4.22's [SDL_gpu_d3d12.c](https://raw.githubusercontent.com/libsdl-org/SDL/release-3.4.22/src/gpu/d3d12/SDL_gpu_d3d12.c) the device always advertises DXBC, plus DXIL if Shader Model ≥ 6.0, at feature level 11_0; the adapter is chosen with `IDXGIFactory6::EnumAdapterByGpuPreference` index 0 (no explicit WARP enumeration).
- **DXIL options evaluated:**
  1. **SPIRV-Cross HLSL backend + DXC** (recommended offline path). SPIRV-Cross is already pinned (Apache-2.0); only `SPIRV_CROSS_ENABLE_HLSL` is switched off (`VictusDependencies.cmake:412`). [DXC v1.10.2611](https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.10.2611) (2026-12-02, SM 6.10 retail) ships Linux binaries, so DXIL can be produced on the Linux build host and committed like the existing MSL/ESSL. Licence: University of Illinois/NCSA (the [Microsoft.Direct3D.DXC NuGet](https://www.nuget.org/packages/Microsoft.Direct3D.DXC) ships `LICENSE-LLVM.txt`). Since v1.8.2502 the validator hash is open source, and since v1.8.2505 the compiler always uses its internal validator, so `dxil.dll` is no longer needed for signed output (same NuGet page; see also [DXC PR #6853](https://github.com/microsoft/DirectXShaderCompiler/pull/6853)).
  2. **[SDL_shadercross](https://github.com/libsdl-org/SDL_shadercross)** (Zlib) wraps the same chain (SPIR-V → SPIRV-Cross HLSL SM6.0 → DXC → DXIL, or FXC → DXBC) and already applies SDL's register-space convention ([Moonside intro](https://moonside.games/posts/introducing-sdl-shadercross/), [docs announcement](https://discourse.libsdl.org/t/sdl-shadercross-docs-initial-shot-at-full-coverage-of-wikiheaders-friendly-documentation/70316)). Risk: no GitHub release/tag found on 2026-12-19 (latest commit `45ffcfb83004`, 2026-12-18), so it would have to be pinned by commit. It also needs a `dxcompiler` shared library at run time. Good as a reference or test oracle for the remap; either use its CLI offline or copy the remap rules (Zlib permits this, with attribution).
  3. **Mesa `spirv_to_dxil`** (MIT), which is what Godot uses. Godot's D3D12 driver (experimental since 4.3) converts SPIR-V→DXIL through Mesa NIR, with binding-remap callbacks and patchable DXIL for specialization constants ([Godot internal rendering architecture](https://docs.godotengine.org/en/stable/engine_details/architecture/internal_rendering_architecture.html), [Godot "D3D12 adventures in shaderland"](https://godotengine.org/article/d3d12-adventures-in-shaderland/)). This avoids HLSL entirely but pulls a large Mesa subtree. Too heavy for VICTUS now.
  4. **FXC/DXBC** (`d3dcompiler_47`): Windows-only proprietary OS component, SM5.1, can't run in the Linux offline pipeline. Not recommended.
- **Runtime project surface shaders** (`engine/runtime/src/surface_shader.cpp:28,60` → `shadercompiler::compile_glsl`) are a second problem. Builtins can be cooked offline, but user surface shaders are compiled at load time. Phase 1: produce DXIL at **export/cook time** on the developer machine, using a DXC that is pinned and hash-verified like the other tools. If DXIL is missing for a custom shader, keep Vulkan as the backend (no silent material loss). Phase 2: optional runtime DXC (`dxcompiler.dll`/`libdxcompiler.so`, NCSA) for editor hot-reload on D3D12.
- **Backend policy for normal users:** keep Vulkan as the Windows default (it is the tested path). Fall back to D3D12 automatically when no Vulkan ICD is present: some Windows VMs, remote desktops, and older or locked-down iGPU drivers lack one. Expose `SDL_GPU_DRIVER=direct3d12` for opt-in. **UNVERIFIED**: what share of Windows users lack a Vulkan ICD; no primary data found.
- **D3D12 WARP for Windows CI:** [Microsoft's WARP guide](https://learn.microsoft.com/en-us/windows/win32/direct3darticles/directx-warp) says WARP supports D3D12 feature levels 12_0/12_1 and appears in DXGI enumeration on systems without a GPU. A redistributable [Microsoft.Direct3D.WARP NuGet](https://www.nuget.org/packages/Microsoft.Direct3D.WARP) (1.0.23, SM 6.10) can be loaded by full path before D3D initialisation. Other projects run D3D12-on-WARP on GitHub-hosted `windows-2025` runners: wgpu's README lists "Windows/DX12 … using WARP" ([wgpu README](https://docs.rs/crate/wgpu/27.0.1/source/README.md)), its [CI workflow](https://github.com/gfx-rs/wgpu/blob/trunk/.github/workflows/ci.yml) installs pinned DXC + WARP, and the [figgy CI README](https://github.com/shim9610/figgy/blob/master/ci/README.md) documents a WARP lane. A community CI file reports WARP JIT crashes under parallel device creation (~1 in 60 runs) and runs serially ([solidcraft ci.yml](https://github.com/LLg/solidcraft-cad/blob/main/.github/workflows/ci.yml); single-project observation, UNVERIFIED in general). Whether **SDL_GPU's** adapter-0 selection lands on "Microsoft Basic Render Driver" on `windows-latest` is plausible but **UNVERIFIED**; it needs one CI experiment.
- **Vulkan on Windows CI without D3D12:** [mesa-dist-win 26.3.2](https://github.com/pal1000/mesa-dist-win/releases) (2026-12-18, MIT) ships lavapipe (`vulkan_lvp.dll` + `lvp_icd.x86_64.json`). Pointing `VK_DRIVER_FILES` at it would let the existing Vulkan GPU tests run on Windows today, independent of DXIL work ([Vulkanised 2025 lavapipe talk](https://vulkan.org/user/pages/09.events/vulkanised-2025/T5-Lucas-Fryzek-Igalia.pdf)). This is the cheapest way to run Windows rendering code in CI.
- **SDL bump:** [SDL 3.4.22](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22) (2026-12-01) fixes an 8x8 swapchain for minimised windows with the GPU API on Windows, Vulkan framebuffer lookup on resolve textures (VICTUS uses MSAA resolve), and Windows IME issues. It is a patch release and low risk.
- **Other gaps:** device loss is inferred from 30 consecutive failures, not from an API event. There are no GPU timestamp queries (SDL_GPU 3.4 exposes none, so per-pass GPU timing is impossible without a native backend). fp16 is requested through a Vulkan 1.2 features struct workaround. The in-flight frame bound is 3 (ADR-0249). Lavapipe needs a raised `vm.max_map_count`.
- **Docs inconsistency (user-facing trust issue):** `README.md:87`, `website/index.html:100`, `tools/website/build_pages.py:425`, `CITATION.cff:12` and `CHANGELOG.md:218,275` claim D3D12 rendering, but ADR-0003, `docs/PLATFORM_SUPPORT.md` and `docs/GETTING_STARTED.md` ("D3D12 is not supported yet") say otherwise. Resolved 2026-12-21: README, the website home page and Getting started now describe Direct3D 12 as opt-in and limited to the built-in shaders (CHANGELOG history left as written).
- **Ownership:** own the RHI interface and keep SDL_GPU as the backend. Writing native D3D12/Vulkan/Metal backends would mean ~3× maintenance and is unjustified while SDL_GPU covers the feature set. Licence cost: Zlib, none.
- **Milestones:**
  - (a) Builtin DXIL is generated and `--check` is green.
  - (b) `SDL_GPU_DRIVER=direct3d12` passes `victus_gpu_tests` on WARP on `windows-latest`, with golden images within the same FLIP tolerances as lavapipe.
  - (c) Windows lavapipe lane is green.
  - (d) Docs claims match the CI evidence.

#### 2.2 engine/render

- **Strengths:** a large tested surface (382 cases) with perceptual golden comparison (NVIDIA FLIP), a render graph, lightmaps via xatlas, and meshoptimizer-based LOD/optimisation.
- **Best-in-class comparison:** Godot 4.4 added ubershaders plus pipeline precompilation at load to remove first-use stutter, with monitors for pipeline compilations ([Godot pipeline compilations doc](https://docs.godotengine.org/en/stable/tutorials/performance/pipeline_compilations.html), [Godot 4.4 release](https://godotengine.org/releases/4.4/)). VICTUS has no equivalent pre-warm or stutter monitor.
- **No GPU timing:** users can't see which pass is slow, so the profiler shows CPU time only. This is blocked by SDL_GPU; document it and add CPU-side pass counters (draws, triangles, pipeline binds) as a substitute.
- **Physical GPUs:** all goldens were produced on lavapipe or a CI virtual Apple GPU. Real-driver differences (Intel/AMD/NVIDIA/Adreno/Mali) are untested; `device_class` heuristics exist but are not validated on hardware.
- **xatlas:** stale (last upstream push 2024-06-16) but stable and offline-only, with limited attack surface (inputs come from the engine's own meshes). Retain intentionally.
- **Ownership:** own (core differentiator). Third-party libraries only for maths/optimisation helpers.
- **Milestones:**
  - Pipeline pre-warm at scene load, with a test asserting zero new pipelines are created after frame 2 in the showcase scene on lavapipe.
  - CPU pass statistics exposed to the profiler.

#### 2.3 engine/shadercompiler and tools/shaders

- **Offline pipeline:** `compile_shaders.py` is reproducible: hash-checked generated output, variants `#fp16`, `#reactive`, `#shadow`/`#motion`, and reflection counts. Extending it with a DXIL column is mechanical:
  1. Run `spirv-cross --hlsl --shader-model 60` with SDL register-space remaps (or the SDL_shadercross CLI).
  2. Run `dxc -T {vs,ps,cs}_6_0 -Fo`.
  3. Emit the bytes into `builtin_shaders.cpp`.
- **Runtime compiler:** glslang is built without HLSL/optimizer and SPIRV-Cross without HLSL (`VictusDependencies.cmake:381,412`). Turning on `SPIRV_CROSS_ENABLE_HLSL` adds HLSL text generation at negligible licence cost (Apache-2.0, already accepted). DXC is still needed to get DXIL.
- **ADR-0035 risks are still open:** compilation runs on the render thread, with no disk cache and no async path. Godot ships a shader cache and pipeline precompilation (link above). Unity and Unreal both use persistent derived-data/shader caches (general knowledge; no primary source fetched, so UNVERIFIED in detail).
- **Proposed cache:** key = SHA-256(source + variant + compiler versions + options), stored under the existing `assets::shared_cooked_cache_dir()` (ADR at `TECHNOLOGY_DECISIONS.md:1853`). It needs no new dependency (SHA-256 already in core per AGENTS.md crypto rule; **UNVERIFIED** which hash helper exists — reuse the cooked-cache hasher).
- **Upstream lag:** glslang 16.6.0 → 16.7.0 (2026-12-01), SPIRV-Cross 1.4.363.0 → 1.4.370.0 (2026-12-02). Low risk; regenerate builtins and diff.
- **Alternatives considered:** [Slang v2026.24.2](https://github.com/shader-slang/slang/releases) (2026-12-18) emits SPIR-V/DXIL/MSL/WGSL from one front end. It would mean a language migration for 68 shaders plus user surface shaders, so it is **not** recommended now. Re-evaluate only if a WebGPU target is added.
- **Ownership:** own the pipeline. Retain glslang and SPIRV-Cross, and extend with DXC (NCSA, permissive; maintenance = pin + hash per release).
- **Milestones:**
  - Every builtin has DXIL whose container starts with `DXBC` magic (DXIL is in a DXBC container) and is validated by DXC's internal validator on Linux.
  - Reflection counts from the HLSL path equal the SPIR-V counts.
  - Second load of a project with surface shaders performs zero glslang invocations (cache hit counter).

#### 2.4 engine/assets — import (glTF, FBX/OBJ, images)

- **cgltf:** v1.15 is still the latest tag, dated 2025-02-09 ([cgltf releases](https://github.com/jkuhlmann/cgltf/releases)). Four 2026 CVEs (CVE-2026-75148, CVE-2026-32845, CVE-2026-112019, CVE-2026-112018) are listed in `osv_ignore` and mitigated by VICTUS's own `validate_accessors()` (commit `0a6be3c`) plus glTF fuzz cases. A third-party page claims a fix in "1.16" ([Feedly CVE-2026-32845](https://feedly.com/cve/CVE-2026-32845)), but no v1.16 tag exists on GitHub as of 2026-12-19, so that claim is **UNVERIFIED/contradicted**. Upstream master has commits after v1.15 (sparse accessor read support, KHR_meshopt parsing). Keep the local validation layer; re-check monthly.
- **ufbx:** VICTUS pins v0.23.1; upstream tagged v0.23.2 (2026-12-04), v0.24.0 (2026-12-06) and v0.25.0 (2026-12-13), including "Fix handling degenerate NURBS bases" (PR #283, branch "nurbs-oob") and a binary int-array truncation fix ([ufbx repo](https://github.com/ufbx/ufbx)). These are relevant to untrusted FBX files. **Done 2026-12-19:** bumped to v0.25.0, and `tests/robustness/parser_fuzz_tests.cpp` now mutates binary FBX, ASCII FBX and OBJ seeds.
- **stb:** the pin `9600522d` (2026-11-12) is 22 commits behind master, including "stb_image: Fix BMP dimension check", "don't allow initial code size <2 or >8 bits in GIF", "don't return success on empty image" and "Fix broken BMP height check" (2026-11-12..19). Bump: stb_image decodes user images. stb_truetype security reporting was "restricted further" on 2026-12-11. VICTUS uses only `stbtt_Rasterize` on HarfBuzz outlines (`text.cpp:20`), so font *parsing* is done by HarfBuzz, which is OSS-Fuzz-covered (general knowledge, UNVERIFIED here).
- **glTF extension coverage vs. common exporters:** the [Blender glTF exporter](https://docs.blender.org/manual/en/latest/addons/scene_gltf2.html) can emit Draco and EXT/KHR_meshopt_compression. VICTUS skips Draco primitives with a warning (`importers.cpp:812`), so users see missing meshes. It also rejects files that *require* any extension other than emissive_strength/unlit/mesh_quantization (`:1209-1213`). [EXT_meshopt_compression](https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Vendor/EXT_meshopt_compression/README.md) decodes with `meshopt_decodeVertexBuffer`/`IndexBuffer`/`IndexSequence` plus filters, all in the already-pinned [meshoptimizer](https://meshoptimizer.org/) v1.3, so it needs no new dependency. Draco needs [google/draco](https://github.com/google/draco/releases) 1.5.9 (2026-10-16, Apache-2.0), a sizeable C++ library and new parser attack surface. Consider it after meshopt.
- **Missing common extensions:** `KHR_texture_transform` (atlas/tiling from Blender), `KHR_texture_basisu`, `EXT_texture_webp`. Supported already: clearcoat, sheen, anisotropy, diffuse_transmission factors, lights_punctual.
- **Import queue** can't interrupt an in-flight import (ADR-0189), so large FBX files block cancellation.
- **Ownership:** retain cgltf, ufbx and stb intentionally (small, permissive, single-header). Own the validation and fuzz layer. Security cost: monthly advisory checks + bumps.
- **Milestones:**
  - ufbx 0.25.0 and stb head bumped, with the dependency checker clean.
  - FBX/OBJ fuzz cases added (≥10k mutated inputs, no ASan/UBSan finding).
  - A gltfpack-compressed fixture imports with the same vertex count and bounds as the uncompressed source.

#### 2.5 engine/assets — cook, cache, texture compression, streaming

- **Default is uncompressed:** `TextureImportSettings::compression` and model `texture_compression` default to `"none"` (`importers.hpp:61`, `importers.cpp:96,129`). Only the character pipeline sets `"auto"` (`engine/project/src/characters.cpp:85`). KNOWN_LIMITATIONS reports that compressing starter materials at `victus new` took ~3 min (vs 47 s total Debug), which is why it is off. The result is a 73 MB vpak for the 3D template, and a normal user never sees a budget warning.
- **Best-in-class comparison:** Godot's importer "Detect 3D" automatically switches a texture to VRAM Compressed + mipmaps once it is used in 3D, and offers Basis Universal ([Godot importing images](https://docs.godotengine.org/en/stable/tutorials/assets_pipeline/importing_images.html)). Unreal can enable streaming virtual texturing automatically above a size threshold ([Unreal SVT](https://dev.epicgames.com/documentation/unreal-engine/streaming-virtual-texturing-in-unreal-engine?lang=en-US), [VT settings](https://dev.epicgames.com/documentation/unreal-engine/virtual-texturing-settings-and-properties-in-unreal-engine?lang=en-US)).
- **Fixing the cost problem:** ship **pre-cooked compressed starter materials** in the template, or compress once into the machine-wide `shared_cooked_cache_dir()` so `victus new` doesn't recompress. Then make `"auto"` the default for textures referenced by 3D materials, and keep `"none"` for 2D/pixel-art/UI (filter = nearest or sprite usage).
- **Codecs:** BC1/BC3/BC7/ASTC4x4/ASTC6x6 only. There is no BC5 (two-channel normal maps, which BC7 handles less efficiently) or BC4 (single-channel roughness/AO), and no ETC2 (SDL_GPU 3.4 does not expose ETC2 formats, per the project docs). Adding BC4/BC5 means new RHI `Format` enums mapped to `SDL_GPU_TEXTUREFORMAT_BC4_R_UNORM`/`BC5_RG_UNORM` (exist in SDL3; **UNVERIFIED** against 3.4.20 headers in this audit) plus an encoder. bc7enc_rdo contains BC4/BC5 encoders (rgbcx), **UNVERIFIED** for the pinned commit.
- **KTX2/Basis:** [KTX-Software v4.4.2](https://github.com/KhronosGroup/KTX-Software/releases) (2025-10-04) and [basis_universal v2_50](https://github.com/BinomialLLC/basis_universal/releases) (2026-08-03) exist. Adopting them would enable `KHR_texture_basisu` and one supercompressed format for desktop and mobile. Medium-large; P2.
- **Streaming:** LRU residency + mip streaming is reasonable for the target audience. Virtual texturing is out of scope (P3).
- **Ownership:** own the cook pipeline and formats. Retain bc7enc_rdo and astcenc (permissive, current).
- **Milestones:**
  - New 3D template vpak ≤ 30 MB (from 73 MB), with GPU texture bytes for the showcase scene reduced ≥ 3×.
  - `victus new` ≤ +5 s versus today, using the pre-cooked/cached path.
  - Export prints a warning when uncompressed textures exceed a budget.

#### 2.6 engine/text

- **Design:** HarfBuzz 15.2.0 (current) handles shaping, SheenBidi handles bidi, and stb_truetype rasterises into an RGBA8 glyph atlas (256²→2048²). There are 14 tests, including corrupted-font fuzz.
- **Best-in-class comparison:** Unity TextMeshPro recommends SDF atlases because they stay crisp under scaling/transforms and support outlines and shadows in-shader ([TMP font assets](https://docs.unity3d.com/Packages/com.unity.textmeshpro@3.2/manual/FontAssets.html), [About SDF fonts](https://docs.unity3d.com/Packages/com.unity.ugui@7.0/manual/TextMeshPro/FontAssetsSDF.html)). Godot offers MSDF font rendering and **system font fallback** ([Godot using fonts](https://docs.godotengine.org/en/stable/tutorials/ui/gui_using_fonts.html), [ResourceImporterDynamicFont](https://docs.godotengine.org/en/stable/classes/class_resourceimporterdynamicfont.html)). [msdf-atlas-gen v1.4](https://github.com/Chlumsky/msdf-atlas-gen/releases) (2026-03-05, MIT) is the reference MSDF generator.
- **Gaps:**
  - No CJK font is bundled and there is no system fallback, so Chinese/Japanese/Korean players see tofu boxes. This is a major blocker for normal users.
  - No SDF, so world-space and zoomed text is blurry.
  - The RGBA8 atlas uses 4× the memory of an R8 coverage atlas.
  - No IME composition window or touch selection handles (shared with gameui).
- **SheenBidi** 3.0.0 → [v3.1.0](https://github.com/Tehreer/SheenBidi/releases) (2026-12-06, Unicode 18, uniform run iterator; API change, so check call sites).
- **Ownership:** own layout and atlas. Retain HarfBuzz and SheenBidi intentionally. A single-channel SDF can be generated from stbtt outlines VICTUS already has; it needs no new dependency (stb_truetype has `stbtt_GetGlyphSDF`, but VICTUS rasterises HarfBuzz outlines, so it would need its own SDF from coverage or outlines; MSDF via msdf-atlas-gen is optional).
- **Milestones:**
  - A CJK sample string renders without .notdef glyphs, via an optional fallback font or a system font (fontconfig on Linux, DirectWrite/CoreText enumeration elsewhere).
  - SDF mode: at 4× magnification, edge FLIP error is lower than the bitmap mode in a golden test on lavapipe.

#### 2.7 engine/ui (Dear ImGui)

- **Design:** ImGui docking context rendered through the VICTUS RHI for editor and debug UI. In-game UI lives in `engine/gameui` (outside this module; it uses ImGui vector rasterisation).
- **Upstream:** [Dear ImGui v1.93.1](https://github.com/ocornut/imgui/releases) (2026-11-26) is a maintenance release; there are 107 commits between the pin `b916186e` and `v1.93.1-docking`. Bump with a quick editor smoke test.
- **Best-in-class comparison:** editor UIs in Godot (own Control nodes) and Unity (UI Toolkit) shape text and support RTL and CJK. ImGui does not use HarfBuzz, so complex scripts in editor labels and asset names are not shaped (general ImGui limitation; **UNVERIFIED** whether VICTUS patches this). For non-English normal users, editor asset names in Arabic, Bengali or CJK may render incorrectly.
- **Testing:** only `gpu_ui_tests.cpp` (1 case) plus editor UX tests. Add a golden image of the default theme at 100% and 200% DPI.
- **Ownership:** retain intentionally (MIT, widely used, cheap). [RmlUi 6.3](https://github.com/mikke89/RmlUi/releases) (2026-08-22, MIT) is a possible future HTML/CSS-style option for in-game UI. Not recommended for the editor.
- **Milestones:**
  - ImGui bumped.
  - DPI golden tests added.
  - Editor font atlas includes the same fallback chain as engine/text for asset names.

---

### 3. Top 10 implementable improvements (ranked by impact on NORMAL users)

Every item is verifiable on Linux with no physical GPU (lavapipe), except where Windows CI is explicitly named.

#### 1. Generate DXIL for built-in shaders and enable SDL_GPU's D3D12 driver — Size **L** (split into M+M)
- **Why:** Windows machines without a Vulkan driver currently cannot render at all. D3D12 is the native Windows API, and the docs already promise it in several places.
- **Change:**
  - `tools/shaders/compile_shaders.py`: add a DXIL stage. SPIR-V → `spirv-cross --hlsl --shader-model 60` with SDL register-space remaps (vertex t/s space0, b space1; fragment t/s space2, b space3; samplers→storage textures→storage buffers) → `dxc -T vs_6_0|ps_6_0|cs_6_0`. Pin the DXC Linux release (v1.10.2611 or ADR-named v1.9.2609) with SHA-256 in `tools/deps/dependencies.json`. Emit a `dxil` array per shader in `engine/render/generated/builtin_shaders.cpp`.
  - `engine/rhi/src/rhi_sdl.cpp` ~l.323 and the property setup: add `SDL_GPU_SHADERFORMAT_DXIL` and `SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXIL_BOOLEAN`. In `create_shader` (~599-609) and the compute path, pass `desc.dxil` when the backend is D3D12.
  - Backend selection: Vulkan first on Windows, D3D12 as automatic fallback.
  - Phase 2: DXIL for project surface shaders at export time (`engine/runtime/src/surface_shader.cpp`, export pipeline). Keep Vulkan when they are missing.
- **Verify (Linux):**
  - `compile_shaders.py --check` passes.
  - A new doctest asserts every builtin has non-empty DXIL beginning with container magic `DXBC`.
  - `dxc`'s internal validator runs during generation (a failure aborts the build).
  - Resource counts reflected from the HLSL step equal the SPIR-V reflection.
- **Verify (Windows CI):** see item 2.

#### 2. Run GPU tests on Windows CI (lavapipe now, D3D12 WARP after item 1) — Size **S/M**
- **Change:** `.github/workflows/ci.yml` windows job.
  1. Download [mesa-dist-win 26.3.2](https://github.com/pal1000/mesa-dist-win/releases) with a pinned hash and set `VK_DRIVER_FILES` to `lvp_icd.x86_64.json`. Run `victus_gpu_tests` with `VICTUS_REQUIRE_GPU=1`.
  2. Add a second step with `SDL_GPU_DRIVER=direct3d12` on WARP (optionally the pinned [Microsoft.Direct3D.WARP](https://www.nuget.org/packages/Microsoft.Direct3D.WARP) DLL). Run serially, given reported WARP JIT flakiness under parallel device creation.
  3. Update `docs/PLATFORM_SUPPORT.md` ("Skipped: no Vulkan device on CI runners").
- **Verify:** CI logs print the adapter name (`llvmpipe` / `Microsoft Basic Render Driver`; `device_class_tests.cpp:64` already knows the latter). Goldens pass with the existing FLIP thresholds. Whether SDL selects WARP as adapter 0 is UNVERIFIED and is the first thing this job proves.

#### 3. Compressed textures by default for 3D materials, without slowing `victus new` — Size **M**
- **Change:**
  - `engine/assets/include/victus/assets/importers.hpp:61` and `importers.cpp:96,129`: add a usage-aware `"auto"` default. BC7 desktop / ASTC 4x4 mobile for textures referenced by 3D materials; `"none"` for sprites, UI and nearest-filtered textures (Godot "Detect 3D" behaviour).
  - Ship pre-cooked compressed starter materials in `engine/project/src/templates.cpp` assets, or seed `shared_cooked_cache_dir()`.
  - Add an export warning when uncompressed GPU texture bytes exceed a threshold.
- **Verify (lavapipe supports BC):**
  - An asset test asserts the format chosen per usage.
  - The existing `gpu_texture_compression_tests` path renders BC7 starter materials.
  - Template export size is measured in a test (target ≤ 30 MB from 73 MB).
  - `victus new` wall time is logged in CI (target ≤ +5 s).

#### 4. Import meshopt-compressed glTF and `KHR_texture_transform` — Size **S/M**
- **Change:** `engine/assets/src/importers.cpp`.
  - Accept `EXT_meshopt_compression`/`KHR_meshopt_compression` in the required-extensions list (~l.1209-1213). Decode the buffer views with the pinned meshoptimizer `meshopt_decodeVertexBuffer`/`meshopt_decodeIndexBuffer`/`meshopt_decodeIndexSequence` plus filters before accessor validation (`validate_accessors()` must run on the decoded data).
  - Map `KHR_texture_transform` offset/scale/rotation into the material UV transform. Add a renderer uniform if one is missing; **UNVERIFIED** whether a UV transform exists.
- **Verify:**
  - Fixtures in `tests/fixtures` produced by gltfpack (`-cc`) and by Blender.
  - Tests assert equal vertex/index counts and AABB versus the uncompressed source.
  - The fuzz harness gains a meshopt-compressed seed.

#### 5. Dependency refresh with security relevance — Size **S** each (one PR per dependency)
- **Order:**
  1. ufbx v0.23.1→**v0.25.0** (NURBS OOB fix).
  2. stb `9600522d`→master (BMP/GIF/empty-image decode fixes).
  3. SDL 3.4.20→**3.4.22** (Windows GPU swapchain, Vulkan resolve-framebuffer fix).
  4. glslang 16.7.0.
  5. SPIRV-Cross vulkan-sdk-1.4.370.0 (regenerate builtins).
  6. Dear ImGui 1.93.1.
  7. SheenBidi 3.1.0 (API change; check `text.cpp` call sites).
- **Change:** `cmake/VictusDependencies.cmake`, `tools/deps/dependencies.json`, `docs/THIRD_PARTY_AND_LICENSES.md`.
- **Verify:** dependency hash check, `compile_shaders.py --check` after regeneration, the full test suite on lavapipe, plus the GLES run.

#### 6. Fuzz FBX/OBJ import (ufbx path) — Size **S**
- **Change:** `tests/robustness/parser_fuzz_tests.cpp`: add cases mirroring the glTF case that mutate a small binary FBX, an ASCII FBX and an OBJ fixture, then call the `fbx_import.cpp` entry points. Also run the import queue's cancellation path.
- **Verify:** an ASan/UBSan Linux build runs N≥10k deterministic mutations with no findings. No GPU is needed.

#### 7. Disk shader cache and off-render-thread compile for surface shaders — Size **M**
- **Change:**
  - `engine/shadercompiler/src/shader_compiler.cpp`: add `compile_glsl_cached()` keyed by a hash of source + variant + options + glslang/SPIRV-Cross versions, stored under `assets::shared_cooked_cache_dir()`.
  - `engine/runtime/src/surface_shader.cpp:28,60`: call it from the async loader job instead of the render thread. Closes the ADR-0035 risks.
- **Verify (lavapipe):**
  - A test loads a project with N surface shaders twice; the second load reports a cache-hit count of N and zero glslang calls.
  - A corrupted cache file falls back to recompiling (robustness test).
  - Frame-time spikes are measured in `tests/perf`.

#### 8. CJK and system-font fallback for text — Size **M**
- **Change:**
  - `engine/text/src/text.cpp` and font registry: add a fallback chain. Bundled optional Noto Sans CJK subset as a downloadable or opt-in asset (size trade-off), plus system font lookup (fontconfig on Linux; platform APIs elsewhere) behind a setting, like Godot's system fallback.
  - Reuse the chain in the ImGui font atlas (`engine/ui/src/ui_context.cpp`) for editor asset names.
- **Verify (Linux headless):** a test shapes "你好 / こんにちは / 안녕하세요" and asserts no glyph id 0 when a CJK font is available. A golden image on lavapipe.

#### 9. SDF text mode and an R8 glyph atlas — Size **M**
- **Change:** `engine/text` atlas: store coverage as R8 (4× less memory). Add an SDF generation option (per-glyph distance transform of the rasterised coverage, or msdf-atlas-gen MIT as an optional dependency). Add an SDF text shader in `engine/render/shaders` plus regeneration.
- **Verify:** a golden test at 1× and 4× scale on lavapipe, with FLIP error at 4× lower than bitmap mode. An atlas-bytes test shows the R8 reduction.

#### 10. Make docs and claims match reality, and add BC4/BC5 for normal/ORM maps — Size **S** (docs) + **M** (codecs)
- **Docs:** fix the D3D12 claims in `README.md:87`, `website/index.html:100`, `tools/website/build_pages.py:425`, `CITATION.cff:12` and `CHANGELOG.md:218,275`. They should say "Windows uses Vulkan; D3D12 planned (ADR-0003)" until item 1 lands.
  - Verify with a grep-based docs test (`tests/tools`) that fails if "D3D12" is claimed while the generated table has no DXIL.
- **Codecs:** add RHI formats BC4/BC5 (`engine/rhi/include/.../rhi.hpp`, `rhi_sdl.cpp` format map, GLES via `GL_EXT_texture_compression_rgtc`) and encoders in `texture_compression.cpp` (bc7enc_rdo's rgbcx if present at the pin, UNVERIFIED). Use BC5 for normal maps under `"auto"`.
  - Verify with codec round-trip PSNR tests in `texture_compression_tests` and a lavapipe render of a BC5 normal-mapped sphere against the RGBA8 golden.

---

### 4. Summary of upstream status (checked 2026-12-19)

| Dependency | VICTUS pin | Latest upstream (date) | Status |
|---|---|---|---|
| SDL3 | 3.4.20 | [3.4.22](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22) (2026-12-01) | Behind (GPU/IME fixes) |
| glslang | 16.6.0 | [16.7.0](https://github.com/KhronosGroup/glslang/releases) (2026-12-01) | Behind |
| SPIRV-Cross | vulkan-sdk-1.4.363.0 | [vulkan-sdk-1.4.370.0](https://github.com/KhronosGroup/SPIRV-Cross/tags) (2026-12-02) | Behind |
| DXC (planned) | none | [v1.10.2611](https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.10.2611) (2026-12-02) | Not integrated |
| SDL_shadercross (candidate) | none | commit `45ffcfb83004` (2026-12-18), no tags | No release yet |
| cgltf | v1.15 | [v1.15](https://github.com/jkuhlmann/cgltf/releases) (2025-02-09) | Current tag; 4 CVEs mitigated locally; "1.16 fix" claim UNVERIFIED |
| ufbx | v0.25.0 | [v0.25.0](https://github.com/ufbx/ufbx) (2026-12-13) | Current (bumped 2026-12-19) |
| stb | `21866938` (2026-12-11) | master (2026-12-11) | Current (bumped 2026-12-19) |
| meshoptimizer | v1.3 | v1.3 (2026-09-25) | Current |
| astcenc | 5.7.1 | 5.7.1 | Current |
| bc7enc_rdo | `b9438627` | same (2026-07-31) | Current (no releases) |
| xatlas | `f700c779` | same (last push 2024-06-16) | Stale upstream, retained |
| NVIDIA FLIP | `d3ab02a4` | main +2 commits | Slightly behind (test-only) |
| HarfBuzz | 15.2.0 | 15.2.0 | Current |
| SheenBidi | 3.0.0 | [v3.1.0](https://github.com/Tehreer/SheenBidi/releases) (2026-12-06) | Behind (API change) |
| Dear ImGui | v1.93.0-docking | [v1.93.1](https://github.com/ocornut/imgui/releases) (2026-11-26) | Behind (maintenance) |
| Mesa lavapipe (CI only) | distro package | mesa-dist-win [26.3.2](https://github.com/pal1000/mesa-dist-win/releases) for Windows (2026-12-18) | Candidate for Windows CI |

## Workstream: Characters, simulation and media

- **Date / access date for every URL below:** 2026-12-19
- **Repository baseline:** the read-only working tree (ownership doc baseline `2c6d16a7`, KNOWN_LIMITATIONS baseline `203dbfd`). No files in the repo were modified, nothing was built or run.
- **Model / tools used:** the session's default model with web search and fetch tools; plus read-only shell (`rg`, `gh api` for upstream release/compare metadata, `curl` to the OSV.dev query API). No benchmarks, builds, GPU or device runs were performed for this note; every performance statement is either quoted from VICTUS docs/tests or marked **unverified**.
- **Scope:** `engine/human`, `groom`, `animation`, `physics` (Jolt, Box2D), `navigation` (Recast/Detour), `ai`, `gameplay`, `traffic`, `world`, `procgen`, `terrain`, `tilemap`, `particles`, `audio` (miniaudio, stb_vorbis), `sequencer`, `net` (ENet, Monocypher).
- **Evidence conventions:** "tests" = doctest `TEST_CASE` count under `tests/<module>/` (counted with `rg -c TEST_CASE`); names quoted are real test names. "Studio" = presence in `editor/src/*.cpp`. "Unverified" = not checked against code/tests/primary source.

---

### 1. Ownership matrix

Upstream status gathered with `gh api repos/<owner>/<repo>/releases|tags|compare` and the OSV.dev `GIT` ecosystem query on 2026-12-19.

| Component | Purpose | Implemented & tested (evidence) | Key deps (pinned → licence → latest upstream) | Maturity (KNOWN_LIMITATIONS) | Biggest gap vs best-in-class | Ownership decision | Priority |
|---|---|---|---|---|---|---|---|
| human (MIMIC) | Parametric human generator (macro + detail modifiers, `.mhm`, rig to VICTUS Humanoid, ARKit shapes) | 1485 LOC; 10 tests in `tests/human/human_tests.cpp`, `rig_tests.cpp` ("macro weights follow MakeHuman's breakpoints", ".mhm round trip", "rig_human builds the VICTUS Humanoid like the character pipeline", "hm08 humans from the vendored MakeHuman library"); CLI `victus human`; **no scene component, no Studio panel** (no `Human*Component` in public header; no editor file references `engine/human`) | MakeHuman assets commit `a8bc2d54` (CC0-1.0), Faceunits01 (CC0, SHA-256 pinned), libdeflate 1.27 (MIT) → latest v1.27 (2026-12-01), current | Experimental | No in-editor creator; untextured skin/eyes, no LODs, no teeth/tongue, no clothing/hair from `.mhm`; MetaHuman Creator has full in-tool authoring, LODs and groom | **Own** (topology, phenotype model, rig, Studio workbench); retain MakeHuman import as optional compatibility path | P1 |
| groom | Strand hair: growth, interpolation, LOD, `.vgroom`, guide sim, strand render | 1404 LOC; 27 tests (`groom_tests.cpp`, `groom_sim_tests.cpp`, `groom_component_tests.cpp`: "LOD keeps an even prefix…", ".vgroom round trips and cooks identical strands", "deforming a full scalp stays within a frame budget"); GPU test "gpu strands" (per KNOWN_LIMITATIONS) | none external | Experimental | Grows on procedural head, not the character mesh; CPU-built strand points per frame; no self-collision, no Studio groom panel, no card/mesh fallback generation; UE groom has GPU sim/interp, cards+meshes LOD, DCC Alembic import | **Own** | P2 |
| animation | Clips, skinning, `.vanim` state machines, blend spaces, IK, foot placement, retarget, motion matching, eyes, expression, lipsync, spring bones, crowds, sprite anim | 11169 LOC; 129 tests across 16 files (`motion_matching_tests.cpp`, `retarget_tests.cpp`, `ik_tests.cpp`, `foot_placement_tests.cpp`, `lipsync_tests.cpp`, `layer_tests.cpp`, `event_tests.cpp`…); `benchmarks/animation_bench.cpp`; Studio `animation_panel.cpp`, `foot_tools.cpp`, `skeleton_tools.cpp` | none external for runtime (glTF via cgltf 1.15 with 4 open advisories mitigated; FBX via ufbx 0.23.1 — owned by asset workstream) | Usable (MM Experimental) | No bone-map/retarget editor and no humanoid pose correction; markers not imported from glTF/FBX; no sync markers; CPU morphs; Godot has BoneMap/SkeletonProfile retargeting at import, UE has IK Retargeter and Pose Search | **Own** | P1 |
| physics 3D | Rigid bodies, CCT, joints, ragdolls, vehicles, cloth, destruction, buoyancy, heightfields | `jolt_world.cpp` etc., 7451 LOC; 106 tests (`physics_tests.cpp`, `ragdoll_tests.cpp`, `vehicle_tests.cpp`, `cloth_tests.cpp`, `destruction_tests.cpp`, `mesh_collider_tests.cpp`, `water_buoyancy_tests.cpp`); `benchmarks/physics_bench.cpp`; Studio `ragdoll_tools.cpp`, `vehicle_tools.cpp`; Luau `physics` lib (48 bound fields in `bind_physics.cpp`). Public header mentions Jolt only in comments; no Jolt types in API | Jolt **v5.7.0** (MIT, SHA-256 pinned) → latest **v5.7.0 (2026-11-14)**, current; master 46 commits ahead; no OSV entries | Usable | **No render interpolation of fixed-step bodies** (`gameplay::FrameTime` has no alpha; no "interpolat" hits in `engine/physics`/`engine/runtime`) → visible jitter at refresh ≠ 60 Hz; no convex decomposition | **Own interface + retain backend** | P0 (interpolation) |
| physics 2D | Box2D bodies, colliders (poly ≤256 pts, chain), joints, CCT 2D, tilemap colliders | `box2d_world.cpp`, `polygon.cpp`; tests `polygon_chain_2d_tests.cpp`, `character_joint_2d_tests.cpp` | Box2D **v3.2.0** (MIT) → latest **v3.2.0 (2026-10-19)**, current; no OSV entries | Usable | No 2D ragdolls/buoyancy/occlusion; same interpolation gap; tilemap edge outlines retrace whole map on edit | **Own interface + retain backend** | P1 |
| navigation | Recast navmesh (tiled), Detour queries, DetourCrowd agents, NavLinks | 1753 LOC (`navigation.cpp`); 17 tests ("large levels build tiled navmeshes and rebuild only touched tiles", "height-field holes are not walkable…", "agents avoid each other"); `benchmarks/navigation_bench.cpp`; Luau `nav` lib | Recast & Detour **v1.6.0** (zlib) → latest release **v1.6.0 (2023-05-21)**, but `main` is **367 commits ahead** incl. "Fix crash on large-scale navmesh generation (assert triggered) (#796)" (2026-02-27); no OSV entries | Usable | **No 2D navigation at all** (no 2D/grid/tilemap path in `navigation.hpp`; Godot has `NavigationRegion2D/Agent2D`, GDevelop grid pathfinding); no DetourTileCache obstacles; NavLinks straight-line, no anim hook | **Own interface + retain backend** (+ own 2D grid/A*) | P0 (2D nav) |
| ai | Behaviour trees, blackboard, perception, Luau tasks, debugger | 1427 LOC; 8 tests (`ai_tests.cpp`: "perception sees teams in the cone, respects walls and memory, and hears noises", "simulation LOD ticks far trees less often…"); Studio `bt_editor.cpp`, `bt_document.cpp`, `ai_debugger.cpp` | none | Usable | No environment queries (UE EQS), no utility AI / state-machine alternative, only 8 tests | **Own** | P2 |
| gameplay | Simulation loop/phases, behaviours, dialogue `.vdlg`, save, input map, water, capture, sim LOD | 5950 LOC; 31 tests in `tests/gameplay` (dialogue ×~14, schedule, post volume, line renderer) + save/capture tests elsewhere (unverified count) | zstd (saves; owned by core workstream) | Usable | Fixed-step loop has no interpolation alpha (see physics); no general interactable component; no dialogue graph view | **Own** | P0 (alpha in `FrameTime`) |
| traffic | Lane graph, IDM/MOBIL cars, signals, routing | 1866 LOC; 17 tests ("2,000 agents on a 10x10 grid (measurement)", "routed cars avoid a blocked road…") | none | Experimental | No Studio road editor or lane overlay; split-phase signals only; SUMO/UE ZoneGraph have authored lanes, turn lanes, richer junction control | **Own** | P3 |
| world | `.vworld` cell streaming, additive load, prefetch, memory pressure | 884 LOC; 14 tests ("streamer stays consistent under teleports, fast movement and memory pressure", "partition_scene splits root subtrees into grid cells") | none | (inside "Scene and serialization": Usable) | No Studio world view, no data layers, no nav-tile streaming with cells; UE World Partition auto-grids, has data layers and editor minimap | **Own** | P2 |
| procgen | Procedural city (roads/lots/buildings/peds) and trees | 1920 LOC; 10 tests (`city_tests.cpp` "generation time", "zebra crossings link…"; `tree_tests.cpp`) | none | Experimental | Not a general PCG graph; city only previews in Play; UE PCG is a node graph with editor preview | **Own** | P3 |
| terrain | Heightfield LOD chunks, sculpt/paint, holes, foliage scatter, collision, navmesh | 1900 LOC; 14 tests (".vterrain round trip and corrupt input rejection", "holes cut the mesh, collision…"); Studio `terrain_tools.cpp`; Luau `terrain.*` (8 binds) | Jolt heightfield (above) | Experimental | Single-layer surface; foliage is one MeshRenderer per species, no impostors; no erosion/heightmap import pipeline UI (unverified); UE Landscape, Godot Terrain3D (addon) have layered materials, larger worlds | **Own** | P2 |
| tilemap | Grid tilemaps, autotile terrains, colliders | 836 LOC; 9 tests ("terrain painting picks tiles from neighbour masks", "edge outlines collide outside solids and inside rooms"); Studio `tilemaps.cpp`, `sprite_sheets.cpp` | none | (2D rendering: Usable) | Square grid only (no `hex`/`isometric` in `tilemap.hpp`), no animated tiles, no packed atlases, no navigation; Godot TileSet supports `TILE_SHAPE_ISOMETRIC`/`HEXAGON` | **Own** | P1 |
| particles | CPU+GPU emitters, trails, collisions, sub-emitters, mesh particles, lights, 20 presets | 2829 LOC; 51 tests (`particles_tests.cpp`, `particle_physics_tests.cpp`); `benchmarks/particles_bench.cpp`; Studio: presets menu in `panels.cpp:1511`, inspector fields only | none | Experimental | No curve/graph authoring (Niagara, VFX Graph, Godot process material); presets use a soft disc (no smoke/flame flipbooks ship); 3D-only GPU emitters | **Own** | P1 |
| audio | miniaudio playback, 6 fixed buses, 3D, streaming, reverb, ducking, binaural, mic, occlusion | 3012 LOC; 47 tests (`audio_tests.cpp`, `reverb_tests.cpp`, `binaural_tests.cpp`, `acoustics_tests.cpp`, `voice_fx_tests.cpp`, `microphone_tests.cpp`); `benchmarks/audio_bench.cpp`; Luau `audio` (22 binds) | miniaudio **0.11.26** (Unlicense/MIT-0) → latest **0.11.26 (2026-10-31)**, current; OSV: CVE-2024-41147 (dr_flac, v0.11.21) and CVE-2026-150624 (dr_wav, "up to 0.11.25") — both predate the pin; stb_vorbis v1.22 patched at configure time | Usable | `enum class Bus {Master, Music, Sfx, Ui, Ambient, Voice}` is fixed — no user buses, no per-bus effect chains, no mixer UI, no interactive music/crossfade; Store sounds can't be auditioned | **Own interface + retain backend** | P1 |
| sequencer | `.vseq` tracks, events, property/camera/anim/audio tracks, curve editor | 1850 LOC; 15 tests ("camera cuts switch the primary camera and restore it", "bezier segments follow key slopes…"); Studio `sequencer_panel.cpp` (1732 LOC) | none | Experimental | No render/video export (UE Movie Render Queue, Unity Recorder), no multi-key select | **Own** | P2 |
| net | Authoritative server, prediction, interpolation, delta snapshots, lag comp, encryption | 4248 LOC; 38 tests (`net_tests.cpp`: "malformed and abusive client traffic is dropped, then kicked", "two clients over a lossy, delayed link play together"); Studio `network_panel.cpp`; Luau `net` (14 binds) | ENet **v1.3.18** (MIT; tag commit 2024-04-15) → **no newer tag; `master` has 17 unreleased commits** incl. "Fix undefined behaviour with signed left shift in fragment calculations", "add some safety checks to enet_packet_resize", "fragment fixes", "bound totalWaitingData decrement" (2024-06 → 2026-06); Monocypher **4.0.2** (CC0/BSD-2) → **4.0.3 (2026-06-15) "Fixed timing leak vulnerability in EdDSA/Ed25519 signatures"** — VICTUS is behind | Experimental | **Custom "NX-style" handshake (ADR-0028, `engine/net/src/secure.cpp`) is a homegrown protocol** — conflicts with AGENTS.md guardrail; no NAT traversal/relay/lobby (GameNetworkingSockets has both) | **Own interface + retain backend**; crypto protocol → replace with vetted spec implementation after review | P0 (deps + protocol review) |

---

### 2. Per-component notes

#### 2.1 human (MIMIC / MakeHuman)
- **Code:** `engine/human/include/victus/human/human.hpp` only; generation is exposed as functions (`assets::build_human_model`, CLI `victus human`). No ECS component, no Luau binding found (`rg` over `engine/script/src` shows no `human` lib), no Studio file referencing it.
- **Data coupling:** hm08 topology, `modeling_modifiers.json` names, `.mhskel`/`.mhw` rig data are the internal contract today (`third_party/makehuman/*`, 1034 gzip assets).
- **Best-in-class:** MetaHuman Creator provides an in-tool parametric/blend creation workflow with LODs, groom and rig ([MetaHuman Creator docs](https://dev.epicgames.com/documentation/metahuman/metahuman-creator?lang=en-US)). Godot/Unity have no first-party human generator — this is a genuine VICTUS differentiator for non-expert users.
- **Quality gaps:** untextured skin/eyes, no LOD chain, no teeth/tongue meshes, `.mhm` clothes/hair/eyebrow proxies ignored, genital modifiers ignored (KNOWN_LIMITATIONS).
- **Tests:** 10 cases are mostly format/maths; there is no deformation-quality or per-pose regression test (e.g. volume loss at elbows) — gap.
- **Performance:** generation time not benchmarked (no `human` entry in `benchmarks/`). Unverified.
- **Ownership:** Own. Licence cost of current path is low (CC0 assets; AGPL app code not used). Strategic cost is high coupling. Keep libdeflate (current, MIT).
- **Milestones:** (M1) `HumanComponent` storing VICTUS-named parameters (not MakeHuman names) + cooked mesh cache keyed by parameter hash; acceptance: scene round-trip test, regeneration < 1 s at -O2 on the 2-vCPU VM (to be measured). (M2) Studio "Character" panel with sliders + presets + undo; acceptance: editor test creates/edits/saves a human. (M3) original-topology vertical slice per ownership doc §2.

#### 2.2 groom
- **Code:** `groom.hpp`, `simulation.hpp`, `component.hpp`; runtime rendering in `engine/runtime/src/groom_rendering.cpp`.
- **Best-in-class:** UE groom: strands imported from DCC (Alembic), GPU interpolation, strands/cards/meshes LOD representations, Niagara-based simulation ([UE Hair Rendering and Simulation](https://dev.epicgames.com/documentation/en-us/unreal-engine/hair-rendering-and-simulation-in-unreal-engine)).
- **Gaps:** grows only on a procedural head (`GroomComponent` head masks), not on MIMIC mesh → cannot be used on real characters; CPU strand rebuild each frame; needs TAA to converge; no self-collision; shipped characters still use cards.
- **Performance:** a frame-budget test exists ("deforming a full scalp stays within a frame budget"); GPU cost unmeasured (no GPU timestamps in SDL_GPU, per KNOWN_LIMITATIONS).
- **Ownership:** Own (differentiating, no dependency).
- **Milestones:** (M1) grow on an arbitrary skinned mesh + UV mask texture; acceptance: test that roots stay within ε of the deformed MIMIC scalp across a clip. (M2) auto-generate hair cards LOD from strands for Low tier; acceptance: lavapipe golden image at Low/High. (M3) move interpolation to compute; acceptance: CPU time per frame drops ≥ 50 % in `groom` bench (to add).

#### 2.3 animation
- **Code breadth:** 15 public headers incl. `motion_matching.hpp`, `retarget.hpp`, `ik.hpp`, `foot_placement.hpp`, `lipsync.hpp`, `crowd.hpp`, `sprite.hpp`. 129 tests — the best-tested module in this workstream.
- **Best-in-class:** UE Motion Matching (Pose Search database query) ([UE docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/motion-matching-in-unreal-engine)); Learned Motion Matching paper (Holden et al., SIGGRAPH 2020, [ACM DOI](https://dl.acm.org/doi/10.1145/3386569.3392440)); UE IK Retargeter ([docs](https://dev.epicgames.com/documentation/unreal-engine/ik-rig-animation-retargeting-in-unreal-engine?lang=en-US)); Godot import-time retargeting with BoneMap + SkeletonProfile ([Godot docs](https://docs.godotengine.org/en/stable/tutorials/assets_pipeline/retargeting_3d_skeletons.html)); UE sync groups/markers ([docs](https://dev.epicgames.com/documentation/unreal-engine/animation-sync-groups-in-unreal-engine?lang=en-US)); Godot AnimationTree ([docs](https://docs.godotengine.org/en/stable/tutorials/animation/animation_tree.html)).
- **Gaps that hit normal users most:** (a) importing a Mixamo/third-party FBX and retargeting relies on bone-name matching with no bone-map editor or pose correction (A-pose vs T-pose); (b) clip markers (footsteps) are not read from glTF/FBX; (c) no Studio marker editor; (d) layer masks have no bone picker.
- **Quality:** morph targets are CPU per entity with position/normal only; retargeting skips morphs.
- **Performance:** `benchmarks/animation_bench.cpp` exists; numbers not re-run here.
- **Ownership:** Own. No third-party runtime; keep cgltf/ufbx in asset pipeline.
- **Milestones:** (M1) humanoid bone-map auto-detection with confidence + editable map stored in `.meta`; acceptance: tests retarget a Mixamo-named and a Blender Rigify-named skeleton fixture onto VICTUS Humanoid with ≤ 2° rest-pose error after pose correction. (M2) glTF `extras`/FBX take markers import; acceptance: round-trip fixture test.

#### 2.4 physics (Jolt 3D, Box2D 2D)
- **API isolation:** good — `physics.hpp` exposes VICTUS components (`RigidBodyComponent`, `ColliderComponent`, `RagdollComponent`, `ClothComponent`, `VehicleComponent`, 2D equivalents) and only names Jolt in comments; Jolt/Box2D types confined to `src/jolt_world.cpp`/`box2d_world.cpp`. Exit path exists in principle.
- **Upstream health:** Jolt v5.7.0 is the latest release ([releases](https://github.com/jrouwe/JoltPhysics/releases)); Box2D v3.2.0 is latest ([releases](https://github.com/erincatto/box2d/releases), notes list native task system, large worlds, recording/replay, dynamic character mover). Both actively pushed (Dec 2026). No OSV advisories.
- **Godot comparison:** Godot ships Jolt as an alternative 3D backend since 4.4 ([Godot: Using Jolt Physics](https://docs.godotengine.org/en/stable/tutorials/physics/using_jolt_physics.html)) — independent validation of the backend choice.
- **Critical gap: physics interpolation.** `gameplay::Simulation` runs `FixedUpdate` at `fixed_dt` (default 1/60) with an accumulator but `FrameTime` holds only `time/dt/frame`; no interpolation alpha or previous-transform storage was found (`rg -i interpolat engine/physics engine/runtime/src` → no hits). Godot documents exactly this jitter problem and solves it with physics interpolation ([Godot physics interpolation intro](https://docs.godotengine.org/en/stable/tutorials/physics/interpolation/physics_interpolation_introduction.html)). On 120/144 Hz monitors bodies and characters will visibly stutter. (Severity inferred from code, not observed on a display — unverified visually.)
- **Other gaps:** no convex decomposition (dynamic mesh colliders use hull); ragdolls not networked; vehicles 3D wheeled only; chatter for motor frequencies > ~6 Hz.
- **Performance:** `benchmarks/physics_bench.cpp` exists; AVX/AVX2 disabled for portability (`cmake/VictusDependencies.cmake` line 74) — a measurable throughput cost on modern x86 (unmeasured).
- **Ownership:** Own interface + retain Jolt and Box2D. Replacement would be disproportionate; both MIT, single maintainers each (bus-factor risk; trigger reconsideration if releases stop for > 18 months).
- **Milestones:** (M1) physics interpolation (see Top-10 #1). (M2) optional AVX2 dispatch build of Jolt measured in `physics_bench`; acceptance: ≥ 10 % step-time gain or drop the idea. (M3) V-HACD-style convex decomposition at import (would add a dependency → ADR).

#### 2.5 navigation (Recast/Detour)
- **Code:** single `navigation.cpp`; components `NavMeshSurfaceComponent`, `NavAgentComponent`, `NavLinkComponent` (no Recast types in the header — good isolation).
- **Upstream:** v1.6.0 is the last tagged release (2023-05-21, [releases](https://github.com/recastnavigation/recastnavigation/releases)); `main` is 367 commits ahead, most recently a large-navmesh assertion crash fix (#796, 2026-02-27). VICTUS's own tiled path targets exactly "large levels" — the fix is relevant. No OSV entries.
- **Best-in-class:** Godot NavigationServer covers 2D and 3D with regions, agents, links and avoidance ([3D](https://docs.godotengine.org/en/stable/tutorials/navigation/navigation_introduction_3d.html), [2D](https://docs.godotengine.org/en/latest/tutorials/navigation/navigation_introduction_2d.html)); Unity AI Navigation package with NavMesh surfaces, links, obstacles ([docs](https://docs.unity3d.com/Packages/com.unity.ai.navigation@2.0/manual/index.html)); GDevelop provides grid-based pathfinding behaviours for beginners ([GDevelop wiki](https://wiki.gdevelop.io/gdevelop5/behaviors/pathfinding/)).
- **Biggest normal-user gap:** **no 2D pathfinding**. VICTUS has a strong 2D stack (Box2D, tilemaps, sprites) but a top-down/platformer user cannot make an enemy walk to the player without writing their own A*.
- **Other gaps:** moving obstacles re-cook tiles instead of carving (Detour's `dtTileCache::addObstacle` exists, [docs](https://recastnav.com/classdtTileCache.html), but `DetourTileCache` is not compiled into `victus_recast`); NavLinks no jump arc/anim hook/area cost; tiles not streamed with world cells.
- **Ownership:** Own interface + retain Recast/Detour (zlib, minimal cost). Own a small 2D grid/A* navigator (tiny, no dependency).
- **Milestones:** (M1) 2D grid nav (Top-10 #2). (M2) pin Recast to a reviewed `main` commit or backport #796; acceptance: existing 17 nav tests pass + new large-tile test. (M3) DetourTileCache obstacles; acceptance: moving `NavObstacle` updates paths without tile re-cook (assert `NavStats` rebuild count == 0).

#### 2.6 ai
- 8 tests only for BT, blackboard, perception, LOD, JSON — thin for a "Usable" label versus 129 for animation.
- **Best-in-class:** UE Environment Query System for spatial queries ([EQS overview](https://dev.epicgames.com/documentation/en-us/unreal-engine/environment-query-system-overview-in-unreal-engine)); Unity Behavior package graph editor ([docs](https://docs.unity3d.com/Packages/com.unity.behavior@1.0/manual/behavior-graph.html)); UE MassEntity for crowds ([docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/mass-entity-in-unreal-engine)).
- **Gaps:** no EQS-like "find best cover/flank point"; no utility/state-machine alternative for beginners; BT editor lacks multi-select.
- **Ownership:** Own.
- **Milestone:** small `ai::query` (generate points on navmesh ring/grid, score by distance/visibility/path length, return best) + BT leaf + Luau `ai.query`; acceptance: deterministic test picks cover behind a wall in a fixture.

#### 2.7 gameplay
- Contains the simulation loop (`gameplay.hpp` `Simulation`), dialogue (`.vdlg`, ~14 tests), save, input map, water, capture/replay, sim LOD, framework (timers/attributes/inventory).
- **Gap:** the loop is where interpolation alpha must live (Top-10 #1). Dialogue has no graph view; gameplay framework has no general interactable component.
- **Ownership:** Own.

#### 2.8 traffic
- IDM car-following and MOBIL lane change, citing the standard models ([MOBIL paper, Kesting/Treiber/Helbing 2007](https://www.akesting.de/download/MOBIL_TRR_2007.pdf)); a 2,000-agent measurement test exists.
- **Best-in-class:** SUMO (microscopic sim, rich junction/signal programmes) ([SUMO docs](https://eclipse.dev/sumo/docs/)); UE City Sample uses Mass/ZoneGraph for traffic ([City Sample](https://docs.unrealengine.com/5.1/en-US/city-sample-project-unreal-engine-demonstration/)).
- **Gaps:** no Studio road editor (only `TrafficNetwork` in `add_component.cpp`), no turn lanes, no protected turns.
- **Ownership:** Own; P3 because it is niche for typical users.

#### 2.9 world
- Solid tests (14) including teleport/memory-pressure stress.
- **Best-in-class:** UE World Partition (automatic grid, data layers, one-file-per-actor, editor world view) ([docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition-in-unreal-engine)).
- **Gaps:** no Studio world view or partition UI (no editor file references streaming); nav tiles not streamed with cells; no data layers.
- **Ownership:** Own. Milestone: Studio "Partition Scene into Cells" command wrapping existing `partition_scene`; acceptance: editor test produces `.vworld` + cells and the player streams them.

#### 2.10 procgen
- City + tree generators, deterministic, with a generation-time test.
- **Best-in-class:** UE PCG framework (node graph, editor preview) ([docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/procedural-content-generation-overview)); WFC for tile/level gen ([mxgmn/WaveFunctionCollapse](https://github.com/mxgmn/WaveFunctionCollapse)).
- **Gaps:** city appears only in Play (no edit-mode preview); no general rule/graph; no 2D/tilemap generator (a WFC/rooms-and-corridors tilemap generator would serve far more normal users than the city).
- **Ownership:** Own.

#### 2.11 terrain
- Heightfield LOD with skirts, brushes, holes, foliage scatter, runtime edits; Studio `terrain_tools.cpp`.
- **Best-in-class:** UE Landscape (layered paint, splines, World Partition integration) ([docs](https://dev.epicgames.com/documentation/unreal-engine/landscape-outdoor-terrain-in-unreal-engine?lang=en-US)); Godot community Terrain3D addon (clipmap terrain, MIT) ([TokisanGames/Terrain3D](https://github.com/TokisanGames/Terrain3D)).
- **Gaps:** one MeshRenderer per foliage species, no impostors; single-layer holes; runtime edits not saved.
- **Ownership:** Own.

#### 2.12 tilemap
- Autotile terrain painting, merged collision boxes, edge outlines, scene JSON; Studio `tilemaps.cpp` (372 LOC).
- **Best-in-class:** Godot TileSet supports square, isometric, half-offset square and hexagon tile shapes plus terrains, animated tiles, physics and navigation layers per tile ([TileSet class](https://docs.godotengine.org/en/stable/classes/class_tileset.html), [Using TileSets](https://docs.godotengine.org/en/stable/tutorials/2d/using_tilesets.html)); Unity Tilemap supports rectangular, hexagonal and isometric grids ([Unity Tilemaps](https://docs.unity3d.com/Manual/tilemaps/tilemaps-landing.html)).
- **Gaps:** square only; no animated tiles; grid sprite sheets only; no per-tile navigation; whole-map outline retrace on each edit.
- **Ownership:** Own. 2D is the main entry path for GDevelop-class users → P1.

#### 2.13 particles
- Feature list is broad (GPU 2^20, sorting, sub-emitters, trails, collisions, lights, 20 presets); 51 tests; bench exists.
- **Best-in-class:** Niagara modular emitters/systems ([overview](https://dev.epicgames.com/documentation/en-us/unreal-engine/overview-of-niagara-effects-for-unreal-engine)); Unity VFX Graph node authoring ([docs](https://docs.unity3d.com/Packages/com.unity.visualeffectgraph@17.0/manual/index.html)); Godot GPU/CPU particles with process material and curves ([docs](https://docs.godotengine.org/en/stable/tutorials/3d/particles/index.html)); GDevelop particle emitter object for beginners ([wiki](https://wiki.gdevelop.io/gdevelop5/objects/particles_emitter/)).
- **Gaps for normal users:** presets render a soft disc only (no smoke/fire/spark flipbooks shipped) → effects look placeholder; inspector-only editing without curve widgets or a live "restart/preview" button (preview behaviour in edit mode unverified); 2D games get no GPU emitters.
- **Ownership:** Own.

#### 2.14 audio (miniaudio)
- **Upstream:** miniaudio 0.11.26 is latest (2026-10-31); OSV shows CVE-2026-150624 affecting dr_wav "up to 0.11.25" (published 2026-12-13) — VICTUS pin already contains the fix, but `tools/deps/dependencies.json` `osv_ignore` should not need it; recommend recording it in THIRD_PARTY notes as "fixed by pin". stb_vorbis is patched in-tree at configure time (robustness fuzzer found bugs) — a good **Extend upstream** pattern; consider upstreaming the patch.
- **API:** miniaudio types not exposed in public header (good). But `Bus` is a closed enum of six — mixing structure is hard-coded.
- **Best-in-class:** Godot audio buses: any number of buses, effect chains per bus, saved bus layout ([docs](https://docs.godotengine.org/en/stable/tutorials/audio/audio_buses.html)) and `AudioStreamInteractive` for interactive music transitions ([class](https://docs.godotengine.org/en/stable/classes/class_audiostreaminteractive.html)); Unity Audio Mixer window with groups, snapshots, effects ([docs](https://docs.unity3d.com/Manual/AudioMixer.html)); UE MetaSounds procedural graphs ([docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/metasounds-in-unreal-engine)); Steam Audio for HRTF, occlusion, reflections ([Steam Audio](https://valvesoftware.github.io/steam-audio/)); FMOD Studio for middleware workflows ([FMOD docs](https://fmod.com/docs/2.01/studio)).
- **Gaps:** no user buses/effect chains/mixer UI; no music playlist/crossfade/stingers; spherical-head binaural (no measured HRTF); no audio profiling; asset-store sounds cannot be auditioned.
- **Ownership:** Own interface + retain miniaudio (public domain/MIT-0, very low cost). Keep Steam Audio as an evaluated optional backend only if HRTF demand appears (Apache-2.0 since 2023 — unverified here).

#### 2.15 sequencer
- `.vseq`, step/linear/smooth/cubic keys, events, camera cuts, anim/audio tracks; Studio panel 1732 LOC with record key and curve editor.
- **Best-in-class:** Unity Timeline ([docs](https://docs.unity3d.com/Packages/com.unity.timeline@7.0/manual/index.html)); UE Sequencer + Movie Render Queue for offline renders ([MRQ](https://dev.epicgames.com/documentation/unreal-engine/render-cinematics-in-unreal-engine?application_version=5.4)).
- **Gap (closed by ADR-0436 for the CLI):** `victus run --frames N --video clip.mp4` records video with audio through ffmpeg; the Studio sequencer still has no Export button.
- **Ownership:** Own. Video encoding should use an external encoder (ffmpeg CLI if present) rather than a new codec dependency — do not implement codecs.

#### 2.16 net (ENet + Monocypher)
- **Upstream ENet:** latest tag v1.3.18 (commit 2024-04-15); 17 commits on `master` since, several touching untrusted-input paths (fragment shift UB #256/#257, `enet_packet_resize` checks, `totalWaitingData` accounting, "fragment fixes") ([compare v1.3.18…master](https://github.com/lsalzman/enet/compare/v1.3.18...master)). VICTUS has a malformed-traffic test but that test exercises VICTUS session code, not every ENet fragment path (unverified). No OSV entries for ENet.
- **Upstream Monocypher:** 4.0.3 (2026-06-15) fixes "timing leak vulnerability in EdDSA/Ed25519 signatures" ([release](https://github.com/LoupVaillant/Monocypher/releases/tag/4.0.3)). VICTUS pins 4.0.2 and uses `crypto_ed25519_sign` in `engine/core/src/pack.cpp:317` for `.vpak` signing (developer-side) and X25519/BLAKE2b/XChaCha20 in `engine/net/src/secure.cpp`. ADR-0028 itself says "Review Monocypher's changelog and advisories before updating" — the update is now due.
- **Protocol risk:** ADR-0028 records a self-designed "Noise NX-style" handshake that is "not a byte-compatible Noise implementation (simplified key schedule…)". AGENTS.md: "Never create homegrown cryptography or security-sensitive protocols". Recommendation: obtain specialist review, then replace with a spec-conformant Noise `NX` implementation (e.g. Noise-C, or a minimal spec-tested implementation verified against the official Noise test vectors) ([Noise spec rev 34](https://noiseprotocol.org/noise.html)), or adopt a library that already ships encryption + NAT traversal such as Valve GameNetworkingSockets (BSD-3, unverified licence detail) ([repo](https://github.com/ValveSoftware/GameNetworkingSockets)) or yojimbo/netcode ([repo](https://github.com/mas-bandwidth/yojimbo)). Requires ADR; do not rush.
- **Best-in-class gameplay networking:** Godot high-level multiplayer (RPCs, MultiplayerSynchronizer/Spawner) ([docs](https://docs.godotengine.org/en/stable/tutorials/networking/high_level_multiplayer.html)); Unity Netcode for GameObjects ([docs](https://docs.unity3d.com/Packages/com.unity.netcode.gameobjects@2.0/manual/index.html)) and Netcode for Entities prediction ([docs](https://docs.unity3d.com/Packages/com.unity.netcode@6.7/manual/prediction.html)); UE Iris (experimental) ([docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/iris-replication-system-in-unreal-engine)).
- **Gaps:** no NAT traversal/relay/lobby → normal users cannot play with friends over the internet without port forwarding; no host migration; rewind ignores animation poses.
- **Ownership:** Own the session/replication layer; retain ENet behind `Transport`; crypto protocol → **Replace** with a vetted spec implementation after review (security-sensitive; P0 review, P1 implementation).

---

### 3. Top 10 implementable improvements (ranked by impact on normal users)

Verification assumes Linux, no physical GPU, lavapipe available, 2 CPU cores. "Build" means the existing CMake presets; tests are doctest targets in `tests/<module>`.

1. **Physics / fixed-step render interpolation** (removes visible jitter for every physics or `fixed_update` game on non-60 Hz displays).
   - Change: `engine/gameplay/include/victus/gameplay/gameplay.hpp` add `float alpha` (accumulator / fixed_dt) to `FrameTime` and expose `Simulation::interpolation_alpha()`; `engine/gameplay/src/gameplay.cpp` `Simulation::tick` (line ~301) compute it after the fixed loop; store previous/current pose for entities with `RigidBodyComponent`/`RigidBody2DComponent`/`CharacterController*` (new `scene::InterpolatedTransform` or a field on the body component, opt-out `interpolate` flag like Unity/Godot); blend in `engine/runtime/src/scene_rendering.cpp` where `WorldTransform` is read (line ~1509) or in a `PostUpdate` system before extraction; reset on teleport (`set_transform` from scripts/net).
   - Size: M.
   - Verify: unit test ticking `Simulation` at dt = 1/144 with fixed_dt 1/60 asserts rendered position is monotonic and within one fixed-step of the physics position; capture test with `victus run --frames 120 --capture-dir` at a 1/144 step and `victus compare` temporal error lower than without interpolation (lavapipe).
2. **2D navigation for tilemaps and 2D colliders** (the most common "enemy chases player" need in 2D games; GDevelop/Godot have it). **Done (ADR-0440):** `NavGrid2D`/`NavAgent2D`, `nav.find_path_2d`, and `entity:set_destination` for 2D agents; top-down only.
   - Change: new `engine/navigation/include/victus/navigation/grid2d.hpp` + `src/grid2d.cpp`: walkability grid built from `tilemap::TilemapComponent` collision tiles and static `Collider2DComponent`s, A* with 8-way + corner-cutting rule, path smoothing (string-pulling); `NavAgent2DComponent` (speed, radius, target); system in `Phase::Update`; Luau `nav.find_path_2d`/`agent:move_to` in `engine/script/src/bind_world.cpp`; reflect for inspector in `editor/src/add_component.cpp`.
   - Size: M.
   - Verify: headless doctest in `tests/navigation/` (maze fixture: path exists/does not exist, shortest length, rebuild after tile edit, agent reaches goal within N ticks); CPU-only.
3. **Bump Monocypher 4.0.2 → 4.0.3 and ENet to a reviewed post-1.3.18 commit (or backport fixes)**.
   - Change: `cmake/VictusDependencies.cmake` (`victus_fetch_monocypher` line ~324, `victus_fetch_enet` line ~294) URLs + SHA-256; `tools/deps/dependencies.json`; `docs/THIRD_PARTY_AND_LICENSES.md` rows; CHANGELOG. ENet has no new tag → either pin a commit tarball (`archive/<sha>.tar.gz`) or apply the specific fixes as a configure-time patch using the existing anchored-patch pattern from `victus_patch_stb_vorbis`.
   - Size: S.
   - Verify: `ctest -R "net|pack"` (38 net tests incl. "malformed and abusive client traffic is dropped, then kicked"; pack signing tests in core); run `tests/robustness/parser_fuzz_tests.cpp` targets; `tools/deps/victus_deps.py` verification.
4. **Human generator as a scene component + Studio "Character" panel** (MIMIC is a unique selling point but invisible to non-CLI users).
   - Change: `engine/human/include/victus/human/human.hpp` add `HumanComponent` (VICTUS-named parameters, preset id, seed) + reflection; system that calls `assets::build_human_model` on change with a parameter-hash cache in `.victus/`; `editor/src/panels.cpp` (or new `editor/src/human_panel.cpp`) sliders/presets with undo through `undo.cpp`; Luau setter.
   - Size: L (M for component + inspector-only sliders first).
   - Verify: scene round-trip doctest; editor test that edits a slider, undoes, saves; lavapipe golden image of a default human in `samples/reference_scenes`.
5. **User-defined audio buses with effect chains + mixer panel** (Godot/Unity users expect to add a "Footsteps" bus and a reverb/EQ on it).
   - Change: `engine/audio/include/victus/audio/audio.hpp` keep `Bus` enum as built-in IDs but add `BusId`/named buses loaded from a project `audio_buses.json` (parent, volume, mute/solo, effect list from existing `voice_fx`/`reverb` processors); `AudioSourceComponent::bus` becomes name/ID with migration of old enum values; `engine/audio/src/audio.cpp` build a miniaudio node graph per bus; Studio mixer panel with meters; Luau `audio.set_bus_volume(name, db)`.
   - Size: M–L.
   - Verify: headless miniaudio null-device tests rendering offline and measuring RMS/attenuation per bus (pattern already used in `reverb_tests.cpp`, `voice_fx_tests.cpp`); scene migration test for old enum values.
6. **Ship real flipbook textures for the 20 particle presets + preview controls** (effects look placeholder today).
   - Change: author CC0 smoke/fire/spark/dust flipbooks (procedurally generated by a script under `tools/` to keep provenance clean) into engine assets; update `engine/particles/src/effects.cpp` presets to reference them; add "Restart / Play in edit mode" button in inspector (`editor/src/panels.cpp` near line 1511).
   - Size: M.
   - Verify: lavapipe golden captures per preset (`victus run --frames N --capture-dir` + `victus compare`); `particles_tests.cpp` check every preset resolves its texture.
7. **Tilemap: isometric/hex grids and animated tiles**.
   - Change: `engine/tilemap/include/victus/tilemap/tilemap.hpp` add `shape` (square/isometric/hex-pointy/hex-flat) and per-tile `frames`/`fps`; cell↔world conversion in `tilemap.cpp`; renderer tile placement + sort; Studio painting picks cells through the same conversion (`editor/src/tilemaps.cpp`); collider generation for iso/hex as polygons (Box2D polygon path).
   - Size: M.
   - Verify: doctests for cell↔world round trip and neighbour masks per shape; lavapipe golden of each grid shape; collider test that a character stands on an iso tile.
8. **Sequencer export to PNG sequence (and MP4 when `ffmpeg` is on PATH)**.
   - Change: `tools/cli/main.cpp` new `victus render-sequence <scene> --sequence x.vseq --fps 30 --out dir` reusing the deterministic `--frames/--capture-dir` path; Studio sequencer "Export…" button in `editor/src/sequencer_panel.cpp` that spawns the CLI; optional ffmpeg invocation (no codec dependency).
   - Size: S–M.
   - Verify: CLI test renders a 1 s sequence on lavapipe, asserts frame count == fps × length and frame N matches a golden via `victus compare`.
9. **Retargeting bone-map auto-detect + editor for imported humanoids (Mixamo, Rigify, UE Mannequin naming)**.
   - Change: `engine/animation/include/victus/animation/retarget.hpp` add `HumanoidBoneMap` with name-pattern + hierarchy heuristics and confidence; rest-pose (A/T) correction; persist in model `.meta`; editor table/bone picker in `editor/src/skeleton_tools.cpp`.
   - Size: M.
   - Verify: fixtures (small glTF skeletons with three naming conventions) in `tests/fixtures`; tests assert full mapping and ≤ 2° rest-pose delta after correction; visual check via lavapipe capture of a retargeted walk.
10. **Recast pin update + DetourTileCache obstacles for moving objects** (doors, crates and vehicles currently re-cook navmesh tiles).
    - Change: `cmake/VictusDependencies.cmake` `victus_fetch_recast` (pin a reviewed `main` commit including #796, add `DetourTileCache` sources to `victus_recast`); `engine/navigation/src/navigation.cpp` add `NavObstacleComponent` (box/cylinder) mapped to `dtTileCache::addObstacle/removeObstacle`; Studio add-component entry.
    - Size: M.
    - Verify: existing 17 navigation tests; new test: a moving obstacle blocks/unblocks a corridor with path change and zero full tile re-cooks; `benchmarks/navigation_bench.cpp` before/after.

**Not ranked but P0 process item:** commission a specialist review of `engine/net/src/secure.cpp` / ADR-0028 and write an ADR to move to a spec-conformant Noise or an established transport-security library; until then, document in KNOWN_LIMITATIONS that the session encryption is a custom protocol without external review.

---

### 4. Upstream status summary (gathered 2026-12-19)

| Dependency | VICTUS pin | Latest upstream | Upstream activity | Advisories (OSV GIT query) | Action |
|---|---|---|---|---|---|
| Jolt Physics | v5.7.0 | v5.7.0, 2026-11-14 ([releases](https://github.com/jrouwe/JoltPhysics/releases)) | pushed 2026-12-16, master +46 | none | none |
| Box2D | v3.2.0 | v3.2.0, 2026-10-19 ([releases](https://github.com/erincatto/box2d/releases)) | pushed 2026-12-15 | none | none |
| Recast & Detour | v1.6.0 | v1.6.0, 2023-05-21; main +367 ([releases](https://github.com/recastnavigation/recastnavigation/releases)) | last commit 2026-02-27 (#796 crash fix) | none | pin reviewed commit / backport |
| ENet | v1.3.18 (2024-04-15) | no newer tag; master +17 ([compare](https://github.com/lsalzman/enet/compare/v1.3.18...master)) | last commit 2026-06-23 | none listed | pin commit or patch |
| miniaudio | 0.11.26 | 0.11.26, 2026-10-31 ([releases](https://github.com/mackron/miniaudio/releases)) | pushed 2026-11-24 | CVE-2024-41147, CVE-2026-150624 (both ≤ 0.11.25; not affecting pin per descriptions) | document |
| stb_vorbis | v1.22 + VICTUS patch | v1.22 (latest per VICTUS comment; not re-verified) | stb pushed 2026-12-19 | patched locally | consider upstream PR |
| Monocypher | 4.0.2 | **4.0.3, 2026-06-15** ([release](https://github.com/LoupVaillant/Monocypher/releases/tag/4.0.3)) | pushed 2026-11-29 | timing leak in EdDSA fixed in 4.0.3 (not in OSV) | **update** |
| libdeflate | 1.27 | 1.27, 2026-12-01 ([releases](https://github.com/ebiggers/libdeflate/releases)) | pushed 2026-12-13 | none checked | none |
| MakeHuman assets | commit a8bc2d54 | not re-checked | — | n/a (CC0 data) | none |

### 5. Open questions / unverified
- Whether any VICTUS code path already smooths physics transforms outside `engine/physics` and `engine/runtime/src` (only those trees and `gameplay.hpp` were searched).
- Whether particle emitters preview in edit mode (inspector code not read in full).
- Real cost of AVX-disabled Jolt; GPU cost of groom and GPU particles (no GPU timestamps available).
- GameNetworkingSockets and Steam Audio licence specifics were not re-read today.

## Workstream: Foundation, authoring and delivery

**Workstream:** engine/core, ecs, platform, runtime, player, scene, project, script (Luau), graph, plugin, library (Asset Store), gameui, editor/ (VICTUS Studio), apps/, platforms/android, tools/ (cli, release, deps, crash, setup, vscode-victus), CI (.github/workflows), packaging/export, samples, docs/onboarding, website.

**Date of research:** 2026-12-19 (all URLs accessed 2026-12-19 unless stated).
**Repository state inspected:** `main` at `0f245a047ba026299921bd3f4a0ebd6b161830cd` (2026-12-19 10:52 +06), read-only. No builds or tests were run by this agent; every "tested" claim below is from reading test sources, CMake test registrations and CI run metadata, not from local execution.
**Model/tools used:** the session's default model with web search and fetch tools, plus read-only shell (`rg`, `git log`, `gh api`/`gh run` queries against public GitHub data, `curl` to api.osv.dev). No other models or specialist tools were used.

Legend: **[V]** verified from code/CI/upstream primary source in this session; **[U]** unverified (stated by docs only, or inferred); test counts are `TEST_CASE` occurrences (doctest subcases not counted).

---

### 0. Executive answer: why normal users cannot use VICTUS yet

Ordered by how much each blocks a non-expert compared with Godot, Unity, GDevelop, Construct or Roblox Studio:

1. **No downloadable build exists.** No git tag and no GitHub release [V: `git tag` empty, `gh release list` empty]. The website says "there is no prebuilt download yet: you build it from source" (`website/index.html:101`). Building needs a C++20 toolchain, CMake, Python and a full engine build. That takes a long time on 2 cores (the docs do not measure it). Godot 4.8 is a ~64–68 MB zip you extract and run, with no account and no installer ([Godot download page](https://godotengine.org/download/windows/)). Construct 3 runs in a browser with nothing to install ([Construct manual](https://www.construct.net/en/make-games/manuals/construct-3/getting-started/get-construct-3)). GDevelop has desktop, web and mobile editors ([GDevelop features](https://gdevelop.io/features)).
2. **The release pipeline exists but has never completed.** `.github/workflows/release.yml` builds, tests and packages Linux, Windows and macOS archives with symbols, an SBOM and checksums. Both dry runs on 2026-11-18 failed (runs 44313240171 and 44321781036). A third was queued at 2026-12-19T05:00Z by another agent [V: `gh run list --workflow release.yml`].
3. **`main` CI is red.** In the last 40 CI runs, 0 succeeded, 5 failed and 33 were cancelled. The last green `main` run was the scheduled run on 2026-11-30 (46433419950) [V]. Run 50434103447 (2026-12-19) failed in several places:
   - the TSan lane: `skeleton_lod_tests.cpp:333` (`closed > 0.9f`);
   - clang-tidy: an uninitialised `Error::code` in `core/result.hpp:31`, reached from `human.cpp:318`;
   - macOS GPU: `gpu_particle_tests.cpp:1434`;
   - all six build-and-test jobs, plus headless.

   RELEASE_PROCESS.md requires "a green VICTUS CI run" before a tag, so a release is currently blocked.
4. **Windows and macOS have never been used interactively** (PLATFORM_SUPPORT.md). Windows is Vulkan-only: no DXIL is generated, so SDL_GPU's D3D12 backend cannot be used. Windows CI runners skip every GPU suite. Android has never been installed on a device or emulator.
5. **First-launch failures are silent on desktop.** Every `victus_editor` startup failure (no Vulkan device, swapchain or UI) goes through `fail()` in `editor/app/main.cpp:40`. That function only prints to stderr; only device loss shows a message box. The editor CMake has no `WIN32_EXECUTABLE`, macOS bundle, `Info.plist`, icon or `.desktop` entry [V: `rg` found none]. A Windows user double-clicking the editor gets a console window, and if there is no Vulkan driver the window vanishes with no explanation.
6. **A release archive would open to an empty Samples page.** `release.py` copies `samples/` into the archive. The launcher only looks in `VICTUS_SAMPLES_DIR` or the compile-time source path (`editor/app/main.cpp:146-150`), so users must set an environment variable (KNOWN_LIMITATIONS "Studio samples page").
7. **No signing, installers, auto-update or OS integration** (RELEASE_PROCESS.md "Not done by the pipeline"). SmartScreen and Gatekeeper warn on every launch.
8. **Export targets only the host desktop from Studio.** The Studio export dialog forces `target="desktop"` for the host OS (`editor/src/export_dialog.cpp:74`). There is no cross-export, no Web, no iOS, and no Android from Studio (APK only via Gradle in CI). Godot offers per-platform export templates downloadable from the editor, plus one-click deploy to a connected Android device ([Godot export docs](https://docs.godotengine.org/en/stable/tutorials/export/exporting_projects.html), [one-click deploy (3.6 docs)](https://docs.godotengine.org/en/3.6/tutorials/export/exporting_basics.html)). GDevelop has one-click cloud builds for Android, desktop and iOS ([GDevelop publishing](https://gdevelop.io/page/how-to-publish-a-video-game-with-gdevelop)).
9. **No in-Studio script editing or autocomplete.** The Studio source view is read-only (KNOWN_LIMITATIONS "Scripting"). Only the Luau VM, Compiler, Ast, Common and Bytecode are built; Luau.Analysis is not, so there is no type checking or linting. The VS Code extension (`tools/vscode-victus`) is a debugger only and ships no luau-lsp definition file. Roblox Studio's editor has data-model-aware autocomplete, type checking and Script Analysis ([Roblox Script Editor](https://create.roblox.com/docs/en-us/studio/script-editor)). luau-lsp supports custom-environment globals via `luau-lsp.types.definitionFiles` ([luau-lsp README](https://github.com/JohnnyMorganz/luau-lsp)).
10. **Studio is English only.** It ignores OS display scaling and has had no moderated usability test (KNOWN_LIMITATIONS "Studio guidance"; In-game UI row).

The engine itself has broad, well-tested foundations (section 1). The blockers are almost all **delivery and first-run experience**, and most are fixable in focused changes (section 3).

---

### 1. Component matrix

The maturity column quotes KNOWN_LIMITATIONS.md (baseline 2026-11-22, `203dbfd`) where a row exists. "Latest upstream" comes from GitHub Releases API queries on 2026-12-19.

| Component | Purpose | Implemented & tested (evidence) | Key deps (pinned → licence → latest upstream, date) | Maturity | Biggest gap vs best-in-class | Ownership decision | Priority |
|---|---|---|---|---|---|---|---|
| core | Jobs, memory, JSON, logging, fs, hashing, pack (`.vpak`), zip, compression, crash handler, CLI parser, migration | 4.8k src lines; `victus_core_tests` (83 cases across 16 files, e.g. `jobs_tests`, `json_tests`, `pack_tests`, `crash_tests`, `migration_tests`); ASan/UBSan/TSan lanes; `benchmarks/core_bench.cpp` | zstd **1.5.7** BSD-3/GPLv2 → **v1.6.0 (2026-11-23)** with CVE-2026-124851 and many memory-safety fixes. Monocypher **4.0.2** CC0/BSD-2 → **4.0.3 (2026-06-15)**: "Fixed timing leak vulnerability in EdDSA/Ed25519 signatures". libdeflate **1.27** MIT (current, 2026-12-01) | Usable | No allocation call stacks; crash handler runs in-process with no minidumps or upload; `Error` has an uninitialised field (clang-tidy failure) | Own (core contracts); retain zstd, libdeflate, Monocypher intentionally behind `compress.hpp`/`pack.hpp` | P0 (upgrade zstd and Monocypher, fix `result.hpp`) |
| ecs | Archetype SoA world, queries, command buffers, phases, sim LOD | `world.hpp` 451 lines; src 358 lines; `victus_ecs_tests` (11 cases, `tests/ecs/world_tests.cpp`); `scene_bench` | none (first-party). Reference: Flecs v4.2.0 (2026-11-04), EnTT v4.0.0 (2026-07-23), both candidates only | Usable | Parallel batches are opt-in, trusted declarations and unused by built-ins; Luau and plugins cannot declare systems; no ECS debugger/inspector of archetypes | Own | P2 |
| platform | SDL3 windowing, input, lifecycle, message box | 529 src lines; `victus_platform_tests` (4 cases, `input_state_tests.cpp`); gamepad/touch via injected events | SDL3 **3.4.20** Zlib → **3.4.22 (2026-12-01)**, which includes "Fixed getting an 8x8 swap chain for minimized windows with the GPU API on Windows", "Fixed Vulkan framebuffer lookup on resolve textures in the GPU API" and Windows IME/DPI fixes ([release notes](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22)) | Usable on desktop Linux | Windows/macOS windows never used interactively; no OS DPI-scale following in Studio | Own interface, retain SDL3 | P1 |
| runtime | Scene rendering glue, scene view, hot reload, game UI bridge, world streaming, lightmaps | ~5k src lines; covered indirectly by `victus_gpu_tests`/`victus_render_tests` (e.g. `tests/render/gpu_scene_tests.cpp`), `runtime_bench.cpp`; no dedicated `tests/runtime` | via render/rhi (other workstream) | Usable (implicitly) | No direct unit suite; behaviour only verified through GPU pixel probes on lavapipe/Metal-CI | Own | P2 |
| player | Standalone game executable, export, validate, migrate, mobile, diagnostics bundle, bake-lighting driver | 2.8k src lines; `victus_export_tests` (29 cases: `export_tests` 9, `validate_tests` 9, `mobile_tests` 4, `diagnostics_tests` 4, `bake_lighting_tests` 2, `migrate_tests` 1); `victus_cli_smoke`, `victus_device_loss`, `victus_cli_diagnostics` | zstd, Monocypher (pack signing) | Usable on host platform | No cross-export, installers, OS code signing or patching; signing trust anchor is `export.json` beside the pack | Own | P0 |
| scene | Versioned JSON scenes, reflection, prefabs (nested, variants, overrides) | 2.5k src lines; `victus_scene_tests` (29 cases: `scene_tests`, `prefab_tests`, `prefab_nested_tests`, `migration_tests`) | none | Usable | Overrides per top-level field only; no real migration step exists yet (all v1/v2 no-op); no text-merge tooling | Own | P2 |
| project | `victus.project`, templates (10 ids incl. nocode, nocode3d, hybrid, horror, bodycam), starter materials/characters | 4.3k src lines (`templates.cpp` ~3k); `victus_project_tests` (32 cases) | ambientCG/Poly Haven CC0 starter assets | Usable | Starter materials 1K JPEG imported uncompressed (~6 MB embedded); 3D template exports 73 MB pack by default (`--target all`) | Own | P2 |
| script (Luau) | Sandboxed VM, budgets, hot reload, engine API (versioned JSON 1.0/1.1/1.2), DAP debugger, Behaviours | 11.5k src lines; `victus_script_tests` (173 cases across 13 files: `api_tests`, `behaviour_tests`, `debugger_tests`, `save_tests`, …); `victus_cli_debug_adapter` (`dap_smoke.py`); `script_bench.cpp` | Luau **0.747** MIT → **0.751 (2026-12-18)**. 0.751 runtime fixes: bit32 shift overflow, `table.find` negative-index wrap, debugger resume inside `xpcall`, several NCG bugs ([0.751 notes](https://github.com/luau-lang/luau/releases/tag/0.751)) | Usable | No in-Studio editor, autocomplete or type checking (Analysis not built); API snapshot has names only, not signatures; no attach to a running player | Own API/bindings; retain Luau VM intentionally | P1 |
| graph | Visual scripting and material graph model, compiler to Luau/GLSL | 2.5k src lines; `tests/script/graph_tests.cpp` (15 cases) in `victus_script_tests`; Studio `graph_panel.cpp` (2.9k lines) | none | Beta | No graph diff/merge; inlined pure nodes show value only on consuming pin; event-sheet style (GDevelop/Construct) not offered | Own | P2 |
| plugin | Native C ABI (`victus_plugin.h` API 1.1), `.vplugin` manifests, editor/player plugins | 995 src lines; `victus_plugin_tests` (8 cases + `test_plugin.c`); `victus_cli_plugins` (`plugins_smoke.cmake`) | none | Usable for trusted native code | No sandbox/permissions, no hot reload, no custom component/panel/asset interfaces, host-platform only. Godot GDExtension exposes the whole API via `extension_api.json` ([Godot docs](https://docs.godotengine.org/en/stable/engine_details/engine_api/gdextension/what_is_gdextension.html)) | Own | P3 |
| library (Asset Store) | 8 providers, licence gate, staged installs, provenance, CREDITS.md | 2.2k src lines; `victus_library_tests` (23 cases: `library_tests` 15, `install_tests` 8, URL→file fake client); `tests/editor/asset_store_tests.cpp` (2) | System `curl` via `victus::process` (no TLS linked; `engine/library/src/http.cpp:91`) | Usable online | No offline starter pack; HTML-backed providers fragile; sounds not auditionable; Kenney manual download | Own catalogue/install; retain system curl intentionally | P2 |
| gameui | In-game UI canvases/widgets, localisation, CLDR plurals | 2.2k src lines; `victus_gameui_tests` (20 cases); `gameui_bench.cpp` | HarfBuzz/SheenBidi (text workstream) | Usable | No theme/style editor, no IME composition, no touch selection handles; never user-tested | Own | P2 |
| editor (VICTUS Studio) | Docked Studio: launcher, hierarchy, inspector, gizmos, undo, asset browser, Asset Store, graph/material/sequencer/terrain/BT/UI editors, profiler, debuggers, export dialog, guide/lessons, safe mode, autosave | ~26.8k lines in 50 `.cpp` files; 3,890 `ImGui::` calls; `victus_editor_tests` (97 cases: `editor_tests` 35, `studio_ux_tests` 53, `gizmo_tests` 7, `asset_store_tests` 2) under Xvfb; CI "Editor and player smoke test" | Dear ImGui **v1.93.0-docking** (`b916186e`) MIT → **v1.93.1 (2026-11-26)** | Usable on Linux only | Never run by a person on Windows/macOS; no synthetic-mouse UI automation; English only; no OS DPI; read-only script view; startup errors stderr-only | Own Studio UX; retain Dear ImGui intentionally behind `engine/ui` | P0 |
| apps/player, apps/android | Thin `main` for desktop player (69 lines) and Android (38 lines, shows `SDL_ShowSimpleMessageBox` on failure) | CI build; Android APK built + `tools/android/check_apk.sh` in CI `android` job | SDL3; NDK **r29** → **r30 (2026-09-08)**, r31-beta1 (2026-12-01); AGP **9.5.1** (latest unverified [U]); Gradle CI 9.9.1 → **v9.9.4 (2026-12-10)** | Android: Incomplete | APK never installed on emulator/device; no AAB/Play signing flow; Studio cannot build APK | Own; retain SDL Java glue | P1 |
| platforms/android | Gradle project consuming an export | CI `android` job ("Export the 3D template", "Build the APK", "Check the APK") | AGP/Gradle/SDK (Apache-2.0 / Android SDK License) | Incomplete | No emulator lane; `RECORD_AUDIO` not requested; GLES only verified on Mesa | Own | P1 |
| tools/cli (`victus`) | `new`, `run`, `export`, `check`, `build`, `import`, `plugins`, `library`, `strings`, `migrate`, `bake-lighting`, `compare`, `debug-adapter`, `diagnostics`, `human`, `skeleton`, `serve`, `templates`, `test`, `version` | `tools/cli/main.cpp` 2.2k lines; `victus_cli_smoke`, `victus_cli_determinism`, `victus_cli_render_compare`, `victus_reference_scenes`, `victus_perf_budgets` | — | Usable | No `doctor`/environment self-check in the shipped binary (only `tools/setup/check_env.py` for source builds) | Own | P2 |
| tools/release, tools/deps, tools/crash, tools/setup | Packaging, version/changelog check, SBOM (CycloneDX 1.6), OSV query, pin verification, crash symbolisation, toolchain install | `victus_release_tools` (`tests/tools/release_tests.py`), CI `dependencies` job (pins, OSV, SBOM), `victus_docs_lint` | api.osv.dev | Pipeline built, never completed | OSV gate does **not** see the zstd 1.6.0 CVE (OSV returns `{}` for zstd 1.5.7 and "not found" for CVE-2026-124851 on 2026-12-19 [V]). No "behind latest upstream" check; no provenance attestation | Own | P0 |
| CI (`.github/workflows`) | ci.yml (shaders, vegetation, character pipeline, deps, clang-tidy, build-and-test ×6, sanitizers, android, headless), release.yml, pages.yml | Last green main run 2026-11-30; 0/40 recent runs green [V] | GitHub-hosted runners (no GPU) | Red | Windows GPU suites skipped (no software Vulkan installed on Windows runners); main red for ≥1 day; tidy not a required check | Own | P0 |
| packaging/export (`.vpak`) | Reproducible packs, per-entry zstd, BLAKE2b-256, optional Ed25519 | `pack_tests`, `export_tests`, `validate_tests`, `parser_fuzz_tests` (15 cases in `victus_robustness_tests`) | zstd, Monocypher | Usable on host | No installers/AppImage/DMG/MSIX; no OS signing; Windows editor is a console app | Own format; retain codecs | P0 |
| samples | arena, dungeon_crawler, hello_vix, platformer, reference_scenes, render_showcase | `samples/CMakeLists.txt` + `run_sample_test.cmake`; reference scenes with lavapipe goldens | CC0 ambientCG textures | Usable in source tree | Not discoverable from a release archive (env var needed) | Own | P0 (S fix) |
| docs/onboarding, website | README, GETTING_STARTED, USER_GUIDE, Studio Help/Getting Started checklist, lessons (`editor/src/lessons.cpp`), GitHub Pages site with 6 lessons | `victus_docs_lint` (`tools/lint/check_docs.py`); pages.yml | — | Good content, source-build only | Install lesson is "build from source"; no video/GIF; English only | Own | P1 |

---

### 2. Per-component notes

#### 2.1 core
- **Scope [V]:** 22 headers (`jobs`, `memory`, `json`, `fs`, `pack`, `zip`, `compress`, `crash`, `migration`, `profiler`, `cli`, `os_random`, …) and 4.8k source lines. It has its own JSON parser and its own job system; Taskflow and enkiTS are listed only as candidates.
- **Tests [V]:** 83 cases across 16 files, plus fuzz tests in `parser_fuzz_tests.cpp` covering untrusted parsers (pack, zip, JSON and others). The CI sanitizer lanes run them.
- **zstd advisory [V]:** pinned 1.5.7. Upstream v1.6.0 (2026-11-23) fixes about 20 memory-safety bugs and links CVE-2026-124851 (streaming decompression could expose uninitialised memory) ([zstd v1.6.0](https://github.com/facebook/zstd/releases/tag/v1.6.0)).
  - VICTUS uses one-shot `ZSTD_decompressDCtx` (`core/src/pack.cpp:474`) and `ZSTD_decompress` (`core/src/compress.cpp:39`), not streaming. So the headline CVE probably does not apply [U], but other decoder fixes may.
  - `.vpak` packs, saves and mod content are untrusted input. Upgrade, then re-run the `pack_tests` fuzzers.
- **Monocypher advisory [V]:** 4.0.3 (2026-06-15) fixes an Ed25519 signing timing leak ([Monocypher 4.0.3](https://github.com/LoupVaillant/Monocypher/releases/tag/4.0.3)). VICTUS signs in `pack.cpp:317` (developer machine, export time) and verifies in `pack.cpp:378`. The risk is mainly to a developer's signing key in shared or CI environments. It is a drop-in update; VICTUS has been about 6 months behind.
- **Correctness [V]:** clang-tidy on 2026-12-19 reports `struct Error` (`core/result.hpp:31`) "Value assigned to field 'code' in implicit constructor is uninitialized". A default member initialiser fixes it, and CI turns green for that job.
- **Gaps:** no allocation call stacks; one profiler per process; no GPU timings (an SDL_GPU limit). Best-in-class engines (Unreal Insights, Unity Profiler, Tracy) provide memory call stacks and timelines. Tracy is already a recorded candidate (BSD-3).
- **Ownership:** own contracts (`Result`, `fs`, `pack`, `migration`). Deliberately keep zstd, libdeflate and Monocypher, because security-sensitive codecs and crypto must not be homegrown (AGENTS.md guardrail).
- **Milestone (acceptance):**
  - zstd 1.6.0 and Monocypher 4.0.3 pinned with hashes;
  - `victus_deps.py check` passes;
  - `victus_core_tests` and `victus_robustness_tests` pass under ASan/UBSan;
  - the THIRD_PARTY row is updated.

#### 2.2 ecs
- **Current state [V]:** a first-party archetype SoA world (`world.hpp`, 451 lines) with only 11 unit cases. Parallel batches (ADR-0305) are opt-in, and no built-in system uses them.
- **Flecs [V]:** v4.2.0 (2026-11-04) is a mature reference with pipelines, an automatic scheduler and a web explorer. VICTUS should study the scheduling and introspection ideas, not adopt the library (AGENTS: no simultaneous foundation replacement).
- **Godot comparison [U]:** Godot uses a node tree rather than an ECS. For normal users, the scene-tree experience matters more than ECS internals.
- **Gaps:** no archetype/entity inspector in Studio for advanced users, and Luau or plugin systems cannot declare parallel access.
- **Ownership:** Own, since it is core to the data model and serialization.
- **Milestone:** one built-in system (e.g. Rotator/Oscillator) opts in to parallel batches. Acceptance: `scene_bench` shows a speed-up on 2 threads; TSan stays clean.

#### 2.3 platform (SDL3)
- **Current state [V]:** a thin wrapper (529 lines) with 4 input-state tests. Windows and macOS windows have never been used by a person.
- **SDL 3.4.22 [V]:** fixes several issues directly relevant to the untested Windows path (SDL_GPU swapchain when minimised, Vulkan resolve framebuffer, DPI and IME) ([SDL 3.4.22](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22)). It is a bug-fix release within 3.4, so the upgrade risk is low [U].
- **Missing:** Studio does not follow OS display scaling (fixed 90–175 % steps). SDL3 exposes `SDL_GetWindowDisplayScale` [U, from SDL3 API knowledge; verify in the wiki].
- **Startup errors:** `Platform::show_error_box` exists (`platform.cpp:219`), but the editor's `fail()` does not call it. This one-line fix is high value.
- **Ownership:** own the interface and keep SDL3, which is the right choice for windowing and input across OSes.
- **Milestone:** SDL 3.4.22, plus the default UI scale taken from the display scale. Acceptance: a unit test with an injected scale; the `--ui-scale` override still wins.

#### 2.4 runtime
- **Current state [V]:** the glue between ECS, renderer, physics and scripts (scene_view, hot_reload, world_streaming, game_ui). It has no dedicated test directory; it is exercised via the GPU suites and `runtime_bench`.
- **Gap:** regressions only show up through pixel probes on lavapipe or Metal CI. Add CPU-side tests (e.g. hot-reload of a script and material without a GPU, using `-DVICTUS_WITH_GRAPHICS=OFF` where possible).
- **Ownership:** Own.
- **Milestone:** `tests/runtime/hot_reload_tests.cpp` runs in the headless job.

#### 2.5 player and export
- **What exists [V]:** export writes `game/` with `game.vpak` plus the player binary, copied from `executable_dir()/victus_player` (`engine/player/src/export.cpp:43-45`).
- **Signing and texture targets [V]:**
  - signing uses Ed25519 with the public key in `export.json`, so a replaced `export.json` or executable is not detected (KNOWN_LIMITATIONS);
  - texture targets are `all`, `desktop` and `android`;
  - the CLI defaults to `all` (73 MB for the 3D template), while Studio uses `desktop`.
- **Godot comparison [V]:** Godot exports through per-platform templates that the editor downloads ([Godot export docs](https://docs.godotengine.org/en/stable/tutorials/export/exporting_projects.html)). VICTUS's equivalent would be prebuilt `victus_player` binaries for each OS, attached to the release and downloadable from Studio. This is the single biggest step towards cross-export, which is already on the roadmap as "[~] cross-platform export from one machine".
- **GDevelop comparison [V]:** cloud builds for Android, desktop and iOS, with a free daily quota ([GDevelop publishing](https://gdevelop.io/page/how-to-publish-a-video-game-with-gdevelop)). A cloud service is not appropriate for VICTUS now; GitHub Actions on the user's own fork could serve the same role [U].
- **Gaps:**
  - the exported Windows game is a console-subsystem executable [U]: `apps/player/CMakeLists.txt` has no `WIN32` flag, so the same pattern as the editor applies;
  - no icon or version resource; no macOS `.app` bundle; no AppImage.
- **Ownership:** own (export format, manifest and player).
- **Milestones:**
  1. Release archives include `export-templates/<platform>/victus_player[.exe]`, and `victus export --platform windows` picks the matching template. Acceptance: on Linux, `victus export --platform windows` produces a folder whose `.exe` passes PE header validation, and Windows CI runs it headless with `--frames 10`.
  2. Windows GUI subsystem plus icon. Acceptance: `dumpbin /headers` shows subsystem 2 (GUI) in CI.

#### 2.6 scene
- **Current state [V]:** versioned JSON; unknown components are preserved; nested prefabs and variants; 29 cases. All formats are still at v1 (prefab v2 is a no-op step), so the migration framework (ADR-0100) has never been exercised by a real transformation.
- **Godot comparison [U]:** Godot's `.tscn` is a diff-friendly text format. VICTUS JSON is fine; key-order stability and git merge friendliness should be tested.
- **Milestone:** a golden test in which a v1 scene loads through a real (dummy) v1→v2 migration, to prove the path before it is needed. Acceptance: a new case in `tests/scene/migration_tests.cpp`.
- **Ownership:** Own. Priority P2.

#### 2.7 project and templates
- **Current state [V]:** `templates.cpp` (~3k lines) builds 10 templates in code. The 3D templates bake lighting at creation (ADR-0134). Starter materials are 1K JPEGs embedded and imported uncompressed.
- **Unity comparison [U]:** Unity Hub and Godot's Project Manager list templates and demo projects downloaded on demand ([Godot AssetLib docs](https://docs.godotengine.org/en/latest/tutorials/assetlib/using_assetlib.html)). VICTUS ships templates in the binary, which is better for offline use.
- **Gap:** `victus new` with BC/ASTC compression took 3 min vs 47 s (Debug), so pre-cooked variants are pending (KNOWN_LIMITATIONS). First-project time-to-play matters most for a normal user, and no measurement exists for Release builds [U].
- **Milestone:** measure `victus new --template nocode3d` wall time in the Release CI lane and record it in PERFORMANCE_STRATEGY. Acceptance: under 30 s on a 2-vCPU runner [target, unmeasured].

#### 2.8 script (Luau)
- **Strengths [V]:**
  - sandboxed VM with budgets and hot reload;
  - DAP debugger in Studio and headless, with a VS Code extension;
  - versioned API JSON (1.0–1.2) containing `globals`, `types` and `callbacks`;
  - 173 test cases.
- **Luau 0.751 [V]:** 0.747 is 4 weekly releases behind 0.751 (2026-12-18). The 0.751 runtime fixes touch `bit32`, `table.find`, the debugger in `xpcall` (relevant to VICTUS's DAP debugger) and NCG (not used [U]; VICTUS builds VM and Compiler only).
- **Sandboxing [V]:** the Luau sandbox guide says to never load untrusted bytecode ([luau.org/sandbox](https://luau.org/sandbox)). VICTUS compiles from source at load (`script_internal.hpp:414`, `script.cpp:1073`), which matches that guidance.
- **Biggest normal-user gap [V]:**
  - no editing in Studio and no autocomplete or type errors;
  - Roblox Studio provides autocomplete, type checking and Script Analysis built on Luau.Analysis ([Roblox Script Editor](https://create.roblox.com/docs/en-us/studio/script-editor); [Roblox Luau docs](https://create.roblox.com/docs/en-us/luau));
  - Roblox recommends the Luau Language Server (luau-lsp) for external editors ([Roblox Script Sync](https://create.roblox.com/docs/en-us/scripting/sync)), and luau-lsp loads custom globals via `luau-lsp.types.definitionFiles` ([luau-lsp](https://github.com/JohnnyMorganz/luau-lsp); latest 1.71.0, 2026-12-13 [V]).
- **Cheapest high-value path:**
  1. `victus api --luau-defs` generates a `victus.d.luau` definition file from `victus_script_api_1.2.json`.
  2. `victus new` writes `.vscode/settings.json` and `.luaurc` into new projects.
  3. Studio gains "Open in VS Code" (or the OS default editor). Hot reload already exists.

  Limitation: the API snapshot has names only, without argument lists, so the first version would type most members as `any`. Signatures can then be added to the JSON incrementally.
- **Second step:** build `Luau.Analysis` into `victus check` for lint and type errors, shown in the Studio Problems panel (`editor/src/problems.cpp`). Cost: a larger CLI binary [U]; same MIT licence.
- **Ownership:** own the API, bindings and Behaviours. Keep Luau deliberately: it is mature, fuzzed and permissively licensed (MIT), and its owner, Roblox, maintains it with weekly releases.
- **Milestone (acceptance):**
  - the generated definition file exists for every global in `victus_script_api_1.2.json`;
  - a CI step runs `luau-analyze --definitions=victus.d.luau` over the template scripts with zero "unknown global" errors.

#### 2.9 graph (visual scripting)
- **Current state [V]:** a graph model that compiles to Luau, with functions, events, Delay, comment frames, breakpoints and pin values; 15 cases in `graph_tests.cpp`; editor `graph_panel.cpp`.
- **GDevelop and Construct [U]:** both centre no-code logic on event sheets (condition → action rows) rather than node graphs (see [GDevelop features](https://gdevelop.io/features); not re-verified in this session). VICTUS's Behaviours plus Inspector "Make it a..." cover the GDevelop "behaviours" half. There is no condition/action sheet [U: product decision].
- **Gap:** no graph diff/merge; Beta maturity.
- **Ownership:** Own. Priority P2. An event-sheet view compiling to the same graph IR is a candidate, but is not in the top 10 (L size).

#### 2.10 plugin
- **Current state [V]:** a C ABI 1.1 with manifests, dependency order, failure isolation and a Studio Plugins panel; 8 cases plus a smoke test. No sandbox (correctly documented as not for untrusted mods).
- **Godot comparison [V]:** GDExtension exposes the full engine API through a machine-readable `extension_api.json` and bindings ([Godot docs](https://docs.godotengine.org/en/stable/engine_details/engine_api/gdextension/what_is_gdextension.html)). Godot's AssetLib installs editor addons from inside the editor ([Godot installing plugins](https://docs.godotengine.org/en/latest/tutorials/plugins/editor/installing_plugins.html)).
- **Relevance:** low for normal users, high for the ecosystem later.
- **Ownership:** Own. Priority P3.
- **Milestone:** editor plugins can add a panel. Acceptance: `test_plugin.c` adds a panel and `editor_tests` asserts it renders under Xvfb.

#### 2.11 library (Asset Store)
- **Current state [V]:** 8 providers; installs are licence-gated (commercial use, modification and redistribution required); HTTPS via the system `curl` with an `=https` protocol restriction, size caps and timeouts (`http.cpp:98`); 23+2 cases with a fake HTTP client.
- **Godot comparison [V]:** Godot's AssetLib in the Project Manager offers templates and demos; in the editor it offers addons ([Godot AssetLib](https://docs.godotengine.org/en/latest/tutorials/assetlib/using_assetlib.html)).
- **Gaps [V]:**
  - no offline starter pack, so a normal user without a network has only the built-in materials;
  - HTML-backed providers (BigSoundBank, NPS, Kenney listing) can break silently, and no scheduled live-provider canary exists in CI;
  - sounds cannot be previewed before install.
- **Ownership:** own the catalogue and installer; keep the system curl deliberately. It avoids linking a TLS stack and inherits OS certificate stores. Risk: curl missing on old Windows builds (needs Windows 10 1803+ per the `http.hpp` comment).
- **Milestone:** a weekly CI job that queries each provider's search endpoint and fails on schema change. Acceptance: the job is green, and a deliberately broken fixture makes it fail.

#### 2.12 gameui
- **Current state [V]:** canvases and widgets, rich text, localisation with CLDR plurals for about 80 languages, HarfBuzz shaping; 20 cases plus a benchmark.
- **Gaps [V]:** no theme/style editor, no IME composition, no touch selection handles, never tried by a person.
- **Comparison [U]:** Godot provides a Theme editor, and Unity offers UI Toolkit with USS styling.
- **Ownership:** Own. Priority P2.

#### 2.13 editor (VICTUS Studio)
- **Breadth [V]:**
  - ~26.8k lines in 50 source files, built on Dear ImGui docking;
  - launcher with New/Recent/Samples pages; command palette; guide and lessons; safe mode; autosave/recovery;
  - export dialog; Asset Store; UI, BT, graph, material, sequencer and terrain editors;
  - profiler and debuggers; diagnostics dialog;
  - 97 test cases under Xvfb.

  Feature breadth is high for a pre-release engine.
- **Dear ImGui [V]:** pinned v1.93.0-docking. Upstream v1.93.1 (2026-11-26) is a patch release ([ImGui releases](https://github.com/ocornut/imgui/releases/tag/v1.93.1)).
- **Testing gap [V]:** viewport input is "tested through APIs rather than synthetic mouse events". Dear ImGui Test Engine automates real clicks and keys on named widgets, with screenshots. Its licence is free for open-source projects released under an OSI licence and for small entities, but it is not MIT ([Dear ImGui licences](https://www.dearimgui.com/licenses/); [imgui_test_engine](https://github.com/ocornut/imgui_test_engine)).
  - VICTUS (Apache-2.0, open source) qualifies for the free licence. Commercial forks above USD 2M turnover would need a paid licence, so it should be test-only, never shipped, and flagged for owner/legal review per THIRD_PARTY rule 10.
  - Alternative: drive the existing `demo_script.cpp` scripted-action runner with synthetic SDL events. That is first-party and has no licence question.
- **Packaging gaps [V]:** no Windows GUI subsystem, macOS `.app` or Linux `.desktop`/icon. Startup errors go to stderr only (`main.cpp:40`).
- **Accessibility gaps:** English only; ignores OS scaling; no screen-reader support (an inherent Dear ImGui limit [U]).
- **Ownership:** own Studio UX; keep Dear ImGui deliberately. Replacing the immediate-mode UI would be a huge rewrite with no user benefit now. Reconsider if accessibility or IME requirements become blocking.
- **Milestones:**
  1. Startup error dialog. Acceptance: `VICTUS_GPU_FAIL`-style injection at device creation shows `show_error_box`, verified via a test hook that records the message under Xvfb.
  2. Samples are found next to the executable. Acceptance: a unit test with a temp layout `bin/` plus `samples/`.
  3. Studio smoke test with synthetic mouse events: click New Project → No-Code Platformer → Create → Play → Stop under Xvfb plus lavapipe.

#### 2.14 apps/android and platforms/android
- **Current state [V]:**
  - the CI `android` job exports the 3D template, builds the APK with Gradle and runs `check_apk.sh`;
  - NDK r29 is pinned, while upstream r30 has been stable since 2026-09-08 and r31-beta1 exists ([NDK releases](https://github.com/android/ndk/releases));
  - Gradle in CI is 9.9.1, while upstream v9.9.4 was released 2026-12-10;
  - the latest AGP version is not verified in this session [U].
- **Gap:** never installed or run. An emulator lane on GitHub Linux runners with KVM (reactivecircus/android-emulator-runner) is a known pattern [U], and SwiftShader/ANGLE in the emulator provides GLES and Vulkan without a GPU [U]. This would turn "builds" into "launches and renders N frames".
- **Godot comparison [V]:** one-click deploy over adb to a connected device ([Godot 3.6 export docs](https://docs.godotengine.org/en/3.6/tutorials/export/exporting_basics.html)).
- **Ownership:** Own. Priority P1.

#### 2.15 tools (cli, release, deps, crash, setup)
- **`victus` CLI [V]:** broad (about 20 subcommands).
- **`release.py` [V]:** builds per-platform archives with split symbols, and its own tests run in CI. The symbolizer matches build-ids.
- **Dependency gate gap [V]:**
  - `victus_deps.py osv` relies on OSV. On 2026-12-19, OSV returned no vulnerabilities for `pkg:github/facebook/zstd@1.5.7` and "Vulnerability not found" for CVE-2026-124851, even though upstream's release notes link that CVE.
  - So the "dependencies" job passed while a security release was outstanding.
  - Add a `victus_deps.py outdated` command that queries the GitHub Releases API per pin. It should fail when a pin is behind a release whose notes match `CVE|security|vulnerab` (or warn on any lag).
- **Supply-chain provenance [V]:** GitHub artifact attestations (Sigstore-signed SLSA provenance, free for public repos, verify with `gh attestation verify`) can be added to release.yml with `actions/attest@v4` ([GitHub docs](https://docs.github.com/en/actions/how-tos/secure-your-work/use-artifact-attestations/use-artifact-attestations)). This is cheap and complements SHA256SUMS.
- **`tools/setup` [V]:** `install_deps.sh` and `check_env.py` are for source builds only.
- **Ownership:** Own. Priority P0 for the deps check.

#### 2.16 CI
- **Coverage [V]:** a good matrix: Linux, Windows and macOS in Debug and Release; ASan/UBSan and TSan; headless; clang-tidy; Android; a shader regeneration check.
- **P0 [V]:** `main` red since at least 2026-12-18 (run 50335298432 failed); 33 of the last 40 runs cancelled by `cancel-in-progress` on rapid pushes. Agents are committing faster than CI can finish (runs take 1h16m–2h7m).
  - Recommendation: a merge queue, or a "do not push to main while CI is red" rule; `cancel-in-progress` only on non-main refs (already the case for main [V: line 16]); a fast smoke lane.
- **Windows GPU [V]:** every Windows GPU suite is skipped because runners have no Vulkan ICD. mesa-dist-win ships lavapipe for Windows (latest 26.3.2, 2026-12-18 [V via GitHub API]). Installing it on the Windows runner and setting `VK_DRIVER_FILES` (or the older `VK_ICD_FILENAMES`) would run the GPU suites on Windows for the first time [U: needs a prototype]. That moves Windows rendering from "never executed" to "executed on a software rasteriser", the same evidence level as Linux today.
- **macOS [V]:** the GPU job runs on a paravirtualised GPU, and a particle test failed there on 2026-12-19. Thresholds may need per-backend tuning, as already done for lavapipe.
- **Ownership:** Own. Priority P0.

#### 2.17 packaging and distribution
- **Comparison [V]:**
  - Godot: self-contained zip, no installer; optional Steam, Scoop, Homebrew and Flathub for desktop integration ([Godot FAQ](https://docs.godotengine.org/en/latest/about/faq.html));
  - Unity: Hub-managed installs with per-platform "build support" modules ([Unity Hub add modules](https://docs.unity.com/en-us/hub/add-modules)).
- **Windows signing [V]:**
  - Microsoft lists Azure Artifact Signing at about USD 9.99/month (individuals in the USA and Canada only; organisations in the USA, Canada, EU and UK), OV certificates at USD 150–300/year, and SignPath Foundation as free for qualifying open-source projects ([Microsoft Learn](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/code-signing-options));
  - all of them still build SmartScreen reputation over time;
  - this needs maintainer identity or accounts: [!] owner action.
- **Linux [V]:** AppImage via linuxdeploy (`--executable`, `--desktop-file`, `--icon-file`, `--output appimage`) turns the archive into a double-clickable app ([AppImage docs](https://docs.appimage.org/packaging-guide/from-source/linuxdeploy-user-guide.html)). Note that linuxdeploy's last push was 2026-08-01 [V], so it is maintained but slow. VICTUS statically links SDL [V: THIRD_PARTY], so bundling is light.
- **macOS [U]:** an ad-hoc-signed `.app` bundle improves double-click behaviour; notarisation needs an Apple Developer account ([!] owner).
- **Ownership:** own the scripts; keep platform tools. Priority P0 (archives) / P1 (AppImage and `.app`).

#### 2.18 samples, docs, onboarding, website
- **Content [V]:**
  - the README "Your first game" path (Open → No-Code Platformer → Play → change Jump Speed → Export) is good and matches what GDevelop and Construct promise;
  - the website has 6 lessons with real screenshots;
  - Studio ships a Getting Started checklist and Help topics.
- **Problem [V]:** step 0 is a source build. The install lesson cannot become "download, extract, run" until a release exists (blocker 1).
- **Gaps:**
  - no measured "time to first play" from a clean machine;
  - English only;
  - no external usability test (the roadmap's 1.0 criteria already require one);
  - the samples-discovery bug means the shipped samples are invisible.
- **Milestone:** after the first pre-release, rewrite `website/learn/install.html` to "Download for Linux / Windows / macOS", with the build-from-source route moved to an "advanced" section. Acceptance: `victus_docs_lint` passes, and the link targets resolve to the release assets.
- **Ownership:** Own. Priority P1.

---

### 3. Top 10 implementable improvements (ranked by normal-user impact)

Every item can be verified on Linux with no GPU: lavapipe for Vulkan, Xvfb (or `SDL_VIDEO_DRIVER=offscreen`) for windows, and GitHub-hosted runners for Windows and macOS. Size: S is under 1 day, M is 1–4 days, L is over 1 week. All file paths exist on `main@0f245a0`.

#### 1. Get `main` green, then complete the first release dry run (P0, M)
- **Changes:**
  - `engine/core/include/victus/core/result.hpp:31`: default-initialise `Error::code` (and every field) so clang-tidy passes;
  - fix or re-threshold the TSan `tests/assets/skeleton_lod_tests.cpp:333` (`closed > 0.9f`; under TSan the measured saving is noisy);
  - fix or re-threshold the macOS `tests/render/gpu_particle_tests.cpp:1434`;
  - triage the Linux and Windows build-and-test failures from run 50434103447.
- **Then:** dispatch `release.yml` with `tag=v0.2.0` until all three platform jobs pass, and record the run in `docs/RELEASE_PROCESS.md` "Release history".
- **Process:** add a CONTRIBUTING/AGENTS rule not to push feature commits while `main` is red. Optionally add a concurrency group so a newer push does not cancel a nearly finished `main` run.
- **Verify:**
  - `gh run list --workflow ci.yml --branch main --status success` shows a run after the fix;
  - locally, `cmake --preset dev && ctest --preset dev -R "victus_core_tests|victus_asset_tests"` with `VK_ICD_FILENAMES` pointing at lavapipe;
  - a release dry-run artifact exists for all three platforms.

#### 2. Make the shipped editor find its samples (P0, S)
- **Change:** in `editor/app/main.cpp:146-150`, before falling back to `VICTUS_SOURCE_SAMPLES_DIR`, check `fs::executable_dir()/../samples`, which matches the archive layout written by `tools/release/release.py:209-217`. Then remove the "set VICTUS_SAMPLES_DIR" note from `release.py` and the KNOWN_LIMITATIONS "Studio samples page" bullet. Optionally move the resolution into a testable function `editor::resolve_samples_dir(exe_dir, env, source_dir)`.
- **Verify:** a new case in `tests/editor/studio_ux_tests.cpp` creates a temp `bin/` and `samples/hello_vix/sample.json`, and asserts the launcher's sample list is non-empty. Extend the release.yml "Packaged CLI runs" step with `victus_editor --page samples` under Xvfb or offscreen with a `--frames` exit [U: check that flag exists] and assert the log lists the samples.

#### 3. Show a readable error dialog when Studio cannot start, and ship GUI-subsystem binaries (P0, S)
- **Changes:**
  - `editor/app/main.cpp:40` `fail()`: also call `platform::Platform::show_error_box("VICTUS Studio could not start", …)`, with plain-language hints per stage. For `gpu`: "VICTUS needs a Vulkan driver (Windows/Linux) or Metal (macOS). Update your graphics driver…" plus a link to GETTING_STARTED troubleshooting;
  - do the same for `apps/player/main.cpp`; Android already does this;
  - `editor/CMakeLists.txt` and `apps/player/CMakeLists.txt`: `set_target_properties(... WIN32_EXECUTABLE ON)`, keeping stderr logging to the existing log file; add a Windows `.rc` with icon and version, and a macOS `MACOSX_BUNDLE` with an `Info.plist` template.
- **Verify:** a test runs `victus_editor` with `VICTUS_GPU_FAIL` or an invalid `SDL_GPU_DRIVER` and asserts exit code 1 plus a recorded dialog message (add an env hook `VICTUS_ERROR_BOX_LOG=<file>` so the box is written to a file in tests). Windows CI checks the PE subsystem with `dumpbin /headers` or Python `pefile`.

#### 4. Publish a v0.x pre-release with "download, extract, run" archives and an install page (P0, M; owner tags)
- **Changes:**
  - after item 1, follow `docs/RELEASE_PROCESS.md`: bump `CMakeLists.txt:3`, date the CHANGELOG section, tag `v0.2.0-rc.1` (published as a pre-release by `release.yml` `pre=(--prerelease)`);
  - add `actions/attest@v4` with `id-token: write` and `attestations: write` to the `publish` job;
  - rewrite `website/learn/install.html` and the README "Getting started" so the first route is the downloadable archive, with Gatekeeper/SmartScreen instructions (already drafted in RELEASE_PROCESS.md), and move build-from-source below it.
- **Verify:**
  - `gh attestation verify victus-*.tar.gz -R FAHTHIZ/VICTUS`;
  - the release.yml "Packaged CLI runs" step already runs `victus version`, `new` and `check`;
  - extend it to `victus run dist/smoke --frames 60` on Linux with lavapipe (`VICTUS_REQUIRE_GPU=1` already set);
  - `victus_docs_lint` passes.

#### 5. Export templates: cross-export desktop games from one machine (P1, M)
- **Changes:**
  - `tools/release/release.py`: add `export-templates/<platform>/victus_player[.exe]` (stripped) to each archive, and publish a combined `victus-X.Y.Z-export-templates.zip`;
  - `engine/player/include/victus/player/export.hpp` `ExportOptions`: add `platform` (host | linux-x86_64 | windows-x86_64 | macos-arm64);
  - `engine/player/src/export.cpp:43-45,443` `default_player()`: resolve from `executable_dir()/../export-templates/<platform>/` or a user templates dir;
  - `tools/cli/main.cpp:1456` gets a `--platform` option;
  - `editor/src/export_dialog.cpp:74` gets a platform combo that greys out missing templates with a "Download templates" button (download via the existing `library::http` curl client, verified against SHA256SUMS).
- **Comparison [V]:** Godot's Export Template Manager is the reference ([Godot export docs](https://docs.godotengine.org/en/stable/tutorials/export/exporting_projects.html)).
- **Verify:** on Linux, `victus export MyGame --platform windows-x86_64 --player <fixture.exe>` yields a folder with `MyGame.exe` and `game/game.vpak`. Unit test in `tests/export/export_tests.cpp` with a dummy template file. The Windows CI job runs the cross-exported game produced by the Linux job (artifact hand-off) headless for 10 frames.

#### 6. Luau autocomplete and type-checking outside Studio, plus "Open script in editor" (P1, M)
- **Changes:**
  - new CLI subcommand `victus api --luau-defs <out>` in `tools/cli/main.cpp`, generating `declare` statements from `engine/script/api/victus_script_api_1.2.json` (`globals`, `types`, `callbacks`), with members typed as `any` where the snapshot lacks signatures;
  - `engine/project/src/templates.cpp`: new projects get `.luaurc` and `.vscode/settings.json` with `"luau-lsp.types.definitionFiles": ["victus.d.luau"]`;
  - `tools/vscode-victus/package.json`: recommend the luau-lsp extension;
  - Studio: an "Open in external editor" action in the assets panel and Script Debugger (`editor/src/assets_panel.cpp`, `script_debugger.cpp`) using `SDL_OpenURL(file://…)` or the OS default; hot reload already picks up the changes.
- **Background [V]:** luau-lsp's `definitionFiles` mechanism ([luau-lsp](https://github.com/JohnnyMorganz/luau-lsp)); the Roblox Script Sync and LSP recommendation ([Roblox docs](https://create.roblox.com/docs/en-us/scripting/sync)).
- **Verify:** CI downloads `luau-analyze` from the pinned Luau release (0.747 tag, hash-checked) and runs `luau-analyze --definitions=victus.d.luau` over `engine/project` template scripts and `samples/**/*.luau`, expecting zero `UnknownGlobal`. A unit test asserts every global in the JSON appears in the output.

#### 7. Run the GPU suites on Windows CI with lavapipe-for-Windows (P1, M; prototype first)
- **Change:** `.github/workflows/ci.yml` build-and-test on `windows-latest`:
  1. download a pinned, hash-checked mesa-dist-win release (26.3.2, 2026-12-18 [V]);
  2. set `VK_DRIVER_FILES` to its `lvp_icd.x86_64.json`;
  3. set `VICTUS_REQUIRE_GPU=1` so suites fail instead of skip;
  4. run `victus_gpu_tests` plus the windowed swapchain smoke.

  Record mesa-dist-win as a CI-only dependency in THIRD_PARTY (Mesa is MIT; the mesa-dist-win packaging licence needs verification [U]).
- **Why it matters:** "Windows rendering has never been executed" (PLATFORM_SUPPORT.md) is the largest platform-evidence gap. This gives software-rasteriser evidence equal to Linux, without hardware.
- **Verify:** the CI log shows `victus_gpu_tests` passing on Windows. Update the `docs/PLATFORM_SUPPORT.md` Windows column from "Skipped" to "Vulkan via lavapipe (mesa-dist-win), CI".

#### 8. Upgrade security-relevant pins and add an "outdated/security" gate (P0, S–M)
- **Upgrades** (each a separate commit with hash, THIRD_PARTY row and CHANGELOG "Security" line):
  - zstd 1.5.7 → 1.6.0 (CVE-2026-124851 plus memory-safety fixes);
  - Monocypher 4.0.2 → 4.0.3 (Ed25519 timing leak);
  - SDL3 3.4.20 → 3.4.22 (SDL_GPU Windows/Vulkan fixes);
  - Luau 0.747 → 0.751 (runtime and debugger fixes);
  - Dear ImGui v1.93.0 → v1.93.1 (patch).
- **Where:** `cmake/VictusDependencies.cmake` (lines 32, 53, 333, 528) and `third_party/imgui`.
- **Gate:** add `outdated` to `tools/deps/victus_deps.py`, which compares each pin to `GET /repos/{owner}/{repo}/releases/latest`. It fails when the newer release notes match `CVE|security|vulnerab|timing leak|use-after-free|out-of-bounds`, and warns otherwise. Run it in the weekly `dependencies` job. Note that OSV missed the zstd CVE on 2026-12-19 [V].
- **Verify:**
  - `python3 tools/deps/victus_deps.py check && … osv && … outdated`;
  - `ctest --preset dev -R "victus_core_tests|victus_robustness_tests|victus_script_tests|victus_platform_tests"` under ASan;
  - the GPU suites on lavapipe for the SDL bump;
  - a release_tests-style unit test with recorded API JSON fixtures, so no network is needed.

#### 9. Studio smoke test with synthetic mouse and keyboard: "first game in 5 clicks" (P1, M)
- **Change:** extend `editor/src/demo_script.cpp`, which already has scripted actions such as `open` for the export dialog, with `click <widget label>`, `key <name>` and `wait <frames>`. Inject real `SDL_EVENT_MOUSE_BUTTON_DOWN/UP` and `SDL_EVENT_KEY_DOWN` events through `SDL_PushEvent`, positioned at ImGui item rects looked up by ID. That way the full input path (SDL → platform → ImGui → editor) is exercised, unlike the current API-level tests.
- **Script:** Launcher → New Project → No-Code Platformer → Create → Play → press D for 60 frames → Stop → File > Export Game → Export.
- **Assertions:** the player's x position increased; the export folder exists; zero error log lines.
- **Alternative:** Dear ImGui Test Engine. Its free licence covers OSI-licensed open-source use, but it is non-MIT, so owner/legal review is needed ([licence](https://www.dearimgui.com/licenses/)).
- **Verify:** a new ctest `victus_studio_first_game` under `xvfb-run` plus lavapipe on Linux CI. The same test runs on macOS CI (Metal) and, after item 7, on Windows. It is the first time the Windows/macOS editor is driven end to end, even if not by a person.

#### 10. OS-integrated packages: AppImage, macOS `.app`, Windows icon/zip, and Studio following OS DPI (P1, M)
- **Changes:**
  - `tools/release/release.py`: on Linux, run pinned linuxdeploy with `--executable victus_editor --desktop-file packaging/linux/victus-studio.desktop --icon-file assets/brand/... --output appimage`. linuxdeploy is a build-time tool and is not redistributed;
  - on macOS, assemble `VICTUS Studio.app` (bundle from item 3) and ad-hoc sign it with `codesign -s -`;
  - on Windows, embed the icon and version resource (item 3);
  - Studio DPI: in `editor/app/main.cpp:140`, set `default_ui_scale = 1.15f * SDL_GetWindowDisplayScale(window)` and clamp to the existing presets. Document that a user-chosen scale overrides it.
- **Background [V]:** the linuxdeploy flags are from the [AppImage docs](https://docs.appimage.org/packaging-guide/from-source/linuxdeploy-user-guide.html).
- **Owner actions [!]:** Windows Authenticode via SignPath Foundation (free for OSS) or Azure Artifact Signing, and Apple notarisation, need owner accounts ([Microsoft Learn signing options](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/code-signing-options)). They are not counted in this item.
- **Verify:**
  - Linux CI runs `./VICTUS_Studio-x86_64.AppImage --appimage-extract-and-run --version` [U: add a `--version` flag to the editor if missing];
  - macOS CI runs `codesign --verify` and `open -W -a "VICTUS Studio.app" --args --version`;
  - a unit test of the scale function with injected display scales 1.0, 1.5 and 2.0.

#### Also considered (not in top 10)
- **Android emulator lane (P1, M):** KVM on Linux runners plus SwiftShader in the emulator. Acceptance: the APK installs, launches and logs 300 frames rendered. Needs a prototype; emulator GPU emulation behaviour is unverified [U].
- **Offline starter asset pack (P2, M):** a CC0 bundle from Kenney or ambientCG shipped in the release archive and installed via `library::install`.
- **Event-sheet view over graph IR (P2, L):** a GDevelop/Construct-style no-code logic view.
- **`victus doctor` (P2, S):** in the shipped CLI, reports the Vulkan/Metal device, display scale, curl presence and writable data dir, reusing `tools/setup/check_env.py` logic in C++.
- **Real migration path test (P2, S):** in `tests/scene/migration_tests.cpp`.

---

### 4. Dependency status summary (this workstream)

| Dependency | Pinned | Latest upstream (date) | Status | Source |
|---|---|---|---|---|
| SDL3 | 3.4.20 | 3.4.22 (2026-12-01) | Behind 1 patch; SDL_GPU Windows/Vulkan fixes | [SDL releases](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22) |
| Luau | 0.747 | 0.751 (2026-12-18) | Behind 4 weekly releases; runtime and debugger fixes | [Luau releases](https://github.com/luau-lang/luau/releases/tag/0.751) |
| Dear ImGui | v1.93.0-docking `b916186e` | v1.93.1 (2026-11-26) | Behind 1 patch | [ImGui releases](https://github.com/ocornut/imgui/releases/tag/v1.93.1) |
| zstd | 1.5.7 | v1.6.0 (2026-11-23) | **Security release** (CVE-2026-124851 per upstream; not in OSV on 2026-12-19) | [zstd v1.6.0](https://github.com/facebook/zstd/releases/tag/v1.6.0) |
| Monocypher | 4.0.2 | 4.0.3 (2026-06-15) | **Security fix** (Ed25519 timing leak) | [Monocypher 4.0.3](https://github.com/LoupVaillant/Monocypher/releases/tag/4.0.3) |
| libdeflate | 1.27 | v1.27 (2026-12-01) | Current | [libdeflate v1.27](https://github.com/ebiggers/libdeflate/releases/tag/v1.27) |
| doctest | 2.5.3 | v2.5.3 (2026-07-06) | Current (test-only) | GitHub Releases API |
| Android NDK | r29 (29.0.14206865) | r30 (2026-09-08); r31-beta1 (2026-12-01) | Behind 1 stable | [NDK releases](https://github.com/android/ndk/releases) |
| Gradle (CI) | 9.9.1 | v9.9.4 (2026-12-10) | Behind patches (build-time) | [Gradle releases](https://github.com/gradle/gradle/releases) |
| AGP | 9.5.1 | not verified [U] | Unknown | — |
| system curl (Asset Store) | OS-provided | n/a | Version varies per OS; inherits OS patching | `engine/library/include/victus/library/http.hpp` |

Reference projects checked (not dependencies):
- Godot 4.8-stable (2026-12-10);
- GDevelop v5.6.289 (2026-12-09);
- Flecs v4.2.0 (2026-11-04);
- EnTT v4.0.0 (2026-07-23);
- luau-lsp 1.71.0 (2026-12-13);
- mesa-dist-win 26.3.2 (2026-12-18).

All dates are from the GitHub Releases API on 2026-12-19.

---

### 5. Uncertainties and things not verified
- Build time from a clean machine on 2 cores and in CI is not measured here; CI build-and-test jobs take 1h16m–2h7m including tests [V: run durations].
- Whether the exported Windows game is a console-subsystem binary is inferred from the missing `WIN32_EXECUTABLE` in `apps/player/CMakeLists.txt`; no binary was inspected.
- Whether lavapipe from mesa-dist-win works with SDL_GPU on GitHub Windows runners is untested and needs a prototype (item 7).
- Whether zstd CVE-2026-124851 affects VICTUS's one-shot decompression paths is not established; the upgrade is recommended anyway.
- Dear ImGui Test Engine licence applicability to VICTUS forks needs owner/legal review.
- The latest AGP version and SDL3's display-scale API exact name were not verified in this session.
- No test, build, benchmark or device run was performed by this agent.

