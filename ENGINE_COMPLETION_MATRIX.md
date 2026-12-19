# VICTUS engine completion matrix

**Purpose.** One table that says, for every subsystem, how far it is from the project's Definition of Done, what blocks it and what evidence exists. It complements, and does not replace, the per-subsystem limitations in [docs/KNOWN_LIMITATIONS.md](docs/KNOWN_LIMITATIONS.md), the ownership research in [docs/ENGINE_COMPONENT_MATRIX.md](docs/ENGINE_COMPONENT_MATRIX.md), the decision records in [docs/TECHNOLOGY_DECISIONS.md](docs/TECHNOLOGY_DECISIONS.md) and the [roadmap](ROADMAP.md).

**Baseline.** Created 2026-12-19 against `main` at `1bcaeb19` (ADR-0464), re-checked against the live tree rather than older status pages. Evidence columns count `TEST_CASE`s under `tests/<module>/` and source files under `engine/<module>/src/` (`rg -c TEST_CASE`, `wc -l`). A count is evidence that tests exist, not that they are sufficient.

**Honesty rules.** "Y" means the item exists and is exercised by an automated test or a shipped sample on `main`; "P" means partial (exists with documented gaps); "N" means missing; "-" means not applicable. No subsystem is marked production-ready: that needs a shipped external game and physical-hardware validation on its target platforms, and neither exists yet (see [Validation status](#validation-status)).

## Definition of Done (the 12 columns)

1. Impl: complete underlying implementation. 2. Integ: integrated with ECS/scene/runtime. 3. Studio: authoring workflow in VICTUS Studio. 4. API: public, documented C++ API. 5. Script: Luau and/or visual-graph access. 6. Data: serialization, import/export, migrations. 7. Diag: error handling, debugging, profiling. 8. Tests: unit + integration + regression. 9. Sample: realistic end-to-end sample or template using it. 10. Perf: measured performance and memory budgets. 11. Platform: validated on target platforms, limits documented. 12. Docs: user-facing documentation.

## Subsystem matrix

| Subsystem (module) | Maturity | 1 Impl | 2 Integ | 3 Studio | 4 API | 5 Script | 6 Data | 7 Diag | 8 Tests | 9 Sample | 10 Perf | 11 Platform | 12 Docs | Evidence | Biggest remaining work |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Core: jobs, memory, JSON, fs, logging, profiler zones (`core`) | Usable | Y | Y | - | Y | P | Y | P | Y | Y | Y | P | Y | 83 tests; ASan/UBSan/TSan lanes; `benchmarks/` | Allocation call stacks; one profiler per process |
| ECS (`ecs`) | Usable | Y | Y | P | Y | P | Y | P | P | Y | Y | P | Y | 11 tests; archetype benchmarks | No built-in system opts into parallel batches (ADR-0305); Luau/plugin systems cannot declare access |
| Scene, prefabs, serialization (`scene`) | Usable | P | Y | Y | Y | Y | Y | Y | Y | Y | P | P | Y | 29 tests + editor tests; deleted-part overrides (ADR-0478); list-element overrides (ADR-0482) | Per-element revert/apply menu in Studio; world-cell editing in Studio |
| World streaming (`world`) | Experimental | P | Y | P | Y | P | Y | P | P | P | P | N | P | 14 world tests; script test for `world.*` and cell callbacks (ADR-0472); CLI smoke partitions and exports a world | Data layers, cross-cell references, server-side cell ownership, cell editing in Studio, script-driven cell loading |
| Platform layer: SDL3 window/input/lifecycle (`platform`) | Usable on desktop Linux | Y | Y | - | Y | Y | - | P | P | Y | - | P | Y | 4 tests; input injection in editor/player tests | Windows/macOS never used interactively; Android never run on a device |
| RHI on SDL_GPU (`rhi`) | Usable on Vulkan (lavapipe), Metal (CI virtual GPU), GLES 3 (llvmpipe) | P | Y | - | Y | - | - | P | Y | Y | P | P | Y | Exercised by the 383 render GPU tests | D3D12 opt-in with built-in DXIL (ADR-0466), runtime surface shaders lack DXIL; no GPU timestamps; device loss inferred; no physical-GPU run |
| Shader compiler (`shadercompiler`, `tools/shaders`) | Usable | P | Y | P | Y | - | Y | P | P | Y | N | P | Y | CI `shaders --check`; render tests | DXIL column for all 74 built-ins (ADR-0466); runtime surface shaders have no DXIL and compile on the render thread with no disk cache |
| 3D rendering (`render`) | Usable for tested paths | P | Y | Y | Y | P | Y | P | Y | Y | P | N | Y | 383 tests with FLIP goldens | Dynamic GI beyond probes/bakes; virtualised geometry; area-light shadows; physical-GPU captures |
| 2D rendering (`render`, `tilemap`) | Usable | Y | Y | Y | Y | Y | Y | P | Y | Y | P | P | Y | tilemap 9 + render 2D goldens; platformer sample | Packed sprite atlases |
| Materials and shaders (`render`, `assets`) | Usable for tested paths | P | Y | Y | Y | P | Y | P | Y | Y | P | N | Y | Material graph and `.vmat` tests | Coat/sheen/anisotropy textures; screen-space subsurface |
| Lighting, shadows, GI, reflections, post (`render`) | Usable for tested paths | P | Y | Y | Y | P | Y | P | Y | Y | P | N | Y | Goldens for CSM, SSAO, SSR, TAA, volumes | Real-time GI, area-light shadows, post volumes for sky/shadows |
| Asset pipeline: import, cook, cache (`assets`) | Usable | P | Y | Y | Y | - | Y | Y | Y | Y | P | P | Y | 124 tests + parser fuzz (glTF, FBX, OBJ, images); meshopt/texture-transform tests (ADR-0465) | Draco, KTX2/Basis, WebP; compressed textures by default at import; interruptible imports |
| Streaming and residency (`assets`, `runtime`) | Usable, basic | P | Y | P | Y | - | Y | P | P | P | P | N | Y | Residency tests | Virtual texturing; budget covers render targets/particles; device-validated mobile budget |
| Physics: rigid bodies, joints, characters (`physics`) | Usable | Y | Y | Y | Y | Y | Y | Y | Y | Y | P | P | Y | 106 tests | Convex decomposition; networked ragdolls/vehicles |
| Destruction, cloth, vehicles (`physics`) | Experimental | P | Y | P | Y | P | Y | P | P | P | P | N | Y | Voronoi/cloth/vehicle tests; budget tests (ADR-0476): 320 fragments break in 15 ms and step in 2.1 ms, 10,000 cloth particles 1.7 ms, 32 cars 0.35 ms per step | Hierarchical fracture; skinned cloth; tracks and motorcycles |
| Animation: clips, state machines, blend spaces (`animation`) | Usable | Y | Y | Y | Y | Y | Y | P | Y | Y | P | P | Y | 129 tests; Studio controller editor with layers and bone masks (ADR-0488, ADR-0489) | Sync markers from importers, node graph and twist/marker editing in the controller editor |
| IK, foot placement, retargeting (`animation`) | Usable with gaps | P | Y | Y | Y | P | Y | P | Y | P | N | P | Y | IK/foot tests; chain pole and per-joint limit tests (ADR-0479); humanoid IK rig + Studio posing tests (ADR-0487) | Full-body IK, twist limits, humanoid retarget pose correction, bone-map editor |
| Motion matching (`animation`, ADR-0366) | Experimental | P | Y | P | Y | P | Y | P | P | N | P | N | Y | Motion-matching tests; crowd and search budget (ADR-0475) | Database tooling in Studio, sample game, budget on full-body rigs and phones |
| Characters, MIMIC human, body shape, eyes, expression (`human`, `animation`) | Experimental to Usable | P | Y | P | Y | P | Y | P | P | P | N | N | Y | human 10 + asset tests | First-party base mesh/topology; skin/eye shading; facial rig depth (docs/DIGITAL_HUMANS.md) |
| Hair and grooming (`groom`) | Experimental | P | P | N | Y | N | Y | P | Y | N | N | N | Y | 27 tests | Strand rendering and simulation in the renderer; Studio groom tool |
| Particles and VFX (`particles`) | Experimental | P | Y | Y | Y | Y | Y | P | Y | Y | P | N | Y | 51 tests + edit-mode preview and scrub editor tests (ADR-0484, ADR-0485) | GPU simulation tier, collision depth, authoring of complex graphs |
| Audio (`audio`) | Usable | Y | Y | Y | Y | Y | Y | P | Y | Y | P | P | Y | 51 tests; saved mix (ADR-0458) | Never heard on a physical device; no streaming DSP graph editor |
| AI: behaviour trees, perception, environment queries (`ai`) | Usable | P | Y | Y | Y | Y | Y | Y | P | Y | P | P | Y | 11 tests + script tests | Utility AI, more test depth for EQS |
| Navigation 3D/2D (`navigation`) | Usable | P | Y | P | Y | Y | Y | P | Y | Y | P | P | Y | 24 tests | 2D navmesh and avoidance; off-main-thread 2D planning |
| Traffic and procedural city (`traffic`, `procgen`) | Experimental | P | Y | P | Y | P | Y | P | P | P | N | N | Y | traffic 17, procgen 10, script test for `traffic.*` and routed arrival (ADR-0473) | Road editor in Studio, crowds, HLOD/impostors |
| Terrain, foliage, vegetation (`terrain`) | Experimental | P | Y | P | Y | P | Y | P | P | P | N | N | Y | 14 tests | Species assets with LODs, wind, biome brushes (docs/VEGETATION_PRODUCTION_SPEC.md) |
| Scripting: Luau (`script`) | Usable | Y | Y | Y | Y | Y | Y | Y | Y | Y | P | P | Y | 176 tests; debugger adapter smoke | Sandboxed mod permissions |
| Visual scripting (`graph`) | Beta | P | Y | Y | Y | Y | Y | P | P | Y | P | P | Y | `tests/graph` (6 cases, document model alone, headless), `tests/script/graph_tests.cpp` (16 cases, compile and run in the script host), 3 GPU-free material-graph cases in `tests/render/gpu_material_graph_tests.cpp` | Debugging/stepping parity with Luau; no performance budget for wide graphs or Studio editing of large graphs (chain graphs are gated, ADR-0474) |
| Behaviours, gameplay framework (`gameplay`) | Usable | Y | Y | Y | Y | Y | Y | P | Y | Y | P | P | Y | 34 tests | - |
| In-game UI (`gameui`, `text`) | Usable | P | Y | Y | Y | Y | Y | P | Y | Y | P | P | Y | gameui 20, text 14 | SDF text, CJK/system font fallback, R8 atlas |
| Dialogue and localization | Usable | Y | Y | Y | Y | Y | Y | P | P | Y | - | P | Y | Script tests; nested-choice tests (ADR-0481) | Lip sync beyond English |
| Sequencer and cinematics (`sequencer`) | Experimental | P | Y | Y | Y | Y | Y | P | P | P | N | P | Y | 15 tests + editor tests (key clipboard and scaling, ADR-0480) | Curve editor multi-select; camera rails |
| Networking and multiplayer (`net`) | Experimental | P | Y | P | Y | Y | Y | P | Y | P | P | N | Y | 39 net cases plus the Noise vector test | Cryptographer review of the unreliable-key step on top of Noise NX (ADR-0467); interest management |
| Studio editor (`editor`, `ui`) | Usable on Linux | P | Y | Y | P | - | Y | Y | Y | Y | P | P | Y | editor + studio_ux tests (GPU) | Real-time collaboration; undo for every panel; Windows/macOS interactive use |
| Packaging and export (`player`, `victus export`) | Usable on host platform | P | Y | Y | Y | - | Y | Y | Y | Y | P | P | Y | export tests; CLI smoke exports every template | Cross-platform export from one machine; signed releases |
| Plugins and modding (`plugin`) | Usable for trusted native code | P | Y | Y | Y | P | Y | P | P | P | - | P | Y | 8 tests + plugin smoke | Sandboxed, permissioned plugins; hot reload |
| Debugging, profiling, diagnostics | Usable for CPU | P | Y | Y | Y | P | Y | Y | P | - | P | P | Y | Diagnostics CLI test | GPU timings (blocked by SDL_GPU) |
| Asset Store (`library`) | Usable online | P | Y | Y | Y | - | Y | P | Y | - | - | P | Y | 23 tests | Offline starter pack; sound audition |
| Android | Incomplete | P | Y | - | Y | Y | Y | P | P | P | N | N | Y | APK built in CI | Never run on a device or emulator |
| iOS, Web, XR, consoles | Missing | N | N | N | N | N | N | N | N | N | N | N | P | - | Feasibility work first |
| Studio collaboration | Missing | N | N | N | N | - | N | N | N | N | N | N | P | docs/COLLABORATION.md | Entire system |

## Validation status

| Kind of evidence | State on 2026-12-19 |
|---|---|
| CI on `main` | Linux/Windows Debug+Release, Android, sanitizers, headless pass. macOS Debug/Release and clang-tidy failed at `1bcaeb19` (macOS `.app` export layout in two tests, a file-walk race, one use-after-move warning); fixed at `38fb2c02`, see the session log |
| Physical GPU (any vendor) | None. Every golden was produced on lavapipe/llvmpipe or CI's virtual Apple GPU |
| Physical Android device | None. The APK is built only |
| Windows rendering | D3D12 on WARP wired into CI (informational, ADR-0466); no result recorded yet; no physical Windows GPU run |
| Shipped external game | None |

## Dependency-aware execution plan

Ordered by the priorities of the completion mission: foundations and security first, then incomplete systems, then integration, then validation.

| # | Task | Depends on | Acceptance criteria | State |
|---|---|---|---|---|
| 1 | Green CI on `main` (macOS export tests, clang-tidy) | - | Every `VICTUS CI` job passes on a `main` push | Fix pushed at `38fb2c02`; waiting for CI |
| 2 | glTF meshopt compression and `KHR_texture_transform` (graphics item 4) | - | Meshopt fixture decodes to the same vertices/triangles as the uncompressed file; spec examples of the transform pass; corrupt streams fail with a message | Done (ADR-0465): local Release run, victus_asset_tests 128/128 cases, victus_robustness_tests 16/16 |
| 3 | stb security bump (BMP/GIF/empty-image fixes) | - | Pin updated, hash verified, parser fuzz cases still pass | Done: `21866938` (stb_image 2.34); `victus_deps.py check` clean; fuzz run pending local build |
| 4 | DXIL for built-in shaders, D3D12 opt-in (graphics item 1) | 1 | `compile_shaders.py --check` green with a DXIL column; `VICTUS_GPU_DRIVER=direct3d12` passes GPU tests on WARP in CI | Generator and RHI done, 74/74 shaders validated by dxc, DXBC header test added (ADR-0466); WARP CI result pending |
| 5 | Windows GPU tests through mesa-dist-win lavapipe (graphics item 2) | 1 | `victus_gpu_tests` runs on `windows-latest` | CI step added (ADR-0471, informational); waiting for the first Windows run |
| 6 | Disk shader cache and off-render-thread surface-shader compile (graphics item 7) | - | Second load of a project with surface shaders runs zero glslang compiles | Disk cache done (ADR-0468): `shader compiler: disk cache hits on reload…` checks zero glslang runs on reload, key changes and damage recovery; built-in shader compile test 0.50 s cold vs 0.02 s warm (local). Off-thread compile done (ADR-0469): `gpu: surface shaders compile on worker jobs with asynchronous loading` on lavapipe. Done |
| 7 | Compressed textures by default for 3D material imports without slowing `victus new` (graphics item 3) | - | New 3D project imports BC7 material maps; `victus new` time within 10% of today | Done (ADR-0470): `templates: starter material maps import as BC7`; cold `victus new` 43.5 s before and after (local Release, shared and shader caches off) |
| 8 | Dedicated visual-scripting test suite (`tests/graph`) | - | Graph compile/execute/serialize regression tests independent of the editor | Done: `victus_graph_tests` (format versions, pin rules, connect, damaged files, material round trip; 6 cases, 270 assertions locally). The earlier "0 tests" note was wrong: 16 script-host graph cases and 3 material-graph cases already existed. The new probes of duplicate/missing links and bad ids found no bug |
| 9 | Net secure handshake: spec-conformant Noise or vetted library, after specialist review | - | Interop test vectors from the Noise specification pass | Done (ADR-0467): noise-c Noise NX handshake and CipherStates; the cacophony vector test and 39/39 net cases (1,379 assertions) pass locally. Open: specialist review of the unreliable-key step |
| 10 | Physical hardware runs (Windows GPU PC, Apple Silicon, Android phone) | 1, 4, 5 | `tools/hardware/run_validation.sh` results folder per device in `docs/HARDWARE_VALIDATION.md` | Blocked: needs maintainer hardware |

## Session log (evidence for each completed item)

| Date | Commit | Item | Evidence |
|---|---|---|---|
| 2026-12-19 | (this commit) | Deterministic world streamer cell order (ADR-0477) | test reverses the cell list and checks 8 simultaneous unloads follow it; world tests 7,128 assertions pass locally |
| 2026-12-19 | 3cf882af | Physics budgets for destruction, cloth and vehicles (ADR-0476) | Release, 2-core sandbox: 10 walls x 32 pieces break in 15 ms, 2.1 ms per step after; 16 cloths (10,000 particles) 1.7 ms; 32 cars 0.35 ms per step; physics budget tests pass locally |
| 2026-12-19 | b312997d | Nearest-first motion matching search and crowd budget (ADR-0475) | search 110 to 20 us on 12,026 frames; animation tests 27,588 assertions pass locally |
| 2026-12-19 | `d0c42ca0` | Large-graph budget and linear-time graph reach (ADR-0474) | 12,001-node validate 139 ms to 27 ms; script tests 180/180, graph tests pass locally |
| 2026-12-19 | `44884028` | Traffic queries in the Luau API (ADR-0473) | script tests 179/179 (4,919 assertions) locally |
| 2026-12-19 | `ba96f525` | World streaming in the Luau API (ADR-0472) | script tests 177/177 (4,904 assertions), world tests pass locally |
| 2026-12-19 | `ee2d3156` | Windows GPU tests on lavapipe CI step (plan item 5, ADR-0471) | Step added; no Windows result yet (archive hashes checked locally, YAML parses) |
| 2026-12-19 | `e3a59ac8` | Starter maps import as BC7 (plan item 7, ADR-0470) | `templates: starter material maps import as BC7` (PSNR colour 46.9 dB, normal 32.0 dB); cold `victus new` 43.5 s before and after; texture-compression asset and GPU tests pass |
| 2026-12-19 | `e47ad63c` | Surface shaders compile on worker jobs under async loading (plan item 6, ADR-0469) | `gpu: surface shaders compile on worker jobs with asynchronous loading` plus the other surface-shader GPU tests, 8/8 cases on lavapipe (local) |
| 2026-12-19 | `72786794` | Disk shader cache for runtime compiles (plan item 6, ADR-0468) | victus_render_tests 90/90 cases, 59,667 assertions (local Release); cache test checks hit/miss counts, key changes and damaged-entry recovery |
| 2026-12-19 | `e634f2a4` | Noise NX through noise-c replaces the homegrown handshake (plan item 9, ADR-0467) | `noise: Noise_NX_25519_ChaChaPoly_BLAKE2b matches the cacophony test vector`; victus_net_tests 39/39 cases, 1,379 assertions (local Release) |
| 2026-12-19 | `46798a34` | `tests/graph` suite (plan item 8) | `victus_graph_tests` 6/6 cases, 270 assertions (local Release) |
| 2026-12-19 | `dfa49a44` | CI (macOS Release, run 50489239354): Studio re-export into a folder holding a previous `<Game>.app` was refused (the Studio checked only `export.json` at the top; it now shares `player::holds_previous_export` with the exporter); the Orion's Eyes blink test used a UUID-derived seed and missed the 8 s window in a few percent of runs (now seeded) | `skeleton lod: Orion's Eyes*` locally; macOS confirmation pending CI |
| 2026-12-19 | `38fb2c02` | CI: macOS export tests read the `.app` bundle; asset walks tolerate vanishing atomic-save temp files; clang-tidy use-after-move | CI run on `main` (see GitHub Actions for `38fb2c02`) |
| 2026-12-19 | `7aa93ebe` | glTF meshopt compression and `KHR_texture_transform` import (ADR-0465) | `tests/assets/gltf_extension_tests.cpp` |
| 2026-12-19 | `2a62817c` | DXIL for all 74 built-in shader variants, opt-in Direct3D 12 device, Windows WARP CI step (ADR-0466) | `shader compiler: built-in shaders carry validated DXIL for their stage` (local: 4/4 shader-compiler cases, 2154 assertions); WARP lane result pending |
| 2026-12-19 | ADR-0478 commit | Deleted prefab parts stay deleted through updates, nested resolves, reloads; Studio Restore | `victus_scene_tests` 38/38 cases, 755 assertions (local headless Release); 7 of the 9 new cases fail with the skip disabled; the Studio test case is checked by CI only (local GPU build not finished) |
| 2026-12-19 | ADR-0479 commit | FABRIK chain pole and per-joint limits; limits on both passes fix a stall (1.16 m short before, 3e-5 m after, 40 degree 4-bone case) | `victus_animation_tests` 128/128 cases, 27,542 assertions (local headless Release) |
| 2026-12-19 | ADR-0478 follow-up | Studio test for deleted prefab parts run locally | `victus_editor_tests` sequencer and prefab cases 10/10, 670 assertions (Vulkan on llvmpipe, Release), including the ADR-0478 case |
| 2026-12-19 | ADR-0480 commit | Sequencer key clipboard (copy, paste at playhead) and selection scaling with slope adjustment | `editor: sequencer copy, paste and scale of a key selection (ADR-0480)` 54/54 assertions (Vulkan on llvmpipe, Release) |
| 2026-12-19 | ADR-0481 commit | Dialogue choices with nested content (lines, branches, nested choices) | `victus_gameplay_tests` 37/37 cases, 1181 assertions; script conversation/dialogue cases 113/113 assertions (local headless Release) |
| 2026-12-19 | ADR-0482 commit | Prefab overrides of single array elements (`field[index]`) through mark, update, revert, nested detection and apply | `victus_scene_tests` 42/42 cases, 816 assertions (local headless Release); 3 of the 4 new cases fail with element diffing disabled |
| 2026-12-19 | ADR-0483 commit | CI fixes: constant-stack exec-chain emission, robust graph scaling gate, opt-in D3D12 fallback | `victus_script_tests` 180/180 cases, 49206 assertions (quick); new 10000-statement test segfaults on the previous compiler, passes now; Windows/macOS confirmation pending CI |
| 2026-12-19 | ADR-0484 commit | Studio edit-mode particle effect preview (selected effect or all, overlay with pause/restart/stop/speed/emit, one-shot replay) | `editor: particle effects preview in edit mode without touching the scene (ADR-0484)` on llvmpipe Vulkan, 56/56 assertions; particles suite 2021237/2021237 assertions (no regression from `set_filter`/`clear_simulation`) |
| 2026-12-19 | ADR-0485 commit | Studio effect preview scrub bar with deterministic seek | `editor: effect preview scrubs deterministically to any time (ADR-0485)` + ADR-0484 test on llvmpipe Vulkan, 80/80 assertions |
| 2026-12-19 | ADR-0487 commit | Humanoid IK rig (targets, poles, head look-at) and live edit-mode IK posing with Keep Pose in Studio | `ik: make_humanoid_ik_rig ...` (2 tests, 45/45 assertions), animation suite 27587/27587; `studio IK rig ... (ADR-0487)` on llvmpipe Vulkan 69/69; neighbouring feet/skeleton/effect tests 251/251 |
| 2026-12-19 | 1a95900c | Animate workspace focuses its Animation panel (was hidden behind Assets) | `studio workspace: every panel reopens ...` with a new dock-tab check, 276/276 assertions; screenshot of the Animate workspace checked |
| 2026-12-19 | ADR-0488 commit | Controller editing API plus the Studio Animation window Edit tab (states, blend spaces, transitions, conditions, parameters, undo, validated save with hot reload, New Controller) | `controller edit: ...` 3 tests 116/116, animation suite 27703/27703; `studio controller editor ... (ADR-0488)` on llvmpipe Vulkan 67/67 (save reloads the preview, trigger enters the new state); neighbouring animation/IK/palette/workspace tests 653/653; screenshot of the Edit tab checked |
| 2026-12-19 | ADR-0489 commit | Layer editing, bone-mask picker and per-layer state machines in the Studio controller editor; selected-tab overline for in-window tab bars | `controller edit: layers, bone masks and layer machines (ADR-0489)` plus the ADR-0488 tests 161/161, animation suite 27748/27748; `studio controller editor: layers ... (ADR-0489)` on llvmpipe Vulkan (saved layer plays Waving on fired trigger, affected nodes > 0) and ADR-0488 test 122/122; neighbouring Animation window/debugger/IK tests 412/412; layer-settings screenshot checked, bone tree only drawn by the test harness |
| 2026-12-19 | CI fix commit | GCC `-Wshadow=local` error in sequencer_panel.cpp (failing ubuntu Debug/Release and windows Debug in run 50515281644) and clang-tidy DeadStores in graph.cpp; new `tools/lint/check_gcc_warnings.py` | Logs of run 50515281644 read; `check_gcc_warnings.py` over 266 recently changed files: 0 failures, and it reproduces the CI error when the old line is restored; clang-tidy 18.1.8 (CI's version) on graph.cpp and the five new session files: 0 diagnostics. Not yet confirmed by a green CI run |
