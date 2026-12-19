# Technology Decisions

A candidate is not adopted until exact version, license, platform matrix and maintenance status are verified.

| Area | Current position | Status |
|---|---|---|
| Language | C++20 baseline | Provisional |
| Build | CMake + CTest | Implemented |
| Platform | SDL3 3.4.22 (window, input, gamepad, lifecycle) behind `victus::platform` | Accepted (ADR-0007) |
| Graphics | VICTUS RHI with SDL_GPU (Vulkan/Metal/D3D12) as first backend | Accepted (ADR-0003) |
| Shaders | GLSL 450 → SPIR-V (glslang) + MSL 2.1 (SPIRV-Cross), offline, committed | Accepted (ADR-0003) |
| ECS | Owned archetype ECS with SoA columns (`engine/ecs`) | Accepted provisionally (ADR-0004) |
| Scheduler | Owned job system (`core/jobs.hpp`); ordered, rate-limited systems with simulation LOD tiers | Accepted (ADR-0004, ADR-0165) |
| Physics | Box2D v3.2.0 (2D) and Jolt v5.7.0 (3D) behind `victus::physics` | Accepted (ADR-0009) |
| Navigation | Recast & Detour v1.6.0, tiled navmesh with per-tile rebuilds | Accepted (ADR-0019, ADR-0168) |
| Animation | Owned `victus::animation` sampling glTF channels, GPU skinning (ozz-animation rejected) | Accepted (ADR-0015) |
| Editor UI | Dear ImGui 1.93 docking on the VICTUS RHI | Accepted (ADR-0005) |
| Asset interchange | glTF 2.0 (cgltf 1.15); FBX and OBJ through ufbx 0.25.0. OpenUSD not evaluated | Accepted (ADR-0008, ADR-0173); USD open |
| Audio | miniaudio 0.11.26 behind `victus::audio` | Accepted (ADR-0010) |
| Scripting | Luau 0.747 (sandboxed VM, gradual types) behind `victus::script`; visual graphs compile to Luau | Accepted (ADR-0008, ADR-0058, ADR-0155) |
| Networking | ENet 1.3.18 behind `net::Transport`; Monocypher 4.0.3 for encrypted sessions | Accepted (ADR-0020, ADR-0028) |

The full list of pinned dependencies is printed by `python3 tools/deps/victus_deps.py list`.

**Numbering note.** Three ADR numbers were each used by two different decisions: ADR-0008 (scene format and asset pipeline; gameplay scripting language), ADR-0037 (packed vertex colour and fog; scene transitions) and ADR-0038 (sprite sheets; blended materials). They are kept as they are, because other documents cite them. Cite them with their topic, for example "ADR-0008 (scripting)". New ADRs continue from the highest number.

## ADR-0001 — C++20 dependency-light foundation
Accepted for bootstrap. Standard-library-only core gives CI a reliable baseline. Revisit C++23 only after compiler/platform validation.

## ADR-0002 — Main-branch delivery
Accepted by owner. Commit coherent verified increments directly to main; keep commits small, preserve history and never force-push.

## ADR-0003 — Graphics backend (accepted 2026-11-16)
**Problem.** VICTUS needs real 2D/3D rendering on Windows, Linux, macOS, Android and iOS now, without a multi-year investment in three native backends before any game can render, and without becoming a wrapper around another engine.

**Candidates.** bgfx (BSD-2; own shader language/toolchain and build system, renderer-level abstraction), Diligent Engine (Apache-2.0; large, heavy build), direct Vulkan + Metal + D3D12 (maximum control, largest cost), SDL_GPU from SDL 3.4.x (zlib; explicit modern API: command buffers, render/copy/compute passes, cycling resources, Vulkan/Metal/D3D12 backends, Android/iOS support, small).

**Decision.** Engine renderers program only against the VICTUS RHI (`engine/rhi/include/victus/rhi/rhi.hpp`: generational handles, formats, pipelines, passes, uploads, readback). Its first backend is SDL_GPU (`engine/rhi/src/rhi_sdl.cpp`). Render graph, renderers, materials, shaders and all scene logic are VICTUS-owned. Shaders are authored once in GLSL 450 using SDL's resource-set convention and compiled offline by `tools/shaders/compile_shaders.py` into SPIR-V + MSL embedded in `engine/render/generated/builtin_shaders.cpp`; CI verifies the generated file matches sources by SHA-256 without needing the tools.

**Evidence.** Vulkan via Mesa lavapipe 26 (Vulkan 1.4) headless and through an X11 swapchain under Xvfb: clear/readback, sprite batching, PBR + shadow-map scene, tonemap and HUD overlay verified by pixel probes and visual inspection (see STATUS.md).

**Risks / gaps.** Metal path compiles shaders to MSL but has not been executed on Apple hardware; D3D12 requires DXIL (not yet generated) so Windows currently uses SDL_GPU's Vulkan driver; no GPU timestamp queries in SDL_GPU 3.4 (CPU profiling only); bindless/ray tracing/mesh shaders are not available through SDL_GPU. **Revisit trigger:** a measured bottleneck or required feature that SDL_GPU cannot provide; a native backend would then be added behind the same RHI. DXC (linux release v1.9.2609) is the planned DXIL path.

## ADR-0007 — Platform layer (accepted 2026-11-16)
SDL3 3.4.22 (zlib), fetched by pinned URL + SHA-256 (`cmake/VictusDependencies.cmake`), statically linked; `VICTUS_USE_SYSTEM_SDL` allows distro packages. Engine code sees only `victus::platform` (windows, keyboard/mouse/gamepad/touch input, lifecycle events, clipboard). `VICTUS_WITH_GRAPHICS=OFF` builds the core headless without SDL (servers, simulations).

## ADR-0004 — ECS and scheduler (accepted provisionally 2026-11-16)
**Decision.** VICTUS owns its ECS (`engine/ecs`): archetype storage with one aligned SoA column per component, archetype add/remove edges, generational 32+32-bit entities, runtime-registered components (needed for scripting and editor-defined data), cached queries over archetypes with exclusion filters, deferred command buffers and parallel iteration via the existing VICTUS job system (chunked `parallel_for`). Structural changes during iteration assert. Scenes (`engine/scene`) layer identity (UUID), hierarchy (intrusive sibling lists in a `Hierarchy` component) and serialization on top; serialization is a registry of named component serializers so unknown components round-trip unchanged.

**Why not Flecs/EnTT now.** Both are MIT and excellent; adopting either would expose its API across editor, scripting and networking. A small owned core keeps the replication/serialization/scripting seams under VICTUS control. **Evidence so far:** `victus_bench_scene` (STATUS.md, Slice 3). **Still required:** an identical-workload comparison against Flecs and EnTT; if VICTUS is materially slower on iteration or structural changes, either optimise or adopt behind the `victus::ecs` API. The job system remains custom (Slice 1); Taskflow/enkiTS comparison is still open.

## ADR-0008 — Scene format and asset pipeline (accepted 2026-11-16)
- Scenes: JSON `{"format":"victus.scene","version":1,"entities":[...]}` with entity UUIDs, parent UUIDs and components sorted by name for diff-friendly files. Loading is 3-pass (create, parent, components). A binary cooked scene format is planned for shipped builds.
- Assets: every source file gets a `<file>.meta` sidecar (`victus_meta`, `uuid`, `importer`, `settings`) that is meant to be committed with the project. Cooked results go to `<project>/.victus/cache/<uuid>.vcooked` (header `VCOOK`, format version, key hash of source bytes + settings + importer version, dependency hashes); the cache is disposable. Invalid metas are reported, never silently overwritten; duplicated UUIDs (copied files) are reassigned.
- glTF: cgltf 1.15 (MIT, single header, no dependencies) chosen over tinygltf (pulls in JSON library + stb) and fastgltf (C++20, simdjson dependency, faster but larger). File access is sandboxed to the asset's directory; remote URIs are rejected.
- Layering note: `engine/assets` depends on `engine/render` only for CPU types (`Image`, `MeshData`); a future split of those types into a GPU-free module will let headless cookers drop the render dependency.

## ADR-0005 — Editor UI (accepted 2026-11-16)
**Decision.** The VICTUS editor (`victus_editor`) is built on Dear ImGui v1.93.0-docking (commit `b916186e`, MIT), vendored unmodified in `third_party/imgui`. Only the upstream SDL3 *platform* backend is used; rendering goes through VICTUS's own renderer in `engine/ui` on the VICTUS RHI, so the editor exercises the same GPU path as games (Vulkan verified, Metal/D3D12 via SDL_GPU). The editor is a library (`victus_editor_core`) plus a thin executable so it can be driven headlessly by tests.

**Candidates.** Qt 6 (LGPL-3.0/commercial; strong accessibility, text and native widgets but heavy packaging, dynamic-linking obligations and a second rendering stack); Avalonia/.NET (MIT but needs a managed runtime and a GPU interop layer); a custom retained UI (largest effort, no ecosystem). ImGui wins today on embeddability, licensing, one-process debugging and iteration speed.

**Risks / revisit triggers.** ImGui has limited accessibility (screen readers), IME and rich-text support and the docking branch API moves. Mitigation: editor features live in VICTUS code behind panels, undo commands and the scene/asset APIs, not in ImGui state, so a shell replacement does not touch engine data. Revisit before a 1.0 editor if accessibility or text-heavy tools (script editing, localisation) require it. Runtime game UI is a separate decision (Phase 9); ImGui is not the shipped game UI.

**Fonts.** ImGui's embedded ProggyClean/ProggyForever fonts (MIT, Tristan Grimmer / Disco Hello) are used; no other fonts are bundled.

## ADR-0006 — Original license
Selected: Apache-2.0 for original VICTUS code. Third-party components retain their own licenses/notices. Maintain SBOM.

## ADR-0008 — Gameplay scripting language (accepted 2026-11-16)
**Problem.** Games need fast-iteration gameplay code that hot reloads in the editor, cannot crash or hang the engine, is safe to run from downloaded projects and mods, and works on every target including iOS (no JIT allowed) and consoles.

**Candidates.** Luau 0.747 (MIT, Roblox; Lua 5.1-derived with gradual typing, a native `vector` type, a built-in sandbox and VM interrupts); Lua 5.4 (MIT; smaller, no sandbox or types, standard library must be stripped by hand); LuaJIT (MIT; fastest on x86/ARM64 desktop but its JIT is forbidden on iOS and consoles, interpreter-only there, and upstream releases are irregular); Wren (MIT; small community, no types); AngelScript (zlib; C++-like, weaker sandboxing story); C# via .NET/Mono (MIT; large runtime, AOT complexity on iOS/consoles, GC pauses); WebAssembly (safe and language-agnostic but needs a toolchain per language and an ABI for every engine call).

**Decision.** Embed Luau (VM + compiler only, fetched as the pinned 0.747 release tarball). `engine/script` owns one VM per `ScriptHost`, applies `luaL_sandbox` (read-only globals, per-module sandboxed threads), a tracking allocator with a hard memory limit and an interrupt-based per-call time budget (an infinite loop raises an error instead of freezing the editor). Scripts are `.luau` assets referenced by a serialized `ScriptComponent` (path + property overrides + enabled). The API (`entity`, `scene`, `input`, `time`, `log`) is VICTUS's own and goes through the scene/serializer registry, so scripts see the same component data as the editor and scene files. Faulted instances are disabled until their file is reloaded; errors go to the log/console with file and line.

**Evidence.** `victus_script_tests` (sandboxing, budget, memory limit, lifecycle, hot reload, properties), the three templates are fully scripted and played headlessly by `victus_project_tests` and `victus simulate` in CI; `victus_bench_script` Release p50 on 2 vCPU Xeon: 10 000 scripted entities `update` 3.89 ms (~0.39 µs/entity incl. transform read/write), 1M-iteration arithmetic loop 8.15 ms.

**Risks / revisit triggers.** Luau's native code generator is not used yet (interpreter only; evaluate on desktop once hot spots are measured). Type checking (Luau.Analysis) is not wired into `victus check` yet. A managed or WASM tier may be added later for heavy systems; C++ remains the language for engine systems. Visual scripting is deferred and will compile to the same runtime API.

## ADR-0009 — Physics engines (accepted 2026-11-16)
**Problem.** VICTUS needs production-grade 3D and 2D rigid-body physics (shapes, dynamic/kinematic/static bodies, triggers, queries, contact events) that is deterministic enough for tests, scales across worker threads, runs on mobile CPUs and has a permissive license for commercial games.

**Candidates.** 3D: Jolt Physics v5.7.0 (MIT, Jorrit Rouwe; used by Horizon Forbidden West and Godot 4.4+ as its default 3D backend); PhysX 5 (BSD-3-Clause; very capable but a heavy build, GPU features NVIDIA-only); Bullet 3 (zlib; mature but largely unmaintained); a custom solver (years of work). 2D: Box2D v3.2.0 (MIT, Erin Catto; v3 rewrite with SIMD solver, multithreading via task callbacks, sensor events); Chipmunk2D (MIT; inactive); a custom 2D solver.

**Decision.** Jolt 5.7.0 and Box2D 3.2.0, fetched as pinned release tarballs with SHA-256 verification, built as third-party targets without VICTUS warning flags, behind one owned API (`victus::physics`). Scenes only see VICTUS components (`RigidBody`, `Collider`, `RigidBody2D`, `Collider2D`) that are serialized, reflected into the editor inspector and exposed to Luau; the backends never leak into public headers. `PhysicsWorld` syncs components to bodies (create/update/destroy, kinematic targets, teleports), steps in `Simulation` FixedUpdate, writes dynamic transforms back, and publishes sorted per-tick contact/trigger events that `ScriptHost` dispatches as `on_collision_enter/exit` and `on_trigger_enter/exit`. Both solvers run on the engine `JobSystem` when one is supplied. Build choices: Jolt `CPP_RTTI_ENABLED=ON` (needed to subclass `JobSystemWithBarrier` without undefined typeinfo), AVX/AVX2/AVX-512 off so binaries run on any x86-64 (SSE4.2 baseline; ARM64 uses NEON), `OBJECT_LAYER_BITS=32` with a VICTUS-encoded (layer, mask, motion) object layer so per-collider masks and the 16x16 layer matrix are honoured.

**Evidence.** `victus_physics_tests` (falling bodies come to rest on ground in both dimensions, kinematic platforms carry bodies, triggers, layer masks, raycasts/overlaps, velocities/forces/impulses, teleports, reparenting, determinism of repeated runs, serialization round-trips); `victus_script_tests` physics case; `victus_project_tests` plays the 2D platformer on Box2D (land, run to the wall, jump, collect coins via triggers) and the 3D template (crate stack settles, the kinematic ball knocks it over); `victus_bench_physics` (see STATUS).

**Risks / revisit triggers.** Cross-platform bit-exact determinism is not claimed (Jolt supports it with `CROSS_PLATFORM_DETERMINISTIC`, which costs speed; revisit for lockstep networking). Character controllers (`JPH::CharacterVirtual`), joints, mesh/convex-hull colliders and 2D polygons are not exposed yet. If either upstream stalls, the owned component API allows swapping the backend without touching scenes or scripts.

## ADR-0010 — Audio engine (accepted 2026-11-16)
**Problem.** Games need low-latency playback of sound effects and streamed music, mixing buses with volume/mute, 3D spatialization following scene transforms, and decoding of common formats, on desktop and mobile, with headless tests that can assert real mixed output.

**Candidates.** miniaudio 0.11.26 (single-file C, public domain or MIT-0, David Reid; backends for WASAPI, CoreAudio, ALSA/PulseAudio/JACK, AAudio/OpenSL ES, Web Audio; built-in WAV/FLAC/MP3 decoders, node graph, spatializer); SDL3 audio (already linked, but only device/streams: no decoding, mixing or spatialization); OpenAL Soft (LGPL, dynamic linking constraints); FMOD/Wwise (proprietary, per-title licensing); SoLoud (zlib; less active).

**Decision.** miniaudio 0.11.26 fetched as a pinned release tarball (SHA-256 verified) and compiled from one implementation unit (`engine/audio/third_party/miniaudio_impl.c`) with `MA_NO_ENCODING`, stb_vorbis from miniaudio's `extras/` for Ogg Vorbis, warnings disabled, behind an owned API (`victus::audio`). stb_vorbis is compiled from a copy patched at configure time for memory-safety bugs found by fuzzing (see THIRD_PARTY_AND_LICENSES.md). `audio::inspect_clip` decodes a clip from memory with the same decoders, without an engine, to validate it. Scenes see only `AudioSource`/`AudioListener` components (serialized, reflected into the inspector, exposed to Luau). Six fixed buses (Master, Music, Sfx, Ui, Ambient, Voice) are miniaudio sound groups under Master. `AudioEngine::create` falls back to a no-device engine when no output exists (or `VICTUS_NO_AUDIO=1`), and `render()` pulls mixed frames from that engine so tests assert actual sample output. On Apple, `MA_NO_RUNTIME_LINKING` links CoreAudio/AudioToolbox directly (required for iOS App Store builds).

**Evidence.** `victus_audio_tests` (6 cases: null-device mixing of a WAV clip with non-silent output, finishing and looping, bus volume/mute, pause/stop; spatial attenuation by listener distance and panning; one-shot reaping, voice cap and bad-clip reporting; streamed Ogg Vorbis and FLAC decoding; component serialization and system-driven playback; MP3 is decoded by miniaudio but not covered by a test file), script audio case in `victus_script_tests`, template audio assertions in `victus_project_tests`, `victus_bench_audio` (see STATUS).

**Risks / revisit triggers.** No DSP effects (reverb, filters, ducking) or HRTF exposed yet; Opus is not decoded; streaming reads files directly (no packed-archive VFS yet, revisit with `victus export`). Device hot-plug relies on miniaudio's default rerouting.

## ADR-0011 — Game packaging and the `.vpak` archive (accepted 2026-11-16)
**Problem.** Games must ship as a runnable folder that contains no editor-only data (source images, glTF, `.meta` files), never runs importers on players' machines, loads fast on mobile storage, and can be checked for corruption.

**Candidates.** Loose folders (simple, but slow to open thousands of files on mobile, easy to tamper with and ship sources by mistake); zip via miniz/libzip (standard tooling, but zip's central directory and per-entry extras add parsing surface and compression is per-entry deflate only); PhysicsFS (zlib; full VFS but another dependency and C-style global state); an owned archive format.

**Decision.** An owned, deliberately small format (`victus/core/pack.hpp`): 40-byte header, 16-byte-aligned payloads, a table of contents with sanitized relative paths, per-entry FNV-1a 64 checksums verified on every read and a TOC checksum verified on open; offsets and sizes are bounds-checked against the file, duplicate or escaping paths are rejected. Entries are written in sorted order, so the same project exports byte-identical packs. A codec field is reserved (only "stored" today). `fs::mount(root, pack)` overlays a pack on a folder so `read_binary/read_text/exists/list_files` transparently read pack entries; everything above core (projects, scenes, scripts, audio through a miniaudio VFS, cooked assets) works unchanged. `AssetDatabase::open_packaged` reads an asset index written at export instead of scanning and never imports or writes. `victus export` validates scenes and scripts before writing, copies the player, embeds third-party license texts collected at configure time from the pinned dependency sources, and writes an `export.json` manifest.

**Evidence.** `victus_core_tests` pack and mount cases (round trip, reproducible output, corrupted payload/header/TOC/truncation detection, path escapes, overlay precedence and listing), `victus_export_tests` (export contents, packaged texture/model/scene/script/audio loading from a mounted pack with nothing written next to it, re-export, refusal to write into unrelated or in-project folders, broken-script and missing-reference failures), `victus_cli_smoke` exports all three templates and runs each exported game headless with a screenshot.

**Risks / revisit triggers.** No compression yet (cooked textures are uncompressed RGBA8 mip chains; GPU texture compression and LZ4/zstd are the next size wins). Packs are read with buffered reads, not memory-mapped. FNV-1a detects corruption, not tampering; signing is a later item. Export targets the host platform only.

## ADR-0012 — Scalable rendering quality pipeline (accepted 2026-11-16)
**Problem.** The 3D renderer must look close to modern high-end engines on desktop while the same content runs on phones. Every expensive effect therefore needs a cheaper fallback and a switch, chosen per project and overridable per run, without content changes.

**Candidates.** Deferred shading (G-buffer bandwidth is the main cost on tile-based mobile GPUs); forward with a depth prepass (cheap on tilers, MSAA/FXAA friendly, gives SSAO its depth); clustered forward (better for hundreds of lights, more complexity than today's 16-light limit needs); ray-traced AO/shadows (not available on most mobile hardware).

**Decision.** Forward HDR PBR with an optional depth prepass that feeds SSAO (Alchemy/SAO, optional half resolution + depth-aware blur), cascaded shadow maps (1–4 cascades in a 2×2 atlas, practical split scheme, texel snapping, dithered cascade transitions, optional soft PCF), dual-filter bloom (13-tap Karis downsample, tent upsample, 3–6 levels), GPU auto exposure (64×64 log-luminance → 1×1 R32F ping-pong with separate brighten/darken adaptation speeds), selectable tonemappers (ACES fitted, Khronos PBR Neutral, Reinhard, none) with exposure compensation, saturation, contrast and vignette, then FXAA 3.11. `RenderSettings::preset(QualityTier)` defines Low/Medium/High/Ultra (Low: 0.75 render scale, 1 hard cascade, no SSAO/bloom, 4 lights; Ultra: 4 cascades, full-res 16-sample SSAO, 6 bloom levels); `sanitized()` clamps hand-written values. Per-scene look lives in the reflected `Environment` component; the tier lives in `victus.project` (`rendering.quality`, `rendering.render_scale`) and can be overridden with `--quality`. Each pass is a render-graph node, so disabled effects cost nothing.

**Evidence.** `victus_gpu_tests` "gpu quality" cases (8): pass counts per tier, distant casters shadowed only with CSM, SSAO darkening a crease but not open floor, bloom halo around an emissive, auto exposure normalising dark and bright scenes and adapting over time, tonemapper/grading differences, FXAA reducing hard step edges, render scale; Environment component end-to-end case; `victus_render_tests` preset/sanitize cases; `victus_cli_smoke` runs each template at every tier. Timings in STATUS are llvmpipe CPU numbers only.

**Risks / revisit triggers.** No temporal AA/upscaling, motion blur or depth of field yet; point lights are capped at 16 (move to clustered forward when scenes need more); no reflection probes or GI; tiers are not yet validated on physical mobile GPUs. Revisit the prepass on tilers if measurements show it costs more than it saves.

## ADR-0013 — Automatic GPU instancing (accepted 2026-11-16)
**Problem.** Scenes repeat the same mesh and material many times (foliage, props, crowds). One draw call per object makes CPU submission the bottleneck long before the GPU is busy, which is worst on mobile drivers.

**Candidates.** Explicit instancing components authored by users; automatic batching of identical draws with per-instance vertex data; GPU-driven culling with indirect draws and storage buffers (best scaling, but needs compute culling and multi-draw-indirect, which are not uniformly available on SDL_GPU targets and older mobile GPUs).

**Decision.** Automatic instancing inside `SceneRenderer`: every mesh draw is instanced (a single object is a batch of one), with model and inverse-transpose normal matrices (112 bytes) in a per-frame vertex buffer at slot 1 using instance step rate. Visible draws are sorted by pipeline, base texture, a mesh+material key, then distance; runs with the same mesh and exactly equal material (checked field by field, not just by hash) become one `draw_indexed` with N instances. Shadow cascades batch by mesh only. Each pass binds its own contiguous instance range by offset (no reliance on base-instance support). The instance buffer grows geometrically and is uploaded with `discard` so in-flight frames are renamed instead of stalling. `RenderSettings::instancing` turns batching off for A/B comparison. Indirect, GPU-driven culling stays a later option.

**Evidence.** `victus_gpu_tests` "gpu instancing" cases (identical image with batching on/off within 1 LSB, batch counts in main/prepass/shadow passes, materials and meshes never merged, buffer growth across frames). `victus_bench_render`: 4 096 cubes, Low tier, 320×180 on llvmpipe: 21.8 ms instanced vs 258.8 ms unbatched (p50).

**Risks / revisit triggers.** Front-to-back order is only kept within a batch, so heavy overdraw scenes on the Low tier (no prepass) may lose some early-z benefit; instances are rebuilt every frame (no persistent static batches yet); skinned meshes will need their own path.

## ADR-0014 — Character controller and physics joints (accepted 2026-11-16)
**Problem.** Games need a player character that walks on slopes, climbs stairs, stands on moving platforms and pushes objects without the jitter and tunnelling of a plain rigid body, plus doors, levers, pendulums, ropes and breakable connections. Both must stay behind owned `victus::physics` types so the backend can change.

**Candidates.** A dynamic rigid-body capsule (`JPH::Character`): simple, but friction and stepping need hacks and it is pushed around by the solver. Jolt `CharacterVirtual`: collision-query based, moved by the game each step, with built-in stair walking, floor sticking and contact callbacks. An owned kinematic sweep controller: full control but duplicates work Jolt already ships and tests. For joints: expose Jolt constraint types directly vs a small owned `Joint` component that maps to them.

**Decision.** `CharacterController` component backed by `JPH::CharacterVirtual` (Jolt 5.7.0) with a capsule whose bottom sits at the entity origin and an inner rigid body (`mInnerBodyShape`) so raycasts, triggers and other bodies see the character. Characters are updated before each rigid-body step: ground velocity update, ground-relative desired velocity with exponential air control, gravity only along the ground normal while supported on a walkable slope, then `ExtendedUpdate` with stair step-up and stick-to-floor set to `step_height`. `push_force` sets the maximum force the character exerts on dynamic bodies (`mMaxStrength`). `Joint` component (fixed, point, hinge, slider, distance) references the connected entity by UUID (nil = world); body 1 is the connected body so angles and slider positions measure this entity. Limits, velocity motors (force/torque limited) and a break force (constraint impulse / dt checked after every step, then `SetEnabled(false)`) are supported; a `GroupFilter` gives every body its own group and skips pairs that share a non-colliding joint. Constraints are rebuilt only when bodies or non-motor fields change, and are removed before their bodies.

**Evidence.** `victus_physics_tests` 16 character/joint cases (see STATUS Slice 11), script and template tests, and `victus_bench_physics`: 256 characters step in 0.514 ms p50 on one 2.9 GHz Xeon thread. Sources: Jolt `CharacterVirtual` reference and architecture/constraints documentation (RESEARCH_REGISTER).

**Risks / revisit triggers.** Character capsules only (no crouch shape swap or custom shapes yet); characters are updated serially; 2D (Box2D) has no character controller or joints yet; no cone, swing-twist, 6-DOF or ragdoll joints and no position motors. Revisit the serial update if scenes need thousands of characters.

## ADR-0015 — Skeletal animation and GPU skinning (accepted 2026-11-16)
**Problem.** Characters need imported skeletal animation that plays, loops and cross-fades, is scriptable, renders with correct shadows and depth, and scales to hundreds of characters on mobile-class CPUs and GPUs.

**Candidates.** A third-party runtime (ozz-animation: excellent SoA sampling, but an extra offline format and dependency); CPU skinning (simple, but per-vertex work and buffer uploads every frame scale badly); GPU skinning with a per-draw joint palette; animating joints as ordinary scene entities vs a hidden pose buffer.

**Decision.** An owned `victus::animation` module that samples glTF 2.0 channels directly from the cooked model (STEP, LINEAR with normalized shortest-path quaternions, CUBICSPLINE, clamped ends). Joints stay ordinary scene entities bound by node name under the animator's root, so the editor, scripts, physics attachments and the existing transform propagation all see animated bones; the system writes local transforms in `Phase::Update` and evaluates animators in parallel with `parallel_for`. Skinning runs on the GPU: a separate `SkinVertex` stream (4 × u16 joints + 4 × f32 weights) and skinned vertex-shader variants for the main, pre-pass and shadow passes read a joint palette from a storage buffer; palettes are computed relative to the mesh entity so the skinned node transform is ignored as glTF requires; skinned draws of the same mesh and material still instance, each instance indexing its own palette range. The importer keeps the four strongest influences from up to two JOINTS/WEIGHTS sets and renormalizes them.

**Evidence.** `victus_animation_tests`, asset round-trip tests and pixel-probed `gpu skinning` cases (STATUS Slice 12); `victus_bench_animation`: 1 024 characters × 32 joints update in 1.481 ms on one thread and 0.827 ms with jobs (p50, 2 vCPU 2.9 GHz Xeon, 0 allocations). Source: glTF 2.0 specification skins and animations sections (RESEARCH_REGISTER).

**Risks / revisit triggers.** Entity-per-joint costs ECS memory for very large crowds; revisit with a compact pose buffer plus GPU-side palette generation if crowds reach thousands of animated characters. No dual-quaternion skinning (volume loss at twisting joints), blend trees, state machines, root motion, IK, retargeting or morph targets yet.

## ADR-0016 — Particles and VFX (accepted 2026-11-16)
**Problem.** Games need fire, sparks, smoke, dust and pickup effects that look good in the HDR pipeline (glow through bloom, no hard edges where sprites cut into geometry), are scriptable and deterministic, run on mobile-class GPUs, and work in both 2D and 3D scenes.

**Candidates.** GPU-simulated particles (compute shaders + indirect draws: scales to millions, but needs compute in the RHI, makes scripting/readback and determinism harder, and mobile GPUs pay for it in bandwidth); CPU simulation with instanced billboards; a third-party VFX runtime (e.g. Effekseer: rich authoring, but a large dependency with its own renderer integration).

**Decision.** An owned headless `victus::particles` module: a serialized `ParticleEmitter` component (rate, bursts per cycle, duration/loop, cap, point/sphere/cone/box shapes, speed, gravity, drag, size/colour over life with HDR intensity, spin, alpha/additive blend, optional texture, softness, 2D layer, seed) with hidden runtime state. Each emitter owns a PCG32 stream (seeded from `seed` or its entity UUID) and is simulated independently in `Phase::PostUpdate` (after scripts and physics move emitters), in parallel through `parallel_for`, so results are bit-identical serial or threaded. Each update produces 48-byte billboards that share `render::ParticleInstance`'s layout, so the runtime submits them without conversion. The renderer draws them as instanced camera-facing quads (six vertices from `gl_VertexIndex`, one instance per particle) in an HDR pass after the opaque forward pass, without a depth attachment: the fragment shader reads the scene depth texture, discards fragments behind geometry and fades near it (soft particles). Batches are frustum-culled by their bounds and drawn back to front; alpha batches sort their particles back to front, additive batches do not need to. 2D scenes draw the same billboards through `SpriteBatch`, which gained an additive pipeline.

**Evidence.** `victus_particles_tests` (10 cases incl. serial vs job-system byte equality), 4 pixel-probed `gpu particles` cases, template and script tests (STATUS Slice 13). `victus_bench_particles`: 64 emitters × 256 particles (16 384 live, steady state) update in 0.236 ms on one thread and 0.129 ms with jobs (p50, 2 vCPU 2.9 GHz Xeon, 0 allocations). Source: Lorach, "Soft Particles" (NVIDIA, 2007) (RESEARCH_REGISTER).

**Risks / revisit triggers.** CPU cost and upload bandwidth grow linearly; revisit with GPU simulation when scenes need more than ~100k live particles. No collision, trails/ribbons, flipbooks, curves editor, sub-emitters, lighting of particles or shadow casting yet; additive 2D colours are clamped to LDR.

## ADR-0017 — 2D character mover, one-way platforms and 2D joints (accepted 2026-11-16)
**Problem.** 2D games need a platformer-grade character (crisp, non-bouncy movement, ground detection, slopes, one-way platforms you jump through and drop off, pushing crates) and joints (chains, bridges, swinging props, wheels, motors), scriptable through the same Luau API as the 3D `CharacterController`/`Joint` (ADR-0014).

**Candidates.** A dynamic `RigidBody2D` driven by velocity plus raycast grounding (what the 2D template used: simple, but contact friction/restitution make it bouncy and sticky on edges, and one-way platforms need custom contact handling anyway); a kinematic body with hand-written sweeps; Box2D 3.2's geometric mover API (`b2World_CollideMover` + `b2SolvePlanes` + a sweep + `b2ClipVector`, as in its `geometric_mover.cpp` sample).

**Decision.** `CharacterController2D` (capsule `size`, `max_slope`, `snap_distance`, `gravity_scale`, `push_force`, `air_control`, layer/mask) uses the Box2D mover: each fixed step integrates a velocity model matching the 3D controller (desired velocity plus the ground body's point velocity on the ground (riding kinematic and dynamic platforms), `air_control` blend in the air, gravity), then up to 5 iterations of collide (5 mm skin) → plane solve → shape cast, clipping velocity against the solved planes; a 2 cm downward probe decides `grounded` against `max_slope`, and the character snaps down within `snap_distance` while walking. A kinematic inner capsule follows the mover through `b2Body_SetTargetTransform`, so raycasts, triggers and other bodies see it; dynamic bodies in the way get an impulse capped at `push_force × dt`. `Collider2D.one_way` platforms are filtered in two places: the mover rejects a one-way plane unless the bottom of the capsule's lower circle is above the platform's closest point (with `drop_through(seconds)` suppressing all one-way planes for a short window), and dynamic bodies use Box2D pre-solve/continuous callbacks (contact normal within ~45° of up and not already penetrating more than 8 cm). `Joint2D` (weld, revolute, prismatic, distance, wheel) maps 1:1 to Box2D 3.2 joints with limits (degrees or metres), springs (Hz/damping ratio), motors, `break_force` (checked against the constraint force/torque each step) and `collide_connected`; a nil `connected` attaches to a static anchor body at the world position of `anchor`. Joints are rebuilt when either body is rebuilt or the component changes, like the 3D joints.

**Evidence.** `victus_physics_tests` "2D character …"/"2D joint …" (13 cases), `victus_script_tests` "script: 2D character, one-way drop-through and 2D joint motor", the 2D template test (jump up through the one-way ledge, land, drop back through, lantern joint active) (STATUS Slice 14). Release `victus_bench_physics` (p50, 2 vCPU 2.9 GHz Xeon, one 1/60 s step): 64 2D characters 0.154 ms, 256 0.862 ms; 200 swinging chain links 0.226 ms, 1 000 links 1.19 ms. Sources: Box2D v3.2.0 samples and `collision.h`/`world.h` mover API (RESEARCH_REGISTER).

**Risks / revisit triggers.** The mover has no explicit step-up (ledges are climbed only as far as the capsule's rounding slides over them) and no rotating-platform angular carry; one-way filtering for dynamic bodies is per contact and can let fast thin bodies through. Revisit with ground-velocity inheritance and a Box2D upgrade if the mover API changes.

## ADR-0018 — In-game UI (accepted 2026-11-16)
**Problem.** Games need HUDs and menus that scale with the screen, are authored as scene data, scriptable from Luau and drawn in both 2D and 3D views.

**Candidates.** Dear ImGui widgets directly (immediate mode, editor-styled, not scene data); RmlUi (HTML/CSS, large surface); commercial middleware (Noesis, Coherent: licensing); owned retained components with a small layout core.

**Decision.** Owned retained ECS components in `engine/gameui` (canvas, rect, panel, image, text, button, layout) with headless layout and interaction so tests and `victus simulate` run without a GPU. Canvas scaling follows Unity's `CanvasScaler` match mode (weighted average of log2 width/height ratios). Rendering converts draw items to Dear ImGui 1.93 draw-list geometry in a private context (anti-aliased rounded shapes, dynamic font baking) through the existing RHI UI pipeline; ImGui widgets are not used. Default font: Inter 4 Medium/Bold, SIL OFL 1.1, embedded.

**Evidence.** STATUS Slice 15 tests; `victus_bench_gameui` 520 elements update 0.048 ms, draw list 0.024 ms (p50).

**Risks / revisit triggers.** No rich text, shaping (complex scripts) or accessibility; revisit text with HarfBuzz when localization lands, and add a visual editor.

## ADR-0019 — Navigation (accepted 2026-11-16)
**Problem.** Gameplay AI needs walkable-surface generation, path queries and agents that follow paths and avoid each other, authored with no manual navmesh step and scriptable from Luau.

**Candidates.** Recast & Detour 1.6.0 (zlib; industry standard, used by Unity's legacy navmesh lineage, Unreal, Godot 3, O3DE); owned grid A* (simple, poor on 3D levels, no crowd); Godot's `NavigationServer` (engine-coupled); commercial middleware (licensing).

**Decision.** Recast & Detour 1.6.0 (`Recast`, `Detour`, `DetourCrowd` only) as a private dependency of `engine/navigation`. The navmesh is a single tile built on demand from every static, non-trigger 3D `Collider` (box/sphere/capsule/cylinder triangulated in world space, outward winding); kinematic colliders contribute a quantized upright bounding cylinder so Y-rotation does not cause rebuilds; dynamic bodies, triggers and agents are ignored. A geometry signature (FNV-1a over collider shapes, world matrices and `NavMeshSurface` settings) is checked every 0.25 s and triggers rebuilds; agents keep their destinations across rebuilds. Agents are DetourCrowd agents (anticipate turns, visibility/topology optimization, obstacle avoidance and separation); `CharacterController` agents feed the crowd velocity to `PhysicsWorld::move_character` and re-sync the corridor to the physics position each frame, other agents are placed on the surface plus `base_offset`. Recast parameters follow the RecastDemo solo-mesh defaults (edge length 12 m, simplification 1.3, region min/merge 8²/20², 6 verts/poly).

**Evidence.** STATUS Slice 16 tests; `victus_bench_navigation` (Release, p50): build of a 60 × 60 m level with 100 obstacles 44 ms, path query across it 0.028 ms, crowd update 16 agents 0.056 ms and 128 agents 0.87 ms.

**Risks / revisit triggers.** Single-tile builds are synchronous (tens of ms on large levels): move to tiled navmeshes with background rebuilds of dirty tiles (DetourTileCache) for open worlds or frequent kinematic changes. No off-mesh links (jumps, ladders), area costs or 2D navigation yet.

## ADR-0020 — Networking (accepted 2026-11-16)
**Problem.** Games need two or more players against an authoritative dedicated server with replication, prediction and interpolation, testable headless and under bad network conditions, without a platform-service dependency. Networking is a high-risk foundation, so alternatives were compared.

**Candidates.** ENet 1.3.18 (MIT; small C library, reliable/unreliable channels over UDP, fragmentation, RTT, used widely; no encryption); Valve GameNetworkingSockets v1.6.1 (BSD-3; encryption, P2P/NAT traversal, but needs OpenSSL or libsodium plus protobuf, heavy to build on every platform); yojimbo v1.15.2 (BSD-3; connect tokens and encrypted packets, bundles libsodium, netcode and reliable, opinionated message model); an owned UDP protocol (full control, large reliability/fragmentation surface to get right).

**Decision.** ENet 1.3.18 behind VICTUS's own `net::Transport` interface (ENet and in-memory loopback backends, plus a link-condition emulator wrapping either), statically linked and private to `engine/net`, so the transport can be swapped (e.g. for GameNetworkingSockets when encryption is needed) without touching sessions or scripts. Above it VICTUS owns the protocol: a versioned handshake carrying a game fingerprint, a server-authoritative session that runs scripts and physics, spawns a player from the scene's `player_template` per client and routes each client's input only to its player, 30 Hz unreliable snapshots of `NetworkIdentity` entities (transform, velocity, script values) and reliable script messages; clients predict their owned player and are corrected past a threshold, and interpolate others 100 ms behind (extrapolating at most 0.1 s, then easing back).

**Evidence.** STATUS Slice 17: `victus_net_tests` (10 cases, 410 assertions) over memory and real UDP transports including emulated latency/jitter/loss; CLI smoke runs a real server with two UDP clients; measured snapshot 216 bytes for 10 entities.

**Risks / revisit triggers.** ENet traffic is unencrypted and unauthenticated: add encryption/auth (GameNetworkingSockets or yojimbo transport, or DTLS) before public servers. Full snapshots without delta compression cost bandwidth with many entities. No physics rollback or lag compensation yet.

## ADR-0021 — Input actions (accepted 2026-11-16)
**Problem.** Scripts hard-coded key names, so games could not be played with a gamepad or rebound, and network input only carried keys. Input is user-facing in every game, so options were compared.

**Candidates.** Raw SDL3 events and SDL gamepad calls exposed directly to scripts (no abstraction, every game re-implements mapping and dead zones); a third-party action library such as gainput (MIT; actions, devices and recording, but its own device layer duplicates SDL and the repository was archived in September 2021, unmaintained); an owned action map in `engine/gameplay` over the existing `InputSource` interface, with SDL3 only as the device backend.

**Decision.** Owned `gameplay::InputMap`: named actions with button bindings or positive/negative axis bindings and a dead zone, bindings written as readable strings (`Space`, `Mouse0`, `Pad.South`, `Pad.LeftX+`) using SDL3's standard gamepad layout names, stored in the `input` section of `victus.project` with defaults, validated on load and by `victus check`. Devices stay behind `InputSource`, so the same map is evaluated over SDL input, headless `ManualInput` and the network's `RemoteInput`; protocol v2 sends merged gamepad state (buttons bitmask plus six quantized axes). No new dependency.

**Evidence.** STATUS Slice 18: input-map, Luau, template, project and network tests; CLI smoke with `--hold Pad.*`.

**Risks / revisit triggers.** Gamepads are merged into one for single-player and network input; local multiplayer needs per-player device assignment. Touch and rumble are not covered. Revisit if games need input contexts/stacks or combos.

## ADR-0022 — Asset hot reload (accepted 2026-11-16)
**Problem.** Iterating on art required restarting the game or pressing Reimport. Reloading must never crash a running game or editor, must work the same on Windows, macOS and Linux, and must say clearly what cannot be reloaded.

**Candidates.** OS change notifications written per platform (inotify, FSEvents/kqueue, ReadDirectoryChangesW: immediate, three code paths, editors that save via rename/temp files produce bursts to debounce); efsw (MIT; wraps those backends with a generic polling fallback, one more dependency); polling file size + modification time from VICTUS's own code (one portable code path, latency bounded by the interval, cost of one directory walk per interval).

**Decision.** Polling in `runtime::AssetHotReloader` (0.5 s in the player, 1 s in the editor), with the asset database's existing content hashes deciding what really needs re-importing, so touched-but-identical files cost nothing. Re-imported textures/models are evicted from `GpuAssetCache` (SDL GPU frees released textures/buffers only once it is safe) and the animation cache; audio clips are reloaded by `AudioEngine::reload_clip`; scripts keep their own watcher. Failed imports keep the last good cooked file (the database falls back to it) and are reported. Scenes, fonts, shaders and code are reported or documented as restart-only. No new dependency; OS notifications (or efsw) remain an option if project sizes make polling expensive.

**Evidence.** STATUS Slice 20: GPU, audio and editor tests; live `victus run` edit of the template robot.

**Risks / revisit triggers.** Large asset trees make each scan slower (benchmark before adopting notifications). Modification-time resolution on some file systems is coarse (size changes and the next scan still catch it). Model node-graph changes need re-instantiation to show fully.

## ADR-0023 — Prefabs (accepted 2026-11-16)
**Problem.** Games need reusable entity hierarchies that can be placed many times, tweaked per placement, updated centrally, and spawned from scripts, without breaking references between entities or scene merges.

**Candidates.** Unity-style prefabs (https://docs.unity3d.com/Manual/Prefabs.html): instances keep links to source objects and store property-level modifications, plus nested prefabs and variants; very flexible, large implementation and UI surface. Godot `PackedScene` (https://docs.godotengine.org/en/stable/classes/class_packedscene.html): a serialized scene instantiated as a subtree, with "editable children"; simple, but every scene is a prefab and overrides are coarse. VICTUS-native: a `.vprefab` file in the scene snapshot format, instance root with `PrefabInstance`, parts tagged with `PrefabPart`, component-level overrides, deterministic derived uuids.

**Decision.** The VICTUS-native design: it reuses the existing versioned component serializers (no second format), keeps instances valid scene data (an unpacked or prefab-less scene still loads), and derived uuids make instantiation deterministic for diffs, networking and tests. Component-level overrides are the first step; per-property overrides, variants and nesting are recorded as remaining work in ROADMAP Phase 9.

**Evidence.** STATUS Slice 21: scene, script and editor tests; template runs in the editor-less player and an exported build.

**Risks / revisit triggers.** Component-level overrides discard upstream changes to an overridden component; nested prefabs are flattened (lose their own link). Revisit when variants/nesting are implemented. (Nesting and variants: ADR-0270.)

## ADR-0024 — Save games and checkpoints (accepted 2026-11-16)
**Problem.** Games need durable progress/profile data that survives crashes and game updates, and players expect quick save/load of the whole game state, without VICTUS games each inventing a file format.

**Candidates.** Unreal-style save objects (https://dev.epicgames.com/documentation/en-us/unreal-engine/saving-and-loading-your-game-in-unreal-engine): typed `USaveGame` objects written to named slots per user; strong typing, but engine-reflected classes and no built-in whole-world capture. Godot's documented pattern (https://docs.godotengine.org/en/stable/tutorials/io/saving_games.html): persistable nodes return dictionaries from `save()` and are recreated on load, as JSON lines or binary `store_var`; flexible, but every game writes its own loader and recovery. VICTUS-native: JSON slots with checksums, backups and versioned migrations, plus checkpoints built on the existing scene snapshot format and per-script `save_state`/`load_state` hooks.

**Decision.** The VICTUS-native design. JSON keeps saves inspectable and reuses the engine's parser and limits; the checksum + `.bak` + atomic rename protect against torn writes; `data_version` with ordered migrations makes save compatibility an explicit, testable contract. Checkpoints reuse `Scene::save/load` (component serializers already versioned), so every serializable component is captured without per-game code, while scripts own their private state through hooks (Godot's `save()` idea). Restores happen at a frame boundary to keep systems consistent.

**Evidence.** STATUS Slice 22: store, migration, checkpoint and physics restore tests; template quick save/load tests; exported game writing to the per-user folder.

**Risks / revisit triggers.** Large worlds make JSON checkpoints slow and big (consider binary or compressed payloads, measured first). Runtime state outside components (physics velocities, playback positions) is lost on restore. Multiplayer needs server-side snapshots instead of client checkpoints.

## ADR-0025 — Delta snapshots against acknowledged baselines (accepted 2026-11-16)
**Problem.** Slice 17 snapshots sent every changed entity in full (12-byte float position + 8-byte rotation) and repeated unchanged ones every second to recover from loss, wasting bandwidth and still leaving up to a second of staleness after a lost packet.

**Candidates.** (1) Quake 3 style (https://fabiensanglard.net/quake3/network.php): the server compares the current state with the last snapshot the client acknowledged, sends only changed fields, and falls back to a zeroed dummy baseline (a full update) when no acknowledged snapshot is available; loss just means an older baseline. (2) Per-entity reliable updates (send each change reliably once): no redundant resends, but head-of-line blocking delays fresh transforms behind stale ones. (3) Gaffer On Games snapshot compression (https://gafferongames.com/post/snapshot_compression/): baseline deltas plus bounded-range quantization and smallest-three quaternions with bit packing.

**Decision.** Candidate 1 with byte-aligned zigzag varints: quantize to 1 mm and the existing 16-bit rotation components so both ends hold identical views; the server keeps 32 views per client, the client 64, acks ride on the existing 60 Hz input packets. Bit packing and smallest-three (candidate 3) are deferred until measurements show the varint format is the bottleneck. The full encoding stays behind `ServerOptions::delta_snapshots` for diagnosis and comparison.

**Evidence.** STATUS Slice 23: 977.5 → 485.6 bytes per snapshot in the test scene; exact decoding for a client on a 20%-loss link; header-only idle snapshots.

**Risks / revisit triggers.** A client whose acks are all lost for more than ~1 s gets full (zero-baseline) snapshots until one arrives. Memory is O(clients × views × entities) on the server; very large worlds need sparse views or interest management. Positions beyond ±1000 km clamp.

## ADR-0026 — Input-replay regression captures (accepted 2026-11-16)
**Problem.** Gameplay regressions (script, physics or engine changes that alter how a game plays) need a repeatable test that a developer can create by simply playing, and that CI can run headless.

**Candidates.** (1) Input recording with state checksums: rely on a deterministic simulation given the same initial state and inputs, record only inputs and verify periodic digests (the determinism and per-frame checksum idea in https://gafferongames.com/post/deterministic_lockstep/). (2) State recording: store full scene snapshots every frame and compare; robust to nondeterminism but large and it cannot replay changed code to find regressions. (3) Golden screenshots: catch visual changes but are GPU/driver dependent and say nothing about gameplay state.

**Decision.** Candidate 1. VICTUS already steps simulation with explicit frame times and single-threaded Jolt/Box2D in headless runs; the only nondeterministic gameplay input found was Luau's per-VM `math.random` seed, now fixed per run through `math.randomseed` (https://luau.org/library: the sequence "depends only on seed"). Recording feeds the simulation through the same `ReplayInput` used for playback, so pressed/released edges match by construction. Digests hash names and transforms rounded to 0.1 mm so replays are compared semantically, not by runtime UUIDs.

**Evidence.** STATUS Slice 24: four templates, player-to-headless and Debug-to-Release replays matching; divergence detected at the expected frame.

**Risks / revisit triggers.** Bit-exact floating point is not guaranteed across compilers, OSes or architectures (the same article warns about debug vs release and different machines); captures should be re-recorded per platform if CI shows that. Systems that read wall-clock time or threads with racy order would break determinism. Digests do not see script-only state.

## ADR-0027 — Entity-level capture divergence reports (accepted 2026-11-17)
**Problem.** A capture replay that only says "frame 120: digest X, got Y" tells a developer that gameplay changed but not what changed; finding the cause meant re-running and diffing by hand.

**Candidates.** (1) Store the hashed state lines with each digest and diff them on mismatch (like Factorio's desync reports, which keep both game states so they can be compared, https://wiki.factorio.com/Desynchronization). (2) Store a hash per entity: small, but the report can only name entities, not what or how much changed. (3) Store nothing and re-record a reference run on demand: needs the old build, which is usually gone after the regression lands.

**Decision.** Candidate 1, capped at 4096 entities per digest (`Capture::detail_limit`, 0 disables). The lines are the exact digest input, so the report and the digest can never disagree, and they are human-readable for manual diffing. Factorio's experience (https://factorio.com/blog/post/fff-47) is that at the first diverging tick the difference is usually tiny, so reporting the first differing digest with up to three named entities is what matters.

**Evidence.** STATUS Slice 25: unit, editor and CLI checks name the moved entity and component; 300-frame captures are 20 KB (58 entities) and 184 KB (580+ entities).

**Risks / revisit triggers.** Captures of large scenes grow with entities × digests; if this matters, store per-entity hashes beyond the cap or compress. Divergence in state not covered by the lines (script variables, velocities) still shows up only later as a transform change.

## ADR-0028 — Encrypted, authenticated multiplayer sessions (accepted 2026-11-17)
**Problem.** Multiplayer traffic was plaintext: anyone on the path could read it, inject input or impersonate a server, and servers could not restrict who joins. ENet provides no security.

**Candidates.** Libraries: (1) Monocypher 4.0.2 — X25519, BLAKE2b, XChaCha20-Poly1305, two C files under CC0-1.0/BSD-2-Clause, no dependencies, under 2000 lines (https://monocypher.org/). (2) libsodium — the same primitives and more, ISC licence, portable and widely packaged (https://doc.libsodium.org/), but a much larger build (autotools/MSVC projects, no upstream CMake) to vendor on three platforms. (3) DTLS via OpenSSL or mbedTLS — standard, but certificate infrastructure, large dependencies and a datagram layer that would sit awkwardly under ENet's reliability. Protocol: (a) a Noise pattern (https://noiseprotocol.org/noise.html), NX = client anonymous, server transmits its static key (`-> e  <- e, ee, s, es`); (b) netcode.io-style connect tokens from a web backend (needs an online service, conflicts with "no mandatory vendor"); (c) DTLS handshakes.

**Decision.** Monocypher with an NX-style handshake implemented as a `Transport` decorator, so every transport (UDP, memory, link emulation) and both sessions get it without changing the session protocol. Server authentication comes from DH with the static key (`es`) confirmed by an AEAD tag over the transcript; clients may pin the key the server prints, otherwise they trust and report it. Optional server passwords travel only inside the encrypted channel. Encryption is the default for `victus serve` and clients; `--insecure` opts out on both sides.

**Evidence.** STATUS Slice 26: 7 new tests (tampering, replay, pinning, passwords, plaintext peers, a full lossy two-client session, ENet loopback) and a real UDP run with password and pinned key.

**Risks / revisit triggers.** Not a byte-compatible Noise implementation (simplified key schedule, server static key sent in clear); revisit if third-party clients need interoperability. Trust-on-first-use without `--server-key` lets an active attacker learn passwords. No rekeying or player identities yet. Review Monocypher's changelog and advisories before updating the pinned version.

## ADR-0029 — Listen server: the host plays in its own authoritative session (accepted 2026-11-17)
**Problem.** Playing together required a separate `victus serve` process plus a client per player; a player could not simply host and play, which is how most small co-op sessions start.

**Candidates.** (1) In-process host character: the server spawns a server-owned copy of the player template driven by the machine's own input (the routing fallback), with no prediction (Unreal and Source "listen server" model; https://developer.valvesoftware.com/wiki/Source_Multiplayer_Networking). (2) In-process server plus a local client over a loopback transport, each with its own scene copy — uniform code paths, but two worlds in memory, double simulation, and the host suffers interpolation delay and corrections for no reason. (3) Spawn a `victus serve` child process and connect to it — no engine changes, but two processes to manage and the same loopback costs as (2).

**Decision.** (1). `ServerOptions::host_player/host_name`; the host's character is tracked like any player (kind `kPlayer`, owner `kServerId`), appears first in rosters and `clients()` as id 0 and is `NetServer::local_player()`; scripts see the same values as offline (`net.authority()` and `is_local()` true). `victus run`/`victus_player --host` wire it up with the same encryption, key file and password options as `victus serve`.

**Evidence.** STATUS Slice 27: a session test with a host and a remote client (independent movement, replication to the client, rosters, the host surviving a client leaving) and a real UDP run of `victus run --host` with a headless client, rendered as "Hosting 2 players".

**Risks / revisit triggers.** The host has zero latency to the authority (unfair for competitive games; use `victus serve`). The session ends when the host quits (no host migration). The server ticks inside the host's frame loop, so a slow host slows everyone; revisit with a fixed-rate server tick if hosts drop frames.

## ADR-0030 — Reconnect with server-issued tokens and held characters (accepted 2026-11-17)
**Problem.** A dropped connection (Wi-Fi blip, network switch, a frozen laptop) removed the player's character and score; the client could only fail and start over as a new player.

**Candidates.** (1) Server-issued random token in the welcome, presented in a later hello; the server holds the character for a grace period (Unreal's inactive PlayerState model, https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Engine/GameFramework/AGameMode). (2) Match by network address — no protocol change, but addresses change on exactly the network switches reconnect exists for, and NAT can make two players share one. (3) Match by player name — trivial to spoof and names are not unique. (4) Transport-level session resumption (keep the session alive under a new address, like QUIC connection migration) — invisible to the session layer, but ENet has no migration and the encrypted layer would need resumable keys.

**Decision.** (1), protocol version 4. Tokens come from the OS random generator and travel only after the handshake (encrypted by default). Held characters stay in the world idle, leave the roster and count toward `max_clients`; a hello whose token matches a still-connected client retires that stale connection first. Clients retry every `reconnect_interval` (1 s) for `reconnect_window` (20 s); after a rejoin they drop snapshot baselines, prediction history and clock sync and prune entities the server did not re-announce. Secure-layer refusals (wrong password or key) are final; handshake timeouts during a rejoin are retried.

**Evidence.** STATUS Slice 28: two session tests (server noticed / did not notice the drop, same id and character afterwards, score kept, no duplicates on any machine; grace expiry gives a fresh player and prunes the old one; a client that never returns fails; goodbyes release at once) and a real encrypted UDP run where a client frozen for 16 s rejoined as the same client.

**Risks / revisit triggers.** Anyone holding the token can take the character over (it is a bearer secret; with `--insecure` it travels in clear). Held characters are frozen in place and can be hit or pushed while their owner is away; games can react to `client_dropped`. No persistence across server restarts. Revisit when player identities arrive (bind tokens to accounts).

## ADR-0031 — State probes in capture digests (accepted 2026-11-17)
**Problem.** Capture digests covered entity names and transforms only. A script whose score, timer or state machine diverged, or a body whose velocity changed before it had moved 0.1 mm, passed the replay check until (and unless) a transform drifted, and then the report named the symptom, not the cause.

**Candidates.** (1) Registered probes that add readable `@path|kind|value` lines next to the transform lines (Factorio's "heuristic CRC" of selected crucial state plus human-readable tags in its state dumps, https://www.factorio.com/blog/post/fff-55 and https://factorio.com/blog/post/fff-47). (2) Hash the serialized scene (every component) — complete, but editor-only and cosmetic fields would fail replays, and the report could only say which bytes differ. (3) Per-subsystem checksums recorded after each system (Photon Quantum's `recordChecksum` steps and per-component checksum dumps, https://doc.photonengine.com/quantum/v1/community-wiki/knowledge-base/debugging_desyncs) — pinpoints the system, but says nothing about which value, and needs one hash per system per digest. (4) Scripts opt in through `save_state()` — reuses existing code but most scripts do not implement it.

**Decision.** (1). `gameplay::register_state_probe(name, fn)`; the script host probes started instances' own primitive fields (`_`-prefixed fields are private), physics probes velocities, spin and grounded state; values are rounded to 1e-4 and sorted with the other lines. Capture format version 2 marks probe-aware digests; version-1 captures keep transform-only digests so recorded regression suites stay valid.

**Evidence.** STATUS Slice 29: a script-only divergence that moves nothing fails with "Keeper: script.score 11 expected 10" (and is missed by a version-1 capture of the same run); all four templates record and replay clean with probes; version-1 captures from the previous build still verify.

**Risks / revisit triggers.** Any newly probed value can make older version-2 captures of a changed game fail; deliberate. Scripts that keep caches or debug counters in public fields make replays fail on them — rename to `_field`. Revisit (bump the format) when adding probes for joints, animation or UI, and if probe cost shows up in profiles of large scenes.

## ADR-0032 — Editor-hosted play sessions and replication inspection (accepted 2026-11-17)
**Problem.** Multiplayer games could only be debugged from terminals (`victus serve`, `victus run --connect`) with no view of who owns what, which entities are replicated to whom, or what bandwidth they cost.

**Candidates.** (1) The editor's Play-mode scene becomes a listen server (the existing `NetServer` with a host player) and the editor reads counters the session keeps per entity and per client (Unreal's Play-In-Editor "Play As Listen Server" net mode and the configurable player count, https://dev.epicgames.com/documentation/en-us/unreal-engine/play-in-editor-multiplayer-options-in-unreal-engine ; Unity Netcode for GameObjects' Network Profiler with per-frame byte totals and per-object activity, https://docs-multiplayer.unity3d.com/tools/current/profiler/). (2) Run a separate `victus serve` process and attach to it over a debug socket — isolates crashes but needs a second protocol and process management. (3) Inspect packet captures — no ownership or relevance information.

**Decision.** (1). Counters live in the session (cheap integer adds in the snapshot and variable loops) and are exposed as plain structs (`ReplicationInfo`, `ClientDiagnostics`) so other tools (CLI, future profilers) can use them. Editor hosting always uses real encrypted UDP so external clients can join with the shown key; recording stays offline so captures remain deterministic.

**Evidence.** STATUS Slice 30: an in-process client joins the editor-hosted session over UDP with the pinned key and appears in the clients and replication tables with the right owner and traffic.

**Risks / revisit triggers.** The editor process now also carries server load; heavy sessions should use `victus serve`. Revisit when adding multi-client play mode (several clients in one editor) and when sessions exceed a few thousand replicated entities (table virtualisation, sampling).

## ADR-0033 — In-editor clients as full client machines over loopback UDP (accepted 2026-11-17)
**Problem.** Testing a multiplayer game from the editor needed several terminals; prediction, interpolation and per-player HUDs could not be checked side by side with the host.

**Candidates.** (1) Each in-editor player is a complete client (own scene copy, scripts, physics) talking to the editor's listen server over real UDP loopback with the session's encryption (Unreal's Play-In-Editor "Number of Players" with "Run Under One Process", https://dev.epicgames.com/documentation/en-us/unreal-engine/play-in-editor-multiplayer-options-in-unreal-engine). (2) Clients on `MemoryNetwork` — deterministic and faster, but the editor's server is on UDP for external players, and a second transport would hide UDP/encryption problems. (3) Separate player windows/instances launched by the editor (as in Unity Multiplayer Play Mode, whose up to three Virtual Players open in separate windows, https://docs-multiplayer.unity3d.com/mppm/current/about/) — isolation and real windows, but process management, an extra editor instance per player and no shared inspector.

**Decision.** (1), capped at 3 clients. The viewed peer gets the keyboard and the panels; the rest idle. Nothing is shared between peers except assets on disk and the job system.

**Evidence.** STATUS Slice 31: two in-editor clients join with key and password; driving one moves only its character on the server, its prediction and the other client's remote copy.

**Risks / revisit triggers.** Simulation cost scales with peers; heavy projects should test with `victus run --connect`. Revisit for split-screen viewing, bots driving idle peers, or more than 3 clients.

## ADR-0034 — Material assets as small JSON files referencing textures by UUID (accepted 2026-11-17)
**Problem.** Mesh renderers only had a colour, metallic and roughness; a game could not put a texture on a primitive, tile a floor texture or share one look across many objects without importing a glTF per surface.

**Candidates.** (1) A `.vmat` JSON asset (PBR factors, four texture slots by asset UUID, UV scale/offset, filter, alpha cutoff, unlit, double sided) used from source like prefabs and referenced from `MeshRenderer`. (2) Inline material fields on `MeshRenderer` — no sharing, every entity edited separately. (3) A cooked binary material format — consistent with textures/models, but materials are tiny, hand-editable and change often; cooking adds a step without a size or speed benefit. (4) A material graph — the long-term direction (ROADMAP Phase 11), but it needs a shader compiler at import time first.

**Decision.** (1). Texture references are UUIDs so renames keep working; type errors in the file are reported (not silently defaulted) while missing keys keep defaults. The material replaces the mesh's own material; `MeshRenderer.base_color` stays a per-entity tint. The GPU asset cache memoizes results including failures, so a broken file is read once; broken or missing materials fall back to the component's own look and count as missing assets. UV scale/offset follow KHR_texture_transform's order (scale, then translate). Files are saved with 6 significant digits so hand-typed values stay readable.

**Evidence.** STATUS Slice 33: tiling 8× multiplies on-screen checker transitions; hot reload swaps an edited material without a restart; broken JSON and unknown UUIDs keep drawing; export and `victus check` reject bad references.

**Risks / revisit triggers.** No material inheritance/instances yet; shader variants are fixed to the built-in PBR shader. Revisit when project shaders or a material graph land (the file gains a `shader` field and parameters), or if material count makes per-file loading slow.

## ADR-0035 — Project surface shaders compiled at load time with glslang and SPIRV-Cross (accepted 2026-11-17)
**Problem.** Every mesh used the one built-in PBR shader; games could not author animated, stylised or procedural surfaces (energy fields, dissolves, holograms, water tints) without changing engine code.

**Candidates.** (1) Surface functions in GLSL spliced into the built-in PBR fragment shader and compiled when first used, with glslang and SPIRV-Cross linked into the engine (Godot's spatial shaders, where `fragment()` writes `ALBEDO`, `ROUGHNESS`, `EMISSION` etc. and the built-in renderer does the lighting, with a global `TIME`, https://docs.godotengine.org/en/stable/tutorials/shaders/shader_reference/spatial_shader.html). (2) Whole custom vertex+fragment shaders — full freedom, but every shader must re-implement shadows, SSAO, fog and lighting and breaks whenever the renderer changes. (3) Compile at import time with the `glslangValidator` CLI — needs the Vulkan SDK on every user's machine. (4) A node-based material graph — friendlier, but it needs (1)'s compiler path first.

**Decision.** (1). The `Surface`/`SurfaceInput` structs in `pbr.frag` are a stable contract; the surface runs after texture sampling and before lighting. Shaders cannot add resources — they get four per-material `vec4` parameters (`Material` UBO `custom[4]`) and time, which keeps the pipeline layout identical to the built-in shader so SDL_GPU resource counts never change. Compilation happens in `GpuAssetCache` (results and failures cached; errors fall back to built-in PBR), `victus check`/export compile every shader so broken shaders never ship, and hot reload recompiles. glslang 16.6.0 (released 2026-09-10, https://github.com/KhronosGroup/glslang/releases/tag/16.6.0) and SPIRV-Cross vulkan-sdk-1.4.363.0 are fetched by CMake with pinned hashes; glslang is built without HLSL, optimizer, tools or tests. MSL is generated only on Metal devices.

**Evidence.** STATUS Slice 36: params and time change on-screen pixels; a compile error falls back and recovers through hot reload; error messages carry the `.vshader` line number; the 3D template's glowing cube works in `victus run`, the editor and an exported game.

**Risks / revisit triggers.** glslang adds build time and binary size; first use compiles on the render thread. No D3D12 DXIL path (Vulkan is used on Windows). Revisit for a shader cache on disk/in packs, async compilation, vertex/sprite/post-process hooks, extra textures per shader, or a material graph that emits surface code.
## ADR-0037 — Packed vertex colour in Vertex3D; fog and coverage in the forward PBR shader (accepted 2026-11-17)
**Problem.** Procedural and stylised games (AURORIA first) colour meshes per vertex, need distance fog for atmosphere and a weather coverage layer (snow) masked per vertex; VICTUS had none of these.

**Candidates.** (1) One packed RGBA8 colour in every `Vertex3D` (4 bytes, default white so existing meshes are unchanged) plus uniform-driven fog and coverage in `pbr.frag`. (2) A separate optional colour vertex stream — no cost for meshes without colour but doubles pipeline variants. (3) Bake colours into textures — loses per-vertex authoring and needs UVs.

**Decision.** (1). RGB is stored sRGB-encoded (glTF COLOR_0 linear values are encoded on import) and decoded in the vertex shader; alpha is linear and either opacity or, per material, a coverage mask. Fog is applied in the forward pass after lighting; coverage blends albedo/roughness on faces whose normal.y exceeds a threshold.

**Evidence.** STATUS Slice 35.1 GPU probes.

**Risks / revisit triggers.** 4 extra bytes per vertex for all meshes; revisit if vertex bandwidth matters on mobile. Height fog and sky fog are not done.

## ADR-0036 — Material instances as sparse .vmat files with a parent reference (accepted 2026-11-17)
**Problem.** Variations of one look (team colours, damaged versions, shader parameter tweaks) required copying a whole material; a later change to the shared look had to be repeated in every copy.

**Candidates.** (1) A `"parent"` UUID in the same `.vmat` format, the file storing only the keys it overrides, resolved at load time (Unreal's Material Instance Constants inherit everything from a parent and change only exposed parameters without recompiling, https://dev.epicgames.com/documentation/en-us/unreal-engine/instanced-materials-in-unreal-engine). (2) A separate `.vmatinst` asset type — clearer in listings, but duplicates parsing, references and editor code for the same fields. (3) Parameters explicitly exposed by the parent (Unreal's model) — finer control, but every VICTUS material field is already a plain value, so the extra declaration step brings no benefit yet.

**Decision.** (1). Every field can be overridden; presence of a key is the override (so `null` textures override to none). Resolution happens in `AssetDatabase::resolve_material`, which the renderer cache, export and `check` share; chains are capped at 16 levels and cycles are errors. Because surface shaders read their values from material parameters, instances also vary shader looks without new shaders.

**Evidence.** STATUS Slice 37: three-level inheritance, propagation of parent edits through hot reload, rejected cycles/missing parents, and the editor's inherited/override markers.

**Risks / revisit triggers.** Resolution reads each file in the chain per cache miss (cheap for small chains). Revisit if parents need to lock fields, if run-time instances from scripts are needed, or if load times grow with deep chains (cache resolved parents).

### ADR-0037: Scene transitions are validated at the call and applied at the end of the update
- Status: Accepted (2026-11-17, Slice 38).
- Context: games need menus, levels and restarts; before this slice only the startup scene (or a checkpoint) could be loaded.
- Decision: `scene.load(path, params?)` reads and fully parses the target through `HostOptions::scene_loader` (default: `<project root>/<path>` through mounted packs) and returns `nil, error` when it is missing, outside the project or invalid; a valid request replaces the scene at the end of the current update (the newest of `scene.load`, `scene.reload` and `save.restore` wins). Every script instance is dropped and starts again; the single Luau VM and module-level state survive, and JSON-serialisable `params` reach the next scene via `scene.params()`. Hosts reset physics and audio through `on_scene_loaded`. Checkpoints store the scene path and params. Export/check reject literal `scene.load("...")` targets that are not project scenes.
- Consequences: transitions are deterministic (captures replay them) and work identically in `victus run`, exported games, `victus simulate` and editor play mode (which changes only its play copy). No additive or asynchronous loading yet: large scenes load synchronously within one frame.

### ADR-0038: Sprite animation uses grid sprite sheets (.vsheet) and a SpriteAnimator that writes Sprite UVs
- Status: Accepted (2026-11-17, Slice 39).
- Context: 2D games need animated characters and props; sprites could only show a whole texture.
- Candidates: (1) a JSON `.vsheet` asset that slices one texture into a grid and names clips, played by a `SpriteAnimator` component that sets the Sprite's texture and a new `uv` region (Godot's `Sprite2D` grid plus `SpriteFrames` clips, https://docs.godotengine.org/en/stable/classes/class_spriteframes.html); (2) one texture per frame — simple, but many textures break sprite batching; (3) packed atlases with per-frame rectangles — best texture usage, but needs a packer or external tool format.
- Decision: (1). Frames are numbered row by row; clips are explicit frame lists or `from`/`to` ranges with fps and loop. `AnimationSystem::update_sprites` runs inside `update()` (and with dt 0 in the editor for preview); a clip change restarts it; non-looping clips hold the last frame and report `finished`. Missing or invalid sheets leave the Sprite unchanged and are reported by `victus check`/`export`. Sheets hot-reload by clearing the system's cache.
- Consequences: every frame of a character shares one texture, so the batcher keeps one draw. Linear filtering can bleed neighbouring cells at frame edges; nearest filtering/insets and packed atlases remain open.

### ADR-0039: Texture filtering is an import setting read at draw time
- Status: Accepted (2026-11-17, Slice 40).
- Context: pixel-art sprites and sprite sheets need point sampling; linear filtering blurred them and bled neighbouring sheet cells. Materials already had a per-material `filter`, sprites had none.
- Candidates: (1) a `"filter"` key in the texture's import settings, read by the GPU asset cache when sprites and materials are drawn (Godot exposes texture filtering on the canvas item using the texture, Unity's Texture Import Settings carry a Filter Mode per texture); (2) a filter field on every Sprite component — flexible but repetitive for whole sheets; (3) bake a sampler into the cooked texture — the RHI binds samplers separately from textures, so this would still need a lookup.
- Decision: (1), with the sprite batch splitting batches by filter and materials using nearest when either the material or its base colour texture asks for it. The setting is not baked into the pixels; changing it re-imports (settings are part of the import key) and evicts the cache.
- Consequences: one switch per texture fixes pixel art and sheet bleeding everywhere it is used. Wrap mode stays fixed (sprites clamp, materials repeat).

### ADR-0040: External simulations run as project-declared helper processes; scripts build procedural meshes by id
- Status: Accepted (2026-11-17, Slice 41).
- Context: some games keep logic in an external program (a simulation server, an AI service, a tool written in another language) that speaks JSON lines, and some generate geometry at run time; VICTUS scripts are sandboxed and had no process, mesh-building or module APIs.
- Candidates: (1) projects declare named helpers in `victus.project` `bridges`; scripts can only open those names, so a script cannot run arbitrary commands; (2) a generic `os.execute`-style API — breaks the sandbox; (3) embed the .NET runtime — heavy and specific to one game. For meshes: (a) a runtime `ProceduralMeshComponent` holding an immutable shared mesh with a unique id that the GPU cache uploads once and collects when unused (Unity `Mesh.SetVertexBufferData` copies packed vertex data in a declared layout, https://docs.unity3d.com/ScriptReference/Mesh.SetVertexBufferData.html; Godot `ArrayMesh.add_surface_from_arrays`, https://docs.godotengine.org/en/stable/classes/class_arraymesh.html); (b) write temporary glTF assets — slow and pollutes the project.
- Decision: (1) and (a). Script layouts describe packed vertices (`f32x2/3`, `s8x4`, `u8x4`, `skip:N`) so bridge buffers decode without per-vertex Luau work; mirroring `scale` converts left-handed data and flips winding. `require` shares module tables across scripts. Time spent waiting on a bridge does not count towards the script time budget.
- Consequences: games with external simulations ship the helper next to the game and declare it; procedural meshes are runtime-only (not saved, no colliders yet).

### ADR-0041: Tilemaps store sparse cells and build merged static boxes for 2D physics
- Status: Accepted (2026-11-17, Slice 42).
- Context: 2D games need grid levels that are painted in the editor or generated by scripts, drawn efficiently, and collide with the 2D character mover and bodies; VICTUS had sprites and Box2D colliders but no grid representation.
- Candidates: (1) a `Tilemap` component with a sparse cell map (any size, negative coordinates, scripts paint freely) plus `.vtileset` assets describing the texture grid, per-tile collision and terrain rules (Godot TileSet atlases, physics layers and terrain sets, https://docs.godotengine.org/en/stable/tutorials/2d/using_tilesets.html); (2) dense fixed-size chunks — faster iteration but resizing and sparse levels cost memory; (3) one entity per tile — simple but floods the scene and physics. For collision: (a) merge solid cells into rectangles on one static body (Unity merges tile shapes with a Composite Collider, https://docs.unity3d.com/Manual/tilemaps/work-with-tilemaps/tilemap-collider-2d-reference.html); (b) one Box2D body per tile; (c) chain shapes around outlines — fewer shapes but harder with one-way tiles and holes.
- Decision: (1) and (a). Physics gains a generic runtime-only `StaticShapes2DComponent` so the physics module does not depend on tilemaps; tile sets autotile with a 16-entry side-neighbour mask; one-way tiles never merge vertically so only their top surface supports.
- Consequences: painting rebuilds one body per map (cheap for typical levels; very large maps rebuild whole). Slopes and per-tile polygons need a later extension of the box list; drawing is per cell without culling.

### ADR-0042: Image-based lighting bakes on the GPU with fragment passes and uses SH9 for diffuse
- Status: Accepted (2026-11-17, Slice 44).
- Context: high-end look needs environment lighting and reflections from real HDR skies; the target includes entry-level Android GPUs where SDL_GPU compute support, bandwidth and memory are limited.
- Candidates: prefilter (1) offline in the cooker, (2) on the CPU at load, (3) on the GPU at load with fragment passes, (4) GPU compute. Diffuse from (a) an irradiance cubemap or (b) 9 spherical-harmonic coefficients (Ramamoorthi & Hanrahan 2001, https://cseweb.ucsd.edu/~ravir/papers/envmap/envmap.pdf). Specular follows the split-sum approximation with GGX importance sampling (Karis 2013, https://cdn2.unrealengine.com/Resources/files/2013SiggraphPresentationsNotes-26915738.pdf) and filtered importance sampling (Křivánek & Colbert, GPU Gems 3 ch. 20, https://developer.nvidia.com/gpugems/gpugems3/part-iii-rendering/chapter-20-gpu-based-importance-sampling).
- Decision: (3) + (b). The GPU bake runs on every SDL_GPU backend (no compute requirement), takes one frame of work, and its size/sample count scale per quality tier (256/64, Low 128/32); SH9 is computed on the CPU at cook time and costs nine multiply-adds per pixel instead of a second cube fetch. Cubes are RGBA16F; the cooked texture stores half-float equirect pixels (licence: stb, public domain/MIT, already vendored; no new dependency).
- Consequences: changing an environment needs a re-bake (cheap); dynamic time-of-day (next slice) re-bakes a small cube. Revisit (1) if load time on phones matters more than package size, and add a BRDF LUT if the analytic split-sum approximation shows artefacts.

### ADR-0043: Physical sky is evaluated on the CPU into a small equirect and baked through IBL
- Status: Accepted (2026-11-17, Slice 45).
- Context: time of day must change sky, ambient and reflections together, and stay cheap on low-end phones.
- Candidates: (1) per-pixel ray marching in the sky shader (Nishita) — cost every frame and does not light the scene; (2) precomputed LUTs (Bruneton & Neyret 2008, https://inria.hal.science/inria-00288758; Hillaire 2020, https://sebh.github.io/publications/egsr2020.pdf) — best quality incl. multiple scattering but needs compute or several render passes per change; (3) single-scattering evaluation of a 128x64 equirect on the CPU when the sun moves, fed into the existing GPU prefilter + SH9 path.
- Decision: (3). It reuses ADR-0042, costs nothing per frame, works on every backend, and keeps sky, IBL and sun colour consistent. Coefficients from Hillaire 2020. No new dependency.
- Consequences: no multiple scattering (compensated by `sky_gain`); re-bakes cost ~21 ms (5 ms on Low) and happen only on ~0.5° sun moves. Revisit with (2) when compute paths exist and for planet-scale views.

### ADR-0044: Reflection probes are captured through readback into the existing IBL bake
- Status: Accepted (Slice 46)
- Context: local reflections need scene captures prefiltered like the global environment.
- Options: (a) render cube faces on the GPU and blit into cube layers, then prefilter in place; (b) render six faces, read back, convert to equirect and reuse `EnvironmentMap::create` (ADR-0042). Per-draw nearest probe versus per-pixel blending of several probes.
- Decision: (b), because it reuses the verified prefilter/SH path with no new GPU resource types; the stall is bounded by a capture budget (default 1 per frame) and captures only happen on change. Each draw uses the smallest containing axis-aligned box (one probe binding, keeps batching), with Lagarde and Zanuttini 2012 box projection for specular and the probe SH9 for diffuse.
- Consequences: no seams between probes are hidden yet (no blending/fade); a GPU-only capture path can replace (b) later without changing the component or shader interface.

### ADR-0045: TAA reprojects from depth; dynamic resolution uses CPU frame time
- Status: Accepted (Slice 47)
- Context: TAA needs per-pixel history positions. Full motion vectors need an extra render target written by every opaque pipeline (built-in, skinned, surface shaders) plus previous-frame model matrices and skin palettes.
- Options: (a) per-object motion vector MRT; (b) camera-only reprojection from depth with neighbourhood variance clipping (Karis 2014, Salvi 2016) bounding errors on moving objects; (c) FXAA/SMAA only.
- Decision: (b) now. It adds one fullscreen pass and two history textures, changes no material pipeline, and is correct for the dominant case (camera motion over static geometry); clipping removes ghosts from moving objects at the cost of some softening. The shader interface (reprojection per pixel) lets (a) be added later by replacing the depth-derived position with a velocity sample. TAA is enabled at High/Ultra; Low/Medium keep FXAA because the extra full-resolution RGBA16F read/write is a large share of bandwidth on entry-level phones.
- Dynamic resolution measures CPU frame time (SDL_GPU exposes no GPU timestamps), scales by sqrt(target/measured) with a cooldown, and recovers in small steps after sustained headroom to avoid oscillation. Fixed-step, recorded and replayed runs keep a constant scale so captures stay deterministic.

### ADR-0046: Clustered forward lighting with CPU light assignment
- Status: Accepted (Slice 48)
- Context: the renderer is forward (needed for transparency, cheap MSAA and tile-based mobile GPUs) and limited to 16 lights in a uniform buffer.
- Options: (a) deferred shading; (b) tiled forward (2D tiles, depth bounds from a pre-pass); (c) clustered forward (Olsson et al. 2012) with 3D clusters, no depth pre-pass dependency; light assignment on the CPU or in a compute shader.
- Decision: (c) with a 16x9x24 grid, logarithmic slices and CPU assignment. Clusters do not need the depth pre-pass (which the Low tier skips), work for transparent surfaces, and keep a single material path. CPU assignment is a few hundred microseconds for hundreds of lights, avoids compute shaders (unavailable or slow on some mobile drivers) and is unit-testable for conservativeness. Lights and the cluster list live in fragment storage buffers, which SDL_GPU supports on Vulkan, Metal and D3D12.
- Consequences: very high light counts (thousands, many per cluster) should move assignment to compute; the per-cluster cap (128) drops the farthest lights in extreme overlaps and is reported in stats.

### ADR-0047: Cooker-side BC and ASTC variants with runtime selection
- Status: Accepted (Slice 49)
- Context: textures need GPU block compression for memory and bandwidth, especially on phones. SDL_GPU supports BC1-7 and ASTC LDR but no ETC2/EAC formats, and compressed textures cannot have mips generated at run time.
- Options:
  - Encoders: (a) Basis Universal / KTX2 supercompression with transcoding at load; (b) direct encoders: bc7enc_rdo (MIT/Unlicense) for BC1/BC3/BC7 and Arm astcenc (Apache-2.0) for ASTC; (c) GPU compute encoders.
  - Variant handling: one format per platform at export time, or several variants per cooked file with selection at load.
- Decision: (b), with variants inside the cooked file, selected at load by `supports_format`, falling back to RGBA8.
  - Direct encoders target each GPU format natively, so there is no intermediate-format quality loss and no runtime transcoder.
  - Both libraries are small, permissively licensed and portable C++.
  - Keeping several variants in one cooked file lets the editor, desktop player and phone share a cache. ETC2 is skipped because SDL_GPU cannot create it; ASTC LDR is the common compressed format of Vulkan-capable mobile GPUs (Mali, Adreno, PowerVR, Apple).
  - Compression is opt-in per asset for now, so existing projects and pixel-exact tests are unchanged.
- Consequences:
  - Cook time and cached size grow with each variant. Exports should strip the variants a platform cannot use (follow-up).
  - Revisit (a) if download size dominates over load time.
  - HDR textures stay uncompressed until BC6H/ASTC HDR are added.

### ADR-0048: Android app as an SDLActivity shell around the native player
- Status: Accepted (Slice 50)
- Context: VICTUS must run on entry-level Android phones. The engine is C++ on SDL3 and SDL_GPU, and exported games are `game.vpak` packs opened by file path. SDL_GPU on Android has only a Vulkan backend (no OpenGL ES).
- Options:
  - App shell: (a) SDL's `SDLActivity` Java glue, with the engine in `libmain.so`; (b) `GameActivity` (AGDK) with our own window, input and audio glue; (c) `NativeActivity` with no Java.
  - Build: (a) Gradle with AGP `externalNativeBuild` driving the root CMake project; (b) a standalone CMake + `aapt2`/`d8`/`apksigner` script.
  - Pack access: read the pack straight from the APK through `AAssetManager`, or install it once to internal storage.
- Decision: SDLActivity with Gradle/AGP 9.5.1, and install-once to internal storage.
  - SDLActivity already implements the window, touch, gamepads, audio, IME and lifecycle events the platform layer consumes, and it ships with the SDL release we pin.
  - The Java glue is extracted from that same hash-checked tarball, so desktop and Android cannot drift. SDL is built shared on Android so its JNI exports survive linking.
  - AGP is the supported path for signing, Play bundles and Android Studio, and it builds the unchanged root CMake project.
  - Installing the pack keeps `pack::Pack` path-based, with one code path on every platform. The copy is streamed, atomic and skipped when the size and header (TOC hash) match.
  - Vulkan 1.1 is declared as a required manifest feature, so stores filter out devices SDL_GPU cannot drive.
  - The player picks `mobile_quality` (default medium) and `mobile_target_fps` (default 30, dynamic resolution) on phones.
- Consequences:
  - The pack takes its size twice on disk, and the first launch pays one copy. Revisit with `AAsset_openFileDescriptor`-based reads of the stored (uncompressed) asset if download size or first-launch time matters.
  - Only arm64-v8a is built. Devices without Vulkan 1.1 are unsupported until SDL_GPU gains a GLES backend.
  - No device or emulator run is verified yet. CI verifies the APK structure, exports and 16 KB alignment, and host tests cover the install and lifecycle logic.
  - GameActivity remains an option if SDL's Java layer becomes limiting (Game Mode, Performance Hint, predictive back).

### ADR-0049: Mesh optimisation and discrete LODs with meshoptimizer
- Status: Accepted (Slice 54)
- Context: imported meshes keep the glTF exporter's triangle and vertex order, and distant objects draw every triangle. Phones are vertex-bound well before desktop GPUs are.
- Options:
  - Library: (a) meshoptimizer (MIT, small portable C++, vertex cache/overdraw/fetch optimisers and an attribute-aware quadric simplifier); (b) our own quadric edge collapse; (c) offline DCC-authored LODs only.
  - Representation: (a) discrete LOD index lists sharing one vertex buffer; (b) per-LOD vertex buffers; (c) clustered (meshlet/Nanite-style) continuous LOD.
- Decision: library (a), representation (a).
  - The importer runs `generate_lods` (default 3 levels, each half the previous triangle budget, error at most 5% of the mesh extent; positions, normals, UVs and, for skinned meshes, the dominant joint are weighted) and then `optimize_mesh` (vertex cache, overdraw within 5% extra misses, fetch remap). Settings live in the model `.meta` (`optimize_meshes`, `lods`, `lod_error`) and are only written when changed.
  - Every level is simplified from the full mesh, so errors do not accumulate, and stores its geometric error in mesh units. The renderer projects that error with the camera's vertical pixel scale, the object's largest axis scale and the distance to its bounds, and picks the coarsest level within `lod_error_pixels` (1 px by default, 2 Low, 1.5 Medium, 0.5 Ultra).
  - All levels share the vertex (and skin) buffers and are concatenated into one index buffer, so a LOD switch is a different `first_index`/`index_count` and instancing still works (batches split by level).
  - Collision, navigation and CPU readers keep using LOD 0 (`MeshData::indices`).
- Consequences:
  - Index memory grows by about the sum of the level sizes (under 1x); the cooked format moves to v6 and the model importer to v5, so caches re-import once.
  - Switches pop (no cross-fade or dithering yet); the 1 px default keeps this below visibility on tests.
  - GPU-driven culling and indirect draws are a separate step (SDL_GPU has indirect draws, but no draw count buffer), as are occlusion culling and clustered LOD.
- Addendum (2026-11-18, roadmap 6b H1): shadow passes keep the main-camera level (as Godot and Unreal do by default) and add `RenderSettings::shadow_lod_bias` (0..3; Low 1, other tiers 0): directional cascades and local shadow tiles draw `lod + bias`, clamped per mesh, batched by that level; `force_lod` ignores the bias. Independent per-cascade selection from shadow texel density was rejected for now because the shadow silhouette could diverge from the lit surface. `SceneStats::shadow_triangles` and the `frame.shadow_triangles` profile counter report the shadow-pass cost. Evidence: docs/audits/CAMERA_RESPONSIVE_LOD.md.

### ADR-0050: Optional packed HDR colour (R11G11B10F) for bandwidth-bound GPUs
- Status: Accepted (Slice 55)
- Context: entry-level phones (e.g. Mali-G52 MC2 on a shared LPDDR4X bus) are limited by framebuffer bandwidth, not shader ALU. The HDR scene colour, bloom chain and TAA history were always RGBA16_FLOAT (8 bytes per pixel), and nothing in that chain uses alpha or negative values: blending uses source alpha, FXAA reads luma from the tonemapped LDR target, and tonemap, bloom and TAA read only RGB.
- Options: (a) keep RGBA16F everywhere; (b) R11G11B10_FLOAT always; (c) R11G11B10_FLOAT opt-in per renderer.
- Decision: (c). `SceneRendererOptions::compact_hdr` selects R11G11B10_FLOAT for those targets and their pipelines when the device can sample and render to it, else RGBA16F.
  - It halves colour traffic per pass on tiled GPUs. Its 6/6/5-bit mantissas sit well below tonemapped 8-bit output in practice, which is why most console engines use the same format.
  - Opt-in keeps desktop output and pixel-exact tests unchanged. Environment maps and reflection captures stay RGBA16F because they are filtered and reused many times.
- Consequences: the format is fixed when the renderer is created (pipelines are built then). Games enable it on phones; AURORIA does so in its phone profile (D-114).

### ADR-0051: GPU occlusion culling with a Hi-Z pyramid and indirect draws
- Status: Accepted (Slice 55)
- Context: the CPU frustum-culls and instances draws, but everything inside the frustum is shaded, even when a wall hides it. SDL_GPU 3.4 has compute pipelines and indirect draws, but no draw-count buffer (no multi-draw-indirect-count) and, unless the device feature is requested, no non-zero `first_instance` in indirect commands.
- Options:
  - Occluders: (a) the depth pre-pass of the current frame; (b) last frame's depth reprojected (two-phase); (c) CPU software rasterised occluders; (d) hardware occlusion queries.
  - Pyramid storage: (a) a storage buffer with every level packed; (b) a mipped R32F storage texture.
  - Output: (a) one indirect command per CPU batch with a GPU-written instance count; (b) a fully GPU-built draw list (needs draw-count buffers).
- Decision: occluders (a), storage (a), output (a).
  - When the pre-pass runs (SSAO or `depth_prepass`), `hiz_depth.comp` writes the farthest depth of each 8x8 tile, and `hiz_reduce.comp` halves it to 1x1 (one compute pass per level, so SDL orders the writes). `occlusion_cull.comp` projects each opaque main-pass instance's world AABB with the same (TAA-jittered) matrix, picks the coarsest level where the rectangle spans at most 2 tiles per axis and keeps the instance if its nearest depth is not behind the farthest Hi-Z depth (plus a depth-format tolerance). Boxes crossing the camera plane and partly off-screen rectangles are kept; fully off-screen ones are dropped.
  - Survivors are appended with an atomic counter to the batch's indirect command, packed from the batch's own instance offset, so commands use `first_instance = 0` and the draw binds the instance stream at that offset.
  - A buffer pyramid needs no extra texture formats or storage-texture usage, which keeps the same path on Vulkan, Metal and D3D12, and phones.
  - The pre-pass, shadows and transparent draws are unchanged. Only the main (shaded) pass is culled, so the depth buffer, and therefore the image, is identical with culling on or off.
  - RHI additions: `ComputePipelineDesc`/`create_compute_pipeline`, `ComputePass` (pipelines, read-only storage buffers, samplers, dispatch), read-write buffers per compute pass, compute uniforms, `RenderPass::draw_indexed_indirect`, `Device::read_buffer`, `BufferUsageComputeRead`, `DeviceCapabilities::compute`, dispatch and indirect-draw stats. The shader generator reflects compute workgroup sizes and read-write counts, and only recompiles shaders whose hash changed.
- Consequences:
  - Occluders are only pre-pass geometry (opaque, not alpha-tested or surface-shaded). Without a pre-pass (Low tier without SSAO) there is no culling.
  - Fragment shading is saved, but vertex work for hidden objects remains in the pre-pass. A two-phase, previous-frame Hi-Z variant could also cull the pre-pass and shadows later.
  - CPU batching still runs; there is no GPU frustum culling or GPU LOD selection, and indirect draws are one call per batch (no draw-count buffers in SDL_GPU).

### ADR-0052: Local light shadows in one perspective shadow atlas
- Status: Accepted (Slice 56)
- Context: spot and point lights (clustered since Slice 48) lit through walls. Scenes have many local lights, phones have little bandwidth, and SDL_GPU exposes no cube-array depth rendering or geometry shaders.
- Options:
  - Storage: (a) one 2D depth atlas with a fixed tile grid; (b) cube depth textures per point light plus 2D maps per spot; (c) dual-paraboloid maps for point lights.
  - Selection: (a) per-light opt-in plus a per-frame budget ranked by screen coverage; (b) every light.
- Decision: storage (a), selection (a).
  - `RenderSettings::local_shadow_atlas` / `local_shadow_tile` define a grid of at most 8x8 tiles (High 2048/512, Medium 1024/256, Ultra 4096/512, off on Low). Spot lights take one perspective tile (field of view twice the outer angle, up to 85 degrees). Point lights take six 90-degree tiles, picked in the shader by the major axis of the light-to-surface vector, so no cube textures are needed.
  - Lights opt in (`PointLight/SpotLight::cast_shadows`; scenes map `LightComponent::shadows`). Candidates in the view are ranked by range divided by the distance to their sphere, and tiles go out in that order; lights that do not fit stay unshadowed.
  - The world-to-tile matrices (atlas bias included) are appended to the clustered light buffer with the same 64-byte stride, so the PBR shader gains only one sampler (`u_local_shadow`) and no new buffer. Each light stores its first tile and its shadow texel angle; sampling uses a normal offset of about 1.5 texels at the surface's distance, the raster depth bias of the sun shadow pipeline, and the sun's 3x3 PCF setting, clamped inside the tile.
  - Casters are culled per tile on the CPU and batched like cascades; the shadow pipelines are shared with the sun.
- Consequences:
  - Every shadowed light is re-rendered every frame (no caching of static lights yet), and the atlas resolution is per tile, not per light.
  - Cube-face seams are possible at grazing angles because PCF clamps to each tile. Translucent and alpha-tested casters are not supported in local shadows yet (same as the sun pass).
  - Budget changes switch lights between shadowed and unshadowed without a fade.

### ADR-0053: Flipbook frames and stretched billboards for particles
- Status: Accepted (Slice 56)
- Context: games feed `submit_particles` from their own particle logic (AURORIA evaluates its stateless smoke, fire, spark, rain and snow formulas on the CPU). Smoke and flame textures are 4x4 flipbooks, and sparks and rain read as streaks along their motion; billboards could only show a whole texture as a rotated square.
- Options: (a) one texture per flipbook frame (a batch per frame); (b) per-material flipbook settings; (c) per-instance frame, grid and height/width in the reserved `ParticleInstance::params` fields.
- Decision: (c). `params.y` is the frame (left to right, top to bottom), `params.z` the grid (columns x 16 + rows; 0 = whole texture) and `params.w` the height/width ratio along the rotated up axis (0 or 1 = square). The particle vertex shader applies them; the instance layout (48 bytes) is unchanged.
- Consequences: one batch per effect regardless of frame; zeroed reserved fields keep existing emitters exactly as before. No frame blending (frames switch); grids up to 15 x 15.

### ADR-0054: Object motion vectors as a sparse pass after the forward pass
- Status: Accepted (Slice 57)
- Context: TAA reprojected history from scene depth with the camera matrices only, so moving and animated objects relied on neighbourhood clipping alone. Fine detail on them (stripes, text, foliage-like edges) smeared. Most scene pixels are static, mobile tiers do not run TAA, and every forward pipeline (PBR, surface shaders, blended variants) would need a second colour target for a full G-buffer-style velocity output.
- Options: (a) a second colour target on the forward pass for every draw; (b) a separate motion pass that redraws only the instances that moved, depth-tested against the finished scene depth; (c) per-pixel velocity reconstructed from depth plus an object-ID buffer.
- Decision: (b).
  - Draws carry an optional `motion_id` (`SceneRenderer::submit` / `submit_skinned`; scenes pass the entity id). The renderer keeps each id's previous model matrix and joint palette and, on TAA frames with a valid history, redraws visible opaque draws whose matrix or joints changed (bitwise compare). Previous joints are appended to the frame's joint palette, so skinned motion uses the same storage buffer.
  - `motion.vert` / `motion_skinned.vert` repeat the position math of the main pass (invariant `gl_Position`), test LessEqual against the scene depth without writing it, and `motion.frag` writes into an RG16F target the previous-camera texture-space position of the surface's current point minus that of its previous position. Untouched pixels stay 0.
  - `taa.frag` subtracts that offset from its camera reprojection, read at the same closest-depth texel of the 3x3 neighbourhood (so silhouettes are dilated with the foreground's motion).
  - The pass and its texture exist only on frames where something moved (`SceneStats::motion_draws`, `motion_batches`). `RenderSettings::motion_vectors` (default on) turns it off.
- Consequences:
  - Alpha-tested draws are skipped (the motion pass does not discard), so they keep camera-only reprojection. Blended draws and particles have no motion vectors.
  - Vertex animation in surface shaders is not seen (they only change fragments today). Ids must be unique per object; the first submission of an id in a frame wins.
  - Rejected (a): it doubles colour bandwidth for every opaque pixel on every frame. Rejected (c): it needs an extra ID target and per-object matrices in a buffer, for the same result.

### ADR-0055: Temporal upscaling inside the TAA resolve
- Status: Accepted (Slice 58)
- Context: dynamic resolution and `render_scale < 1` rendered the 3D scene at a lower size and the tonemap stretched it bilinearly, so lower scales cost detail roughly in proportion to the pixel count. TAA already jitters every frame and keeps a history; temporal upscalers (AMD FSR 2, MIT-licensed and documented at gpuopen.com; Unreal TSR documentation; Karis 2014 "High Quality Temporal Supersampling") use that jitter to reconstruct an output-resolution image.
- Options: (a) integrate FSR 2/3 source (MIT, large: ~10 compute passes, its own resource layout, HLSL/GLSL permutations to port to SDL_GPU MSL); (b) a spatial upscaler only (FSR 1 EASU/RCAS) after TAA; (c) a single-pass reconstruct-and-accumulate resolve owned by VICTUS, sharing taa.frag's reprojection and clipping.
- Decision: (c).
  - When TAA is on, `RenderSettings::temporal_upscale` (default on) and the render size is below the output in either axis, the resolve runs `taa_upscale.frag` at output resolution into an output-sized history. Each output pixel gathers the 3x3 render texels around it and weights them by a Gaussian fit of a Blackman-Harris window over their unjittered distance to the output pixel centre (the jitter offset is undone per sample). The reconstructed colour blends with the reprojected, Catmull-Rom sampled, YCoCg-clipped history; its weight scales with the nearest sample's kernel weight, so output pixels between this frame's samples lean on history.
  - The jitter cycle grows to `ceil(8 * ratio^2)` (FSR 2 recommendation), clamped to 8..64 (`temporal_jitter_period`).
  - Bloom, exposure and tonemap read the output-resolution image; the bloom chain still starts at render resolution (cost stays tied to render scale).
  - History stays at output size while dynamic resolution moves the render scale, so scale changes do not reset accumulation.
- Consequences:
  - Static and slowly moving content converges towards native-resolution edges (pixel-measured in `victus_gpu_tests`); fast disocclusions show the reconstructed render-resolution image until history builds again. No sharpening pass and no reactive/transparency mask yet: particles and blended draws can smear like in plain TAA.
  - Low and Medium tiers do not run TAA, so they keep bilinear scaling (mobile cost unchanged). Rejected (a): too large to own across three shader backends for the gain over (c) today; revisit with a measured quality gap. Rejected (b): spatial upscaling cannot recover sub-pixel detail.

### ADR-0056: Baked irradiance volumes (probe grid, SH9 per probe)
- Status: Accepted (Slice 59)
- Context: diffuse ambient light came only from the sky/environment SH, so interiors, areas under overhangs and surfaces next to bright or coloured geometry received the same ambient light as open ground. Roadmap item 13 asks for scalable GI, baked first. Reference designs: Unity Light Probe Groups / Adaptive Probe Volumes, Unreal Volumetric Lightmaps, Godot LightmapGI probes and DDGI (Majercik et al. 2019) for the dynamic follow-up.
- Options: (a) lightmaps (UV2 unwrapping, a path tracer, per-object atlases); (b) a regular grid of probes storing SH9 irradiance, interpolated per pixel; (c) jump straight to dynamic ray-traced probes (needs hardware RT or SDF tracing, not available on the SDL_GPU baseline).
- Decision: (b).
  - `render::IrradianceGrid` (world-aligned box, 2..32 probes per axis, 2..16 vertically) and `IrradianceVolume` store one `SphericalHarmonics9` per probe plus a validity flag, uploaded to an RGBA16F texture laid out (nx*ny) x (nz*9): rgb = coefficient * valid, a = valid.
  - `pbr.frag` binds it at fragment sampler 8 (SPIR-V storage buffers moved to 9/10). The world position is offset along the normal, eight probes are interpolated (two bilinear fetches per coefficient, mixed along y), coefficients are divided by the interpolated validity and the result blends with the environment irradiance by that validity, so unbaked probes and points outside the box fall back to the sky.
  - `IrradianceBaker` captures each probe with `capture_equirect` (the reflection-probe path) and projects it to SH9. It is progressive (`step` with a probe budget) and multi-pass: pass N renders the scene lit by pass N-1, adding one bounce per pass.
  - Runtime: `gameplay::IrradianceVolumeComponent` (size, spacing, intensity, normal offset, capture resolution, bounces, revision). `extract_scene` bakes stale volumes within `GpuAssetCache::set_irradiance_probes_per_frame` (default 8), keeps the previous bake lighting the scene while a rebake runs, and binds the volume containing the camera (smallest first), else the nearest. Moving or resizing rebakes.
  - `RenderSettings::irradiance_volumes` (off on Low: environment SH only).
- Consequences:
  - Coloured bounce light and darker interiors without UV2 or offline tools; editor scenes bake in the background in a few frames. Light changes need a rebake (revision), so dynamic sun/time of day are not tracked.
  - One volume per frame per renderer, no per-probe visibility/occlusion (DDGI depth moments) yet: thin walls can leak light, mitigated by the normal offset. The texture limits a volume to 32x16x32 probes.
  - Rejected (a): large tooling cost (unwrapping, path tracing) for static scenes only. Rejected (c) as the first step; a dynamic, incrementally updated probe option on High/Ultra remains the second half of item 13.

### ADR-0057: Dynamic GI by round-robin probe refresh with feedback
- Status: Accepted (Slice 60)
- Context: ADR-0056 volumes are baked once; a moving sun, time of day, lights switched on or emissive changes left stale indirect light until a manual rebake. Item 13 asks for a dynamic option on High/Ultra. DDGI (Majercik et al. 2019) and Unreal Lumen update probes incrementally with temporal hysteresis; both trace rays, which needs hardware RT or SDF tracing that the SDL_GPU baseline lacks.
- Options: (a) DDGI with compute ray tracing against a software BVH; (b) re-capture probes with the existing raster cube capture, a few per frame, with the volume applied to the capture (feedback) and blended into the stored SH; (c) full rebake on every change.
- Decision: (b).
  - `render::IrradianceRefresher` walks the probes round-robin within a per-step budget, renders each capture with the volume bound (volume intensity clamped to 1 during feedback so the loop cannot diverge with albedo < 1), and mixes the new SH9 into the stored one with weight `blend`. Each cycle adds one bounce; repeated cycles converge to multi-bounce light.
  - `IrradianceVolumeComponent::dynamic` / `dynamic_blend`. After a volume's bake finished, `extract_scene` spends the remaining per-frame probe budget on its refresh. `RenderSettings::dynamic_gi` gates it: on for High/Ultra, off for Low/Medium.
- Consequences:
  - Light changes propagate within about probe_count / budget frames (blend 1), smoother with lower blends. Cost is the per-frame probe budget (default 8 captures of six 16px faces) on the probe renderer.
  - Same limits as ADR-0056 (no visibility data, one volume per frame). Rejected (a) until a GPU BVH/SDF exists; rejected (c) as it stalls frames and drops the previous lighting.

### ADR-0058: Visual scripting graphs compile to Luau modules
- Status: Accepted (Slice 61)
- Context: roadmap item 14 asks for visual scripting over the Luau runtime with typed nodes, validation, debugging and deterministic serialization. Designers should not need a second VM, and graphs must keep every guarantee of scripts (sandbox, call budgets, heap limit, hot reload, per-entity properties, all scripting APIs). References: Unreal Blueprints (event graphs, exec vs pure nodes), Unity Visual Scripting (interpreted graphs; slower than C#), Godot VisualScript (removed in 4.0 for low adoption and maintenance cost), Defold/Roblox (text Luau only).
- Options: (a) interpret graphs at run time in C++; (b) compile graphs to Luau source and load them as ordinary script modules; (c) compile graphs straight to Luau bytecode.
- Decision: (b).
  - `.vgraph` is a JSON document ("format": "victus.graph", version 1): variables (name, type, default, exposed), nodes (id, type, position, literal inputs, config, comment) and links (from [node, pin], to [node, pin]). Serialization sorts nodes, links and literal keys, so files diff cleanly and repeated saves are byte-identical.
  - Pins are typed (exec, any, number, bool, string, vector, entity). A data input takes at most one link, an exec output feeds one node (Sequence fans out). Unlinked inputs use literals (an entity literal "self" is the scripted entity; another string finds an entity by name).
  - Node kinds: events (start, update, fixed_update, collision/trigger enter/exit) become module methods; statements expand a Luau template; pure nodes are inlined expressions; flow nodes (Branch, Sequence, For Range, Do Once) become structured control flow; variable get/set read and write `self` fields. Exposed variables are module fields (inspector-editable per entity like script fields); private ones are stored as `_v_<name>` and hidden.
  - Validation reports errors on the failing node and pin: unknown types/variables/pins, type mismatches, multiple links, duplicate events, exec loops, data loops, statement outputs used from another event, invalid or reserved variable names. Unreachable statements are warnings.
  - The compiler records the node of every generated line; runtime errors in a graph are reported as `... [node 12 Branch]`. An optional trace mode calls `__vg_trace(node)` before each statement for editor debugging.
  - `ScriptHost` loads `.vgraph` modules through the compiler (hot reload and budgets unchanged); `script::luau_source` lets `victus check` and `victus export` validate graphs; the asset database classifies `.vgraph` as a script.
- Consequences:
  - Graph scripts run at Luau speed with no second runtime, and generated code is readable for debugging. Graph changes reload like scripts.
  - Converging exec paths are emitted once per path (code duplication, capped at 200k lines). No functions/macros, custom events or per-node breakpoints yet; the editor graph panel and the debugger come in later slices.
  - Rejected (a): a second execution model to sandbox, budget and keep in sync with every API. Rejected (c): ties the format to Luau's bytecode version and loses readable output for little gain.

### ADR-0059: Graph Editor with its own snapshot undo, drawn with ImDrawList
- Status: Accepted (Slice 62)
- Context: Slice 61 graphs needed an editor. Graph files are assets like materials and prefabs, not scene data. Options for the canvas include the imnodes or imgui-node-editor libraries.
- Options: (a) third-party node-editor library; (b) a canvas drawn with ImGui's ImDrawList and our own hit testing; undo either through the scene UndoStack or a graph-local history.
- Decision: (b) with a graph-local history.
  - The canvas draws nodes, pins and bezier links itself (no new dependency, layout matches the `.vgraph` positions directly). Pin hit testing, node dragging, link dragging and panning are handled in `graph_panel.cpp`.
  - Undo stores serialized graph snapshots (up to 200), coalescing consecutive edits of the same literal, comment or variable. Scene undo is untouched; assigning a graph to an entity is the only scene edit and uses the scene stack.
  - All edits go through a public API that revalidates after each change, so tests and tools drive the editor without a window.
- Consequences:
  - No zoom or minimap yet; nodes are fixed-width. Large graphs cost one serialization per edit (cheap at expected sizes).
  - Rejected (a): extra dependency with its own docking/state quirks for features we can add incrementally.

### ADR-0060: Graph debugging through per-graph trace recorders
- Status: Accepted (Slice 63)
- Context: designers need to see which nodes run and where a graph failed. Graphs are compiled Luau (ADR-0058); Luau offers debug hooks (line/call) and per-function instrumentation. Unreal Blueprints highlight executed wires and nodes during PIE; Unity Visual Scripting shows flow animation.
- Options: (a) Luau debug line hooks mapped through the compiler's line table; (b) compile-time trace calls (`__vg_trace(node)`) recorded by the host; (c) re-interpret graphs in a debug VM.
- Decision: (b). Traced builds start each module with `local __vg_trace = __vg_trace_for and __vg_trace_for("<path>") or function(_node) end`, so the recorder is bound once per module (no lookup per call) and untraced hosts or other runtimes stay valid. Events and statements are traced; pure nodes are inlined and not traced. The host counts runs per graph and node; the editor turns counts into fading highlights. Runtime errors keep the node from the existing `[node N Title]` annotation.
- Consequences:
  - Only editor play mode pays the cost (one C call per traced node); exported games compile without trace.
  - Breakpoints and stepping need pausing inside a Luau call (debug interrupt + resumable coroutine); left for script debugging (Phase 5 item). Rejected (a): hooks slow every script and the line table does not mark entry points cleanly; rejected (c): a second runtime.

### ADR-0061: Continuous frame profiler over the zone capture
- Status: Accepted (Slice 64)
- Context: the core profiler (ADR-era Slice 1) recorded zones only for one-off traces. Users need live frame-time percentiles and per-system/per-pass costs in the editor and a machine-readable report from `victus run`. SDL_GPU (ADR-0003) has no timestamp queries, so true per-pass GPU durations are not available on any backend.
- Options: (a) per-frame drain of the existing lock-free-per-thread zone capture, aggregated into rolling windows; (b) a separate counter API per subsystem; (c) Tracy/Optick integration.
- Decision: (a). `profiler::FrameProfiler` keeps a capture running, drains it at each frame boundary and aggregates per-name totals (nested same-name zones counted once per thread) into `SampleWindow`s, giving frame p50/p95/p99 and per-scope mean/p95/max/calls. Runtime names (systems, render passes) use `profiler::intern` for stable pointers. It can keep all zones of the next N frames for a Chrome/Perfetto trace. GPU cost is shown as CPU encode time per pass (`pass.<name>`) plus the time the CPU waits on the GPU (`gpu.acquire_swapchain`, `gpu.submit_and_wait`); memory comes from `rhi::DeviceStats` and the opt-in allocation tracker.
- Consequences:
  - One profiler per process; zone cost is two timestamps and a vector push, drained every frame, so it stays on in the editor.
  - No per-pass GPU durations until SDL_GPU exposes timestamp queries (or a native backend is added); the report names this explicitly. Rejected (b): duplicate instrumentation; rejected (c): external dependency and network listener for what the existing capture already provides.

### ADR-0062: Material graphs compile to surface-shader GLSL
- Status: Accepted (Slice 68)
- Context: surface shaders (ADR-0035) need GLSL. Artists expect node-based material editing, and VICTUS already has a typed node-graph document model, deterministic serialization and an editor canvas for visual scripts (ADR-0058/0059).
- Options: (a) reuse the visual-script graph model with a material domain and compile graphs to the surface function of the existing surface-shader path; (b) a separate material graph model and editor; (c) a new shader pipeline with its own uniforms, samplers and permutations per graph.
- Decision: (a). A `.vmatgraph` is a `victus.graph` document with `"domain": "material"` (`script::GraphDomain`), registered as `AssetKind::Shader`. Material nodes (`mat.*`: Surface Output, Material Surface, UV/positions/view/normals/vertex colour/time, Parameter 0-3, the four material texture slots, constants, generic math, vector, UV and effect nodes; 55 in total) are pure GLSL expression templates. Generic "any" pins take the widest connected type (float < vec2 < vec3 < vec4) and narrower values are splatted or padded, wider ones truncated. The compiler (`compile_material_graph`) emits one local per used node output in dependency order and assigns the Surface fields whose output inputs are linked or given a constant; unlinked fields keep the material's values. `runtime::load_surface_shader_code` turns a shader asset into GLSL (text for `.vshader`, compiled graph for `.vmatgraph`), so `GpuAssetCache`, hot reload, the built-in PBR fallback, `victus check` and export are shared with hand-written shaders. The Graph Editor switches its palette, pin colours, literal editors (colour pickers, vectors) and side panel by domain; saving compiles the GLSL and reports errors.
- Consequences:
  - A material graph has exactly the capabilities of a surface shader: no new uniforms or samplers, four vec4 parameters, the material's four textures. Graph errors name the file and node; GLSL errors name generated lines.
  - Script graphs keep their exact file format (no domain key); the script compiler refuses material graphs.
  - Rejected (b): duplicate model, serialization and canvas. Rejected (c): pipeline permutations and new resource bindings per graph; revisit when graphs need custom textures or vertex-stage nodes.

### ADR-0063: Chunked heightfield terrain with index-list LODs, skirts and vertex splat weights
- Status: Accepted (Slice 69)
- Context: roadmap item 18 needs large outdoor ground that scales to mobile: LOD, layered materials, collision and editing. The renderer already selects mesh LODs by screen-space error and culls per draw (frustum, GPU occlusion); surface shaders can read four material textures, four vec4 parameters and vertex colours; Jolt has a native height-field shape.
- Options: (a) CPU chunks as procedural meshes with LOD index lists and skirts, splat weights in vertex colours, a built-in surface shader; (b) GPU clipmaps / geometry from a height texture in the vertex shader (needs vertex texture fetch in mesh shaders, new pipelines and a terrain-specific pass); (c) CDLOD quadtree with morphing (needs per-draw morph uniforms and a custom vertex shader); (d) splat weights in a dedicated texture (needs a fifth sampler or a terrain-only material layout).
- Decision: (a). A `.vterrain` stores u16 heights and RGBA8 splat per sample (2^n+1 per side). Each 32x32-quad chunk is a `scene::ProceduralMesh` whose LODs are index lists over one vertex set (strides 2..32, same diagonal as the full grid); errors are max(geometric error, splat-weight deviation x half the coarse cell) and monotonic, so the existing `select_lod` and instancing/culling paths work unchanged. Skirts (depth max(1.25 x worst geometric error, 0.2% of height, 5 cm)) hide cracks without stitching. The built-in terrain surface shader decodes splat weights from vertex colours (undoing the vertex shader's sRGB decode) and blends layer textures carried in the four material texture slots with per-layer tint and tiling in the shader parameters. Collision uses Jolt `HeightFieldShape` (block size 2/4, ~1 mm quantization) via a runtime-only `physics::StaticHeightfieldComponent`, so physics stays independent of the terrain module. `Heightfield` revisions per chunk let several scenes share one field and rebuild only edited chunks.
- Consequences:
  - Painting resolution equals the sample spacing; no per-layer normal/roughness maps (roughness is per terrain); four layers maximum.
  - No geomorphing: LOD switches pop slightly, bounded by the pixel error threshold.
  - The collider is rebuilt whole on every edit (fine up to 1025^2; sculpt tools may need per-region updates later).
  - Revisit (b)/(c) when the renderer gains vertex texture fetch and per-draw custom vertex shaders, and (d) when materials gain more samplers.

### ADR-0064: Projected decals as a depth-reconstruction pass between opaque and blended geometry
- Status: Accepted (Slice 77)
- Context: roadmap item 21 needs decals (stains, cracks, bullet holes, markings) in the forward renderer, on every quality tier. There is no G-buffer: PBR inputs exist only inside the forward fragment shader. Scene depth is already sampled after the forward pass (soft particles, SSAO, TAA).
- Options: (a) draw each decal box after opaque geometry, reconstruct the surface position from depth and blend into the HDR colour; (b) clustered forward decals: bin decals into the light clusters and evaluate them inside pbr.frag before lighting (needs a decal atlas or bindless textures, another storage buffer and touches every surface shader); (c) mesh decals (clipped geometry generated on the CPU per decal); (d) a thin G-buffer (albedo/normal) for decal targets.
- Decision: (a). `render::Decal` is the unit box through a transform, projecting along local -Z; `SceneRenderer::add_decal` collects up to 1024 per frame (frustum culled, nearest kept, drawn by `sort_order` then far to near). When decals are present the forward pass splits into opaque (`forward`), `decals` (no depth attachment, front-face culled box so each pixel shades once also from inside, depth-reconstructed world position, derivatives taken before any discard) and `forward_blended` (blended geometry and debug lines) so glass and water are drawn over decals. Three blend modes: Multiply (dst x mix(1, colour, alpha); modulating lit colour equals modulating albedo for diffuse light), Alpha (unlit paint) and Additive (emissive). Angle fade uses the face normal from depth derivatives; depth fade softens the box ends. `gameplay::DecalComponent` ("Decal" schema) is extracted by the runtime; the editor creates one with Create > Decal.
- Consequences:
  - Decals cannot change normals, roughness or metalness, and Multiply also scales specular highlights; Alpha decals ignore lighting and shadows.
  - Decals project onto everything opaque inside the box, including moving objects (no receiver masks yet).
  - One draw call per decal; fine for hundreds, not for thousands.
  - Revisit (b) when the renderer gains bindless textures or an atlas, or if per-material decal masks are needed.

### ADR-0065: 2D lights through a screen-space light accumulation target

- Status: Accepted (Slice 78)
- Context: 2D scenes (sprites, tilemaps, 2D particles) had no lighting; roadmap item 21 asks for 2D lights. Normal-mapped or shadow-casting 2D lighting needs per-sprite normal maps and occluder geometry that the asset pipeline does not have yet.
- Decision: `SpriteBatch` gains an opt-in lighting mode. `set_lighting(ambient)` enables it; `render_lights()` (after `prepare()`, before the colour pass) renders an RGBA16F light target at the frame size, cleared to the ambient colour, with one additive quad per point/spot light (`light2d.vert/frag`: smooth window falloff `(1-(d/r)^2)^2` raised to a falloff exponent, spot cone between inner and outer half-angles, view-rectangle culling). Lit sprites use `sprite_lit.frag`, which multiplies the sprite colour by the light texel at `gl_FragCoord`. Sprites opt in with `Sprite::lit`; additive sprites stay emissive; editor overlays are unlit. `gameplay::Light2DComponent` (Point / Spot / Global, colour, intensity, radius, angles, falloff, enabled) is extracted by `extract_sprites`: Global lights sum into the ambient, any enabled 2D light turns lighting on (scenes without them render exactly as before), spot lights shine along local -Y and radius scales with the transform. `SpriteComponent::unlit` opts sprites out; tilemaps and non-additive 2D particles are lit.
- Consequences: one extra render-target pass per lit 2D frame and one extra texture bind per lit batch; light count is unbounded in practice (per-light quads, culled). No normal maps or 2D shadows yet; those can layer on the same light target later. HDR light values above 1 brighten lit sprites but the 2D target is still RGBA8, so they clip.

Date/status; problem/constraints; candidates; exact versions and primary sources; license/platform matrix; prototype/benchmark method/results; decision/rejected options; risks/rollback/revisit trigger.

### ADR-0066: Spatial upscale and contrast-adaptive sharpening for scaled-down rendering

- Status: Accepted (2026-11-18)
- Context: phones render the 3D view at 0.6-0.7 render scale without TAA; the tonemap pass stretched the low-resolution frame with one bilinear fetch, which reads as a soft, smeared image on a 400+ dpi screen.
- Decision: `RenderSettings::spatial_upscale` (default off) and `RenderSettings::sharpen` (0..1, default 0). When the view is scaled down and no temporal upscaler runs, tonemap runs at render resolution into an RGBA8 sRGB texture; `upscale_sharpen.frag` resamples it to output size with a 9-tap Catmull-Rom filter clamped to the 2x2 source texels (no ringing) and applies RCAS-style sharpening limited by the local min/max (no halos). Filtering happens in linear light (sRGB texture). FXAA, if enabled, runs after it at output resolution. `sharpen` alone at full resolution runs the same pass without resampling. `SceneStats::spatial_upscale` / `sharpened` report the path.
- Evidence: `gpu quality: spatial upscale resamples sharper than bilinear without halos` (lavapipe): texture detail energy 697k vs 660k for bilinear (full resolution 894k), brightest edge pixel 561 vs face 564 (no overshoot), mean brightness preserved.
- Consequences: one extra full-screen pass (13-17 bilinear fetches) at output resolution; tonemap becomes cheaper (render resolution). Not measured on a real Mali/Adreno device yet.

### ADR-0067: Alpha-tested shadow casters and a four-tap soft-shadow mode

- Status: Accepted (2026-11-18)
- Context: the shadow pass ignored `alpha_cutoff`, so foliage cards cast solid rectangles; phones could only choose hard 1-tap or 9-tap PCF.
- Decision: casters with `alpha_cutoff > 0` and a base colour texture draw with `shadow_alpha.vert/frag` (discard below cutoff); casters are sorted opaque first, then by texture, and only batch with matching alpha-test state. `RenderSettings::fast_soft_shadows` selects a 4-tap tent PCF (half-texel offsets) between hard and the 9-tap soft path.
- Evidence: `gpu quality: alpha-tested casters cut holes into their shadow` (8 lit / 8 shaded checker cells under a cut-out caster), `fast soft shadows widen the penumbra with four taps` (penumbra 85 hard / 101 fast / 105 soft pixels).
- Consequences: one extra pipeline and texture bind per alpha-tested caster group in the shadow pass.

### ADR-0068: Animation controllers as `.vanim` JSON state machines with phase-synced blend spaces

- Status: Accepted (2026-11-18)
- Context: Animators played one clip at a time, chosen by scripts (`play_animation("Walk")`); characters need parameter-driven state machines, 1D/2D blend spaces and interruptible cross-fades authored as assets, as in Unity Animator Controllers, Godot AnimationTree and Unreal Animation Blueprints.
- Decision: a JSON `.vanim` asset (AssetKind::AnimController) with typed parameters (float, int, bool, trigger), states that play a clip or a 1D/2D blend space, and ordered transitions (any-state first) with all-of conditions, a cross-fade duration in seconds, optional exit time and start offset. `AnimatorComponent::controller` names the asset; clips resolve by name against the Animator's model at run time. 1D weights are piecewise linear; 2D weights use Cartesian gradient bands (Johansen 2009, Unity "Freeform Cartesian") — chosen over Godot's triangulated blending because it needs no triangulation step, is exact at every point and stays defined outside the hull. Blend spaces are phase-synced (shared normalized time, weighted-sum cycle length). Transitions may interrupt a running fade; the last output pose is frozen as the fade source. Looping states check exit times below 1 every cycle on the crossing frame (Unity semantics); otherwise an exit time stays satisfied once reached. Parameters are runtime state, not serialized. A controller that fails to load falls back to plain clip playback; missing clips contribute the rest pose; both log once.
- Evidence: `victus_animation_tests` controller cases (parsing and validation errors, 1D/2D weight properties, phase-synced durations, triggers, exit time, any-state, mid-fade freeze, reload keeps parameters, load-error fallback), `fuzz: animation controllers` (mutated documents never crash; accepted ones round-trip).
- Addendum (2026-11-18, root motion): states opt in with `"root_motion": true`; the controller's `root_node` (default: the model's first root node) supplies the motion. The node's horizontal (XZ) travel and yaw since the previous update leave the pose (pinned to their clip-start values) and move the Animator's entity in its parent space, scaled and rotated by the entity's transform; vertical motion stays in the pose (Unity's default "bake Y"). Travel is measured on the unwrapped cycle so loops do not pop; blend weights and cross-fades weight it. `AnimatorComponent::apply_root_motion = false` only reports it (`AnimationSystem::root_motion`, Luau `entity:root_motion()` in world space) so a script can feed a CharacterController, as in Godot's root-motion API. Evidence: controller_tests root-motion cases (loop wrap, blend, in-place states, rotated/scaled entities, report-only mode, turning one-shot) and "script: root motion API reports world-space travel".
- Consequences: one layer per Animator (no layered/additive blending or avatar masks yet), no sub-state machines, no per-transition interruption settings beyond "the destination state's transitions may interrupt"; root motion and blend-space sync markers are future work. Duration in seconds only (Unity's normalized "Fixed Duration off" mode is not offered).

### ADR-0069: Starter characters as authored GLBs embedded in the engine, generated by a bpy script

- Status: Accepted (2026-11-18)
- Context: the 3D templates used a procedural robot built in C++ (`engine/project/src/robot.cpp`, 11 joints, two meshes). The starter characters were specified as two original, recognisable 20k-35k triangle hard-surface robots sharing one rig and seven clips, with editable Blender source, going through the normal import pipeline. Alternatives: (a) keep growing the procedural C++ generator; (b) author GLBs and ship them in a data install directory next to the binaries; (c) author GLBs and embed them in the engine binary, written into projects by the template.
- Decision: (c) (geometry superseded by ADR-0121; the generator is now `tools/characters/build_characters.py`). `tools/characters/build_vanguard.py` builds the rig, both meshes, materials, sockets and clips with Blender's `bpy` module (5.0.1) and exports self-contained GLBs (deform bones only, actions as NLA strips, active vertex colour) plus the `.blend`. `cmake/EmbedBinary.cmake` turns the committed GLBs into byte arrays; `project::starter_characters()` exposes them and the templates write them with fixed `.meta` UUIDs into `assets/models/characters/`. Projects import them through the asset database like any model; `assets::import_gltf_memory` imports the embedded bytes directly when a scene is built before the project exists (instantiation moved to `assets/instantiate.hpp` so the project module can use it). (a) was rejected because hard-surface detail (bevels, weighted normals, curved shells) is far easier to review and edit in Blender and the brief requires editable source; (b) was rejected because `victus new` must work from a single binary and installers/tests would need a located data root. Embedding adds about 3 MB to binaries that create projects.
- Licensing: Blender's licence says output is the user's sole property and published `bpy` scripts must be GPL-compatible (https://www.blender.org/about/license/); the generator is Apache-2.0, which the FSF lists as GPLv3-compatible (https://www.gnu.org/licenses/license-list.html). Blender is a build tool only and is not distributed. The GLBs are original VICTUS assets under the repository licence.
- Evidence: `victus_asset_tests` starter-character cases (zero importer warnings, shared 21-joint skeleton and bind pose, clip lengths, sockets, budget, template hierarchy, controller state flow, V-02/none options, in-memory import rejecting external references), `victus_project_tests` 3D template case (jump, fall, land), `victus_cli_smoke`.
- Consequences: rigid skinning (one joint per vertex) suits the armour but would need weight painting for soft shells; the exporter is not bit-reproducible, so the reviewed GLBs are committed rather than regenerated in CI; regenerating needs a Python 3.11 `bpy` wheel. The old `robot.cpp` generator is removed; the arena sample kept its own `robot.gltf` until it was regenerated with Orion and Nova (2026-11-20); that file now lives on only as a test fixture, `tests/fixtures/robot.gltf`.

### ADR-0070: Coverage-preserving alpha mips for alpha-tested textures

- Status: Accepted (2026-11-18)
- Context: Camera-responsive fidelity (roadmap 6b) asks that alpha-cutout surfaces stay readable during zoom. `render::build_mip_chain` box-filters alpha, so sparse cutout textures (leaves, chain-link fences) average below the material's cutoff in coarser levels. The GPU test (`gpu_alpha_coverage_tests.cpp`) measured on-screen coverage of a 30% speckle texture dropping from 0.28 at a close-up to 0.002 at 15 m and 0 at 40 m. Alternatives: (a) Castaño's coverage-preserving mips: per level, bisect for the alpha reference that gives the base level's alpha-test coverage, then scale alpha by cutoff / reference (offline, no runtime cost; Unity's "Mip Maps Preserve Coverage", NVTT); (b) scale alpha in the shader by the sampled LOD (Golus; a fixed formula, needs `textureQueryLod` or derivatives in every alpha-tested shader including shadows); (c) hashed alpha testing (Wyman and McGuire 2017; fixes sub-texel erosion too but is noisy without TAA); (d) alpha-to-coverage (needs MSAA, which the renderer does not use).
- Decision: (a) in `render::preserve_alpha_coverage(chain, cutoff)`, applied at cook time. Coverage is matched to the full-resolution source, so levels dropped by `max_size` do not drift. `TextureImportSettings::alpha_coverage_cutoff` (0 = off, stored only when set) enables it for textures, with a "Preserve alpha coverage" toggle and cutoff slider in the editor's Texture Import Settings. The glTF importer applies it to the base colour texture of `MASK` materials at their `alphaCutoff`, and caches textures per (image, sRGB, cutoff). Importer versions bump to texture v4 and model v6, so existing assets re-import.
- Evidence: `victus_render_tests` "coverage-preserving alpha mips..." (coverage within 0.1 of the source on every level with at least 16 texels, colour untouched, no-ops for cutoff 0/1 and single levels); `victus_asset_tests` "alpha-tested textures get coverage-preserving mips" (settings JSON, `max_size` drop, MASK vs OPAQUE glTF); `victus_gpu_tests` "gpu alpha coverage..." (on-screen coverage at 0.5/6/15/40 m: 0.28/0.11/0.15/0.18 preserved against 0.28/0.11/0.002/0 plain).
- Consequences: one-texel features still erode under bilinear alpha testing at mid distances (6 m in the test: both chains render 0.11), which only (c) or (d) addresses. Hashed alpha is the next step if foliage needs it, after TAA becomes standard on all tiers. Coverage, not shape, is preserved, so a thin silhouette can thicken slightly as holes fill. Blended (`blend: alpha`) materials are not affected.

### ADR-0071: Overdraw debug view as a depth-complexity count

- Status: Accepted (2026-11-18)
- Context: Camera-responsive fidelity (roadmap 6b) asks for measured overdraw, separate from the triangle and shading-cost counters in `SceneStats` (commit 1483e14). Foliage, fences and blended layers cost fill rate that triangle counts do not show. Alternatives: (a) depth complexity: redraw the visible batches without depth testing into an additive 8-bit counter, show it as a heat ramp and read it back (Godot's `DEBUG_DRAW_OVERDRAW` draws meshes additively in the same spirit; Unreal's Quad Overdraw colours blue to red to white); (b) Unreal-style quad overdraw: count 2x2 helper-lane quads with atomics on a storage image, which needs fragment-stage storage writes the RHI does not expose on every backend and a second resolve; (c) GPU pipeline statistics queries (fragment invocations), which SDL_GPU does not expose and which give one number, not a per-pixel picture.
- Decision: (a). `RenderSettings::debug_view = DebugView::Overdraw` replaces the final image: the opaque, alpha-tested and blended batches selected for the main view (after frustum culling and LOD selection, before occlusion culling) are drawn with the pre-pass vertex path (plain or skinned, culled or double-sided) and `overdraw.frag`, which adds 1/255 per fragment into a persistent RGBA8 counter at render resolution. `overdraw_heat.frag` maps 0/1/2/3/4/5-7/8+ to black/blue/green/yellow/orange/red/white. `SceneRenderer::read_overdraw()` returns covered pixels, total layers, the maximum and the mean per covered pixel. The lit passes have no consumer that frame and are culled by the render graph; TAA history and eye adaptation restart when the view returns. The editor toggles it from View > Overdraw View and the command palette; it is never saved to the project.
- Evidence: `victus_gpu_tests` "gpu overdraw..." (three stacked opaque planes give a maximum of 3 and a yellow centre with black empty space; opaque + alpha-tested + blended stacks count 3; a back-facing plane counts only when double-sided; turning the view off restores the lit image and empties the readback; out-of-range values sanitise to None); `victus_editor_tests` "editor: overdraw view..." (toggle, readback from the 3D template, survives quality changes, not persisted).
- Consequences: it measures rasterised layers, not shaded fragments: the depth pre-pass and early-z reject most hidden opaque layers in the real image, so the view shows where geometry stacks, not exact pixel-shader cost. Alpha-tested holes are counted as covered (the counter does not sample textures), particles, decals, terrain-only paths and lines are not counted, and counts saturate at 255. Quad overdraw and per-pixel shader cost remain open (they need storage writes from fragment shaders).

### ADR-0072: In-process crash reports and local diagnostics bundles

- Status: Accepted (2026-11-18)
- Context: players and developers need crash reports, symbol handling, diagnostics bundles and explicit privacy controls; the competitor benchmark (docs/audits/COMPETITOR_BENCHMARK.md) puts it first among unblocked gaps. Before this, `install_crash_handlers` only printed a line on a fatal signal. Alternatives: (a) Crashpad or Breakpad: out-of-process handler and minidumps, the most robust capture (the handler survives a corrupted process) but a large dependency with its own build, a separate handler executable to ship per platform and minidump tooling to read results; (b) Sentry Native or a similar SDK: Crashpad plus an upload service, which means sending users' data to a third party by default; (c) an in-process handler that writes a plain-text report with module+offset frames and the last log lines, like Godot's backtrace-on-crash and Unity's local crash folder, plus a separate offline symbolizer.
- Decision: (c). `crash::Session` (victus/core/crash.hpp) installs SIGSEGV/SIGABRT/SIGFPE/SIGILL/SIGBUS handlers on an alternate stack (Windows: an unhandled-exception filter and CRT signals), a `std::terminate` handler, a 64-line breadcrumb log sink and a per-session log file flushed per line; reports are formatted into static buffers and written with `open`/`write` in the handler, frames carry module path + offset and, on Linux, the module's GNU build-id. A `sessions/<app>-<pid>.running` marker left by a dead process tells the next start the previous session ended unexpectedly. `player::create_diagnostics_bundle` (victus/player/diagnostics.hpp) zips crash reports, recent logs, system facts, `victus.project` and `victus check` results with a README and manifest, replacing the home folder, user name and project path by default; `victus diagnose` exposes it and the editor can call the same function. `tools/crash/symbolize.py` resolves frames offline with llvm-symbolizer/addr2line and refuses symbol files whose build-id differs. ZIP output is a small stored-only writer (victus/core/zip.hpp) rather than a new compression dependency. Nothing is ever uploaded.
- Evidence: `victus_core_tests` "crash: ..." (report format, listing, stale markers, pruning) and "zip: ..." (CRC-32 check value, round trip, unsafe names, corruption); `victus_export_tests` "diagnostics: ..." (contents, limits, redaction, opt-outs, unopenable project); `victus_cli_diagnostics` (real SIGSEGV, uncaught exception and failed `VICTUS_VERIFY` in child processes each leave a report with frames; `victus diagnose` bundles them and the zip extracts with `cmake -E tar`). Symbolizer checked by hand against a `-g` test program, a split `.debug` file and a deliberately mismatched one (docs/STATUS.md).
- Consequences: an in-process handler is best effort: heap corruption or a smashed stack can stop it from writing; there are no minidumps (no register or memory state), no symbols uploaded or served, and no automatic upload or crash aggregation. Windows and macOS handlers compile in CI but have not been run against a real crash locally; Android reports have no frames. A future out-of-process handler (Crashpad) can write next to these reports without changing the bundle format.

### ADR-0073: Inverse kinematics as post-animation constraint components

- Status: Accepted (2026-11-18)
- Context: the competitor benchmark lists "no IK" as an animation gap; Godot 4.6+ ships TwoBoneIK3D, FABRIK3D, CCDIK3D and LookAtModifier3D as SkeletonModifier3D nodes, Unity has Animation Rigging constraints, Unreal has Two Bone IK/FABRIK/CCDIK nodes. Alternatives: (a) CCD only: simple but curls chains unnaturally; (b) Jacobian / damped least squares: general, joint-limit friendly, but heavier and needs tuning; (c) analytic two-bone (law of cosines, pole/bend hint) for limbs plus FABRIK (Aristidou & Lasenby, Graphical Models 73(5), 2011) for longer chains plus an aim constraint.
- Decision: (c). `IKConstraint` (victus/animation/ik.hpp) is a reflected component on the chain's end entity with `solver` (two_bone, chain, look_at), `weight`, a target entity or `target_position`, an optional pole entity, `match_rotation`, `chain_length`, `iterations`, `tolerance`, `max_extension` and look-at `aim_axis`/`max_angle`. `apply_ik` runs inside `AnimationSystem::update` after clips and controllers are sampled, parents' chains first by hierarchy depth, writes only local rotations, and blends with the animated pose by nlerp. An internal `IkRuntime` component caches the input pose so procedural (unanimated) rigs with weight < 1 do not drift. Luau gets `entity:set_ik_target` and `entity:ik_state`.
- Evidence: `victus_animation_tests` "ik: ..." (9 cases, 75 assertions: reach, unreachable clamping, pole plane, FABRIK convergence and bone lengths, look-at cone, weights, ordering, no drift), `victus_script_tests` "script: IK targets from Luau".
- Consequences: no joint limits on Chain, no pole for Chain, non-uniform parent scale approximated, a disabled constraint on an unanimated rig leaves the last IK pose, no editor gizmo. Full-body IK and physics-based characters remain future work.

### ADR-0074: Controller layers with bone masks and additive blending

- Status: Accepted (2026-11-18)
- Context: one state machine per character cannot shoot while running or add breathing on top of locomotion; the benchmark lists "no additive layers or masks". Unity Animator layers (override/additive, Avatar masks, layer weights, additive = offset from the clip's first frame), Unreal Layered blend per bone and Godot AnimationTree blend/add nodes with filters cover this. Alternatives: (a) a general blend graph (Unreal AnimGraph, Godot AnimationNodeBlendTree): most flexible, much more authoring surface; (b) Unity-style layers in the existing `.vanim` file: each layer a state machine over the shared parameters, with a node-name mask, a weight and a blend mode.
- Decision: (b). `.vanim` gains `"layers"`: `name`, `weight`, `weight_parameter`, `blend` (`override` | `additive`), `reference` (`first_frame` | `rest`, additive only), `mask`/`exclude` (node names, subtrees included; the nearest listed ancestor decides) and its own `default_state`/`states`/`transitions` (parsed by the same code; errors are prefixed `layers[i].`). Layer states may be empty (no clip: no influence). Layers apply in order after the base layer and before IK. Override layers sample over the current base pose, so nodes their clips do not animate and empty states keep the base, and cross-fades inside a layer blend from the base. Additive layers sample a delta (translation difference, local rotation `ref⁻¹·pose`, scale ratio) against each state's normalized-time-0 pose or the rest pose; deltas are cross-faded in delta space and applied scaled by weight × mask. Triggers consumed by a layer transition are consumed for every layer. Runtime weights (`set_layer_weight`) survive hot reloads by layer name. Root motion stays on the base layer.
- Evidence: `victus_animation_tests` "layers: ..." (6 cases: parsing and nested errors, override by weight/parameter/runtime weight, mask/exclude/unknown nodes, empty states and in-layer fades, additive translation and rotation against first frame and rest, hot reload), `victus_script_tests` layer weights case.
- Consequences: no per-bone mask weights (masks are 0/1), no layer sync (timing shared with another layer), no layer IK pass flags, no blend graph. The editor Animation window does not show layers yet (a separate Studio change).

### ADR-0075: Retarget clips between rigs by bone name

- Status: Accepted (2026-11-18)
- Context: clips bought or captured for one character (Mixamo, a store pack) cannot drive another rig; the benchmark lists "no retargeting". Unity retargets only Humanoid models through a configured Avatar (https://docs.unity3d.com/6/Documentation/Manual/Retargeting.html); Unreal's IK Retargeter maps bone chains between two IK Rigs, with optional IK for hand and foot contact (https://dev.epicgames.com/documentation/en-us/unreal-engine/ik-rig-animation-retargeting-in-unreal-engine?application_version=5.2); Godot maps each skeleton onto SkeletonProfileHumanoid with a BoneMap on import, can normalize position tracks by the Hips height and overwrite bone rests (https://docs.godotengine.org/en/stable/tutorials/assets_pipeline/retargeting_3d_skeletons.html). Alternatives: (a) a humanoid profile with muscle space (Unity) — needs an avatar authoring UI and only covers humanoids; (b) chain mapping with IK (Unreal) — needs IK rig assets; (c) per-bone mapping by name, baking each mapped bone's world-space rotation change relative to its rest pose, root translation scaled by the root's rest height.
- Decision: (c). `AnimatorComponent::clip_source` names another model whose clips are retargeted onto this Animator's model and merged with its own clips (same name: the model's own clip wins). `map_bones` matches target to source bones by an explicit `bone_map`, then by exact name, then by normalized name (namespace before the last `:`/`|` stripped, lowercased, `_ . - space` removed, so `mixamorig:Left_Arm` matches `LeftArm`); each source bone drives at most one target bone, explicit mappings first. `retarget_clip` samples the source at the union of its key times (resampled uniformly at `max_sample_rate`, 60 Hz, when denser) and, per mapped bone, sets the target's world rotation to `(Ws·Ws0⁻¹)·Wt0` (source world rotation change since rest, applied to the target's rest world rotation), converted back to local through the target's own (possibly unmapped) parents. Only the root (the first mapped bone whose source animates translation) gets translation: the source travel in world space, scaled by the ratio of the rest-position lengths, rotated into the target parent's space. Other bones keep the target's rest lengths; unmapped bones keep their rest. Retargeted sets are cached per (model, source) and rebuilt when either model reloads.
- Evidence: `victus_animation_tests` "retarget: ..." (5 cases: name normalization and mapping priority, identical rigs reproduce the pose, world rotation change preserved across a different rest orientation and a Z-up unmapped armature with proportions kept, root travel scaled ×2, resampling cap, merge/skip report, Animator `clip_source` end to end); `victus check` warns when no bone of `clip_source` matches and checks controller clips against the merged set; export fails on a missing `clip_source` model.
- Consequences: no humanoid profile or automatic T/A-pose matching (the rest poses should be similar), no IK pass for foot or hand contact (use IKConstraint), no per-bone offsets or translation retargeting below the root, no editor bone-map UI (the `bone_map` option is C++ only for now). Baked at first use, so the first frame that plays a large source set pays the cost.

### ADR-0076: glTF morph targets, CPU-morphed per entity, weights as pose nodes

- Status: Accepted (2026-11-18)
- Context: facial expressions, lip sync and corrective shapes need morph targets (blend shapes); the benchmark lists "no morph targets" and the importer dropped them with a warning. glTF 2.0 defines targets as per-primitive attribute deltas, default weights in `mesh.weights` that `node.weights` overrides, names by the `mesh.extras.targetNames` convention, and `weights` animation channels (https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html). Unity exposes them as blend shapes on SkinnedMeshRenderer with `SetBlendShapeWeight(index, value)` (https://docs.unity3d.com/6/Documentation/ScriptReference/SkinnedMeshRenderer.SetBlendShapeWeight.html); Godot as blend shapes on MeshInstance3D, set by index with lookup by name (https://docs.godotengine.org/en/4.1/classes/class_meshinstance3d.html). Alternatives for evaluation: (a) GPU morphing from target buffers in the vertex shader or a compute pre-pass — no CPU cost, but needs storage buffers or a compute stage in every backend, new pipeline variants and per-draw weight uniforms; (b) CPU morphing of sparse deltas into a per-entity vertex buffer that the existing (skinned or static) pipelines draw unchanged. Alternatives for animation: (c) a separate weight track evaluator beside the pose; (d) weights as pseudo nodes of the pose.
- Decision: (b) and (d). Targets are stored sparsely (only moved vertices) with position and optional normal deltas; `apply_morphs` sums weighted deltas and renormalizes normals (tangents re-orthogonalized). The GPU cache keeps one morphed vertex copy per drawing entity sharing the base mesh's index, LOD and skin buffers, re-uploaded with a discard upload only when the weights change, released when weights return to zero, when unused for a few frames, and on model eviction; all-zero weights draw the base mesh. `expand_morph_weights` turns `weights` channels into translation channels of one weight node per target (`<node>/<target>`, child of the mesh node, rest = node or mesh default weight), so cross-fades, blend spaces, override/additive layers and node masks blend morph weights with no extra code; the Animator writes animated weight nodes into a runtime-only `MorphWeightsComponent` on the node entity. Weights resolve from the drawing entity, then its parent (multi-primitive nodes), then static `node.weights`, then `mesh.weights`; scripts write the same component.
- Evidence: `victus_animation_tests` morph cases (expansion incl. cubic-spline layout, validation and dropped channels, Animator writes/cross-fades, name/index API), `victus_asset_tests` morph cases (cooked v7 round trip and corruption, glTF export -> import with optimisation and node weights, morph math), `victus_script_tests` morph case, `victus_gpu_tests` morph case on lavapipe.
- Consequences: CPU cost proportional to moved vertices times active targets per changed frame, plus one vertex upload per changed mesh — fine for a few hero faces, not for crowds (GPU morphing is the upgrade path behind the same data). No tangent deltas (tangents are re-orthogonalized instead), no per-vertex motion vectors for the deformation (TAA may smear fast morphs), skinned bounds ignore morph offsets, weights set from scripts are not saved with the scene, and retargeting skips weight nodes.
### ADR-0077: LOD hysteresis keyed by motion id, bounded by the pixel budget

- Status: Accepted (2026-11-18)
- Context: ADR-0049 selection is stateless, so an object resting on a threshold (idle character, swaying camera, slow dolly) switches levels every frame; the camera-responsive LOD audit (finding 3) and A.E.G.I.S. Slice 2 ask for a measured way to stop that. Unity LOD Group cross-fades or switches at fixed screen-relative heights with an optional fade band (https://docs.unity3d.com/Manual/class-LODGroup.html); Unreal static mesh LODs switch on screen size and dither between levels (https://dev.epicgames.com/documentation/en-us/unreal-engine/static-mesh-automatic-lod-generation-in-unreal-engine); Godot 4 uses a `lod_threshold` in pixels with no transition (https://docs.godotengine.org/en/stable/tutorials/3d/mesh_lod.html). Alternatives: (a) dithered cross-fade: hides pops but draws two levels during the fade and needs a dither path in every opaque, alpha-tested and shadow pipeline; (b) a symmetric hysteresis band around the threshold: cheap, but lets the drawn level exceed the pixel budget by the band; (c) a one-sided band: keep the previous level while it lies between the stateless pick and the pick for a budget shrunk by a fraction.
- Decision: (c). `RenderSettings::lod_hysteresis` (default 0.25, 0..0.9, 0 = stateless). For a draw submitted with a motion id, the renderer keeps last frame's level clamped to [pick(budget × (1 − h)), pick(budget)]: refining happens as soon as the stateless rule asks for it, coarsening only once the error is h below the budget, so the projected error never exceeds `lod_error_pixels`. History is keyed by (motion id, mesh), kept per renderer for the last output size, dropped by `reset_history()`, not recorded by frames with LODs off or forced, and not used for draws without a motion id (instanced foliage). Main views of a different size (a scope, a thumbnail) therefore stay stateless and independent. `SceneStats::lod_held` counts draws kept finer than the stateless pick. Shadow levels follow (lod + `shadow_lod_bias`).
- Evidence: `victus_gpu_tests` "gpu lods: hysteresis keeps a level at a threshold without exceeding the budget": a sphere breathing ±1% around its LOD 0/1 threshold switches 15 times in 16 frames stateless and at most once with hysteresis, never coarser than the stateless pick; receding 5% past the threshold holds LOD 0 (`lod_held` 1), 2x coarsens, approaching refines at once; `reset_history()`, a different output size and untracked draws fall back to the stateless rule. The existing FOV, render-scale, rapid-zoom, secondary-view and terrain seam cases are unchanged.
- Consequences: pops are rarer, not hidden: there is still no cross-fade or geomorph (alternative (a) stays open for A.E.G.I.S.). Two same-size views alternating on one renderer share history (still within budget); call `reset_history()` between them or use separate renderers. Draws without a motion id (instanced foliage, editor previews) stay stateless.

### ADR-0078: native plugin SDK as a versioned C ABI with JSON manifests

- Status: Accepted (2026-11-18)
- Context: the competitor benchmark lists "no plugin SDK" as the extensibility gap; ARCHITECTURE.md asks for versioned plugin APIs, module lifetime, ABI compatibility and failure isolation before promising binary compatibility. Godot's GDExtension describes each extension with a `.gdextension` file naming the `entry_symbol`, `compatibility_minimum`/`compatibility_maximum` and one library per platform/feature tag (https://docs.godotengine.org/en/stable/engine_details/engine_api/gdextension/gdextension_file.html); the C example shows the engine passing a `get_proc_address` function at initialization through which the extension requests API functions by name (https://docs.godotengine.org/en/stable/engine_details/engine_api/gdextension/gdextension_c_example.html). Unreal describes plugins with a JSON `.uplugin` descriptor listing modules and their loading phase (https://dev.epicgames.com/documentation/en-us/unreal-engine/plugins-in-unreal-engine). Alternatives: (a) a C++ class interface exported from the plugin — natural for C++, but ties plugins to one compiler, standard library and engine header set; (b) a C ABI with versioned, append-only interface structs looked up by name; (c) only scripting-level extension (Luau modules, bridges), which exists already but cannot run native code.
- Decision: (b). `victus_plugin.h` is a self-contained C header (no engine code to link). A plugin library exports `victus_plugin_entry(host, out)`; the host passes `get_interface(name)`, and each interface name (`victus.log.1`, `victus.systems.1`, `victus.scene.1`, `victus.functions.1`) identifies a frozen struct beginning with `struct_size`; changes ship as a new name. `VICTUS_PLUGIN_API_MAJOR.MINOR` versions the set: same major and plugin minor <= host minor, checked both from the manifest (before loading) and from the descriptor the library returns (after loading). A JSON `<name>.vplugin` manifest in `plugins/<name>/` gives name, semver version, required API, entry symbol, one library per platform (sandboxed relative paths), dependencies with minimum versions, targets (player/editor) and enabled. `plugin::PluginManager` discovers manifests, resolves dependencies topologically (cycles, missing or old dependencies, duplicates and incompatible APIs rejected, transitively), loads libraries with `dlopen(RTLD_LOCAL)`/`LoadLibraryW`, calls `init` in order, isolates each failure (its registrations dropped, dependents skipped), adds registered systems to the `Simulation` as `plugin.<plugin>.<name>`, and shuts down in reverse order, disabling the systems before unloading code. Plugin functions exchange JSON text and are reachable from Luau through `plugins.call`/`plugins.has`, wired by the player and CLI through `HostOptions::plugin_call` so `engine/script` does not depend on `engine/plugin`. `victus plugins` lists, loads and scaffolds plugins (embedding the SDK header in the scaffold); `victus check` validates them; `victus export` ships the host-platform libraries as loose files next to `game.vpak`.
- Evidence: `victus_plugin_tests` (6 cases, 102 assertions; four test libraries built from one C source: lifecycle with two copies of the same library, systems moving entities, functions incl. plugin-to-plugin calls, refused late registration, reverse-order shutdown with inert systems afterwards, failures for init error, newer built-against API, missing entry, manifest API, missing library, editor-only and disabled plugins, broken manifest), `victus_script_tests` `plugins.call` case, `victus_cli_plugins` (scaffold, real CMake build of the template, list/check/load, Luau call in `victus simulate`, missing-dependency error, export layout and `export.json`).
- Consequences: plugins are trusted native code without a sandbox, so they suit studios and tool authors, not untrusted mods (Luau remains the safe extension path). API 1.0 covers logging, systems, transforms/entities and functions; components, rendering, assets and physics need new interfaces. No hot reload, no editor loading or plugin UI yet, export copies host-platform libraries only and does not sign them, Android packaging is untested.

### ADR-0079: convex-hull and triangle-mesh colliders from model, primitive or procedural geometry

- Status: Accepted (2026-11-18)
- Context: `Collider` only had box/sphere/capsule/cylinder, so imported levels, rocks and props needed hand-placed primitives. Jolt provides `ConvexHullShape` (hull of a point set, at most 256 hull points) and `MeshShape` (triangles); its architecture notes say mesh shapes are "mostly used for static geometry", "cannot calculate their mass and inertia" and do not collide with other mesh or height-field shapes, and that `ScaledShape` scales any shape (https://jrouwe.github.io/JoltPhysics/index.html). Unity uses the same split: concave mesh colliders are static or kinematic only and collide only with convex colliders; "Is Convex" builds a hull for dynamic bodies (https://docs.unity3d.com/Manual/mesh-colliders-introduction.html). Alternatives for the geometry source: (a) a separate collision-mesh asset kind with its own importer; (b) reuse what the entity already renders (cooked model mesh, MeshRenderer primitive, `ProceduralMesh`), with an optional override naming a model mesh; (c) automatic convex decomposition (V-HACD/CoACD) at import.
- Decision: (b). `Collider.shape` gains `convex` and `mesh`, plus `mesh_asset`/`mesh_index` (nil = use the entity's geometry: `ProceduralMeshComponent`, else the MeshRenderer model mesh, else its primitive). Physics stays below assets in the layer map, so geometry arrives through a `CollisionMeshProvider` callback (like height fields and tilesets); `assets::collision_mesh_provider(db)` reads cooked models, primitives are built once and shared. `PhysicsWorld` owns a `CollisionMeshCache` (one load per model+mesh index or primitive; procedural meshes by identity) and builds each Jolt shape once per mesh, shared by every collider using it; per-entity scale (signed, so mirrored copies stay mirrored) and offset wrap it in `ScaledShape`/`RotatedTranslatedShape`. A dynamic body with a `mesh` collider simulates the hull (warned once; `victus check` warns too). Missing geometry creates no body, logs once per entity and is an error in `victus check`. Hot reload calls `PhysicsWorld::invalidate_mesh(model)` and bodies rebuild. Navigation rasterizes the source triangles of static convex and mesh colliders when a physics world is bound to the scene (edit-mode builds without one skip them). The editor overlay draws up to 4 096 triangle edges per collider through its own cache.
- Evidence: `victus_physics_tests` mesh-collider cases (validation, a gapped mesh floor holds a box while a box over the gap falls through and rays miss there, the hull of the same floor spans the gap, dynamic convex/mesh-fallback bodies rest at 0.5 m, provider called once per source with one shared hull for three pillars, non-uniform scale + offset, mirrored meshes, no-geometry/late geometry/invalidation/removal, procedural mesh replacement, reflection round trip and overlay lines); navigation case over a concave mesh floor; asset provider case on a cooked glTF; `victus check` case (no geometry, missing model, dynamic mesh warning).
- Consequences: concave dynamic objects need several convex colliders on child entities until convex decomposition (alternative (c)) exists; hulls above 256 points are simplified by Jolt; mesh colliders build synchronously on first use (large meshes stall that frame; no background cooking of Jolt shapes yet); kinematic mesh bodies do not collide with static meshes or height fields (Jolt rule). 2D polygon/chain colliders are a separate slice.

### ADR-0080: 2D polygon and chain colliders, with VICTUS-normalized chain sides

- Status: Accepted (2026-11-18)
- Context: `Collider2D` had box/circle/capsule only, so slopes, irregular platforms and level outlines needed many boxes (with ghost collisions at their seams). Box2D 3.2 polygons are convex with at most `B2_MAX_POLYGON_VERTICES` = 8 points built through `b2ComputeHull`; chains (`b2CreateChain`) are designed "to eliminate ghost collisions", "are one-sided", "have no mass and should be used on static bodies" and collide on the right of the segment direction, and "should not self intersect (this is not validated)" (box2d/types.h, `b2ChainDef`; https://box2d.org/documentation/md_collision.html). Godot's `CollisionPolygon2D` accepts concave outlines and decomposes them into convex pieces (https://docs.godotengine.org/en/stable/classes/class_collisionpolygon2d.html). Decomposition alternatives: (a) Bayazit's or Keil's near-optimal decompositions, (b) ear clipping plus Hertel-Mehlhorn merging (at most 4x the optimal piece count, simple and robust), (c) convex hull only (loses concavity).
- Decision: `Collider2D.shape` gains `polygon` and `chain`, with `points` (a new reflected `Vec2List` field kind, JSON `[[x, y], ...]`, at most 4 096 entries), `loop` and `inside`. Polygons accept any simple outline in either winding up to 256 points; `physics::decompose_polygon` cleans duplicate/collinear points, rejects crossings, ear-clips and merges with Hertel-Mehlhorn into pieces of at most 8 points, each a Box2D shape on one body (RigidBody2D mass is spread over them). Chains are normalized so authors never deal with Box2D's right-hand rule: open chains are solid on the left of their direction (ground drawn left to right is solid from above; mirroring keeps the local side), loops are solid outside, or inside with `inside`; ghost points continue the end segments; points closer than 7.5 mm are merged. Dynamic or trigger chains are filled as polygons (warned once). Invalid outlines create no body, are logged once and are not rebuilt until the collider changes; `victus check` reports them. The collider overlay draws outlines plus ticks on each chain segment's solid side; the inspector edits point lists.
- Evidence: `victus_physics_tests` (63 cases; 7 in `polygon_chain_2d_tests.cpp`: decomposition area/convexity/piece-size checks incl. a 42-point comb, errors; a box falls into a concave cup; dynamic triangle rests with its mass; open chains one-sided in both directions and mirrored; loops outside/inside in both windings; dynamic and trigger fallbacks; invalid outlines and recovery; reflection limits; overlay lines), `victus check` case.
- Consequences: no polygon rounding (box only); polygons over 256 points must be split by the author; Hertel-Mehlhorn is not minimal; tilemap colliders still use boxes (merging tile edges into chains is a follow-up); no in-viewport point handles yet (inspector rows only).

### ADR-0081: Tilemap solids collide through traced edge outlines

- Status: Accepted (2026-11-18)
- Context: Tilemaps built one Box2D box per greedily merged rectangle. Bodies sliding over the seams between separate convex shapes can catch on internal corners ("ghost collisions"); Box2D's one-sided chain shapes avoid this by giving each segment its neighbouring ghost vertices (https://box2d.org/posts/2020/06/ghost-collisions/). Unity's `CompositeCollider2D` offers the same choice as Geometry Type Outlines vs Polygons (https://docs.unity3d.com/Manual/class-CompositeCollider2D.html). Options: (a) keep boxes, (b) trace each solid region's boundary into closed loops, (c) marching squares with smoothing (not grid-exact).
- Decision: `Tilemap.edge_collision` (default on) makes `TilemapSystem` emit `tilemap::collision_outlines`: directed boundary edges of solid cells with the solid on the left, walked into closed rings preferring left turns (regions touching only at a corner stay separate), split at any repeated vertex into simple loops, collinear points removed. `physics::StaticShapes2DComponent` gained `loops`; Box2D builds each as a chain loop, whose collision side (right of travel) faces away from the solid, so outer outlines push outward and holes push into the room. One-way tiles stay boxes (they need per-shape pre-solve and only their top matters). `edge_collision = false` restores filled boxes. Box2D's geometric mover treats chain segments as two-sided segments, so 2D characters behave as before.
- Evidence: `victus_tilemap_tests` (9 cases): outlines for a block, L shape, ring (outer counter-clockwise, hole clockwise, areas add up), diagonal cells, a hole pinched to the outside (all loops simple), far coordinates; a crate resting inside a hollow room and on its roof, rays from inside the room hitting walls, a crate sliding 81 tiles without upward velocity, switching back to boxes; the existing character/one-way/dig test; `victus_sample_dungeon_crawler` and `victus_sample_platformer` pass.
- Consequences: chains have no interior, so bodies created inside solid tiles are not pushed out (switch to boxes when that matters); very small cells (< 7.5 mm after scale) merge points and may drop loops; the whole map is retraced on any edit.

### ADR-0082: Durable, verified writes and generation history for project data

- Status: Accepted (2026-11-18)
- Context: `fs::write_atomic` wrote a temporary with `std::ofstream` and renamed it. Rename alone is atomic but not durable: without flushing the file before the rename and the directory after it, a power loss can leave an empty or stale file (LWN, "Ensuring data reaches disk": fsync the temp file, rename, fsync the containing directory; https://lwn.net/Articles/457667/). Errors from a full disk surfaced only as a generic stream failure, nothing checked that the bytes on disk matched, and scenes, prefabs and `victus.project` kept no previous copy (save games had a validated `.bak`). Roadmap 6l asks for transactional writes that keep a verified prior generation and survive interruption, disk-full and permission failures.
- Decision: `write_atomic` writes the temporary with native calls (POSIX `write` + `fsync`, `F_FULLFSYNC` on Apple; Windows `WriteFile` + `FlushFileBuffers`), reports the OS reason, reads the temporary back and compares it, renames, then flushes the directory. Temporaries are hidden (`.<name>.tmpXXXXXXXX`) so a crash never leaves a file that asset scans import. New `fs::write_safely` adds a transaction on top: validate the new bytes, stage the verified temporary, copy the current file into generation 1 (`.<name>.vbak1`, older ones shift, default 2 kept) only if it validates, otherwise move it to `.<name>.damaged`, then rename. `path` always holds a complete file. `fs::read_with_recovery` returns the newest valid copy and logs which generation it used; a `VersionMismatch` from the validator stops the search so an older generation never silently replaces newer data. `restore_generation` restores through `write_safely`, so a restore can be undone. `json::document_validator(format)` checks parse and `format`. Scenes, prefabs and `victus.project` save and load through it; save games keep their existing `.bak` layout but now get durable verified writes for both files. One-shot fault injection (`fs::testing::inject_write_fault`: disk full, corrupted temporary, crash before the swap) drives the tests. New projects' `.gitignore` ignores history, damaged and temporary files.
- Evidence: `victus_core_tests` `fs:*` (disk full, corrupt temporary caught by read-back, read-only directory, history rotation and dropping, interrupted swap, torn current file recovered from generation 1 and preserved as damaged, missing current file, undoable restore, newer-version stop, all-invalid error naming each copy, history 0, hidden files out of listings); `victus_scene_tests` (torn scene loads from its previous generation); full ctest.
- Consequences: each scene/prefab/project save writes the file twice (current copy into history), acceptable for documents of this size; Windows does not flush directory entries (NTFS journals the rename); cooked assets, materials, tile sets and editor layout still use plain durable `write_atomic` without history; the editor does not yet show history or offer a restore UI (API only); migrations and safe mode (rest of 6l) remain.

## ADR-0083 — Audio voice budget: priorities, virtual voices and fades (accepted 2026-11-18)

**Context.** `AudioEngine` mixed every playing source and cut the oldest one-shot when `max_one_shots` was exceeded, so a scene with many looping emitters (torches, machines) cost mixing time for inaudible sounds and the one-shot cap clicked. Roadmap 6k asks for concurrency, priority, virtualisation and click-free reclaim.

**Decision.** Follow the established virtual-voice model of [FMOD's virtual voice system](https://www.fmod.com/docs/2.04/api/managing-resources-in-the-core-api.html) and [Unity's `AudioSource.priority`](https://docs.unity3d.com/ScriptReference/AudioSource-priority.html), implemented in VICTUS on top of miniaudio (no new dependency):
- `EngineOptions::max_voices` (default 96) real voices shared by entity sources and one-shots. After each `update()` and `play_one_shot()` all live voices are ranked: priority (0..255, higher wins, default 128) strictly first, then audible before inaudible, then audibility (sound volume × bus/Master gain × miniaudio's own distance model evaluated on the CPU), then age.
- Entity sources that lose, or whose audibility is below −60 dB (`kInaudibleGain`), become virtual: faded out and stopped in miniaudio, while the engine records the cursor and engine time. When they win again the cursor is advanced by the elapsed engine frames (× pitch × clip/engine rate), wrapped for loops, and the sound resumes in place with a fade-in; non-looping clips that ended meanwhile stop. `is_playing` stays true while virtual; `is_virtual` reports the state.
- One-shots are short, so losers are stolen (faded out) rather than virtualised. `OneShot::priority` and `OneShot::max_instances` (same-clip polyphony limit, oldest fades out) are new; the `max_one_shots` cap fades too.
- Every voice-manager stop uses a 10 ms (`kVoiceFadeMs`) fade, which removes the clicks of hard cuts. Dying one-shots past a hard limit are released outright so no-device engines without `render()` calls cannot accumulate them.
- Stats gain `real`, `virtual_voices`, `stolen` and `virtualised`; Luau `audio.play` accepts `priority` and `max_instances`.

**Alternatives.** FMOD/Wwise themselves: proprietary licences, rejected for a core engine path. Virtual voices that keep decoding silently: costs CPU for nothing; cursor arithmetic is enough for file-backed clips. Restart-from-start on resume (FMOD's `VIRTUAL_PLAYFROMSTART`): left for later as a per-source option.

**Consequences.** Mixing cost is bounded by `max_voices`. Ranking is O(n log n) per update on the game thread, not in the audio callback. Limits: audibility ignores clip loudness, filters and reverb sends; virtual streamed clips seek on resume (may hitch on slow storage); no per-bus voice limits or virtual-voice cap; fades progress only while audio is mixed.

## ADR-0084 — Particle flipbooks and velocity-stretched billboards (accepted 2026-11-18)

**Context.** ADR-0053 gave the particle renderer per-instance flipbook frames and a height/width ratio, but `ParticleEmitter` never filled them, so authored effects could not use sprite-sheet smoke or flame textures or streaking sparks, and the 2D path ignored both. Common practice: [Unity's Texture Sheet Animation module](https://docs.unity3d.com/6000.3/Documentation/Manual/PartSysTexSheetAnimModule.html) (grid tiles, frame over time or fixed FPS, random start frame) and [stretched billboards](https://docs.unity3d.com/Manual/PartSysRendererModule.html) (Length Scale and Velocity Scale stretch along the velocity).

**Decision.** Emitter fields `flipbook_columns/rows` (1..15, the ADR-0053 grid limit), `flipbook_frames`, `flipbook_fps` (0 = frames span each particle's life once, holding the last frame; > 0 = loop at that rate), `flipbook_random_start`, and `velocity_stretch` (seconds). The simulation writes frame, grid and aspect into the billboard's former reserved floats (layout unchanged, 48 bytes) and exposes world velocities only for stretched emitters. The default rotation aims along the velocity's XY direction, which is exact for 2D and for a camera looking down -Z; `extract_scene` re-aims stretched billboards per camera with the derivative of the perspective projection (screen direction ∝ d.xy·(−p.z) + p.xy·d.z in view space) and shortens them by the fraction of motion across the view. The 2D sprite path maps frames to `Sprite::uv` (`particles::flipbook_uv`) and stretches sprite height. Random start frames draw from the emitter stream only when enabled, so existing emitters keep bit-identical output.

**Alternatives.** A GPU-side stretch with velocity in the instance: needs a larger instance layout and a renderer change for a CPU-simulated system. Frame blending: needs two samples and motion vectors; left out (ADR-0053 consequence). Ribbon trails: a different primitive (connected strips), still open.

**Consequences.** One batch per emitter regardless of frame. Stretched emitters copy their billboards once per 3D view. Limits: no frame blending, no curves for frame-over-life, no ribbons; aim is per camera only in the 3D extraction (editor thumbnails or secondary views use the main camera).

## ADR-0085 — Particle ribbon trails (accepted 2026-11-19)

**Context.** Comets, tracers, sword swipes and magic bolts need a continuous ribbon behind each particle; ADR-0084 streaks only stretch a single quad along the current velocity, so curved paths and lingering trails were impossible. Common practice is [Unity's Trails module](https://docs.unity3d.com/Manual/PartSysTrailsModule.html) in Particle mode: a trail vertex is added once the particle has moved a minimum vertex distance, vertices expire after a trail lifetime, width and colour vary over the trail, and trails can die with their particles.

**Decision.** Emitter fields `trail_lifetime` (seconds; 0 = off), `trail_min_distance`, `trail_max_points` (2..64 per particle; the oldest point is dropped when full), `trail_width` (× particle size at the head), `trail_width_end` and `trail_alpha_end` (fractions at the tail) and `trail_billboards` (also draw the heads). Each emitter keeps a flat block of `trail_max_points` points per particle, moved with the particle on swap-removal and restarted when the cap changes; history is recorded in simulation space, so local-space trails follow their entity. Every update emits `RibbonPoint`s (position, width, colour, v) tail to head plus the live head position, one strip per particle, and the emitter bounds include them. `SceneRenderer::submit_ribbons(points, strips, material, bounds)` turns each strip into a triangle list with two edge vertices per point in the 48-byte particle layout (signed half width, tangent from central differences, v along the trail); a new `ribbon.vert` pushes each edge along cross(tangent, to-eye), falling back to the camera right axis when the trail points at the eye, and reuses `particle.frag`, so ribbons get the soft depth fade, occlusion, additive/alpha blending and back-to-front batch ordering of particles. Without a texture the soft disc's middle row is sampled (soft edges across the trail; width and alpha carry the fade along it). The 2D path draws one sprite per segment, end to end (overlap would double up under additive blending).

**Alternatives.** Stretched billboards per segment in the existing instanced pipeline: no new shader, but visible joints and doubled overlap at every point. Unity's Ribbon mode (one strip connecting all particles by age) and texture tile modes: useful for lightning and lasers, left for later. GPU-generated strips from a history buffer: needs GPU simulation (ADR-0053's CPU particles remain).

**Consequences.** One extra draw per trailed emitter; six vertices per segment uploaded each frame. `SceneStats::ribbon_vertices` and `ExtractStats::particle_trails` count them. Limits: trails die with their particles; no Ribbon mode, texture tiling, width/colour curves or lit trails; ribbons inside one emitter are not sorted against each other (alpha trails crossing themselves may order wrongly); the 2D path leaves small wedge gaps at sharp bends.

## ADR-0086 — Background Jolt mesh-shape building (accepted 2026-11-19)

**Context.** ADR-0079 built convex hulls and triangle meshes synchronously the first time a step saw a mesh, so a large imported level mesh stalled that frame (Jolt's `MeshShapeSettings::Create` builds a bounding-volume tree and `ConvexHullShapeSettings::Create` runs a hull builder, both proportional to the input). [Jolt's architecture notes](https://jrouwe.github.io/JoltPhysics/index.html) describe `ShapeSettings::Create` as cooking self-contained data (all information is copied into the Shape) and allow body preparation from a background thread; each build here uses its own settings object and only reads the immutable `CollisionMesh`, so it shares no state with the stepping thread except Jolt's thread-safe allocator and atomic reference counts.

**Decision.** `PhysicsSettings::async_mesh_triangles` (default 4096). With a job system, a mesh above the threshold submits a `Background`-priority job that builds the shape from the immutable `CollisionMesh` into a shared build record; the step returns without a body, and a later step that finds the build finished caches the shape (shared by every body using the mesh, as before) and creates the bodies. Failed builds are cached as failed, exactly like synchronous ones. `PhysicsStats::mesh_shapes_pending` counts builds in flight. The world keeps every submitted build until it has finished and waits for them on destruction, so Jolt is never released under a running build even when its cache entry was replaced or cleared.

**Alternatives.** Keeping the old body until the new shape is ready: complicates the change-detection path for a rare case (mesh edits replace the body a few frames later). A placeholder box shape while building: wrong collisions are worse than none for level geometry. A dedicated thread: the engine job system already has a background priority.

**Consequences.** Bodies over large meshes appear a few frames late (58 steps in the 7200-triangle test on a 2-vCPU host with workers shared); dynamic bodies dropped onto them meanwhile fall through, so levels should spawn players after `mesh_shapes_pending` reaches zero. Without a job system or with the threshold at 0 behaviour is unchanged.

## ADR-0087 — V.A.U.L.T. stage 1: asynchronous texture/model loading with a per-frame upload budget (accepted 2026-11-19)

**Context.** `GpuAssetCache::texture()`/`model()` read the cooked file, decoded it (and, in a project, re-imported a stale source) and uploaded it on the render thread the first time `extract_scene` met an asset, so every newly visible asset stalled its frame; a failed load was retried (re-read from disk) every frame. The established engines split the work the same way: [Unreal's `FStreamableManager::RequestAsyncLoad`](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Engine/Engine/FStreamableManager/RequestAsyncLoad) returns a handle with a priority and calls back once loaded, [Unity Addressables](https://docs.unity3d.com/Packages/com.unity.addressables@2.0/manual/AddressableAssetsAsyncOperationHandle.html) hand out reference-counted operation handles whose early release discards the result when it completes, and [Godot's `ResourceLoader.load_threaded_request`](https://docs.godotengine.org/en/stable/classes/class_resourceloader.html) loads per path on threads with a status the game polls on later frames.

**Decision.**
- `assets::AsyncLoader` (CPU stage, no GPU): one slot per (UUID, type) shared by every caller; requests are dispatched in priority then request order with at most `max_in_flight` decodes on `Background` jobs; `take(byte_budget)` hands decoded payloads out by priority under a byte budget (always at least one, so a large asset never starves); failures keep their `Error` until `forget()`; `forget()` of a running load discards its result when the worker finishes (the job owns its record). Without a job system the same code path loads inside `request()`.
- `GpuAssetCache::set_async_loading(jobs, {upload_budget_bytes = 8 MiB, max_in_flight = 4})`: `texture()`/`model()` return the new `ErrorCode::Pending` while loading; `pump()` (called by `extract_scene`/`extract_sprites`) uploads within the budget and rebuilds cached materials after a texture arrives. Extraction skips meshes, sprites, decals and particle emitters whose asset is pending (counted in `ExtractStats::loading_assets`, not `missing_assets`) instead of drawing them untextured; terrain layers and `.vmat` texture slots render without the texture until it arrives. `evict()`/`clear()` forget slots, so hot reload re-requests. `finish_loads()` (loading screens, tests) and `wait_loads()` (before `AssetDatabase::refresh()`; `AssetHotReloader::set_before_refresh` calls it) bound the asynchronous window.
- `JobSystem::wait` on a thread outside the pool no longer runs `Background` jobs, so the game thread waiting on physics or animation work never picks up a decode (or an ADR-0086 mesh build) and stalls for its duration; workers still run them.
- The player enables it for interactive runs (`--sync-assets` opts out); fixed-frame, recorded and replayed runs stay synchronous so screenshots, perf budgets and captures remain deterministic. The editor stays synchronous for now (many panels call `refresh()` directly).

**Alternatives.** Handing out placeholder textures while loading: a checker or white surface reads as a bug in shipped games, and skipping is what the other engines' handle model leads to. Decoding on a dedicated I/O thread: the job system already has a starvation-safe background queue. Uploading on workers: the RHI is single-threaded by contract.

**Consequences.** Newly referenced assets appear a frame or more late in interactive runs; scenes that must be complete on their first frame call `finish_loads()`. Not yet: CPU/GPU residency budgets and eviction, prefetch by distance, texture-mip streaming, dependency closure, async environment-map bakes and editor support; those are the next V.A.U.L.T. stages. The database must not be refreshed while decodes run (`wait_loads()`).

## ADR-0088 — V.A.U.L.T. stage 2: GPU residency budget with idle-LRU eviction (accepted 2026-11-19)
- Context: stage 1 streams assets in but never releases them; long sessions over large worlds grow GPU memory without bound. Unreal's texture streaming pool, Unity's Addressables reference-counted release and Godot's ResourceLoader cache all bound or release resident data.
- Decision: `GpuAssetCache` records each texture/model's upload bytes and the frame it was last used (direct lookups, and cached materials through the texture references recorded when they were built). With `ResidencySettings::budget_bytes > 0`, `pump()` evicts assets idle at least `min_idle_frames` (hysteresis against thrashing), least recently used first and larger first on ties, until under budget; in-use assets are never evicted, `over_budget` reports the overflow. Eviction is safe with frames in flight because `SDL_ReleaseGPUTexture`/`SDL_ReleaseGPUBuffer` defer the free until the GPU is done.
- Consequences: deterministic (frame-count based), opt-in per project (`rendering.asset_budget_mb`); evicted assets cost a reload (async in the player). Not yet: mip-level dropping, CPU-side budgets, non-cache resources.
- References: https://docs.unity3d.com/Packages/com.unity.addressables@2.0/manual/AddressableAssetsAsyncOperationHandle.html , https://docs.godotengine.org/en/stable/classes/class_resourceloader.html , https://wiki.libsdl.org/SDL3/SDL_ReleaseGPUTexture

## ADR-0089 — V.A.U.L.T. stage 3: texture mip streaming by projected footprint (accepted 2026-11-19)
- Context: stage 2 can only evict whole idle assets; a scene in view over the budget stays over it, and distant textures hold full-resolution levels they never sample. Unreal's texture streamer computes per texture "the wanted number of mip-levels" from "approximately how many pixels the texture occupies on the screen" and, when the pool is short, streams out levels from low-priority textures (https://docs.unrealengine.com/udk/Three/TextureStreaming.html).
- Decision: extraction reports each material/decal texture's largest projected footprint per frame (bounding-sphere diameter in pixels at the nearest point, times UV tiling). The wanted top level is the first whose edge still covers the footprint, clamped so the top stays at least `min_streamed_size`. Raises apply on the next pump (largest footprint first, partially when the budget does not fit the full raise); drops wait `mip_drop_frames` (hysteresis). Over budget with nothing idle, the largest in-use textures lose one top level per pump, and raises stop. A level change re-decodes the cooked texture (through the async loader when present) and uploads the mip-chain suffix to a new texture, swapping the handle; the old one is released with SDL's deferred free, and cached materials are rebuilt.
- Why not partial residency / sparse textures: SDL_GPU exposes no sparse binding or per-mip residency, so a smaller texture plus a swap is the portable option (as Unreal's mip-change reallocation does on most RHIs). Why re-decode instead of keeping CPU copies: CPU copies would double memory, the thing being budgeted.
- Consequences: opt-in (`rendering.texture_streaming`); deterministic (frame-clock based) in synchronous runs. Not yet: model-embedded textures, per-mesh UV density, GPU-side mip copies on downgrade.

## ADR-0090 — World streaming stage 1: grid cells, streaming sources, gated activation (accepted 2026-11-19)
- Context: scenes load whole (`Scene::load` clears the scene); a large environment must fit in memory at once and every asset loads before the first frame. 6h asks for a world model with stable cells, multiple streaming sources with radii, hysteresis and cancellation, V.A.U.L.T.-backed dependency loading and no partially active cells.
- Prior art: Unreal World Partition divides a world into grid cells that load around streaming sources (the player controller by default) within a per-grid loading range, prioritises by distance and caps concurrent cell loads (`wp.Runtime.MaxLoadingLevelStreamingCells`), and can block on slow streaming (https://dev.epicgames.com/documentation/unreal-engine/world-partition-in-unreal-engine). Unity loads scenes additively (`LoadSceneMode.Additive`, https://docs.unity.com/en-us/engine/6000.3/script-reference/unityengine/scenemanagement/scenemanager/loadscene), and Addressables' `activateOnLoad = false` separates loading from activation because the final part of scene activation runs on the main thread (https://docs.unity3d.com/Packages/com.unity.addressables@1.16/manual/LoadSceneAsync.html).
- Decision: new layer-3 module `engine/world`. A world is a persistent scene plus a `.vworld` descriptor (`victus.world` v1: name, `load_radius`, `unload_margin`, cells with a stable uuid, project-relative victus.scene path, AABB and optional radius). `WorldStreamer::update(scene, sources)` wants a cell when any source's distance to its AABB is within radius × source scale, keeps it until beyond radius + margin (hysteresis), starts reads nearest first up to `max_loading` (Background jobs; synchronous without a job system), cancels reads no source wants, and activates at most `activations_per_update` parsed cells per update through the new `Scene::load_additive` (all-or-nothing, parents may be persistent entities, uuid collisions roll back). A parsed cell first requests the asset uuids its components reference through `Dependencies` (the player passes `runtime::world_dependencies(GpuAssetCache&)`, which prefetches textures, models and material textures through V.A.U.L.T.) and activates only when all are settled, or after `max_wait_updates` (counted). Unloading snapshots the cell's root subtrees (`save_subtree`), so moved, changed or destroyed entities persist across unload/reload; `save_state`/`load_state` write that into save games. Sources are `StreamingSource` components, else the camera. `partition_scene` (CLI `victus world`) buckets root subtrees by XZ grid cell and keeps cameras, scripts, characters, UI, terrain, tilemaps, network identities, directional lights and wider-than-a-cell content persistent. Deterministic runs (`--frames`, captures) read synchronously.
- Why not reuse scene transitions or prefabs: transitions replace the scene; prefabs instantiate copies with new uuids, which breaks stable identity and saved state. Why snapshot instead of hibernating entities in the ECS: unloaded cells must free memory; snapshots are the same JSON the editor's undo and save games already use.
- Consequences: the player, export (descriptor and cells packed, every cell checked like a scene) and `victus check` understand worlds. Not yet: cross-cell entity references beyond parents in the persistent scene, data layers, prefetch-by-velocity, server-side interest management and cell ownership, physics/navmesh readiness gates beyond assets, a Studio world overview.

## ADR-0091 — A.R.C. stage 1: articulated ragdolls on Jolt (accepted 2026-11-19)
- Context: 6f needs an articulated-body foundation before any reactive behaviour. VICTUS exposed rigid bodies, five joint types and character controllers, but no ragdoll; the pinned Jolt 5.7.0 ships `RagdollSettings`/`Ragdoll` (skeleton, swing-twist parts, `DriveToPoseUsingKinematics`, `DriveToPoseUsingMotors`, `DisableParentChildCollisions`) and the PoweredRigTest sample drives a ragdoll toward an animation pose with motors.
- Decision: a `Ragdoll` component on the character root (mode Off/Kinematic/Powered/Passive, total mass, motor frequency/damping/torque, blend, pin_root, gravity_compensation, friction, damping, layer/mask) plus one `RagdollBone` component per simulated bone (capsule/box/sphere, radius, length, mass, swing/swing_plane/twist limits, strength). A component per bone because reflection has no vector-of-struct fields, and because bones stay ordinary entities editable in the inspector and saved in scenes. `make_humanoid_ragdoll(scene, root)` recognises 16 humanoid bones across mixamorig/Unreal/plain naming, skips helpers (ik_, twist, finger, toe, end, eye, jaw, pole, target), and applies per-role shapes and limits.
- Backend: the Jolt backend gathers bones depth-first (each bone's anchor is its nearest bone ancestor; plain entities in between are folded into the parent frame), builds one `RagdollSettings` with `SwingTwistConstraint` parts (twist along the bone; `swing` about the bone's local Z, `swing_plane` about the axis perpendicular to both), runs `Stabilize()` and reads back the masses Jolt actually simulates, and gives every part a subgroup of a private `GroupFilterTable`: parent/child and initially-overlapping pairs never collide, and the maintainer's `CharacterController` inner body (subgroup n) ignores its own ragdoll. Raycasts that ignore the root and the character's own sweep ignore its ragdoll bodies too. Body user data is the bone entity, so queries, contacts, impulses and velocities work per bone.
- Pose flow: animation writes bone Transforms in Update; the PostUpdate system captures any Transform that differs from what physics last wrote as the new animated target, then writes the simulated pose back (local to the parent bone, `blend` 0 = animation, 1 = simulation). Kinematic mode follows the target with `DriveToPoseUsingKinematics`; Powered uses `DriveToPoseUsingMotors` with `pin_root` keeping the root bone kinematic; Passive switches motors off. Mode switches keep pose and momentum (no rebuild).
- Motors: Jolt's frequency mode tunes a joint spring against only the two bodies it connects, so an 8 Hz shoulder motor moved the whole arm at ~0.6 Hz and badly underdamped (measured: 1.4 s period, overshoot). VICTUS converts `motor_frequency`/`motor_damping` into stiffness and damping from the rest-pose inertia of the subtree each joint carries (parallel axis about the pivot), so the response holds for the limb as a whole; default 4 Hz (stiffer chains can chatter in the iterative solver). Gravity compensation applies equal and opposite internal joint torques cancelling each joint's carried weight (subtree COM about the pivot), so momentum is unchanged and motors only correct the remaining error; it scales with `gravity_compensation` and is capped by the joint's torque limit.
- Why not PhysX articulations or Featherstone: Jolt is the pinned backend and its maximal-coordinate ragdolls are production-proven; switching solvers is a separate research item (RESEARCH_REGISTER A.R.C.).
- Consequences: Studio shows ragdolls as orange wireframes with collider gizmos; scripts get `entity:set_ragdoll(mode[, blend])`, `entity:ragdoll_state()` and `entity:ragdoll_root()`. Not yet: get-up and root/capsule follow, partial-body masks beyond per-bone strength, reactive behaviours and balance, an editor ragdoll wizard, ragdoll networking, 2D ragdolls.

## ADR-0092 — V.A.U.L.T. stage 4: mip streaming for glTF-embedded textures (accepted 2026-11-19)
- Context: ADR-0089 streamed texture assets only. Imported models carry their textures inside the cooked model, so most real content (glTF characters and props) was uploaded at full resolution whatever its screen size, and the only way to re-read a texture was to decode the whole model, meshes included.
- Decision: each embedded texture streams under a deterministic key derived from (model uuid, texture index) and reuses the ADR-0089 `Streamed` state, wanted-level rule, hysteresis, budget drops and per-pump restream limit. Extraction notes a footprint for the textures of the mesh's own material (when no `.vmat` override replaces it). `deserialize_model_texture` reads the cooked model only up to the wanted texture (textures come first in the format) and `AssetDatabase::load_model_texture` exposes it; re-decodes run on loader jobs when async loading is on, found through a mutex-guarded key registry shared with the workers. Level changes swap the handle in the model's texture slot, patch the model's resolved mesh materials and adjust the model's residency bytes by the levels added or dropped. When a model is evicted, per-mesh bounds and texture use are kept so a mesh seen while it reloads still reports a footprint and the reload uploads only the needed levels.
- Why not split model textures into separate texture assets at import: it would change asset identity, the cooked format and the export/packaging contract for every project; keys over the existing format keep cooked data and saved scenes unchanged.
- Consequences: a re-stream still reads the cooked model file from disk (decoding stops at the texture). Not yet: sprites, terrain layers and particles; partial file reads.

## ADR-0093 — Destruction stage 1: deterministic Voronoi fracture with connection-graph support (accepted 2026-11-19)
- Context: 6j. VICTUS only had breakable joints; nothing could break a prop or a wall. Production engines (Unreal Chaos Destruction, NVIDIA Blast) pre-fracture geometry into Voronoi pieces, hold them in a connection graph, break on damage thresholds and keep "world-supported" (anchored) pieces static until their support is gone.
- Decision: a `Destructible` component on any entity with a mesh or collider. `physics::fracture_convex` clips the convex hull of the entity's visible mesh (exact planes for convex meshes such as the primitives; a 90-direction discrete-orientation polytope for concave input; the collider shape when there is no mesh) into Voronoi cells seeded by a PCG stream from `seed`, using bisector-plane polyhedron clipping and pseudo-angle ordering (no libm trigonometry), so fracture is bit-identical across runs and platforms and volume-conserving; cut faces record the neighbouring cell, giving the connection graph. Breaking is triggered by contacts — `ContactEvent` now carries `speed` and an `impulse` estimate (closing speed times the pair's reduced mass, taken in Jolt's `OnContactAdded`) — or by `PhysicsWorld::damage` / Luau `entity:damage(point, impulse)`, at or above `strength`. The original is hidden and loses its body; each fragment becomes a child entity (ProceduralMesh with flat-shaded faces and darker cut faces, copied MeshRenderer, Convex collider with the original's material and layers, RigidBody, `DestructibleFragment{owner, piece}`). Dynamic originals burst fully, fragments inherit linear and angular velocity and split the mass by volume. Static/kinematic originals free only the pieces within `damage_radius` of the hit (plus the nearest), then run a support pass: static pieces touching the original's base are anchors, and static pieces no longer reachable from an anchor through static neighbours fall. Pieces of one destructible never damage each other. Debris obeys `debris_lifetime` and `max_debris` (oldest retired first). Fragment geometry is not saved: `restore_fragments` (run by each step) regenerates it deterministically from the maintainer after load, so a broken scene saves only components.
- Why not a fracture asset format first: the fracture is a pure function of (source geometry, pieces, seed), so cooked data adds nothing until author-edited fractures, hierarchical clusters or non-convex sources need it; the function is the seam such an asset will cache. Why not runtime boolean cuts at the impact point: unbounded cost and non-deterministic replay. Why not Blast: an extra native dependency for a feature Jolt bodies already cover; reconsider for very large structures.
- Consequences: the source is fractured as its convex hull (concave meshes lose their concavities); fragments use the MeshRenderer's material asset/tint and box-projected UVs, not the model's own textures; the projectile has already been resolved by the solver when the break happens (it bounces off rather than passing through). Not yet: hierarchical clusters, strain accumulation, Studio fracture preview, network replication, LOD/simplified debris collision, world-cell lifetime.

## ADR-0094 — Gameplay framework primitives: tags, events, timers, attributes/effects, abilities, inventory (accepted 2026-11-19)

**Context.** VICTUS had AI blackboards and sequencer events but no shared vocabulary for gameplay state: scripts could not message each other, there were no timers, statuses, stats, cooldowns or inventories, and every game re-implemented them in Luau. Unreal's Gameplay Ability System (attributes, gameplay effects with instant/duration/infinite policies, periodic execution, stacking, granted tags; abilities gated by tags, cost and cooldown) is the established reference.

**Decision.** `engine/gameplay/framework.hpp` adds small, composable ECS primitives instead of one monolithic ability component:
- `Tags` (reflected string, hierarchical dot tags: `Status` matches `Status.Burning`); effects can grant tags while active; `find_tagged` queries in entity order.
- A per-scene `EventBus` resource: `emit_event` runs C++ listeners immediately (re-entrancy depth 16), keeps events for two ticks (`begin_event_tick` in PreUpdate, cap 4096) and scripts receive them as `on_event(name, payload, sender)` next frame — targeted or broadcast in entity-index order.
- `Timers` (one-shot/repeating/pausable), firing an event named after the timer.
- `AttributeSet` definitions (`health = 80 [0..max_health]`, bounds may name attributes) instanced into a saved runtime `Attributes` component; effects with Add/Multiply/Override, instant/timed/infinite durations, periods, Refresh/Stack/Independent stacking; `attribute_changed` and `attribute_depleted` events.
- Abilities as a stateless check: required/blocked tags, all-or-nothing costs, cooldown stored as the effect `cooldown.<name>` granting `Cooldown.<name>` (so it saves and is queryable like any status).
- `Inventory` slots with per-item stacking, capacity, removal from the last slot and transfers; `inventory_changed` events.
FixedUpdate systems `gameplay.timers` and `gameplay.attributes` advance them deterministically. Everything serializes with the scene, so save games and checkpoints keep cooldowns, buffs and items. Luau exposes all of it on entities plus `events.emit` and `scene.tagged`.

**Alternatives.** A full GAS port (prediction keys, ability tasks, execution calculations) was rejected for now: VICTUS has no replication of gameplay state yet and the complexity would dominate. Ability graphs/assets can be layered on these primitives later.

**Consequences.** Hand-written serializers mean Studio's inspector shows the definition components (`Tags`, `AttributeSet`) but not runtime timers/effects/inventory yet. No networking of attributes; no modifier magnitudes computed from other attributes beyond bounds.

## ADR-0095 — Gerstner water volumes with screen-space refraction and Jolt buoyancy (accepted 2026-11-19)

**Context.** VICTUS had terrain, foliage, a physical sky and fog, but no water: no surface to render, nothing for bodies to float in, no way for gameplay to know whether a point is under water. The established real-time approaches are (a) a sum of Gerstner (trochoidal) waves evaluated on a grid in the vertex shader (GPU Gems ch. 1, used by most shipped games for lakes and stylised seas), and (b) Tessendorf's FFT spectrum for open ocean. Buoyancy in engines that use Jolt is done with `Body::GetSubmergedVolume` + `Body::ApplyBuoyancyImpulse` (exact polyhedral submerged volume, Game Programming Gems 6 §2.5).

**Decision.**
- `gameplay::WaterComponent` ("Water", category Environment) describes an axis-aligned water volume: size, shallow/deep colour, clarity (Beer-Lambert metres), wave height/length/direction/steepness/speed, foam, refraction, roughness, grid resolution, physical density (kg/m³), Jolt linear/angular drag, a linear `damping` and a current.
- Waves: four Gerstner waves derived from the primary (wavelength ratios 1/0.618/0.382/0.236, direction offsets 0/23/-31/47°), deep-water dispersion ω = √(g k), amplitude split so Σ Qᵢ kᵢ Aᵢ = steepness (crests never loop). Phases are wrapped in double precision so water stays smooth after days of play time. A `WaterClock` resource is advanced by the FixedUpdate system `gameplay.water`, so physics, scripts and rendering see the same surface.
- CPU queries invert the horizontal Gerstner displacement with a 4-step fixed point (`sample_waves`), giving the height, normal and Jacobian that match the rendered grid to centimetres; `query_water` / `water_volumes` serve gameplay and physics.
- Rendering (`SceneRenderer::add_water`): a vertex-indexed grid (no vertex buffers) displaced by the same sums, waves shorter than four grid cells faded out of the geometry, border vertices pinned. After decals, the HDR target is copied (`water_scene_copy`), then the water pass reads that copy and the depth buffer: screen-space refraction with depth-validated offsets, Beer-Lambert absorption by refracted depth, Schlick Fresnel against the environment cube (or sky gradient), GGX sun glint, crest/shore foam, fog, an underwater flip and soft shoreline alpha. A depth-only pass then writes the surface so blended geometry behind water is occluded. Up to 16 surfaces per frame, frustum-culled, nearest kept.
- Physics: every dynamic Jolt body whose bounds reach into a volume gets `GetSubmergedVolume` against the wave plane at its centre and `ApplyBuoyancyImpulse` with buoyancy = density · volume / mass (Jolt's factor is the density ratio), the current as fluid velocity and the volume's drags. Jolt's drag is quadratic and vanishes for slow motion, so a linear damping (default 1.5/s × submerged fraction, modelling wave-radiation damping) settles bobbing. `water_entered`/`water_exited` gameplay events fire in entity order; `PhysicsWorld::water_contact` reports the submerged fraction.
- Luau: `water.query(pos)`, `water.height(x, z)`, `entity:water_state()`; scripts receive the events through `on_event`.

**Alternatives.** FFT ocean (Tessendorf) gives richer open-sea spectra but needs compute passes and readback for physics; the Gerstner sum is exact on the CPU and cheap, so it is the base layer and an FFT cascade can be added behind the same component later. Planar reflections double the scene cost per water plane; SSR needs a depth/normal G-buffer VICTUS's forward path does not keep. Both were deferred in favour of environment-cube reflections.

**Consequences.** Volumes ignore rotation and have no bottom (bodies below the surface anywhere in the footprint are in the water). Reflections show only the sky/environment, not scene objects; water receives no shadows and writes no TAA motion vectors. Buoyancy samples a single plane per body (long boats see one slope), uses Jolt's bounding-box volume for capsules/cylinders, and ignores 2D bodies and ragdoll bones. The editor preview animates with wall-clock time when the simulation clock is not running.

## ADR-0144 — OpenGL ES 3.0 fallback backend behind the RHI

- Status: Accepted (2026-11-20)
- Context: VICTUS renders only through SDL_GPU, which has Vulkan, Metal and D3D12 backends and deliberately no OpenGL backend ([SDL FAQ](https://wiki.libsdl.org/SDL3/FAQDevelopment)). The Android manifest therefore requires Vulkan 1.1 (`android.hardware.vulkan.version` 0x401000). Google's dashboard (November 2025 data) reports 7.37 % of active handhelds with no Vulkan and 3.86 % with only Vulkan 1.0.3 ([Android distribution dashboard](https://developer.android.com/about/dashboards)). Those figures cover every active device; VICTUS ships arm64-v8a only with minSdk 28, and 64-bit devices launching with Android 10 or later must have Vulkan 1.1 unless they are low-memory devices ([AOSP Implement Vulkan](https://source.android.com/docs/core/graphics/implement-vulkan)). The devices VICTUS still misses are therefore mostly arm64 Android 9 phones without a Vulkan 1.1 driver and low-memory (Android Go class) phones, which are exactly the entry-level phones ADR-0048 targets. No public data splits the 11 % by API level and RAM, so the real reach gain is unknown.
- Competitors: Godot's Compatibility renderer is OpenGL ES 3.0 / OpenGL 3.3 for devices without Vulkan ([Godot rendering architecture](https://docs.godotengine.org/en/stable/engine_details/architecture/internal_rendering_architecture.html)); Unreal falls back from Vulkan to OpenGL ES 3.2 ([Unreal on Android](https://developer.android.com/games/engines/unreal/unreal-on-android)); Unity 6.6 raised its Android OpenGL ES minimum from 3.0 to 3.1 ([Unity 6.6 upgrade guide](https://docs.unity.com/en-us/engine/6000.7/manual/upgrade-guides/upgrade-guide-unity66)). Every major engine keeps a GL ES path; none keeps ES 2.0.
- Options:
  1. Wait for SDL_GPU to gain a GL backend. Rejected: the SDL maintainers have declined one, and the only new backend in review is WebGPU ([SDL PR 16020](https://github.com/libsdl-org/SDL/pull/16020)).
  2. Replace SDL_GPU with bgfx (BSD-2) or Diligent (Apache-2.0), which both have GLES backends. Rejected: it rewrites the RHI, shader pipeline and every backend the engine already ships and tests, to gain one platform tier.
  3. ANGLE. Rejected for this problem: ANGLE implements GLES on top of Vulkan/D3D/Metal, the opposite direction; it does not help a device without Vulkan.
  4. Keep dropping these devices. Possible, and Unity's move to ES 3.1 shows the ES 3.0 population is shrinking, but it leaves the cheapest phones out with no story at all.
  5. Implement the VICTUS RHI (446-line interface: textures, buffers, samplers, shaders, graphics pipelines, render passes, push uniforms, uploads, blits, readback, optional compute) a second time on OpenGL ES 3.0, selected when SDL_GPU cannot create a device. The game-side precedent is GT3-revisited, which implements the SDL_GPU calls it uses on GLES 3.0 ([GT3-revisited rendering notes](https://github.com/matt-pulsipher/GT3-revisited/blob/master/docs/dev/RENDERING.md)).
- Decision: option 5, ES 3.0 API level (the Godot floor, one step below Unity's) with no compute (`DeviceCapabilities::compute` false, which already turns off Hi-Z occlusion culling, GPU particles and volumetric fog with their CPU or off fallbacks). The context comes from SDL's EGL path, so the same backend runs on desktop Mesa and in CI.
  - Shaders: `compile_shaders.py` gains an ESSL 3.00 output per graphics shader through `spirv-cross --es --version 300`, with SDL_GPU's descriptor sets flattened to GL binding points (samplers by stage then slot, push-uniform slots to std140 uniform blocks). Measured today with the shipped glslang and SPIRV-Cross: all 51 graphics shaders cross-compile; 40 are valid ESSL 3.00 as generated; 11 need source changes: storage buffers in vertex or fragment stages (the skinning palette, clustered light lists, fog volume data; GLES 3.0 has none and 3.1 does not guarantee them outside compute) must move to uniform blocks or data textures, and `frexp` (ES 3.1) needs a portable replacement.
  - Formats: RGBA16F/R11G11B10F render targets need `EXT_color_buffer_half_float`/`EXT_color_buffer_float`; without them the backend reports the format unsupported and the renderer uses its RGBA8 path. Depth compare samplers and MSAA renderbuffers are core ES 3.0.
  - Android: the manifest marks Vulkan optional and requires `glEsVersion` 0x30000; the player tries SDL_GPU first and falls back to GLES.
- Phases (each lands separately, CI-tested on Mesa llvmpipe via EGL):
  1. Backend selection (`DeviceDesc::preferred_driver = "gles"`, `VICTUS_GPU_DRIVER=gles`), device/texture/buffer/sampler/shader/pipeline/render pass/draw/upload/readback, with a GPU test that draws and reads back through GLES.
  2. ESSL output for every built-in graphics shader, the 11 shader fixes, and the scene renderer on the Low tier with a golden comparison against Vulkan.
  3. Android fallback and manifest; Medium tier features that fit ES 3.0.
- Phase 1 result (2026-11-20): `engine/rhi/src/rhi_gles.cpp` implements the RHI on ES 3.0 with its own entry-point loader (SDL_GL_GetProcAddress, no GL headers or link dependency) and a hidden 1x1 window for the context. Clip space follows the SDL_GPU backends: shaders arrive with `--fixup-clipspace --flip-vert-y` applied, the backend renders upside down so row 0 is the top row of every target, mirrors the front face, and flips once when presenting. Push uniforms stream through a 4 MB uniform-buffer ring, MSAA uses renderbuffers resolved by blit, base vertex/instance are emulated with attribute offsets, indirect draws replay from a CPU shadow copy, and half/R11G11B10 readback is converted on the CPU. `gpu_gles_tests` (7 cases: capabilities, orientation of clears and draws, sampled-texture row order, depth test, RGBA16F readback, indexed instanced draws with vertex_offset and first_instance, alpha blending) pass on Mesa 26.0.8 llvmpipe (OpenGL ES 3.2 context). Not yet covered: the scene renderer (phase 2), swapchain presentation on a real window, MSAA and cube/3D/array textures, and any mobile GPU.
- Phase 2a result (2026-11-20): `compile_shaders.py` embeds GLSL ES 3.00 next to SPIR-V and MSL (`BuiltinShader::glsl_es`), produced with `spirv-cross --es --version 300` (vertex shaders also `--fixup-clipspace --flip-vert-y`), vertex outputs / fragment inputs renamed `vx_io_<location>` so stages link by name, uniform blocks prefixed per stage, slot comments from `--reflect`, and every output validated with glslangValidator; shaders that fail are embedded empty and listed by the generator. 41 of the 55 graphics shaders have GLSL ES and all 41 compile on Mesa's GLES driver; `fullscreen.vert` + `fxaa.frag` produce byte-identical output on GLES and Vulkan (llvmpipe, 24x24, max difference 0). The 14 without: storage buffers in `depth/mesh/motion/shadow_skinned.vert`, `pbr.frag` (+`#fp16`), `fog_apply.frag`, `particle.frag` (+`#reactive`), `precipitation.frag` (+`#reactive`), and `frexp`/`ldexp` (ES 3.1) in `sky.frag`, `taa.frag`, `taa_upscale.frag`. SPIR-V and MSL bytes are unchanged. `SPIRV_Cross_BaseInstance` is set per draw so `gl_InstanceIndex` keeps Vulkan semantics.
- Phase 2b (2026-11-20): ESSL is generated from a separate compile with `-DVICTUS_ESSL=1` (SPIR-V and MSL are unaffected), so shaders can choose ES 3.00 code; generated ESSL carries a revision line so a converter change regenerates only the ESSL. The compact-HDR quantiser in `pbr/sky/taa/taa_upscale.frag` uses `floatBitsToInt`/`intBitsToFloat` powers of two under `VICTUS_ESSL` (ES 3.00 has no `frexp`/`ldexp`). 44 of 55 graphics shaders now have GLSL ES; `sky.frag` with quantisation on renders bit-identically on GLES and Vulkan (32x32 RGBA16F, 3072/3072 channels) and every value is representable in R11G11B10.
- Phase 2c (2026-11-20): read-only storage buffers become RGBA32UI data textures on GLES (ES 3.0 has no SSBOs). A buffer created with `BufferUsageStorageRead` keeps a texture mirror, 1024 texels (16 KiB) per row, re-uploaded only for the touched rows; `bind_storage_buffer` binds it to the texture unit after the stage's samplers (at most 16 units per stage). Shaders declare `usampler2D vx_storage<N>` under `VICTUS_ESSL` and the generator emits `//! storage N name`; values come back with `texelFetch` + `uintBitsToFloat`. The four skinning vertex shaders read the joint palette this way (48 of 55 graphics shaders now have ESSL); SPIR-V and MSL bytes are unchanged. Test: a skinned quad on GLES moves with a joint in the second data row and moves back after a partial upload.
- Phase 2d (2026-11-20): `pbr.frag` (local lights as four texels each, cluster words one RGBA32UI component each, fog grid), `fog_apply.frag`, `particle.frag` and `precipitation.frag` (+ `#reactive`) read their storage buffers through the same data textures; PBR uses 12 samplers + 3 data textures, 15 of the 16 units. 54 of 55 graphics shaders now have GLSL ES; the exception is `pbr.frag#fp16`, which needs `shaderFloat16` and is never selected on GLES. SPIR-V and MSL bytes unchanged.
- Phase 2e (2026-11-20): the scene renderer runs on GLES. Fixes found by running every GPU test with `VICTUS_GPU_DRIVER=gles`: (1) several devices share a thread, so each backend entry point outside a render pass re-binds its own GL context; (2) GLSL ES merges same-named uniforms across the two stages, so a vertex and a fragment `vx_storage0` shared one texture unit (the joint palette read the light list): samplers now get the `vs_`/`fs_` prefix like uniform blocks (ESSL rev 4). The run-time shader compiler gains `CompileOptions::want_essl` with the same conventions (its slot lines match the offline output for every built-in shader), and `runtime::create_surface_shader` feeds surface shaders, material graphs and terrain to GLES. Result on Mesa llvmpipe: a Low-tier scene (cube, plane, bent skinned column, shadows, FXAA) is pixel-identical to Vulkan (max channel difference 0 over 192x128), and 181 of 195 GPU test cases pass on GLES; the 14 that do not need compute (GPU particles, volumetric fog, Hi-Z occlusion, the compute test) and are off by design. Competitor context: Unity 6.6 raised its Android floor to ES 3.1 and no longer creates ES 3.0 contexts (https://docs.unity.com/zh-cn/engine/6000.6/manual/upgrade-guides/upgrade-guide-unity66); Unreal falls back to ES 3.2 when Vulkan is missing (https://developer.android.com/games/engines/unreal/unreal-on-android). VICTUS keeps ES 3.0.
- Phase 3 result (2026-11-20): `DeviceDesc::gles_fallback` makes `Device::create` try the SDL_GPU backends first and then OpenGL ES 3.0, joining both errors when neither works; `WindowDesc::opengl` creates the window with `SDL_WINDOW_OPENGL`. The player now creates its device before its window, with the fallback on, and asks for an OpenGL window only when the device came back on GLES. The Android manifest declares `glEsVersion` 0x30000 as required and both Vulkan features optional, so stores offer the APK to phones without Vulkan. GPU tests of compute features (compute pipeline, occlusion culling, GPU particles, volumetric fog) skip through `VICTUS_REQUIRE_COMPUTE_OR_SKIP()` on devices without compute, and the High-tier pass count allows the missing occlusion pass. Measured on Mesa 26.0.8 llvmpipe: with `VICTUS_GPU_DRIVER=gles` the whole GPU suite passes (198/198 cases, 24 339 assertions); a new case checks the fallback (unknown SDL_GPU driver name) and three presented frames into an OpenGL window, and that a plain window is refused. The 3D template game through `victus run`, GLES against Vulkan, `victus compare` at 1280x720: Low FLIP mean 0.0031 (PSNR 63.1 dB), Medium 0.0057 (49.8 dB), High 0.0148 (44.7 dB); the worst tile in each is the campfire, whose GPU particle emitter is off without compute. CI (Linux) runs the GPU suite on GLES and the player smoke test on GLES. Not done: no Android device or emulator run, so the "APK installs on a device without Vulkan" half of the acceptance is still open; no GLES timing on real mobile hardware.
- Gates: phase 1 adds `gpu_gles_tests` (skipped without an ES 3.0 context unless `VICTUS_REQUIRE_GPU=1`); later phases compare the reference scenes against the Vulkan goldens with LDR-FLIP and record the numbers here.
- Consequences: a second backend to keep in step with the RHI; every RHI change must now be implemented twice. Compute-only features stay unavailable on GLES. Until phase 3 lands and a real device has run it, KNOWN_LIMITATIONS keeps "no GLES fallback" on Android.

## ADR-0143 — TAA reactive mask for particles, water and rain

- Status: Accepted (2026-11-20)
- Context: particles, water and precipitation are blended after the opaque pass and write no motion vectors. The TAA and temporal upscaling resolves therefore reproject their pixels with the background's motion and blend them with a history that does not contain them in the same place, so they lag, smear and leave short trails; the wider upscale clip box of ADR-0142 made this slightly worse (effects worst tile 0.082 to 0.089). FSR2 and Arm ASR solve this with a reactive mask: blended effects write a per-pixel "trust the current frame" value, and FSR2's guidance is to write it from the material (alpha), clamp it near 0.9 and prefer material-written masks over auto-generation ([FSR2 README](https://github.com/GPUOpen-Effects/FidelityFX-FSR2/blob/master/README.md)). Unreal exposes the same thing per material as Responsive AA ([UMaterial::bEnableResponsiveAA](https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Engine/UMaterial?application_version=5.8)); TSR handles it with separate translucency and thin-geometry passes ([TSR FAQ](https://dev.epicgames.com/documentation/unreal-engine/temporal-super-resolution-frequently-asked-questions-for-unreal-engine?lang=en-US)).
- Change:
  - `compile_shaders.py` builds a `#reactive` variant (`-DVICTUS_REACTIVE=1`) of every shader marked `VICTUS_REACTIVE_VARIANT`: `particle.frag`, `water.frag` and `precipitation.frag`. The variant adds a second colour output to an R8 render-resolution target, blended like the colour: alpha particles and rain write coverage with the "over" blend, additive particles add `alpha * min(4 * luma, 1)` (faint glows stay history-resolved), water writes 0.5 times its shoreline alpha.
  - The renderer allocates the mask (`reactive_mask` in the render graph, two persistent textures ping-ponged with the TAA history) only while TAA is on and at least one particle system, water surface or precipitation emitter is drawn; the first writer clears it. Ribbons use the particle variant.
  - `taa.frag` and `taa_upscale.frag` read the mask at the pixel and last frame's mask at the reprojected position (where the effect was, the history still holds it), and raise the current-frame weight to `max(alpha, reactive * reactive_max)` after the usual clamp.
  - `RenderSettings::reactive_mask` (default on) and `reactive_max` (default 0.5, clamped 0..1), `SceneStats::reactive_mask`, a `reactive_mask` feature in the render path report (active / needs TAA / setting / not needed), `victus run --reactive on|off` and the player's `reactive_mask` override.
- Measurements (lavapipe, Release):
  - GPU test scene: a magenta particle moving 1.7 px per frame over 3-px stripes, error against a history-free reference over the particle's current and previous footprint, summed over 24 frames. Native TAA: 299 360 without the mask, 252 848 with `reactive_max` 0.9 (-16 %), 277 166 with 0.5 (-7 %). Upscale at 0.5: 472 187, 338 160 (-28 %), 395 346 (-16 %).
  - Effects reference scene, 640x360 Ultra, 60 frames, render scale 0.5, mean LDR-FLIP and temporal error against native TAA without the mask:

    | `reactive_max` | Mean FLIP | Temporal error |
    |---|---|---|
    | mask off | 0.0202 | 0.00086 |
    | 0.3 | 0.0191 | 0.00096 |
    | 0.5 (default) | 0.0192 | 0.00108 |
    | 0.6 | 0.0194 | 0.00115 |
    | 0.7 | 0.0195 | 0.00121 |
    | 0.9 | 0.0199 | 0.00134 |
    | 0.5, current mask only | 0.0194 | 0.00102 |

    The effects scene's particles move slowly, so trusting the current frame mostly trades stability for sharpness there; 0.5 keeps most of the FLIP gain at about a quarter more temporal error, while 0.9 is better for fast effects (the test scene). Projects with fast effects can raise it.
- Gates: `victus_gpu_tests` gains four cases in `gpu_reactive_tests.cpp` (settings defaults and clamping; native reduction below 0.92 of no-mask at 0.9; upscaled below 0.8; frames without effects are byte-identical with the mask on and off and the report says "not needed"). The effects golden was re-recorded (old against new: mean FLIP 0.0047, changes only on the water and the particle plume); exterior, interior and photoreal are unchanged.
- Consequences: one R8 target (two persistent textures) while effects are drawn under TAA; frames without effects pay nothing. Alpha-blended meshes do not write the mask yet (no per-material "responsive" flag like Unreal's), and the mask is not generated automatically from opaque/translucent differences as FSR2's optional auto-reactive pass does. Thin-feature locks and depth-clip disocclusion remain to be ported.

## ADR-0142 — Temporal upscaler tuning: wider clip box and reconstruction kernel

- Status: Accepted (2026-11-20)
- Context: after the mip bias (ADR-0141), the half-resolution TAA upscale of the photoreal scene still scored mean FLIP 0.0515 against native, with paving and brick detail softer than native. In the upscaler, the variance clip box comes from a 3x3 neighbourhood of render texels, which covers about 6x6 output pixels at 2x. With the native TAA width (gamma 1.25), that box clips away detail the history had rebuilt from earlier jitter positions. FSR2 and Arm ASR avoid the same loss with locks and a looser, depth-aware rectification ([Arm ASR](https://github.com/arm/accuracy-super-resolution-generic-library)). Before porting those passes, the existing knobs were measured.
- Change, in the upscale path only (native TAA and the goldens are unchanged):
  - The clip gamma goes from 1.25 to 2.0.
  - The reconstruction Gaussian goes from `exp(-2.29 d^2)` to `exp(-1.5 d^2)` (in output pixels).
  - The minimum current-frame weight between jitter hits goes from 0.15 to 0.3 of `taa_blend`.
- Measurements (lavapipe, Ultra, 640x360, 60 frames, scale 0.5, mean LDR-FLIP against native TAA; temporary uniform knobs, since removed):

  | Variant | Photoreal static | Photoreal pan | Exterior | Interior | Effects (worst tile) |
  |---|---|---|---|---|---|
  | ADR-0141 (gamma 1.25, k 2.29, min 0.15) | 0.0515 | 0.0520 | 0.0194 | 0.0148 | 0.0200 (0.082) |
  | gamma 1.5 | 0.0457 | 0.0483 | | | |
  | gamma 2.0 | 0.0410 | 0.0456 | 0.0194 | 0.0134 | 0.0206 (0.099) |
  | gamma 2.5 | 0.0398 | | | | |
  | gamma 2.0, k 1.5, min 0.3 (adopted) | 0.0423 | 0.0438 | 0.0187 | 0.0137 | 0.0198 (0.089) |
  | adopted + RCAS sharpen 0.3 | 0.0404 | | | | |

  Other single knobs at scale 0.5 on static photoreal: k 1.5 gives 0.0507, k 3.5 gives 0.0540, min 0.05 gives 0.0526, min 0.3 gives 0.0505, RCAS 0.5 gives 0.0479 (temporal error +18 %). The pan run is a temporary copy of the photoreal scene with a Luau script that swings the camera 1.2 m sideways while it keeps looking at the scene. The adopted set is best or close to best on every scene. It also has the lowest temporal error of the gamma 2 variants (0.00250 against 0.00354 on static photoreal), so the wider box does not add shimmer. Plain gamma 2.5 scores lower on the static scene but was not adopted, because a wider box keeps more stale history once content moves.
- Gates:
  - `victus_reference_scenes` now renders photoreal at `--render-scale 0.5` with and without TAA. It requires `temporal_upscale` to be active and the upscaled FLIP against the golden to stay below 3/4 of the bilinear FLIP (lavapipe at 320x180: 0.049 against 0.077).
  - The GPU disocclusion and ghosting tests still pass (uncovered pixel 0).
  - The hard-edged cube test moves from 0.76 to 0.97 mean abs diff against native (limit 1.30), because the wider kernel softens a pure black-to-white edge slightly.
- Consequences: the half-resolution upscale now beats the earlier 67 % upscale (0.0461) and comes close to native on textured content. The effects scene's worst tile grew slightly (0.082 to 0.089), because particles and water move without motion vectors. That is what FSR2's reactive mask exists for, and it is the next item. RCAS after TAAU (`RenderSettings::sharpen`) is left to projects: it lowers FLIP but raises shimmer.

## ADR-0141 — Texture mip bias for temporal upscaling; Arm ASR evaluation

- Status: Accepted (2026-11-20)
- Context: ROADMAP Priority 0 asked for Arm ASR (Accuracy Super Resolution) to be evaluated against the built-in TAA upscaler (ADR-0057/0058) for mobile. [Arm ASR](https://github.com/arm/accuracy-super-resolution-generic-library) is MIT licensed, derived from AMD FSR2 2.2.2, and runs its passes mostly as fragment shaders for mobile GPUs. Arm publishes 3.6 ms on a Mali-G715 and 2.2 ms on a Mali-G720 at 2400x1080 Balanced (2x).
- Evaluation of ASR:
  - Quick integration (the library's Vulkan backend) needs a native `VkDevice`, command buffer and `VkImage` handles. SDL_GPU does not expose these, so it is blocked.
  - Tight integration (an `FfxmInterface` written over the VICTUS RHI) is blocked as-is. ASR's GLSL uses separate `texture2D` and `sampler` objects, while SDL_GPU needs combined samplers in set 2 and uniforms in set 3. The accumulate pass writes the UAV `rw_new_locks`, and reconstruct-previous-depth does an `imageAtomic` on `rw_reconstructed_previous_nearest_depth` from the fragment stage. SDL_GPU graphics-stage storage textures are read-only. A port would need compute wrappers for those passes plus binding remapping (spirv-cross or glslang binding shifts).
  - Decision: do not vendor ASR now. Bring its ideas into `taa_upscale.frag` one at a time, each measured with `victus compare`. The first of these is ASR's texture mip bias.
- Change:
  - While temporal upscaling is active, material textures (base colour, emissive, metallic-roughness/ORM, normal) are sampled with LOD bias `log2(render / output) + RenderSettings::upscale_mip_bias`. The value is passed in `lighting.camera_forward.w` and reported as `SceneStats::texture_mip_bias`.
  - Without upscaling (scale 1, TAA off or `temporal_upscale` off) the bias is 0, so the goldens are unchanged.
  - ASR and FSR2 use `log2(render/display) - 1.0` (the ASR README's `mipBias` formula). The extra `upscale_mip_bias` (clamped to -2..0) defaults to 0, based on these measurements.
  - `victus run` gains `--render-scale 0.25..2` and `--taa on|off|auto`, which override the project settings so upscaling can be measured from the command line.
- Measurements (lavapipe, photoreal scene, 640x360, Ultra, 60 frames, mean LDR-FLIP against native scale 1 TAA):

  | Scale | Bias | FLIP | Worst tile | Temporal error |
  |---|---|---|---|---|
  | 0.5 | none (before) | 0.0705 | 0.116 | 0.00251 |
  | 0.5 | log2 ratio | 0.0515 | 0.070 | 0.00307 |
  | 0.5 | log2 - 0.5 | 0.0510 | 0.071 | 0.00326 |
  | 0.5 | log2 - 1 (ASR/FSR2) | 0.0532 | 0.083 | 0.00347 |
  | 0.67 | none (before) | 0.0461 | n/a | n/a |
  | 0.67 | log2 ratio | 0.0333 | 0.058 | 0.00204 |
  | 0.67 | log2 - 0.5 | 0.0321 | 0.058 | 0.00224 |

  The ratio bias cuts the 0.5 upscale error by 27 % (0.0705 to 0.0515) and the 0.67 upscale error by 28 %. The 0.5 upscale is now better than the 0.67 upscale was before (0.0461), and well ahead of bilinear (0.0864). Going further than the ratio gains at most 0.001 to 0.004 FLIP and raises frame-to-frame shimmer by 6 to 13 %, so the default is the plain ratio.
- Consequences: upscaled frames keep scanned-texture detail at no extra cost (the bias is a sampler argument). Low still has TAA off (FXAA, scale 0.75), so it gets no bias. Turning TAAU on for Low on mobile is a separate, measured decision. Next ASR-derived items: a reactive/transparency mask, lock or thin-feature preservation, depth-clip disocclusion and a Lanczos reconstruction filter.

## ADR-0140 — Photoreal reference scene from CC0 scanned materials

- Status: Accepted (2026-11-20)
- Context: the three reference scenes (ADR-0104/0105) use flat-coloured primitives, so the goldens never exercised textured PBR: sRGB colour decoding, tangent-space normal maps, roughness and metalness from textures, mip filtering of high-frequency detail under TAA, or the material occlusion added in ADR-0139. ROADMAP Priority 0 asks for a photoreal reference to judge perceptual equivalence across tiers. Real-time engines judge this with scanned PBR sets; ambientCG publishes photo-scanned materials under CC0 1.0 ("You can include the raw files in your project", [ambientCG license](https://docs.ambientcg.com/license/)), with separate colour, OpenGL normal, roughness, metalness and ambient-occlusion maps.
- Decision: `samples/reference_scenes/tools/fetch_cc0_materials.py` downloads five ambientCG sets (PavingStones138, Bricks090, WoodFloor051, Metal049A, Rock030), resizes them to 512 x 512 and writes colour (sRGB), normal and ORM JPEGs (R = AO, G = roughness, B = metalness; 4:4:4 chroma so the packed channels do not bleed), 1.5 MB in total; the committed files are its output. `generate_reference.py` writes their `.meta` (linear for normal and ORM), five `.vmat` files with `occlusion_strength = 1` and per-surface uv tiling, and `scenes/photoreal.vscene`: a low-sun courtyard (physical sky, light fog) with paving, a brick wall, a wooden deck and crate, two rock boulders, a polished metal sphere and a slowly rotating rock cube. `tests/cli/reference_scenes.cmake` runs it like the other scenes (golden FLIP limits, FP16 against the FP32 golden, low-vs-ultra logged) and requires `sun_shadows`, `ssao`, `taa` and `bloom` to be active.
- Alternatives: Poly Haven textures (also CC0, but larger downloads and fewer packed AO maps); a glTF scene such as Khronos's Sponza (licensed CC-BY, needs attribution, and 50+ MB); full-resolution 1K or 2K maps (more detail than a 320 x 180 golden can show, and several times the repository size).
- Consequences: the goldens now cover textured PBR. Measured on lavapipe at 320 x 180: golden FLIP 0 on the same driver, FP16 FLIP 0.0040 (inside the 0.005 limit), low-vs-ultra FLIP 0.068; rendering the same scene with `occlusion_strength = 0` gives mean FLIP 0.0515 against the golden, so a regression that loses the ORM occlusion fails the test. The scene uses procedural primitives (cube faces map the full texture, so only the camera-facing faces are tiled correctly) and is not a high-end capture: as with the other goldens, a hardware-GPU reference is still to be recorded.

## ADR-0139 — Material occlusion from the ORM red channel

- Status: Accepted (2026-11-20)
- Context: VICTUS materials had no ambient-occlusion input, so the cavity darkening that scanned (ambientCG, Poly Haven) and Substance-authored materials ship as an AO map was lost, and imported glTF `occlusionTexture`s were ignored. SSAO only covers screen-space geometry and is off on Low. glTF 2.0 defines the occlusion texture as the red channel, affecting indirect light only ("Direct lighting is not affected"), with an effective value of `1.0 + strength * (occlusionTexture - 1.0)`, and notes that it can share one texture with the metallic-roughness channels (G, B) ([glTF 2.0 specification](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html)). Unreal's material convention is the same "ORM" packing (R occlusion, G roughness, B metallic) into a linear mask texture ([Epic Developer Community, Cinematic Master Materials](https://dev.epicgames.com/community/learning/tutorials/7d0y/unreal-engine-cinematic-master-materials-a-step-by-step-ue-guide-i-icvr)); Unity HDRP packs AO into the green channel of its Mask Map ([Texture Channel Packer presets](https://thetechnicalartist.com/tools/channel-packer/index.html)).
- Decision: `.vmat` gains `occlusion_strength` (0..1, default 0, written only when non-zero or overridden by an instance; `MaterialField::OcclusionStrength`), and pbr.frag computes `occlusion = 1 + strength * (mr.r - 1)` from the red channel of the metallic-roughness texture it already samples, so there is no new binding or fetch. The value multiplies the existing occlusion term (ambient, environment specular, probe and lightmap ambient), not direct lights. The uniform carries it in the spare `blend.y`. The glTF importer maps `occlusionTexture`: if it is the same image as the metallic-roughness texture, the texture is kept and `strength` is copied; a separate image of the same size is merged into the red channel of the metallic-roughness image (one cooked texture, cached per pair); an occlusion image without a metallic-roughness texture becomes one with G = B = 255 (roughness and metallic factors unchanged); a size mismatch warns and skips occlusion. The cooked model format is version 8 (occlusion strength after alpha cutoff). Studio's Material Editor has an Occlusion slider.
- Alternatives: a fifth texture slot (one more sampler binding in every PBR, surface-shader and FP16 pipeline layout, and one more fetch per pixel); applying AO to direct light too, as some engines allow for stylised looks (not physically motivated and contrary to glTF); resampling mismatched occlusion images to the metallic-roughness size (a CPU resize at import; rare in practice, so it waits for a real asset that needs it).
- Consequences: imported glTF models and scanned materials keep their baked cavity occlusion at no runtime cost; in the GPU test an ORM red of 64 cuts ambient-only output from 166 to 72 (strength 1) and 133 (0.5), while a sunlit plane keeps 216 of 226. Materials without the field render exactly as before (default 0). Occlusion uses the metallic-roughness uv (no `texCoord` 1 support), and existing cooked models re-cook once because of the format version.

## ADR-0138 — Baked probes on every tier, L1 on Low

- Status: Accepted (2026-11-20)
- Context: the Low preset had `irradiance_volumes` off, which also switched off the probes baked with the lightmap (ADR-0133) and their sun occlusion (ADR-0136): on phones, dynamic objects in a baked scene took flat sky ambient and the full sun under a roof. The cost that justified turning it off belongs to hand-placed `IrradianceVolume` components (a runtime cubemap capture per probe, then 18 fetches per lit pixel); the lightmap's probes cost no capture, and lightmapped pixels never sample them, so only dynamic-object pixels pay. Unity's URP lets a project choose the spherical-harmonic bands of its probe data, "Spherical Harmonics L1" or "L2", where "L2 provides more precise results, but uses more system resources" ([URP asset reference](https://docs.unity3d.com/6000.2/Documentation//Manual/urp/universalrp-asset.html)).
- Decision: `RenderSettings::baked_probes` (on in every preset) governs volumes passed with `set_irradiance_volume(..., baked = true)`, which the runtime does for the lightmap's probes; `irradiance_volumes` keeps governing hand-placed volumes. `RenderSettings::probe_sh_bands` (2 = L2, 1 = L1; Low uses 1) sets `gi_min.w = 2`, and pbr.frag then fetches only the four band 0-1 rows (8 fetches instead of 18; row 1 still carries the probe sun visibility). The L2 path's maths is unchanged. Tiers with `irradiance_volumes` off no longer spend the capture budget on hand-placed volumes they never draw. The render path report shows `irradiance_volume` as reduced ("N baked probes, L1 only") on Low.
- Alternatives: per-object SH evaluated on the CPU at the bounds centre, as Unity's legacy probes do (no texture fetch, but a large object gets one value and needs per-instance SH data, 27 floats with L2); per-vertex SH (needs vertex-stage texture bindings in every vertex shader); keeping Low on sky ambient (the probe occlusion would stay unavailable on phones, where the realtime shadow distance is shortest).
- Consequences: Low dynamic objects get baked bounce light and probe sun occlusion for 8 fetches per pixel; in the GPU test the cube's red bounce is 152 with L1 against 144 with L2. L1 loses the directional detail of the L2 band (sharp sky/ground contrast is softer). Hand-placed volumes stay off on Low.

## ADR-0137 — FP16 shading behind a capability check

- Status: Accepted (2026-11-20)
- Context: every VICTUS shader ran in FP32 (audit item A4). On mobile GPUs half precision doubles ALU throughput and cuts register pressure, so it is one of the larger shading wins for the Low and Medium tiers. Godot added explicit FP16 types to its mobile renderer, reporting about 10 % on an Adreno 640 and up to about 25 % on a Mali-G710, with 30 to 50 % less register pressure; it chose explicit `float16_t` over `RelaxedPrecision` because SPIRV-Cross drops the latter, so Metal would never see it ([Godot PR #107119](https://github.com/godotengine/godot/pull/107119)). Unreal 5.8 also ships explicit FP16 shading ([Unreal Engine 5.8 release notes](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-5-8-release-notes)). Filament's mobile path clamps the perceptual roughness to 0.089, so that roughness^4 stays above the smallest normal half-float, and computes 1 - (n.h)^2 as |n x h|^2 in FP32, against 0.045 on desktop ([Filament, roughness remapping and clamping](https://google.github.io/filament/Filament.html)).
- Decision: pbr.frag carries the `VICTUS_FP16_VARIANT` marker, and `tools/shaders/compile_shaders.py` also builds every marked shader as `<name>#fp16` with `-DVICTUS_FP16=1` (its digest covers the defines). Under `VICTUS_FP16`, `GL_EXT_shader_explicit_arithmetic_types_float16` maps `mfloat`/`mvecN` to `float16_t`/`f16vecN`; `brdf()` computes F, D (Filament's GGX form, clamped at 60000), G and the diffuse weight in half precision with the 0.089 roughness clamp, then multiplies by the FP32 radiance so that bright lights cannot overflow; `env_brdf` uses the same types. Positions, shadow coordinates, fog, exposure and the light loop stay FP32. The default build is unchanged. The RHI asks SDL_GPU for Vulkan 1.2 `shaderFloat16` through `SDL_GPUVulkanOptions` (the feature struct is declared layout-compatible, so the Vulkan headers are not needed), falls back to a device without it, and sets `DeviceCapabilities::shader_float16` only for Vulkan devices that were created with it (`DeviceDesc::shader_float16`, `VICTUS_NO_FP16=1` turns it off). `SceneRendererOptions::half_precision` selects `pbr.frag#fp16` when the device has the feature; `player::half_precision_by_default` turns it on for phones and the Low and Medium tiers (the same rule as compact HDR); `victus run --fp16 on|off|auto` overrides it; the render path report has a `shading_precision` feature. Surface shaders stay FP32, as Godot keeps user shader code.
- Alternatives: `mediump`/`RelaxedPrecision` (SPIRV-Cross drops it for MSL, and drivers may ignore it); half precision across the whole shader (the light loop, shadow and fog maths need FP32 range and precision); runtime specialisation constants (SPIR-V cannot change types through a constant); one FP16-only shader (desktop GPUs without `shaderFloat16` would lose PBR).
- Consequences: one extra pbr.frag variant in the shader library; on lavapipe the three reference scenes rendered at ultra with FP16 forced on stay inside the FP32 goldens' limits (mean FLIP 0.0028 to 0.0035, worst tile 0.0087 against limits of 0.005 and 0.01), and `tests/cli/reference_scenes.cmake` now gates that. The minimum roughness rises from 0.045 to 0.089 in the FP16 variant, so mirror-like highlights are broader. Metal stays FP32 until the MSL variant is tested on Apple hardware, and Vulkan 1.0/1.1 drivers without the feature run the FP32 shader. The speed-up has not been measured (no phone GPU or Mali offline compiler in this sandbox).

## ADR-0136 — Probe sun occlusion

- Status: Accepted (2026-11-20)
- Context: the distance shadowmask (ADR-0131) keeps static sun shadows on lightmapped scenery past the realtime shadow distance, and baked probes (ADR-0133) give dynamic objects the baked ambient, but a character or prop standing under a roof past the last cascade was still lit by the full sun. On phones (one short cascade) that is most of the visible distance. Unity's Shadowmask mode stores the same occlusion in the light probes: "Unity generates Shadow masks and Light Probe occlusion data for baked shadows", and dynamic objects receive "baked shadows from static GameObjects using Light Probes, beyond the Shadow Distance" ([Unity Manual, Lighting Mode: Shadowmask](https://docs.unity3d.com/2022.3/Documentation/Manual/LightMode-Mixed-Shadowmask.html)); Unity support describes probes as the way static objects shadow dynamic ones without realtime shadows, giving "soft, approximate shadowing" ([Unity support](https://support.unity.com/hc/en-us/articles/207820473-Why-don-t-my-static-objects-cast-shadows-on-dynamic-objects-such-as-characters)).
- Decision: when the bake has a shadowmask light (the first shadow-casting directional light, `settings.shadowmask`; now one `shadowmask_light` helper for texels and probes), each valid probe also traces `shadowmask_samples` rays over the sun's disc (the texel R2 sequence, `disc_visibility` shared with the shadowmask) into `LightmapProbes::sun` (0..1). Invalid probes get it from the same inverse-squared-distance 3 x 3 x 3 dilation as their SH. `LightmapProbes::sample_sun` is the CPU reference. `.vlightmap` version 4 adds flag 8 (only valid with the probe flag 4): one byte per probe after the probe block; versions 1 to 3 still load, and a version 3 header with flag 8, or flag 8 without probes, is rejected. `IrradianceVolume::set_probe_sun` (default 1) puts visibility x validity in the alpha of SH coefficient row 1, which the shader fetched but never read, so the texture size and fetch count are unchanged and hand-placed volumes stay unoccluded. `GpuAssetCache` copies it into the lightmap's probe volume when the file has a shadowmask direction. In pbr.frag `volume_irradiance` also returns `sun_vis = mix(1, c[1].a / valid, valid)`; the volume is now sampled before the sun term, and for unlightmapped pixels that value is the `baked` input of `shadow_factor` (the same distance-shadowmask path lightmapped pixels use, enabled only while the sun matches the baked direction within about 1 degree).
- Alternatives: four occlusion channels for four mixed lights as Unity does (one shadowmask light is all VICTUS bakes today); a separate occlusion texture (one more binding and fetch for the same data); per-object CPU sampling at the bounds centre like Unity's legacy probes (cheaper on the GPU, but one value for a whole object, so a character half under a roof is all or nothing).
- Consequences: dynamic objects past the realtime shadow distance are shadowed by static geometry at no extra shader fetch; shadows are as soft as the probe spacing (2 m by default), so they bleed out from under small casters, and visibility is sampled at the probe centres, so a narrow shadow between probes can be missed. Dynamic casters still need the cascades. File growth: one byte per probe (at most 16 KB). Tiers with `irradiance_volumes` off (Low) do not use the baked probes at all, so they get neither the probe ambient nor this occlusion yet.

## ADR-0135 — Congruent lightmapped copies share one unwrap and batch

- Status: Accepted (2026-11-20)
- Context: every lightmapped renderer got its own world-space xatlas unwrap, so its GPU mesh was re-indexed with its own atlas uv stream. Instancing merges draws only when they use the same mesh, so lightmapping a scene broke the batching it relied on: the Multiplayer Arena went from 8 to 13 main-view batches and from 29 to 53 GPU buffers when its walls and four identical pillars were baked (ADR-0134). Both big engines keep one lightmap uv set per mesh and give each renderer a scale and offset into the atlas: Unity's `Renderer.lightmapScaleOffset` ("multiple Renderers can use different portions of the same lightmap", [Unity scripting API](https://docs.unity.com/en-us/engine/6000.6/script-reference/unityengine/renderer/lightmapscaleoffset)), Unreal's per-component lightmap coordinate scale and bias ([FLightMapInteraction](https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Engine/FLightMapInteraction?application_version=5.3)), with a lightmap UV channel that is "unique to each static mesh" ([Understanding Lightmapping](https://dev.epicgames.com/documentation/en-us/unreal-engine/understanding-lightmapping-in-unreal-engine)).
- Decision: `unwrap_lightmaps` (`LightmapSettings::share_uvs`, on by default) groups receivers whose meshes are identical (fingerprint, vertex and index counts) and whose transforms differ only by a rotation and translation (equal Gram matrix of the linear part within 1e-5, same handedness). Such copies are congruent, so one unwrap has the same texel density on all of them. When any group has two or more members, each group's first member is unwrapped by xatlas on its own and placed once per member, every other receiver is unwrapped together by xatlas into one more block (keeping xatlas's tight joint packing for unique meshes), and the blocks are shelf-packed (several widths tried, smallest square side kept) with a `padding` gap. Without any shared group the single xatlas pass runs exactly as before. Members' uvs then differ by a constant offset; the `.vlightmap` format is unchanged (each entry still stores its own atlas uvs). At load, `GpuAssetCache::lightmapped_mesh` hashes the source mesh (every vertex attribute and index) and reuses an already-uploaded lightmapped mesh when `render::lightmap_uv_offset` finds the new entry is the same unwrap shifted by a constant; the draw passes that shift to `SceneRenderer::submit`, which stores it in the instance data's spare `normal[1].w` / `normal[2].w` (skinned palettes use `normal[0].w`; lightmapped meshes are never skinned), and `mesh_lightmap.vert` adds it to the atlas uv. Only offsets are needed because congruent copies have the same block size; scale stays 1.
- Alternatives: object-space unwraps scaled per instance like Unity's Scale In Lightmap (shares across non-uniform scales too, but texel density then varies per copy and stretched copies get distorted texels); merging static meshes into one buffer per material like Unity's static batching (memory per copy, and LOD and culling granularity lost); per-instance uv streams in a storage buffer indexed by instance id (no vertex-format change, but needs storage-buffer reads in the vertex stage on every backend).
- Consequences: Multiplayer Arena main batches 13 to 9, GPU buffers 53 to 38, draw calls 84 to 73 (Medium, 640x360, frame 120); the GPU test draws three baked cubes in one instanced batch with pixel-identical output (worst channel difference 0). Old bakes and scenes without congruent copies are unaffected; non-uniformly stretched copies of one mesh (the arena's north and west walls) still get their own unwrap. The shelf packing of blocks wastes more atlas area than xatlas's chart packing when many groups exist, which can lower the density a scene gets at a given `max_atlas_size`.

## ADR-0134 — Templates ship with baked lighting

- Status: Accepted (2026-11-20)
- Context: baked lighting (ADR-0122 to ADR-0133) only helps projects whose authors find Static Lighting and Bake Lighting; every new 3D project started unbaked, so the Low tier (no SSAO) showed no contact darkening under steps, pillars or crates, dynamic characters took the open-sky ambient everywhere, and nobody saw the workflow. Unity 6 removed continuous Auto Generate but keeps a "Bake On Scene Load: If Missing Lighting Data" mode that bakes a scene whose lighting data is missing, and gives new scenes a default Lighting Data Asset so they never open unlit ([Lighting window](https://docs.unity.com/en-us/engine/6000.6/manual/lighting-overview/lighting-reference/lighting-window), [Unity 6 upgrade guide](https://docs.unity.com/en-us/engine/6000.7/manual/upgrade-guides/upgrade-guide-unity6)).
- Decision: the 3D templates (3D Scene, No-Code 3D Adventure, Multiplayer Arena) mark their static scenery (ground, islands, steps, walls, pillars, brazier) as Static Lighting, and `victus new` and Studio's New Project bake the startup scene right after creating the project (`player::bake_template_lighting`: 128 samples, 3 bounces, 8 texels/m, light probes; 0.8 to 3.2 s on two cores). `victus new --no-bake` skips it; a failed bake only warns. Bake logic shared by `victus bake-lighting`, `victus new` and Studio lives in `victus/player/bake_lighting.hpp` (`bake_project_lighting`). `--mark-static` now also skips meshes moved by a Rotator, Oscillator, Moving Platform, nav agent or sequence player on the entity or a parent (`is_static_for_lighting`): before, the 3D template's rotating, bobbing Floating Gem was marked and its texels went to waste because the moved mesh's fingerprint never matched.
- Alternatives: committing pre-baked `.vlightmap` files for each template (would have to be regenerated on every template or baker change and embedded in the binary); baking lazily on first run (costs start-up time on the player, worst on phones); baking in a background job in Studio (the bake is under a few seconds, so the synchronous call keeps New Project simple).
- Consequences: new 3D projects open lit by the bake, with contact darkening on every tier and light probes for characters; perf budgets now measure the lightmapped templates (two extra textures and a probe volume). Templates' lightmaps are files in the new project, so changing the scene needs a re-bake (moved objects fall back to realtime ambient, ADR-0125). 2D, simulation and no-code 2D templates are unchanged.

## ADR-0133 — Baked light probes for dynamic objects

- Status: Accepted (2026-11-20)
- Context: after ADR-0122/0130/0131 static scenery receives baked sky light, bounces, contact darkening and sun shadows, but everything that is not lightmapped (characters, pickups, physics props, skinned meshes) still took its ambient from the open sky: a character walking under a roof or into a building stayed as bright as outside, which breaks the image exactly where baked lighting is meant to sell it. Hand-placed `IrradianceVolume`s (ADR-0056) fix that only where an author places one, and they bake on the GPU with per-probe cube captures at run time (the probe budget is spent on the device). Every competitor bakes probes with the lightmaps: Unreal's Volumetric Lightmap is interpolated per pixel for dynamic objects ([Volumetric Lightmaps](https://dev.epicgames.com/documentation/en-us/unreal-engine/volumetric-lightmaps-in-unreal-engine)); Unity's Adaptive Probe Volumes mark probes that see back faces as invalid and keep them out of the lookup ([probe validity](https://docs.unity3d.com/6000.4/Documentation/Manual/urp/probevolumes-light-probe-validity.html), [APV panel](https://docs.unity.com/en-us/engine/6000.6/manual/lighting-overview/lighting/probevolumes/lighting-panel-reference)); Godot's LightmapGI generates probes automatically with `generate_probes_subdiv` ([LightmapGI](https://docs.godotengine.org/en/latest/classes/class_lightmapgi.html)).
- Decision: the lightmap baker (`LightmapSettings::probes`, on by default) also bakes an SH9 probe grid with the same CPU path tracer, sky, bounce count and direct-light mode as the texels (`Tracer::trace_path`, shared with `gather`; the lightmap texels are bit-identical to before). Grid: `probe_bounds`, or the scene's bounds padded by 0.25 m and at least 3 m tall; `probe_spacing` (2 m, half of it vertically so a 3 m room gets four layers rather than one in the floor and one above the furniture) with the IrradianceGrid limits (32 x 16 x 32), spacing growing when the box needs more. Each probe traces `probe_samples` (256) uniformly distributed paths (spherical Fibonacci, rotated per probe) and projects them into SH9 pre-convolved with the cosine lobe and divided by pi (the `SphericalHarmonics9` convention); in fully baked mode the bake lights' direct light is added as SH deltas. Probes where more than 25 % of first hits are back faces are invalid (Unity's validity rule). `probe_dilation` (on) then gives each invalid probe the inverse-squared-distance mean of its valid raw neighbours in the surrounding 3 x 3 x 3 block (Unity APV's probe dilation); probes with no valid neighbour stay invalid. The volume lookup renormalises over valid corners and fades to the sky by the missing weight, so without dilation a character standing next to a probe swallowed by geometry (including other non-lightmapped meshes, which are blockers in the bake) would drift back towards sky lighting: the GPU test sphere measured 0.4 valid weight before dilation. `render::bake_light_probes` bakes probes alone. `.vlightmap` version 3 adds a flagged probe block after the directional atlas (bounds, counts, then per probe one validity byte and 27 half floats; counts, validity and bounds validated; versions 1 and 2 still decode, and a version 2 header with the probe flag is rejected). `GpuAssetCache` loads the block into an `IrradianceVolume` with the lightmap; `extract_scene` binds it for every non-lightmapped surface unless a hand-placed volume contains the camera (that one is more specific), with a normal offset of min(0.25 m, 0.2 x spacing). `ExtractStats::lightmap_probes` reports it. `victus bake-lighting --probe-spacing <m> | --no-probes` and Studio's Bake Lighting report the probe count (the CLI also prints invalid and dilated counts).
- Alternatives: GPU cube-capture probes at bake time (ADR-0056 path; would not match the CPU-traced lightmap's units and costs device time); tetrahedral probe sets like Unity's legacy Light Probe Groups (adaptive, but needs a tetrahedralisation and a per-object CPU lookup); an adaptive brick grid like Unreal's Volumetric Lightmap (denser near geometry; the next step if regular-grid memory or detail becomes the limit); L1 SH (4 coefficients, cheaper, but loses the soft directionality that keeps characters from looking flat).
- Consequences: dynamic objects in baked scenes darken under cover and pick up colour bleeding with no run-time bake and no extra shader cost (the irradiance-volume path existed: 18 bilinear fetches per pixel on volumes, already paid by any scene with a volume). Memory: 32 x 16 x 32 probes is about 0.9 MB on disk and 2.4 MB of RGBA16F on the GPU at most. Limits: a regular grid (no adaptive density near geometry), no virtual offset (Unity moves invalid probes out of geometry; dilation copies neighbours, which can leak light through walls thinner than the spacing), points whose eight surrounding probes stay invalid fall back to the sky, SH9 ringing behind strong single lights in fully baked mode, no baked sun occlusion for dynamic objects beyond the realtime shadow distance (Unity's probe occlusion; follow-up), and the probes are lit by the analytic sky like the lightmap. Not measured on phones.

## ADR-0131 — Baked sun shadowmask (distance shadowmask)

- Status: Accepted (2026-11-20)
- Context: phones render one 1024 cascade over a short shadow distance (Low tier), so static scenery past a few tens of metres loses its sun shadows and looks flat; raising the distance costs shadow-map draws and resolution on exactly the devices that can least afford it. Unity's default mixed-lighting mode on mobile is Distance Shadowmask (baked static shadows past the realtime distance); Unreal's stationary lights bake distance-field shadowmaps for the same reason.
- Decision: the lightmap baker (`LightmapSettings::shadowmask`, on by default) traces the first shadow-casting directional light's visibility per texel over the sun's disc (`sun_angular_radius`, 0.01 rad; `shadowmask_samples` 32, R2 sequence) and stores it in the atlas alpha, dilated with the irradiance; `LightmapBake::shadowmask_direction` records the light. `.vlightmap` version 2 gains a flag and the direction (files without it, including version 1, have no mask). `Environment::lightmap_shadowmask_direction` (set by scene lightmaps automatically) turns it on in pbr.frag through `Lighting.cascade_params.w`: inside the cascades the realtime map still shades every caster, the last cascade fades into the baked value instead of to 1, and beyond it lightmapped pixels take the baked visibility. The renderer only enables it while the sun points within about 1 degree of the baked direction and casts shadows, so a moved sun never shows stale shadows. Cost: one texture channel that was already fetched; no extra pass.
- Alternatives: full shadowmask (static casters skipped in the shadow map, baked shadows everywhere: cheaper still but needs per-caster static flags in the shadow pass; possible follow-up); signed-distance shadowmaps (sharper at low resolution, more complex bake); longer realtime distance on phones (the cost this avoids).
- Consequences: static sun shadows at every distance and on every tier; dynamic objects still need the realtime cascades for their own shadows, and they receive no baked shadow (no probes yet). Coverage alpha (1 / 0.5 / 0) is only kept for bakes without a mask.

## ADR-0130 — Directional lightmaps

- Status: Accepted (2026-11-20)
- Context: ADR-0122 lightmaps store irradiance for the interpolated vertex normal only, so normal maps went flat wherever baked light replaced the ambient: bricks, tiles and terrain lost their relief in exactly the shadowed areas where baked light matters most. Unity's default is directional lightmaps (a second texture with the dominant light direction); Unreal bakes two SH coefficients per texel for the same reason; Godot's LightmapGI offers L1 SH.
- Decision: the baker (`LightmapSettings::directional`, on by default) accumulates the luminance-weighted direction of every first-bounce ray (and of the bake lights in fully-baked mode), filters it with the same edge-aware denoiser weights and dilates it with the irradiance. `LightmapBake::direction` is an RGBA8 atlas in Unity's encoding: RGB = dominant direction * 0.5 + 0.5 (length = directionality), A = the rebalancing term 0.5 * dot(n, d) + 0.5 at the baked normal (>= 0.5; 0 = no data). pbr.frag samples it at binding 11 and scales the baked irradiance by (0.5 * dot(N, d) + 0.5) / A, which is exactly 1 for the baked normal, so flat surfaces are unchanged and normal-mapped ones are re-lit. `.vlightmap` version 2 adds a flags word and the RGBA8 atlas; version 1 files still load (no direction). `GpuContext::create_lightmap_direction_texture`, `Environment::lightmap_direction`, and the scene's lightmap loads it automatically. Cost on device: one extra RGBA8 bilinear fetch per lightmapped pixel and 4 bytes per texel (half the irradiance atlas).
- Alternatives: L1 SH (three RGB coefficient sets, 3-4x the memory and fetches; better for strongly coloured directional light, kept as a later option); per-texel bent normals only (no directionality, cannot reduce to the plain bake); baking with normal maps in the tracer (resolution bound to the lightmap, aliases).
- Consequences: baked scenes keep their normal-map detail on every tier for one texture fetch. A single dominant direction cannot represent light from two opposite sides; such texels have low directionality and fall back towards the non-directional result. Fragment sampler count of pbr.frag goes from 11 to 12 (SDL_GPU allows 16).

## ADR-0127 — Device-class quality selection ("auto" tier)

- Status: Accepted (2026-11-20)
- Context: phones ran at `rendering.mobile_quality` (Medium by default) whatever the GPU, so a Mali-G52 got the same work as an Adreno 750. Unity ships per-platform quality levels that games pick from by device; Unreal uses device profiles matched on the GPU family (`Android_Mali_G7x`, `Android_Adreno6xx`, ...). Without that, "runs on anything" means tuning for the weakest phone everywhere.
- Decision: `victus/render/device_class.hpp`. `classify_device(DeviceProfile{gpu name, mobile, RAM, compute}, fallback)` matches the GPU family in the driver's device name and maps generations to tiers: Mali T-series, G31-G68 and G3xx Low, G71-G78 and G6xx Medium, G7xx/G9xx/Immortalis High; Adreno below 620 Low, 620-649 and 710/720 Medium, 650-699, 730+ and 8xx High; PowerVR Low; Xclipse and Apple High; Intel integrated at most Medium; software rasterizers (llvmpipe, SwiftShader, WARP) Low; anything else keeps the fallback. RAM and compute only lower it: phones under 3 GB Low, under 5 GB at most Medium; desktops under 4 GB at most Medium; no compute shaders at most Medium. `rendering.quality` and `rendering.mobile_quality` accept `"auto"`, which is now the phone default (Medium when the GPU is unknown; desktop projects keep their explicit tier, High when "auto" meets an unknown GPU). `victus run --quality auto` and the player log print the decision ("Mali-G52: entry-level GPU").
- Alternatives: a startup GPU benchmark (accurate, but costs seconds on every launch and is noisy on thermally throttled phones; may be added later as a refinement); a downloaded device database like Android's Performance Tuner or Unreal's device profiles (needs a service and upkeep); RAM-only rules (misses the large GPU spread at equal RAM).
- Consequences: projects that never set `mobile_quality` now start low-end phones at Low and flagships at High instead of Medium everywhere. The table is a heuristic from public GPU generations, not measurements; it has not been checked on real phones yet (ROADMAP hardware proof).
- Amended 2026-11-20: Arm's 5th-generation names ("Mali-G1-Ultra MC12" in the Dimensity 9500, "Mali-G1-Premium", "Mali-G1-Pro"; https://www.arm.com/products/silicon-ip-multimedia) parsed as "G1" and fell to Low; Ultra and Premium now map to High and Pro to Medium. Mesa PanVK reports the flagship parts as "Immortalis-G925 MC12" without "Mali-" (Arm's own driver says "Mali-G720-Immortalis MC12"), which was unrecognised and fell back to the project default; it now maps to High. Both are covered in `victus_render_tests` "device class: phone GPU families map to tiers".

## ADR-0126 — Packed HDR scene colour by default on phones and the Low/Medium tiers

- Status: Accepted (2026-11-20)
- Context: ADR-0050 added `SceneRendererOptions::compact_hdr` (R11G11B10F scene colour, bloom chain and TAA history: 4 bytes per pixel instead of 8) but nothing turned it on, so every phone paid RGBA16F bandwidth (audit finding A5, docs/audits/PHOTOREAL_LOW_END_AUDIT.md). Unreal's mobile renderer and Godot's Mobile renderer both default to packed or 10-bit colour targets on phones for the same reason.
- Decision: the player creates its renderer with `compact_hdr = player::compact_hdr_by_default(tier, mobile)`: on for any phone and for the Low and Medium tiers on every platform, off for High and Ultra on desktop. `PlayerOptions::compact_hdr` and `victus run --hdr compact|full|auto` override it. The choice is fixed for the run because the pipelines are built for the format; devices that cannot render to R11G11B10F fall back to RGBA16F. The render path report gains an `hdr_precision` feature (Active at RGBA16F; Reduced, reason `setting`, at R11G11B10F), and `victus run` prints `hdr: <format>`.
- Rest of the roadmap item: the depth pre-pass already runs only for SSAO, occlusion culling or an explicit `depth_prepass` (Low and Medium have none; covered by `gpu quality: tiers schedule the expected passes`). Folding FXAA into the tonemap pass was rejected: FXAA needs the tonemapped neighbourhood, so a folded pass would tonemap 5-9 HDR taps per pixel (more ALU and more HDR reads than the separate RGBA8 pass it saves).
- Consequences: Low/Medium and phone frames move half the colour bytes through the HDR chain. Mantissas drop to 6/6/5 bits, which stays within about one 8-bit level on average after tonemapping (GPU test below). Studio and the editor viewport keep RGBA16F; High/Ultra desktop output is unchanged.

## ADR-0125 — Scene lightmaps: Static Lighting flag, per-scene bake file, CLI and Studio

- Status: Accepted (2026-11-20)
- Context: ADR-0122 gave the engine a baker and a lightmapped draw path, but no scene could use them. Unity marks renderers "Contribute GI" and stores LightingData per scene; Unreal bakes Lightmass into the level. VICTUS needs the same with no hidden state: a bake must be a plain project file that diffs, exports and fails safe.
- Decision: `MeshRendererComponent::lightmapped` ("Static Lighting" in the inspector, saved only when true) marks receivers. `victus/runtime/scene_lightmap.hpp` gathers them (`prepare_scene_lightmap`, UI thread: primitive, procedural and model LOD0 meshes, Directional/Point/Spot lights, the analytic sky of the Environment) and bakes them (`bake_prepared_lightmap`, any thread). The `.vlightmap` file is written next to the scene (`default_lightmap_path`) and referenced from `EnvironmentComponent::lightmap` (project-relative). Each entry's fingerprint mixes the mesh fingerprint with its world matrix (quantised to 1e-4), so moving, scaling or editing a mesh makes its entry stale and it falls back to realtime lighting instead of drawing wrong light. `GpuAssetCache` loads the file sandboxed to the project (absolute paths and `..` rejected), caches failures, and swaps in the lightmapped mesh at extraction; scattered instances stay unbaked. `victus bake-lighting <project> [--scene] [--samples] [--bounces] [--density] [--max-size] [--threads] [--direct] [--dry-run]` and Studio Assets > Bake Lighting (gather on the UI thread, trace on a worker, one undo step) run the same code. Export packs the referenced file.
- Alternatives: storing the atlas inside the `.vscene` JSON (bloats diffs, slows loads); per-entity lightmap files (many small reads on phones, one atlas texture is better for batching); invalidating by entity UUID only (would keep drawing old light after a move).
- Consequences: a static scene opts in per mesh and pays one texture fetch per lit pixel. Limits: the bake uses the analytic sky (no HDRI or reflection probes in the bake), constant base colour per material (no albedo textures in the bake), metals receive no diffuse bake, skinned and morphing meshes are skipped with a warning, and any transform edit needs a re-bake.

## ADR-0128 — Player frame cap at the target frame rate

- Numbering: committed as ADR-0124 in 590ffef after ADR-0124 (receiver-aware shadow culling, d2f3269) was already on main; renumbered to ADR-0128 (ADR-0126 and ADR-0127 were taken by e1dcc28 and 2589045).

**Decision.** Interactive player runs with a target frame rate (`rendering.target_fps`, or `rendering.mobile_target_fps` on phones) now sleep the rest of each frame period instead of rendering at the display's vsync rate. Dynamic resolution is fed the frame's busy time (work plus present, without the sleep), so the cap does not read as a slow frame. Fixed-frame, record and replay runs are uncapped as before.

**Why.** On a 90 Hz phone such as the Infinix Hot 10S, vsync alone lets the game try to render 90 frames a second. A Mali-G52-class GPU cannot sustain that, so it heats up, throttles and then misses even the target. Holding a steady 60 (or 30) and spending the slack sleeping is what keeps a low-end SoC cool over a long session.

**Consequences.** On a 90 Hz panel a 60 Hz cadence alternates one- and two-vsync intervals. A target of 45 or 90 paces evenly, and so does a platform frame-rate hint, which VICTUS does not set yet. Sleep granularity is about 1 ms on desktop and Android. Verified on desktop (lavapipe, 5 FPS target: 73 frames in 15 s, p50 199 ms); not yet measured on the Hot 10S.

## ADR-0122 — Baked lightmaps v1 (renderer and baker)

- Status: Accepted (2026-11-20)
- Context: the photoreal-on-low-end track (docs/audits/PHOTOREAL_LOW_END_AUDIT.md) needs global illumination that costs one texture fetch on a phone. Unreal's mobile renderer does not run Lumen and relies on precomputed lightmaps ([Lumen technical details](https://dev.epicgames.com/documentation/unreal-engine/lumen-technical-details-in-unreal-engine), [mobile performance guidelines](https://docs.unrealengine.com/5.1/en-US/performance-guidelines-for-mobile-devices-in-unreal-engine/)); Unity ships baked lightmaps in several encodings for the same reason ([lightmap data](https://docs.unity.com/en-us/engine/6000.6/manual/lighting-overview/direct-and-indirect-lighting/lightmap-data/lightmaps-technical-information)). Lightmaps need a second, non-overlapping UV set; xatlas (MIT) generates one ([xatlas](https://github.com/jpcy/xatlas)).
- Decision: `victus/render/lightmap.hpp`. `unwrap_lightmaps` packs every receiving instance into one xatlas atlas (texel density `texels_per_unit`, automatically lowered until the atlas fits `max_atlas_size`, `padding` texels between charts; xatlas built single-threaded). `bake_lightmaps` path-traces each texel on the CPU (binned-SAH BVH over all instances, Möller–Trumbore, cosine-weighted hemisphere with R2 low-discrepancy sequences, `bounces` diffuse bounces, sun/point/spot lights with shadow rays, an analytic sky identical to `pbr.frag`'s `environment(dir, 0)` or a callback) on the job system, and stores irradiance divided by pi so the shader multiplies by albedo directly. By default only indirect light is baked (`include_direct = false`): real-time lights and shadows still draw direct light, so baked and dynamic lighting do not double count. Texels whose hemisphere rays hit more than 25 % back faces are inside geometry and rejected (leak prevention), then filled. A variance-guided à-trous filter (normal, position and luminance-variance stops, three passes) removes noise without blurring contact shadows; dilation fills `dilation` texels around charts. The atlas is RGBA16F without mips (alpha = coverage/occlusion). `encode_/decode_lightmap_file` store the atlas and per-mesh UV sets with mesh fingerprints (`VICTUSLM` v1, bounds-checked). On the GPU, `create_lightmapped_mesh` adds the UV set as vertex buffer slot 3; `mesh_lightmap.vert` passes it at location 14 to `pbr.frag`, which samples `u_lightmap` (set 2 binding 10) and replaces ambient irradiance with it and scales specular occlusion by the baked occlusion. `Environment::lightmap` turns it on; meshes without a lightmap UV set render as before.
- Alternatives: GPU baking (faster, but needs ray queries or compute BVH traversal that SDL_GPU does not expose; the CPU baker runs everywhere, including CI); light probes only (no contact shadows on static geometry); RGBM/dLDR 8-bit encoding (smaller; planned for v2 together with ASTC); per-mesh atlases (more textures and draw-state changes).
- Consequences: static scenes get bounce light and contact darkening for one texture fetch per pixel. v1 bakes LOD0 only, ignores skinned meshes, stores non-directional irradiance (normal maps get no baked direction), has no shadowmask, no RGBM/ASTC encoding and no light probes for dynamic objects, and is not wired into scenes yet (next step: per-scene `.vlightmap`, `victus bake-lighting`).

## ADR-0123 — Terrain layers: height blending, derivative bump and cavity from layer alpha

- Numbering: committed as ADR-0121 in 4213be3 at the same time as the Orion and Nova ADR-0121; renumbered to ADR-0123 so each number is unique (ADR-0122 is baked lightmaps v1).
- Status: Accepted (2026-11-20)
- Context: the built-in terrain surface cross-faded four layer textures by splat weight and shaded them with the flat vertex normal. Photoscanned ground (mud, leaf litter, moss, rock) then looks like a printed carpet: transitions are soft smears instead of stones and leaves poking through mud, and the micro relief that sells a photo texture at grazing angles disappears. Shipped engines solve this with height-based layer blending (e.g. Unreal/Unity HDRP "height blend" terrain layers) plus a normal map per layer, but a normal map per layer doubles texture fetches and memory, which the Mali-G52-class phones VICTUS targets cannot spare, and the terrain mesh has no tangents.
- Decision: the alpha channel of each terrain layer texture is an optional height map (1 = top, 0 = crevice). The shader (`terrain_surface_code`, engine/terrain/src/terrain.cpp):
  - weights each active layer by `w * exp2(12 (h - hmax))` and renormalises, so the tallest material wins narrow transitions;
  - bumps the shading normal from screen-space derivatives of the blended height using the surface-gradient form of Mikkelsen, "Bump Mapping Unparametrized Surfaces on the GPU" (2010), amplitude 0.04 m times the material normal scale; no tangents, no extra fetches;
  - darkens crevices (`occlusion = 1 - 0.6 (1-h)^2`) and makes them up to 25% smoother (moisture);
  - samples with `textureGrad`, gradients taken once in uniform control flow, so the per-layer branches stay legal and mips stay correct.
- Compatibility: an opaque layer texture (alpha 1 everywhere) or an untextured layer gives exactly the old result (equal heights, zero height derivatives, cavity 0), so existing projects render unchanged.
- Consequences: one shader, the same four fetches, a handful of ALU ops and four derivative instructions per terrain pixel. Limits: derivative bump is per 2x2 quad, so very fine height detail aliases slightly at a distance (mips soften it); no parallax/occlusion mapping; height is per layer texture only (no separate height texture slot); BC1/ETC-style formats without alpha drop the height, so use BC7/ASTC for height-carrying layers.

## ADR-0120 — Behaviours: no-code gameplay components

- Status: Accepted (2026-11-19)
- Context: every template's gameplay was a Luau script, so a beginner had to write code before anything moved. The tools beginners pick most attach ready-made behaviours to objects instead: GDevelop's platformer, top-down, health and other behaviours ([GDevelop behaviors](https://wiki.gdevelop.io/gdevelop5/behaviors/all-behaviors/)) and Construct 3's Platform, Bullet and related behaviors ([Construct 3 behavior reference](https://www.construct.net/en/make-games/manuals/construct-3/behavior-reference)). Both make a playable character from one checkbox-like step and expose every tuning value as a property.
- Decision: fifteen reflected components in `engine/script` (category "Behaviours"): PlatformerMovement, TopDownMovement, CameraFollow, Health, Hazard, Collectible, Spawner, Patrol, Chase, Projectile, Shooter, Lifetime, Checkpoint, Goal and GameRules. They run inside the script host's fixed and variable updates (after scripts in fixed update, before physics events in update), so they work wherever scripts run. Movement drives the existing character controllers (added automatically when missing); touch is a bounds overlap; randomness is a seeded SplitMix generator; restarts reload the scene document captured at start. They emit named events into the same `on_event` channel scripts use. A "nocode" project template builds a complete platformer from them.
- Alternatives: shipping Luau scripts as a behaviour library (still code to read, slower, and no typed inspector fields); a separate gameplay module (would duplicate the event and scene-restart plumbing that lives in the script host); an event-sheet editor first (a much larger tool; behaviours are what event sheets act on anyway).
- Consequences: a beginner can make a game from the Add Component menu. Touch uses bounds rather than exact shapes, projectiles ignore walls, score does not survive scene loads and Patrol does not detect walls (KNOWN_LIMITATIONS). No 3D no-code template yet.

## ADR-0119 — Volumetric fog on blended surfaces, particles and precipitation

- Status: Accepted (2026-11-19)
- Context: the volumetric fog froxel grid (ADR-0098) was composited once after blended geometry by the opaque depth, so a glass pane 2 m away in front of a wall 10 m away received the full 10 m of fog, and particles and precipitation (drawn after the composite) received none. Frostbite's unified volumetric rendering integrates scattering and transmittance into a froxel volume, and also brings particles into the same participating-media model ([Hillaire 2015, Physically Based and Unified Volumetric Rendering in Frostbite](https://www.ea.com/frostbite/news/physically-based-unified-volumetric-rendering-in-frostbite)); a volume of integrated values can be looked up per fragment at any depth, which is what blended surfaces need.
- Decision: when fog or clouds are active, the forward pass always splits into opaque and blended passes, and the order becomes opaque, decals, water, clouds composite, fog inject/integrate, fog composite, blended geometry, GPU particles, particles, precipitation (the graph runs passes in declaration order). `pbr.frag` (and therefore surface-shader variants), `particle.frag` and `precipitation.frag` (drops and splashes) bind the integrated grid as a fragment storage buffer (SPIR-V after the samplers, MSL after the uniform buffers) and fetch it trilinearly at the fragment's view depth with the same slice mapping as `fog_apply.frag`: alpha-blended output becomes `colour x transmittance + in-scattering`, additive output `colour x transmittance`; opaque draws are untouched (`MaterialUniforms::blend`). The grid size and far distance ride in `LightingUniforms::volumetric` and the particle and precipitation blocks; w = 0 turns the lookup off, with a placeholder buffer bound.
- Alternatives: a separate fogged composite per transparent layer (needs per-layer depth); sampling a 3D texture instead of the storage buffer (needs the integrate pass to write a storage texture; the buffer works on every backend today); per-vertex fog lookup for particles (cheaper, but wrong across large billboards).
- Consequences: transparent and particle fog matches their distance; clouds now sit behind blended geometry instead of being drawn over it. One lookup per fragment adds a few storage reads to blended pixels. Water stays fogged by its depth (it writes depth before the composite).

## ADR-0118 — Rain splashes from the occlusion map

- Status: Accepted (2026-11-19)
- Context: after ADR-0113/0114/0117 rain fell, was stopped by roofs and rippled puddles, but nothing showed where drops hit the ground. Lagarde's rain write-up for Remember Me draws splashes as short-lived billboards placed on the first surface below using the same top-down rain depth map that occludes the drops, so no CPU collision is needed ([Water drop 2b, dynamic rain and its effects](https://seblagarde.wordpress.com/2013/01/03/water-drop-2b-dynamic-rain-and-its-effects/)).
- Decision: a second precipitation pipeline (`splash.vert` + `precipitation.frag` shape 2, alpha-blended, depth-tested, no depth writes) draws `round(drops x 0.25 x Precipitation::splashes)` splash quads after the drops, only for rain and only when the rain occlusion map exists. Each splash hashes its index and its life cycle (0.3 s, phase-offset per splash) into a point on a disc of `precipitation_radius` around the camera, reads the occlusion depth there in the vertex shader (point-sampled) and reconstructs the landing point with the inverse rain matrix; texels with nothing below (cleared depth) and points outside the map collapse the quad. The quad is a camera-facing crown about 0.12 m across (varied per splash), standing on the hit point, growing and fading over its life. `SceneStats::precipitation_splashes`; `EnvironmentComponent::precipitation_splashes` (0..1).
- Alternatives: GPU particle collision with the depth buffer (only on-screen surfaces, needs the compute path); CPU raycasts per splash (costly, physics-dependent); spawning secondary droplet particles (more convincing; later via sub-emitters).
- Consequences: splashes land on whatever the occlusion map sees, including roofs, within its range; they follow the map's resolution (a texel can straddle an edge); no droplets, no splash sound hooks, and splashes do not wet or ripple surfaces beyond what ADR-0117 does.

## ADR-0117 — Puddles and rain ripples

- Status: Accepted (2026-11-19)
- Context: after ADR-0113/0114 wet ground was uniformly wet and still, with no standing water. Lagarde's wet-surface series separates wet porous surfaces from puddles of standing water, where the surface below is fully soaked and the water top is a flat, smooth dielectric with rain ripples on it ([Water drop 2b, dynamic rain and its effects](https://seblagarde.wordpress.com/2013/01/03/water-drop-2b-dynamic-rain-and-its-effects/); [Water drop 3b](https://seblagarde.wordpress.com/2013/04/14/water-drop-3b-physically-based-wet-surfaces/)). Remember Me drew ripples as an animated normal layer on puddles, driven by rain intensity.
- Decision: `Environment::puddles` (0..1) and `puddle_size` (m), `Precipitation::ripples` (0..1). In `pbr.frag` (so surface-shader variants too), flat upward faces (geometric normal y above 0.85..0.95) hold puddles where two octaves of 2D value noise over world xz / size exceed `1 - puddles` (soft 0.08 edge); inside, wetness is 1, the shading normal is pulled to the geometric normal and roughness to 0.045. While rain is drawn, ripples perturb the normal by the slope of expanding rings: one ring per 0.35 m cell at a random centre and phase, radius growing to 0.9 cells over 1 / 1.3 s, a cosine profile 0.12 cells wide fading with age squared; full strength on puddles, a quarter of the wetness elsewhere, scaled by rain intensity x `ripples`, faded out where a pixel covers more than a third of a cell (derivative taken in uniform control flow) to avoid sparkle. Puddles and ripples are masked by the rain occlusion map (ADR-0114). `LightingUniforms` gains one vector; `SceneStats::surface_puddles` / `rain_ripples`; `EnvironmentComponent` gains `puddles`, `puddle_size`, `precipitation_ripples`.
- Alternatives: a ripple normal-map flipbook (needs an authored texture and a sampler slot); puddle masks from vertex colour or a painted texture (more control; can come later as a material input); real reflections in puddles (needs SSR or planar reflections, which do not exist yet).
- Consequences: puddles reflect the sky and probes but not nearby geometry; puddle placement is procedural (not following low points or a mask); ripple cost is 9 ring evaluations per flat wet pixel; no splashes yet.

## ADR-0116 — Distance fog on particles, trails and precipitation

- Status: Accepted (2026-11-19)
- Context: `Environment` distance fog (linear, exponential, exponential squared) was applied in `pbr.frag` and `water.frag` only, so billboards, ribbon trails and rain or snow stayed at full colour inside a fog bank and popped out against fogged geometry. Unity's built-in particle shaders apply the same fog as surfaces (`UNITY_APPLY_FOG`), and fade additive particles towards black rather than the fog colour (`UNITY_APPLY_FOG_COLOR(..., fixed4(0,0,0,0))`), because their light is added on top of an already fogged background ([Unity built-in shaders](https://github.com/TwoTailsGames/Unity-Built-in-Shaders/blob/master/DefaultResourcesExtra/Particle%20Add.shader)).
- Decision: `particle.frag` (CPU and GPU billboards and ribbons) and `precipitation.frag` evaluate the same fog function as `pbr.frag` per fragment. The distance is the range along the pixel's ray, rebuilt from the view depth they already have and `1 / projection scale` (`view depth x |(ndc.x / P00, ndc.y / P11, 1)|`), so no vertex shader changes. Alpha blending mixes the colour towards the fog colour; additive blending scales the colour by `1 - fog`. The fog uniforms ride in the particle and precipitation fragment blocks.
- Alternatives: per-vertex fog (cheaper, wrong across large billboards); composing volumetric fog before transparents and sampling the froxel grid in every transparent shader (the correct fix for volumetric fog, a larger change; still open).
- Consequences: effects match fogged surfaces. Volumetric fog is still composited once after all transparents by the opaque depth; 2D sprites are not fogged (2D scenes have no distance fog).

## ADR-0115 — Whole-volume 3D texture uploads and checked uploads in the SDL backend

- Status: Accepted (2026-11-19)
- Context: `CommandBuffer::upload_texture` always uploaded a region of depth 1 and `Device::read_texture` read one slice, so a `Tex3D` texture only received its first slice (ADR-0111 chose procedural value noise over baked Perlin-Worley volumes for this reason). Uploads also trusted the caller: a short pixel span made the GPU copy read past the staging data, and a bad mip or layer went straight to the driver. SDL_GPU describes a 3D copy with `SDL_GPUTextureRegion::d` (depth) and uses `layer` only for arrays and cubes ([SDL_GPUTextureRegion](https://wiki.libsdl.org/SDL3/SDL_GPUTextureRegion)).
- Decision: for `Tex3D`, uploads cover the whole mip volume (`d = max(1, depth >> mip)`, data x fastest, then y, then z) and readback returns every slice; layers must be 0. Every upload checks the mip and layer against the texture and, for uncompressed formats, that the data covers the region; failures are logged and skipped (no upload counted). Transfer-buffer creation and mapping failures are logged instead of dereferencing null.
- Alternatives: per-slice uploads through `layer` (does not match SDL's 3D addressing); returning a `Result` from `upload_texture` (an API change across every caller; logging matches `upload_buffer`).
- Consequences: baked 3D textures (noise volumes, LUTs) now work on the SDL backend; uploading one slice of a volume at a time is not supported.

## ADR-0114 — Rain occlusion map: no rain and no wetness under roofs

- Status: Accepted (2026-11-19)
- Context: ADR-0113 rain fell through roofs and wetness darkened sheltered floors, so indoor areas needed precipitation turned off by hand. The standard fix is a depth map rendered from above along the rain direction: Tatarchuk's ToyShop renders "rain occlusion" from the light's view ([SIGGRAPH 2006 slides](https://www.advances.realtimerendering.com/s2006/Tatarchuk-Rain.pdf)), and Lagarde's wet-surface notes mask wetness with an occlusion test from above ([Water drop 3b](https://seblagarde.wordpress.com/2013/04/14/water-drop-3b-physically-based-wet-surfaces/)).
- Decision: when precipitation is drawn, `SceneRenderer` renders a `rain_occlusion` depth pass with the shadow pipelines: an orthographic view along the fall velocity (wind included), `ceil(1.5 x radius)` metres either side of the camera, from `kRainOcclusionHeight` (200 m) above to `2 x half + 10` m below, texel-snapped so it does not swim. Casters are the opaque draws that intersect its frustum (`SceneStats::precipitation_occluders`). `precipitation.frag` fades each drop by a comparison sample of the map (10 cm bias), and `pbr.frag` (and surface-shader variants) multiplies `wetness` by the same test offset 5 cm along the geometric normal (`set 2 binding 9`; fragment storage buffers move to 10 and 11). `RenderSettings::precipitation_occlusion` is the map size (Low 256, Medium 512, High and Ultra 1024; 0 off, otherwise clamped to 64..4096); `SceneStats::precipitation_occlusion` reports it.
- Alternatives: a ray march through the scene (no structure to march), per-volume "indoor" boxes (manual), and reusing the sun's cascades (wrong direction and range).
- Consequences: one extra depth pass sized by the tier. Points outside the map (far away) count as exposed; wetness under roofs is only masked while precipitation is falling (a scene set wet without rain stays uniformly wet); alpha-tested foliage casts as opaque; edges are hard (one comparison tap).

## ADR-0113 — Weather: procedural rain and snow around the camera, wet surfaces

- Status: Accepted (2026-11-19)
- Context: the roadmap's environment item still lacked weather. Rainfall in games is drawn as many small streaks close to the camera rather than simulated world-wide; Tatarchuk and Isidoro's ToyShop system ([Eurographics NPH 2006](https://diglib.eg.org/server/api/core/bitstreams/7f49ec3f-1a4e-4b9f-b1bf-80c0a9f11787/content), [SIGGRAPH 2006 slides](https://www.advances.realtimerendering.com/s2006/Tatarchuk-Rain.pdf)) combines rainfall near the viewer with artist-set direction and speed, and wet materials. Lagarde's wet-surface model ([Water drop 3b](https://seblagarde.wordpress.com/2013/04/14/water-drop-3b-physically-based-wet-surfaces/)) darkens porous dielectrics by up to 0.2x and makes them glossier (`factor = lerp(1, 0.2, porosity)`, diffuse `*= lerp(1, factor, wet)`, gloss towards 1 by `lerp(1, factor, 0.5 wet)`), and notes smooth materials and metals do not darken.
- Decision:
  - `render::Precipitation` on `Environment` (type None/Rain/Snow, intensity, wind, radius, fall speed, size, streak, colour, opacity, brightness) drawn by a new `precipitation` pass after particles and before TAA: `precipitation.vert` places `intensity x RenderSettings::max_precipitation` drops procedurally from a hash of the instance index in a cube of `2 x radius` that wraps around the camera (`eye + mod(p + v t - eye, size) - size/2`), so drops are fixed in world space, deterministic in renderer time and need no simulation state or buffers. Rain is a quad stretched along velocity x streak time, snow a camera-facing disc with a small flutter; drops fade towards the cube faces and right in front of the camera; drops narrower than one pixel are widened to one pixel with alpha scaled down by the same ratio (no shimmering). `precipitation.frag` tests against the sampled scene depth with a 0.1 m soft fade. Drops are lit by the average sky radiance plus a share of the sun.
  - `Environment::wetness` (0..1) in `pbr.frag` (so surface-shader variants too): porosity = `saturate((roughness - 0.2) / 0.6) x (1 - metallic)` (our mapping, the post uses porosity textures), Lagarde's darkening and roughness scale, plus a water film on up-facing faces pulling roughness towards 0.08. Applied before the coverage layer, so snow (the existing coverage settings) sits on top.
  - `RenderSettings::precipitation` and `max_precipitation` (Low 2048, Medium 8192, High 16384, Ultra 32768; sanitised to `kMaxPrecipitation` 65536); `SceneStats::precipitation_drops` and `surface_wetness`; render-path feature `precipitation` (Off by scene / capture mode / tier or setting / missing pipeline, Reduced below the Ultra budget). `EnvironmentComponent` gains `precipitation` (enum), `precipitation_intensity`, `_wind`, `_radius`, `_size`, `_speed`, `_color`, `_opacity`, `_brightness` and `wetness`.
- Alternatives: GPU particle emitters attached to the camera (ADR-0097) — needs an entity and per-particle state, and drops follow the camera unless the emitter is in world space; an image-space rain layer as in ToyShop — cheap but no parallax or depth occlusion; a full ripple/puddle system (Lagarde 2b) — deferred.
- Consequences: one instanced draw with no buffers. Not occluded by roofs (no top-down rain occlusion map), no splashes, ripples or puddles, wetness is uniform (no masks, no drying over time), drops are not fogged or cloud-shadowed, and cost is unmeasured on real GPUs.

## ADR-0112 — Cloud shadows on lit surfaces

- Status: Accepted (2026-11-19)
- Context: ADR-0111 added a ray-marched cloud layer but the ground stayed fully sunlit under overcast skies. Production engines darken the sun on surfaces under clouds: Unreal's volumetric cloud component renders a cloud shadow map ([Unreal Engine docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/volumetric-cloud-component-properties-in-unreal-engine)), Frostbite projects a cloud transmittance texture ([Frostbite](https://www.ea.com/frostbite/news/physically-based-sky-atmosphere-and-cloud-rendering)), and Horizon Zero Dawn reuses its density field for shadowing ([Guerrilla](https://www.guerrilla-games.com/read/the-real-time-volumetric-cloudscapes-of-horizon-zero-dawn)).
- Decision: evaluate cloud shadow analytically in `pbr.frag`: intersect the sun ray from the shaded point with one height inside the layer (30% up), sample the same value-noise shape (two octaves, same wind offset, coverage threshold and scale as `clouds.frag`), turn density into optical depth over half the layer thickness divided by the sun's elevation (clamped at 0.2), and multiply the sun term by `mix(1, exp(-od), shadow_strength)`. Parameters ride in three new `LightingUniforms` vectors; `VolumetricClouds::shadow_strength` (default 1) and `EnvironmentComponent::cloud_shadows` (0..1) control it; `SceneStats::cloud_shadows` reports it.
- Alternatives: a cloud shadow map rendered per frame (extra pass, texture, more correct; deferred until a shadow-texture budget exists); applying it through CSM (would not reach beyond cascade range).
- Consequences: no new pass or texture; the shape matches the visible clouds at one height, not the full integrated column; water, 2D lit sprites, fog sun shafts and probe captures are not cloud-shadowed yet.

## ADR-0111 — Volumetric clouds: reduced-resolution ray-marched cloud layer

- Status: accepted (2026-11-19)
- Context: skies were a gradient, an HDR map or the physical atmosphere (ADR-0074) with no clouds, the first item of the "weather and clouds" gap. Production engines ray march a cloud layer with procedural density: Horizon Zero Dawn's cloudscapes (Schneider & Vos, SIGGRAPH 2015, https://www.guerrilla-games.com/read/the-real-time-volumetric-cloudscapes-of-horizon-zero-dawn) threshold a low-frequency shape noise by coverage and a height gradient and erode the edges with high-frequency detail, lit by a short light march with Beer's law; Frostbite (Hillaire, "Physically Based Sky, Atmosphere and Cloud Rendering in Frostbite", SIGGRAPH 2016, https://www.ea.com/frostbite/news/physically-based-sky-atmosphere-and-cloud-rendering) adds energy-conserving integration and a multiple-scattering approximation; Unreal's Volumetric Cloud component (https://dev.epicgames.com/documentation/en-us/unreal-engine/volumetric-cloud-component-properties-in-unreal-engine) exposes layer bottom/height, tracing sample counts and a view sample scale per quality level.
- Decision: `Environment::clouds` (`VolumetricClouds`: coverage, extinction per metre, bottom/top heights, shape and detail sizes, detail erosion, wind in m/s, anisotropy, sun and ambient multipliers, march distance) describes one flat layer. A fullscreen fragment pass `clouds.frag` runs at render resolution / `RenderSettings::cloud_downsample` into an RGBA16F target after the blended geometry and before volumetric fog is composited. Per pixel it intersects the view ray with the slab, clipped at the farthest scene depth of the pixel's footprint and at `distance`, takes `cloud_steps` samples with an interleaved-gradient-noise offset that changes per frame under TAA, and evaluates density as a 4-octave value-noise fBm (rotated octaves, no textures) thresholded by `1 - coverage × profile(height)` and eroded by a 2-octave detail fBm. Each sample with density marches `cloud_light_steps` towards the sun (no detail noise) and lights the sample with three Wrenninge-style multiple-scattering octaves (weights 1, 0.5, 0.25; extinction 1, 0.3, 0.09; phase anisotropy halved each octave) of a dual-lobe Henyey-Greenstein phase, plus the mean sky radiance (the same SH/gradient estimate the fog uses) darkened towards the base; in-scattering is integrated per step as `T × S × (1 − e^{−σΔ})` (albedo 1). The density fades out over the last 40% of `distance`. `clouds_apply.frag` composites the target with premultiplied alpha at full resolution and leaves pixels whose geometry is nearer than the ray's entry into the layer untouched, so silhouettes in front of the clouds stay sharp; ground seen from above the layer is covered. Tiers: Low off, Medium 1/4 resolution / 32 / 4 steps, High 1/2 / 48 / 6, Ultra 1/2 / 64 / 8. Capture mode (probe bakes) skips clouds. `SceneStats::volumetric_clouds/cloud_width/cloud_height/cloud_steps` and a `volumetric_clouds` render-path feature (scene / capture_mode / quality_tier / setting / unsupported, Reduced below Ultra) report it. `EnvironmentComponent` exposes `clouds`, `cloud_coverage`, `cloud_density`, `cloud_bottom`, `cloud_thickness`, `cloud_size` (detail = 0.15 × size), `cloud_detail`, `cloud_wind`, `cloud_anisotropy`, `cloud_sun`, `cloud_ambient` and `cloud_distance`. Wind drifts the shapes by `wind × SceneRenderer time`, wrapped every 200 km.
- Alternatives: baked tileable Perlin-Worley 3D textures as in HZD (cheaper per sample and more billowy, but needs 3D texture uploads, which the SDL backend's `upload_texture` does not handle yet; revisit with a noise bake); temporal reprojection of the cloud target with 1/16 of the pixels per frame (much cheaper, but needs a history buffer and motion handling — TAA currently averages the jitter); a spherical planet shell (horizon curvature; the flat slab with a distance fade is enough for ground-level and flight views up to tens of km).
- Consequences: scenes get animated cumulus to overcast layers at 1/4–1/2 resolution. Clouds cast no shadows and are not part of the baked physical-sky IBL or reflection probes; they are composited before particles and over blended surfaces by opaque depth (as volumetric fog is); value noise gives softer, less billowy shapes than Perlin-Worley; cost scales with steps × light steps per cloud pixel and is not yet measured on target hardware.

## ADR-0110 — GPU particle trails recorded and built on the GPU

- Status: accepted (2026-11-19)
- Context: GPU emitters (ADR-0097) had no trails, so comets, tracers and magic bolts had to stay on the CPU path (ADR-0085) and its 65 536-particle cap, uploading six vertices per segment every frame. Engines that ship GPU trails keep the history on the GPU: Unity VFX Graph's strips store a fixed number of particles per strip in a ring and render them as a quad strip; Niagara's GPU ribbons build the ribbon from per-particle data in compute and draw it indirectly. The CPU path already defines the behaviour (distance-sampled points, lifetime expiry, width/alpha taper, trails-only).
- Decision: the same emitter fields drive both paths. The renderer gives each trailed GPU emitter a ring of `points` × vec4 (simulation-space position, age) per slot; the slot's count, oldest index and the point count it was recorded with live in the free `meta.yzw` of the 64-byte GPU particle, so no extra per-slot state is needed and a new point count restarts every history (as on the CPU) without dropping particles. `particle_sim.comp` records the birth point and the pre-aged point in the spawn dispatch and one point per frame in the update dispatch (after collision), with the CPU rule: append when moved ≥ `trail_min_distance` (dropping the oldest when full), expire points older than `trail_lifetime`. The update dispatch then writes the slot's strip — (points + 1) edge-vertex pairs, tail to head plus the live head, in `ribbon.vert`'s 48-byte layout with the CPU's width, colour, tangent and v — and collapses unused pairs to zero width on the last point (zero-area triangles), so a static index buffer (two triangles per segment) built once per capacity draws every strip with one `draw_indexed` and no CPU work per frame. The ribbon batch is drawn before the emitter's heads; `trail_billboards` off draws only the ribbons. Memory is bounded by `SceneRenderer::kMaxGpuTrailSegments` (2^18 slots × points, about 38 MB of vertices and 6 MB of indices at the cap): larger emitters get fewer points per particle and none below two; the render-path report marks `gpu_particles` Reduced (budget) and `SceneStats::gpu_particle_trails_reduced` counts them. Bounds grow by the trail's half width (trail points lie inside the existing travel bounds).
- Alternatives: a separate compute pass that compacts live strips and draws indirectly (less vertex work for sparse emitters, but needs indirect-argument plumbing and a second dispatch; revisit if vertex cost shows up in profiles); a vertex shader that reads the rings straight from storage buffers (no ribbon buffer, but a new pipeline layout with vertex-stage storage and duplicated colour/size logic in the vertex stage); a CPU copy of GPU positions (readback latency, defeats the GPU path).
- Consequences: GPU emitters can carry trails at GPU particle counts (e.g. 16 384 particles × 16 points). Vertex work is proportional to capacity × points even when few particles live; ribbons of one emitter are not sorted against each other (same as the CPU path); trails die with their particles and are 3D only like every GPU emitter; local-space trails are stored in emitter space and follow the entity.

## ADR-0109 — Per-tier effect budgets for decals, water and CPU particles

- Status: accepted (2026-11-19)
- Context: decals, water and particles used fixed per-frame caps (1024 decals, 16 water surfaces, no particle cap) on every tier, so a Low device paid the Ultra cost for effects and the render-path report (ADR-0105) could only say `budget`. Unreal's Niagara scales effects per quality bucket with effect-type scalability (max distance, max instances, spawn count scale), and with a significance handler keeps the N most significant instances and culls the rest.
- Decision: `RenderSettings` gains `max_decals` (Low 128, Medium 256, High 512, Ultra 1024), `max_water_surfaces` (Low 4, Medium 8, High and Ultra 16) and `max_particles` (CPU billboards plus ribbon vertices drawn per frame: Low 16384, Medium 65536, High 262144, Ultra 1048576), clamped by `sanitized()` to the renderer's hard caps. Distance is the significance: decals and water keep the nearest, as before. Particle batches are kept whole from the nearest until the next batch would go over; when the nearest batch alone is over it is cut to the budget (ribbon batches are never cut), so a budget always draws something. GPU emitters are not counted, since their cost is their capacity. `RenderPathFacts` gains `particle_batches_in_view`, `particles_in_view` and `particle_budget`, and the decals, water and particles features name the cause of a cut: `quality_tier` when the budget equals the tier preset, `setting` when it was lowered by hand, and `budget` when even the Ultra reference could not hold everything.
- Consequences: Low and Medium devices draw fewer effects in dense scenes, and the report and the viewport's "below ultra" line say why. Dropping a whole far batch can pop when the camera moves; there is no distance fade or per-emitter significance yet, and the simulation still runs for culled emitters (spawn-count scaling would belong in the particle module).

## ADR-0108 — Particle sub-emitters (birth and death events)

- Status: accepted (2026-11-19)
- Context: fireworks, impact sparks and smoke puffs left by embers need one emitter to spawn particles where another emitter's particles end. Unity's Sub Emitters module (Birth, Collision, Death, Trigger, Manual) and Godot's `sub_emitter` with `SUB_EMITTER_AT_END` / `AT_COLLISION` both reference a second emitter and spawn at the parent particle's position.
- Decision: `ParticleEmitterComponent` gains `sub_emitter` (entity reference, remapped by prefabs like every UUID field), `sub_emitter_trigger` (death, birth), `sub_emitter_count` and `sub_emitter_inherit_velocity`. During a CPU emitter's update each death (at the position the particle would reach in its last step) or birth queues an event with its world position and scaled velocity, at most 4096 per update. After the parallel update the system delivers events serially in work order to the target's queue (also at most 4096), so results are bit-identical with or without jobs. On its next update the target spawns `count` particles per event after its own spawns, within its `max_particles`: its own shape sample is moved to the event position and oriented by the target transform, its own speed is added to the inherited velocity, and local-space targets store the result relative to themselves. GPU targets turn the events into spawn records at the start of the step. Targets spawn whether or not they are emitting, like `emit()`, so a target with rate 0 acts only as a sub-emitter. Chains work; a self-reference, a missing entity or an entity without an emitter drops the events, counted in `ParticleStats::sub_emitter_dropped`. GPU emitters cannot be sources, because their particle positions live only on the GPU.
- Consequences: two-stage effects need no script. The target spawns one update after the source event, and collision events are not available (CPU emitters do not collide, GPU emitters cannot be sources).

## ADR-0107 — GPU depth sorting of alpha-blended GPU particle emitters

- Status: accepted (2026-11-19)
- Context: GPU emitters (ADR-0097) drew their instance buffer in slot order. With alpha blending the result depends on draw order, so far particles could cover near ones and the order changed as slots were recycled. Only additive emitters looked correct.
- Decision: a compute shader `particle_sort.comp` runs a bitonic sort of (key, slot) pairs after the simulation, for every visible alpha-material GPU emitter outside capture mode. The key is `0xFFFFFFFF - floatBits(distance² to the eye)` (non-negative floats sort like unsigned integers), so the sort ascends into far-to-near order; dead slots and the padding up to `n = max(256, bit_ceil(capacity))` get the largest key and end up last. Steps with k ≤ 256 run in shared memory in one dispatch, larger merge steps use one global dispatch per j ≥ 256 followed by one shared-memory dispatch for j = 128..1, and a gather pass writes the instances in sorted order into a second buffer that the draw reads. Each step is its own compute pass, because SDL_GPU does not synchronise dispatches inside one compute pass. Pass count is 3 + Σ_{k=512..n}(log2 k − 7); 1024 slots need 8 passes. Additive emitters are not sorted (order-independent). `SceneStats::gpu_particle_sorted_emitters` / `gpu_particle_sort_passes`, `SceneRenderer::read_gpu_particle_draw` and the render-path detail (", N depth-sorted") expose it. Bitonic sorting was chosen over a radix sort because its fixed, data-independent network needs no atomics or prefix sums, and Unity's VFX Graph likewise turns on GPU sorting by default for alpha and premultiplied outputs.
- Consequences: alpha-blended GPU smoke and mist draw back to front within an emitter; cost is O(n log² n) per emitter per view each frame. Separate emitters are still ordered only by batch distance, and particles do not interleave with other transparent geometry. Sorting uses distance to the eye, not view depth.

## ADR-0106 — Script Debugger in Studio play mode (nested frame loop)

- Status: accepted (2026-11-19)
- Context: the Luau source debugger (ADR-0099) only ran in the headless game behind `victus debug-adapter`. Studio play runs scripts inside the UI frame on the UI thread, so a breakpoint there would freeze the window. Moving the game loop to its own thread would touch every play-mode system (physics, audio, animation, networking, the viewport's reads of the play scene) and was not justified for this step.
- Decision: keep the game on the UI thread and stop it with a nested frame loop. `HostOptions::debugger` is on for Studio play. The stop handler installed by `Editor::apply_debugger_to_play()` ends the UI frame that was being built (`FramePump::suspend`, ImGui::EndFrame), runs whole Studio frames through the application's `FramePump::frame` until the user picks Continue / Step Over / Step Into / Step Out, then begins a new UI frame (`FramePump::resume`) so the interrupted frame can finish. The handler runs from `tick_play`, which `Editor::frame()` calls before any panel draws, so the interrupted frame holds no open windows. While stopped, `Editor::frame()` does not tick play, autosave, poll assets or advance previews; the menu bar, toolbar and all panels except the Script Debugger draw inside `ImGui::BeginDisabled`, and shortcuts are off. Stop while stopped is deferred: the call continues without further stops and play stops when `tick_play` returns. Closing the window ends the stop the same way. Opening or closing a project is refused while stopped. `victus_editor --frames N` never waits at a breakpoint for more than N frames. Without a frame pump (headless embedding) stops are counted and never block. The new Script Debugger panel (Window menu, Scripting and Debugging layouts) shows a read-only source view with a clickable breakpoint gutter and the current line, the call stack, locals and upvalues with lazily expanded tables, watches and an evaluate box for the selected frame, and the breakpoint list with conditions and log messages. Breakpoints and the break-on-error choice live in `.victus/breakpoints.json` per project. This follows the in-editor model of Defold's Lua debugger (gutter breakpoints, the game halts at a breakpoint while the editor stays live) and the stopped → stack → scopes → variables flow of the Debug Adapter Protocol, reusing the same `DebugStop` API as the DAP server.
- Consequences: scripts can be debugged where they are written, with the viewport showing the frozen frame. The whole game stops, including physics and audio, as in the headless debugger. The game cannot be stepped one frame at a time from a stop, and the source view is read-only. A game loop on its own thread is still the route to attaching to a running player.

## ADR-0105 — Render-path report for decals, water, particles and probes; water pass lifetime fix

- Status: accepted (2026-11-19)
- Context: the rendering-path report (ADR-0103) did not cover decals, water, particles or reflection probes. These are the passes most likely to be silently missing from a frame: culled, over a fixed budget, never captured, or needing compute.
- Decision: `RenderPathFacts` gains submitted / in-view / drawn counts and budgets for decals (max 1024 nearest) and water (max 16 nearest), CPU particle batches, particles and ribbon vertices, GPU emitters submitted versus simulated, and reflection probes requested / not captured / over budget (max 64) / used, plus draws inside a probe box. `SceneRenderer::add_reflection_probe` now counts rejected probes instead of dropping them silently. `describe_render_path` adds five features: decals, water, particles, gpu_particles and reflection_probes. Their reasons are `scene`, `not_needed` (outside the view), `budget`, and `unsupported` (GPU emitters without compute are not drawn). No tier reason is used, because no tier preset scales these passes today. A third reference scene `effects.vscene` (water pool, two decals, seeded CPU sparks with trails, GPU mist, a probe around a chrome sphere) is added to `victus_reference_scenes`, which requires all five features to be active.
- Bug fixed: the `water_scene_copy` and `water` execute lambdas captured the block-local `water_scene` render-graph handle by reference. The graph runs them after that block ends, so the handle was read from a dead stack slot. In Debug the `std::vector::at` range check threw on the first frame with water (index 2771602000 of 14). Both lambdas now capture the handle by value. A scan of the other block-local `RGTexture`s in `render()` found no other by-reference use.
- Consequences: a missing effect can now be traced to a reason. The effects scene is pixel-identical across runs on lavapipe (FLIP 0), including GPU particles. Per-tier scaling of these passes, and its reporting, is still open.

## ADR-0104 — Deterministic perceptual reference scenes

- Status: accepted (2026-11-19)
- Context: the compare harness (ADR-0102) and render-path report (ADR-0103) had nothing fixed to measure. The perceptual-equivalence plan (Slice 0) asks for deterministic exterior and interior reference scenes, with software-renderer correctness recorded separately from a high-end hardware reference.
- Decision: a generated sample project `samples/reference_scenes` (`tools/generate_reference.py`, uuid5 names, so regenerating gives identical files) with `exterior.vscene` and `interior.vscene`. Each has a fixed camera, no scripts/physics/particles, and one `Rotator` object for a temporal signal. Exterior covers the sun cascades, physical sky, height + volumetric fog, a 6-step roughness ramp on dielectric and metal spheres, 13 posts with 4 cm rails, stairs and a wall, an emissive bar. Interior covers a closed room with only local light: a shadowed point light, a shadowed spot aimed so the box and cylinder cast onto the back wall, an emissive panel, a FogVolume, a glossy floor. Goldens are lavapipe captures at ultra, 320x180, frames 15 and 30, in `golden/lavapipe_ultra_320x180/`. The CTest `victus_reference_scenes` (label gpu, skipped without `VICTUS_REQUIRE_GPU=1`) compares fresh captures with `--max-flip 0.005 --max-tile-flip 0.01 --min-tile-ssim 0.99 --max-temporal 0.005`, requires the scene's key path features to be `active` (exterior: sun_shadows, volumetric_fog, bloom, ssao, taa; interior: local_lights, local_shadows, volumetric_fog, bloom, ssao), and logs low-vs-ultra FLIP without gating. `VICTUS_UPDATE_GOLDENS=1` rewrites the goldens. Ground truth approved by hand and replaced on purpose follows Unreal's screenshot comparison workflow.
- Tolerances were measured, not guessed. The same driver reproduces the goldens exactly (FLIP 0). Exterior with bloom off gives mean 0.025, worst tile 0.043. Interior with spot shadows off gives mean 0.0013, worst tile 0.019, tile SSIM 0.966, and the limits reject it (exit 4). Low quality gives mean 0.118 (exterior) and 0.215 (interior). A mean-only limit would have missed the spot-shadow regression, which is why worst-tile limits matter.
- Consequences: renderer changes now have a fixed visual regression check. The goldens assume the same rasteriser, so another Mesa or a hardware GPU needs regenerated goldens. There is no high-end reference capture yet, and no per-tier tolerance.

## ADR-0103 — Rendering-path diagnostics with reason codes (accepted 2026-11-19)

**Context.** The first step towards perceptual-equivalence rendering (ROADMAP, Direction) is reason codes and output-quality metadata for the existing LOD, culling, render scale, shadows and effects, with explicit "unavailable" states for costs the platform does not expose. `SceneStats` counted work but did not say why a feature was missing: SSAO off because of the tier, a setting override, AO intensity 0 in the environment, or a missing depth pre-pass all looked the same. Once `victus compare` (ADR-0102) reports a difference, the next question is which decision caused it.

**Decision.**
- `victus/render/render_path.hpp`: `RenderPathFacts` (what the renderer saw and decided, filled in `SceneRenderer::render` at the existing decision points, no new policy) and the pure `describe_render_path(settings, facts)` producing a `RenderPathReport`: 18 features (render scale, TAA, temporal/spatial upscale, FXAA, sun shadows, local lights, local shadows, irradiance volume, SSAO, bloom, auto exposure, volumetric fog, LODs, occlusion culling, instancing, motion vectors), each `active`, `reduced` or `off` with a reason (`quality_tier`, `setting`, `scene`, `not_needed`, `replaced`, `requires`, `capture_mode`, `unsupported`, `budget`, `no_history`) and a detail with the output quality (cascades and resolution, SSAO samples and resolution, froxel grid, LOD error, lights kept of visible, atlas tiles).
- The reference is the Ultra preset: cheaper parameters are `reduced`. The reason is `quality_tier` when the value matches the active tier's preset, else `setting`, so user overrides are visible.
- GPU execution cost is reported as unavailable: SDL_GPU exposes no timestamp queries (libsdl-org/SDL#11696, open, milestone 3.6). CPU per-pass cost stays with the profiler (`--profile`, `--trace`).
- Surfaces: `SceneRenderer::path_report()`, `PlayerReport::render_path`, `victus run --render-report F.json` (prints a table and writes JSON), and a "below ultra: ..." line in the editor viewport overlay that names non-tier reasons.

**Alternatives.** A global quality manager deciding features (rejected: each owning system should report its own decisions); free-text log lines (rejected: not machine-readable for CI); estimating GPU time from draw/triangle counts (rejected: not a measurement, and an estimate shown as a cost would mislead; report "unavailable" instead); Vulkan timestamp queries behind SDL_GPU's back (rejected: SDL_GPU does not expose the VkDevice or command buffers).

**Consequences.** CI and users can see exactly why a frame differs from the Ultra path; the CLI compare test checks low reports SSAO `off/quality_tier` and ultra `active/none` on a real frame. New decision points in the renderer must also fill `RenderPathFacts`, or the report goes stale for that feature.

**Sources.** Perceptual-equivalence plan Slice 1 Victus Perceptual Equivalence Rendering plan; SDL GPU query API issue (https://github.com/libsdl-org/SDL/issues/11696); the SDL3 GPU chapter of the Linux graphics stack book (https://github.com/turbofish-pk/linux-graphics-stack-book/blob/main/chapters/part-18-rendering-abstractions/ch81-sdl3-gpu.md).

## ADR-0102 — Perceptual capture/compare harness: FLIP, SSIM, worst tile, temporal error (accepted 2026-11-19)

**Context.** The perceptual-equivalence goal Victus Perceptual Equivalence Rendering plan, Slice 1) needs a reproducible way to tell whether a cheaper rendering path still looks like the reference. VICTUS only had `assets::image_psnr`, and PSNR tracks pixel error, not visibility. A single average can also hide one broken object in an otherwise correct frame, and a per-frame score cannot see flicker. While building the harness, the first comparison of two identical fixed-frame runs showed they were not pixel-identical: the player never set `SceneRenderer::set_time`, so surface-shader time followed the wall clock.

**Decision.**
- `victus/render/image_compare.hpp`: `compare_images` reports mean, p95 and max LDR-FLIP (NVIDIA's `FLIP.h`, vendored at d3ab02a, BSD-3-Clause, sRGB8 decoded to linear, default 67 pixels per degree), mean SSIM on luma (Wang et al. 2004: 11-tap Gaussian σ 1.5, K1 0.01, K2 0.03, L 255, interior pixels only, as in scikit-image), PSNR, the fraction of pixels with FLIP above 0.1, and the same metrics pooled over ~64 px tiles with the worst tile's rectangle. `compare_sequences` adds a temporal error: the mean |Δtest − Δref| of linear luminance between consecutive frames, worst pair. `flip_heatmap` renders the error map in FLIP's magma map. `check_limits` turns `CompareLimits` into readable failures.
- `victus run --capture-dir DIR --capture-every N` writes every Nth frame of a fixed-frame run as `frame_NNNNN.png`; `victus compare <ref> <test>` takes two PNGs or two folders with matching names, prints per-frame and sequence metrics, writes `--heatmap` and `--json`, and exits 4 when outside `--max-flip`, `--max-tile-flip`, `--min-ssim`, `--min-tile-ssim` or `--max-temporal`.
- The player sets surface-shader time from game time (`sim.time().time`), so animated materials pause with the game and fixed-frame runs repeat exactly.
- No pass/fail thresholds are claimed for quality tiers: they need reference scenes and hardware baselines.

**Alternatives.** PSNR/MSE only (rejected: not perceptual); full SSIM/MS-SSIM only (kept SSIM as a structural second opinion; FLIP models viewing distance and colour, which SSIM on luma does not); HDR-FLIP on pre-tonemap buffers (deferred: the player captures display-referred LDR frames); writing FLIP from the paper (rejected: the reference implementation is small, header-only and permissively licensed); an image-diff library such as pixelmatch (rejected: anti-aliasing heuristics, not perceptual).

**Consequences.** Rendering changes can now be gated on image and sequence tolerances with localized evidence. `victus_cli_render_compare` (GPU) checks that two runs match exactly and that low vs ultra exceeds a tight worst-tile limit with exit 4. Comparison is single-threaded CPU code (FLIP compiled -O2 even in Debug; ~0.7 s per 640×360 frame pair on the CI VM).

**Sources.** FLIP paper and project (https://research.nvidia.com/publication/flip, https://research.nvidia.com/sites/default/files/node/3260/FLIP_Paper.pdf); reference code (https://github.com/NVlabs/flip); SSIM (Wang et al. 2004, https://docs.rs/crate/ssim/0.1.0/source/image-quality-assessment.pdf); scikit-image SSIM (https://github.com/scikit-image/scikit-image/blob/v0.18.0/skimage/metrics/_structural_similarity.py); MS-SSIM (https://www.cns.nyu.edu/pub/lcv/wang03b.pdf).

## ADR-0101 — Editor safe mode after unfinished project openings (accepted 2026-11-19)

**Context.** ROADMAP 6l asks for a safe mode that opens a project after repeated startup failures without running editor scripts or restoring a known-bad workspace or scene. Before this, a project whose startup scene, scripts, assets or autosave crashed the Studio crashed it again on every opening; the only way out was editing files by hand. Godot's recovery mode is the reference: when the editor crashes while opening a project it offers to reopen it in recovery mode, which disables tool scripts, editor plugins, GDExtension addons, automatic scene restoring and running the project, and it can also be started with `--recovery-mode`.

**Decision.**
- Detection: every `Editor::open_project` writes `<project>/.victus/editor_startup.json` with the number of openings in a row that did not finish (`unfinished`, atomic write). The record is removed after `EditorOptions::startup_frames` frames (120, about 2 s), when the project closes or when the Studio quits normally; a crash, hang or kill leaves it. A torn record counts as one. When the count reaches `safe_mode_after` (2; 0 = never) the project opens in safe mode. The count is per project, so one broken project does not affect others, and the safe opening is recorded too, so a project that still crashes in safe mode stays in it.
- Also on request: `victus_editor --safe-mode` (every project this run), launcher Recent > right-click > Open in Safe Mode, Help > Reopen in Safe Mode.
- Safe mode skips everything that runs project content automatically: the startup scene (an empty scene opens instead), the edit-time script host (Inspector script properties), asset re-import, thumbnails, the background project check, autosave recovery offers and autosave writes (copies stay on disk untouched for a normal start) and play mode. Opening scenes, editing, saving and Check Project still work. The editor has no native plugin loading (only the player, `simulate` and `serve` load plugins), so there is nothing extra to skip there.
- A card lists what was skipped and why, with Restart Normally (disabled while there are unsaved changes), Report a problem and Hide; the window title and status bar say Safe Mode. Restart Normally closes and reopens the project with everything on.

**Why not restart the process.** Reopening in-process is enough because nothing that safe mode skipped has run, and it keeps the user's window and layout. The workspace layout is a per-user ImGui file loaded before any project opens, so it is not part of the per-project failure; resetting it remains available through Window > Layout.

**Consequences.** A project that crashes the Studio twice while opening opens in safe mode the third time, with a clear explanation and a one-click way back. Tests: `victus_editor_tests -tc="studio safe mode*"` (2 cases, 71 assertions: record and removal, two unfinished openings switch it on, each skipped item, the untouched autosave, play refused, manual scene opening, Restart Normally, Open in Safe Mode, closing, torn record, `--safe-mode`, `safe_mode_after = 0`). Limits in KNOWN_LIMITATIONS: crashes before a project opens are not counted, a hang that the user waits out still counts after 120 frames as finished, and there is no per-item choice of what to skip.

**Sources.** Godot project manager, recovery mode (https://docs.godotengine.org/en/stable/tutorials/editor/project_manager.html); Godot command line `--recovery-mode` (https://docs.godotengine.org/en/latest/tutorials/editor/command_line_tutorial.html).

## ADR-0100 — Versioned format migrators, per-component versions and `victus migrate` (accepted 2026-11-19)

**Context.** Every VICTUS document carried a `version` field, but readers only compared it with the build's version: an older file could never be upgraded, a renamed component became an unknown component, and a field change inside a component had nowhere to go. ROADMAP 6l asks for explicit versioned migrators with tests for migration, backup, unknown-field preservation and malformed input. Shipped engines version data at two levels: Unreal stores a custom version per system in each package (`FCustomVersionContainer`, `FCustomVersion`) so each serializer upgrades its own data, and Unity keeps renamed fields and types readable with `FormerlySerializedAs` and `MovedFrom`.

**Decision.**
- `victus/core/migration.hpp`: a `migration::Format` is a name, a current version and a chain of `Step{from, summary, apply}` (one step per version). `upgrade(doc)` reads `version` (missing, non-integer or zero is a ParseError; newer than the build is VersionMismatch, "written by a newer VICTUS; this build reads versions 1 to N"), runs the steps in order on a copy and replaces the caller's document only when every step succeeded, so a failed migration changes nothing. It returns a `Report` (from, to, the steps applied). Chains with a gap are rejected when built.
- Formats: `victus.scene`, `victus.prefab`, `victus.project` and `victus.world` load through their `*_format()`. All are still at version 1, so the chains are empty until a format changes; the next format change adds one step instead of new branches in the reader.
- Per-component versions (Unreal's custom-version idea): `SerializerRegistry::set_version(name, version, steps)` and `add_former_name(name, former)` (Unity's `FormerlySerializedAs` for components). Saved components carry `"$version"` when their version is above 1. `scene::migrate_components` renames former names (the current name wins if both are present), runs the component's steps and records one note per change; loading strips `$version` before the component's own reader runs. Data from a newer component version is not read: it stays an unknown component and is saved back unchanged.
- Scenes and prefabs keep the notes (`Scene::migrations()`, `Prefab::migrations`). The first save of a migrated file keeps the original next to it as `<file>.premigration` (`fs::keep_premigration_copy`, written once and never replaced), in addition to the 2 verified generations of ADR-0082.
- `player::migrate_project(dir, write)` scans `victus.project`, `.vscene`, `.vprefab` and `.vworld` files (skipping dot folders, `build` and `node_modules`). Project and world files are upgraded as raw JSON so fields this build does not know survive; scenes and prefabs go through their loaders. `victus migrate <project> [--write]` prints what would change and exits 3 when files need migrating, 1 when a file is unreadable or newer, 0 otherwise; with `--write` it saves them.

**Why not migrate silently on every load and save.** Loading does migrate in memory, but writing is explicit (a save in the editor or `victus migrate --write`), so a project opened by mistake in a newer build is not rewritten, and the original is always kept once.

**Consequences.** Format and component changes now have a tested upgrade path. Tests: `victus_core_tests -tc="migration*"` (chain order, report, newer/missing/invalid versions, failing step leaves the document unchanged), `victus_scene_tests -tc="scene migration*"` (component steps, former names, `$version` written, newer data round-trips, `.premigration` kept once, prefabs) and `victus_export_tests -tc="migrate*"` (report, newer file error, dot folder skipped, write, rescan clean). Limits are in KNOWN_LIMITATIONS: no real document migrations exist yet, prefab overrides are not migrated per field, and tile set, sprite, controller, sequence and graph files keep their own version checks.

**Sources.** Unreal Engine `FCustomVersionContainer` (https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Core/FCustomVersionContainer?lang=en-US) and `FCustomVersion` (https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Core/FCustomVersion?lang=en-US); Unity `FormerlySerializedAsAttribute` (https://docs.unity.com/en-us/engine/6000.0/script-reference/unityengine/serialization/formerlyserializedasattribute); Unity forum discussion of `MovedFrom` for serialized references (https://discussions.unity.com/t/formerlyserializedasattribute-for-serializereference/878027).

## ADR-0099 — Luau source debugger with breakpoints, stepping and inspection over the Debug Adapter Protocol (accepted 2026-11-19)

**Context.** Scripts could only be debugged with `log.info` and the error overlay; the only debugger was the visual-graph trace view (ADR-0060). Every comparable engine ships source-level script debugging (Godot's GDScript debugger, Unity/Unreal through IDE debuggers, Roblox Studio for Luau). Luau has the needed VM support: `lua_breakpoint` patches bytecode with BREAK instructions that cost nothing until hit, `lua_singlestep` with a `debugstep` callback steps line by line, and `lua_getinfo`/`lua_getlocal`/`lua_getupvalue` inspect frames when chunks are compiled with debug level 2 (Luau C API; Lute's debugger and luau-debugger use the same design).

**Decision.**
- `HostOptions::debugger` (off by default) compiles scripts with debug level 2 and installs the `debugbreak`, `debugstep` and error callbacks. Without it nothing changes and `set_breakpoints` reports why breakpoints cannot verify.
- Engine API in `victus/script/debugger.hpp`: `ScriptHost::set_debug_handler(handler, output)`, `set_breakpoints(path, {line, condition, hit_condition, log_message})` returning resolved `BreakpointState`s (moved to the next line with code, re-applied on every load and hot reload), `set_break_on_error`, thread-safe `request_pause`, `debug_stats`. The handler gets a `DebugStop` (reason, message, frames, locals, upvalues, table children, `evaluate(expr, frame)`, `set_variable`) and returns Continue / StepIn / StepOver / StepOut. The game thread blocks inside the handler; the time spent there is added back to the script call budget.
- Breakpoints are BREAK patches only. Stepping and pause turn on single-step mode at the next top-level call and turn it off when the step ends: measured in the Debug build, single-stepping with a trivial callback made a 3M-iteration loop 4× slower (107 ms vs 439 ms). A step requested from a breakpoint in a call that was not single-stepping patches breakpoints onto every line of every module until it completes; a step that leaves its call stops at the next script line anywhere. Line events are de-duplicated per stack depth.
- Conditions and expressions are compiled with `luau_load` in an environment table of the frame's upvalues and locals, falling back to the function's environment; the `return expr` form is tried first. Hit conditions accept `N`, `==N`, `>N`, `>=N`, `<N`, `<=N` and `%N`. Logpoints interpolate `{expr}`. Uncaught errors stop through the `pcall` error handler while the stack is still intact.
- `victus/script/dap.hpp`: `DapSession` implements the Debug Adapter Protocol requests (initialize, setBreakpoints, setExceptionBreakpoints, configurationDone, threads, stackTrace, scopes, variables, evaluate, setVariable, continue, next, stepIn, stepOut, pause, disconnect, terminate) over a `ScriptHost`; transport and `launch` stay with the application. `breakpoint` events report breakpoints that verify once their script loads. `DapDecoder`/`dap_encode` implement the Content-Length framing.
- `victus debug-adapter` serves DAP on stdio. It keeps the original stdout for the protocol and points file descriptor 1 at stderr, so console logging cannot corrupt the stream. A reader thread feeds a queue. `launch {project, scene, frames, stopOnEntry, saves, noDebug}` opens the headless game of `victus simulate` with the debugger on, then runs it at 60 Hz once `configurationDone` arrives. Script logs and warnings go to the debug console. `tools/vscode-victus` contributes the `victus` debug type to VS Code. Other DAP clients (nvim-dap, Zed, Helix) can launch the same command.
- `ChildProcess::read_bytes` reads exact byte counts for framed protocols.

**Why not a socket server inside the player or editor first.** The protocol logic is reusable and transport-free. Stdio lets editors start it with no port management, and the headless game is deterministic and testable in CI. The Studio's in-process play runs scripts inside the ImGui frame, so blocking there would freeze the editor. That integration needs a game thread or a re-entrant UI loop (see KNOWN_LIMITATIONS).

**Consequences.** Line, conditional and hit-count breakpoints, logpoints, stop on uncaught errors, step over/in/out, pause, call stacks, locals/upvalues/table inspection, watch/hover evaluation and editing locals all work for `.luau` scripts. Tests: `victus_script_tests -tc="script debugger*"` (8 cases, 340 assertions) and `victus_cli_debug_adapter` (end to end over stdio on the 3D template). With the debugger off there is no cost. With it on, breakpoints cost nothing until hit and stepping is slow only while active.

**Sources.** Lute debugger architecture (https://lute.luau.org/cli/debug/ARCHITECTURE.html), Luau C API (https://luau.org/api/), Luau performance notes on breakpoints (https://luau.org/performance/), luau-debugger (https://github.com/sssooonnnggg/luau-debugger), godot-luau-script debugger discussion (https://github.com/Fumohouse/godot-luau-script/discussions/2), Debug Adapter Protocol overview (https://microsoft.github.io/debug-adapter-protocol/overview).

## ADR-0098 — Froxel volumetric fog with shadowed sun, clustered local lights, fog volumes and temporal reprojection (accepted 2026-11-19)

**Context.** VICTUS fog was a per-material distance term (Slice 35.1): it could not be lit, cast no light shafts, ignored shadows and local lights and had no local density. Shipped engines (Assassin's Creed 4, Frostbite, Unreal, Godot 4, HDRP, The Last of Us Part II) all use the camera-aligned froxel volume of Wronski (SIGGRAPH 2014, https://bartwronski.com/wp-content/uploads/2014/08/bwronski_volumetric_fog_siggraph2014.pdf): light and density are evaluated once per froxel by a compute pass, a second pass marches each froxel column from the camera accumulating in-scattering and extinction, and shading looks the result up at the pixel's depth. Hillaire (Frostbite, SIGGRAPH 2015, https://advances.realtimerendering.com/s2015/) made it physically based (scattering/extinction coefficients, phase function) and replaced the naive accumulation by an analytic step that conserves energy at any slice thickness. Godot's fog volumes (https://godotengine.org/article/fog-volumes-arrive-in-godot-4/) add authored density shapes to the same grid.

**Decision.**
- Grid: render-resolution tiles of `RenderSettings::volumetric_fog_tile` pixels (Medium/High 16, Ultra 8; capped at 160×90 columns) × `volumetric_fog_slices` (48 / 64 / 96), view depth distributed quadratically (depth = far·t²) up to `VolumetricFog::distance` (8–1000 m, default 80). Low disables it. Stored as vec4 storage buffers rather than 3D textures because the RHI has no read-write storage-texture binding yet; the composite does its own trilinear fetch (8 loads).
- `fog_inject.comp` (4×4×4 groups): per froxel, at a per-frame R1-jittered depth inside its slice, extinction = exponential height fog (uniform below `height`, exp(−falloff·(y − height)) above) plus up to `kMaxFogVolumes` (8, nearest visible first) oriented boxes with soft edges; scattering = extinction × albedo. In-scattered radiance = sun irradiance × Henyey-Greenstein phase (g = `anisotropy`) × the cascade shadow (one hardware-PCF tap, same atlas and matrices as the forward pass, faded at the shadow distance) + the mean sky radiance (SH band 0 of the environment map, or the analytic zenith/horizon/ground average; the isotropic phase integrates a uniform sky to its radiance) + every clustered local light of the froxel's cluster with the forward pass's attenuation, spot cone and local shadow atlas. Each term has a scale (`sun_intensity`, `ambient_intensity`, `local_light_intensity`). The froxel centre is reprojected with last frame's unjittered view-projection and camera; inside the old grid the result is blended with a trilinear history fetch (`temporal`, default 0.9; 0 = no jitter and no history, deterministic). History is dropped on grid or distance changes, `reset_history()`, frames without fog and capture mode.
- `fog_integrate.comp` (8×8 columns): front to back, slice thickness × 1/cos of the column ray, per slice T·(S − S·e^(−σt·ds))/σt and T ·= e^(−σt·ds) (Hillaire 2015); stores (scattered light, transmittance) at each slice's far edge.
- `fog_apply.frag`: full-screen pass after the blended geometry and water, before particles and TAA; linearises the depth (sky = far end of the grid), interpolates the grid in x/y and in √(depth/far)·slices, and writes (scattering, 1 − T) with premultiplied-alpha blending, i.e. scene·T + scattering.
- API: `Environment::volumetric_fog` (`VolumetricFog`), `SceneRenderer::add_fog_volume(FogVolume)`, `SceneStats::volumetric_fog/fog_froxels_x/fog_froxels_y/fog_slices/fog_volumes`; `EnvironmentComponent::volumetric_*` (reflected, saved) and the new `FogVolumeComponent` ("FogVolume", Rendering; size scaled by the entity transform, density, albedo, edge fade, visible), extracted only while the environment's fog is on; editor Create menu / command palette entry "Fog Volume" with its box as selection bounds. The light and cluster buffers gain compute-read usage.

**Why not ray marching per pixel, or 3D textures now.** Per-pixel marching costs O(pixels × steps × lights) and needs heavy denoising; the froxel grid is O(froxels × lights) independent of resolution (an 80×45×64 grid is 230 k cells against 2 M pixels at 1080p). 3D storage textures would give hardware trilinear filtering in the composite and in particles/transparent shading; they need an RHI extension (read-write storage textures in compute passes), recorded as the follow-up.

**Consequences.** Lit, shadowed fog with light shafts, local light halos and authored fog boxes on Medium and above; a uniform medium matches the analytic solution (tests: within 3/255 of L·T + A·(1−T) at T = e^−1 and e^−2, and with the distance limit). Limits: blended (transparent) surfaces, water and particles are fogged only by what lies behind them (the composite runs after them and uses the opaque depth); no volumetric shadows from the fog itself (self-shadowing) or from particles; fog volumes are boxes only (no ellipsoids or density textures, no noise animation); froxel resolution blurs shadow edges; one tap of cascade and local shadow per froxel (temporal jitter softens it); no GPU timing measured (lavapipe only).

## ADR-0097 — GPU particle simulation with CPU-owned emission, curl-noise turbulence and depth-buffer collision (accepted 2026-11-19)

**Context.** VICTUS particles (Slice 13, ADR-0084/0085) were simulated and billboarded on the CPU and uploaded every frame: fine for a few thousand sparks, too slow and too bandwidth-heavy for the hundreds of thousands of particles of rain, embers, magic or debris that current engines draw. Shipped approaches: Wicked Engine (and the Frostbite/Unity VFX Graph lineage) keep the whole particle life cycle on the GPU with dead/alive index lists and atomic counters, emit in a compute pass, simulate in another and collide against the depth buffer (https://wickedengine.net/2017/11/gpu-based-particle-simulation/); Unreal Niagara splits emitter logic (spawn rate, bursts, lifetime of the emitter) on the CPU from per-particle scripts on the GPU. Turbulence in film and games is commonly curl noise (Bridson, Hourihan, Nordenstam 2007), divergence-free so particles swirl without bunching.

**Decision.**
- Split like Niagara, with the slot bookkeeping kept exact on the CPU: `ParticleEmitterComponent::gpu` switches an emitter to the GPU path. The particle system keeps the existing emission schedule (rate, bursts, cycles, `emit()`), a min-heap of death times and a free-slot stack, and produces spawn records — the initial particle state from the same PCG32 stream and shape sampling as the CPU path, spawn times spread over the step, emitter translation interpolated from the previous to the current transform. Live counts, `status()`, `finished` and conservative bounds (spawn boxes grown by speed·life + ½·(|g| + turbulence)·life² and the drawn extent) therefore stay exact and deterministic with no GPU readback, and the slot of a particle is known before the GPU sees it, so no atomics or append buffers are needed.
- The renderer owns the GPU state per emitter key (64-byte particle per slot plus a 48-byte instance per slot) and runs `particle_sim.comp` in the render graph after depth is complete and before the particle pass: a spawn dispatch writes new records into their slots, pre-aged to the frame clock, then an update dispatch integrates every live slot over the frame and writes its billboard (dead slots collapse to size 0). The particle pass draws `capacity` instances straight from that buffer (vertex + compute-write usage). A new emitter instance, a `reset()` or a capacity change zeroes the state; records already seen (by spawn index) are skipped, dead ones dropped, so a renderer that misses frames catches up. States not submitted for 300 frames are released. GPU emitters are always simulated (also when off screen) but only drawn when their bounds are visible; capture-mode renders (probes) draw without simulating.
- Integration mirrors a C++ reference kernel (`particles::gpu_integrate`/`gpu_billboard`) exactly: substeps of at most 1/30 s (up to 8), semi-implicit Euler, exponential drag, spin, size/colour over life, flipbook frames and velocity-stretched aiming identical to the CPU path. Tests compare GPU readback against the reference.
- Turbulence (both paths): a sum of two octaves of a periodic curl field, each component a cosine of one other coordinate (so ∇·a = 0 exactly), the second octave rotated by an orthonormal matrix and at 2.13× frequency; `turbulence` (m/s²), `turbulence_frequency` (cycles/m), `turbulence_speed` (phase rad/s, wrapped in double so it stays precise for days). CPU emitters with `turbulence = 0` are unchanged.
- Depth collision (`collision`, world-space GPU emitters): a particle projected behind the visible surface by at most `collision_thickness` is moved back onto it along the view ray, the surface normal is rebuilt from neighbouring depth texels, and the normal velocity is reflected with `bounce` and the tangential velocity reduced by `friction`. Off-screen or hidden particles do not collide (the standard screen-space limitation).
- Limits up to `kMaxGpuParticles` (2^20) slots per emitter; `max_particles` now accepts that range (CPU emitters still clamp at 65 536).

**Why not a fully GPU-driven life cycle (dead/alive lists, indirect draws).** It removes the CPU spawn cost but makes alive counts, `finished`, bounds and script queries asynchronous (readback latency) and the result order-dependent across GPUs; the CPU cost here is a few hundred nanoseconds per spawned particle and nothing per live particle. Revisit when spawn rates in the millions per second are needed or for GPU-side events (sub-emitters on collision).

**Consequences.** Simulation and billboarding move off the CPU and the per-frame upload shrinks to the new spawns; GPU emitters stay deterministic and inspectable. Limits: 3D only (the 2D sprite path skips GPU emitters), no trails, alpha particles are not depth sorted (use additive or low-alpha), collision is screen-space, multiple renderers (e.g. two viewports) each simulate their own copy and collide against their own camera's depth.

## ADR-0096 — Geometry occlusion with Steam Audio material transmission, reverb zones and underwater filtering (accepted 2026-11-19)

**Context.** VICTUS audio (miniaudio, ADR-0083 voice management) attenuated spatial sources by distance only: a sound behind a concrete wall was as loud and as bright as one in the open, every room shared one hand-set reverb, and a camera under the new water (ADR-0095) heard the world dry. Shipped approaches: Steam Audio (Valve) traces the direct path against scene geometry and applies per-band transmission from acoustic materials (3 bands centred at 400 Hz, 2.5 kHz, 15 kHz; `IPL_MATERIAL` presets in `core/src/core/phonon.h`), with volumetric occlusion that traces several rays across a source radius; Wwise/FMOD-style engines add authored reverb zones/rooms that crossfade the reverb as the listener moves. The roadmap's dependency gate asked for a small VICTUS-owned ray/query path to be compared before adopting Steam Audio.

**Decision.**
- Geometry: `PhysicsWorld::raycast_all` (Jolt `AllHitCollisionCollector<CastRayCollector>`, sorted, triggers excluded). Audio does not link physics: a new `gameplay::SegmentQuery` scene resource (`gameplay/queries.hpp`) is installed by `physics::bind(scene, world)` and cleared with `bind(scene, nullptr)`; any future provider (navmesh, a baked acoustic mesh) can install the same hook.
- Materials: `AcousticMaterialComponent` ("AcousticMaterial", Audio) with Steam Audio's eleven presets (energy transmission per band, copied from phonon.h) or Custom values; lookup walks to the nearest ancestor with the component, otherwise Generic.
- Occlusion (opt-in `AudioSource.occlusion`, optional `occlusion_radius` for 5 rays: centre plus ±u/±v perpendicular to the listener→source direction): per ray the band energies of all surfaces in between multiply; rays average (unblocked rays count 1). Hits on the listener's or source's own hierarchy are ignored. Amplitudes are √energy. The low band sets the voice gain; the mid/low ratio sets a per-voice first-order low-pass (cutoff solved in closed form so |H(2.5k)|/|H(400)| equals the ratio, clamped 150 Hz–20 kHz) inserted between the sound and its bus group only while needed, with the filter's own 400 Hz loss compensated. Gain and log-cutoff are smoothed (τ = `occlusion_smoothing`, 80 ms); the first trace snaps. A per-update ray budget (`max_occlusion_rays`, 64) is shared round-robin, never-traced voices first.
- Reverb zones: `ReverbZoneComponent` ("ReverbZone", Audio) — an oriented, scaled box with `fade` margin, `decay`, `wet` (send for Sfx/Ambient/Voice), optional `lowpass`, `priority` (then smallest box wins). The zone's weight and character are smoothed (τ = `zone_smoothing`, 0.25 s) and layered on the user's bus settings: send = max(user, w·wet), decay = lerp(user, zone, w), low-pass = min of user/zone/water in log-frequency. Music and Ui are untouched; `bus_*` getters keep returning user values; with no zone the effective values equal the user's exactly.
- Underwater: when `gameplay::query_water` reports the listener below a surface, Sfx/Ambient/Voice blend to `underwater_cutoff` (600 Hz) by smoothstep over the first 0.3 m (`underwater_filter` toggles it).
- Fix found on the way: miniaudio's spatializer bypasses master volume and panning entirely for `ma_attenuation_model_none`, so spatial sources with Attenuation None ignored their volume; VICTUS now runs None as linear with zero rolloff.
- API: `AudioEngine::update(scene, dt)` (the PostUpdate system passes the frame dt), `acoustics()` (zone, weights, effective decay/sends/low-pass, rays, occluded count), `occlusion(entity)`; Luau `audio.acoustics()` and `entity:audio_occlusion()`.

**Why not Steam Audio now.** Its direct-path model is what is adopted (same material data, same volumetric idea), but the SDK adds a ~10 MB binary per platform, its own scene/BVH that must mirror physics, and threading/licensing integration; the VICTUS path reuses Jolt's broadphase and stays a few hundred lines. HRTF, reflections/propagation and baked probes remain the reason to revisit it.

**Consequences.** Occluded sources lose level and brightness by material, partial cover gives in-between results, rooms change the reverb smoothly. Cost is bounded by the ray budget (one Jolt ray per voice per update by default). Limits: transmission only (no diffraction around edges, no reflections/propagation, no portals), thickness is not modelled (each surface counts once), the zone low-pass and reverb are global (one listener), first-order tilt filter. Sources: Steam Audio phonon.h (https://github.com/ValveSoftware/steam-audio/blob/480dd64f513cc8a6437e7d5b9eb0d3f1d30c2fac/core/src/core/phonon.h), Jolt `CastRay` with collectors (https://jrouwe.github.io/JoltPhysicsDocs/5.6.0/class_narrow_phase_query.html), miniaudio spatializer source (`ma_spatializer_process_pcm_frames`).

## ADR-0038 — Blended materials as a sorted sub-pass of the forward pass (accepted 2026-11-17)
- Context: water, glass, decals and glows need alpha and additive blending; the forward renderer only had opaque meshes and separate particle passes.
- Decision: `Material::blend` (`.vmat` `"blend": "opaque" | "alpha" | "additive"`, inheritable by instances). Blended draws skip the depth pre-pass and shadow casting, are sorted far to near by bounds centre, and are drawn at the end of the forward pass (same lighting, fog and coverage uniforms) with depth test on and depth write off. Pipelines are created on first use per blend × skinned × double-sided, and surface shaders get the same variants. Surface shaders also read the interpolated vertex colour (`SurfaceInput::vertex_color`), so meshes can carry per-vertex data for them.
- Consequences: straight (non-premultiplied) alpha; per-object, not per-triangle, sorting — intersecting blended meshes can still order wrongly; no order-independent transparency, refraction or screen-space reflections; blended draws do not appear in SSAO or the depth used by soft particles.


### ADR-0121: Orion and Nova replace the Vanguard robots; characters sculpted as signed-distance fields

- Status: Accepted (2026-11-20). Supersedes the geometry part of ADR-0069; its embedding, rig, clip, socket and licensing decisions stand.
- Context: the boxy Vanguard V-01/V-02 robots needed replacing with good-looking mascot characters, the way Unreal Engine ships Manny and Quinn: two realistic-proportion mannequins on one shared skeleton, with the third-person template defaulting to one of them (https://dev.epicgames.com/documentation/unreal-engine/third-person-template-in-unreal-engine). The robots were assembled from bevelled boxes in bpy; that approach cannot produce organic anatomy (deltoids, pectorals, knees, a face).
- Options: (a) hand-sculpt in Blender and commit only the binary; (b) download a licensed base mesh (MakeHuman CC0 output, Mixamo); (c) keep the generator-as-code approach but sculpt with signed-distance fields: smooth unions of round cones, ellipsoids and boxes, polygonised with marching cubes, decimated per piece to a budget.
- Decision: (c). `tools/characters/{sdf,anatomy,mesher,build_characters}.py` sculpt Orion (masculine, cyan) and Nova (feminine, amber) as android mannequins: a stylised face built on facial thirds, sculpted hair caps, white satin shell plates cut from the body field over a graphite undersuit, a glowing VICTUS chevron. The field is evaluated mirror-symmetric (smooth union is not associative, so evaluation order would otherwise break symmetry). Normals come from the field gradient, skin weights from primitive proximity limited to the dominant bone and its neighbours (smooth, at most four influences), materials are single-sided. The rig, 7 clips, 5 sockets, controller and ragdoll mapping are unchanged, so scripts, templates and the 16-body ragdoll keep working; only ids (`orion`, `nova`), paths, UUIDs, the controller filename (`victus_locomotion.vanim`) and the armature name (`Rig`) change. (a) is not reviewable and not regenerable; (b) brings third-party licensing and a non-VICTUS identity.
- Licensing: NumPy (BSD-3-Clause) and scikit-image (BSD-3-Clause) join Blender as build-time-only tools; nothing from them ships in the engine.
- Evidence: `tools/characters/test_sdf.py` (field symmetry, primitive distances, outward winding); `victus_asset_tests` starter-character cases (zero importer warnings, 4 meshes, 20k-35k triangles, 1.70 m, sockets parented to `Rig`, shared skeleton and bind pose, distinct designs); `victus_editor_tests`, `victus_project_tests`, `victus_render_tests` character LOD cases and the CLI smoke test.
- Consequences: no texture maps yet (shading detail is geometric); the face is a stylised mannequin face, not a scanned human; regenerating needs the bpy venv plus scikit-image. Projects created before this change keep their Vanguard files; new projects get Orion and Nova.

### ADR-0124: Receiver-aware shadow cascade culling

- Status: Accepted (2026-11-20).
- Context: each cascade drew every caster inside its light-space box. That box is a sphere-fitted, texel-snapped square around the camera slice and extends toward the sun, so a caster beside the camera slice, or one already drawn by a nearer cascade whose shadow falls only where the nearer cascade wins, still cost its triangles in every cascade it touched. Unity culls casters per cascade with bounding spheres and its `ComputeVisibleSplitMask` checks enclosure in a previous cascade, reported as about 30 % fewer casters (https://discussions.unity.com/t/shadow-performance-and-quality-will-it-be-improved-will-we-ever-get-better-soft-shadows/845823?page=4); developers keep asking to skip casters already covered by nearer cascades (https://discussions.unity.com/t/culling-update-now-and-next/1741459/1).
- Decision: `RenderSettings::shadow_receiver_culling` (default on). `compute_cascades` records, per cascade, the region of the camera view whose pixels actually sample it: view depths from the start of the previous cascade's dithered transition band (`kCascadeTransition`, 10 % of the previous slice; cascade 0 starts at the near plane) to the split. That region is kept twice: as a light-space AABB and as a camera-slice frustum. Both are widened by `texel × (normal bias + 3)` to cover the shading normal offset and the PCF footprint. A caster is skipped for a cascade when its light-space box misses the receiver box in x/y or lies wholly below it, or when its shadow volume (the world box swept along the sun direction by its height above the lowest receiver) lies outside any plane of the slice frustum. The test is conservative: whatever a visible pixel of that cascade samples is still drawn. Skips are counted in `SceneStats::shadow_receiver_culled`.
- Evidence: "gpu shadows: receiver culling skips casters whose shadow no cascade pixel can see, image unchanged" in `victus_gpu_tests` (48 spheres, an off-screen pillar, 4 tiers × 3 sun directions): culling on and off produce pixel-identical images and the same main-view triangles, and every multi-cascade tier draws fewer shadow triangles (13-37 %). `victus_perf_budgets` (Medium, 640x360, frame 120): template-3d 34 537 → 23 180 shadow triangles (−33 %), template-multiplayer 20 316 → 15 459 (−24 %); main-view triangles unchanged. The scene instance buffer now grows with 1/8 headroom, because per-cascade culling makes the instance count vary by a few between frames and exact-fit growth doubled it (template-simulation 269 224 → 398 360 buffer bytes before the headroom, 285 240 after).
- Consequences: no image change and a CPU cost of six plane tests per caster per cascade. Casters inside a cascade transition band still draw in both cascades; per-cascade LOD selection from texel density is the next step. Point/spot shadow tiles are unaffected.

### ADR-0129: Stochastic rounding into the packed HDR targets

- Status: Accepted (2026-11-20). Amends ADR-0126 (packed R11G11B10F HDR on phones and Low/Medium).
- Context: R11G11B10F keeps 6/6/5 mantissa bits, and the Vulkan specification leaves the rounding of conversions to smaller float formats undefined ("rounded to one or the other. The rounding mode is not defined", https://docs.vulkan.org/spec/latest/chapters/fundamentals.html). A truncating store loses half an ulp on average, biasing every channel dark (blue most, at 5 bits), and TAA re-stores its history every frame, so the loss compounds. Measured on lavapipe with plain stores: mean per-channel bias down to -0.55/255 in blue without TAA and -1.8/255 with 24 TAA frames, against RGBA16F. ADR-0126's test averages absolute differences over Low/Medium/High after two frames, which does not show a drift of this kind.
- Decision: when the scene colour is R11G11B10F, the opaque forward output (`pbr.frag`, so surface shaders too), the sky and both TAA resolves (`taa.frag`, `taa_upscale.frag`) round each channel stochastically to an exactly representable value, `floor(c / ulp + n) * ulp`, with the ulp from `frexp` (exponent clamped at -14, values clamped at 64 512) and `n` interleaved gradient noise (Jimenez 2014, https://www.iryoku.com/next-generation-post-processing-in-call-of-duty-advanced-warfare/) offset per channel and per frame. The stored value is then exact, so the result is unbiased under any hardware rounding mode, and the TAA history cannot drift. The flag (frame + 1, 0 = off) travels in spare uniform slots (`Lighting.screen.w`, `Sky.sun_dir.w`) and a new `quant` vector in both TAA uniform blocks.
- Evidence: `victus_gpu_tests` "gpu compact hdr: R11G11B10 scene colour matches RGBA16F at every tier, with less memory" (saturated, dark and emissive materials, a coloured point light, 24 TAA frames on High and Ultra): mean |difference| 0.15 / 0.26 / 0.42 / 0.41 8-bit steps (Low / Medium / High / Ultra), per-channel mean bias at most 0.38/255 (asserted below 0.5), under 0.1 % of channel samples off by more than 4/255 without TAA and under 2 % with TAA (the one-pixel horizon edge, where TAA converges differently), and fewer texture bytes. RGBA16F output is untouched (the flag is 0), so the Ultra reference goldens are unchanged.
- Consequences: a few ALU per pixel in four shaders, only on packed targets. Blended passes (particles, decals, water, fog and cloud composites, the bloom upsample) and the bloom downsample still store through the hardware path and are not dithered; their bias is inside the numbers above. The noise is below one 8-bit step after tonemapping; it was not judged on a phone panel.
- Amendment (2026-11-20): the macOS CI (Metal) failed the compact HDR test with a dark bias (mean |difference| 0.78 to 2.5 steps, blue bias about twice red and green, as for truncating stores). Metal compiles shaders with fast math by default, where `exp2` and division are approximate, so `floor(c / ulp + n) * ulp` was no longer exactly representable. The rounding now scales with `ldexp` in both directions, which is exact under any math mode; on lavapipe the results are bit-identical.

### ADR-0132: Per-cascade shadow LOD from cascade texel size

- Status: Accepted (2026-11-20). Extends ADR-0077 (LOD hysteresis) and ADR-0124 (receiver-aware cascade culling).
- Context: every shadow pass drew the level picked for the main camera (plus `shadow_lod_bias`). A caster near the camera is at LOD0 in the main view, but its shadow can also land in the wide cascades, where one texel spans several centimetres, so those cascades rasterised full-detail silhouettes they cannot resolve. After ADR-0124 the 3D template still drew 23.2k shadow triangles against 11.6k in the main view. Unreal exposes the same trade as a forced shadow LOD for cascaded shadow maps (`r.ForceLODShadow`) and a Nanite shadow LOD bias for virtual shadow maps (https://tomlooman.com/unreal-engine-optimization-talk/), and its virtual shadow maps choose shadow resolution per view from projected texel size (https://docs.unrealengine.com/en-US/Engine/Rendering/LightingAndShadows/Shadows/index.html).
- Decision: `RenderSettings::shadow_lod_texels` (default 1, 0 disables, sanitised to 0..8). For every caster accepted by directional cascade c, `cascade_shadow_lod` walks from the draw's `shadow_lod` towards coarser levels while the next level's geometric error (meshoptimizer's error in mesh units, times the model's largest axis scale) is at most `shadow_lod_texels` of that cascade's texel size (`cascade_texel_[c]`, the snapped orthographic texel width). The result goes to `Draw::cascade_lod[c]`; cascade batches sort and instance on it. The main-view level plus the bias stays the floor, so a cascade never draws finer than before; local light tiles and the rain occluder keep `shadow_lod`; `force_lod` still forces every pass. One texel of error stays inside the 1-texel receiver normal offset (`kShadowNormalBiasTexels`) and the 3x3 PCF footprint, so the stored depth moves by less than the filter already blurs.
- Evidence: `victus_gpu_tests` "gpu shadows: per-cascade LOD cuts shadow triangles without changing the image" (40 detailed spheres, low sun, 384x216, Low to Ultra): main-view triangles identical; shadow triangles 56 400 to 51 892 (Medium), 67 680 to 60 918 (High), 78 960 to 72 198 (Ultra), unchanged on Low's single cascade; mean image difference at most 0.005 8-bit levels, at most 20 of 331 776 channels change by more than 8, all on shadow edges. `victus_perf_budgets` (Medium, 640x360): template-3d 23 180 to 19 094 shadow triangles (-18 %), template-multiplayer 15 459 to 14 457, sample-arena 28 328 to 24 178 (-15 %), main-view triangles unchanged.
- Consequences: a short loop over at most three levels per caster per cascade on the CPU. The pick is stateless per cascade: as the camera moves, a caster can switch level inside a wide cascade, and that change is under one texel. Error is measured on the bind pose, so a skinned caster's pose is not considered. Local (point and spot) shadow tiles do not use it yet.

### ADR-0145: Lightmap bounce colour from the albedo texture mean

- Status: Accepted (2026-11-20). Amends ADR-0122 (baked lighting).
- Context: the bake path tracer used only each material's constant base colour factor. Imported glTF models (photoscanned props, CC0 interior kits) almost always carry a white factor and put the colour in the base colour texture, so every textured wall, floor and prop bounced light as if it were white: baked interiors came out too bright and colourless, and coloured surfaces did not bleed into their neighbours.
- Decision: `texture_mean_color(const CookedTexture&)` averages the smallest stored mip (decoded from sRGB when the texture is sRGB), returning white for an empty or damaged texture. The bake multiplies each glTF model material's base colour factor by that mean. Per-texel albedo lookup was not chosen: the bounce colour is low frequency, and the mean costs one small read per material instead of a UV lookup at every path vertex.
- Evidence: `victus_gpu_tests` "scene lightmap: albedo texture mean for bounce colour (ADR-0145)" (a red-textured floor with a white factor tints the bounce on a white wall red; an empty texture gives white): with the existing lightmap case, 2 cases / 10 assertions pass. The game Project- baked Op04, Op05 and Op07 with it.
- Consequences: `.vmat` material textures are still not sampled (constant factor only); texture detail does not modulate bounce within a surface.

### ADR-0146: Camera-lens imperfections in the tonemap pass

- Status: Accepted (2026-11-20).
- Context: games that sell "real footage" (body-cam and found-footage shooters such as Bodycam and Unrecord) rely on the camera's own defects as much as on lighting: wide-lens barrel, lateral colour fringing and sensor noise in the dark. The renderer had only a vignette. The game Project- (a chest-camera night shooter) asked for that look on phones, so the cost must be a few ALU and at most two extra texture reads in a pass that already runs.
- Decision: three `Environment` / `EnvironmentComponent` fields, all 0 by default: `lens_distortion` (-1..1; Brown-Conrady k1 barrel, `uv = 0.5 + d (1 + k r^2) / (1 + k/2)` with k = 0.25 x value, so the frame is zoomed to keep the corners on screen; negative is pincushion), `chromatic_aberration` (0..1; red and blue read at +/- 0.6 % of the offset from centre, so fringes grow toward the edges and the centre is untouched) and `film_grain` (0..1; triangular zero-mean noise from an integer hash of pixel and a per-render frame counter, added in square-root space with amplitude 0.05 x value, reduced to 35 % in the highlights). All three run in `tonemap.frag` (no new pass, no render target); bloom samples through the same distorted UV. Probe captures (`capture_mode`) force them off. Grain is applied after grading and vignette, before sRGB encoding and FXAA.
- Alternatives: a separate post pass (an extra full-screen read/write on tile GPUs, rejected); blue-noise texture grain (a texture binding and memory for a look the hash already gives); grain in linear light (tried first: at 0.42 it buried the night scenes in noise, because a linear step near black is tens of 8-bit levels).
- Evidence: `victus_gpu_tests` "gpu quality: lens distortion, chromatic aberration and film grain (ADR-0146)" (lavapipe, gcc 15.2.0): no colour fringes with everything off; barrel magnifies a centred cube (> 5 % more lit pixels), pincushion shrinks it; CA produces > 40 fringe pixels and leaves the centre pixel identical; grain gives > 4 distinct values on a flat face, mean shift < 3 levels, and changes between frames: 22/22 assertions. "gles: every built-in shader with GLSL ES compiles on the device" and the `gpu quality*`, golden and reference cases still pass (29 cases, 814 assertions).
- Consequences: two extra `u_hdr` reads only with CA on; distortion slightly softens the image (bilinear resample) and is not applied to UI. Grain is per render, so at a fixed frame rate it animates at that rate. FXAA/TAA see the grain only on the FXAA path (FXAA runs after tonemap); TAA runs before tonemap and is unaffected.


### ADR-0147: Depth-based disocclusion in the TAA and temporal upscaling resolves

- Status: Accepted (2026-11-20). Extends ADR-0055 (temporal upscaling), ADR-0142 and ADR-0143 (reactive mask); ROADMAP "ASR/FSR2 ideas" item.
- Context: both resolves reject stale history only through the YCoCg neighbourhood clip. Where a surface is uncovered (camera or an occluder moved) and the occluder's colour lies inside the uncovered background's colour range (a checker, foliage, a brick wall), the clip keeps the occluder's history and it ghosts for many frames. FSR2 solves this with a depth clip: it reconstructs the previous frame's depth by scattering this frame's depth through the motion vectors with atomics, then compares it to the current depth with a separation tolerance scaled by view width, field of view and depth ([FSR2 manual](https://gpuopen.com/manuals/fidelityfx_sdk/techniques/super-resolution-temporal/); tolerance form quoted from `ffx_fsr2_depth_clip.h` in [this survey](https://github.com/DennisSmolek/ssgiDev/blob/main/research/sources/temporal/02-disocclusion-history-rejection.md)). The scatter needs compute and atomics, which the GLES backend (ADR-0144) does not have.
- Decision: a gather form that runs in the existing fragment resolves on every backend. The resolve writes a second colour target, the linear view depth of the pixel's own (undilated) depth, into a ping-ponged R16F (else R32F) depth history at history resolution; the linear-depth coefficients are set every frame, also before a history exists, so frame one compares against a valid depth. Next frame it takes the current closest depth through the camera reprojection into the previous view (the depth that surface had then, for static geometry; the far plane maps to itself, because through the inverted matrices `1 / (a d + b)` with `a d + b` near zero loses its precision and flagged the sky), and reads the farthest of the 3x3 depth-history texels around the reprojected uv. If that farthest texel is nearer than the reprojected depth by more than the tolerance, the surface was hidden last frame and the factor is `1 - (tolerance / separation)^2`; the current-frame weight becomes `mix(alpha, 1, factor * taa_disocclusion)` (a full reset; a smaller clip box or a partial weight measured worse). Tolerance per unit depth: FSR2's `Ksep * Kfov * half_width` (Ksep 1.37e-5, Kfov = |corner| / |centre| of the view, half the history width in pixels), floored at 0.5 % for R16F storage and depth-buffer precision. The farthest of a 3x3 footprint and the undilated stored depth came from measurement: a dilated history or a 2x2 bilinear vote flagged sphere silhouettes, contact points and thin posts in the static reference scenes, whose depth edge moves up to a pixel with the jitter. Pixels with object motion are left to the colour clip, because the camera-only reprojected depth is wrong for surfaces that moved along the view axis (a receding object would read as disoccluded). `RenderSettings::taa_disocclusion` (0..1, default 1) turns it down or off; `SceneRenderStats::taa_disocclusion` reports it; without a float colour target (R16F or R32F) it is off.
- Alternatives: FSR2's scatter (compute + atomics, not on GLES, two more passes); comparing the current depth with last frame's depth at the same uv without reprojecting it, which [pmndrs/upscaler measured](https://github.com/pmndrs/upscaler/blob/main/CLAUDE.md) as disoccluding most of a wall during a dolly; colour-only rejection (status quo).
- Evidence (lavapipe, `gpu: taa depth disocclusion stops occluder-coloured ghosts`): a red occluder 3 units away in front of 2-pixel red and blue stripes 8 units away, camera jumps 1.5 units sideways; mean RGB error against a fresh converged reference, inside the analytically disoccluded wall (624 pixels at 96x96), summed over the four frames after the move: native 61.6 with the test vs 169.0 without (0.36x), temporal upscaling at render scale 0.5 84.9 vs 160.6 (0.53x). A static camera is unchanged (difference 0). The four reference scenes match their goldens without regenerating them (exterior, effects and photoreal FLIP 0, interior 1.3e-6): the static views flag nothing, and the rotating objects carry object motion. GLES-forced GPU suite: 199/199 cases.

### ADR-0148: Thin-feature locks in the TAA and temporal upscaling resolves

- Status: Accepted (2026-11-20). Extends ADR-0147 (depth-history target), ADR-0055, ADR-0142, ADR-0143; ROADMAP "ASR/FSR2 ideas" item.
- Context: wires, cables, fences and distant railings narrower than a pixel are hit by only some of the jitter phases. In the others the current 3x3 neighbourhood holds only the background, the YCoCg clip moves the history to it, and the feature breaks into flickering dashes. Measured before this change (new `gpu: taa keeps sub-pixel wires` case, dark wires 0.17 to 0.5 output pixels wide on white, against an 8x8 supersampled ground truth): the wires keep 11.5 of their true 68.2 darkness at native resolution and 3.9 when upscaling from half resolution. FSR2 handles this with locks: a pixel whose luminance is a ridge in its 3x3 neighbourhood (brighter or darker than every dissimilar neighbour, and no 2x2 quadrant through it uniformly similar, so edges are excluded) gets a lock with a lifetime of one jitter period; a locked pixel blends its history towards the unclipped value ([FSR2 manual](https://gpuopen.com/manuals/fidelityfx_sdk/techniques/super-resolution-temporal/), `ComputeThinFeatureConfidence` in `ffx_fsr2_lock.h`). Unreal 5.6 and 5.7 added TSR thin-geometry detection for the same artefact: detected lines relax the history clamp ([Epic](https://dev.epicgames.com/documentation/unreal-engine/thin-geometry-detection-with-temporal-super-resolution)).
- Decision: locks in the existing fragment resolves, stored in the green channel of the ADR-0147 depth history, which becomes RG16F (else RG32F). The ridge test is FSR2's (similarity ratio 1.05, the four quadrant masks) on the luminance-weighted luma of the current 3x3 render-texel neighbourhood that the resolve already reads. A ridge sets the lifetime to 1; otherwise the lock reprojected from last frame (nearest texel at the reprojected uv) loses 1/8 per frame. FSR2 uses one jitter period, but the upscaler's 32-frame period at half resolution held a vanished wire for 10+ frames (ghost darkness 23 of 255). Disocclusion (ADR-0147), the reactive mask (ADR-0143) and object motion clear it; with object motion the unclipped history trailed the moving comb in the motion-vector test. The clipped history moves back towards the unclipped one by `saturate(4 * lifetime) * taa_thin_features * (1 - disocclusion)`. `RenderSettings::taa_thin_features` (0..1, default 1) turns it down or off; `SceneRenderStats::taa_thin_features` reports it. Fragment-only, so it also runs on GLES.
- Alternatives: FSR2's separate lock pass at render resolution with a scattered new-lock mask (an extra pass and an R8 target, the same test); Unreal's coverage map and spatial diffusion (several compute passes, needs shading-model IDs); a wider clip box everywhere (ghosts on all surfaces).
- Evidence (lavapipe, measured in linear light; the post pass encodes sRGB into the UNORM target, so test images are linearised before comparison): `gpu: taa keeps sub-pixel wires (ADR-0148)`, mean error against the 8x8 supersampled truth over 16 converged frames in the 1 234 wire pixels: native 47.0 to 36.0 (0.76x), flicker 22.4 to 9.6, wire darkness 23.5 to 98.0 of the true 68.2 (the luminance-weighted blend over-darkens a dark wire somewhat; without locks it nearly vanishes); half-resolution upscaling 60.4 to 25.1 (0.42x), flicker 11.6 to 7.2, darkness 8.6 to 67.8. `gpu thin geometry: sub-pixel poles keep their coverage` (white pole on black): TAA energy relative to point sampling went from 0.16x to 0.72x at 0.5 px and from 0.10x to 0.62x at 0.25 px, with row continuity 1.0 and 0.93 (point sampling 0.52 and 0.27). That test previously asserted TAA energy below point sampling, which encoded the defect. Ten frames after the wires vanish nothing remains (ghost 0). Reference scenes against a 4x4 supersampled render of the same scene (1280x720, box-filtered to 320x180 in encoded space), frames 15 and 30, before and after: exterior FLIP 0.0215/0.0214 to 0.0205/0.0201, worst-tile SSIM 0.964 to 0.988, PSNR +1.3/+1.7 dB; photoreal FLIP 0.0596/0.0595 to 0.0575/0.0573, SSIM 0.918 to 0.938; effects PSNR +0.3/+0.2 dB; interior neutral (-0.15/-0.07 dB). The lavapipe goldens were regenerated for this change.

### ADR-0149: Per-platform texture profiles in game exports

- Status: Accepted (2026-11-20). Extends ADR-0047 (block-compressed variants) and the Android shell (docs/ANDROID.md).
- Context: the import cache keeps every texture as a full RGBA8 mip chain plus BC and ASTC variants, so one cache serves the editor on any GPU. `victus export` shipped that cache verbatim. For a project with many 2048 px photoscan textures (the Special Ops showcase: nine characters with six 2048 px maps each) the pack was 2.29 GB against 214 MB of source assets. The Android shell copies the pack to internal storage once, so a phone needed about 4.6 GB, and a single APK asset entry above 2 GB is fragile in tooling. A phone at 720p cannot resolve 2048 px detail on a character, and the RGBA8 copy of a level that the GPU samples as ASTC is never uploaded.
- Decision: `victus export --target all|desktop|android` (`ExportOptions::target`, `assets::texture_export_profile`). `all` (default) ships the cache unchanged. `desktop` drops the ASTC variants. `android` drops the BC variants, drops top mips above 1024 px, and stores levels above 64 px only as ASTC (cooked format v9: each RGBA8 level carries a stored flag; a level without pixels needs a compressed variant, otherwise the file is rejected as corrupt). Small levels keep RGBA8 for CPU users (the lightmap baker averages the smallest mip). HDR textures are untouched. The runtime uploads the first variant the device samples. If none qualifies (no ASTC sampling, or compression disabled), `upload_cooked_texture` decodes the levels on the CPU with astcenc (`assets::rgba8_level`), so a stripped texture always renders. Textures imported without an ASTC variant keep all their RGBA8 levels.
- Alternatives: lowering `max_texture_size` in every meta (the desktop build loses detail); dropping only BC (the RGBA8 copy is 4x the ASTC size and stays the bulk); ETC2 (SDL_GPU exposes no ETC2 formats, ADR-0047); recompressing to ASTC 6x6 at export (a second lossy pass; can be added as a profile option later).
- Evidence: `victus_asset_tests` "texture export profiles: android keeps ASTC, caps size and strips large RGBA8 levels" (size cap, BC dropped, the stripped file under a quarter of the original, CPU decode of a stripped level at 32 dB or better PSNR against its RGBA8 source, kept levels verbatim, a stripped level with no variant rejected, HDR and ASTC-less textures untouched); `victus_export_tests` "export: the android target ships ASTC-only textures that still load and decode" (packaged-mode load, manifest `target`). The CPU-decode upload path has no GPU test yet.
- Consequences: cooked format v9 re-imports existing caches once. An Android pack is not meant for desktop GPUs without ASTC: they take the CPU decode at load. The 1024 px cap applies to every texture, including UI art; per-asset overrides are future work.

### ADR-0150: Android orientation follows the manifest; tier foliage range; allocation-free LOD history

- Status: Accepted (2026-11-20). Extends ADR-0077 (LOD hysteresis), the Android shell (docs/ANDROID.md) and the quality tiers.
- Context: (1) The first device report of the Special Ops APK (Infinix Hot 10S) showed the game in portrait although the manifest asks for `sensorLandscape`. SDL replaces the activity orientation when it creates the window (`SDLActivity.setOrientationBis`): for a resizable window without `SDL_HINT_ORIENTATIONS` it requests `SCREEN_ORIENTATION_FULL_USER`, which follows the phone's rotation lock. (2) Profiling the showcase forest at Low (the phone tier) with new per-stage zones in `SceneRenderer::render` (`render.cpu.*`) put 2.41 ms of the 4.69 ms renderer CPU time in visibility, for 7 266 submitted draws. Most of it was the LOD hysteresis history, a `std::unordered_map` that was cleared and refilled every frame, one node allocation per static draw, and a second stateless `select_lod` per held draw. (3) Low and Medium drew scattered foliage to the full authored range and let every instance cast shadows, although a 1024 px single cascade cannot resolve far grass.
- Decision: `VictusActivity` reads its manifest `screenOrientation` and re-applies it in `onCreate` and in its `setOrientationBis` override; `unspecified` falls back to SDL's rule. The LOD history is an open-addressing table of 64-bit keys (power-of-two capacity, at least twice the draw count, cleared with one fill), with the same first-insert-wins semantics, and `select_lod` returns the stateless pick through an out parameter. New `RenderSettings::foliage_distance_scale` (0.25..1) and `foliage_shadow_fraction` (0..1): foliage draws within `draw_distance * scale`, and only instances within `fraction` of that range cast shadows; the rest are submitted with a shadowless copy of the material (the cast-shadow flag is part of the batch key, so they batch separately). Low 0.7 / 0.5, Medium 0.85 / 0.75, High and Ultra 1 / 1 (unchanged). The profile report gains `frame.submitted`, `frame.culled`, `frame.shadow_casters` and `frame.reflection_probes`.
- Alternatives: setting `SDL_HINT_ORIENTATIONS` from C++ (duplicates the Gradle property in native code); a sorted vector for the history (an n log n sort per frame); thinning foliage by density instead of range (same instance count, more visible gaps near the player).
- Evidence (lavapipe, gcc 15.2.0, Special Ops `op01_forest`, Low, 410x180, 300 frames, means): `render.cpu.visibility` 2.41 to 0.97 ms, `SceneRenderer::render` 4.69 to 3.48 ms (p95 5.33 to 3.55 ms), with the same 7 266 submitted draws and 1 138 829 triangles. The foliage range alone lowered alpha-tested draws 1 482 to 1 069 and triangles 1.20 M to 1.14 M in that view. `victus_gpu_tests` "gpu: foliage draws its mesh renderer ..." extended: half range with zero shadow fraction keeps 263 of 1 607 instances and 4 of 1 110 shadow casters (terrain only), shadow triangles 17 900 to 4 628; sanitising clamps NaN and out-of-range values. Full suite 200/200 cases. The orientation change compiles into the release APK; it has not been seen on a device yet.
- Consequences: Low and Medium show less far grass and no shadows from far grass. Projects that need the old range can set both fields to 1.

### ADR-0151: Card LODs for leaf canopies; Low-tier foliage LOD bias

- Status: Accepted (2026-11-20). Extends ADR-0049 (mesh LODs), ADR-0077 (LOD hysteresis), ADR-0132 (shadow LODs) and the quality tiers.
- Context: after ADR-0150 the Special Ops forest at Low still drew 1 138 829 main-view and 514 162 shadow triangles per frame, too much for a phone GPU such as the Mali-G52 MC2 (Infinix Hot 10S). Per-draw attribution showed about 850 k of the main-view triangles in alpha-tested tree canopies (1 224 to 1 476 triangles each, 600+ trees in view) drawn at LOD 0 up to 150 m away. Each canopy is 454 to 738 disconnected two-triangle cards with radii of about 0.9 to 1.8 m. meshoptimizer's edge-collapse simplifier cannot reduce such a mesh: every card is a border, so it built no level for most canopies and one weak level for the others. Raising `lod_error_pixels` from 2 to 4 changed the triangle count by under 2 %. A spatial-fidelity experiment made at the same time (geometric specular AA from normal derivatives, Tokuyoshi/Kaplanyan style) was rejected: on a bumpy polished-metal test floor its mean error against a 4x4 supersampled reference was 11.6 to 52 against 5.0 without it, at every strength tried, because it spreads clipped highlights.
- Decision: `generate_lods` first tries card LODs: a non-skinned mesh without morph targets made of at least 32 disconnected pieces, at most 4 triangles each on average. Level n keeps the first `floor(pieces * ratio^n)` pieces of a fixed splitmix64 order (nested subsets, so coarser levels only remove cards) and grows each kept piece about its centroid by `1/sqrt(kept fraction)`, which keeps the canopy's card area. The grown cards are appended vertices; LOD 0 and `indices` (collision, navigation) are unchanged. The level error is the largest distance a grown card's corner moved. That metric does not capture the removed cards, so new `RenderSettings::foliage_lod_bias` (0..3) lets a tier take coarser levels for alpha-tested draws on purpose, applied after the hysteresis pick (the history keeps the unbiased level); shadows add `shadow_lod_bias` on top. Low 1, other tiers 0. Model importer version 7 re-imports models once.
- Alternatives: impostors or billboard clouds for far trees (a baking pipeline and new atlas assets; future work); culling trees by distance on Low (holes in the treeline through the fog); a larger `lod_error_pixels` (no effect on card meshes); geometric specular AA (measured worse, above).
- Evidence (lavapipe, `op01_forest`, Low, 410x180, 60 frames): main-view triangles 1 138 829 to 608 499 (-47 %), shadow triangles 514 162 to 156 728 (-70 %), 1.65 M to 0.77 M in total; draw calls 442 to 455 (more LOD levels in the instancing keys). At Low 1640x720 the opening view with and without the bias differs only in the density of the nearest canopy. `victus_render_tests` new cases "mesh lods: card canopies thin to nested subsets of grown cards" (level sizes, area within 2 %, error formula, nesting, optimize_mesh keeps the triangles) and "connected meshes and few cards get no card levels"; full suite 66/66; `victus_gpu_tests` 200/200, `victus_asset_tests` 38/38, `victus_robustness_tests` 15/15.
- Consequences: card meshes grow by up to 0.875x their vertex count and their bounds by the grown cards. Canopies on Low look slightly thinner and coarser close up. Phone frame times are not measured.

### ADR-0152: 4x MSAA with alpha to coverage on the Low tier

- Status: Accepted (2026-11-21). Extends ADR-0035 (quality tiers), the forward renderer and the render graph; complements ADR-0150/0151 (Low-tier image stability).
- Context: a phone capture of the Special Ops prologue at Low (Infinix Hot 10S, 1640x720, `render_scale` 0.75, FXAA, no TAA) showed crawling edges and glittering grass and leaf cards when the player turned. Low has no TAA because history at 0.75 scale smears on phones; FXAA alone cannot rebuild the coverage of thin alpha-tested cards, which flicker on and off between frames. Tile-based phone GPUs (Mali, Adreno) resolve multisampling inside tile memory, so MSAA is the usual mobile answer where TAA is too costly or too soft.
- Decision: new `RenderSettings::msaa_samples` (1/2/4/8, sanitized to the nearest power of two; Low 4, other tiers 1) and `alpha_to_coverage` (default on). When TAA is off, no debug view is active and the device reports the sample count for the HDR and depth formats (`rhi::Device::supports_samples`, cached per format), the opaque forward pass renders into transient multisampled HDR and depth targets and resolves colour into the single-sample HDR target (`RenderGraph::write_color_resolved`; multisampled depth is not kept). Forward pipelines are remembered at creation and get multisampled twins on first use. Alpha-tested materials draw with `PipelineDesc::alpha_to_coverage` (SDL_GPU `enable_alpha_to_coverage`, GLES `GL_SAMPLE_ALPHA_TO_COVERAGE`) and `pbr.frag` replaces the hard cutoff with a one-pixel coverage ramp `clamp((a - cutoff) / fwidth(a) + 0.5)`. Passes that sample depth (SSAO, contact shadows, fog, decals, water) need a single-sample depth, so MSAA forces the depth pre-pass in that case; on Low nothing samples depth and Low keeps no pre-pass. TAA tiers keep `msaa_samples = 1`. The render-path report lists `msaa` (active `4x, alpha to coverage`, or why it is off). `victus run --msaa off|2|4|8|auto`.
- Alternatives: TAA on Low (ghosting and softness at 0.75 scale, history memory); SMAA (a post filter, it cannot restore sub-pixel cards); supersampling (4x the shading cost); alpha-to-coverage without MSAA (no samples to cover, measured no gain); sharpening the cutoff or blurring the alpha mips (changes the look of every card, does not stop popping).
- Evidence (lavapipe, `victus_gpu_tests` new file `tests/render/gpu_msaa_tests.cpp`, error against a 4x4 supersampled reference box-filtered in linear light, tonemap off): a rotated opaque box edge 0.697 at 1x to 0.342 with 4x MSAA; a field of thin alpha-tested cards 16.43 at 1x, 16.44 with MSAA alone and 10.80 with MSAA plus alpha to coverage; TAA tiers report 1 sample; presets and sanitizing as above. `render_graph_tests` resolve case; `gpu_quality_tests` checks Low has `msaa_samples == 4` and no depth pre-pass. `victus_render_tests` 67/67, `victus_gpu_tests` 202/202, `victus_robustness_tests` 15/15.
- Consequences: Low costs one 4x HDR (R11G11B10F) and one 4x depth transient (about 4x the single-sample size on desktop GPUs; on tile-based GPUs largely on-chip). Every forward pipeline may exist twice. Alpha-tested edges are softer. The phone frame-time cost is not measured.

### ADR-0153: Lambert and environment-BRDF terms stay FP32 in the FP16 PBR variant

- Status: Accepted (2026-11-21). Amends ADR-0137.
- Context: CI's Linux Release lane failed `victus_reference_scenes` on every push from d1f895b to 2096152: the photoreal scene rendered with `--fp16 on` scored mean FLIP 0.0050 to 0.0052 against the FP32 golden, above the 0.005 limit, while the local lavapipe (newer Mesa, GCC 15) scored 0.0038. The FP32 renders matched the golden exactly on both, so the drift is the half-precision arithmetic, rounded differently by two llvmpipe versions. Bisecting the FP16 terms on photoreal with TAA off (FP16 vs FP32, mean FLIP): all FP16 0.0045; computing the Smith visibility directly instead of dividing by 4 NdotV NdotL 0.0045 (no gain, not adopted); minimum roughness 0.045 instead of 0.089 0.0045 (no gain); `env_brdf` in FP32 0.0035; Lambert term in FP32 0.0030; whole `brdf()` in FP32 0.0026. The errors were 1 to 2 LSB shifts over large sunlit areas (SSIM 0.9997, PSNR 56 dB), not visible, but they are what FLIP's mean adds up.
- Decision: `env_brdf` (Karis' analytic split-sum fit, five ALU ops) is FP32 in every variant: its scale and bias multiply the whole environment specular, and its bias `1.04 * a004 + r.w` cancels most of its half-precision bits. In `brdf()` the diffuse weight `(1 - F)(1 - metallic)` is still computed in half, but the Lambert product with albedo and NdotL is FP32 (three multiplies per light). The GGX D, Smith G and Schlick F terms, which carry the registers and transcendental-free ALU that FP16 saves, stay half precision with the 0.089 clamp. The FP32 shader is unchanged (its code is identical; the goldens still match with FLIP 0).
- Alternatives: raising the FP16 tolerance (hides a measurable error and leaves no margin for the next driver); FP16 off in the reference test (loses the only gate on the variant); keeping FP16 everywhere and recording per-driver goldens (needs a golden per Mesa version).
- Evidence (lavapipe, Mesa from Ubuntu 26.04, Release, 320x180 ultra, frames 15 and 30, FP16 vs FP32 mean FLIP, TAA on / off): photoreal 0.0038 / 0.0045 to 0.0017 / 0.0017; exterior 0.0027 to 0.0014 / 0.0008; interior 0.0034 to 0.0021 / 0.0007; effects 0.0039 to 0.0014 / 0.0010. The CI Mesa is expected to drop by a similar factor (from 0.0052); this is confirmed only once CI runs.
- Consequences: three FP32 multiplies per light and five per pixel in the FP16 variant, a negligible share of the BRDF; the speed-up of the variant on phone GPUs is still unmeasured (ADR-0137).

### ADR-0154: `.vpak` version 2 — per-entry zstd, BLAKE2b-256 digests, Ed25519 signatures

- Status: Accepted (2026-11-21). Extends the pack format of Slice 18; closes the compression and pack-signing parts of production blocker B6.
- Context: exported games shipped every file raw (the 3D template pack was 6.50 MB, mostly cooked textures and scenes that compress well), entries were checked with FNV-1a 64 (detects accidents, not tampering), and nothing let a game tell its own pack from a replaced one.
- Decision: version 2 of the format. Each entry is stored raw or as one zstd frame (Zstandard 1.5.7, BSD-3-Clause, built from source with `ZSTD_DISABLE_ASM` and a private xxHash namespace); the writer keeps an entry raw unless zstd saves at least 3 % (already-compressed Ogg/PNG data costs no decode time). Default level 12 (`--compression-level 1..19`; decode speed does not depend on it). Entries compress on parallel threads with no shared state, and the output stays byte-identical for the same input. Every TOC entry carries the BLAKE2b-256 of its stored bytes; the 64-byte header carries the BLAKE2b-256 of the TOC. An optional trailer holds an Ed25519 (RFC 8032, Monocypher's optional `monocypher-ed25519.c`) public key and a signature over a domain tag plus the header, so one signature covers every byte a reader uses. Readers verify a payload's digest before decompressing it and require a frame to decode to exactly the recorded size, so a hostile pack cannot drive allocations past `max_bytes`. Strict end-of-file checks: nothing may follow the TOC except exactly one signature block. Version 1 packs are still read. `victus pack keygen|verify|list`, `victus export --sign-key FILE --no-compress --compression-level N`; the export records the signer in `export.json`, and the player then refuses an unsigned or differently signed pack (`--pack-key HEX` overrides). OS randomness moved from `engine/net` to `victus::os_random_bytes` in core so both use the same source.
- Threat model (documented in `pack.hpp` and `player/export.hpp`): a pack signed by a trusted key cannot be modified or replaced without the secret key. The player learns which key to trust from `export.json`, which sits next to the pack, so this catches a pack replaced or corrupted on disk, a mixed-up patch or a mod overwriting the game pack, but not an attacker who can also edit `export.json` or the executable; that is the job of platform code signing (still open under B6). Alignment padding between payloads is not authenticated; it is never read.
- Alternatives: whole-archive compression (no random access, every read decompresses from the start); LZ4 (faster decode, about 20-30 % larger on this content); a solid-block format with dictionaries (better ratio on many tiny files, but random access needs block indices; deferred until a project has thousands of small entries); SHA-256 digests (no faster here and Monocypher already ships BLAKE2b); minisign or libsodium (a second crypto library for the same primitives).
- Evidence (Release, GCC 15.2, 2 vCPU, `victus new --template 3d` then `victus export --pack-only`, cooked cache warm, wall time of the CLI): raw 6,500,578 bytes, 0.20 s; zstd 3 2,537,266 bytes, 0.23 s; zstd 12 (default) 2,426,626 bytes (37 %), 0.33 s; zstd 19 2,224,610 bytes, 1.01 s; signed zstd 12 2,426,730 bytes (+104), 0.33 s. `victus pack verify` (open, digest and decode all 21 entries), five runs including process start: raw 0.090 s, zstd 12 0.114 s. All 21 entries of this template compress, including the two 2.9 MB cooked textures (to 38 %). The signed export ran in `victus_player` on lavapipe and rendered the template scene; copying an unsigned pack over it made the player exit with "is not signed, but a signed pack is required".
- Consequences: exported packs are about 2.7x smaller on this template; loading pays zstd decode (hundreds of MB/s per core; not measured on a phone). Packs written by this build cannot be read by older builds (they report a version mismatch). Mobile bundled-pack reinstall detection compares the first 64 bytes, which now end with the TOC digest. Remaining under B6: installers, platform code signing, delta patches, cross-export.

### ADR-0155: Versioned Luau script API with frozen snapshots

- Status: Accepted (2026-11-21). Addresses production blocker B7.
- Context: game code names engine symbols (`scene.find`, `entity.position`, `function M:on_trigger_enter`), and nothing stopped a commit from renaming or removing one. A project had no record of the API its scripts targeted, so an engine upgrade could break a game silently at run time, on the line that used the symbol.
- Decision: the script API gets its own version MAJOR.MINOR (`script::kScriptApiVersion`, `victus/script/api.hpp`), independent of the engine version, with the plugin ABI's rule (ADR-0078): same major and host minor >= required minor. Its surface is the globals VICTUS adds to the sandbox (standard Luau libraries excluded, captured right after `luaL_openlibs`), the methods and members of `Entity` and `Bridge`, and the callbacks the engine calls on instances. `describe_api()` reads it from a live VM; `Entity` members moved from a `strcmp` chain into one property table so the runtime and the description cannot drift; writable members are separate symbols (`Entity.position=`) so making one read-only counts as a removal. Every version is frozen as `engine/script/api/victus_script_api_<v>.json`. `victus_script_tests` checks the newest snapshot equals the live bindings and each consecutive pair follows the rules (removal or narrowing needs a major bump, an addition a minor bump, versions never go down or change without an API change); the failure lists the differing symbols and the version needed. `victus.project` records `"script_api"`; new projects get the current version and files without the key read as 1.0 (the surface frozen by this ADR). `ScriptHost::create` refuses an incompatible requirement with `VersionMismatch`; `victus check` reports it as a project error; `victus info`, `victus version` print it; `victus script-api [--out|--write|--check]` prints, freezes and checks snapshots.
- Alternatives: version only the engine (every release would be "maybe breaking"); a hand-maintained list of symbols (drifts from the bindings, which is the failure this prevents); generated Luau type definitions as the snapshot (also covers signatures, but needs every binding annotated first; can be layered on later); semver with a patch number (patches cannot change the surface, so they carry no information for scripts).
- Limits: argument lists, argument types and the shape of returned tables are not in the snapshot; they are kept by review and the behaviour tests. Deprecation warnings for symbols scheduled for removal are not implemented yet (there are none; the first major bump needs them).
- Consequences: adding a binding now also means raising the minor version and writing a snapshot in the same commit. Version 1.0 freezes the API as of this commit.

### ADR-0156: Script call budgets charge thread CPU time

- **Status:** Accepted (2026-11-21).
- **Context:** The per-call script time budget (ADR-0008) compared wall-clock time against a deadline. On loaded CI runners (macOS Debug) a healthy `fixed_update` was killed when its thread was descheduled; blocking native calls had the same effect. Measuring the thread CPU clock on every interrupt check costs about 222 ns against 29 ns for `steady_clock` on this machine.
- **Decision:** Keep the cheap wall-clock check as the fast path. Read the thread CPU clock once after 1/8 of the budget and afterwards only while wall time is over the limit; expire the call when charged CPU time (CPU since the first read plus at most 1/8 budget of earlier wall time) exceeds the limit. Pauses (`BudgetPauseScope`) credit wall and CPU time.
- **Alternatives:** Larger default budget (hides real runaway loops longer and still flakes); pure CPU-time checks (8x more expensive per check); a watchdog thread (cross-thread interrupts, more complexity).
- **Evidence:** CI run 44858500077 failure; `victus_script_tests` budget case (blocked 300 ms on a 50 ms budget survives, busy loops still stop).
- **Consequences:** Budgets now mean CPU time; a script blocked in a slow native call is not stopped by the budget (native calls must bound themselves). On Windows the CPU clock is coarse (~15.6 ms ticks), so expiry there may land up to one tick late.

### ADR-0157: GPU device-loss recovery by rebuilding the GPU layer

- **Status:** Accepted (2026-11-21). Player only; the editor keeps autosave-and-exit.
- **Context:** Blocker B3: a lost GPU device ended the game (exit code 3). SDL_GPU 3.4 has no device-lost or reset notification and no way to revive a device, so loss is inferred from failed operations (rhi::DeviceHealth). Game state (ECS scene, scripts, physics, audio, network) is CPU-side; GPU state is derived from assets and the scene.
- **Decision:** Treat the whole GPU layer as disposable. On loss, at the start of the next frame, destroy the scene view, frame target, cached GPU assets, GPU context and device in that order, create a new device from the same description (retrying ~10 s), attach the same window and rebuild context, cache contents (`GpuAssetCache::rebind`) and view with the previous render settings. Bounded by `device_recoveries` (default 3); then, or if rebuilding fails, exit with the loss as before.
- **Alternatives:** Recreate SDL_GPU objects in place inside rhi::Device behind stable handles (every higher layer would still hold stale pipelines and baked data, and the GLES backend would need the same); restart the process and reload the last checkpoint (loses unsaved state and multiplayer sessions); wait for upstream SDL support (no timeline).
- **Evidence:** `victus_device_loss`: three injected failure kinds recover; final frame vs clean run FLIP <= 0.010, SSIM >= 0.991 (2D), FLIP 0.0031, SSIM 0.9977 (3D, manual run).
- **Consequences:** The first frames after a recovery re-upload assets (a hitch, async loading where enabled). Objects outside the player that cache GPU handles must be rebuilt by their owner; runtime `add_model` models are dropped. A GLES/Vulkan switch would need a new window and is refused. Real driver resets are untested.

### ADR-0158: Ragdoll get-up by moving the root and blending from the lying pose

- **Status:** Accepted (2026-11-21).
- **Context:** A passive or powered ragdoll (ADR-0091) could fall but never recover: switching back to Kinematic snapped every bone to the animated pose around the root's old position, which stayed where the character stood before it fell (the root never follows the simulation). Characters in production games stand back up from where they lie, facing the way a get-up animation expects, without a visible pop.
- **Decision:** `PhysicsWorld::begin_ragdoll_get_up(scene, root, blend_seconds = 0.4)` (Luau `entity:ragdoll_get_up([blend])`, Studio Inspector "Get Up" in play mode). It requires a passive or powered ragdoll that has simulated. The hips' rotation from the animated to the simulated pose carries the body's front (`RagdollComponent::front`, local -Z by default, serialized) and spine: front pointing up means lying on the back (`face_up`). The root moves to the ground under the hips (a raycast that ignores the character; without ground, the hips height below them) and turns to face the feet when face up (sitting up towards them) and the head when face down (pushing up). The lying world pose is snapshot and re-expressed under the moved root, the mode becomes Kinematic, and for `blend_seconds` the bone Transforms and the kinematic bodies follow a smoothstep blend from that snapshot to the animated pose (position lerp, rotation slerp, parent-local). The final frame writes the animated pose exactly and then the animation owns the bones. Setting a non-kinematic mode during the blend cancels it. `RagdollState::getting_up` and `get_up_progress` report it. The caller plays the matching get-up clip in the same frame; VICTUS does not ship get-up clips.
- **Alternatives:** Snap to the animation (visible pop, the problem being fixed); move the root continuously during simulation (a separate root/capsule follow feature; still needed for controllers, but the get-up placement is the same calculation done once); match the lying pose against a library of get-up clip first frames and pick the closest (better for curled-up poses, needs authored clips and a pose-distance metric; can be layered on `face_up`); powered recovery that balances the body up physically (active ragdoll; much harder, out of scope).
- **Evidence:** `victus_physics_tests`: 16-bone humanoid knocked back (+Z) and forward (-Z) onto a ground box: `face_up` matches the fall, root within 5 cm of the hips (XZ) and on the ground, facing within ~45 deg of the expected direction, first blended frame within 6 cm of the lying bones, progress > 0.4 halfway, final local poses equal the animated pose (< 1 mm, rotation dot > 0.9999), hips 1 m above the ground, raycasts hit the standing kinematic bodies; rejected for kinematic/no ragdoll; a knock-down during the blend cancels it. `victus_script_tests` (binding, script API 1.1) and `victus_editor_tests` (Ragdoll Lab: Orion falls, Get Up raises the head more than 0.5 m).
- **Consequences:** Script API 1.1 (adds `Entity.ragdoll_get_up`; `ragdoll_state` gains two fields). The blend is linear in parent-local space, so with a long blend feet can slide or dip slightly into the ground; 0.2-0.5 s with a get-up clip hides this. A character lying on its side picks face up/down by the sign of the front's vertical component only.

### ADR-0159: Weighted bone masks on animation layers

- **Status:** Accepted (2026-11-21).
- **Context:** Layer masks (ADR-0074) were binary: a bone was inside a layer at its full weight or outside it. An upper-body aim or shoot layer then either twists the hips with the chest or snaps at one spine joint; production rigs spread the motion over several joints (Unreal's per-bone blend depth in Layered Blend per Bone, Unity's Avatar masks combined with layer weights, Godot's per-bone blend filters).
- **Decision:** `ControllerLayer::mask_weights`, JSON `"mask_weights": { "<node>": 0..1 }` (ordered, round-trips). A node's influence is decided by its nearest listed ancestor (or itself) across `mask` (1), `exclude` (0) and `mask_weights` (the value); a name may be in only one list (parse error otherwise). Without a `mask`, weighted names act as the mask (unlisted nodes are outside), so an aim layer needs only the weights. The per-node influence (already a float) multiplies the layer weight for override blends and scales the delta for additive ones. The Studio Animation window gains a Layers section (state, fade, weight slider via `Editor::set_animation_layer_weight`, mask entries with weight bars) and `animation_debug_lines` reports layers.
- **Alternatives:** Unreal-style blend depth (weight falls off by hierarchy distance; less explicit, hard to author for branching chains); a separate mask asset shared by layers (useful for reuse, not needed for the first step); per-bone curves over time (a sync/curve feature, not a mask).
- **Evidence:** `victus_animation_tests` "weighted masks": Spine 0.25 gives 1 + 0.25 x 4 = 2 under Aim, descendants inherit, layer weight 0.5 halves it, mixed mask/exclude cases, additive scaling (+2 of +4), round-trip and three parse errors. `victus_editor_tests` Animation window: a layered controller on the 3D template robot shows `layer Upper override state Wave weight 1.00 nodes N>0`, the slider path sets 0.50.
- **Consequences:** Script API unchanged. Masks are still resolved by node name per model, so the same controller can drive differently named rigs only through retargeting.

### ADR-0160: Synced animation layers follow the base layer's phase

- **Status:** Accepted (2026-11-21).
- **Context:** Each layer advanced its own playback clock. An upper-body cycle authored to match the walk (limping, carrying, injured arm swing) drifted out of step as soon as the base blend space changed speed or its clips had different lengths. Unreal solves this with sync groups/markers, Unity with synced layers; both keep follower cycles at the leader's phase.
- **Decision:** `ControllerLayer::sync` (JSON `"sync": true`). After the layer advances, the playback of its current (and fading-out) state, when that state loops, is set to the base layer's current normalized time (and the previous value, so exit-time crossings behave like the base's). A transition into a looping state of a synced layer enters at the base phase instead of `offset`. One-shot layer states (shoot, wave) keep their own clock. Studio's Layers section marks synced layers.
- **Alternatives:** Sync markers (foot-down events in clips; exact for clips with different step timing, needs marker authoring and import; a later step); syncing to an arbitrary named layer (no request yet); speed-matching instead of phase-matching (keeps the drift).
- **Evidence:** `victus_animation_tests` "synced layer": base at 2 cycles/s, 4 s layer clip: synced layer normalized time equals the base's 0.4 after 0.2 s and the masked bone samples 0.4 x 8 = 3.2; unsynced it is 0.05 and 0.4; round-trip and a type error.
- **Consequences:** Phase matching assumes the layer clip's cycle is authored to match the base cycle; with blend spaces whose clips have different contact timing, sync markers are still needed.

### ADR-0161: Cone joint limits for FABRIK chains

- **Status:** Accepted (2026-11-21).
- **Context:** The FABRIK chain solver (ADR-0073) kept bone lengths but allowed any angle, so a tail, spine or tentacle reaching for a target behind its root folded back through itself. FABRIK's authors describe joint constraints as a reorientation of each bone inside a cone around the previous one during the forward pass (Aristidou & Lasenby 2011, section 4).
- **Decision:** `solve_fabrik(..., max_bend)` and `IKConstraint::max_bend` (degrees, default 180 = free, serialized and shown in the inspector). In the forward pass (and when straightening toward an unreachable target), each bone direction is turned back into the cone of `max_bend` around the previous bone; the first bone uses its input (animated) direction. Iteration stops early when a limit holds the chain still (error change below 1 % of the tolerance). One symmetric cone per chain; no per-joint or twist limits.
- **Alternatives:** Per-joint elliptical cones and twist limits (needed for shoulders and hips; more authoring, a later step); CCD (handles limits more naturally but converges unevenly and favours the end joints); Jacobian/damped least squares (smooth, but iterative matrix work per frame for every chain).
- **Evidence:** `victus_animation_tests` "FABRIK joint limits": 5-joint chain, 20 deg limit, four targets including one behind the root and one out of reach: every bend <= 20 deg (+1e-3 rad), lengths kept, root fixed, never closer than the free chain; an allowed target ends within 5 mm after 30 iterations (measured 1.7 mm; the free chain reaches 0.1 mm); 180 deg equals the unlimited result; an `IKConstraint` tail with `max_bend` 25 and a target behind it keeps every world-space bend within 25 deg.
- **Consequences:** Limited chains need more iterations for the same accuracy. Two-bone and look-at solvers are unchanged (two-bone bends in the pole plane; look-at has `max_angle`).

### ADR-0162: Retained instance groups with cluster culling (GAP-08, slice 1)

- **Status:** Accepted (2026-11-21).
- **Context:** `SceneRenderer` is immediate-mode: every frame each copy of a static mesh is submitted, its world bounds transformed, LOD picked, tested against the main frustum and every shadow cascade, sorted, and its 112-byte instance data rebuilt and uploaded once per pass that draws it. A city (thousands of buildings, props, lamp posts, parked cars) pays this per copy per frame on a phone CPU. Unity's GPU Resident Drawer keeps instance data resident and draws through BatchRendererGroup (https://docs.unity3d.com/6/Documentation/Manual/urp/reduce-rendering-work-on-cpu.html); Unreal's instanced static meshes keep per-instance data on the component (https://dev.epicgames.com/documentation/en-us/unreal-engine/instanced-static-mesh-component-in-unreal-engine). Gap register: GAP-08 in `docs/audits/ENGINE_LANDSCAPE_AND_GAP_AUDIT.md`.
- **Decision:** `SceneRenderer::create_instance_group({mesh, material, models, lightmap_offsets, cluster_size=64})` sorts the copies along a 30-bit Morton curve of their bounds centres, splits them into clusters, and writes their instance data into one vertex buffer uploaded on the next render. `submit_instance_group(id)` adds one draw per cluster carrying the cluster bounds and its largest-scale copy; the existing visibility, cascade, receiver-culling, probe, LOD, rain and local-shadow paths treat it as one object. Batches gained a `buffer` field: a cluster batch binds the group buffer at its first instance (works on GLES 3.0, which has no base instance), and neighbouring visible clusters merge into one draw. Group clusters sort after per-frame draws so GPU occlusion culling keeps its invariant (per-frame batches own instances [0, n) of the frame buffer); group batches are not occlusion culled. Ids are slot + 16-bit generation; stale ids are ignored. Invalid meshes, empty or non-finite transforms and mismatched lightmap offsets are rejected.
- **Alternatives:** (1) GPU compute culling writing indirect arguments for every instance — the best cull granularity, but compute is absent on the GLES 3.0 path that entry phones fall back to, and SDL_GPU indirect draws cannot set first-instance (see the occlusion pass comment), so it needs per-batch survivor compaction; kept as slice 2 on Vulkan. (2) Caching the per-frame instance buffer when submissions do not change — fragile, still pays per-copy culling and sorting. (3) Static mesh merging — removes per-copy culling and LOD entirely and multiplies memory.
- **Evidence:** `victus_gpu_tests` "gpu instance group" (3 cases, 62 assertions, lavapipe): 400 cubes as a group match `submit_instances` within 2/255 with and without GPU occlusion culling and SSAO pre-pass, the second frame is bit-identical, fewer than 8 per-frame instances uploaded (the ground plane) versus more than 400; a narrow camera over a 4,096-copy grid sees under a quarter of its 64 clusters with zero per-frame uploads; validation, stale ids and double destroy. Full `victus_gpu_tests` 205/205. `victus_bench_render` (Release, GCC, lavapipe, 2 vCPU), 16,384 cubes, Low tier, 320x180: CPU time of begin + submit + render recording 6.83 ms per frame per-frame versus 0.43 ms retained (mean of 18 frames each); instance data uploaded 23,120 versus 0; 210 of 256 clusters visible drawing 13,440 copies versus 12,790 individually visible copies (5 % more vertex work); 11 main and 17 shadow batches versus 1 and 1; whole frame 169.3 ms versus 168.6 ms p50 because lavapipe rasterisation dominates; group creation 4.2 ms.
- **Consequences:** Copies in a visible cluster are drawn even when off-screen; one LOD per cluster; no motion vectors (static only). Changing a copy means recreating the group. Groups belong to one renderer and are lost with it (device-loss recovery recreates the renderer, so owners must recreate their groups). No real-GPU or phone measurement yet.

### ADR-0163: Foot placement and foot locking

- **Status:** Accepted (2026-11-21).
- **Context:** Animated characters played their clips as authored for flat ground: on slopes, stairs and kerbs one foot floated and the other sank into the floor, and every speed/blend mismatch made planted feet slide (the showcase blueprint rejects foot sliding). Scripts could cast rays and set IK targets by hand, but every project had to rewrite the same logic and it ran after the pose, one frame late.
- **Decision:** `FootPlacement` on the character root and `FootContact` on each foot (each foot also carries a TwoBone `IKConstraint` without a target entity). Every animation update, between sampling and IK, each foot casts a ray from `probe_up` above to `probe_down` below its animated position through an `AnimationSettings::ground` probe (`runtime::physics_ground_probe` adapts the physics world and ignores the character's own bodies). The foot keeps the height the animation gives it above the root, measured from the ground under it; the pelvis drops by the largest downward correction (capped by `max_pelvis_drop`); corrections are smoothed exponentially (`smoothing`). A foot slower than `lock_speed` within `lock_height` of its rest height is pinned in XZ where it planted until it lifts or drifts `release_distance` away; it relocks only after its lock weight has faded to zero. After IK the foot tilts to the ground normal, limited by `max_slope`. Without a probe the IK targets equal the animated feet, so edit-mode previews are unchanged. `make_humanoid_foot_placement` sets up a biped in one call (Studio card and command palette); `foot_placement_lines` feeds the View > IK and Foot Placement overlay.
- **Alternatives:** A script library (one frame late, duplicated per project); full-body IK with a pelvis solve (better for big height differences, much larger); heel and toe rays per foot (better on edges of steps; a later step); sync markers to decide plant phases from the clip (needs marker authoring and import; still planned).
- **Evidence:** `victus_animation_tests` foot placement cases: step and hole under each foot with the pelvis dropping by the lower one and capped; procedural rigs not drifting over 300 frames and smoothing converging monotonically; tilt to a 20 degree slope and capped at `max_slope`; a slow planted foot staying within a millimetre while the root moves, then releasing past `release_distance`; humanoid setup on a 16-bone rig (2 feet, pelvis Hips) and clean removal; misconfigured feet counted as invalid and components round-tripping through the scene format; the physics probe planting feet on a box while ignoring the character's capsule. `victus_editor_tests` "studio feet": Add Foot Placement on the template Robot (2 feet), undo/redo, locking toggle, overlay lines in edit and play.
- **Consequences:** Script API unchanged (components are reflected, so scripts can edit fields). Ground is measured along world up only; one ray per foot; feet need a two-bone chain; locking uses the animated world speed of the foot, so root motion that teleports the root is seen as fast movement. Runtime now depends on Physics (it already linked it through the player).

### ADR-0164: Foliage draws from cached instance groups with per-cluster distance limits (GAP-08, slice 2)

- **Status:** Accepted (2026-11-21).
- **Context:** Scattered foliage (ADR-0150) rebuilt every copy's world matrix, tested its distance against the draw range and shadow fraction, and handed the list to the per-frame instance path every frame; KNOWN_LIMITATIONS recorded it as "culled and LOD-selected per instance on the CPU every frame". ADR-0162 added retained groups but nobody used them, and their owner needs to know when to rebuild.
- **Decision:** `SceneRenderer::cached_instance_group(key, revision, mesh, material, build, cluster_size)` keeps groups by caller key and rebuilds with `build` only when the revision, mesh, material or cluster size changes; groups not requested for 120 `begin()` calls are released, so device-loss recovery (a new renderer) simply rebuilds them. `submit_instance_group(id, {max_distance, shadow_distance})` skips clusters whose nearest point is beyond `max_distance` and draws those beyond `shadow_distance` without shadows, and returns the copies submitted. `extract_scene` submits each foliage entity and mesh as one cached group (clusters of 32), keyed by entity and mesh, with a revision hashing the scatter settings, every chunk's build revision, the terrain transform and the mesh bounds (a hot-reloaded mesh at the same address rebuilds).
- **Alternatives:** One group per terrain chunk (cheaper repaint rebuilds but more, shorter draw runs); keeping per-instance distance tests on the CPU with a persistent buffer of survivors (exact edge, but per-copy work again); GPU compute selection (slice 3, Vulkan only).
- **Evidence:** `victus_gpu_tests` "gpu: foliage draws its mesh renderer..." (lavapipe, Release, 2 vCPU), dense scatter of 25,872 copies, steady state over 10 frames with one renderer: `extract_scene` 1.67 ms → 0.07 ms and `render()` recording 2.69 ms → 0.44 ms per frame (three runs each: 1.65/1.72/1.67 and 2.68/2.74/2.66 before; 0.07/0.07/0.08 and 0.45/0.41/0.47 after); per-frame instance uploads 5,394 → 4 (terrain). Main batches 5 → 19 for the same view (frustum-culled clusters split merged runs). With a short range on the 1,609-copy layer (camera 12 m above, 15 m range halved) 480 copies draw instead of 263, because a cluster within range draws all of its copies.
- **Consequences:** The draw-distance and shadow edges are cluster-granular: up to one cluster (32 copies, a few metres) beyond the per-instance edge, which shows most when the range is short compared with the cluster size. More draw calls (one per visible run). Painting a foliage chunk rebuilds the entity's whole group (one pass over its copies).

### ADR-0165: Ordered, rate-limited systems and simulation LOD tiers (GAP-09)

- **Status:** Accepted (2026-11-21).
- **Context:** `gameplay::Simulation` ran a flat list of systems in four phases in registration order; every system ran every pass and every agent updated every frame. A city with thousands of pedestrians and vehicles cannot afford full-rate behaviour trees and animation for agents a kilometre away, but they must keep living ("whether you are looking or not"). Unreal Mass groups stateless processors into tick phases with declared ordering and drives detail from LOD/significance (https://dev.epicgames.com/documentation/en-us/unreal-engine/overview-of-mass-entity-in-unreal-engine?application_version=5.0); Unity Entities orders systems with `UpdateBefore`/`UpdateAfter` attributes (https://docs.unity3d.com/Packages/com.unity.entities@1.0/manual/systems-update-order.html). Gap register: GAP-09 in `docs/audits/ENGINE_LANDSCAPE_AND_GAP_AUDIT.md`.
- **Decision:** (1) `add_system(name, phase, fn, SystemOptions{after, before, interval, offset})`; the two-argument form is unchanged. Within a phase each system is placed in registration order immediately after the systems it must follow (a depth-first stable topological order, so a constraint moves as few systems as possible). Cycles keep registration order for their members and dependents and are reported by `schedule_diagnostics()`, as are names not registered in the same phase (optional modules); the player logs them at start-up. `interval` runs a system every Nth pass of its phase with the summed delta of skipped passes; `offset` staggers systems sharing an interval. (2) `SimulationLod` (per entity: `bias`, `always_full`) and `SimulationLodSource` (`radius_scale`, `enabled`) components, reflected and serialized; scene resource `SimulationLodSettings` (tier distances 30/80/200 m, intervals 1/2/4/8 frames, 10 % hysteresis, primary-camera fallback). The built-in `simlod.assign` PreUpdate system puts each entity in a tier by distance to the nearest source, decides whether it is due this frame (staggered by a hash of the entity index), and accumulates its delta so a due entity simulates exactly the time since its last update. `simulation_lod_tick(component, dt)` returns `{due, dt}`; entities without the component are always due with the frame delta. Consumers in this change: AI behaviour trees (`AiStats::lod_skipped`), animators (`AnimationStats::lod_skipped`, skipped animators keep their pose), and the built-in Rotator and Oscillator. Player profile counters `sim.lod_entities`, `sim.lod_due`, `sim.lod_tier0..3`.
- **Alternatives:** (1) Per-system LOD buckets (each processor keeps its own entity lists per tier): finer control but every system duplicates the bucketing; one shared assignment per frame is cheaper and keeps consumers consistent. (2) A dependency graph executing independent systems in parallel on the job system: needs declared read/write sets for every existing system, which the 35 current registrations do not have; ordering constraints are the prerequisite and parallel phases can follow. (3) Time-sliced budgets (update as many far agents as fit in N ms): adaptive but nondeterministic; fixed intervals keep replays and lockstep tests deterministic.
- **Evidence:** `victus_gameplay_tests` (9 cases, 370 assertions, Release, GCC 15.2, 2 vCPU): ordering with after/before and an unrelated phase, cycle reporting, interval systems with offsets accounting for every frame, tier boundaries and hysteresis, 128 agents with per-frame due counts between 64 and 88 (64 near + far staggered over 8 frames) and per-entity simulated time equal to wall time after a flush, camera fallback, source radius scale, bias, always_full, no accumulation while paused, a far Rotator turning by the same total angle as a near one, round-trip through the scene format; `simlod.assign` for 20,000 agents in 0.37 ms per frame. `victus_ai_tests` new case: a far behaviour tree skips most frames yet finishes a 1 s wait no more than one interval (8 frames) after the near one.
- **Consequences:** Far agents react up to one interval late (8 frames, 133 ms at 60 Hz by default). Tiers use last frame's world transforms. IK and foot placement still run every frame on skipped animators' held poses. Physics (FixedUpdate) and scripts do not follow LOD yet; scripts can read the components' fields through reflection. Distance is to the nearest source only; no screen-size or visibility term yet (A.E.G.I.S. significance can feed `bias` later).

### ADR-0166: Wheeled vehicles on Jolt's vehicle constraint (GAP-24)

- **Status:** Accepted (2026-11-21).
- **Context:** VICTUS had no vehicle physics; the template's Special Ops Mule moves kinematically. The city showcase needs a drivable player car with suspension, steering, a gearbox and brakes. Unreal ships Chaos Vehicles (https://dev.epicgames.com/documentation/en-us/unreal-engine/how-to-set-up-vehicles-in-unreal-engine), Unity has `WheelCollider` (https://docs.unity3d.com/Manual/class-WheelCollider.html) and Godot `VehicleBody3D`/`VehicleWheel3D` (https://docs.godotengine.org/en/stable/classes/class_vehiclebody3d.html). Jolt, already the 3D backend (ADR-0009), has `VehicleConstraint` with a `WheeledVehicleController` (engine, automatic transmission, differentials, anti-roll bars, Pacejka-style friction curves) (https://jrouwe.github.io/JoltPhysics/class_vehicle_constraint.html). Gap register: GAP-24.
- **Decision:** `VehicleComponent` ("Vehicle": engine torque, rpm range, shift points, differential ratio, limited-slip ratio, pitch/roll limit, anti-roll stiffness, `player_input`) on an entity with a dynamic `RigidBody` and `Collider` (the chassis), and `VehicleWheelComponent` ("VehicleWheel": radius, width, suspension length and travel, spring frequency and damping, maximum steering angle, driven, brake and handbrake torque, grip) on its direct children, mirroring Godot's body/wheel split. The chassis frame is +Z forward, +Y up (the glTF convention); each wheel's authored position is its centre at full droop. The Jolt backend builds one `VehicleConstraint` per chassis: wheels sharing a Z within 10 cm form an axle with an anti-roll bar, driven wheels on an axle share a limited-slip differential and the engine torque is split evenly across differentials; wheels are tested with a cylinder cast on the chassis' object layer. The constraint is rebuilt when either component changes or the chassis body is rebuilt (authored rest positions are kept, because the simulation writes the wheel Transforms). After each step the wheels' world poses (suspension, steering, spin about local X) are written back. API: `PhysicsWorld::set_vehicle_input(e, {forward, steer, brake, handbrake})` (persistent, clamped), `vehicle_input(e)`, `vehicle_state(e)` (`valid`, forward `speed`, `engine_rpm`, `gear`, `wheels_in_contact`, per-wheel contact/suspension/steer/rpm, `error`). `player_input` vehicles are driven by the PreUpdate system `physics.vehicle_input` through `vehicle_input_from` (W/S/A/D, arrows, Space, gamepad triggers, left stick and South; pressing against the direction of travel brakes before reversing), honouring `InputRouting` for networked sessions.
- **Alternatives:** (1) Raycast-suspension vehicles written in VICTUS (springs and friction forces applied to a rigid body): small and backend-neutral, but it would duplicate Jolt's tested tyre model, transmission and differentials. (2) Wheels as separate rigid bodies on hinge joints: physically literal but unstable at speed and expensive; every engine above uses a constraint or cast model. (3) A single "car" component with a fixed four-wheel layout: simpler to author but excludes motorbikes, trucks and six-wheelers; child wheels cost one extra entity each and match imported car models, whose wheels are usually separate nodes.
- **Evidence:** `victus_physics_tests -tc="vehicle*"`: the AWD car reaches 20.59 m/s after 5 s of full throttle (gear 2, 4,102 rpm); a 500 N·m RWD car stays in gear 1 at 6,000 rpm / 16.7 m/s because Jolt holds the gear while a driven wheel slips; the car settles with 4 wheels in contact (wheel centre 0.35 m, chassis 0.505 m).
- **Consequences:** Only wheeled vehicles (no tracked vehicles or motorcycles with lean control yet; Jolt has both controllers). 2D physics has no vehicles. The wheel mesh must turn about its local X axis. Wheels are cast against the chassis' collision layer mask. Vehicles do not follow simulation LOD; distant traffic is meant to use kinematic lane following (GAP-22). No Studio vehicle wizard yet.

### ADR-0167: Lane-graph traffic with signals and IDM agents (GAP-22)

- **Status:** Accepted (2026-11-21).
- **Context:** A city needs ambient vehicles that follow roads, queue, obey lights and turn at junctions, in the thousands. Unreal's City Sample does this with ZoneGraph lanes (https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Plugins/ZoneGraph, `UZoneGraphSubsystem` lane queries) and Mass traffic; Unity and Godot ship nothing comparable in-engine. Car following is a solved modelling problem: the Intelligent Driver Model (Treiber, Hennecke and Helbing, Phys. Rev. E 62, 1805, 2000, https://doi.org/10.1103/PhysRevE.62.1805; summary https://en.wikipedia.org/wiki/Intelligent_driver_model) is collision-free with a few parameters. Physics vehicles (ADR-0166) are too expensive for background traffic. Gap register: GAP-22.
- **Decision:** New layer-5 module `engine/traffic`. A `RoadNetwork` (nodes and two-way or one-way roads with lane counts, lane width and speed limit; JSON `.vroads`, `"format": "victus.roads"`, version 1; `grid_network` generator) is compiled by `build_lane_graph` into a `LaneGraph`: straight driving lanes offset to the right (or left with `left_hand`) and trimmed by a per-node clearance radius, cubic-Bezier connector lanes from every arriving lane to the leaving lanes of every other road (lane i to lane min(i, n-1); U-turns only at dead ends), connector speed capped by curvature (3 m/s^2 lateral), and a split-phase `Signal` at every node with 3+ roads (each approach green, amber, all-red in turn; deterministic offsets). `TrafficAgent` entities are kinematic: per frame the system snapshots lane occupancy, finds the nearest obstacle (vehicle ahead on the lane or the lanes after it, a red light or an amber one the car can stop for, or a car nearer a merge), applies IDM acceleration a[1-(v/v0)^4-(s*/s)^2] with v0 limited by the lane and the braking distance to a slower next lane, integrates in sub-steps of at most 0.1 s, picks the next lane from a per-agent hash, and writes `Transform`. Agents honour simulation LOD (ADR-0165). The authored `TrafficNetwork` component builds a grid or loads a `.vroads` file when play starts and spawns agents, copying its first child as the vehicle template. Registered as `traffic.update` (Update) in the player and Studio play mode.
- **Alternatives:** (1) Agents on the Recast crowd (navigation module): crowd steering does not keep lanes, signals or headway and was measured at about 1 ms per 128 agents (STATUS slice 16). (2) Physics vehicles driven by an AI controller: realistic but costs a Jolt constraint per car; kept for the player and nearby hero cars. (3) Cellular-automaton traffic (Nagel-Schreckenberg): cheaper, but discrete cells look jerky at street level.
- **Evidence:** `victus_traffic_tests` (see STATUS.md 2026-11-21): a lone car reaches the 13.9 m/s limit and U-turns at a dead end; 120 cars on a 4x4 grid over 180 s never come closer than 1.99 m on a lane, up to 32 wait at lights at once, all keep moving and two runs are bit-identical; 2,000 agents on a 10x10 two-lane grid update in 0.42 ms per frame (Release, 2 vCPU).
- **Consequences:** No lane changes on multi-lane roads (a car stays in its lane index through junctions), no protected turn phases (split phase only, so throughput at busy crossings is low), no conflict checks between crossing paths beyond merges (the all-red interval clears the box), no pedestrians or crossings, no route planning to a destination, no physics interaction with the player car (cars do not react to bodies), graph lives in the TrafficNetwork entity's local space, and no Studio road editor or graph overlay yet.

### ADR-0168: Tiled navmesh with per-tile incremental rebuilds (GAP-23)

- **Status:** Accepted (2026-11-21).
- **Context:** The navmesh was one Recast tile. Levels above 4,096 x 4,096 voxels got coarser voxels (losing doorways), the whole mesh was rebuilt whenever any static collider moved, and the build ran on one thread. Unreal builds navmesh in tiles and regenerates only dirty tiles at run time (https://dev.epicgames.com/documentation/unreal-engine/optimizing-navigation-mesh-generation-speed-in-unreal-engine?lang=en-US, world-partitioned navmesh: https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partitioned-navigation-mesh); Unity's NavMesh and Godot also tile. Detour supports multi-tile meshes with `init(dtNavMeshParams)`, `addTile`, `removeTile` and `getTileRefAt` (https://recastnav.com/classdtNavMesh.html), shown in RecastDemo's `Sample_TileMesh.cpp` (https://github.com/recastnavigation/recastnavigation/blob/main/RecastDemo/Source/Sample_TileMesh.cpp). Gap register: GAP-23.
- **Decision:** `NavMeshSurfaceComponent::tile_size` (metres; 0 = automatic). Automatic mode keeps the existing single-tile path when the level has at most 1,048,576 voxel columns and otherwise tiles at 256 voxels per side; a positive `tile_size` always tiles (32 to 1,024 voxels). The tile grid origin is snapped to multiples of the tile size, and tiles double in size while the grid exceeds 4,096 tiles (32-bit poly refs: tile plus polygon bits must fit in 22). Tiled builds keep the authored voxel size up to 65,536 voxels per side. The gather records each collider and height field as a source with bounds and an FNV-1a hash of its vertices; each tile hashes the surface settings and the sources overlapping it (with the `agent radius + 3` voxel border). When the grid is unchanged, only tiles whose hash changed are cooked and swapped into the live mesh with `removeTile`/`addTile`, and crowd agents are re-registered on the patched mesh; otherwise a fresh multi-tile mesh is created. Triangles are bucketed per tile by their bounds, and tiles are cooked by a pool of up to `NavigationSettings::build_threads` (0 = hardware threads, at most 8) workers pulling from an atomic counter; the async build path (ADR-0119) runs the same job off the main thread. Queries get 16,384 search nodes on tiled meshes. `NavStats::tiles` and `tiles_rebuilt` report the live tile count and the tiles cooked by the last build.
- **Alternatives:** (1) DetourTileCache with compressed layers and temporary obstacles: carving cylinders and boxes is cheaper than re-cooking a tile, but it needs a second build pipeline and only supports simple obstacle shapes; tile hashes already confine general geometry changes. (2) Keep single tile and only coarsen: loses narrow passages on large maps. (3) Per-streaming-cell navmeshes (Unreal world partition): needs cross-cell tile ownership; left as the next step on this grid.
- **Evidence:** `victus_navigation_tests` (13 cases, 613 assertions, Release, GCC 15.2, 2 vCPU): a 20 m arena forced to 6 m tiles routes through the same gap as the single-tile mesh within 3 m of length; a 200 m x 200 m level with nine walls builds 36 tiles, a 254.6 m diagonal path across tile borders matches the straight line within 3 %, walls bend paths; adding a 2 m crate re-cooks 1 tile and paths go around it; an agent keeps walking across tile borders through an incremental rebuild and arrives. Timings over three runs: full tiled build 256-268 ms, one-crate rebuild 19.1-19.8 ms; the same level as a single tile (threshold disabled): 647 ms build, 688 ms rebuild.
- **Consequences:** The geometry gather and change signature still visit every collider each check; tiles are not streamed with world cells; kinematic obstacles re-cook their tiles (no TileCache carving); agents are re-registered after every incremental rebuild, which resets their corridors (they replan the same frame). Navmesh polygons can differ slightly at tile borders from a single-tile build.

### ADR-0169: UI widgets, text input and rich text (GAP-29, slice 1)

- **Status:** Accepted (2026-11-21).
- **Context:** In-game UI had panels, images, text, buttons, layouts and scroll views, but no value widgets, no text entry and single-style text. Unity UI Toolkit ships `Slider`, `Toggle`, `TextField` and `ProgressBar` controls (https://docs.unity.com/en-us/engine/7000.0/manual/uitoolkits/uielements/uie-element-ref, https://docs.unity.com/en-us/engine/6000.7/script-reference/unityengine/uielements/slider, https://docs.unity.com/en-us/engine/6000.6/script-reference/unityengine/uielements/textfield) and TextMesh Pro rich text tags (https://docs.unity3d.com/Packages/com.unity.textmeshpro@4.0/manual/RichTextSupportedTags.html); Unreal UMG has Slider, CheckBox, EditableText and ProgressBar widgets (https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/EditableText?application_version=5.2). Gap register: GAP-29.
- **Decision:** Four reflected components in `engine/gameui`: `UiSlider` (min/max/step snapping, horizontal or vertical, drag captures the pointer until release, Left/Right or A/D step the focused slider, a slider press never starts a scroll drag), `UiToggle` (click or Enter flips it), `UiTextInput` (single line; click or Enter starts editing, platform UTF-8 text is inserted at the caret, Backspace/Delete/Left/Right/Home/End move by code point, Enter submits, Escape, clicking elsewhere or hiding the field ends editing, `max_length` in code points, password masking, caret blink every 30 updates, the view scrolls to keep the caret visible) and `UiProgressBar`. Value changes and submits are `UiEvent`s with `kind` Changed/Submitted plus `value` and `text`, delivered to Luau `on_value_changed(widget, action, value)` and `on_submit(widget, action, text)` on the widget or any ancestor, like `on_click`. Entity `ui_value()`/`set_ui_value(v)` read and write any widget. `gameplay::InputSource::text_input()` carries typed text; the player turns SDL text input on only while a field is edited and does not quit on Escape then. `UiText::rich` parses `<b>`, `<color=#rrggbb[aa]|name>` and their closing tags into runs (unknown tags stay literal); the renderer lays runs out word by word with the Medium and Bold fonts and wraps them.
- **Alternatives:** (1) Retained widget tree separate from the ECS (UMG/UI Toolkit style): duplicates layout and serialization already on components. (2) Immediate-mode Dear ImGui widgets in games: not themeable, no scene serialization, no gamepad focus model. (3) Full TextMesh Pro tag set (size, sprites, links): left for later; bold and colour cover HUD emphasis.
- **Evidence:** `victus_gameui_tests` 15 cases / 301 assertions (slider drag, snap, keyboard step and change events; toggles, progress bars, event routing; text field caret edits with multi-byte text, submit, cancel, limits; rich-text run parsing); `victus_gpu_tests` "gpu ui: widgets, text field caret and rich text runs draw" (slider fill and handle, toggle track, red and white rich-text runs, caret pixels, image inspected); `victus_script_tests` "script: UI widgets report on_value_changed and on_submit" (16 assertions, real clicks and typed text). Benchmark in STATUS.md.
- **Consequences:** No text selection, clipboard, multi-line fields, IME candidate window placement or key repeat for Backspace; Studio play mode does not enable platform text input; the UI is still authored in the Inspector, not a visual canvas (next GAP-29 slice).

### ADR-0170: Surface shader vertex functions (GAP-17, slice 1)

- **Status:** Accepted (2026-11-21).
- **Context:** `.vshader` surface shaders (ADR-0118) only ran per pixel, so wind on foliage, waving flags, water swell, vertex animation and pulsing props were impossible without engine changes. Godot spatial shaders take an optional `vertex()` function that edits `VERTEX`, `NORMAL`, `UV` and `COLOR` before projection (https://docs.godotengine.org/en/stable/tutorials/shaders/shader_reference/spatial_shader.html); Unreal materials have World Position Offset, which also moves the mesh in its shadow depth passes and does not grow culling bounds unless "Max World Position Offset Displacement" is set (https://dev.epicgames.com/documentation/en-us/unreal-engine/material-inputs?application_version=4.27, https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-material-properties?application_version=5.7); Unity Shader Graph has a vertex context with Position/Normal/Tangent blocks. Gap register: GAP-17.
- **Decision:** A `.vshader` may define `void vertex(VertexInput i, inout Vertex v)` next to, or instead of, `surface()`. `VertexInput` has the object-space `position` and `normal` (after skinning), `uv`, `color`, `object_origin`, `time`, `shadow` (true while drawing shadow maps) and the material's four `params`; `Vertex` holds `world_position`, `normal`, `uv` and `color`, prefilled with the built-in transform, and is used as written. The renderer embeds a GLSL template (`engine/render/shaders/templates/surface_vertex.glsl`) and compiles five variants per shader at first use (static, skinned, lightmapped, shadow, skinned shadow) with glslang/SPIRV-Cross; the fragment build strips the vertex function (keeping line numbers) and the vertex build strips `surface()`, so errors point at the user's line. Vertex uniforms use a second slot `VertexMaterial { time; params[4] }`. A material with a vertex stage gets its own forward pipeline and its own shadow pipelines (sun cascades, local lights, rain occlusion) keyed by shader, skinning and alpha cut-out; shadow batches only merge draws with the same stage. Vertex-only shaders use the built-in surface. `compile_surface_shader` (used by Studio, `victus check` and `victus export`) also compiles the static vertex variant and refuses extra resources (more than two uniform blocks, extra samplers).
- **Alternatives:** (1) A free-form vertex shader file per material: full control but users would have to re-implement skinning, lightmap uvs, instancing and the shadow variants; the function hook keeps those in the engine. (2) Displacement only along the normal (one float output like Unity's terrain displacement): too narrow for wind or vertex animation. (3) Running the vertex function in the depth prepass and motion-vector pass too: correct for SSAO/TAA but doubles the variant count; deferred (see consequences).
- **Evidence:** `victus_gpu_tests` "gpu: surface shader vertex functions move geometry in the main and shadow passes" (lavapipe): function detection ignores comments, prototypes and longer names; stripping keeps line counts; a vertex-only shader compiles; an error is reported at `wave.vshader:3`; an extra sampler is refused; a 20 m plane moved 10 m by `params[0].x` covers only one half of the view; a cube whose shadow-pass copy is moved 2 m (`if (i.shadow)`) casts its shadow beside itself (floor red at that spot 237 with the shadow under the cube, 175 with it moved; images inspected).
- **Consequences:** Draws with a vertex stage skip the depth prepass and motion vectors, so they get no SSAO and TAA reprojects them as static (superseded by ADR-0244); culling bounds are not grown by the offset (keep offsets small or enlarge the mesh bounds); vertex functions cannot sample textures yet; custom textures and named uniforms are the next GAP-17 slice.

### ADR-0171: Named parameters and textures in surface shaders (GAP-17, slice 2)

- **Status:** Accepted (2026-11-21).
- **Context:** Surface shaders (ADR-0118, ADR-0170) could only read four anonymous `params[k]` vectors and the material's own four textures, so vertex animation textures, masks, flow maps, interior mapping and detail layers were impossible, and the Material Editor showed meaningless rows. Godot declares material inputs as file-scope `uniform` lines with hints (`source_color`, `hint_range(min, max[, step])`, `hint_default_white`, `hint_default_black`, `hint_normal`) and defaults written after the hint, which the inspector turns into editable parameters (https://docs.godotengine.org/en/stable/tutorials/shaders/shader_reference/shading_language.html); Unity Shader Graph and Unreal material parameters work the same way through named properties. Gap register: GAP-17.
- **Decision:** A `.vshader` may declare `uniform float|vec2|vec3|vec4 name [: hint_range(min,max[,step]) | source_color] [= value];` (up to four, mapped in order onto the material's four parameter slots; `source_color` only on vec3/vec4) and `uniform sampler2D name [: hint_default_white|hint_default_black|hint_normal];` (up to four, one on GLES, whose RHI has 16 texture units per stage). The engine rewrites each declaration in place (line numbers kept): parameters become `#define`s onto the fragment `material.custom[k]` or vertex `vx_material.params[k]` components, textures become layout bindings (fragment set 2 bindings 12+k after the eight PBR samplers, vertex set 0 bindings k), and the light, cluster and probe storage buffers and the skinning palette shift by `VX_CUSTOM_TEXTURES`, so `pbr.frag` and the vertex template stay one source. Both `surface()` and `vertex()` can read them. Materials store `shader_textures` (UUIDs, JSON array omitted when empty) and the number of explicitly set parameter slots; unset slots take the declared default when the material is resolved, and unassigned textures bind white, black or a flat normal. Material keys and batching include the custom textures; shadow passes bind the vertex ones. The Material Editor shows declared parameters by name (colour pickers, range sliders with step snapping, drag fields) and texture slots with drag-and-drop; the raw slots stay under a fold-out. Declaration errors (duplicates, unknown hints, reserved `gl_`/`u_`/`vx_`/`material`/`VICTUS` names, bad defaults, too many) are reported at the user's line.
- **Alternatives:** (1) A side-car JSON parameter schema per shader: two files to keep in sync. (2) A per-material uniform block sized by the shader: more than four parameters, but every material variant would need its own buffer layout and the batching key would grow; four vec4 slots already match the existing material block. (3) Texture arrays for custom textures: one binding, but all layers must share size and format.
- **Evidence:** `victus_gpu_tests` "gpu: surface shader named parameters and textures reach both stages" (lavapipe): parsing of ranges, steps, colours, defaults, splatted `vec2(2)`, line numbers, comment skipping, seven rejected forms; a duplicate reported at `dup.vshader:3`; two textures refused on GLES at `two.vshader:2`, one accepted; four textures used only in `vertex()` compile. A 20 m unlit plane with `tint = vec3(0,0,1)` and a black-default mask renders blue on both halves; with slot 0 set to green and a red texture assigned, the vertex function (`textureLod(mask, vec2(0.5), 0.0).r * 10.0`) moves the plane 10 m so one half shows the clear colour and the other red + green (pixels 0x9f9f9f vs 0xe6ff00 RGB); `shader_textures` round-trips through `.vmat`.
- **Consequences:** Still four parameter slots and no int/bool/array/matrix uniforms; custom textures use the material's sampler (filter/tiling) and are not marked sRGB by a hint (the texture's import setting decides); the GLES limit of one custom texture remains until the GLES RHI gets more units; remaining GAP-17 work is vertex functions in the depth prepass and motion vectors and culling bounds growth.

### ADR-0172: glTF lights and cameras in imported models (GAP-30, slice 1)

- **Status:** Accepted (2026-11-21).
- **Context:** The glTF importer dropped `KHR_lights_punctual` lights and `cameras`, so a lit room or a camera rig authored in Blender arrived dark and without its shots; Unity, Unreal (Interchange) and Godot all import them. The extension defines point/spot intensity in candela and directional in lux, an infinite range when `range` is absent, spot cone defaults 0 and pi/4, emission along local -Z, and light properties unaffected by node scale (https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Khronos/KHR_lights_punctual/README.md). Blender's exporter writes sun strength (W/m²) times 683 and point/spot watts / 4pi times 683 in its default "Standard" mode (https://github.com/KhronosGroup/glTF-Blender-IO/blob/main/addons/io_scene_gltf2/blender/exp/light.py); Godot's importer uses the glTF intensity as its light energy unchanged (https://github.com/godotengine/godot/blob/master/modules/gltf/extensions/gltf_light.cpp). VICTUS light intensities are unitless, with the default sun at 3. Gap register: GAP-30.
- **Decision:** `CookedModel` gains `lights` (`ModelLight`: type, linear colour, intensity, range in metres, cone half-angles) and `cameras` (`ModelCamera`: perspective `yfov`/aspect or orthographic `ymag`, near/far), referenced by `ModelNode::light`/`camera`; cooked format v10, model importer v8. Intensities are multiplied by the new `ModelImportSettings::light_intensity_scale` (default 1/683), which turns a Blender-exported file back into the watt-based numbers the artist typed (sun 3 W/m² -> 3), matching VICTUS's scale; files written unitless use 1. Range and clip planes follow the import scale. `instantiate_model` adds `LightComponent`s (unlimited range becomes `clamp(sqrt(100 x intensity), 1, 1000)` m, where a unit-distance light falls to 1%) and `CameraComponent`s that are never primary, so dropping a model never takes over the view or turns a 3D scene into 2D (VICTUS treats a primary orthographic camera as 2D). `import_lights`/`import_cameras` turn either off. `export_gltf` writes both back (intensity x 683) and re-imports to the same values.
- **Alternatives:** (1) Use intensity as-is like Godot: physically labelled files would arrive 683 times too bright (a 3 W/m² sun at 2049). (2) Physical light units throughout the renderer (lux/candela with camera exposure): the right long-term model, but a renderer-wide change to every light, the sky and exposure; the scale setting keeps that door open. (3) Make the first imported camera primary: surprising when a prop file happens to contain a camera.
- **Evidence:** `victus_asset_tests` "assets: glTF lights and cameras import, round-trip and instantiate": sun 2049 lux -> 3.0, spot 683 cd range 12 at import scale 2 -> 1.0 and 24 m with cones 0.2/0.5 rad, unnamed point -> `light2`, perspective camera near/far scaled to 0.1/500, orthographic `ymag` 4 -> 8 with aspect 2; cooked round trip and an out-of-range light index rejected; settings off import none and round-trip through `.meta` JSON; instantiation yields 3 lights (spot 28.65/11.46 degrees, derived range sqrt(1000)) and 2 non-primary cameras (34.38 degrees, ortho height 16); export then re-import gives the same values.
- **Consequences:** Only the first directional light in a scene drives the sun, as before; area lights, light textures and FBX are not covered (FBX import is the next GAP-30 slice); camera aspect ratio is stored but the view still uses the viewport's; orthographic model cameras only render when made primary in a 2D scene.

### ADR-0173: FBX and OBJ import through ufbx (GAP-30, slice 2)

- **Status:** Accepted (2026-11-21).
- **Context:** Models from Maya, 3ds Max, Cinema 4D, the Unity and Unreal marketplaces and most asset stores arrive as FBX, and simple props as OBJ; VICTUS only read glTF, so users had to round-trip through Blender. Unity and Unreal import FBX directly (Unreal's Interchange and FBX pipelines, Unity's FBX importer); Godot 4.3+ imports FBX natively with ufbx, applying unit conversion to the mesh rather than node scale and folding geometric pivots (https://godotengine.org/article/introducing-the-improved-ufbx-importer-in-godot-4-3/, https://docs.godotengine.org/en/stable/tutorials/assets_pipeline/importing_3d_scenes/available_formats.html). The Autodesk FBX SDK is closed source with a restrictive licence and no static Linux/ARM builds suited to a shipped cooker. ufbx (https://github.com/ufbx/ufbx, v0.23.1, single C file, MIT or public domain) reads binary and ASCII FBX 3000-7700 and OBJ/MTL, is fuzzed upstream, and converts axes, units, pivots, geometric transforms and inherit modes for the caller. Gap register: GAP-30.
- **Decision:** Vendor ufbx v0.23.1 unmodified in `third_party/ufbx` (built as the static C library `victus_ufbx` without VICTUS warning flags, like cgltf) and add `import_fbx` / `import_fbx_memory` in `engine/assets/src/fbx_import.cpp`, producing the same `CookedModel` as glTF. Loading uses target axes +X right, +Y up, +Z back (forward -Z) for the scene, cameras and lights, `target_unit_meters = 1`, space conversion, geometric transforms and pivots folded into geometry and plain TRS nodes (`MODIFY_GEOMETRY`, `ADJUST_TO_PIVOT`, inherit-mode compensation), generated missing normals. External files (OBJ `.mtl`) are opened through a callback that only reads inside the asset directory and records them as dependencies; textures load from embedded content, then the relative path, then the bare file name beside the model or in `textures/`, inside the sandbox only. Meshes are split per material part, triangulated with `ufbx_triangulate_face` and de-duplicated with `ufbx_generate_indices` over the vertex plus its control point, so skin weights and blend shapes stay attached; uv v is flipped to the glTF convention; then the glTF path's tangents, LODs and vertex-cache optimisation run. Materials use ufbx's PBR mapping (base colour x factor, roughness or inverted glossiness, metalness, emission x factor, normal map, opacity as alpha test, double-sided, unlit). Skins take cluster bones and `geometry_to_bone` as inverse bind; vertices without any weight (valid in Maya/Max, where they stay rigid) bind to an extra joint that is the mesh node itself. Blend shape channels become morph targets with their `DeformPercent` animation as a weights channel (0-100 -> 0-1). Animation stacks are baked with `ufbx_bake_anim` (30 Hz resample, key reduction, start trimmed) into translation/rotation/scale channels, skipping constant channels equal to the rest pose. Lights (point, spot, directional; area/volume as point with a warning; FBX full cone angles halved) and cameras (field of view, near/far, orthographic size) map onto ADR-0172's `ModelLight`/`ModelCamera`; FBX light intensity is used as-is (ufbx already divides the stored percentage by 100), so `light_intensity_scale` does not apply. `.fbx`/`.obj` are model assets in the database (importer key stays `gltf` so `.meta` settings are shared), Studio drops of `.obj` copy their `mtllib` and the maps it names into one folder, and models that contain only lights or cameras are now valid for glTF and FBX.
- **Alternatives:** (1) Autodesk FBX SDK: most compatible, but proprietary, large, dynamic and not redistributable in an open engine's cooker. (2) Assimp: broad format list, but heavy (hundreds of thousands of lines), slower, BSD with many bundled dependencies and weaker FBX animation/pivot handling. (3) FBX2glTF conversion at import (Godot 3.x/4.0): an external executable per platform and a lossy second hop.
- **Evidence:** `victus_asset_tests` `fbx_import_tests.cpp` 7 cases / 168 assertions on unmodified ufbx corpus files in `tests/data/fbx` (Release, GCC 15.2): Maya ASCII 7.5 cube (24 vertices, 36 indices, `lambert1` 0.4 grey, cube proportions kept, import scale 2 doubles the size); Blender 2.93 binary cube with 3 embedded textures cooked and upright (2 m tall, centred in Y-up); Blender half-skinned plane where bone-skinned vertices reproduce Blender's own posed OBJ export within 1 mm and unweighted ones stay on the mesh node; Maya blend-shape cube with 2 morph targets and an animated 2-wide weights channel in 0..1; Maya camera/light rig with the light along -Z and a 16:9 camera; OBJ + MTL + PNG split into two materials with the texture's red pixel, v flipped, `.mtl`/`.png` recorded as dependencies, a `../` material library refused, memory import with no file reads, garbage bytes rejected; the asset database cooks an `.fbx` with morphs and animation. Each case runs in 0.3-2.5 ms. `victus_editor_tests` "studio import" copies an `.obj` with its `.mtl` and texture (31 assertions). `tools/deps/victus_deps.py check` and `osv` report no problems for ufbx 0.23.1.
- **Consequences:** No Studio UI for model import settings yet (`.meta` only, as for glTF); separate roughness and metalness textures are not packed into one (factors are used, with a warning); bump/height maps are not converted to normal maps; layered and procedural textures, NURBS and subdivision surfaces beyond ufbx's tessellation, constraints and FBX-specific material graphs are not imported; animated light, camera and material properties are dropped; only the first skin deformer per mesh is used; FBX files that reference textures with absolute paths need the textures next to the model. The importer key in `.meta` remains `gltf` for all model formats.

### ADR-0174: Asset Store providers and licence-checked installs (`engine/library`)

- **Status:** Accepted (2026-11-21).
- **Context:** VICTUS needed a unified Asset Store inside VICTUS Studio with search, previews, licence information and one-click installation from Poly Haven, ambientCG, Kenney, Smithsonian Open Access, Sketchfab, BigSoundBank and the National Park Service, respecting each provider's licence, attribution, authentication and redistribution terms. Unity (Asset Store window, Package Manager "My Assets"), Unreal (Fab inside the editor, Quixel Bridge) and Godot (AssetLib tab) all browse remote catalogues in the editor and copy into the project; Blender's Poly Haven and BlenderKit add-ons download per resolution and build materials. Terms checked on 2026-11-21: Poly Haven assets CC0 (https://polyhaven.com/license) and its public API asks for a unique User-Agent, a visible "Poly Haven" credit and no implied endorsement (https://github.com/Poly-Haven/Public-API/blob/master/ToS.md); ambientCG CC0 (https://docs.ambientcg.com/license/, API https://ambientcg.com/api/v2/full_json); Kenney CC0 (https://kenney.nl/support) but downloads are signed links behind a donation dialog, so no direct API; Smithsonian 3D API files are released under Open Access CC0 (https://3d-api.si.edu/api-docs/, https://www.si.edu/openaccess/faq), with trademarks and privacy excluded; Sketchfab Data API v3 (https://sketchfab.com/developers/data-api/v3) needs the user's own token for downloads and models carry per-model CC licences; BigSoundBank CC0/WTFPL (https://bigsoundbank.com/droit.html); the NPS Sound Gallery is U.S. government work unless a page credits someone else (https://www.nps.gov/subjects/sound/gallery.htm, https://www.nps.gov/aboutus/disclaimer.htm).
- **Decision:** New module `engine/library` (`VICTUS::Library`, depends on Assets): a `Provider` interface (`search`, `plan`) with seven implementations, an `HttpClient` that runs the system `curl` program through `victus::process` (no new linked dependency; `--proto =https` for requests and redirects, unique User-Agent `VICTUS-Studio/<version> (+repo)`; Windows 10+ and macOS ship curl, Linux distributions package it) and a `CachingHttpClient` that keeps API responses and previews in the user data dir only (never in the project). Every asset carries a `Licence` (SPDX id, URL, attribution, commercial use, modification, share-alike, redistribute-in-game); `install` refuses anything that is not commercial + modifiable + redistributable in a game, so CC BY-NC/ND and share-alike models are not offered (Sketchfab results are filtered to CC0 and CC BY). Installation is two-phase: `stage()` downloads into `<project>/.victus/library_staging/` (https only, sanitised relative paths, size caps, MD5 check where the provider publishes it, cancellable, ZIP entries filtered by suffix, `__MACOSX`/dotfiles dropped, deflate through `zip::read` with an inflate callback), then `commit()` moves the folder to `assets/library/<provider>/<slug>` atomically (previous install kept until the move succeeds), refreshes the `AssetDatabase`, sets texture import settings (normal/ORM/height linear, compression `auto`, alpha-coverage mips for masked colour) and writes a `.vmat` for material sets: DirectX normals are flipped to OpenGL, separate AO/roughness/metal are packed into one ORM texture (glTF/ADR-0139 channel order) unless the provider ships a packed one (Poly Haven `arm`), opacity merges into base-colour alpha with alpha test. Each install writes `provenance.json` (asset, variant, source URLs, files, time) and `LICENSE.txt`; `write_credits` regenerates `CREDITS.md` at the project root grouped by provider, marking CC BY entries "attribution required", and `victus export` copies it next to the game. Kenney is browse-only: Studio opens the asset page and `import_archive` imports the ZIP the user downloaded (images, audio, fonts and one model format, glb > gltf > fbx > obj). NPS pages whose credit is not the NPS are refused. CLI: `victus library providers|search|install|import-zip|list|remove|credits`; Sketchfab reads `VICTUS_SKETCHFAB_TOKEN`.
- **Alternatives:** (1) Mirroring provider content into a VICTUS-hosted pack: simplest offline story, but redistribution and attribution terms differ per provider (Sketchfab models may not be re-hosted) and the catalogue would go stale; deferred to a curated CC0 starter pack (planned). (2) Reading provider HTML everywhere: fragile; used only where no API exists (BigSoundBank, NPS, Kenney listing), with fixture tests. (3) Bundling a separate download manager per provider in Studio: duplicates the import pipeline; all providers go through one stage/commit path into the existing `AssetDatabase`.
- **Evidence:** `victus_library_tests` 21 cases / 284 assertions (fixture HTTP, no network): provider parsing for all seven, licence gate, MD5 RFC 1321 vectors, staging isolation, ORM packing, DX-normal flip, opacity merge, `.vmat` contents, Kenney ZIP filter, CREDITS.md, uninstall. `victus_export_tests` checks CREDITS.md ships with the export. Live install into a new project on 2026-11-21: Poly Haven `rock_face_02` (1k glTF + 3 maps), ambientCG `Wood096` (1K-JPG, 5 files incl. packed ORM and `.vmat`), Smithsonian side chair (GLB), BigSoundBank #3211 (Ogg), NPS American Robin (MP3); `victus import` 0 failed and `victus check` 0 problems.
- **Consequences:** Online only (results cached for 12 h); no offline starter pack yet. Height/displacement maps are installed but `.vmat` has no height slot. ambientCG HDRIs are EXR-only and Poly Haven HDRIs are offered as `.hdr`; Draco-compressed Smithsonian models are skipped (no Draco decoder). Kenney cannot be one-click. Sketchfab needs the user's own account token and only lists models that are downloadable, not age-restricted, CC0 or CC BY. HTML-backed providers can break when the sites change; failures are reported, never silently degraded.
- **Studio window (2026-11-21):** `editor::AssetStore` (`editor/src/asset_store.cpp`) is a dockable panel (Window > Content > Asset Store, Assets > Asset Store..., `victus_editor --show asset-store`) docked as a tab next to the Viewport, like Unity's Asset Store and Godot's AssetLib tabs. Left: the sources with their licence in plain words and "In this project (N)" (installed assets with licence, credit flag, Show/Remove). Centre: search box (searches half a second after typing stops, or on Enter), type filter, provider credit line (Poly Haven's required credit) and Website link, the Sketchfab token card when a token is needed (saved in `<user data>/asset_store.json`, owner-only permissions, never in the project), and a thumbnail grid (licence colour, installed check, double-click to add, Show more for the next page). Right: details with a large preview, a licence card (commercial use / change / ship-in-game checks, credit-required warning, licence and asset page links), the variant (resolution/format) picker, Add to Project with progress and Cancel, then Place in Scene, Use on Selected Object (materials) and Show in Assets; Kenney shows "Get it on Kenney" plus Import Downloaded ZIP. Network, decoding and staging run on store-owned worker threads (one for searches/installs, three for previews, bounded preview cache); the UI thread uploads thumbnails and runs `library::commit` + `AssetDatabase::import_all` in `Editor::commit_store_install`, so installs keep working with the window closed. Non-installable licences are refused before anything downloads. Evidence: `victus_editor_tests` "asset store:" cases (offline fixture provider: search, debounced query, thumbnail decode/failure, licence refusal, install + import + CREDITS.md, already-installed, list, remove, private token file); live screenshots against the real providers in `docs/images/studio_asset_store.jpg`.

### ADR-0175: Asset references, reference-safe rename/move and delete

- **Status:** Accepted (2026-11-21).
- **Context:** Studio had no way to see what uses an asset, and no rename, move or delete: creators edited the folder by hand and found broken references at play time. Unity's "Find References In Scene"/Search `ref:` and Unreal's Reference Viewer and "Fix up redirectors" show users before deleting and keep references working across renames; Godot's FileSystem dock rewrites dependent resources when a file moves. VICTUS references assets two ways: by stable UUID (scenes, prefabs, `.vmat`, sheets, tile sets, animation controllers) and by assets-relative path (Script components, sounds, Luau string literals).
- **Decision:** `assets::ReferenceIndex` (`engine/assets/src/references.cpp`) scans every text file of the project (scenes/, assets/, `victus.project`; binary media, models, archives and `.meta` are skipped, files over 16 MiB or containing NUL bytes too) for 8-4-4-4-12 UUIDs that name a database record and for quoted strings (`"..."`, `'...'`, optional `assets/` prefix) equal to an asset path. `users(uuid)` and `dependencies(file)` answer both directions; an asset never lists itself; entity UUIDs are ignored because they are not asset records. `rename_asset` validates the new path (inside assets/, no `..`, hidden names or special characters, same extension, target free; `.gltf`/`.obj` may only be renamed within their folder because they name companions relatively), moves the source with its `.meta` (UUID kept, cooked data stays valid), rewrites the quoted path in every file that named it by path, then refreshes the database. `delete_asset` removes source, `.meta` and cooked entry. Studio: every Assets row gets Find References, Rename or Move..., Delete..., Copy Path and Copy ID. The References window lists "Used by" (file, by ID / by name, Show opens a scene or reveals an asset) and "Uses" (click through). Rename saves the open scene first and reloads it when the rename rewrote it, so the in-memory scene never writes the old path back; Delete lists the files that will show the asset as missing before confirming. Both are refused during play.
- **Alternatives:** (1) A persistent dependency database updated on save: faster for huge projects, but every writer (scene, prefab, material editor, CLI, external tools) would have to report references; the scan is exact for what is on disk and takes milliseconds for template-sized projects. (2) Parsing each format with its own loader: precise, but every new format needs code; the UUID/path scan covers current and future text formats. (3) Redirector files on rename (Unreal): avoids rewriting files but leaves indirections behind; VICTUS rewrites the few path references directly and UUID references need nothing.
- **Evidence:** `victus_asset_tests` "asset references" (UUID and path users, counts, dependencies, unreferenced assets, rename across folders with `.meta` and path rewrites in a scene and a Luau script with both quote styles, UUID references surviving a rename, refusals for existing/unsafe/hidden/type-changing/companion moves, delete); `victus_editor_tests` "studio asset references" (saved scene with a Script component found as a by-path user, References window, Rename and Delete dialogs drawn, rename rewrites and reloads the scene with the new script path and the same entity, delete removes the record and closes the window).
- **Consequences:** Paths assembled at run time in scripts are invisible to the scan and are not rewritten; Delete cannot be undone (no asset trash yet; added by ADR-0177); the index is rebuilt on demand, so very large projects pay a scan per References/Rename/Delete.

### ADR-0176: Behaviour Tree Editor in Studio

- **Status:** Accepted (2026-11-21).
- **Context:** Behaviour trees (`.vbt`, ADR for Slice 73) could only be written as JSON by hand; the AI Debugger showed a running tree as an indented list. Unreal's Behavior Tree editor (top-down tree, decorators attached to nodes, live highlighting during PIE), Unity's Behavior package (graph with a blackboard pane) and Godot's LimboAI/Beehave editors all edit trees visually with a node palette, per-node details and live debugging. The roadmap listed "no visual BT editor" as the main gap of Gameplay AI.
- **Decision:** A dockable Behaviour Tree Editor window (`editor/src/bt_editor.cpp`) over a window-free model, `editor::BehaviorTreeDocument` (`editor/src/bt_document.cpp`). The document keeps the runtime's own `ai::Node` list in pre-order (node 0 is the root) and offers structural edits that cannot produce an ill-shaped tree: Add Child (refused for leaves and for decorators that already have their child), Wrap In decorator (wrapping the root makes the decorator the new root), Change To (only to types whose child count fits), Move Left/Right, Duplicate and Delete (subtree; the root cannot be deleted). Each edit is one snapshot undo step (200 kept); property edits are one step per widget gesture. Saving goes through new engine functions `ai::tree_to_json` / `ai::value_to_json` (omitting fields left at defaults) and loading through `BehaviorTree::parse`, so the editor and the game agree on every field; the runtime refuses cycles, shared children and dangling indices. The canvas lays the tree out top-down (leaves in columns, parents centred over their children, elbow links), colours nodes by category (composite, decorator, condition, task), shows a plain-words summary ("target is set", "2 s (±0.5)", "hp <= 10") or the node's problem in red, and pans, zooms and frames. The palette lists every node type with a one-line description; the details pane edits name, reactive, threshold, count, seconds, deviation, blackboard key, condition (plain words: "is set", "is at least"), value (Yes/No, Number, Text, Position), arrival distance, speed, radius, action name and log message, plus the tree's blackboard defaults. A pill says "Ready to run" or "Will not run" with the first problem. Double-clicking a `.vbt` in Assets, Assets > New Behaviour Tree, the command search and `victus_editor --show ai/x.vbt` open it. During Play, when the selected entity runs the open tree and the tree is saved, nodes on the active path get a status-coloured border and dot and the details pane shows the live status and blackboard; Save during Play calls `AiSystem::reload` so running entities pick up the change.
- **Alternatives:** (1) Reusing the visual-script graph canvas (free node placement, pins and wires): behaviour trees are strictly hierarchical and child order matters, so automatic tree layout with explicit Move Left/Right avoids layouts that misrepresent execution order. (2) Storing editor positions in the `.vbt`: unnecessary with automatic layout and would make hand-written files and diffs noisier. (3) Unreal-style decorators drawn inside their child node: compact, but VICTUS decorators are real nodes in the file; drawing them as nodes keeps the canvas identical to what the runtime executes.
- **Evidence:** `victus_ai_tests` "tree_to_json writes every node field and reads back to the same tree" (all 20 node types and every field round-trip, default fields omitted, cycles/dangling/empty refused); `victus_editor_tests` "behaviour tree document" (pre-order after every edit, refusals, wrap of the root, change type, duplicate/delete of subtrees, property undo/redo, full undo back to the starter tree, save/load, parser error on an invalid file, every catalogued type valid when fresh) and "studio behaviour tree editor" (create from Studio, window drawn, edit and save, reopen from the asset, live debug data during Play matches the document, save during Play reloads the running tree).
- **Consequences:** No drag-and-drop re-parenting yet (Move Left/Right reorders siblings; re-parent by cut is not offered); live statuses are hidden while the open tree has unsaved edits, because node indices may no longer match the running tree; one tree is open at a time.

### ADR-0177: Asset trash and Assets panel shortcuts

- **Status:** Accepted (2026-11-21).
- **Context:** ADR-0175 added Delete... with a warning that it "cannot be undone". Godot moves deleted files to the operating system's trash, Unity deletes to the OS trash as well, and Unreal keeps deleted packages in source control; a beginner who deletes the wrong texture should be able to get it back with every reference intact. The Assets panel also had no keyboard workflow: F2 (rename) and Delete are standard in all three editors, but in Studio F2 opened Help and Delete deleted the selected entity even while the Assets panel had focus.
- **Decision:** `assets::trash_asset` moves the source and its `.meta` into `<project>/.victus/trash/<unix time>-<uuid prefix>/` with an `entry.json` (original path, UUID, time, size) and drops the cooked data; `list_trash` (newest first), `restore_from_trash` (back to the original path, or a chosen path with the same extension; refused when the path is taken or the UUID is back) and `purge_trash` (one entry or all; ids are validated so `../` cannot escape) complete the API. Because the `.meta` keeps the UUID, every by-ID reference (scenes, prefabs, materials) resolves again after Restore. Studio's Delete now moves to the Trash ("Move to Trash", Enter confirms); Assets > Trash... lists entries with Restore, Delete for good and Empty Trash (with a confirmation). The Assets panel remembers the clicked asset (highlighted); with the panel focused, F2 opens Rename, Delete opens the delete confirmation and Shift+Alt+F opens Find References; the global F2 (Help) and Delete (entities) stand aside meanwhile. The Behaviour Tree Editor gets the same treatment for its Ctrl+S/Z/Y and Delete (it previously also triggered the scene's).
- **Alternatives:** (1) The OS trash: familiar, but three platform APIs (freedesktop Trash spec, `IFileOperation`, `NSFileManager trashItemAtURL`) and no reliable way to list and restore from inside Studio; the project trash is portable and testable. (2) Scene-style undo for deletes: the scene undo stack is per scene and cleared on load, while the trash survives restarts.
- **Evidence:** `victus_asset_tests` "asset trash" (trash keeps `.meta` and UUID, by-ID dependency gone while trashed and back after restore, refusals for taken path, extension change, unsafe ids and missing entries, restore under another name, purge one and all); `victus_editor_tests` "studio asset references" (Delete goes to the Trash, the Trash window draws, Restore brings the script back at its path with the same ID and its scene user, purge empties it).
- **Consequences:** The trash lives in `.victus/` (ignored by git, local to the machine), so it is not shared with collaborators and deleting `.victus/` empties it; trashed assets keep using disk space until purged; companion files of `.gltf`/`.obj` (`.bin`, `.mtl`) are not moved with them.

### ADR-0178: Folder rename/move and drag-to-folder in Assets

- **Status:** Accepted (2026-11-21).
- **Context:** ADR-0175 renamed one asset at a time and listed "folder rename/move as one operation" as not covered; `.gltf`/`.obj` files could not change folder because their buffers and textures are named relative to it. Unity, Unreal and Godot all let you rename a folder and drag assets onto folders in their content browsers, fixing references as they go.
- **Decision:** `assets::rename_folder(db, from, to)` moves the directory in one filesystem rename (so companions such as `.bin`, `.mtl` and textures beside a `.gltf` travel with it, along with non-asset files), keeps every `.meta` and therefore every UUID, and rewrites quoted path references (`"x"`, `'x'`, with or without `assets/`) to every moved asset in project text files, including files that moved with the folder. It refuses an existing target, a target inside the source, unsafe names and non-folders without changing anything. Studio: right-click a folder in the Assets folder list for Rename or Move Folder... (a dialog showing how many assets move; the open scene is saved first and reloaded if it was rewritten; the folder view follows the move), and dropping an asset on a folder row (or All assets) moves it there via the existing reference-safe rename.
- **Alternatives:** Renaming each asset in turn with `rename_asset`: one reference scan per asset and impossible for `.gltf`/`.obj`, whose companions must move together.
- **Evidence:** `victus_asset_tests` "asset folders" (refusals leave files in place, nested moves, UUIDs kept, scene and moved-script rewrites, an unrelated `audio/hit.wav.bak` string untouched, `.gltf` with its `.bin`); `victus_editor_tests` "studio asset references" (dialog draws, scene rewritten and reloaded with the entity's script path updated, folder view follows, move-into-itself refused, move to root and no-op move).
- **Consequences:** Paths assembled at run time (`"audio/" .. name`) are still not rewritten. Follow-up (same day): the folder list also shows folders that exist only on disk (rescanned every 2 s and after folder changes, hidden names skipped, capped at 4096), Assets > New Folder... and the folder menu's New Folder Inside... create them, and Delete Folder removes a folder only when it holds no files, so a folder delete never needs the Trash.

### ADR-0179: VICTUS character pipeline — Orion and Nova rebuilt as production humanoids from the CC0 MakeHuman base

- **Status:** Accepted (2026-11-21). Supersedes the geometry, rig and texturing parts of ADR-0121; keeps ADR-0069's embedding and template integration.
- **Context:** ADR-0121's starter characters were android mannequins sculpted as signed-distance fields: about 26k triangles, flat material colours with no texture maps, no face rig or blend shapes, sculpted caps for hair, mitten hands without finger joints, 21 joints and 7 clips. Unity and Unreal ship humanoid starter characters with skin and cloth texture sets, finger and twist joints, facial shapes and a large clip library (Unreal's Manny and Quinn share one skeleton; Unity's Starter Assets use the Mecanim humanoid). Rebuilding faces, hands and joint topology by hand in code was not converging: the SDF heads never read as human. A production base mesh with clean edge flow, a reference rig and facial poses is available under CC0 from MakeHuman (assets only; the application code is AGPL).
- **Decision:** A reusable pipeline in `tools/characters` (Python 3.11, NumPy, SciPy, Pillow; `bpy` only for the Cycles AO bake) builds characters from a `Spec` (MakeHuman macro values, skull height, skeleton profile) and a `Style` (skin, lips, iris, hair colour and style, suit and trim colours). Stages: `mh.py` reads the vendored, unmodified MakeHuman assets (`third_party/makehuman`, commit `a8bc2d5`); `fit.py` applies the macro targets, poses the A-pose, collapses the 163-bone reference rig onto a 60-joint VICTUS Humanoid layout whose first 21 joints are the old skeleton in its old order (then twist joints, three joints per finger, Jaw, Eye.L/R) and derives 44 ARKit-named facial blend shapes from the facial pose units; `assemble.py` splits skin and flight suit (suit offset outward with cut-plane cuffs, skin continuing under the suit so posing does not open gaps), builds eyes, teeth/tongue, a scalp hair shell, brow shells, lash cards and style geometry (Nova's bun), and repacks UV islands (head and hands at 2.3× density); `meshops.py` subdivides once with Catmull-Clark expressed as a sparse operator so positions, weights and morphs stay consistent; `materials.py`/`bake.py` evaluate per-texel material functions on the real surface (pores, skin lines, nails, knuckles, stubble, freckles; suit panels, seams, stitching, pads, emissive piping; iris, limbal ring, sclera; strand patterns by line-integral convolution along a hair flow field) into base colour, tangent-space normal (from height), ORM with a Cycles AO bake, emissive and groom alpha; `anim.py` generates 41 clips (the original seven with unchanged names, lengths and phases, plus strafes, sprint, starts/stops, turns, crouch set, actions, grip poses and five facial clips); `gltf.py` writes one self-contained GLB with five materials, byte joints/weights, 16-bit indices and sparse morph deltas quantised with `KHR_mesh_quantization` (which the importer now accepts as a required extension, since every accessor is decoded through cgltf's float readers). Eight sockets follow one frame convention. `cmake/EmbedBinary.cmake` embeds the larger GLBs with the assembler's `.incbin` on GCC/Clang (byte arrays remain for MSVC), exposed as `std::span` accessors. Asset ids, paths, UUIDs, the controller, the node names scripts use (`Rig`, `Orion_Body[0]`, the core joints, existing sockets) are unchanged; `project::kCharacterJointCount` is 60 and `kCharacterCoreJointCount` 21; `StarterCharacter::height` gives each character's own height while templates keep scaling against the nominal 1.70 m so Orion stays taller than Nova. The SDF generator (`anatomy.py`, `mesher.py`, `sdf.py`, `test_sdf.py`) and the unused `.blend` export are deleted rather than kept beside the new pipeline.
- **Alternatives:** (1) Keep sculpting SDF anatomy at higher resolution: rejected after two iterations; resolution was not the problem, facial structure and edge flow were. (2) Hand-model in Blender and commit `.blend` sources: not reproducible by the agent-driven workflow and not a reusable pipeline. (3) Unity/Unreal sample characters, Mixamo or marketplace assets: licence terms forbid redistribution in an engine or are proprietary. (4) MPFB2 (MakeHuman's Blender add-on) for the fitting: GPL code at build time and an interactive workflow; the needed parts (target application, proxy fitting, weight collapse) are small enough to own.
- **Evidence:** `tools/characters/test_pipeline.py` 7/7 (subdivision operator affine and weight-preserving, glTF tangent handedness, quaternion round trip, quantised sparse morph and 255-sum byte weights, 60-joint layout with the original 21 first, MakeHuman loaders, original clip durations). `victus_asset_tests` starter-character cases (see docs/STATUS.md for counts): zero importer warnings, five materials each with base colour, normal and ORM textures, 100k-140k triangles, 44 blend shapes per part, 60 joints, per-character height, the original seven clips with their lengths among 41, all eight sockets under their parents, and the shared controller driving Idle (ankle stays at the model's own rest height), Walk strides, Jump, Fall, Land and Interact on the imported models. Runtime and Blender captures in `docs/images/characters/`.
- **Consequences:** Each GLB is about 15 MB (textures dominate); the engine binary grows by about 30 MB for the two embedded characters. LOD 0 is about 125k triangles; coarser LODs still come from the importer's meshoptimizer pass rather than authored LODs. The engine's PBR shader has no subsurface scattering, hair anisotropy or detail-map layer yet, so skin and hair are lit as standard metal/rough surfaces; there is no equipment library (boots, gloves, armour, backpacks) or attach API beyond named socket nodes, no Studio character workbench, no twist/corrective drivers at runtime (twist joints are skinned but clips do not yet distribute roll into them) and no facial animation layer in the shipped controller. These are the follow-up units on the roadmap.

### ADR-0180: Machine-wide shared cooked-asset cache and compressed-only large texture levels

- **Status:** Accepted (2026-11-21).
- **Context:** Each project cooks its assets into its own `.victus/cache`. The ADR-0179 starter characters made that expensive: every new 3D or multiplayer project re-encoded two sets of sixteen 2048 px maps into BC7 and ASTC (about 25 s on two cores) and stored about 700 MB of cooked data (RGBA8 mips plus both compressed variants), and the test suite, which creates dozens of template projects, filled a 20 GB disk. Unreal keeps a local shared derived-data cache under the user profile and Unity offers the Accelerator for the same reason: cooked results are a pure function of the source bytes, the importer and its settings.
- **Decision:** `assets::shared_cooked_cache_dir()` names a machine-wide cache (`$XDG_CACHE_HOME/victus/cooked` or `~/.cache/victus/cooked`, `~/Library/Caches/VICTUS/cooked`, `%LOCALAPPDATA%\VICTUS\Cache\cooked`; disabled on Android). `AssetDatabase::import` looks up `<importer>-v<cooked format>-<source key>.vcooked` (the key already hashes source bytes, importer, importer version and settings) and, when the entry's header carries the same key and no dependency files, hard-links it into the project cache through a temporary name and an atomic rename (a copy across file systems). Fresh imports are stored back when they are self-contained, produced no importer warnings (a cache hit would not repeat them) and are at least 256 KiB. Entries are touched on use and the least recently used go once the cache exceeds `VICTUS_SHARED_CACHE_MB` (default 8192). `VICTUS_SHARED_CACHE` relocates the cache or turns it off. Because projects only ever replace cooked files by rename, a linked file is never modified in place. Separately, `ModelImportSettings::rgba8_max_size` drops the RGBA8 copies of levels larger than the given size when a compressed variant covers them (the cooked format has allowed this since ADR-0149); the runtime decodes them on the CPU for a device with neither codec. Starter-character metas use `texture_compression: auto` and `rgba8_max_size: 256`.
- **Alternatives:** (1) Ship pre-cooked character data inside the engine: ties the engine binary to one cooked format and settings, and still copies hundreds of megabytes into each project. (2) Smaller character textures: gives up the detail ADR-0179 exists for. (3) A network cache server: useful for teams later; the local cache is the prerequisite.
- **Evidence:** `victus_asset_tests -tc="shared cooked*"` (a second project with the same bytes links the entry: hit counted, identical cooked bytes, up to date; changed settings make a second entry; the project copy survives the entry's removal; a zero limit trims everything; `off` disables it) and `-tc="model import settings: rgba8*"` (no stripping without a variant; levels above 256 px empty and decoded from BC7 on demand). Measured: `victus new --template 3d` 24.4 s for the first project, 1.3 s for the second; 264 MB of cooked data in total instead of 696 MB per project.
- **Consequences:** The first project on a machine still pays for encoding. The cache is unbounded below its size cap and has no CLI yet for listing or clearing it (delete the directory). Hard links share one inode between projects, so disk-usage tools count it once.

### ADR-0181: Character validation and socket attachment API

- **Status:** Accepted (2026-11-21).
- **Context:** ADR-0179 made Orion and Nova the reference humanoids, but nothing told a user whether their own model could replace them: a renamed core joint, a centimetre-scale FBX or a missing Land clip only showed up as a broken template at run time. Sockets sit inside the skeleton (`Socket.Hand.R` under `Hand.R`), and the documented `entity:find_child` only searches direct children, so attaching equipment from Luau did not work as described.
- **Decision:** `project::validate_character(CookedModel, options)` returns a report (joints, sockets, triangles, LODs, clips, morph targets, materials, textures, bind-pose height) and issues with a severity and a code. Errors: no skin; a core joint missing, out of the original 21-joint order or under the wrong parent; a socket missing; a controller clip (Idle, Walk, Run, Jump, Fall, Land, Interact) missing or empty; skin indices out of range; a bind-pose height outside 1.2-2.4 m. Warnings: joint count other than 60, socket under an unexpected parent, unskinned meshes, unnormalised weights, feet off the ground, over 20k triangles without LODs, materials without base colour or normal maps. `victus character-check <model|orion|nova> [--json] [--any-joints] [--strict]` imports a glTF/FBX (textures at 256 px) and prints it, exit 1 on errors. `Scene::find_descendant` (breadth-first, root excluded) and `Scene::attach_to_socket(item, root, socket, keep_world)` back the Luau methods `entity:find_descendant(name)` and `character:attach(item, socket [, keep_world])`, which snaps the item to the socket (identity local position and rotation, scale kept) and returns the socket or nil. Added to script API 1.1, which is still the current, unreleased minor.
- **Alternatives:** (1) A validator in the Python pipeline only: would not see FBX imports or the engine's own conversion. (2) Making `find_child` recursive: changes behaviour existing scripts rely on. (3) A dedicated Equipment component: comes with authored equipment parts; the attach call is what it will use.
- **Evidence:** `victus_asset_tests -tc="character validation*"` (both starters have no errors or warnings; renamed joint, reordered skin joints, missing socket, missing clip and centimetre units are each reported; relaxed options downgrade them), `victus_scene_tests -tc="*attach_to_socket*"`, `victus_script_tests -tc="script: scene, entity and input API"`, `victus character-check orion` and `nova` print OK.
- **Consequences:** The height check reads mesh-local vertex positions and assumes the mesh nodes have no scale of their own. Studio has no validation panel yet; the report structure is what it will show.

### ADR-0182: Twist drivers in animation controllers

- **Status:** Accepted (2026-11-21).
- **Context:** The 60-joint skeleton (ADR-0179) has forearm twist joints whose skin weights come from MakeHuman, but clips only rotate the hands; with nothing driving the twist joints, rolling the wrist twisted the whole roll into the few vertices next to it. Unreal (Twist Corrective / roll bone nodes in Control Rig and AnimBP) and Maya/Blender rigs solve this with drivers that copy a fraction of a joint's twist to its twist bone.
- **Decision:** `Controller::twists` (`"twist"` in `.vanim`, top level only): `{joint, source, weight}`. At run time, after the layers and before IK, the twist joint's pose is multiplied by `weight` of the swing-twist twist of the source (a sibling: its rotation relative to rest in the shared parent's frame about the sibling's rest offset; the parent: its rotation relative to rest in its own frame about the joint's rest offset; negative weights counter-rotate). Drivers naming joints a model lacks are skipped. The starter controller drives `LowerArmTwist.L/R` at 0.5 from `Hand.L/R`.
- **Alternatives:** (1) Baking twist keys into every clip: breaks for retargeted clips and IK-adjusted hands. (2) Corrective blend shapes: need sculpted shapes per pose; drivers are the first step. (3) Upper-arm and thigh drivers: these twist joints sit at the elbow and knee halves of their segments, which already inherit the full roll, so a counter-rotation would make it worse; left out until the rig gains shoulder- and hip-side twist joints.
- **Evidence:** `victus_animation_tests -tc="twist drivers*"`: a 30 degree bend plus 80 degree roll of the hand turns the twist joint 40 degrees about the forearm and ignores the bend; a parent-sourced driver at -0.25 of a 40 degree roll gives -10 degrees; JSON round-trip and validation messages. `victus_asset_tests -tc="starter characters*"` runs the shared controller with the drivers on both characters.
- **Consequences:** Drivers apply only to controller-driven animators (direct `play_animation` without a controller leaves twist joints at rest). The twist joints stay on the arms' animated set, so a layer cannot override them.

### ADR-0183: Screen-space sun contact shadows in the SSAO pass

- **Status:** Accepted (2026-11-21).
- **Context:** Cascaded shadow maps spread a few thousand texels over tens of metres, so small-scale sun occlusion (a character's feet on the ground, crates touching, cracks, bolts, grass) is lost or detached from its caster by the depth and normal biases. Unreal Engine offers per-light Contact Shadows that trace from each pixel towards the light through the depth buffer ([Epic](https://dev.epicgames.com/documentation/en-us/unreal-engine/contact-shadows-in-unreal-engine)); Bend Studio shipped screen-space sun shadows in Days Gone ([Bend Studio](https://www.bendstudio.com/blog/inside-bend-screen-space-shadows/)). docs/ENGINE_BENCHMARK.md ranks this as the cheapest visible gap against those engines.
- **Decision:** `ssao.frag` gains a second output: green = sun contact shadow. From each pixel's view-space position (lifted along the reconstructed normal) it marches `contact_shadow_steps` taps over `Environment::contact_shadow_length` metres towards the sun (view-space direction in `SsaoUniforms`), with per-pixel interleaved-gradient jitter; a tap is occluded when the depth buffer surface lies in front of it by more than a depth-relative epsilon and less than `contact_shadow_thickness` (scaled up with distance). Hits near the end of the ray and near the screen edges are softened, and the result fades out with the AO fade distance. The SSAO targets become `RG8_UNORM`; `ssao_blur.frag` blurs both channels with the same depth-aware weights; `pbr.frag` multiplies only the sun's direct term by it (`camera_pos.w` = 2), AO stays on ambient. The pass runs when SSAO or contact shadows are active and forces the depth prepass; with SSAO off it skips the AO taps. `RenderSettings::contact_shadows` / `contact_shadow_steps`: off on Low and Medium (like SSAO, because the depth prepass they force is the main cost: on Medium the 3D template went from 15 to 17 passes and 83 to 101 draw calls), 12 / 16 steps on High / Ultra; the render path report lists `contact_shadows`. The gameplay `EnvironmentComponent` exposes `contact_shadow_length` (0 = off, the default, as in Unreal) and `contact_shadow_thickness`; the 3D templates use 0.3 m.
- **Alternatives:** (1) A separate full-resolution pass (Days Gone's compute wavefront): sharper and handles long rays, but adds a pass and a target; sharing the SSAO pass reuses its depth reconstruction and target, and half resolution is acceptable for short rays. (2) Per-light contact shadows for point and spot lights: needs per-light screen-space data or a march in the forward shader for every light; deferred. (3) Higher shadow-map resolution or virtual shadow maps: the real fix for distant detail, but far more work (listed in the benchmark).
- **Evidence:** `victus_gpu_tests` "gpu quality: sun contact shadows catch small occluders the shadow map misses" (shadow maps off; ground behind a 0.3 m cube darkens by 217 of 765 luminance, open ground and the sun side within 12; length 0 removes the pass) and the existing SSAO case unchanged.
- **Consequences:** Only on-screen occluders cast; thin objects can leak light or thick ones over-shadow behind them (thickness is one global guess); blended surfaces read the opaque pixels' value like AO; at half resolution the shadow edge is soft. Local lights get no contact shadows yet.

### ADR-0184: Dithered LOD cross-fade

**Status:** Accepted (2026-11-21)

**Context:** LOD selection (ADR-0049) with hysteresis (ADR-0156) stops levels flickering at a threshold, but each switch still pops in one frame. Shipping engines hide the switch: Unity's LOD Group "Cross Fade" and Unreal's dithered LOD transition both dissolve the old level into the new one with a screen-door pattern over a short interval, which suits a forward renderer with TAA because no sorting or blending is needed. The engine benchmark (`docs/ENGINE_BENCHMARK.md`) ranked it the second gap after contact shadows.

**Decision:** The per-view LOD history now also stores the level a draw is fading from and the fade step. When a tracked draw (one with a motion id) changes level, it fades over `RenderSettings::lod_fade_frames` frames (default 8, clamped to 64, 0 snaps): the incoming level is drawn keeping the pixels whose interleaved-gradient-noise dither is below `step / (frames + 1)` and a copy of the outgoing level keeps the rest, so together they cover each pixel exactly once. The fade value travels in `MaterialUniforms.blend.w`; `pbr.frag` discards against it next to the alpha test. Fading draws batch only with draws of the same fade value, skip the depth pre-pass (their depth comes from the main pass), and the outgoing copy casts no shadow (shadow passes switch at once). Blended, grouped (instanced foliage) and shadow-only draws, and draws without a motion id, keep the snap. `SceneStats::lod_fading` counts the outgoing copies drawn.

**Alternatives:** Alpha-blended fade (needs sorting and breaks depth); geomorphing (needs per-vertex parent positions in every LOD and a vertex-shader path; better for terrain than props); time-based fades (frame-based fades match TAA's history length and stay deterministic in tests).

**Evidence:** `victus_gpu_tests -tc="gpu lods: cross-fade*"`: four fade frames each draw both levels (LOD0 + LOD1 triangles), no pre-pass draws, and at most 40 pixels differ from the solid coarse level by more than 90/255 (no background holes); the fifth frame draws only LOD1, matching the snapped image; untracked draws never fade. See STATUS.

**Consequences:** During a fade a draw costs both levels' triangles and one extra draw call for the outgoing copy; fades last at most `lod_fade_frames` frames per switch, and hysteresis keeps switches rare. Fading draws lose early-Z from the pre-pass for those frames. Instanced foliage groups still snap.

### ADR-0185: Modular starter-character equipment as weight-sharing shells

- **Status:** Accepted (2026-11-21).
- **Context:** The character brief asks for modular boots, gloves, belt and backpack with no clipping, toggleable per item, on both starter characters, made by the reusable pipeline (tools/characters, ADR-0179) rather than as one-off meshes. Unreal Engine's modular characters attach separate skeletal meshes that follow a leader pose ([Epic](https://dev.epicgames.com/documentation/en-us/unreal-engine/working-with-modular-characters-in-unreal-engine)); Unity uses several SkinnedMeshRenderers on one bone hierarchy. Hand-modelled clothing is usually kept clipping-free by sharing (transferring) the body's skin weights.
- **Decision:** `tools/characters/gear.py` builds every item from the surface it covers. Gloves and the belt are shells cut out of the skin or suit along planes, pushed out along rest normals (1.8 mm, 5 mm) with rolled lips, copying the covered vertices' weights one to one. Boots are the fold-free radial graph of a union of two dilated convex hulls (foot; lower leg). That surface is star-shaped about a point in the ankle, so it holds every toe by construction. Each boot vertex takes the weights of its nearest suit point. The backpack is a rounded box bound to Chest, tilted along the back profile with a padded front that conforms to it, with suit-grown shoulder straps. All items use one `Gear` material (2048² baked PBR maps: leather, rubber tread, webbing, a metallic buckle, ripstop). The exporter writes one skinned node per item (`<Name>_Boots`, `_Gloves`, `_Belt`, `_Backpack`) on the body's skin, after the body mesh, so the existing mesh, material and entity indices are unchanged. The covered surfaces are kept, and the body's AO bake ignores the gear so that hiding an item leaves no holes or dark patches. The build refuses to write a character whose rest-pose LOD 0 has a covered point within 0.2 mm of the outside of its item, or a back closer than 2 mm to the pack, using closest-triangle signed distances. The same change removes the chest piping from the suit's emissive map (it is now a tape) and halves the emissive strength to 2, because the lit chest V read as a decal at gameplay distance.
- **Alternatives:**
  - Separate equipment GLBs attached through sockets: right for rigid props (weapons), but deforming items would need their own skin, and rest-pose alignment with each body would be duplicated.
  - Deleting the covered surface: saves triangles but breaks hiding an item.
  - Sculpted boots: not reproducible from the pipeline, and they would have to be redone per body.
  - Laplacian shrink-wrapping the toe sock: it folded between the toes, and its clearance could not be checked.
- **Evidence:**
  - Both builds print their clearance margins: Orion boots 1.18 mm, gloves 1.10 mm, belt 2.62 mm, back to pack 7.85 mm; Nova 1.24 / 1.03 / 3.52 / 11.25 mm.
  - `victus_asset_tests -tc="starter characters*"`: six materials, the four equipment nodes on skin 0 with Gear primitives and no morphs, 44 morphs on every body primitive, body 100k-140k and total 170k-230k triangles.
  - `victus character-check orion|nova`: OK.
  - Blender renders and VICTUS runtime screenshots are in docs/images/characters.
- **Consequences:**
  - LOD 0 grows from about 125k to about 205k triangles and from five to nine skinned draws when all items are visible. The GLBs grow by about 3 MB.
  - The clearance gate is numerical only in the rest pose. In motion the shells inherit the covered surface's weights, but the rigid pack and the boots' toe box are judged from gameplay renders.
  - Items attached at `Socket.Back` now sit over the pack unless it is hidden.
### ADR-0186: Heterogeneous volumetric fog and sun self-shadowing

**Status:** Accepted (2026-11-21)

**Context:** The froxel fog (ADR-0098) had uniform density inside height fog and fog volumes and was lit by the sun through the shadow map only, so a thick bank of fog never shaded itself and every volume looked like a clean box. Frostbite's physically based volumetrics (Hillaire 2015) and RDR2's fog and cloud system (Bauer, SIGGRAPH 2019) both rely on density noise and on the medium's own transmittance towards the light; `docs/ENGINE_BENCHMARK.md` listed this as gap 3.

**Decision:** `fog_inject.comp` evaluates the medium through one `media_at()` function (height fog plus volumes) whose density is multiplied by two octaves of hashed value noise (`VolumetricFog::noise`, `noise_scale`, drifting by `wind` over the shader clock; the multiplier `mix(1, 2·smoothstep(0.3, 0.7, n), amount)` keeps the mean near 1). The sun term of each froxel is multiplied by `exp(-strength · Σ σt · ds)` from `RenderSettings::volumetric_fog_shadow_steps` samples of the same function towards the sun over `self_shadow_distance` metres (Medium 2, High 4, Ultra 6; Low has no fog), offset by the slice jitter so temporal filtering integrates them. Both default off in `VolumetricFog` so existing scenes and reference images keep their look; the Environment component exposes `volumetric_noise`, `volumetric_noise_scale`, `volumetric_wind` and `volumetric_self_shadow`. The render path report adds "noise" and "self-shadow N steps" to the volumetric fog detail.

**Alternatives:** A baked 3D noise texture (needs a new binding and asset; hashed value noise costs ALU only, which suits the small froxel grid); a separate sun-transmittance volume like UE's volumetric shadow (better for many froxels, but another pass and buffer); shadowing local lights by the fog too (left for later: cost scales with lights per froxel).

**Evidence:** `victus_gpu_tests -tc="gpu volumetric fog*"`: 10 cases. Under a 0.5/m layer 4 m thick the sunlit fog falls below 0.6× the open side with self-shadowing and is equal without; zero steps matches off. Noise at amount 1 raises the pixel standard deviation from 2.8 to 20.9 with the mean 165 → 154 (within 30%); one second of wind changes over 500 pixels while uniform fog is bit-identical. See STATUS.

**Consequences:** Self-shadowing costs `steps` extra density evaluations per froxel (each looping over the active fog volumes plus 16 hashes per octave with noise on); there is no shadowing of ambient or local lights by the fog, and the march length is fixed rather than adapted to the medium.

### ADR-0187: Per-material responsive flag for blended meshes

**Status:** Accepted (2026-11-22). Extends ADR-0143 (reactive mask); ROADMAP "ASR/FSR2 ideas" item.

**Context:** Blended meshes write no motion vectors, like particles, but ADR-0143 left them out of the reactive mask, so moving glass, holograms or additive force fields lag and smear under TAA and temporal upscaling. Unreal exposes this per material as Responsive AA ([UMaterial::bEnableResponsiveAA](https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Engine/UMaterial?application_version=5.8)); FSR2 recommends material-written masks with values near 0.9 ([FSR2 README](https://github.com/GPUOpen-Effects/FidelityFX-FSR2/blob/master/README.md)). Making every blended mesh reactive would trade stability for static glass, which gains nothing.

**Decision:** `MaterialAsset::responsive` (0..1, default 0, inheritable `MaterialField::Responsive`, omitted from `.vmat` at 0) flows into `render::Material::responsive`. When TAA and the mask are on and a blended draw has it above 0, a `reactive_meshes` pass after all blended geometry redraws those batches with the forward vertex variant (static, skinned or lightmapped) and `reactive_mesh.frag` into the R8 mask with alpha blending: value `responsive`, coverage = base alpha times vertex alpha (or the base alpha for coverage-mask materials), additive surfaces by luminance. The pass has no depth attachment and tests against the sampled opaque depth, so it works with MSAA scene targets. The resolve then applies the existing `reactive_max` clamp. Studio's material panel gains the missing Blend combo, Responsive (blended only) and Coverage Response sliders.

**Alternatives:** A second colour target on every blend pipeline (as particles do): doubles the blend pipeline set and the surface-shader cache for a flag few materials use. Auto-generated masks from the pre/post-translucency colour difference (FSR2's optional helper): another full-screen pass and false positives on static glass. Motion vectors for blended meshes: they would overwrite the background's motion behind them, which is what the resolve needs where the mesh is mostly transparent.

**Evidence:** `victus_gpu_tests -tc="*reactive*,*responsive*"`: 6 cases pass. A 90% opaque glass cube sweeping over 3-pixel stripes: footprint error against a history-free reference 532,610 at responsive 0 and 270,958 at 1; `SceneStats::reactive_mesh_draws` counts 1 then 0; at responsive 0 frames are byte-identical to the mask off. `victus_asset_tests -tc="*responsive*"`: round trip, clamp, default omission, inheritance.

**Consequences:** One extra draw per responsive blended batch (vertex work only, a trivial fragment). Materials with a custom vertex stage are skipped (the mask pass uses the built-in vertex functions); surface shaders cannot vary the value per pixel; lavapipe only.

### ADR-0188: Low tier switches to TAAU below 0.65 render scale

**Status:** Accepted (2026-11-22). Closes the ROADMAP "ASR/FSR2 ideas" item ("TAAU on Low, measured"); follows ADR-0055, ADR-0141 and ADR-0152.

**Context:** Low renders at 0.75 scale with 4x MSAA and FXAA and no TAA; dynamic resolution can take it down to 0.5. Mobile engines differ here: Arm ASR and FSR2 target upscaling from low resolutions on phones, while tilers make MSAA cheap. ADR-0141 left the choice open until measured.

**Decision:** Measured with `tools/render/measure_low_aa.py` (docs/audits/LOW_TIER_AA.md): Low at each candidate against Low supersampled, on the four reference scenes. At 0.75 the two tie on mean FLIP (0.0287 vs 0.0289 averaged) and MSAA + FXAA is 5-25x more stable frame to frame, so Low keeps it. At 0.6 and 0.5 TAAU has the lower worst-tile FLIP in every scene and the lower average (0.0296 vs 0.0337, 0.0311 vs 0.0395). New `RenderSettings::taa_below_scale` (0 = never; Low 0.65): with `taa` off and `temporal_upscale` on, TAA and temporal upscaling turn on while `render_scale` is below it and off again at 0.05 above it (hysteresis against dynamic-resolution oscillation). `SceneStats::taa_by_scale` and the path report ("render scale below 0.65: replaces MSAA and FXAA") show it; `victus run --taa off` disables the switch.

**Alternatives:** TAAU always on Low (worse mean FLIP on three of four scenes at 0.75 and much less stable); never (dynamic resolution at 0.5 loses 20% average FLIP and up to 45% worst tile); a lower Low scale with TAAU on (blurrier than 0.75 MSAA on the geometric scenes).

**Evidence:** `victus_gpu_tests -tc="*TAAU*,*temporal upscaling at low*"`: 0.75 keeps MSAA; 0.5 runs TAA with temporal upscaling, history on the next frame, MSAA reported replaced; 0.68 stays on, 0.7 turns it off, 0.68 from above stays off; `temporal_upscale` off or threshold 0 never switch.

**Consequences:** Low frames below 0.65 scale cost the TAA history traffic instead of MSAA, and the first frame after the switch has no history. The threshold comes from lavapipe; phone GPUs (Adreno, Mali, Apple) are not measured and may move it.

### ADR-0189: Background import queue in the Studio

**Status:** Accepted (2026-11-22). Closes the "import queue" part of the ROADMAP Studio maturity item (the dependency view is the References window, ADR-0175).

**Context:** The Studio cooked every texture and model synchronously: `open_project` ran `import_all` before the first frame, Reimport All froze the window for the whole batch, and dropped files were imported inside the drop handler. Errors surfaced only as Console lines. Unity imports sequentially on the main thread unless Parallel Import moves textures and models to worker processes during a refresh ([Unity Manual: Import assets out of process](https://docs.unity.com/en-us/engine/6000.5/manual/assets-and-media/import-assets/parallel-import)), with a default worker count of 25% of the logical cores.

**Decision:** `assets::ImportQueue` (engine/assets) owns a private `AssetDatabase` on the project and 1-16 worker threads (the Studio uses half the hardware threads, 1-4). Requests are de-duplicated while queued or running; each item records state (queued, importing, imported, up to date, failed, cancelled), importer messages, error, wall time and attempts. The queue re-reads `.meta` files (exclusive lock) before the next import after any enqueue or retry; imports share the database (as `import_all` already does across jobs). `cancel`/`cancel_all` drop queued items; `retry`/`retry_failed`, `set_paused`, `clear_finished`, `progress`, `take_finished` and `wait_idle` complete the API. Cooked files are written atomically, so the Studio's own database sees them as current. The Studio queues everything on open, on Reimport All and for dropped files (safe mode and a failed queue fall back to the old synchronous path); `poll_imports` runs every frame and applies finished items with the hot-reload path (GPU cache eviction, animation and physics invalidation, collider meshes, thumbnails, material eviction), reports failures in the Console and a batch summary when idle. The Import Queue panel (Assets menu, Window > Content, status-bar "Importing n/m" button) shows progress, current files and a per-file table with Pause/Resume, Cancel, Retry Failed, Clear Finished and per-row Cancel/Retry.

**Alternatives:** Worker processes like Unity's: isolation from importer crashes, but VICTUS importers are in-process libraries already fuzzed and hardened (ufbx, cgltf, stb) and a process pool needs a second executable and IPC. A job-system `parallel_for` over `import_all` from a background thread: no per-file state, cancellation or retry. Sharing the Studio's database across threads: its records are mutated by refresh, rename and move on the main thread.

**Evidence:** `victus_asset_tests -tc="import queue*"`: 3 cases / 112 assertions (seven files with one broken: per-file results, error text, not listed twice; the caller's database sees results as up to date; pause, cancel, retry, clear). `victus_editor_tests -tc="studio import*"`: the drop test now finds the broken glTF failed in the queue with its reason; the new queue test pauses, reimports (returns at once), cancels, retries, checks the panel window and that a second reimport is all up to date except the broken file.

**Consequences:** An import already running is not interruptible (importers have no cancellation points), so closing a project waits for it. The viewport still cooks an asset it needs immediately on the main thread (GpuAssetCache loads on demand); the queue then finds it up to date. Two cooks of the same asset can race harmlessly (atomic writes of identical bytes). The panel is not persisted between sessions.

### ADR-0190: Bezier tangents, property tracks and the sequencer curve editor

**Status:** Accepted (2026-11-22). Closes the "curve editor for the sequencer" part of the ROADMAP Studio maturity item.

**Context:** Sequencer channels had step, linear, smooth and uniform Catmull-Rom keys only, so a timing curve could not be shaped, `cubic` overshot between uneven keys, and only transforms, clips, audio, cameras and events were animatable. Unity's curve editor offers Clamped Auto (smooth and adjusted to avoid overshooting as keys move), Free Smooth (co-linear handles), Flat and Broken tangents, with a manual handle edit switching Clamped Auto to Free Smooth ([Unity Manual: Edit Animation curves](https://docs.unity.com/en-us/engine/6000.6/manual/animation-section/animation-mecanim/animation-clips/animation-editor-guide/editing-curves); [Timeline tangent modes](https://docs.unity3d.com/Packages/com.unity.timeline@6.7/manual/curves-tangents.html)).

**Decision:** `Interp::Bezier` segments are cubic Hermite between a key's out slope and the next key's in slope, per component, in value units per second (time-normalised, so retiming keys keeps slopes meaningful). `Tangent` mirrors Unity's model: `auto` (Fritsch-Carlson monotone slopes from non-uniform neighbours: shared on both sides, zero at extrema, plateaus and the ends, limited to avoid overshoot), `flat`, `user` (one slope both sides, = Free Smooth) and `broken` (independent in/out). Fields are stored only for user/broken keys so existing files are unchanged. `key_slopes` exposes the effective slopes to the editor. New `property` tracks animate one component field as 1-4 floats through a small built-in table (Camera, Light, MeshRenderer, Sprite) plus every reflected `scene::Schema` field (Float, Vec2, Vec3, Color, Int/UInt rounded, Bool thresholded, clamped to the field range), resolved per frame by `write_property`. The Studio gains an editor API (`sequence_add_property_track`, `sequence_set_key_value`, `sequence_move_curve_key`, `sequence_set_key_interp`, `sequence_set_key_tangent` (freezes current slopes), `sequence_set_key_slope` (auto/flat become user, optional break), `sequence_insert_curve_key` (shape-preserving)) and a Curves view replacing the lanes with a pan/zoom/frame canvas, per-curve toggles, key and handle dragging (one undo step each, live preview of the edited curve), double-click insert and a key context menu. The preview captures and restores every property it animates.

**Alternatives:** 2D Bezier control points with time handles (Unreal-style weighted tangents): handles could fold time back on itself and need a per-sample solve; slope-only tangents cover the common cases and stay monotone in time. Running a property track through script bindings: not usable for built-in components and slower. Adopting Unity's broken Linear/Constant sub-modes: `linear`/`step` interpolation already express those segments.

**Evidence:** `victus_sequencer_tests -tc="sequencer curves*"`: 4 cases (Hermite values, user/broken/flat slopes by finite differences, C1 and no-overshoot auto across uneven keys and a plateau, JSON round-trip and validation errors, property tracks on Light intensity/colour and a clamped reflected `SequencePlayer.speed`, missing-component warning once). `victus_editor_tests -tc="*curve editor*"`: property tracks from the editor, preview and restore, bezier/user/broken edits with undo, curve drags that never merge keys, shape-preserving insert, channel-only delete, a real mouse drag of a key in the Curves view (ImGui input events) and save/parse.

**Consequences:** Rotation keys are edited in the timeline only (bezier rotations ease). Multi-key selection and box select are not implemented; tangents are per key with the same mode for all components. Property values are not restored when runtime playback stops (same as transforms).

### ADR-0191: Drag-and-drop reparenting in the behaviour-tree editor

**Status:** Accepted (2026-11-22). Closes the "drag-and-drop reparenting in the behaviour-tree editor" part of the ROADMAP Studio maturity item.

**Context:** The Behaviour Tree Editor (ADR-0176) could only reorder a node among its siblings (Move Left/Right); moving a branch to another parent meant deleting and rebuilding it. Established tree editors let a node be dragged onto another: Unreal's Behavior Tree editor and Unity's hierarchy drop onto an item to parent under it and between items to place beside it.

**Decision:** `BehaviorTreeDocument::reparent(node, new_parent, index)` detaches the node with its subtree and inserts it at `index` among the new parent's children (counted without the node, `-1` appends), renormalises pre-order and records one undo step (none for a no-op). `reparent_problem` returns the plain-words reason a move is refused: the root, a target inside the node's own subtree (no cycles), a leaf, or a decorator that already has its one child (moving within the same decorator stays allowed). On the canvas a left press on a non-root node arms a drag (the background still pans); past ImGui's drag threshold a ghost follows the cursor, the middle 40% of a target box outlines it (drop as last child) and the outer 30% on each side draws an insertion bar (drop before/after among its siblings). Invalid targets are drawn in the danger colour with the reason as a tooltip; release applies through `bt_apply` (selecting the moved node), Escape cancels. `behavior_tree_node_screen` exposes last-frame node rectangles for tests and tooling.

**Alternatives:** ImGui's drag-and-drop payload API: it targets items with IDs, while the canvas is one invisible button with custom hit testing and zoom, so the drag is handled by the canvas itself. Dropping onto link lines: harder to hit at low zoom than node edges.

**Evidence:** `victus_editor_tests -tc="behaviour tree document: reparent*"` (moves within and across parents, index clamping, whole subtrees, every refusal reason, no undo step for a no-op, undo back to the original) and `-tc="*dragging a node*"` (real ImGui mouse drags on the canvas: onto the middle of a sequence, onto the left edge of a sibling, refused drops onto a leaf and into the node's own child, undo per drop).

**Consequences:** One node is dragged at a time (no multi-select). Dropping in empty canvas space does nothing. Auto-scroll at the canvas edge is not implemented; zoom out or pan first for distant targets.


### ADR-0192: Native plugins in the Studio with editor commands

**Status:** Accepted (2026-11-22). Closes the "plugin loading in the editor" part of the ROADMAP Studio maturity item and the first part of GAP-28.

**Context:** Native plugins (ADR-0078) loaded in the player, `simulate` and `serve`, and manifests already had an `"editor"` target, but the Studio loaded nothing: Play did not run plugin systems or serve `plugins.call`, and a plugin could not extend the Studio. Established engines separate runtime and editor code while letting one package ship both: Unreal modules declare a Runtime or Editor type, Unity keeps editor code in Editor assemblies, Godot editor plugins add menu items and tools; all of them integrate editor tools with undo.

**Decision:** Plugin API 1.1 adds `victus.editor.1` (`add_command`, `notify`), served only when `HostOptions.target == "editor"`, so one library adds Studio commands only inside the Studio. `PluginManager` stores commands (`<plugin>.<name>`, dropped with the plugin's other registrations on failure and shutdown) and `run_command` returns the plugin's `set_error` reason. The Studio loads editor-target plugins when a project opens (not in safe mode) and unloads them on close; Play unloads them and loads the player-target plugins fresh (systems after the audio systems, `plugins.call`/`plugins.has` wired into the play scripts); Stop keeps the play statuses, unloads them and reloads the editor plugins. A command captures the whole scene before and after and records one undo step only if the scene changed, because native code can change anything the scene interface allows. The Plugins panel lists manifests with Studio and last-Play state, reasons, registrations, Enabled (rewrites only `enabled` via `plugin::set_enabled`), Run buttons, a build hint and New Plugin (`plugin::scaffold`, moved from the CLI into the plugin library so the CLI and the Studio share one template, which now includes an editor command). Commands also appear in a Plugins menu and the command palette.

**Alternatives:** Keeping editor plugins loaded during Play: their state would leak into the game and differ from `victus run`. Per-call undo recording through the scene interface: every setter would need undo hooks; whole-scene snapshots already record other bulk edits. Automatic file watching: Windows locks a loaded DLL, so explicit Unload/Reload behaves the same on every platform.

**Evidence:** `victus_plugin_tests` ("editor hosts serve victus.editor.1 commands; players do not": registration rules, run, failure reason, notify, no interface or commands in a player host, cleanup on shutdown; "scaffold writes a buildable template and set_enabled edits only that field"), `victus_editor_tests -tc="studio plugins*"` (loads with the project, a command creates entities as one undo step with undo/redo, a failing command, Play swaps in a player copy without the editor interface, Stop restores, Enabled toggle, New Plugin, panel draws), `ctest -R victus_cli_plugins` (the template with its editor command builds and loads).

**Consequences:** Commands get the scene but not the selection and cannot add panels, inspectors or viewport drawing (a future `victus.editor.2`). Reload is manual. Editor plugins' systems do not tick while editing.

### ADR-0193: Visual UI Editor canvas in the Studio

**Status:** Accepted (2026-11-22). Closes the last open GAP-29 item and the UI editor part of the ROADMAP Studio maturity item.

**Context:** Game UI (ADR-0169 and earlier) was authored only through Inspector fields: anchors, pivot, position and size typed as numbers, with no view of the result except the game viewport. Established engines author UI on a dedicated canvas: Unity's RectTransform tool with its anchor preset picker (https://docs.unity3d.com/Manual/UIBasicLayout.html), Unreal's UMG Designer with screen-size previews (https://dev.epicgames.com/documentation/en-us/unreal-engine/umg-ui-designer-user-guide-for-unreal-engine), Godot's Control layout presets (https://docs.godotengine.org/en/stable/tutorials/ui/size_and_anchors.html).

**Decision:** A UI Editor window renders only the edited canvas through the same `GameUiRenderer` the player uses, into an editor texture at a chosen preview size (reference size, common desktop, phone and tablet sizes), so the canvas shows what ships. Editing works in the parent's local rect space through new headless helpers in `engine/gameui` (`local_rect`, `set_local_rect`, `set_anchors`, `parent_element`, `parent_size`, `placed_by_layout`), which rewrite `UiRect` offsets so the element keeps its on-screen rect under any anchors; changing anchors therefore never moves an element, as in Unity and Godot. Click to pick (topmost hit), drag to move, eight handles to resize, grid snap with Alt override, arrow-key nudges, Escape to cancel; each gesture records one undo step on release. Layout children only resize because the layout owns their position. Add creates the twelve element kinds under the selection (and a canvas if none exists) as one undo step. Play makes the canvas view only.

**Alternatives:** Drawing the UI with ImGui primitives: it would drift from the runtime renderer (fonts, rich text, clipping). Editing in the game viewport: it mixes 3D gizmos with UI and cannot preview other screen sizes.

**Evidence:** `victus_gameui_tests` ("gameui authoring: local rects round-trip and anchor changes keep the element in place", "gameui authoring: canvas, parent element, layout placement and parent size"), `victus_editor_tests -tc="studio UI editor*"` (add elements, preview sizes, drag move and resize with snap, anchors, undo/redo, 165 assertions; preview image checked by eye), full ctest.

**Consequences:** Single selection only; no alignment, distribute, style or theme tools; scroll-view children use the content-area approximation; no moderated user test yet.

### ADR-0194: Rectangle area lights, bulb radius and a Baked light mode

**Status:** Accepted (2026-11-22). Closes the area-light half of GAP-13 (cookies remain).

**Context:** Every local light was a point or a cone, so glossy materials showed pin-point highlights and soft window or panel light could not be authored; the gap audit called for rectangle lights in real time and baked area lights. Unreal ships rect lights, Unity HDRP and Godot 4.7 rectangle area lights (both use linearly transformed cosines, LTC), and Unity's Baked light mode moves a light's direct light into lightmaps and probes.

**Decision:** `GpuLight` keeps its 64-byte layout: `spot.y = 2` marks a rectangle whose width axis is sent as an angle around the emission direction relative to the branchless orthonormal basis of Duff et al. 2017 (the shader rebuilds it), with the half sizes in `spot.x`/`spot.w`; cluster bounds add the half diagonal to the range, which is measured from the nearest point of the rectangle. Diffuse light is the exact irradiance of the rectangle from its vector form factor (Lambert's edge sum with Heitz et al.'s rational fit of the edge term from the LTC reference code; an early version forgot that the fit already divides by \(2\pi\) and was caught by the point-light comparison), with partial horizon clipping approximated by a sphere of the same form factor (UE4's horizon wrap). Specular uses the representative point where the reflection ray meets the rectangle (clamped to it) with Karis 2013 energy normalisation per axis, \(\alpha' = \mathrm{saturate}(\alpha + h/(3d))\), a product of the two one-dimensional factors; point lights get a bulb radius with Karis's sphere representative point and \((\alpha/\alpha')^2\) (https://cdn2.unrealengine.com/Resources/files/2013SiggraphPresentationsNotes-26915738.pdf). Radiance is intensity / area, so a small panel matches a point light of the same intensity. Volumetric fog treats a rectangle as a one-sided Lambert emitter at its centre. The lightmap and probe baker samples rectangles as a 4-8 per side grid of shadowed Lambert points (soft shadows) through one sampling function shared by the receiver, bounce and probe paths, and `LightmapLight::baked` (from `LightComponent::baked`) bakes a light's direct light even without `include_direct`; runtime extraction drops baked lights only when the scene's lightmap is loaded.

**Alternatives:** LTC: the reference for glossy accuracy, but it needs two 64x64 fitted tables and two more texture bindings in every PBR variant including OpenGL ES 3.0, where the fragment stage has few samplers left; representative points are what UE4 shipped for years and keep the ES path. Real-time area shadows (PCSS from a spot-like frustum or ray tracing): large cost on the low-end targets; Baked mode gives soft shadows at no run-time cost. Monte Carlo per-texel jitter in the baker: noisier at equal cost than the fixed grid, whose banding is below the denoiser threshold at 12.5 cm cells.

**Evidence:** `victus_render_tests -tc="lightmap area*"`: baked irradiance under and beside a 1 m panel matches the exact polygon irradiance within 0.3% (checked to 6%), non-baked lights and back faces add nothing, and a 0.4 m box half way down leaves 23% / 70% / 100% of the light at 0 / 0.6 / 1.4 m where a point light is 0 / 100%. `victus_gpu_tests -tc="*area light*,*bulb radius*"`: a 4 x 0.3 m strip 1 m up reads 414 at 1.8 m along its width and 114 across it, and 102/432 once `right` turns to Z, facing away leaves the floor black, a 0.2 m panel at 4 m reads 606 vs 597 for a point light, glossy highlights grow from 31 pixels (point) to 208 (0.5 m bulb) and 215 (1.5 m panel) and sit on the mirror point, and a scene-authored area light round-trips width, height, baked and bulb radius and is lit without a lightmap. `victus_editor_tests -tc="studio area light*"`: command palette creation, Inspector and outline drawing, undo.

**Consequences:** No real-time area shadows; glossy highlights at grazing angles are slightly too wide compared with LTC. Baked lights pop in for a frame if a lightmap streams in late.

### ADR-0195: Spot light cookies in real time, fog and lightmaps

**Status:** Accepted (2026-11-22). Closes the cookie half of GAP-13 for spot lights (point and directional cookies remain).

**Context:** A spot light could only throw a round cone, so window frames, leaf dapple, stained glass and flashlight rings needed geometry or decals. Established engines project an image through the light: Unity's light cookies (2D textures for spot and directional lights, cube maps for point lights; https://docs.unity3d.com/Manual/Cookies.html), Unreal's light functions and IES profiles, Godot's light projectors (one atlas for all lights; https://docs.godotengine.org/en/stable/tutorials/3d/lights_and_shadows.html). Every PBR variant already binds all 16 fragment samplers SDL_GPU allows when a surface shader has four custom textures, so a cookie texture or atlas sampler had no free slot.

**Decision:** Cookies live in one storage buffer used as an atlas of 256 x 256 sRGB RGBA8 slots (64 slots, 16 MiB), like Godot's projector atlas but addressed by index. `SceneRenderer::set_cookie(key, image, version)` resamples the image in linear light (box filter when shrinking, bilinear when enlarging) and uploads only when something changed; `SpotLight::cookie` names the key and `SpotLight::right` the image's +X. Each cookie light appends one 64-byte record to the light buffer after the shadow matrices holding the projection's u, v and w rows (\(u = \tfrac12 + \tfrac12 x/(z\tan\theta_o)\), top along \(\mathrm{right}\times\mathrm{direction}\)) and the slot; the light's existing `spot.z` packs shadow tile + 1 + 4096 x (record + 1), so `GpuLight` stays 64 bytes and shadows and cookies combine. The PBR shader samples bilinearly with exact sRGB decoding per texel and multiplies the spot's radiance by the colour; volumetric fog injection uses the nearest texel so light shafts take the image's shape; the CPU lightmap baker bilinearly samples the same image with the same projection (`spot_cookie_tint`), so baked and real-time light agree. Scenes store `LightComponent::cookie` as a texture asset; extraction loads the smallest mip of at least 256 texels (sRGB-encoding linear textures), registers it once per load version and reloads on asset eviction. The Inspector shows a Cookie texture field for spot lights; `victus check` errors on missing or non-texture cookies and warns on cookies on other light types.

**Alternatives:** A sampler2DArray atlas with hardware filtering and mips: needs a 17th sampler in the largest variants and a separate path on OpenGL ES 3.0. Light functions as materials (Unreal): more flexible but a shader per light and no baking. Per-light textures bound by draw: breaks clustered shading, where any fragment may see any light.

**Evidence:** `victus_gpu_tests -tc="*cookie*"`: a 64 x 64 quadrant cookie leaves the white quadrant at 663 (the same as without a cookie), the red one at r 222 g 0 and the black half at 0; turning `right` to +Z rotates the image; a shadowed cookie light reads 663 and 0 behind a blocker; unknown keys are counted in `missing_cookies`; a scene-authored cookie texture asset round-trips and renders white 684, red r 230 g 0, black 0 with `light_cookies` 1; fog glow at the two halves is 30.19/30.19 without and 29.94/1.17 with a half-black cookie. `victus_render_tests -tc="*cookie*"`: a baked red-right cookie leaves 0.548/0.548 on the white side and 0.548/0 on the red side where the plain spot gives 0.548. `victus_export_tests -tc="validate: light cookies*"`, `victus_editor_tests -tc="studio area light*"` (Cookie field draws), full ctest.

**Consequences:** No mip maps: small distant projections alias (the 256 resample limits it). Spot lights only; point (cube) and directional cookies, IES profiles and animated cookies are future work. At most 64 distinct cookies per renderer; extra ones are drawn without a cookie and counted.

### ADR-0196: Screen-space reflections on water

**Status:** Accepted (2026-11-22). Closes the reflection half of GAP-16 for water (opaque glossy surfaces and an FFT ocean remain).

**Context:** Water (ADR-0095) reflected only the environment cube or the analytic sky, so docks, boats and cliffs had no mirror image and the surface looked pasted over the scene. All three established engines use screen-space reflections, with planar reflections as a costlier option: Unreal's SSR and Lumen screen traces, Unity HDRP SSR and URP's screen-space reflections arriving in 6.7 LTS (UNITY_UNREAL_2026_11), Godot's SSR in its Forward+ renderer. The water pass already samples a copy of the opaque HDR colour and the opaque depth (refraction), so the inputs a screen-space trace needs are bound with no extra pass.

**Decision:** `water.frag` traces the reflected ray in world space for `RenderSettings::ssr_steps` points with quadratically growing spacing (more samples near the surface where contact matters, like the distance-based step growth in McGuire and Mara 2014's screen-space ray marcher), each projected with the jittered view-projection that wrote the depth buffer. A point is a hit when it lies behind the opaque surface by less than `ssr_thickness` plus 2% of the distance plus the step length, compared in camera distance so the test does not depend on the depth encoding; six bisection steps refine the hit. Rays start at a per-pixel interleaved-gradient offset (Jimenez 2014) that TAA averages. The hit colour comes from the opaque scene copy; confidence fades over the outer 8% of the screen and the last quarter of `ssr_max_distance`, and blends to the existing environment reflection, so misses never go black. Water itself is not in the depth buffer yet (its depth pass follows), so rays do not hit the surface they start from. Tiers: off on Low, 16 / 32 / 48 steps on Medium / High / Ultra over 60 m; the render path report lists `ssr`.

**Alternatives:** Planar reflections (re-rendering the scene mirrored per water plane): exact and off-screen-correct, but doubles draw calls per surface and fails on wavy water; worth adding later as an Ultra option for single large lakes. Hierarchical-Z tracing: fewer taps for long rays but needs a depth pyramid at full resolution every frame (the existing Hi-Z is for occlusion culling and only exists with the prepass on). A separate half-resolution SSR pass: needed for opaque surfaces (normals and roughness), not for water, which already knows its normal per pixel.

**Evidence:** `victus_gpu_tests -tc="gpu water*"`: a glowing pillar in calm water seen at a grazing angle gives 140 green water pixels with SSR and 0 without at 160x96, the water just below the pillar's foot reads green 220 vs 84, the pillar itself is unchanged, and the path report says Reduced on 32 steps and Off when disabled; `build/test_output/water_ssr.png` checked by eye (full mirrored height). `victus_render_tests -tc="*render path*"`: Low lists `ssr off (quality_tier)`, High is Reduced, Ultra "48 steps over 60 m on water", no water is NotNeeded. Full ctest.

**Consequences:** Only what is on screen and in front reflects; objects behind others or off screen show the environment. Reflected surfaces use the opaque colour before transparent effects, so particles and glass do not reflect. Rough water does not blur reflections beyond the ripple normals (the scene copy has no mips). Opaque glossy surfaces still reflect probes only (next step: a normal and roughness target from the depth prepass).


### ADR-0197: World-space triplanar mapping and CC0 starter materials

**Status:** Accepted (2026-11-22). Addresses the "flat-coloured boxes under a grey sky" look of the 3D templates (docs/images/nocode_3d.jpg, sample_arena.jpg).

**Context:** Template scenery is built from scaled cube primitives. A cube's UVs span 0..1 per face whatever its scale, so any texture on a 10 x 1 x 10 m island stretched 10:1 on the sides. That is why every template used plain base colours, and why new projects looked far worse than a fresh Unreal (Starter Content, Megascans), Unity (URP sample scene) or Godot project. All three engines solve the problem for blockouts and terrain with triplanar or world-aligned projection: Unreal's `WorldAlignedTexture` / `WorldAlignedNormal` material functions, Unity's Triplanar node in Shader Graph, Godot's `uv1_triplanar` / `uv1_world_triplanar` on StandardMaterial3D (https://docs.godotengine.org/en/stable/tutorials/3d/standard_material_3d.html#triplanar-mapping). The engine also shipped no textures or HDR sky a template could use; the CC0 ambientCG sets in samples/reference_scenes are sample content only.

**Decision:** `MaterialAsset` gains `triplanar` (bool) and `triplanar_sharpness` (1..64, default 4). Both are instance-overridable fields and are written to `.vmat` only when they differ from the defaults. When `triplanar` is on, `pbr.frag` projects every texture (base colour, ORM, normal, emissive) from world-space position along X, Y and Z. `uv_scale` is the number of repeats per metre and `uv_offset` still applies. The three samples are blended with weights \(|n|^k\), normalised, where \(k\) is the sharpness. Normals use the whiteout blend (Golus 2017, "Normal Mapping for a Triplanar Shader"): each tangent-space normal is swizzled into its projection plane, with sign fixes so a right-handed normal map does not flip on negative faces, and the result is added to the geometric normal. The flag travels in the free `vec4 mapping` at the end of the material UBO and is part of the material key, so batching and the material cache stay correct. `victus::project` embeds five 1K CC0 ambientCG sets (grass, rock, planks, metal, paving; ORM-packed, OpenGL normals) and a 1K CC0 Poly Haven HDR sky (`engine/project/data`, ~6 MB). `add_starter_material_files` writes them into the 3D and No-Code 3D templates with fixed UUIDs. Both templates use the sky as `environment_map` for the background and image-based light. The No-Code 3D level's islands become rock blocks with a thin grass turf on top (visual only, no collider, so gameplay geometry is unchanged). Its stepping stones are rock, the bridge is planks, the wall is paving and the turret is metal. The Studio material panel adds a Triplanar checkbox and a Blend Sharpness slider.

**Alternatives:** Box-mapped UVs generated per entity from its scale: correct only for unrotated, unsheared cubes and needs a mesh per size. Object-space triplanar: textures would stay on moving objects, but scale handling needs the full model matrix per fragment. It is the natural follow-up for dynamic bodies. Bundling textures from the asset store at project creation: needs the network and would make `victus new` non-deterministic.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Three texture fetches per map instead of one (up to 12 extra samples for a fully textured material). Projection is in world space, so textures slide across moving or animated objects; the template crates stay untextured for that reason. The shadow-alpha and TAA reactive passes still use mesh UVs, so alpha-tested triplanar materials cut out by the mesh UV. Surface shaders see the mesh UV in `si.uv`. The engine binary grows by ~6 MB.

### ADR-0198: Orion and Nova become Frame mannequins

**Status:** Accepted (2026-11-22). Supersedes the look of ADR-0179 (the pipeline, skeleton, clips, sockets, asset paths and UUIDs stay).

**Context:** The ADR-0179 starters were realistic human pilots. Without subsurface scattering, strand hair or eye shading in the renderer they read as uncanny, and they did not show what the engine renders well. Engine sample characters are usually stylised test dummies for this reason: Unreal's Manny and Quinn mannequins, Unity's Robot Kyle, Godot's demo robots. The starters should be mannequin-style characters that showcase the engine and look more detailed.

**Decision:** `tools/characters/mannequin.py` turns the fitted MakeHuman body into a Frame mannequin with three parts, one primitive and material each. **Frame** is the body smoothed with Taubin smoothing (no nipples, navel or toes; the fingers keep their shape) plus a featureless head shell: the head's Gaussian-blurred occupancy volume (13 mm) shrink-wrapped by a 22x22-per-face quad cube-sphere and cut flat under the jaw. **Armor** is 23 plates grown as shells from body regions bounded by planes and a bone-segment radius per plate (`plate_regions`). Each plate is offset 4.2 mm along the rest normal, snapped to its planes at the edge and rolled under, and keeps the source vertex's skin weights. Armor also holds the boots, ear pods and a back core. **Visor** is a glass shell over the face plus emissive eye and mouth glyphs whose 26 blend shapes keep the ARKit names (`eyeBlink_L`, `jawOpen`, `mouthSmile_R`, ...), so the facial clips drive a face display. `mannequin_materials.py` bakes the detail per texel. Frame gets a hexagonal micro-weave, ribbed flex zones and limb piping with light lines. Armor gets bevels and inset grooves (lit on the larger plates), limb stripes, a chest chevron, boot soles and machined pods and core. Visor gets smoked glass with scan lines. Emissive strengths are 3, 4 and 6. The face clips now also key `jawOpen` from the jaw angle. `PIPELINE_VERSION` becomes 4.

**Alternatives:** (1) A CC0 base character pack (Quaternius Universal Base Characters): stylised low-poly, a different skeleton, and it would not exercise the pipeline. (2) Keep the humans and add skin SSS and strand hair first: months of renderer work before the templates look good. (3) A plain smooth Manny-style dummy: less to show (no emissive, layered materials or blend shapes).

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Three skinned draws per character instead of nine, and 12 texture maps instead of 19. The separate equipment nodes (`<Name>_Boots/Gloves/Belt/Backpack`) are gone, so scripts that looked them up get nil. The face has no eyes or mouth geometry, so `Eye.L/R` and `Jaw` still animate but move nothing visible. The human-pilot modules (`assemble.py` parts, `materials.py`) stay in the tree but are not built.

### ADR-0199: Screen-space reflections on opaque glossy surfaces from the TAA history

**Status:** Accepted (2026-11-22). Completes the screen-space half of GAP-16 (planar reflections and an FFT ocean remain).

**Context:** After ADR-0196 only water traced screen-space reflections. Polished floors, metal and wet surfaces reflected the environment cube or a box-projected probe, so objects standing on them had no mirror image and steel pillars looked like they were reflecting an empty sky. Unreal (SSR and Lumen screen traces), Unity HDRP (SSR) and Godot's Forward+ renderer all trace opaque surfaces. The usual design needs a normal and roughness G-buffer target written by the depth prepass plus a separate trace and composite pass. VICTUS renders forward and its prepass is depth only, without material bindings.

**Decision:** `pbr.frag` traces the reflection itself, against last frame's TAA-resolved HDR colour and the linear depth history TAA already keeps (ADR-0147). Unreal's SSR also reads the previous frame's scene colour. The reflected ray is marched in world space with quadratically growing steps, `max(ssr_steps / 2, 8)` of them, each point projected with last frame's unjittered view-projection. Clip w equals the linear depth the history stores, so the hit test uses the same rule as water: behind the stored surface by less than `ssr_thickness`, plus 2% of the depth, plus the step length. Five bisection steps refine the hit. A per-pixel interleaved-gradient start offset, varied over 64 frames, is averaged by TAA. Confidence fades over the outer 8% of the screen, over the last quarter of `ssr_max_distance` and from 60% to 100% of the new `RenderSettings::ssr_max_roughness` (default 0.5; 0 turns opaque reflections off). The hit radiance replaces the prefiltered environment sample before the split-sum BRDF, horizon and specular occlusion terms, so Fresnel and metal tint stay exact and misses fall back to probes. Both inputs bind after the surface-shader textures (`12 + VX_CUSTOM_TEXTURES`), and the storage buffers move two slots up. The trace runs only where TAA runs (High and Ultra; capture mode never) with a perspective camera, and not on OpenGL ES, whose 16-unit devices have no spare texture units. The render path report adds `ssr_opaque` with the reason it is off, and `SceneStats::opaque_ssr` records it.

**Alternatives:** A normal/roughness MRT on the forward pass with a separate half-resolution trace and composite: no one-frame lag and the trace is shared by overlapping fragments, but every opaque, skinned, lightmapped, surface-shader and MSAA pipeline gains a second colour target, and compositing needs the environment term that was already added. Planar reflections: exact, but a scene re-render per plane. Hierarchical-Z tracing: fewer taps for long rays, but needs a full-resolution depth pyramid every frame.

**Evidence:** `victus_gpu_tests -tc="gpu opaque ssr*"` (Vulkan lavapipe): a glowing pillar on a mirror-smooth metal floor gives 297 green floor pixels below its foot with opaque SSR and 0 with `ssr_max_roughness = 0`. The floor just below the foot reads g 255 vs 60. The path report is Off on the first frame (no history), Active afterwards, and Off/Requires on Medium (no TAA). `build/test_output/opaque_ssr.png` was checked by eye. The 3D and Multiplayer templates' steel pillars reflect the paving and the characters at `--quality high`.

**Consequences:** Reflections lag the scene by one frame and use post-TAA colour, so fast-moving objects leave a slight trail in mirrors. Only what was on screen last frame reflects. Rough surfaces do not blur the hit (the history has no mips), which the roughness fade hides. Every fragment smoother than the limit pays the trace, including overdraw without the depth prepass. Medium, Low and GLES keep probe reflections only.

### ADR-0200: Crowd agents draw baked skin palettes

**Status:** Accepted (2026-11-22). First slice of GAP-10 in docs/audits/ENGINE_LANDSCAPE_AND_GAP_AUDIT.md.

**Context:** Every animated character costs one entity per joint, an Animator evaluation, a hierarchy update and a palette upload each frame (for Orion and Nova, 60 joints). A city needs thousands of pedestrians on a phone CPU. Engines handle this with vertex-animation textures or baked bone-matrix textures played per instance on the GPU. Unreal's City Sample does it with Mass and animation-to-texture, and three-vat is a public example of the technique.

**Decision:** A rig-encoded bake. `animation::bake_crowd` samples a clip at 30 fps, evenly over `[0, duration]` and at most 1800 frames per clip. For each frame it stores the skin matrix of every joint (joint model-space world × inverse bind): the palette GPU skinning already reads. Frame 0 is the bind pose. `GpuAssetCache::crowd_clip` bakes one (model, skin, clip) the first time any agent asks for it. It uploads the bake once into a storage buffer and keeps it until the model is evicted or reloaded. The new `CrowdAgent` component (model, skin, clip, time, speed, playing, loop, tint, cast_shadows) has no joint entities and no MeshRenderer. `update_crowd`, run by AnimationSystem, only advances its time. `extract_scene` draws every mesh of the skin with the model's materials × tint through a new `SceneRenderer::submit_skinned` overload. That overload takes an external palette buffer and a first joint (`frame × joints`). Batches merge only when the palette buffer matches, so the agents of one clip become one instanced draw per mesh and pass. Motion vectors compare frame offsets. On GLES the buffer goes through the existing storage-buffer texture mirror. Clip bounds (the union over all frames) are used for culling.

**Alternatives:** (1) Per-vertex position textures (classic VAT): exact for any deformation, but memory grows with vertex count × frames and every LOD needs its own bake. (2) Pose the agents with the job system and upload per-agent palettes: no quality loss, but CPU and upload cost stay linear in agents × joints. (3) Mass-style ECS with animation LOD and switching to full Animators near the camera: planned on top of this slice.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** About 4 KB per baked second for a 2-joint rig and about 115 KB for Orion's 60 joints (64 B × joints × 30 frames). Bakes over 64 MB are refused. Agents have no cross-fades, blend spaces, layers, IK, root motion or morph targets, and poses snap to the nearest 1/30 s. Switching clip is a hard cut, and there is no automatic hand-off to a full Animator near the camera yet. Impostor cards for distant agents are GAP-11.

### ADR-0201: Point and directional light cookies

**Status:** Accepted (2026-11-22). Closes the remaining cookie half of GAP-13 (IES profiles and real-time area light shadows remain).

**Context:** ADR-0195 gave spot lights cookies; point lights still shone evenly in every direction and the sun lit the ground uniformly, so lamp shades, cage lanterns, leaf dapple under trees and window-frame patterns across a whole level needed geometry. Unity takes a cube map cookie on point lights and a tiled 2D cookie with a size on directional lights (https://docs.unity3d.com/Manual/Cookies.html); Unreal does the same with light functions; Godot projects point lights through its projector atlas with a panoramic mapping. ADR-0195's storage-buffer atlas already holds sRGB 256 x 256 slots and the light buffer already carries cookie records, so both new kinds fit without a new binding.

**Decision:** `PointLight::cookie` names a registered atlas slot and `forward` / `right` orient it. The image wraps around the bulb as a latitude-longitude panorama (Godot's mapping, no cube map: one 2D slot, no seams between faces, the same image assets as spots): \(u = \tfrac12 + \operatorname{atan2}(x, z)/2\pi\), \(v = \arccos(y)/\pi\) in the light's (right, up = right x forward, forward) frame, wrapping horizontally. The cookie record (one 64-byte entry after the shadow matrices, as for spots) holds the three axes and the slot with `spot.y = 1` marking the panoramic kind; `spot.z` packs shadow tile and record exactly like spots, so shadowed point lights keep both. `DirectionalLight::cookie`, `cookie_size` (metres per repeat), `cookie_right` and `cookie_offset_x/y` (scroll) go in two new `Lighting` vec4s; the shader tiles the image over the plane facing the sun (wrapping both axes) and multiplies the sun term after shadows, clouds and contact shadows. Sampling is the shared bilinear `cookie_bilinear` with exact sRGB decode. Scenes reuse `LightComponent::cookie` and add `cookie_size` (saved only for directional lights when not 10 m); extraction orients point cookies by the entity's -Z / +X and the sun cookie by its +X, through one `cookie_key` helper that registers images for all three kinds. The Inspector shows Cookie on spot, point and directional lights (plus Cookie Size for the sun); `victus check` now warns only on cookies on area lights.

**Alternatives:** Cube map cookies (Unity): six times the texels per light, a seventh sampler or six atlas slots, and authors must make cube maps; panoramas cover the same use with one image. Projecting the sun cookie through the shadow cascade matrix: ties the pattern's scale to the cascade split; a world-space tile size is what Unity and Unreal expose.

**Evidence:** `victus_gpu_tests -tc="*cookie*"` (Vulkan and GLES): a quadrant cookie on a point light 1.5 m above the floor leaves the -X side red (r 237 g 0, open 711) and +X black (0); turning the light to face +X moves the red half to -Z; a shadowed cookie point light keeps the pattern; an unknown key is counted and the light drawn plain. The sun with a 2 m cookie lights the white quadrant at 663 (the same as without), the red at r 223 g 0, the black at 0, repeats 2 m away (663) and swaps columns when scrolled by 1 m. A scene with spot, point and directional cookies round-trips `cookie_size` and registers three cookie uses of one image. `victus_export_tests -tc="validate: light cookies*"`: area lights warn, point lights do not.

**Consequences:** Volumetric fog and the lightmap baker still apply only spot cookies (point and sun cookies are real-time on surfaces). The sun cookie has no mips, so very small tile sizes alias at a distance. Panoramas squeeze the image at the poles straight above and below the bulb.

### ADR-0202: Procedural city from one seed

**Status:** Accepted (2026-11-22). First slice of GAP-20 in docs/audits/ENGINE_LANDSCAPE_AND_GAP_AUDIT.md; also feeds GAP-22 (traffic network) and GAP-10 (crowd pedestrians).

**Context:** The S1 showcase is a city full of traffic and people. VICTUS had a lane graph with signals and IDM drivers (ADR-0167) and crowd agents (ADR-0200), but no way to make the city itself: every road, block and building would be placed by hand. Unreal's City Sample builds its city with Houdini rules outside the engine; PCG graphs in Unreal 5 run inside it.

**Decision:** A new `procgen` module (layer 6). `generate_city(CitySettings)` runs one deterministic pass with its own SplitMix64 generator (no `std::` distributions, so the same seed gives the same city on every platform): an irregular road grid where every `avenue_every`-th line is a wider avenue; blocks as raised kerb plates with a sidewalk ring; lots along each frontage (two back-to-back rows in shallow blocks, a perimeter ring around a courtyard in deep ones); one building per lot whose floor count falls off with distance from the centre, with setback tiers on tall towers; some blocks become parks; street lights and trees along the sidewalks; one closed walking loop per block. `build_city_meshes` merges everything into one vertex-coloured mesh per (cell, layer) for Ground, Buildings, Props and Foliage, with per-floor window bands, roof units and lane markings. Every quad's winding is chosen from its intended outward normal, so back-face culling keeps the right side. The `City` component builds it all under its entity on the first simulation tick ("procgen.update"): procedural mesh entities, optional static box colliders for the ground, kerbs and every building tier, a traffic lane graph built from the road grid with `vehicles` agents (the first child is the vehicle template, as with `TrafficNetwork`), and `pedestrians` CrowdAgents that walk the sidewalk loops. Generated entities carry the new `scene::TransientComponent`, which `Scene::save` and `save_subtree` skip with their descendants, so a saved scene holds only the settings and regenerates identically on load.

**Alternatives:** (1) A general node graph (Unreal PCG, Houdini): more flexible, but a large editor and runtime project before anything is visible; the fixed pipeline can become nodes later. (2) Building kits from authored modules: better looking, but needs an art set the engine does not have yet; vertex-coloured massing works with no assets and keeps the triangle count low. (3) Writing the output to `.vworld` streaming cells: needed for very large cities, but regeneration from the seed takes milliseconds, so this slice keeps the output in memory and only splits meshes by cell for culling.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Cities are grids of rectangles: no curved or diagonal roads, no terrain following (ground at y = 0), no bridges or interiors. Buildings are boxes with painted window bands, not modelled facades, and there are no emissive windows at night (GAP-14). Pedestrians loop around one block each and never cross roads; vehicles do not yield to them. The city only appears once the simulation ticks, so the Studio viewport shows it in Play only. Colliders are one static body per box, which is fine for hundreds of buildings but not yet for city sizes of tens of thousands.

### ADR-0203: Clear coat layer in the forward PBR shader

**Status:** Accepted (2026-11-22). First step of the layered material model (sheen, anisotropy and subsurface scattering remain).

**Context:** VICTUS shaded every surface with one metallic-roughness GGX lobe. Lacquered and glazed surfaces (car paint, varnished wood, glazed ceramic, glossy plastic, visors) have two: a rough or coloured base and a sharp, colourless reflection from a thin transparent coat. One lobe forces a choice between a blurry highlight and a mirror-smooth base. Unreal (Clear Coat shading model), Unity HDRP (Lit coat mask), Filament and glTF (`KHR_materials_clearcoat`) all have a coat. The redesigned Orion and Nova (ADR-0204) are white ceramic with a black glass visor and needed it to read as glazed rather than painted.

**Decision:** `render::Material` gains `clearcoat` (0..1) and `clearcoat_roughness`, carried in a new `layers` vec4 at the end of the material uniform block. `pbr.frag` adds Filament's coat model: a second GGX lobe with a fixed F0 of 0.04 and Kelemen visibility, along the interpolated vertex normal (lacquer over moulded detail stays smooth on a normal-mapped base). The base lit by each light is scaled by `1 - Fc` and the coat's lobe added, for the sun (under the same shadow, cloud and contact terms), point, spot and sphere lights. Image-based light gets the coat's own split-sum term from the environment or probe, prefiltered at the coat roughness, which takes the base's screen-space reflection hit where opaque SSR traced one (ADR-0199). It has its own specular occlusion and horizon fade, and scales the base ambient by `1 - Fc(view)`. `.vmat` gains `clearcoat` and `clearcoat_roughness` (omitted at their defaults 0 and 0.03, so older files round-trip; both clamp to 0..1 and inherit through instances); the Studio material panel gains Clear Coat and Coat Roughness sliders. The glTF importer reads the `KHR_materials_clearcoat` factors into `ModelMaterial` and warns that coat textures are ignored; the cooked model format becomes version 11. Area lights (ADR-0194) light the base only.

**Alternatives:** (1) A shading-model enum with a separate pipeline per model, as Unreal does: no cost for uncoated surfaces, but doubles the pipeline permutations VICTUS already compiles per material feature. The branch on a uniform is coherent per draw and costs nothing when `clearcoat = 0`. (2) A coat normal map and coat textures: more expressive, but two more texture units, which the GLES path does not have.

**Evidence:** `victus_gpu_tests -tc="gpu clear coat*"` (Vulkan lavapipe) renders a rough blue sphere with no coat, a glossy coat and a satin coat: the brightest sphere pixel reads g 117, 226 and 174, the satin coat's highlight covers 232 pixels brighter than the bare base's peak + 30 against 6 for the glossy coat, and away from the highlight the coat never brightens the body. `victus_asset_tests -tc="*clear coat*"` covers the `.vmat` round trip, clamping and inheritance. `build/test_output/clearcoat_*.png` were checked by eye.

**Consequences:** The coat adds a second specular evaluation per light and one more environment sample for coated pixels only. Its reflection follows the vertex normal, so a coat over coarse normal-mapped bumps looks like resin poured over them; that is the intended look but there is no way to have a coat that follows the normal map. Area lights do not add a coat highlight yet.

### ADR-0204: Helmeted Frame 01 / Frame 02 redesign of Orion and Nova

**Status:** Accepted (2026-11-22). Refines ADR-0198 (same pipeline, skeleton, clips, sockets, asset paths and UUIDs).

**Context:** The user supplied a design sheet ("VICTUS Frame Series": Orion Frame 01 and Nova Frame 02) and asked for the final character redesign. Against it the ADR-0198 mannequins had a featureless head shell with a small faceplate, thin plates that read as stickers, small shoulders and no helmet; Nova used graphite plates with copper and amber where the sheet has pearl ceramic, silver and violet.

**Decision:** The head shell leaves the Frame (which now stops at the neck) and becomes a helmet in Armor: the convex hull of the head's blurred occupancy volume (removing the face's concavities), puffed outward and shrink-wrapped by a 30x30-per-face quad cube-sphere, Taubin-smoothed and given a rolled lip. A wraparound visor window (from just above the eye line to below the jaw, 64 degrees to each side) is cut out and filled by a black glass pane in Visor, with the eye and mouth glyphs lying on the glass; ear pods with light rings sit on the helmet's sides. The plates get a per-plate thickness (4.5 mm on the hands to 18 mm on the shoulders; Nova's 20% thinner), a wider chest, a wider and taller back, larger shoulders, forearms that wrap further, thigh plates turned to the outside of the thigh, and new calf plates (25 plates). Textures add composite seams in the undersuit's weave, Voronoi panel lines, graphite inserts and metal fasteners on the plates, and graphite helmet side panels with a lit front edge, a crest ridge and vents. Colours follow the sheet: Orion white ceramic, graphite, brushed metal, cyan; Nova pearl ceramic, graphite, silver, violet. Armor and Visor export `KHR_materials_clearcoat` (0.65 / 0.06 and 1.0 / 0.02) for the engine's coat (ADR-0203). Heights are now to the top of the helmet: Orion 1.777 m, Nova 1.685 m. `PIPELINE_VERSION` becomes 5.

**Alternatives:** Keep the head shell and add a helmet as separate equipment: the face display would sit behind two surfaces, and the helmet is part of the design, not an accessory. Model the helmet by hand in Blender: not reproducible by the pipeline and would not follow each character's head proportions.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** About 26k more triangles per character at LOD 0 (182k and 186k, inside the 140k-190k test budget) and about 1 MB more per GLB. `Socket.Head` is now the top of the helmet, 1-1.5 cm higher than before. The characters stand taller by the helmet's thickness, which the templates' uniform scaling to the capsule absorbs.

### ADR-0205: Cloth sheets on Jolt soft bodies

**Status:** Accepted (2026-11-22)

**Context:** GAP-26 listed cloth as missing. Flags, banners, curtains and capes are common in games, and Jolt 5.7.0 (already the 3D backend) ships an XPBD soft-body solver with distance, bend and long-range-attachment constraints, collision against rigid bodies and sleeping.

**Decision:** A `ClothComponent` describes a rectangular sheet (size, segments, pin pattern, mass, stretch/shear/bend compliance, damping, friction, gravity scale, thickness, solver iterations, wind, wind drag, turbulence, double-sided, layer/mask). `PhysicsWorld` builds one Jolt soft body per sheet from `SoftBodySharedSettings` cached by an FNV hash of the shape, so identical sheets share constraints. Pinned vertices have zero inverse mass and follow the entity transform each step (driven by velocity, snapped if they jump more than 1 m); pinned sheets get long-range attachments so they do not stretch. Before each step a per-face aerodynamic force pushes along the face normal by the relative wind, with seeded gusts and a small cross-wind flutter so edge-on flags still lift. After each step the simulated vertices are written to the entity's `ProceduralMeshComponent` (smooth normals, mirrored back faces when double-sided); sleeping sheets are skipped. Scripts get `entity_cloth_state`, `entity_cloth_impulse` and `entity_set_wind` in API 1.1.

**Alternatives:** (1) A custom Verlet mass-spring solver: simple, but would duplicate collision against Jolt bodies and stretch under load without LRA. (2) GPU cloth in a compute shader: faster for many sheets, but no rigid-body collision or headless tests, and SDL_GPU compute is not available on every backend we target. (3) Skinned clothing on characters: needs skinning-to-soft-body binding; deferred to a later slice on top of this one.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Only rectangular grids; no arbitrary cloth meshes, tearing, self-collision or skinned clothing yet. Each step publishes a new procedural mesh, so the renderer re-uploads the sheet every frame until a streaming path exists. Cost scales with particles × iterations on the physics thread (about 0.6 ms for a 32×32 sheet on the 2-core sandbox).

### ADR-0206: Dual quaternion skinning and safe skeleton extension

**Status:** Accepted (2026-11-22)

**Context:** The character brief asks for creatures, androids and mechanical rigs with facial, toe, roll, IK, secondary and equipment bones, without breaking Orion and Nova. Skinning was linear blend only: a forearm rolled past about 120 degrees collapses ("candy wrapper") and bent elbows and knees lose volume. Adding a bone meant re-authoring the GLB in Blender, and nothing checked that existing joint indices, sockets, clips and deformation survived.

**Decision:** (1) `render/skinning.hpp`: dual quaternion skinning on the GPU and CPU. A palette entry is either an LBS matrix or a DQ joint (column 0 the rotation quaternion, 1 the dual part, 2 the scale, 3 = (0,0,0,-1)); every skinned vertex shader (mesh, depth, shadow, motion vectors, surface template) calls one `victus_skin()` that blends matrices or dual quaternions (antipodality fixed against the first influence, then normalised) from that marker, so no shader variants or vertex format change. `SkinnedMeshComponent::method` (`linear` | `dual_quaternion`) chooses per mesh; the runtime converts the palette with `encode_dq_palette` before upload. The same file has the CPU skinner (fallback, tests, diagnostics), weight analysis/normalisation/influence limiting, per-joint weight heatmaps and deformation metrics (volume, triangle area extremes, collapsed and flipped triangles). (2) `assets/skeleton.hpp`: skeleton inspection (inferred bone roles: twist, finger, toe, face, eye, jaw, tongue, IK target/pole, socket, secondary, mechanical, corrective, tail, wing, ear), a layout hash, posing helpers, and transactional `apply_skeleton_edits` (add / rename / reparent / remove). Added bones append to the node list and skin so every existing node and joint index stays valid; deforming additions can take a smooth share of a parent's weights, but never from a vertex whose four slots are full (that would change existing poses). Reparenting keeps the world rest transform and re-bakes clip channels; removal hands weights to an ancestor and keeps the skin slot by default. Core starter joints are protected unless forced. `SkeletonMigration` (JSON, `victus.skeleton_migration`) versions a set of edits and refuses a model whose layout hash differs; `check_skeleton_compatibility` reports missing or moved bones, changed parents, renumbered joints, moved sockets and lost channels.

**Alternatives:** (1) Spherical blend skinning or optimised centres of rotation: better than DQS at bulging, but they need per-vertex precomputed centres (a vertex format change and a cook step); left for later. (2) Corrective blend shapes only: already supported through morph targets, but needs authored shapes per rig. (3) Editing skeletons only in Blender: keeps one source of truth but gives no migration or validation story for shipped projects.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** DQS ignores non-uniform scale shear (scale is blended linearly per joint), is about three times the CPU-skinning cost of LBS in our scalar code, and bulges slightly at bent joints. Skeleton edits run on cooked models; the importer hook, CLI and Studio skeleton panel come in follow-up units. The starter GLBs are unchanged.

### ADR-0207: Reference creature and mechanical rigs, verified in the runtime renderer

**Status:** Accepted (2026-11-22)

**Context:** ADR-0206 measured deformation on a test tube and on Orion with the CPU skinner. The character brief asks for creature and mechanically articulated characters and a more complex humanoid, verified in the runtime renderer rather than by an importer accepting a file, with CPU, GPU and memory costs. The repository had no non-humanoid skinned asset, and the GPU skinning tests compared a two-joint tube only.

**Decision:** (1) `assets/reference_rigs.hpp` builds two rigs in code, so every bind transform and weight is known: a quadruped creature (38 joints: spine, two-joint neck, head, jaw, ears, a seven-joint tail, four five-segment legs, a jiggle belly; 4,516 vertices of closed tubes with smooth two-bone blends at every joint; Walk, Sit and Shake clips) and a mechanical loader (13 joints: turret, boom, stick, rolling wrist, two claw hinges, a two-part piston and four wheels; every part a box weighted 100% to one joint; Work and Spin clips). `complex_humanoid_extension()` is the 19-bone extension of ADR-0206 (facial bones, tongue, toe segments, forearm roll joints, a secondary antenna chain, IK targets, poles and an equipment socket), now shared by tests, benchmarks and tools. (2) `gpu_rig_deformation_tests` renders each pose four ways in the real SceneRenderer (GPU LBS, GPU DQS, and the CPU-skinned pose of each drawn as a static mesh, lit with shadows) and requires the GPU images to match the CPU references; it also checks that the two methods give different images where they should (twisted tail) and identical ones where they should not (rigid mech). (3) The CPU DQS skinner converts each palette matrix to a dual quaternion once per call instead of once per influence. (4) `victus skeleton quadruped|mech` and benchmarks `animation/rig_pose_*`, `animation/skin_cpu_*` and `scene/frame_16_quadrupeds_640p_*`.

**Alternatives:** (1) Ship creature GLBs authored in Blender: closer to production assets, but the weights would be opaque to the tests and the file would need a licence and a cook; procedural rigs can still be exported later. (2) Compare GPU output against stored golden images: brittle across drivers; comparing against a CPU reference rendered the same frame on the same device isolates skinning.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Measured, DQS is not uniformly better: on the quadruped's Sit clip (hind knees bent about 125 degrees) DQS collapses two triangles on the inside of the bend where LBS collapses none, while on twists it is far better. That keeps the per-mesh choice and motivates joint-angle corrective shapes (a later unit). GPU timings come from Mesa's software rasteriser only and do not show the cost of DQS on real hardware.

### ADR-0208: Viewport bone and weight overlays, pose editing and socket moves in the Studio

**Status:** Accepted (2026-11-22)

**Context:** ADR-0206 gave the Studio a Skeleton card with a bone list, skinning method, deformation check and "add bone as migration", but no way to see the skeleton or its weights on the character, to pose it, or to adjust a socket. The rigging brief asks for bone visualisation, weight inspection, pose editing and socket editing without modifying the source model.

**Decision:** (1) `Editor::skeleton_overlay_lines` draws each bone of the selected character from its parent in the current scene pose, read from the scene's joint entities, so it shows whatever the animator, IK or the user's pose has done. Colours follow `infer_bone_roles`: sockets yellow with a cross, IK targets and poles cyan, mechanical orange, face pink, secondary green, other bones grey, and the card's selected bone white. View > Bones and the command palette toggle it. (2) `weight_overlay_points` CPU-skins the character's meshes with the scene's joint transforms and colours an even subsample (at most 4,000 vertices) with `weight_heatmap_colors` for the selected bone, drawn as small ticks (View > Skin Weights). The cooked geometry is cached per model and reloaded when a migration changes it. (3) `pose_bone` sets a joint entity's local rotation as one undo step; `reset_skeleton_pose` restores every bone's rest transform from the model in one step. The card's Pose section applies X/Y/Z degrees on top of the rest rotation. (4) A new skeleton edit, `BoneEdit::Op::Move` (JSON `"move"`), sets the rest transform of a node that neither deforms nor carries a deforming joint or a mesh. `save_socket_transform` writes the socket's scene transform as a Move into the next `.vrig` migration, so the change survives re-import and the source file is untouched. Moving a deforming joint is refused because it would change the bind pose and every frame of every clip.

**Alternatives:** (1) Draw bones from the cooked model with a sampled clip: simpler, but it would not show the live pose, IK or the user's edits. (2) GPU weight visualisation through a debug shader mode: cheaper per frame, but it needs a variant on every backend and does not show the weights of a hidden bone in context. The CPU path costs about 3.5 ms on Orion and only runs while the toggle is on. (3) Let Move apply to joints and re-bake the inverse bind matrices: possible, but it silently changes deformation; a joint can still be added, reparented or removed with the existing edits.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Sockets moved this way show up in `check_skeleton_compatibility` as moved sockets, so attachments that depend on them get reviewed. A clip that animates a moved node overrides the new rest transform; the edit reports this as a warning. The weight overlay uses LBS even when the mesh renders with DQS, which can differ slightly on twisted joints.

### ADR-0209: Particle colour gradients and size curves over life

**Status:** Accepted (2026-11-22)

**Context:** The VFX audit for the effects brief (fire, smoke, sparks, explosions, magic) found that `ParticleEmitter` could only ramp colour and size linearly from a start to an end value. Fire needs white → yellow → orange → dark red → transparent; smoke puffs grow quickly then slowly; sparks pop then shrink. Engines express these as over-life curves: [Unity's Color over Lifetime and Size over Lifetime modules](https://docs.unity3d.com/Manual/PartSysColorOverLifeModule.html) (a gradient and a curve over normalised age) and Niagara's colour/scale curves sampled by normalised age.

**Decision:** (1) A reflected `Gradient` field kind (`std::vector<scene::GradientKey>`, JSON `[[time, r, g, b, a], ...]`, alpha optional) beside `Vec2List`, with `scene::sample_gradient` / `sample_curve`: hold the end values, linear between keys, equal times make a step. (2) `ParticleEmitterComponent::color_over_life` (replaces color_start → color_end when not empty) and `size_over_life` (size = size_start × curve; replaces size_start → size_end when not empty), evaluated over age / life. At most 8 keys are used (`kMaxCurveKeys`). (3) The CPU path, the GPU reference kernel (`gpu_billboard`) and `particle_sim.comp` evaluate the same rule; the GPU receives the keys in the simulation uniforms (448 → 688 bytes). Bounds use the largest curve value. (4) Studio: the Inspector draws gradients as a bar with key ticks over a checkerboard and key rows (time, colour, add/remove, kept sorted), and `Vec2List` fields hinted `curve` as a plot with sorted points.

**Alternatives:** (1) A baked 1D lookup texture per emitter: any number of keys and cheap sampling, but a texture per emitter and a second representation to keep in sync; eight keys cover the authored effects. (2) Bezier curves with tangents (as the Sequencer has, ADR-0190): smoother, but particles rarely need more than piecewise-linear and the GPU mirror stays simpler. (3) Separate colour and alpha gradients (Unity): one RGBA key list is easier to author and serialise.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Empty curves keep existing emitters bit-identical. Keys beyond eight are ignored on both paths (the Studio does not yet warn). Speed, rotation and emission-rate curves are not covered yet.

### ADR-0210: Particle simulation LOD by distance and visibility

**Status:** Accepted (2026-11-22)

**Context:** The VFX audit found that every `ParticleEmitter` simulated and spawned at full rate every frame wherever it was: a torch 300 m away or behind the camera cost as much as one in front of the player. Large worlds and the effect budgets in the brief need distance- and visibility-based update rates. [Unity's Culling Mode](https://docs.unity3d.com/Manual/PartSysMainModule.html) (Automatic, Pause and Catch-up, Pause, Always Simulate) and Niagara's scalability settings (cull by distance or visibility, spawn-count scaling) are the usual model.

**Decision:** (1) Per-emitter fields: `cull_distance` (beyond it the particles are removed and the emitter sleeps until a viewer returns, then its cycle and bursts restart), `lod_distance` with `lod_rate` (updates per second while throttled) and `lod_spawn_scale` (fraction of rate and bursts), and `offscreen` (`Simulate`, `Throttle`, `Pause`) tested against each viewer's frustum and the emitter's bounds. All default off, so existing emitters are bit-identical. (2) Viewers come from `ParticleSystem::set_viewers` or, by default, every primary `CameraComponent` in the scene (`camera_viewers`, perspective or orthographic frustum at `ParticleSettings::viewer_aspect`, 2.4 by default so the test stays conservative on any screen). No viewers means full rate. (3) A throttled emitter accumulates time and simulates one step of the accumulated time at `lod_rate`, so motion and lifetimes follow wall time; returning to full rate catches up the remainder. A paused emitter's clock stops. GPU emitters follow the same emitter clock and a culled one bumps its generation so the renderer drops its GPU particles. (4) `EmitterStatus` reports `lod` and `viewer_distance`; `ParticleStats` counts emitters per level, skipped updates and viewers.

**Alternatives:** (1) A global particle budget that drops the farthest emitters: useful later, but it needs sorting every frame and does not express per-effect intent. (2) Throttling only by visibility (as Unity's Automatic mode): distant visible emitters would still cost full rate. (3) Interpolating throttled particles between steps: smoother but needs two states per particle; distant effects do not show the steps at 15 Hz.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Throttled emitters integrate with larger steps, so drag, collision and turbulence differ slightly from full rate (no claim of identical results). The automatic viewers do not know the real window aspect. Overdraw diagnostics and a global budget remain to do.

### ADR-0211: Particle speed and spin curves over life

**Status:** Accepted (2026-11-22)

**Context:** After ADR-0209 the VFX audit still could not express motion over life: sparks that burst out and then crawl, embers that hang before rising, debris that tumbles and then settles. [Unity's Velocity over Lifetime Speed Modifier](https://docs.unity3d.com/Manual/PartSysVelOverLifeModule.html) and Rotation over Lifetime, and Niagara's velocity and rotation-rate scale curves, are the usual tools.

**Decision:** (1) `ParticleEmitterComponent::speed_over_life` and `spin_over_life` (curves of normalised age, the same key rules and 8-key limit as ADR-0209, empty = 1). (2) The speed curve scales how far a particle moves along its velocity each step; gravity, drag and turbulence still act on the velocity itself, so a curve that drops to 0 parks the particle without discarding its momentum. Velocity stretch and the reported velocities use the scaled motion. The spin curve scales the spin rate. (3) Both are sampled at the start of each step on the CPU path, in `gpu_integrate` and in `particle_sim.comp` (uniforms 688 → 816 bytes). GPU bounds grow by the largest speed multiplier.

**Alternatives:** (1) Scaling the velocity itself (Unity's Limit Velocity / multiply): compounds every frame, so the result depends on frame rate. (2) A per-axis velocity-over-life vector curve: more control, but three curves per emitter for little gain in the brief's effects; can come later through the effect graph.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Empty curves keep existing emitters bit-identical. Sampling at the step start is first-order: big throttled steps (ADR-0210) follow sharp curve changes less exactly.

### ADR-0212: Particle overdraw in the overdraw debug view

**Status:** Accepted (2026-11-22)

**Context:** The overdraw debug view (ADR-0071) counted mesh layers only. In effects-heavy scenes the main fill-rate cost is particle billboards and trails: large, overlapping, alpha-blended quads, most of whose fragments are shaded even where the texture is transparent. The VFX brief asks for overdraw diagnostics and budgets; Unreal's Shader Complexity / Quad Overdraw and Unity's Overdraw scene view both include particles.

**Decision:** In `DebugView::Overdraw` the particle batches the frame would draw (after culling, effect budgets and GPU sorting; CPU billboards, GPU emitters, CPU and GPU ribbons) are rasterised again without depth testing by `particle.vert` / `ribbon.vert` with `overdraw_particle.frag`, which adds one step to red (all layers, so the heat ramp includes them) and one to green (particle layers). `OverdrawStats` gains `particle_pixels`, `particle_layers`, `particle_max_layers`, `particle_average()` and `particle_fill()` (particle fragments per render pixel). Whole quads count, including transparent corners, because the GPU shades them.

**Alternatives:** (1) A CPU estimate from projected billboard areas: works without the debug view but misses GPU emitters, whose particles never reach the CPU. (2) Counting only fragments above an alpha threshold: under-reports the real shading cost. (3) A separate particle-only view: one view with a split readback is simpler for authors.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Precipitation and water are still not counted. Depth-tested-away particles count, as for meshes (depth complexity). Reading the stats waits for the GPU, so the Studio shows the heat map but does not read the numbers every frame.
### ADR-0220: Corrective shapes driven by joint angles

**Status:** Accepted (2026-11-22)

**Context:** ADR-0206 added dual quaternion skinning per mesh, and ADR-0207 measured that it is not uniformly better: it fixes twists but bulges and can collapse triangles on the inside of deep bends, and switching a whole mesh to DQS changes every joint at once. The rigging brief asks for corrective blend shapes and twist and shoulder, elbow, wrist, hip and knee deformation verified in the runtime renderer. Morph targets already existed (ADR-0076), but nothing drove them from a joint's angle, and Orion and Nova ship no corrective shapes.

**Decision:** (1) `assets/correctives.hpp`: a corrective is a morph target plus a driver stored on the skin (`ModelSkin::correctives`: morph name, skin joint, axis, start, end and release angles; cooked model format 12). The driver measures the joint's local rotation away from its rest rotation about one axis with a swing-twist decomposition, so turning about other axes does not count, and its weight rises linearly from `start` to `end`, then holds or fades out at `release`. (2) `add_corrective` either drives an authored morph (a shape key sculpted in Blender) or bakes shapes: at each key pose the per-vertex offset is the bind-space difference `M^-1 (DQS - LBS)` with the vertex's blended LBS matrix `M`, plus a matching normal delta, so linear skinning plus the shape reproduces dual quaternion skinning exactly at the key. `steps` (default 3) in-between shapes are keyed evenly from start to the full angle and their hat-shaped drivers cross-fade. Baking is transactional and refuses non-joints, degenerate axes and ranges, duplicate names and rigs with nothing to correct. (3) `ModelImportSettings::correctives` lists correctives that every import (glTF and FBX, after skeleton migrations) applies, so the source file is untouched. (4) The runtime renderer evaluates drivers from the posed joint entities each frame and adds the weights to the mesh's morph weights before its existing CPU morph pass; `ExtractStats::correctives` counts active drivers. (5) Studio: Skeleton card "Corrective shape" (axis, angle, start, shapes, Bake corrective) through `Editor::add_corrective`, which dry-runs on a copy before writing the import settings; CLI `victus skeleton <model> --corrective joint:axis:degrees[:start]`.

**Alternatives:** (1) One shape at full weight scaled linearly by angle: measured worse than plain LBS between keys (5.2 cm against 1.2 cm from DQS at 75 degrees on Orion's forearm), because the LBS error grows non-linearly with angle; hence the in-betweens. (2) Radial-basis pose-space deformation over several joints: handles shoulders driven by two axes, but needs per-pose authoring and a solver; single-axis drivers cover twist, elbow and knee first. (3) Switching to DQS per mesh only: already available and still the cheaper choice when the whole mesh twists; correctives let a mesh keep LBS (and its bend behaviour) while fixing chosen joints.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Baked shapes match DQS, so they inherit its bend behaviour (Orion's knee at 115 degrees still collapses 4 triangles, as DQS does); an artist-sculpted morph can be driven instead. Between keys the cross-fade is approximate. Morphing still runs on the CPU over the whole mesh while a weight changes (about 2.2 ms per frame for Orion's forearm correctives, which touch two meshes of 89,889 vertices); a sparse or GPU morph path is follow-up work. Baked offsets cost 28 bytes per moved vertex per shape.

### ADR-0213: Particle simulation budget, nearest emitters first

**Status:** Accepted (2026-11-22)

**Context:** The renderer already caps the CPU particles it draws per frame (ADR-0109), but every emitter still simulates and spawns: a scene full of emitters costs CPU time and memory whether or not the particles are drawn. The VFX brief asks for budgets and quality-tier fallbacks. Niagara's scalability budgets and Unity's per-system Max Particles both bound the simulation itself.

**Decision:** `ParticleSettings::max_cpu_particles` (0 = unlimited) bounds the live particles of every CPU emitter together. Each update, a serial pre-pass orders CPU emitters by distance to the nearest viewer (ADR-0210; scene order without viewers), keeps the particles that will outlive the step in place, and hands the free room out nearest first, reserving each emitter's steady-state need (rate x longest life plus burst and queued requests, within max_particles). Emitters past the room stop spawning (regular and sub-emitter spawns together) and their particles live out; as the viewer moves, room passes to the new nearest emitters as the old particles die. `EmitterStatus::budget_limited` and `ParticleStats::budget_limited` / `budget_denied` report it. GPU emitters are excluded; they are bounded by their own `max_particles` and by the renderer.

**Alternatives:** (1) Killing far particles to make room: visible popping. (2) Proportional scaling of every emitter: the effect next to the player thins out as soon as anything far away emits. (3) A budget in the renderer only (the existing ADR-0109 cap): saves GPU work but not simulation.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** The live count never exceeds the budget. The pre-pass reads every CPU particle's age once per update (serial). The budget is per `ParticleSystem`, so games choose it per quality tier; the player does not yet set it from the quality tier.

### ADR-0214: Lit particles (sun, cascaded shadows and sky ambient)

**Status:** Accepted (2026-11-22)

**Context:** Every particle drew its authored colour. Smoke and dust stayed equally bright in sunlight, in a building's shadow and at night, which reads as glowing; only additive effects (fire, sparks, energy) should look like that.

**Decision:** `ParticleEmitterComponent::lit` (default off, reflected and serialized) sets `render::ParticleMaterial::lit`. In `particle.frag`, lit fragments multiply the texture colour by ambient + sun. The ambient comes from the sky/ground values pbr.frag uses for a normal pointing up or down: the environment map's SH9, or the analytic sky gradient blurred, evaluated on the CPU and blended by the height of the camera-facing normal. The sun term is radiance / pi times a half-Lambert wrap around that normal, times one hardware-filtered tap of the sun's cascaded shadow map (the same lookup as the volumetric fog injection). `particle.vert` and `ribbon.vert` pass the world position; the shadow sampler sits at set 2 binding 2, and the SPIR-V fog grid moves to binding 3. The pass reads the shadow map when there is one; otherwise it binds the 1x1 white dummy.

**Alternatives:** (1) Per-particle normals or normal-mapped flipbooks: these need authored content and a vertex format change; the wrap term covers soft puffs. (2) Lighting per particle in the simulation (CPU or compute): a separate path for each simulator, and no per-pixel shadow edges. (3) Volumetric self-shadowing / deep opacity maps: costly; out of scope for a first lit path.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Lit particles cost one shadow tap and a few ALU per pixel; unlit particles skip them behind a uniform branch. Local (point/spot) lights, irradiance volumes, reflection probes and self-shadowing are not applied to particles. 2D sprite particles are unlit.

### ADR-0221: Skeleton LOD eases detail joints out on distant animators

**Status:** Accepted (2026-11-22)

**Context:** The rigging brief asks for skeleton and animation LOD. Skinned meshes already have mesh LOD, and ADR-0165 lets distant animators update less often through `SimulationLodComponent` tiers, but every update still sampled every channel: Orion and Nova evaluate 96 animation nodes, of which 35 joints (fingers, toes, jaw, eyes) and 26 face morph weights are invisible a few dozen metres away.

**Decision:** (1) `AnimationSet::Node::lod`: `make_animation_set` tags a node as detail (1) when its bone roles are only finger, toe, face, eye, jaw, tongue or secondary, and every morph-weight channel; sockets, IK targets and poles, mechanical, spine, head, neck, hand, arm, leg, foot and root bones are never detail. (2) `AnimatorComponent::detail_lod_tier` (default 2; -1 never, 0 always) and `detail_fade` (default 0.3 s): when the entity's simulation LOD tier reaches the threshold, a per-animator detail weight ramps to 0 over the fade, blending detail nodes towards their rest pose, and once it reaches 0 those channels are not sampled at all (a `sample` overload with a node LOD limit). Moving back in ramps the weight up again. (3) `AnimationStats::channels_sampled` now counts the channels actually sampled; `detail_reduced` counts reduced animators.

**Alternatives:** (1) Freezing detail joints at their last pose instead of rest: no fade needed, but a hand could stay frozen mid-gesture indefinitely and the frozen pose depends on when the switch happened. (2) Switching instantly: measured as a 31 degree single-frame jump on a finger joint, visible as a pop at mid distance. (3) A separate reduced skeleton per LOD with retargeted clips: halves palette uploads too, but needs per-model authoring and remapping of sockets; the skinning palette still covers all joints here.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Body, socket and IK joints are untouched, so equipment stays attached and gameplay that reads joint positions is unaffected. The skinning palette still holds every joint, so GPU skinning cost is unchanged; the saving is animation sampling and blending on the CPU. Rigs without bone roles get no detail nodes.
### ADR-0215: Mesh particles

**Status:** Accepted (2026-11-22)

**Context:** Every particle was a camera-facing billboard. Debris, shards, casings and leaves need real geometry: lit from every side, opaque, and casting shadows. Effects authors had to fake them with flipbooks or spawn entities.

**Decision:** `ParticleEmitterComponent` gains `mesh_primitive`, `mesh_asset`/`mesh_index`, `mesh_material` and `mesh_cast_shadows`. A mesh emitter keeps the CPU simulation unchanged (it ignores `gpu`) and outputs one world matrix per particle (`EmitterView::mesh_transforms`) instead of billboards:
- translation at the particle;
- uniform scale by the particle size;
- rotation about a random unit axis per particle by the particle rotation (spin included), or +Y along the velocity when `velocity_stretch` > 0;
- local-space emitters add the emitter's rotation.

The axis is drawn from the emitter's random stream only for mesh emitters, so other emitters keep their exact sequences. The runtime submits the matrices with `SceneRenderer::submit_instances()`, so mesh particles reuse the opaque path's per-instance culling, LOD, shadows, probes and instanced batching. The material comes from `mesh_material`, else the model's own, else a default tinted by `color_start`. Trails still draw as ribbons.

**Alternatives:**
1. GPU-instanced meshes fed from the GPU particle buffer: needs an indirect, compute-fed instance path in the opaque pass. Deferred; CPU budgets (ADR-0213) bound the cost meanwhile.
2. Per-particle colour through instance data: needs a material-instance channel the opaque path lacks.
3. Spawning entities: no pooling and heavy per-particle ECS cost.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:**
- Colour and alpha over life do not apply to mesh particles; size and spin curves do.
- Mesh particles write no object motion vectors (TAA treats them as static).
- They are not GPU-simulated.
- 2D sprite rendering does not draw them.


### ADR-0222: Face layer in the starter controller, verified expressions and equipment, and morphs only where targets move

**Status:** Accepted (2026-11-22)

**Context:** The rigging brief asks for Orion and Nova to be tested with facial expressions and equipment attachments, verified in the runtime renderer rather than by the importer accepting the file. The characters ship 26 ARKit-named face-display shapes and five facial clips, and eight sockets, but the starter controller never played the facial clips, nothing checked what the shapes move, and props on sockets were only checked for their parent bone. Measuring the face in the renderer showed a cost problem: glTF morph targets belong to a mesh, so all three primitives of each character (body, armour, visor) carry the 26 targets although only the visor's move vertices, and a non-zero face weight made the renderer copy, morph and upload all three (96,448 vertices) every frame the weights changed.

**Decision:** (1) The starter controller gets an int parameter `expression` and a `Face` override layer with states Neutral (`Face_Blink`), Talk, Smile, Frown and Surprise, reached from any state by `expression == 0..4` with 0.25 s cross-fades. The layer has no mask: the facial clips animate only the face weights and the jaw and eye joints, so the body keeps the base pose. (2) `render::morphs_active` reports whether any weighted target moves a vertex; `GpuAssetCache::morphed` draws the base mesh without a copy when none does, and `apply_morphs` ignores targets with no vertices. (3) Tests: shape audit (only the visor moves, finite offsets, left/right mirror, all 26 at once stay inside the visor), the Face layer over locomotion on both characters, socket-to-surface drift over every clip, attached props with and without skeleton LOD (ADR-0221), and GPU renders of four expressions and of a prop held while running.

**Alternatives:** (1) A face mask on the layer: not needed while the facial clips animate nothing else, and a mask naming the visor node would break if a project renamed it. (2) Splitting the shared targets per primitive at import: the same effect, but it changes the cooked data and every consumer of target indices; skipping empty targets at draw time keeps the indices. (3) GPU morphing: removes the CPU cost entirely, still follow-up work; the skip already reduces a changing expression from 1.10 to 0.14 ms per frame.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Existing projects keep their copy of the controller asset until they regenerate it; new templates get the Face layer. A primitive with a moving target still morphs and uploads all of its vertices on the CPU when a weight changes (6,559 for the visor); a sparse upload or GPU morphing is the next step.

### ADR-0223: Sculpted Frame plates and a muscle-panelled undersuit for Orion and Nova

**Status:** Accepted (2026-11-22). Refines ADR-0204 (same pipeline, skeleton, clips, sockets, asset paths and UUIDs).

**Context:** The maintainer's ORION & NOVA design sheet shows a heroic, athletic Orion and a slender, feminine Nova in a dark graphite bodysuit with muscle panels and thin cyan or violet light lines, under sculpted white ceramic plates. The ADR-0204 models read as a grey mannequin with flat strip plates: the body was smoothed nearly featureless (14 Taubin passes), the undersuit's seams were a random Voronoi pattern, and plates were cut from the body by planes. The maintainer asked for the base body first, then the plates one at a time.

**Decision:** (1) Body: MakeHuman macros Orion muscle 0.92 / weight 0.46 (was 0.62 / 0.48), Nova muscle 0.62 / weight 0.38 (was 0.55 / 0.42); 6 Taubin passes instead of 14 so the muscle forms survive. (2) Undersuit (`suit.py`): moulded panels that follow the muscles, drawn as outlines on the plate charts (pectorals or bust, rectus grid or corset, obliques, collar, trapezius, blades, erectors, lumbar, glutes, deltoids, biceps, triceps, forearms, quadriceps, vastus, hamstrings, calves, shins); the bake turns each outline's signed distance into a recessed seam and a soft crown inside it, and open polylines into light lines (abdomen sides into the hips, under the pectorals or bust, the blades, the flanks). (3) Plates (`plates.py`): outlines on front, back, side and limb charts select body faces, snap the boundary onto the outline and grow a crowned shell (thin at the edge, full thickness inside, the lip rolled under), with a per-plate tone (white ceramic or graphite) and trim flag; a disc back core and a sternum emblem. Undersuit faces more than 22 mm inside a plate are removed. (4) Catmull-Clark keeps non-manifold boundary vertices (more than two boundary edges, left by the removal) as corners. (5) `render_preview.py` renders the GLBs in a Cycles studio for review.

**Alternatives:** Model the characters by hand in Blender: not reproducible from the pipeline and would not follow each body's proportions. Normal-map-only plates: no silhouette, which is what the sheet's plates are about. Muscle sculpting by displacement maps on the mesh: needs a denser base mesh than the triangle budget allows; the moulded crowns are baked into the normal map instead.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Triangle counts stay inside the 140k-190k budget (the helmet cube-sphere goes from 30 to 27 quads per face to pay for the plates). Heights to the top of the helmet are unchanged (1.777 / 1.685 m). The plate pass continues piece by piece under this ADR.

### ADR-0230: Retained static draws (`submit_static`, automatic instance groups)

**Status:** Accepted (2026-11-23). Item 3 (retained draw records for unchanged renderers) of the CPU frame-architecture plan in docs/audits/CPU_FRAME_ARCHITECTURE_VS_UNITY_UNREAL.md.

**Context:** After ADR-0229 a 10,000-cube static scene still spent about 3.5 ms of CPU per frame, of which about 1.9 ms in `SceneRenderer::render` (per-draw visibility, sort, batching and instance packing of 10,000 draws that are identical every frame). Unreal caches mesh draw commands for static primitives and only rebuilds them when a primitive changes; Unity's GPU Resident Drawer moves static renderers into BatchRendererGroup batches kept on the GPU. VICTUS already had retained instance groups (ADR-0162), but only for content the caller builds explicitly.

**Decision:** (1) `SceneRenderer::submit_static(key, mesh, material, model, lightmap_offset)` records each keyed opaque object by key. (2) An object whose mesh (address, bounds, index count), material (field compare against the stored copy, no packing or hashing), transform and lightmap offset stay unchanged for `RenderSettings::static_promote_frames` frames joins a bucket of its mesh, material and 256 m cell. (3) At the start of `render()` dirty buckets (a member joined, changed or was not submitted this frame) are rebuilt with `create_instance_group`, and every bucket is drawn with `submit_instance_group`; unchanged retained objects cost a lookup and a compare per frame. (4) Changed, blended, duplicate-key or unbuildable objects draw individually through the ordinary path. (5) Records unseen for 120 frames are evicted. (6) `runtime::extract_scene` uses `submit_static` for non-scattered, non-morphed mesh draws keyed by their motion id. (7) Opt-in (`retain_static_draws`, default off) because groups cull, pick LODs and cross-fade per cluster instead of per object.

**Alternatives:** 32 m cells (first attempt): 800 groups for the benchmark scene, each visible cluster its own draw; render rose to 2.2 ms (worse than not retaining). Retaining sorted draw lists without instance buffers: saves sorting only. GPU-driven culling of all instances: larger change, planned with GPU scene work.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** A retained object costs a record of about 130 bytes (its material lives once in a reference-counted, signature-deduplicated table, so the per-frame unchanged test reads a few hot material entries: bytewise compare first, field compare when bytes differ) plus its instance data on the GPU. An open-addressing key map was tried in place of `std::unordered_map` and was slower in the benchmark (records are inserted in entity order, which the node map's allocation order follows), so it was not kept. Moving an object out of its group rebuilds that group (one upload of the group's instances), so objects that move every few frames should not be submitted as static; the promotion delay keeps them out. Statistics: `static_retained`, `static_groups`, `static_rebuilds`.

### ADR-0229: Packed material signatures for interning and a runtime frame benchmark

**Status:** Accepted (2026-11-23). Follow-up of ADR-0227 on the per-submit path; item 3 groundwork of the CPU frame-architecture plan in docs/audits/CPU_FRAME_ARCHITECTURE_VS_UNITY_UNREAL.md.

**Context:** A new benchmark, `victus_bench_runtime` (10,000 static primitive cubes through `Scene::update_transforms`, `runtime::extract_scene` and `SceneRenderer::render`, GPU waits outside the timed parts), showed 4.0 ms of CPU per frame, 1.76 ms of it in extraction. Callgrind attributed 68% of extraction instructions to `material_key` (about 380 instructions per submit, about 30 dependent hash-combine steps over individually loaded fields) and `same_material` (about 275 per submit, about 40 short-circuit field compares in the equal case).

**Decision:** `pack_material` writes every `Material` field into a fixed 64-word `SceneRenderer::MaterialSignature` (floats by bit pattern, handles and the vertex-stage pointer split into words, flags in one word, zero padding). `material_key` hashes the signature with four independent add-multiply lanes and a final avalanche; `intern_material` stores each interned material's signature and compares signatures (a 256-byte `memcmp`) instead of calling `same_material`. `submit()` packs once and reuses the signature for the hash and the intern lookup. A `static_assert` on `sizeof(Material)` (64-bit) flags new fields that the signature must cover. `same_material` remains for batching, behind the pointer-equality fast path.

**Alternatives:** Hashing `Material` bytes directly: padding bytes are indeterminate. Caller-provided material handles (Unity's BatchRendererGroup registers materials once): removes the per-submit cost entirely but needs lifetime rules; the retained static draw path planned next avoids most submits instead.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Materials that differ only in the sign of a zero or in NaN payloads intern separately (bitwise rather than `==` equality); they render identically, so the only effect is a possible extra batch. 256 bytes of signature per distinct material per frame.

### ADR-0228: Two-phase per-draw visibility on the job system

**Status:** Accepted (2026-11-23). The parallel-culling follow-up of item 4 of the CPU frame-architecture plan in docs/audits/CPU_FRAME_ARCHITECTURE_VS_UNITY_UNREAL.md.

**Context:** After ADR-0227 the largest CPU stage for 16,384 per-frame draws was `render.cpu.visibility` (about 1.8 ms on the 2-vCPU Linux test VM), a single loop that for every draw computes world bounds, picks LOD and cross-fade state from the previous frame's history, tests every directional cascade with shadow receiver culling, the rain view and the camera frustum, and finds the reflection probe, while appending to shared caster and visible lists, inserting into the next frame's LOD history and incrementing statistics. Unreal computes view relevance and visibility in parallel tasks and gathers the results afterwards; Unity's BatchRendererGroup culling callbacks run as Burst jobs over chunks. VICTUS ran the loop on the calling thread only.

**Decision:** (1) The loop is split. The classification phase writes only the draw it handles and a small `DrawVisibility` record (cascade bitmask, LOD history pick and fade state, held/rain/in-view flags, receiver-culled count); it reads the previous LOD history, settings, camera and cascade data, which nothing writes during the phase. (2) A serial gather phase walks draws in submission order and does every shared write: LOD history inserts, caster/rain/visible/transparent list appends, cross-fade copies and statistics. Lists, history and counters are therefore identical to a serial pass, so sort order, batching and images do not depend on the thread count. (3) `SceneRenderer::set_job_system(jobs::JobSystem*)`; with a pool that has workers and at least 2,048 draws, classification runs as `parallel_for` in 1,024-draw chunks, otherwise inline. (4) The player passes its existing worker pool (also after device recovery).

**Alternatives:** Per-thread lists merged afterwards: saves the gather walk but makes list order depend on chunking unless merged in chunk order, and the history table would need per-thread tables or atomics; the serial gather is a fraction of the classification cost. Atomic counters and lock-free appends: non-deterministic order. Parallelising the sort and batching stages too: later work; batching depends on sorted order.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** One extra 12-byte record per draw per frame (reused storage). Callers without a job system see the same serial behaviour as before. Covered by `gpu instancing: parallel per-draw visibility matches the serial pass exactly` (three frames of 2,305 draws with LOD history, transparency and shadow-only casters; statistics and pixels equal).

### ADR-0227: Per-frame material interning and state-ranked radix draw sorting

**Status:** Accepted (2026-11-23). Items 4 (sort keys) and part of 3 (lighter per-draw records) of the CPU frame-architecture plan in docs/audits/CPU_FRAME_ARCHITECTURE_VS_UNITY_UNREAL.md.

**Context:** With 16,384 per-frame cube draws (`victus_bench_render`, Low tier), `SceneRenderer` spent about 7.3 ms of CPU per frame in steady state: 1.2 ms in `submit_instances` and 6.0 ms in `render()`. Each `Draw` carried its own copy of the 264-byte `Material`, so every per-draw pass streamed megabytes. The visible, shadow-caster, rain and local-light lists were sorted with `std::sort` comparators that dereferenced two draws and walked up to ten fields per comparison. Every instance computed its normal matrix with a general 4x4 inverse. `same_material` and `material_key` ignored `clearcoat`, `clearcoat_roughness` and `responsive`, so instancing merged draws that differed only in those. Unreal caches mesh draw commands with deduplicated state and sorts them by compact keys; Unity's SRP Batcher and BatchRendererGroup likewise share material state between draws.

**Decision:** (1) `SceneRenderer::intern_material`: every submit stores its material once per frame in a chunked arena (pointers stay valid until `begin()`), deduplicated by `material_key` plus a full `same_material` check in an open-addressing table; `Draw::material` is a `const Material*`. Instance groups intern their material once per submit (and a non-casting copy on demand). (2) Batching treats equal material pointers as equal before the field-by-field compare. (3) `sort_draws`: a key function fills a five-word state tuple and a 32-bit tail per draw; distinct tuples are interned and ranked, and the (rank << 32 | tail) keys are sorted with a stable 8-bit LSD radix sort that skips constant digits. The keys encode the old comparators' orders, with two deliberate changes: equal keys keep list order (the old order among exact ties was unspecified), and clusters of different instance groups with the same state are ordered by group slot (the old comparator compared those by distance but same-group clusters by buffer position, which is not a strict weak order). (4) `make_instance` computes affine normal matrices from the cross products of the basis columns and one reciprocal of the determinant (the same cofactors and reciprocal as `inverse`), keeping the general inverse for non-affine models. (5) `same_material` and `material_key` cover every `Material` field.

**Alternatives:** Interning into a persistent cross-frame material table: needs invalidation when callers change materials in place; per-frame interning gives the memory win without lifetime rules. A comparator sort over compact keys (no ranking): measured about 10% faster than the old sort but still dominated by multi-word comparisons. Retained per-entity draw records (Unreal's cached draw commands): still planned (item 3); interning and keys are prerequisites that also help dynamic draws.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** 256 bytes less per draw (an 8-byte pointer instead of the copy) and one material copy per distinct material per frame. Sort cost is linear in the number of draws. Draws whose materials differed only in clear coat or responsiveness no longer share a batch (a correctness fix, covered by `gpu instancing: different materials or meshes never share a batch`). `Draw` pointers into the material arena must not outlive the frame, as `Draw` pointers already could not.

### ADR-0226: Change-driven transform propagation and batch-claiming parallel_for

**Status:** Accepted (2026-11-23). First item of the CPU frame-architecture plan in docs/audits/CPU_FRAME_ARCHITECTURE_VS_UNITY_UNREAL.md.

**Context:** The maintainer asked why VICTUS is not as optimised as Unity and Unreal. The audit found that the CPU side of a frame re-derives unchanged state every frame. `Scene::update_transforms` walked the whole hierarchy and, per entity, did four or five out-of-line `World::get` lookups, rebuilt the TRS matrix and multiplied it by the parent's, even when nothing moved (10k entities: 0.56 ms per call). Unity keeps each hierarchy packed in parent-first order with dirty bits and dispatches only changed transforms. `JobSystem::parallel_for` queued one heap-allocated `std::function` job per chunk (up to 4x the thread count), and every `submit` took the sleep mutex and signalled the condition variable even with every worker awake.

**Decision:** (1) `ecs::World::structural_version()`: a counter bumped by every operation that can relocate component storage (archetype moves, destroy, clear; creating an entity in the empty archetype does not). (2) `Scene` keeps a hierarchy version bumped by `link_child`/`unlink` (every reparent, create, destroy, duplicate and sibling move goes through them). (3) `update_transforms` flattens the depth-first order into `flat_` (entity, parent slot, `const Transform*`, `WorldTransform*`) and rebuilds it only when the hierarchy version changes; when only the world's storage moved it refreshes the pointers in place. (4) Per slot it keeps a snapshot of the local `Transform` that produced the current world matrix. An entity is recomputed when its parent was recomputed this pass, its snapshot is invalid, it gained or lost a `Transform`, or its `Transform` differs bytewise from the snapshot; otherwise its cached matrix stands. Snapshots survive a hierarchy rebuild when the entity keeps the same parent. Roots skip the identity product. (5) `parallel_for` publishes one shared range with an atomic cursor; it queues at most `worker_count()` helper jobs, and the caller and helpers claim chunks with `fetch_add` until the range is exhausted. (6) `submit` increments the queued count with sequentially consistent ordering and only takes the sleep lock and notifies when `sleepers_` (incremented by a worker under the lock before it waits) is non-zero; the pair is a Dekker handshake, so no wake-up is lost.

**Alternatives:** Dirty bits set by Transform setters (Unity's model): every engine system, script binding and plugin writes `Transform` fields directly through `World::get`, so setters would be an API break across the codebase; the compare costs a 40-byte load that the old code already paid for the TRS rebuild. Per-component change versions in the ECS (Unity Entities): needs a write-access API for all queries; deferred to a later ADR. Spinning workers before sleeping: measured slower on the 2-vCPU sandbox (the spinning worker competes with the submitting thread), dropped.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Static or mostly static scenes pay a compare per entity per frame instead of a matrix rebuild. Code that writes `WorldTransform` directly would now keep its value until the entity's local transform or ancestry changes; no engine code does (it is derived data). Code that edits `Hierarchy` without going through `Scene` was already unsupported (the component is documented as maintained by `Scene` only). Memory: about 80 bytes per scene entity for the flat order, snapshots and flags.

### ADR-0225: Layered synthetic armour architecture for Orion and Nova

**Status:** Accepted (2026-11-22). Continues ADR-0223 (same pipeline, skeleton, clips, sockets, asset paths and UUIDs); each armour component lands as its own commit under this ADR.

**Context:** After ADR-0223 the bodies had the design sheet's proportions, but the maintainer's review found them still well short of the sheet: the undersuit read as human muscle, the plates as pillowy tiles (a six-pack plastron, two domed pectorals), and the visor as a black rectangle. The sheet's Orion and Nova are synthetic androids: an angular white ceramic breastplate, a segmented black abdomen, a rounded helmet with a face-shaped smoked-glass visor wrapping to the ear pods, separate pauldrons, gauntlets, thigh, knee and shin assemblies. The maintainer asked for the armour to be rebuilt component by component, each with deliberate geometry, thickness, attachment boundaries and clearances, with distinct identities (Orion industrial and cyan, Nova streamlined and violet) and physically separate materials, verified by renders from front, side, rear and three-quarter views against the sheet.

**Decision:** (1) Plate shells are manufactured surfaces: every plate's base is Taubin-faired (10 passes, boundary fixed) before thickening, the bevel to full thickness is at most 18 mm and the edge keeps at least 55% of the thickness, so parts read as uniform-thickness mouldings, not cushions. Limb plates cut their unwrap in the middle of the outline's angular gap (asserted to be over 4 degrees), never through the plate. (2) Undersuit: 10 Taubin passes over the body (was 6) and the moulded panel relief scaled to 0.55, so the suit keeps the V-taper and hips but loses anatomical detail. (3) Torso, Orion: one breastplate from shoulder to shoulder, notched at the collar, chevron lower edge, carrying the emblem; four graphite chevron lames down the abdomen with gaps between them. Nova: a narrower bust plate and one smooth graphite corset front and back. (4) Helmet and visor: a new sphere chart (azimuth and elevation about the head centre) carries the visor as a shield outline; the glass is a shell over that outline standing proud of the helmet, its edge rolled into it; the glass is opaque smoked glass in the bake (the asset contract keeps three opaque materials) with a thin glow bled in from the rim, and the helmet gets brushed-metal side panels round the ear pods. (5) Catmull-Clark treats non-manifold edges (three or more faces) as creases, as it already treated boundary edges; averaging three face points gave edge points weights summing to 1.5 and flung them 60 cm off the abdomen lames. (6) Hard-surface plates (second commit): each large plate's outer surface is refit as a cubic polynomial height field over its own chart (front, back, side, sphere or limb; the move capped at 12 mm, at least 70% of the thickness kept off the suit), so pectoral folds, the deltoid groove and quad heads no longer telegraph through the armour; plates with `facets` are then pulled onto k planes found by spherical k-means of their normals (each vertex moves along its outer normal to where it leaves the planes' convex polyhedron), giving flat faces meeting in ridges. (7) The edge between a plate's face and its rolled lip is subdivided as a crease (`catmull_clark(sharp=...)`) and shaded with split normals (the lip has its own UV island), so cut edges read as machined rims, not pillows. (8) Component rebuild: Orion's pauldrons faceted and sized to the deltoid (27 mm, five planes), a white outer upper-arm plate over the graphite sleeve, thigh plates split into an upper and a lower panel, white kneecaps over a graphite knee frame, faceted shins and gauntlets, side flank plates, five graphite vertebra segments on the spine, a larger back reactor in a machined housing, boots raised 15 mm over the ankle; Nova keeps a smaller, less faceted pauldron and white ceramic boots. Mirrored face-glyph shapes export whole glyphs so their vertex counts stay mirrored.

**Alternatives:** A transmissive (alpha or transmission) visor: the importer, the opaque-material test contract and the forward renderer's sorting would all change for one part; the rim glow and dark centre give the smoked look without it. Hand-modelled armour in Blender: not reproducible and not driven by each body's proportions. Keeping the six-panel plastron with flatter tiles: still reads as muscle.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Triangle counts stay inside the 140k-190k budget. The crease and the polynomial refit add no triangles. Material separation (graphite composite against the undersuit), Nova-specific details and a renewed runtime close-up follow under this ADR.

### ADR-0224: Text shaping and bidirectional layout with HarfBuzz and SheenBidi

**Status:** Accepted (2026-11-22)

**Context:** GAP-41. In-game UI text was drawn by Dear ImGui's font atlas one code point per glyph, left to right. That is correct for Latin, Cyrillic and Greek but not for scripts that need shaping: Bengali conjuncts (ক + ্ + ষ = ক্ষ) and pre-base vowel signs need GSUB reordering and substitution, Arabic letters change form with their neighbours and run right to left, and digits and Latin words inside Arabic follow the Unicode Bidirectional Algorithm. Unity UI Toolkit's Advanced Text Generator uses HarfBuzz, ICU and FreeType for this; Godot's default TextServerAdvanced uses HarfBuzz, ICU and Graphite; Defold uses HarfBuzz and SheenBidi. The maintainer's home market reads Bengali.

**Decision:** (1) A new layer-1 module `engine/text` (`victus::text`): `Font` (validated, untrusted bytes), `FontStack` (primary face plus fallbacks, chosen per character; marks, joiners and Common/Inherited characters stay with the neighbouring face), `layout_text` (paragraphs at `\n`, UAX #9 levels and per-line visual runs from SheenBidi, UAX #24 script runs from SheenBidi's script locator, HarfBuzz shaping of each run with the whole paragraph as context, greedy wrapping on per-character advances from one logical shaping pass with breaks after spaces, ZWSP and hyphens and around CJK ideographs, never before a combining mark), styled spans so rich-text runs shape with their own stack but reorder as one paragraph, `caret_x` / `line_of`, and `GlyphAtlas`, a shelf-packed 8-bit atlas keyed by glyph id (not code point), rasterised from HarfBuzz outlines (`hb_font_draw_glyph`) with stb_truetype's `stbtt_Rasterize`; it starts small, doubles (width first) up to a maximum when a glyph does not fit, rescaling resident texture coordinates, and is cleared only when full at the maximum size. A 3x3 opaque texel block is reserved for solid fills. (2) HarfBuzz 15.2.0 (MIT) as its amalgamated `harfbuzz.cc` with built-in Unicode data and no FreeType or ICU; SheenBidi 3.0.0 (Apache-2.0) as its unity C file. Both are private to `victus_text`. (3) The runtime game UI renderer lays out every text item through `victus::text`, caches layouts by stack, size, wrap width, direction and text (evicted after 120 unused frames, capped at 4,096), and draws glyph quads from an atlas texture (256x256 RGBA8, 256 KiB, growing to at most 2048x2048) uploaded only when new glyphs were rasterised. Every glyph of a frame is requested before any vertex is written, so growth never invalidates emitted coordinates. Panel fills, rounded corners (tessellated, vertex-alpha anti-aliased) and borders (an anti-aliased four-loop ring) are drawn with the atlas's opaque texel instead of Dear ImGui's font texture, so fills, borders and text share one texture and a HUD batches into as few draw calls as before (template-2d: 3, budget 5). Built-in stacks are Inter (Latin, Latin Extended, Cyrillic, Greek) followed by Noto Sans Bengali and Noto Sans Arabic (OFL 1.1, Medium and Bold, about 490 KB); a project font is put in front of the built-in Medium stack. Sizes keep Dear ImGui's "pixel height" meaning (the primary face's hhea ascent minus descent), so existing layouts do not move. (4) `UiText` and `UiTextInput` get `direction` (`auto`, `ltr`, `rtl`); text fields align to their paragraph's start side. `GameUiStats` reports drawn glyphs, characters without a glyph, atlas residency and uploads.

**Alternatives:** (1) ICU for bidi and line breaking (Unity, Godot): complete UAX #14 and dictionary breaking, but ICU's data alone is several MB and its build is heavy for Android; SheenBidi is 2 files and passes the Unicode bidi conformance tests. (2) FreeType for rasterisation: better hinting, another dependency; the UI already drew unhinted stb_truetype glyphs, and HarfBuzz exposes the outlines. (3) Shaping inside Dear ImGui: its atlas is per code point and cannot hold shaped glyph ids. (4) SDF/MSDF glyphs for scaling: useful for world-space text, not needed for screen-space UI rasterised at the exact size; left for later. (5) Bundling a CJK font: 10-20 MB per weight; CJK keeps needing a project font, and missing characters are now counted.

**Evidence:** listed in docs/STATUS.md under this ADR.

**Consequences:** Text in any script HarfBuzz supports renders correctly when a font in the stack covers it. Line breaking is a simplified rule set, not UAX #14 (no dictionary breaking for Thai/Lao/Khmer, no kinsoku); Arabic justification (kashida), vertical text, emoji/colour fonts and OpenType feature selection are not implemented. Carets move in logical order and the caret position is the cluster edge (no split carets at direction boundaries). The Studio's own editor UI still uses Dear ImGui fonts. Plural rules (the rest of GAP-41) are a separate slice.

### ADR-0231: Sheen layer for cloth and fuzzy surfaces

**Status:** Accepted (2026-11-23). Second step of the layered material model after clear coat (ADR-0203); anisotropy and subsurface scattering remain.

**Context:** Cloth, velvet, felt, wool, suede, peach skin and dusty surfaces are lit mostly at grazing angles: their fibres scatter light back towards the viewer near the silhouette, giving a soft bright rim that a GGX lobe cannot produce (GGX puts its highlight at the mirror direction and is dark at grazing angles on rough surfaces). Without it, fabric reads as matte plastic, one of the most visible gaps between VICTUS characters and costumes and photographic references. glTF (`KHR_materials_sheen`), Filament (cloth model), Unreal (Cloth shading model "Fuzz"), Unity HDRP (Fabric) and three.js all add a sheen lobe.

**Decision:** `render::Material` gains `sheen_color` (linear rgb, black = none) and `sheen_roughness` (default 0.3), carried in a new `sheen` vec4 after `layers` in the material uniform block. `pbr.frag` adds the Charlie distribution (Estevez and Kulla 2017, "Production Friendly Microfacet Sheen BRDF") with Neubelt's visibility term, as Filament uses, evaluated along the shading (normal-mapped) normal for the sun (under the same shadow, cloud and contact terms), point, spot and sphere lights, under any clear coat. The base lit by each light, and the ambient, are scaled by `1 - max(sheen_color) * E(N.V)`, where `E` is the sheen lobe's directional albedo (the glTF spec's albedo scaling), so the layer does not add energy. `E` and the ambient sheen weight come from the Imageworks analytic fit of the pre-integrated Charlie-Neubelt lobe (no lookup texture, so GLES keeps its texture units); the ambient term uses the diffuse irradiance (probe volume, lightmap or sky SH) because the lobe is broad, with the same AO and lightmap occlusion as the base. `.vmat` gains `sheen_color` (3 numbers) and `sheen_roughness`, omitted at their defaults so older files round-trip, clamped to 0..1 (non-finite values reset), and inherited through instances (`MaterialField::SheenColor`, `SheenRoughness`). The Studio material panel gains a Sheen colour and a Sheen Roughness slider (shown when the colour is not black). The glTF importer reads the `KHR_materials_sheen` factors into `ModelMaterial` and warns that sheen textures are ignored; the cooked model format becomes version 13. `pack_material` and `same_material` cover the new fields (`sizeof(Material)` 280 on 64-bit, 64 of 64 signature words).

**Alternatives:** (1) Ashikhmin's velvet distribution (Unreal's and older Filament's choice): similar look, but its albedo is not bounded as cleanly and the glTF reference uses Charlie. (2) A DFG lookup texture channel for the sheen albedo, as Filament does: more exact, but one more texture unit and a new baked asset; the analytic fit is within a few percent over the whole range. (3) Prefiltering the environment at the sheen roughness for the ambient: one more cube sample per pixel for a lobe that is nearly diffuse; rejected for cost on phones.

**Evidence:** `victus_gpu_tests -tc="gpu sheen*"` (Vulkan lavapipe) and `victus_asset_tests -tc="*sheen*"`; numbers are in STATUS.md for the commit.

**Consequences:** Sheen costs one more lobe per light and nothing when the colour is black (uniform branch, coherent per draw). Area lights (ADR-0194) light the base only, as for clear coat. Sheen textures (`sheenColorTexture`, `sheenRoughnessTexture`) are not imported; a sheen that varies over a surface needs a surface shader. The ambient sheen does not see screen-space reflections, which are irrelevant at sheen roughness.

### ADR-0232: Anisotropic specular for brushed metal and hair

**Status:** Accepted (2026-11-23). Third step of the layered material model after clear coat (ADR-0203) and sheen (ADR-0231); subsurface scattering remains.

**Context:** Brushed and machined metal, hair, satin, vinyl records and turned wood reflect light in streaks: their micro-grooves are rougher across than along, so the highlight stretches perpendicular to the grooves. An isotropic GGX lobe renders them as polished or uniformly rough metal, which is one of the most recognisable shortfalls against photographs of props, vehicles and weapons. glTF (`KHR_materials_anisotropy`), Filament, Unreal (Anisotropy pin), Unity HDRP and three.js all provide it.

**Decision:** `render::Material` gains `anisotropy` (0..1, 0 = isotropic) and `anisotropy_rotation` (radians), carried in an `anisotropy` vec4 after `sheen` in the material uniform block. `pbr.frag` builds the anisotropy direction from the mesh tangent projected onto the shading normal and rotated about it (meshes without tangents fall back to the horizontal direction around the normal), and uses the glTF roughness mapping `alpha_t = mix(alpha, 1, strength^2)`, `alpha_b = alpha` with Burley's anisotropic GGX distribution and the height-correlated anisotropic Smith visibility (Heitz 2014) for the sun and the point and spot lights, under the sheen and clear coat layers. The image-based and screen-space reflections sample along the bent reflection vector of the glTF reference implementation (the normal bent towards the plane across the anisotropy direction by `(1 - strength * (1 - roughness))^4`). With strength 0 the shader takes the existing isotropic `brdf()` path, so non-anisotropic materials render bit-identically. `.vmat` gains `anisotropy` and `anisotropy_rotation` (rotation wrapped to one turn, strength clamped, non-finite values reset), omitted at their defaults and inherited through instances (`MaterialField::Anisotropy`, `AnisotropyRotation`); the Studio material panel gains an Anisotropy slider and an Anisotropy Rotation angle (shown when the strength is above zero). The glTF importer reads the `KHR_materials_anisotropy` factors and warns that the direction texture is ignored; the cooked model format becomes version 14. `pack_material` / `same_material` cover the fields (`sizeof(Material)` 288 on 64-bit, 66 of 72 signature words).

**Alternatives:** (1) Filament's mapping `alpha_t = alpha (1 + a)`, `alpha_b = alpha (1 - a)`, with signed strength: equivalent looks, but glTF assets would need converting and negative strengths duplicate rotation. (2) Prefiltering anisotropic environment maps or taking several cube taps along the streak: closer to ground truth, several times the cost per pixel on phones; the bent normal is the industry approximation. (3) Kajiya-Kay or Marschner hair shading: specific to strands; a separate hair model can come later and reuse the tangent frame.

**Evidence:** `victus_gpu_tests -tc="gpu anisotropy*"` (Vulkan lavapipe) and `victus_asset_tests -tc="*anisotropy*"`; numbers are in STATUS.md for the commit.

**Consequences:** One anisotropic lobe per light where the strength is above zero (a per-draw uniform branch, no cost otherwise). Sphere lights and rectangle area lights (ADR-0194) shade the base isotropically; the FP16 variant (ADR-0137) evaluates the anisotropic lobe in FP32. The anisotropy direction texture is not imported; a direction that varies over a surface needs a surface shader or a tangent-space layout in the mesh (for example hair cards with tangents along the strands).

### ADR-0233: Subsurface scattering for skin, wax and leaves

**Status:** Accepted (2026-11-23). Fourth step of the layered material model after clear coat (ADR-0203), sheen (ADR-0231) and anisotropy (ADR-0232).

**Context:** Skin, wax, marble, jade, milk, leaves, ears and candles let light enter, scatter and leave somewhere else. Rendered as opaque Lambert they look like painted plastic: the shadow edge is hard and grey instead of soft and warm, and thin parts (ears, nostrils, leaves against the sun) never glow. It is the largest remaining gap for human characters. Screen-space separable SSS (Jimenez 2015, Unreal's Subsurface Profile, HDRP's diffusion profiles) blurs diffuse lighting in an extra full-screen pass with a split diffuse/specular target; forward VICTUS with phones as a tier has neither the split target nor the bandwidth budget for it today.

**Decision:** Filament's forward subsurface model. `render::Material` gains `subsurface_color` (linear rgb, black = none) and `subsurface_thickness` (0..1, default 0.5), in a `subsurface` vec4 after `anisotropy` in the material uniform block. For the sun and the point, spot and sphere lights, `pbr.frag` (a) replaces the base's Lambert term with an energy-conserving wrapped Lambert (`saturate((N.L + w) / (1 + w)^2)`, `w = 0.5`), which softens the terminator, and (b) adds a transmission lobe in the subsurface colour, `mix(back, 1, forward) * (1 - thickness) / pi` with `forward = exp2(P (V . -L) - P)`, `P = 12.234`, and `back = saturate(N.L * thickness + 1 - thickness) / 2`. The sun's wrapped term takes the surface's shadow; its transmission takes the cascade shadow sampled with the normal offset along `-N` (as seen from the far side) and the cloud shadow, so a two-sided leaf or thin card passes sunlight while a thick body still blocks it. The ambient adds the subsurface colour times the diffuse irradiance plus the blurred environment behind the surface (`env_specular(-V, 1)`) times `(1 - thickness) / (2 pi)` with AO and lightmap occlusion (Filament's subsurface IBL). `.vmat` gains `subsurface_color` and `subsurface_thickness` (omitted at defaults, clamped, non-finite reset, inherited via `MaterialField::SubsurfaceColor` / `SubsurfaceThickness`); the Studio material panel gains a Subsurface colour and a Thickness slider. The glTF importer maps `KHR_materials_diffuse_transmission` onto it (colour = factor x colour factor, thickness = 1 - factor) and warns that its textures are ignored; the cooked model format becomes version 15. `sizeof(Material)` is 304 on 64-bit and the signature uses 70 of 72 words.

**Alternatives:** (1) Screen-space separable SSS: the reference for close-up faces, but it needs split diffuse/specular outputs and a blur pass; it can come later as a High/Ultra tier on top of this model, which stays as the per-pixel term. (2) Pre-integrated skin (Penner 2011): a curvature-indexed lookup texture; needs mesh curvature and one more texture unit, and only covers the terminator, not transmission. (3) Ray-marched thickness from the shadow map (as some engines do for translucency): more exact thickness, a second shadow fetch per light per pixel; the authored thickness is cheaper and artist-controllable.

**Evidence:** `victus_gpu_tests -tc="gpu subsurface*"` (Vulkan lavapipe) and `victus_asset_tests -tc="*subsurface*,*diffuse_transmission*"`; numbers are in STATUS.md for the commit.

**Consequences:** Two extra terms per light and one environment sample where the colour is not black (a per-draw uniform branch, no cost otherwise); the sun pays one more cascade lookup. Rectangle area lights (ADR-0194) light the base only. Thickness is a per-material constant: thickness maps (and the glTF transmission textures) are not imported, and local-light transmission is not shadowed from the far side. Wide-radius diffusion across a face (blurred pores and freckles) needs the screen-space pass above.

### ADR-0234: AgX tonemapper

**Status:** Accepted (2026-11-23).

**Context:** VICTUS offered the Narkowicz ACES fit (default), Khronos PBR Neutral and luminance Reinhard. The ACES fit is applied per channel, so saturated over-range colours (fire, neon, sunsets, emissive signage, bright skin under strong light) skew in hue towards yellow, cyan or magenta and clip to flat primaries instead of desaturating towards white the way film and camera sensors do. AgX (Troy Sobotka) is the default view transform in Blender 4 and is shipped by Godot 4.4 and three.js for this reason; it is now the common reference look for photoreal content authored in Blender.

**Decision:** `render::Tonemapper::Agx` and the matching `EnvironmentComponent` value (`"tonemapper": "agx"` in scenes, selectable in the Environment inspector through reflection). `tonemap.frag` implements Benjamin Wrensch's analytic AgX, as Godot and three.js do: Rec.709 linear into the AgX inset space, log2 encoding over [-12.47, 4.03] EV, the default-contrast sigmoid as a 6th-order polynomial, the outset matrix and the 2.2 display transfer back to display-linear, after which the existing grading, vignette, grain and sRGB encoding apply unchanged. ACES stays the default, so existing scenes look the same.

**Alternatives:** (1) The full AgX OCIO configuration with a 3D LUT: exact, but a LUT texture and an OCIO bake step; the polynomial is the form other real-time engines ship. (2) AgX "Punchy" / "Golden" looks: a saturation and contrast tweak that the existing grading controls already approximate. (3) Making AgX the default: changes every existing scene's look; left to projects.

**Evidence:** `victus_gpu_tests -tc="gpu quality: tonemappers*"`; numbers are in STATUS.md for the commit.

**Consequences:** One more branch in the tonemap pass, no cost for the other curves. Probe captures stay linear (the tonemapper is not applied there). AgX output is slightly lower in contrast than the ACES fit; projects that switch may want the existing contrast control.

### ADR-0235: IES light profiles as point-light cookies

**Status:** Accepted (2026-11-23). Closes the IES remainder of GAP-13 after spot cookies (ADR-0195) and point and directional cookies (ADR-0201).

**Context:** Architectural and product lighting is specified with IES LM-63 photometric files: every downlight, wall washer, street lamp and track spot from a manufacturer ships one, and they are what make a corridor of downlights read as real (the scalloped cone on the wall, the dark band under the ceiling). Unreal applies IES profiles to point, spot and rect lights, Unity HDRP imports `.ies` into a cookie, and Blender and V-Ray accept them directly. VICTUS already samples a lat-long panorama per point light (ADR-0201) with the right orientation, so an IES file only needs to become that panorama.

**Decision:** `.ies` is a texture asset kind. `victus::assets::parse_ies` reads LM-63-1995/2002 Type C photometry (TILT=NONE, and TILT=INCLUDE whose tilt table is skipped; TILT=<file> is rejected), applies the candela multiplier, checks that vertical and horizontal angles are ascending and that the table is complete, and samples with bilinear interpolation and the standard horizontal symmetries (a single angle is rotationally symmetric, 0-90 is folded into a quadrant, 0-180 is mirrored, 90-270 is mirrored about 90 and 270, 0-360 wraps). Angles above the last vertical angle are dark. `ies_cookie_image` bakes the profile into a 256 x 256 grey sRGB panorama in ADR-0201's point-cookie layout: rows run from the IES 180 degree vertical (up, top row) to 0 degrees (down, bottom row), columns from -180 to 180 degrees around the light with the IES 0 degree horizontal plane along the light's forward (-Z) and 90 degrees to its right. The texture importer (version 5) cooks it like any other cookie, so a point light that references the `.ies` asset as its cookie emits the profile; the peak direction gets the light's intensity.

**Alternatives:** (1) A 1D or 2D IES texture sampled with its own angles in `pbr.frag` (Unreal's approach): exact at the poles, but a new sampler and code path in every lit shader, while the cookie path already exists on every tier including GLES. (2) Lumen-based intensity from the file: physically exact, but VICTUS lights are authored in relative intensity everywhere else; the parsed `lumens_per_lamp` is kept for a future photometric mode. (3) IES on spot lights: spot cookies are 2D projections inside the cone, so a profile needs the point-light panorama; spot cones remain available for hard cut-offs.

**Evidence:** `victus_asset_tests -tc="ies*"`; numbers are in STATUS.md for the commit.

**Consequences:** No new shader work or GPU cost beyond the existing point-light cookie lookup. The panorama squeezes the poles, so very narrow beams (under about 2 degrees) are softened by the 256-row resolution. Type A and Type B photometry (automotive and floodlight measurements) are rejected with an error. IES on spot and rect lights and lumen-based intensity are future work.

### ADR-0236: Sun extraction from HDR skies and HDR-sky lightmap bakes

**Status:** Accepted (2026-11-23). First item of the look pass (goal: look good out of the box).

**Context:** The 3D templates light the scene with a CC0 Poly Haven HDR sky *and* a directional light. The HDR still holds the photographed sun: in `partly_cloudy.hdr` about 600 texels reach up to 60,000 (linear) against a median sky of 0.2, and together they carry an irradiance of about 4.5 at normal incidence, more than the template's directional light (3.0). `SphericalHarmonics9::project` folded that sun into the diffuse ambient and the GGX prefilter spread it over the rough reflection mips, so every pixel got a second, blurred sun from the photo's direction that filled in the shadows the real directional light cast. Separately, `prepare_scene_lightmap` ignored the environment map and baked the lightmapped ground under the analytic gradient sky times `ambient_intensity`, so baked surfaces and dynamic objects were lit by two different skies. Frostbite ("Moving Frostbite to PBR", 4.9.4), Filament's IBL documentation and Unreal's HDRI workflow all treat the sun as an analytic light and keep it out of the image-based term.

**Decision:** `render::extract_sun(ImageF&)` finds a sun (a peak at least 500 times the median luminance) and clamps every texel above `max(p99.9, 16 x median)` to that threshold, keeping its colour, and returns the removed irradiance, its direction and the texel count. `GpuAssetCache::environment` runs it on every HDR environment before baking and re-projects SH9 from the clamped image (the cooked SH holds the unclamped sky); the sky background then draws the scene sun's disc where the directional light actually is. `GpuAssetCache::environment_sun(uuid)` exposes what was removed. `prepare_scene_lightmap` samples the same sun-free HDR (256 x 128, nearest, with `environment_rotation` and `environment_intensity`) as the bake sky. Skies without a sun peak (overcast, interiors, synthetic test gradients) are untouched.

**Alternatives:** (1) Keep the sun in the IBL and drop the directional light: no real-time shadows from the sun. (2) Fit and subtract a Gaussian lobe: more exact near the aureole, but more code for no visible gain at SH9 and GGX-mip frequencies. (3) Clamp at cook time: would change the cooked asset format and the texture importer version; the runtime clamp costs well under a millisecond per environment and keeps the source data intact.

**Evidence:** `victus_render_tests -tc="sun extraction*"`; numbers are in STATUS.md for the commit.

**Consequences:** HDR-lit scenes have darker, sun-coloured shadows and reflections without a duplicated hotspot. Scenes that relied on the photographed sun as their only key light (an HDR with no directional light) keep it: the renderer and the lightmap baker synthesize a shadowed directional light from the removed sun, rotated with the sky and scaled by its intensity. Lightmaps baked before this change are stale relative to the runtime and should be rebaked.

### ADR-0237: Template lighting calibrated against the sun-free HDR sky

**Status:** Accepted (2026-11-23). Second item of the look pass.

**Context:** The 3D, no-code 3D and multiplayer templates lit their HDR-sky scenes with a 3.0 sun about 62 degrees up and exposure 1. With the photographed sun removed from the ambient (ADR-0236) the sun is the only key light, and at that height and strength the starter scenes read flat and washed out: short shadows straight under props, little difference between lit and shadow sides, and the pale paving clipping towards white. Renders of the 3D template at sun 3/4/5, elevation 35-62 degrees and exposure 1/0.6/auto showed a 5.0 sun at 35 degrees from behind the camera's right, with exposure 0.6, gave the clearest form and shadow reading with no clipped ground; auto exposure matched it after adaptation but adapts visibly at start.

**Decision:** `hdr_sky_sun` (intensity 5.0, direction (0.63, -0.57, -0.53)) and `kHdrSkyExposure = 0.6` for every template that uses the starter HDR sky. Templates on the analytic sky keep the previous sun. Engine defaults (`render::Environment`, `EnvironmentComponent`) are unchanged so existing scenes and GPU goldens are unaffected.

**Alternatives:** (1) Auto exposure in the templates: same result after a second, but a visible fade-in at start and non-deterministic first frames for screenshots. (2) AgX: flatter at this exposure; ACES stays.

**Evidence:** STATUS.md entry for the commit (template renders under Xvfb, `victus_project_tests`).

**Consequences:** New projects from those templates start with long side-lit shadows and a correct exposure. Existing projects keep their scene files.

### ADR-0238: Lava as a cracked crust with HDR molten cracks

**Status:** Accepted (2026-11-23). Third item of the look pass.

**Context:** The no-code 3D template's lava was a product of sines thresholded into round pastel blobs with a uniform 0.9 emissive: it read as a polka-dot floor rather than molten rock, and nothing in it crossed the bloom threshold. Real lava (and the look in shipped games) is a mostly dark, rough cooled crust broken by thin, very bright cracks whose width and heat vary slowly over the surface.

**Decision:** `assets/shaders/lava.vshader` uses 4-octave value-noise fBm with Inigo Quilez-style domain warping (two warp fields advected by time). The ridge of the warped field (1 - |2n - 1|) marks plate boundaries; a smoothstep near the ridge gives thin cracks, widened and brightened by a slow low-frequency heat field. Crust: base colour 0.03-0.09, roughness 0.92, a faint heat-squared ember glow; cracks: emissive hot colour x 7 (well above bloom threshold 1 at exposure 0.6), roughness 0.45. Same material parameters layout; four `lava_` helpers live in the shader file.

**Alternatives:** (1) A flow-mapped texture: needs authored maps and a licence; the procedural version is resolution-free. (2) Voronoi cracks: sharper cells but about twice the ALU for nine cell lookups per octave.

**Evidence:** STATUS.md entry for the commit.

**Consequences:** The lava pool reads as molten under the bright template sun and blooms. About 14 value-noise evaluations per lava pixel; only the lava plane pays it.

### ADR-0239: Sky-coloured distance fog and a horizon backdrop in the HDR-sky templates

**Status:** Accepted (2026-11-23). Fourth item of the look pass.

**Context:** The 3D and multiplayer templates' 20-24 m paving ended in a hard line against the sky, and the no-code 3D lava plane's far edge was visible; nothing gave distance any aerial perspective, one of the main cues that make an Unreal or Godot default scene read as a world rather than a model on a table. The existing distance fog used one constant colour: matched to an HDR sky it was right in one direction only, and it was scaled by `ambient_intensity`, which HDR scenes do not use. Unreal's Exponential Height Fog offers "Inscattering Texture" (fog radiance from a cubemap along the view ray), and Frostbite and Godot (`fog_sky_affect`) tint fog from the sky for the same reason.

**Decision:** `render::Environment::fog_from_environment` (component field `fog_from_sky`): with an environment map, pbr.frag's fog radiance is the prefiltered environment at half the mip chain along the view ray, rotated with the sky, times `fog_color` (a tint) and `environment_intensity`. It is signalled as fog mode + 4 in the existing `fog_color.w`, so no uniform layout changes; particles, precipitation and water receive the plain mode with the sky's average horizon radiance (SH9 evaluated at four horizontal directions) times the tint. The HDR-sky templates use exponential-squared fog (density 0.016, start 12-20 m) with `fog_from_sky`, and the 3D and multiplayer templates add a 400 m grass `Backdrop` plane (not lightmapped, no collider, no shadow casting) 2 cm under the play area; the no-code 3D lava grows from 90 m to 400 m.

**Alternatives:** (1) Height fog with in-scattering from the sun: more code, and the volumetric fog (ADR-0098) already exists for that look. (2) A skirt mesh that fades to transparent: sorting and a visible band where it meets the sky. (3) Larger lightmapped ground: a 400 m plane would waste the lightmap atlas.

**Evidence:** STATUS.md entry for the commit.

**Consequences:** Template scenes run to a soft horizon. One extra texture fetch per fogged opaque pixel when the option is on. Existing scenes are unchanged (the option defaults off and modes 0-3 decode as before).

### ADR-0240: Anti-tiling for repeating materials

**Status:** Accepted (2026-11-23). Fifth item of the look pass.

**Context:** Large surfaces with one repeating texture show the repeat as a regular grid, most of all on the grass backdrop of ADR-0239 and on open ground seen at a grazing angle. Megascans landscape materials in Unreal multiply a macro-variation texture over the albedo, and Unity and Unreal terrain shaders resample the texture at a larger scale with distance; Inigo Quilez's "texture repetition" techniques and Mikkelsen's hex-tiling (2022) randomise tiles instead, at 2-3x the texture fetches per projection.

**Decision:** `.vmat` `anti_tiling` (0..1, default 0, material-instance field, Studio slider) reaching the shader in `mapping.z`. Macro variation: two octaves of world-space value noise (periods about 9 m and 2.5 m) scale the albedo by 0.72-1.28, weighted by `min(2 x anti_tiling, 1)`; no extra fetch. Above 0.5, pixels beyond 6-40 m also blend up to 50 % of the base colour sampled at 0.23x frequency (triplanar or mesh UV), one extra albedo fetch per projection, skipped when the blend weight is 0. Starter materials: grass and rock 1.0 (both), paving 0.5 and planks 0.3 (macro variation only, since a resampled regular pattern ghosts), metal and crate 0.

**Alternatives:** (1) Hex-tiling: best quality, but 3 fetches per projection for every map, 9 per map with triplanar. (2) Quilez technique 3 (noise-indexed offsets): 2 fetches per map and visible blending of regular patterns. (3) A macro-variation texture: an extra asset to ship and bind.

**Evidence:** `victus_asset_tests -tc="*anti-tiling*"`, `victus_gpu_tests -tc="*anti-tiling*"`; STATUS.md entry for the commit.

**Consequences:** Starter grass, rock and paving no longer read as a grid. Existing materials are unchanged (off by default). The macro variation costs about 30 ALU per pixel on anti-tiled materials only.

### ADR-0241: Procedural city facades, glass and soft trees; screen-space reflection fallback

**Status:** Accepted (2026-11-23). Sixth item of the look pass.

**Context:** The procedural city (ADR-0202) drew every floor as one continuous dark window strip on a flat wall of a single colour per style, every building of a style the same colour, and street trees as 12-triangle octahedra (a "lollipop" on a stick). Windows and walls shared one roughness, so the glass never reflected the sky or the street. Procedural city kits in Unreal (City Sample, Houdini building generators) and in Blender (SceneCity, Buildify) get their read from three things: windows divided into bays by piers or mullions, a ground-floor shopfront with a cornice above, and colour and wear variation per building. When glossy glass was tried, opaque screen-space reflections (ADR-0199) left a fixed dither on facades seen at a grazing angle: rays that step from in front of a surface to far behind it (more than the thickness plus the step) count as misses, and with per-pixel jitter neighbouring pixels flip between the reflected facade and nothing, which TAA cannot average away.

**Decision:** `build_city_meshes`: per building a hashed brightness and warm/cool tint of the style's wall and roof colours; the bottom tier's walls fade to 72 % brightness at street level; each floor's window band is split by full-height piers (masonry, 0.42 m, 2.4-3.4 m bays) or thin light frame mullions (glass towers, 1.6 m); masonry ground floors are 5-8 m shop units with their own window shade, a coloured awning on most and piers between; a cornice lip under the top of every tier; one to three rooftop units on large roofs. Window panes move to a new `CityLayer::Glass` (roughness 0.14; walls 0.7). Trees get a taller trunk and two or three lumpy leaf clumps (42 triangles each) with smooth radial normals and a light-top, dark-bottom vertex colour. In `pbr.frag`'s `ssr_trace`, the first step found behind the stored surface is kept; a ray that finds no proper hit reflects that surface at 85 % confidence instead of returning nothing.

**Alternatives:** (1) Window textures or a facade shader on the city meshes: needs UVs, a material per style and texture assets; geometry piers keep the mesh self-contained and correct at any distance. (2) Per-window quads: 3-6x the triangles of pier strips for the same look. (3) A spatial denoise of the SSR result: a pass and a texture more; the fallback costs one register.

**Evidence:** `victus_procgen_tests -tc="*city*"`, `victus_gpu_tests -tc="*procedural city*"` and `-tc="*grazing*"`; STATUS.md entry for the commit.

**Consequences:** Buildings read as buildings at street level and from the air, and the glass reflects. A 12x12 city has 2.7x the triangles (562k) and its meshes build in about 30 ms instead of 17 ms. The SSR fallback can show a reflection of an object a ray passed behind where a correct trace would have reached the sky; at 85 % confidence and behind real geometry this is rarely visible, and it is far less visible than the dither. Closed rooms gain the most: a glossy floor reflects the walls where rays that slipped behind them used to reflect the sky (reference scene goldens regenerated).

### ADR-0242: Studio New Scene keeps the HDR environment its sun is calibrated for

**Status:** Accepted (2026-11-23). Seventh item of the look pass.

**Context:** Studio's File > New Scene builds the 3D template scene and keeps only the camera and the directional light. ADR-0237 raised that template sun from 3 to 5 and paired it with the HDR sky at exposure 0.6, but the Environment entity carrying the sky, exposure, fog, AO and contact shadows was dropped, so a new scene got the analytic default sky and lit surfaces 5/3 as bright as calibrated. Unreal's and Godot's empty new levels start with their sky, sun, exposure and fog already set up together; a new scene is where most users first judge the look.

**Decision:** `Editor::new_scene` keeps the template's Environment entity (with any lightmap reference cleared) when the project's asset database contains the starter HDR sky; otherwise it drops the Environment and resets the sun to the default `LightComponent` intensity (3).

**Alternatives:** (1) Change `render::Environment` defaults to the HDR look: breaks every GPU golden and scenes without the sky asset. (2) Always keep the Environment: a missing-asset sky in projects made from the 2D or simulation templates.

**Evidence:** `victus_editor_tests -tc="*New Scene keeps*"`; STATUS.md entry for the commit.

**Consequences:** New scenes in 3D, no-code 3D and multiplayer projects start with the same sky, exposure, fog and ambient occlusion as the templates. Other projects get the pre-ADR-0237 sun.

### ADR-0243: Procedural trees and foliage wind for the open-sky templates

**Status:** Accepted (2026-11-23). Eighth item of the look pass.

**Context:** The open-sky 3D templates were a paved square on a meadow running to a fogged horizon: right sky, light and fog, but nothing between the play area and the horizon to give depth, scale or motion. Most of what makes an Unreal level look "complete" right away is vegetation painted from a library of wind-ready plants (SimpleGrassWind-style vertex offsets). VICTUS had foliage scattering on terrain (ADR-0157) and project vertex functions in every pass (ADR-0170), but no plants to scatter and no wind. Shipping scanned plants would add tens of megabytes and alpha-tested overdraw, expensive on the software and mobile renderers.

**Decision:**
- `procgen::TreeComponent` (reflected as `Tree`) generates a seeded broadleaf (a curved, flared trunk with branches up into six to eight noise-displaced leaf masses) or conifer (a tapered trunk with five or six drooping, zig-zag-edged skirts). The trees use vertex colours and no textures, with about 2,000 to 2,800 triangles each. The crown's normals lean towards the direction from the crown centre, so it shades as one soft volume, darker underneath and inside. `procgen::build_trees` regenerates the trunk and crown as transient `ProceduralMeshComponent` children whenever a hash of the settings changes. It runs in the `procgen.update` system (play and player) and in Studio's edit-mode frame, so trees show while editing. They are never saved.
- Starter foliage materials (`project::starter_leaves_uuid`, `starter_bark_uuid`) use one vertex-function shader, `assets/shaders/starter/foliage_wind.vshader`:
  - A bend along the wind direction that grows with the square of the height above the object origin, with slow gusts and a faster sway, phased by the object position.
  - A small length-preserving drop.
  - A per-vertex leaf flutter along the normal.
  - Parameters: `params[0]` direction and strength, `params[1]` gust speed, flutter and flutter speed.
  - Bark uses the same bend without flutter, so trunk and crown stay joined. Leaves get subsurface transmission (ADR-0233).
- The 3D and multiplayer templates place 22 trees (about 30 % conifers) on the meadow, deterministically, starting 13-15 m from the centre. The wedge in front of the camera is kept clear up to 26 m.

**Alternatives:**
- Scanned CC0 plants with alpha cards: much heavier downloads and overdraw on lavapipe and GLES.
- Precompiled wind variants of the built-in vertex shaders: duplicates every pass's shader for one effect, while the vertex-function path already covers camera, shadow and lightmap variants.
- CPU-animated vertices: per-frame uploads.

**Evidence:** `victus_procgen_tests -tc="trees*"`, `victus_gpu_tests -tc="gpu trees*"`, `victus_project_tests -tc="*swaying trees*"`; STATUS.md entry for the commit.

**Consequences:**
- New 3D and multiplayer projects open with a treeline that moves in the wind and casts moving shadows.
- Vertex-function materials still have no depth prepass or motion vectors (ADR-0170). Under TAA the moving leaves resolve from history without reprojection. At this sway amplitude (about 0.15 m at the crown) this is soft rather than ghosting. ADR-0244 adds both.
- Existing projects get trees by adding a `Tree` component; the materials come with new projects.

### ADR-0244: Vertex functions in the depth prepass and object motion vectors (GAP-17, slice 3)

**Status:** Accepted (2026-11-23). Ninth item of the look pass.

**Context:** Draws with a surface-shader `vertex()` function (ADR-0170) skipped the depth prepass and the object motion-vector pass. They got no SSAO or contact shadows, and TAA reprojected them with camera motion only, so animated geometry (the ADR-0243 foliage wind, waving flags) resolved from a history that lagged behind. Unreal draws World Position Offset materials in its depth and velocity passes, and evaluates the offset at the previous frame's time to output velocity ("Output velocity from World Position Offset").

**Decision:**
- The vertex template (`engine/render/shaders/templates/surface_vertex.glsl`) runs the user function through `victus_run_vertex(model, normal_matrix, position, normal, color, time)`. `gl_Position` is `invariant`, so every variant computes the same depth for the same inputs.
- Three new variants per stage, compiled with the existing five: `Motion`, `MotionSkinned` and `MotionRetained` (`VX_MOTION`, `VX_SKINNED`, `VX_RETAINED`). The motion variants run `vertex()` twice: with the current model, palette and clock, and with the previous model rows (instance locations 3, 14, 15), the previous palette base and the previous frame's clock (`VertexMaterial.time.z`). They write the current and previous clip positions that the built-in `motion.frag` turns into velocity. Retained static groups (ADR-0230) use the current model as the previous one.
- Depth prepass: vertex-function draws use the existing `Shadow` and `ShadowSkinned` variants with `time.y = 0` (so `i.shadow` is false) in prepass pipelines. They join the prepass, giving them SSAO, unless their surface may `discard` without MSAA. `render::surface_code_may_discard(code)` checks for the `discard` keyword outside comments and stores the result in `SurfaceVertexStage::fragment_may_discard`. Vertex-only shaders, such as the starter foliage, never discard.
- Motion vectors: when TAA has a previous frame and the shader clock moved (`time != previous time`), every visible opaque vertex-function draw gets motion, including untracked draws (motion id 0, previous transform = current) and retained groups. With a paused clock, only tracked draws that moved or were re-posed do, like built-in draws. Instances (160 bytes: current instance data plus three previous model rows) go into their own `vertex_motion_buffer_`.
- Pipelines are created on first use per stage: 4 prepass slots (skinned × double-sided) and 6 motion slots (static, skinned or retained × double-sided). They are cached by stage, and a failure is logged once and falls back to the old behaviour for that draw. New counters: `SceneStats::vertex_motion_draws` and `prepass_vertex_draws`.

**Alternatives:**
- Treat vertex functions as always moving and draw them into the reactive mask: cheap, but it only shortens the history instead of reprojecting, so it blurs less but still ghosts.
- Write per-vertex motion from a stored previous-frame vertex buffer (stream-out): exact for any function but costs a full vertex buffer per draw per frame and is not available on SDL_GPU without compute skinning.
- A separate prepass variant: the shadow variant already writes plain depth through the same function, so a fourth family would only duplicate compile time.

**Evidence:** `victus_gpu_tests -tc="gpu vertex functions*"` and `victus_render_tests -tc="surface shaders: discard detection*"` (tests/render/gpu_vertex_motion_tests.cpp); STATUS.md entry for the commit.

**Consequences:**
- Swaying foliage and other animated vertex functions reproject under TAA and get SSAO from the prepass depth.
- Each vertex-function shader compiles eight vertex variants instead of five. Motion draws run the function twice per vertex.
- Motion is exact only for functions of the clock, transform and vertex. A function whose output changes for another reason between frames, such as a texture or parameter edited at runtime, reprojects as if that input had not changed.
- Culling bounds are still not grown by the offset (ADR-0170); ADR-0245 adds a per-material bound.

### ADR-0245: Culling-bounds growth for vertex functions (GAP-17, slice 4)

**Status:** Accepted (2026-11-24).

**Context:** Frustum, shadow-caster, local-light and GPU occlusion culling test a draw's mesh bounds. A `vertex()` function (ADR-0170) can move geometry outside those bounds, so wind-bent tree tops, waves or a flag displaced past its mesh popped out when the mesh bounds left the view or a shadow cascade. The renderer cannot derive the reach of arbitrary shader code. Unreal asks the material for it: "Max World Position Offset Displacement" grows the primitive bounds. Unity lets scripts override renderer bounds (`Renderer.localBounds`).

**Decision:**
- `MaterialAsset::max_vertex_offset` is the metres a material's vertex function may move a vertex, stored as `.vmat` key `"max_vertex_offset"`. It is clamped to 0..100, omitted at 0, inherited and overridable by instances (`MaterialField::MaxVertexOffset`), and shown in the Material Editor's Shader section as "Max Vertex Offset".
- `render::Material::max_vertex_offset` carries it to the renderer and is part of the material signature (now 72 words).
- `Draw::culling_bounds()` returns the mesh bounds times the model, or the skinned world bounds, grown by the offset on every side when the material has a vertex stage. Without a vertex stage the offset is ignored. It replaces the three per-draw bound computations: visibility and LOD classification, local-light caster lists, and GPU occlusion bounds. Retained instance groups (ADR-0162) grow each copy's box when the group is built, so cluster bounds include the reach.
- The starter leaves and bark materials (ADR-0243) declare 0.5 m: about 0.35 m of bend at a 10 m crown top with full gusts, plus flutter.

**Alternatives:**
- Grow bounds per shader (a `// bounds` directive in the `.vshader`): reach depends on the material's parameters (wind strength), so the material is the right owner.
- Disable culling for vertex-function draws: correct but draws every swaying tree in the world into every cascade.
- Measure the reach by running the function on the CPU: needs a GLSL interpreter and is still only a sample of `time`.

**Evidence:** `victus_gpu_tests -tc="gpu vertex functions: max_vertex_offset*"` and `victus_asset_tests -tc="material max vertex offset*"`; STATUS.md entry for the commit.

**Consequences:**
- Displaced geometry stays drawn, and keeps casting shadows, while any part of it can be on screen. This holds as long as the material declares an offset at least as large as the function's reach. Too small a value still pops; too large costs culling efficiency.
- LOD selection uses the grown bounds too, so a large offset selects slightly finer LODs.
- Existing materials keep 0 and behave as before.

### ADR-0246: Object-space triplanar mapping

**Status:** Accepted (2026-11-24).

**Context:** World-space triplanar mapping (ADR-0197) projects textures from the fragment's world position, so the texture swims over any object that moves or rotates. The 3D template's crates and moving platforms kept flat colours for that reason. Unreal's material functions (`WorldAlignedTexture` with an object-local position) and Unity's Shader Graph Triplanar node with Object space both offer object-space projection.

**Decision:**
- Every PBR vertex variant (mesh, skinned, lightmap and surface vertex templates, not the shadow or motion variants) writes `v_object` at location 6. `xyz` is the rest position scaled by the length of each model column, which gives object-space metres, so repeats per metre match world space. It is taken before skinning and before `vertex()`. `w` is the sign of the model's 3x3 determinant.
- `pbr.frag` takes the triplanar position as an argument. When the `mapping.x` uniform is 2 (object space), it projects from `v_object.xyz` and blends by the object-space geometric normal. The object-to-world frame is rebuilt per pixel from `dFdx`/`dFdy` of the object and world positions, with columns normalised, the third column flipped by `w`, and the identity fallback when the frame is degenerate. The blended triplanar normal is mapped back to world space with it. Anti-tiling noise uses the same position.
- `MaterialAsset::triplanar_object` (`.vmat` key `triplanar_object`, omitted when false, inherited and overridable as `MaterialField::TriplanarObject`), `render::Material::triplanar_object` (flag bit 128 in the material signature), the Material Editor's "Object Space" checkbox under Triplanar, and `SurfaceInput::object_position` for surface shaders.

**Alternatives:**
- Pass the inverse model matrix per draw: exact, but needs three more vec4 instance attributes or a storage buffer on every path, including GLES, for one material option.
- Transform in the vertex shader and pass a full tangent frame (three vec3 varyings): exact frame without derivatives, at three times the varying cost for every draw.
- Apply the inverse model rotation on the CPU per material: wrong as soon as one material is shared by several moving objects.

**Evidence:** `victus_gpu_tests -tc="gpu: object-space triplanar*"` (tests/render/gpu_triplanar_object_tests.cpp) and `victus_asset_tests -tc="material object-space triplanar*"`; STATUS.md entry for the commit.

**Consequences:**
- Textures and normal maps stay on moving, rotating bodies: the measured image difference between a rest pose and a rigidly moved object, camera and sun is 0 in object space.
- Every PBR draw carries one more vec4 varying. The derivative frame is computed only for object-space materials.
- The frame is constant per pixel quad, so it is approximate at silhouettes. Object space follows the rest pose, so skinned meshes keep the texture on the bind pose, and vertex-function offsets do not move the projection. Mirrored and skinned cases are not image-tested.

### ADR-0247: Orion and Nova from the maintainer's design sheet, with helmet and bare-head variants

**Status:** Accepted (2026-11-24). Maintainer direction: match the Orion/Nova character sheet as closely as the engine allows, and offer Orion and Nova with and without the helmet.

**Context:** The sheet shows Orion in black, glossy, carbon-textured armour with a black helmet, a red-tinted visor and red slit eyes, and a satin silver V on the chest. It shows Nova in white armour over a black high-cut leotard, black collar, gloves and flex zones, with ice-blue light and a bare head: a dark bob with a side-swept fringe and an East Asian face. Next to her is a helmeted turnaround. The shipped Frame 01/02 mannequins (ADR-0198, ADR-0204, ADR-0225) are white ceramic over graphite with cyan and violet light, and always wear a helmet. The renderer already has the shading a bare head needs: subsurface diffuse transmission for skin (ADR-0233), anisotropic specular for hair (ADR-0232), and alpha-tested, double-sided materials.

**Decision:**
- Each character now has seven primitives in a fixed order (`project::kCharacterFrameMesh` … `kCharacterHairMesh`): Frame, Armor, Visor, Helmet (the helmet set, 2-3), and Skin, Eye, Hair (the bare-head set, 4-6). The helmet shell now lives in its own primitive, so it can be hidden apart from the armour.
- Bare head (`tools/characters/human.py`, `human_materials.py`):
  - A MakeHuman head (CC0) fitted to the mannequin's neck, with each character's skin tone.
  - Nova's face sculpted towards the sheet: fuller, narrower lips; larger eyes; a lifted lower face and a V-shaped jaw.
  - Brows, lashes and eyes.
  - Hair as layered strand cards on an eight-tile atlas: Nova's bob has three layers and a side-swept fringe, Orion's is a crop. The outer cards use the bright tiles and the inner ones the dark tiles.
  - Materials: Skin uses `KHR_materials_diffuse_transmission`. Hair uses an alpha mask with cutoff 0.4, is double-sided, and has anisotropy along the strand.
- Looks (`mannequin.py` `Style`, `mannequin_materials.py`):
  - Orion: near-black glossy armour (clear coat), a dark steel frame and hardware, the trims' light turned off, a red-tinted visor with solid slanted slit eyes and no mouth glyph, and a satin silver painted V. The back core and emblem pucks are gone.
  - Nova: white armour, and a black mask for the leotard, centre strip, spine, gloves and flex zones. She has a black V, ice-blue light and a ribbed black collar.
- Engine/API:
  - `CharacterHelmet {Default, On, Off}`, `parse_character_helmet` and `resolve_character_helmet`.
  - `set_character_helmet(scene, root, on)` toggles the five head renderers of one instance and returns how many changed. `character_helmet(scene, root)` reports the current state.
  - `instantiate_starter_character(..., helmet)`, `TemplateOptions::helmet` and `victus new --helmet auto|on|off`. With `auto`, Orion wears the helmet and Nova does not (`StarterCharacter::default_helmet`).
  - Scripts toggle the variants with the existing `find_descendant("<Name>_Body[3]"):set_visible(...)`, so the Luau API version does not change.
  - The arena's red-tinted enemy Nova wears the helmet, so her skin is not tinted.
- Pipeline (version 6):
  - The AO bake treats the two head sets as never shown together, so neither one darkens the other.
  - `bake.rasterize` drops texels an earlier triangle already claimed, chunk by chunk. Its output is identical, but memory stays bounded by the texel count. Without this, the overlapping hair cards ran a 7 GB build out of memory.
  - `render_preview.py --helmet on|off|auto` renders either variant.

**Alternatives:**
- Two GLBs per character (helmeted and bare-headed): this doubles the download and the embedded size, and a running game cannot switch between them.
- A strand-based hair system (Kajiya-Kay with real strands): the cards plus the existing anisotropic lobe read correctly at gameplay distance, and real strands cost far more on the software and mobile renderers. A Kajiya-Kay term for the cards is possible follow-up work.
- Keeping the helmet inside the Armor primitive and hiding it in a shader: that needs a per-instance mask, while visibility per primitive is already supported in every pass.

**Evidence:** `victus_asset_tests -tc="starter characters*"`, including "helmet and bare-head variants (ADR-0247)"; `victus_project_tests -tc="templates*"`; `tools/characters/test_pipeline.py` (hair card tiles, UVs and winding; the material order matches `characters.hpp`); Cycles renders of both variants compared side by side with the sheet; STATUS.md entry for the commit.

**Consequences:**
- Each character costs up to seven skinned draws per pass, of which five are visible at a time (Frame, Armor, plus either Visor and Helmet or Skin, Eye and Hair).
- The hair cards are alpha-tested, so they have no TAA motion artefacts but alias slightly at a distance on the Low tier.
- The GLBs grow by about 4 MB each for the head textures.
- Projects created before this change keep their copied GLBs. New projects, and the starters embedded in the engine, get the new look.
### ADR-0248: Clear coat and sheen under rectangle area lights

**Status:** Accepted (2026-11-24).

**Context:** Rectangle area lights (ADR-0194) shaded only the base layer, so clear coat (ADR-0203) and sheen (ADR-0231) materials under them rendered exactly like plain ones. While adding the coat, a second problem showed up. The representative-point specular for sphere bulbs and rectangles scaled `D(a)` by the Karis energy normalisation `(a / a')^2`. `distribution_ggx` adds a 1e-7 guard to its denominator, which caps the peak at `a^2 * 1e7` for alpha below about 0.018 (roughness below about 0.13). The normalisation then scaled that capped peak down, so very glossy surfaces showed a small dim dot instead of the bulb or panel.

**Decision:**
- `rect_light` takes the coat normal, coat strength and roughness, and the sheen colour, roughness and albedo scale.
  - Sheen: the Charlie lobe towards the light's centre (the diffuse direction) times the rectangle's irradiance. The base is scaled by the sheen albedo term, as for point lights.
  - Coat: its own representative point for the coat normal and roughness. The Kelemen-visibility coat lobe times the form factor, and the layers below are scaled by 1 - Fc, in the same order as `with_coat(with_sheen(...))`.
- The representative-point lobes (base and coat on rectangles, base on sphere bulbs) evaluate GGX with the widened alpha (`sqrt(a_x a_y)` for rectangles, `a'` for spheres) instead of `D(a) * norm`. The peak is the same, `1 / (pi a_x a_y)`, and the guard no longer matters because the widened alpha is at least the light's angular size. `rect_specular_dir` is shared by both layers. Point lights without a bulb radius and the sun keep `D(a)` unchanged.

**Alternatives:**
- Linearly transformed cosines (Heitz 2016) for each lobe: accurate for rough lobes, but they need a 64x64 LTC table per BRDF (two for GGX, one for Charlie) and a bound texture on every PBR pipeline, including GLES.
- Drop the 1e-7 guard in `distribution_ggx`: fixes the cap everywhere, but it also changes every sun and point-light highlight on glossy materials and needs a separate firefly policy. That is a larger look change than this item.

**Evidence:** `victus_gpu_tests -tc="gpu clear coat and sheen*"` (tests/render/gpu_clearcoat_tests.cpp) plus the existing area-light, bulb, clear-coat, sheen, anisotropy and subsurface cases; STATUS.md entry for the commit.

**Consequences:**
- Coated and cloth materials respond to area lights.
- Glossy highlights from bulbs and panels are larger and brighter than before. On the 0.06-roughness metal floor test, the highlight grew from 208 to 927 pixels for a 0.5 m bulb and from 215 to 1388 for a 1.5 m panel, because the old values were capped. Scenes that were lit for the old look may need less light intensity on glossy floors.
- One more representative point per coated pixel per rectangle light. Sheen and coat are skipped when off.
- Sheen from the centre direction is approximate for large, close panels. Subsurface scattering and anisotropy are still not shaded by area lights.

### ADR-0249: Bounded headless submits in flight; editor tests run as three processes

**Status:** Accepted (2026-11-24).

**Context:** `victus_editor_tests` crashed intermittently under Xvfb and lavapipe since at least ADR-0243, each time in a different test case.
- Core dumps showed lavapipe calling `memset` on a pointer of -1 (a failed `mmap`) while allocating descriptor sets, and in other runs executing an unmapped JIT address.
- The cores held 65,116 to 65,532 mappings against Linux's default `vm.max_map_count` of 65,530. Almost all of them were single 4 KB pages of deleted memory files: lavapipe backs every descriptor set with its own mapped page.
- Logging `/proc/self/maps` and the RHI live-resource counters at every editor teardown showed that the engine releases its textures, buffers and pipelines. An empty Studio opened and closed five times stays at 301 mappings.
- SDL_GPU 3.4 gives each live command buffer a descriptor-set cache. The cache grows in pools of 128 sets per layout up to the heaviest command buffer it has recorded, then returns to a free list without being trimmed.
- `CommandBuffer::submit()` never waited. With a window, the swapchain paces frames, but headless rendering (tests, offscreen captures) let the CPU queue any number of heavy command buffers. Each one took a cache, so the number of full-size caches depended on how far lavapipe's queue thread fell behind. That is why the crash moved between cases and was more likely under `ctest -j2`.

**Decision:**
- On a device with no attached window, `submit()` takes a fence and keeps at most three submits in flight, waiting for the oldest before a fourth proceeds. `wait_idle()` and device destruction release the remaining fences. Windowed submits are unchanged.
- `victus_add_test` gains `NO_TEST`. The editor test binary is registered as three CTest tests, filtered by source file: `victus_editor_tests` (editor_tests.cpp, 34 cases), `victus_studio_tests` (studio_ux_tests.cpp, 41 cases) and `victus_editor_tools_tests` (gizmo and asset store, 9 cases). The two long groups run in parallel, and each starts from a fresh device.
- `victus_perf_budgets` is `RUN_SERIAL`. After the split, `ctest -j2` scheduled it next to an editor group, and its CPU frame-time ceilings failed only because of that.

**Alternatives:**
- Only splitting the tests: tried first. One split group still crashed at 65,116 mappings on the second full run, because the count depends on timing, not on how many cases share a process.
- Raising `vm.max_map_count` in CI: needs root and hides the limit.
- Patching SDL_GPU to trim descriptor pools: the right upstream change, but it means carrying a patch on a fetched dependency (and does nothing for `VICTUS_USE_SYSTEM_SDL`).
- Applying the bound to windowed devices as well: SDL already limits swapchain frames in flight, and a submit-count bound could stall games that submit several command buffers per frame.

**Evidence:** STATUS.md entry for the commit (core-dump analysis, peak mappings before and after, full ctest runs).

**Consequences:**
- Headless frames on a CPU far ahead of the GPU now wait instead of piling up. This bounds memory as well as descriptor caches.
- The underlying SDL_GPU behaviour remains. A window-attached process on lavapipe that records very heavy frames still keeps its caches at their high-water mark. KNOWN_LIMITATIONS records the `sysctl vm.max_map_count` workaround. Hardware Vulkan drivers do not map a page per descriptor set.

### ADR-0250: Screen-space reflections without TAA from a half-resolution history capture

**Status:** Accepted (2026-11-24).

**Context:** Opaque screen-space reflections (ADR-0199) trace against last frame's colour and linear depth, which the TAA resolve writes. Medium has no TAA, so glossy floors, wet streets and polished metal lost their reflections on that tier, the one most players on modest hardware use.

**Decision:**
- Without TAA, a fullscreen pass `ssr_history.frag` runs after the opaque and transparent passes. It writes this frame's HDR colour and linear depth into the existing history pair at half the render resolution:
  - Colour is read bilinearly at the texel corner, a 2x2 box, with NaN and infinity set to 0, as in TAA.
  - Depth is the farthest of the 2x2 block (`textureGather`). A nearer sample put a grazing floor in front of its own reflected rays.
- The pass is declared a side effect: nothing in the frame reads it, and the render graph culled it otherwise.
- Without TAA, the trace takes every `ssr_steps` step and a fixed noise pattern (`ssr_frame.x = 0`). Nothing averages a pattern that changes each frame, so it would shimmer. TAA keeps half the steps and the rotating pattern.
- The capture is skipped in capture mode (probe and thumbnail renders, which have no previous frame), in debug views, on GLES (no spare texture units) and for orthographic cameras. The render path reports `ssr_opaque` Active with "(history capture pass, no TAA)".

**Alternatives:**
- Full-resolution capture: twice the reflection detail, but four times the memory. At 1080p the two RGBA16F and RG16F pairs come to about 50 MB, against about 12 MB at half size.
- Tracing the current frame's depth prepass: the prepass has no colour, and the forward pass cannot read the colour it is writing.
- Enabling TAA on Medium: it adds a resolve pass and ghosting on the tier meant to be cheap.

**Evidence:** STATUS.md entry for the commit (pixel counts against High with TAA, perf budgets, full ctest).

**Consequences:**
- Medium reflections are softer than High's, with half-resolution edges, and like TAA's they lag one frame.
- The simulation template's live texture count grew by four, to 20, and its perf budget was raised from 17 to 22.
- GLES still has no opaque SSR.

### ADR-0251: LOD hysteresis and cross-fade for retained-group clusters

**Status:** Accepted (2026-11-24).

**Context:** The LOD history behind hysteresis (ADR-0077) and the dithered cross-fade (ADR-0184) is keyed by motion id. Retained instance-group clusters (ADR-0162) have no motion id: their motion-vector path depends on that. So scattered foliage (ADR-0164), static draws promoted into groups (ADR-0230) and user groups switched level in one frame, and could flip back and forth at a threshold. The ROADMAP listed this as the remaining LOD cross-fade work.

**Decision:**
- A cluster draw is tracked for LOD by the group's id (slot and generation) and its first instance in the group buffer, together with the mesh. A rebuilt group gets a new generation and starts without history.
- Clusters then use the existing paths:
  - Hysteresis.
  - A fade over `lod_fade_frames`: a dithered copy at the outgoing level, which casts no shadow and skips the pre-pass.
- Neighbouring clusters merge into one draw only when their fade values match.

**Alternatives:**
- Giving clusters a synthetic motion id: the motion-vector pass would then treat them as moving objects with the representative copy's transform.
- Per-instance fades inside a cluster: needs per-instance LOD state in the group buffer, while the group LOD is per cluster by design.

**Evidence:** STATUS.md entry for the commit (`gpu lods: cross-fade*` with a one-copy group: same thresholds, triangle counts and pixel checks as the tracked draw).

**Consequences:**
- While a cluster fades, all of its copies are drawn twice, at both levels, for `lod_fade_frames` frames. Hysteresis keeps switches rare.
- A fading cluster loses early-Z for those frames, and breaks a merged run of clusters into separate draws.
- Group statistics now include `lod_held` and `lod_fading`.

### ADR-0252: Nova sheet-fidelity pass

**Status:** Accepted (2026-11-24).

**Context:** The maintainer asked for Nova to be a one-to-one replica of the ORION & NOVA character sheet. ADR-0247's Nova was too far from it:
- a slender straight figure, mostly white armour on the torso and a bust plate split by a lit seam;
- a small-eyed face with thin lips;
- a bob that grew a fin of cards behind her right ear.

**Decision:**
- Body: a `Spec.curves` sculpt in `fit.py` with smooth bands for bust (and lift), waist, hips, glutes and thighs. It runs before the head pass and is used only by Nova.
- Torso and limbs (`plates.py`, `mannequin_materials.py`):
  - one mirrored bust plate;
  - a graphite corset to the crotch;
  - narrow pearl hip bands;
  - a vertebra column;
  - the black undersuit above a leg line, with straps and a black seat;
  - white bicep sleeves;
  - segmented black forearm inserts;
  - white kneecaps;
  - a painted stroke-font "NOVA" under the V;
  - a pearl palette.
- Head (`human.py`): a skin, eye, lid and lip sculpt, and the bob re-cut into three layers with a side part and a long swept fringe. The bob's scalp shell has a clean hairline (`materials.py`).
- `mannequin.Head` keeps only the occupancy component connected to the centre, inside a cleared border.

**Alternatives:**
- Hand-sculpting Nova in Blender: the pipeline is procedural and reproducible from CC0 sources, and a hand-made mesh would break that.
- A separate Nova base mesh: the shared MakeHuman topology keeps the skeleton, blend shapes and clips identical to Orion's.

**Evidence:** the STATUS.md entry for the commit, `test_pipeline.py` 14/14, and the regenerated review renders.

**Consequences:**
- Nova's file grows from 282,208 to 300,096 triangles. Drawn bare-headed she uses 257,824, near the 260k ceiling, so later head detail needs to save triangles elsewhere.
- GLB size grows from 21.60 MB to 22.36 MB.
- The `mannequin.Head` fix also applies to Orion's helmet hull. It is to be confirmed in his rebuild.

### ADR-0253: Nova cybernetic detail, satin plates and skin

**Status:** Accepted (2026-11-24).

**Context:** The maintainer said ADR-0252's Nova still lacked the sheet's density: the black under-layer had no machined hardware, the plates looked like glossy plastic and so did the skin.

**Decision:**
- A new `techdetail.py` paints the black under-layer and the graphite plates per texel. It uses body-following coordinates (angle and bone distance on the limbs, triplanar on the torso) and a three-level brick lattice of raised and sunk pieces, slots, bolts, chamfers and sparse silver. The seat and corset front get glossy hexagonal micro-scales.
- White plates: black teeth bite into their edges, the panel lines are finer, the roughness goes from 0.16 to 0.30 and a light clear coat is added (`CLEARCOAT_BY_KEY`).
- Skin: a `makeup` head-style field adds lash liner, lid shadow, blush and a deeper lip centre. The lips are less saturated and the hair less glossy. `render_preview.py` adds random-walk subsurface to `_Skin`.
- The detail is in textures only, so the triangle counts are unchanged.

**Alternatives:** Modelled greebles would cost geometry. Nova drawn bare-headed is already at 257,824 of the 260k triangle budget.

**Evidence:** the STATUS.md entry for the commit, `test_pipeline.py` 14/14, and the regenerated review renders.

**Consequences:**
- The GLB grows from 22.36 MB to 24.17 MB, because the detailed maps compress less.
- The triangle counts are unchanged: 300,096 in the file, 170,160 drawn with the helmet and 257,824 bare-headed.

### ADR-0254: Nova sheet close-up pass (plate dissolve, knees, boots, tucked bob, face)

**Status:** Accepted (2026-11-24).

**Context:** Review of ADR-0253 against the sheet's close-ups. The plates were too bright, and the white-to-black transition was a clean edge where the sheet breaks it up. The knees were white. The boots were plain. The bob covered the ears, and the face was broad in the lower cheeks.

**Decision:**
- Plates (`mannequin_materials.py`, `mannequin.py`):
  - the pearl is greyer (0.45 linear);
  - the edges dissolve into the black in stepped clusters at three scales (2.4, 1.1 and 0.55 cm cells), with reach that varies along each edge on low-frequency noise;
  - finer secondary seams, per-panel tone variation and small engraved service marks.
- Knees (`plates.py`): Nova's kneecap is graphite, so the knee carries the cybernetic layer.
- Corset: a centre seam and two princess seams curving to the waist, stitched, with softly domed panels between them.
- Boots: black cybernetic side panels slanting back, a black heel counter and a lace panel over the instep.
- Bob (`human.py`): each strand in the ear band is rotated about the head axis, blended by height, so the hair passes behind the ear and the face-framing locks stay in front. The scalp shell around the ear is painted as sleek combed hair (`human_materials.py`).
- Face: slimmer lower cheeks, a defined cheekbone, lifted outer eye corners and a small forward chin point. The skin tone is less saturated.

**Alternatives:**
- Cutting the bob around the ear with separate card sets would add triangles, and the bare-head set has no headroom left.
- A per-point azimuth remap looped the crown strands, whose meridians cross the ear band.

**Evidence:** the STATUS.md entry for the commit, `test_pipeline.py` 14/14, and the regenerated review renders.

**Consequences:**
- The triangle counts are unchanged: 300,096 in the file. Only the hair card positions moved.
- The GLB is 24.22 MB.

### ADR-0255: 2D normal maps and shadow casters

**Status:** Accepted (2026-11-24).

**Context:** GAP-19: 2D lights (ADR-0065) lit every sprite flat and nothing blocked them. Godot's 2D lights have normal maps and occluders, and Unity's 2D renderer has normal maps and Shadow Caster 2D.

**Decision:**
- Normal maps:
  - `Sprite::normal_map` and `SpriteComponent::normal_map_asset` (`normal_map` in scenes, a drop target in the inspector) hold a tangent-space normal map (green up, imported linear by the `_n`/`_normal` suffix rule).
  - Sprite vertices carry the world tangent frame in one float: the tangent angle (rotation, plus pi for `flip_x`), plus 8 when exactly one flip mirrors the bitangent. UVs are packed as two unorm16 values, so the vertex stays at 20 bytes. A full vec4 frame (36 bytes) and a 24-byte vertex both put templates over their GPU buffer budgets.
  - When a lit batch has a normal map, `render_lights()` first draws the lit batches into an RGBA8 normal buffer (`sprite_normal.vert/frag`), cleared to "no normal" (alpha 0). Texels with sprite alpha below 0.5 are discarded. Lit sprites without a map still write alpha 0, so a flat sprite on top hides the normals underneath.
  - `light2d.frag` multiplies by N·L where the buffer's alpha is 1, with L towards a light `height` above the sprite plane (`Light2D::height`, `Light2DComponent::height`, scaled like the radius). Flat sprites render exactly as before.
- Shadows:
  - `SpriteBatch::add_shadow_caster(outline, self_shadow)` takes a simple polygon in world space. Points that are not finite and zero-area outlines are rejected. The outline is stored counter-clockwise and, unless `self_shadow`, ear-clipped once.
  - Each visible light with `shadows` (and `shadow_strength` > 0) gets an R8 mask. Every edge of every caster whose bounds touch the light is extruded on the CPU away from the light to 4× its radius and drawn as 1. The union of these quads is the caster plus everything behind it. The interiors of casters that do not self-shadow are then drawn as 0.
  - The light is drawn on top of the accumulated light target and multiplied by `1 - strength * mask`.
  - Unshadowed lights still share one pass. A shadowed light with no casters in reach is drawn as an ordinary light.
  - `gameplay::ShadowCaster2DComponent` holds a local outline (empty = the Sprite rectangle, or a unit square), `self_shadow` and `enabled`. `extract_lights_2d` gathers casters only when an enabled light uses shadows.
  - `Light2DComponent` gains `shadows` and `shadow_strength`.
- Stats: `SpriteBatchStats::normal_mapped_sprites`, `shadowed_lights` and `shadow_casters`, and `SceneView` `shadowed_lights_2d`.

**Alternatives:**
- A 1D polar shadow map per light (Godot's approach) gives soft-edge filtering and scales to many casters per light, but needs a polar render target and a per-light resolution choice. Edge extrusion is exact, works on GLES 3.0 unchanged and costs only vertices for the small caster counts of 2D scenes.
- Stencil volumes would avoid the mask texture, but the RHI has no stencil-only passes on the GLES path.

**Evidence:** the STATUS.md entry for the commit and `gpu: 2d light*` 8/8 on Vulkan and GLES.

**Consequences:**
- Each shadowed light costs two extra render passes (mask, then the light). Lights without shadows cost nothing extra.
- Shadow edges are hard, aliased at one pixel.
- A caster's lit interior also hides shadows cast onto it by other casters. Use `self_shadow` where that matters.
- The normal buffer costs one RGBA8 target at the frame size, and only in frames that have normal-mapped lit sprites.

### ADR-0256: Tilemap camera culling

**Status:** Accepted (2026-11-24).

**Context:** GAP-19: `extract_sprites` turned every painted tilemap cell into a sprite each frame, whether it was on screen or not. A large map paid sort, vertex and upload costs for cells the camera never sees. Godot and Unity both cull tilemap chunks against the camera.

**Decision:**
- `SpriteBatch::begin` stores the world-space bounds of the view (`view_min()`, `view_max()`): the four corners of the clip-space square at z = 0, mapped through the inverse view-projection.
- For each tilemap, the four view corners go through the inverse of the map's world matrix into the map's local plane. Their bounds, divided by the cell size and padded by one cell, give an integer cell range, clamped to the int32 key range.
- When the range has fewer cells than the map has painted cells, the range is looked up cell by cell in the hash map. Otherwise each painted cell's key is tested against the range. Either way the cost is bounded by the smaller of the view and the map.
- Non-finite or non-positive cell sizes and non-finite bounds disable culling, so such maps draw as before.

**Consequences:**
- Off-screen cells cost nothing in sorting, vertex building or upload.
- The one-cell pad covers rotated tiles and filtering at the edges. Tiles larger than their cell are not supported by the pad.
- Culling assumes the map lies in the batch's z = 0 plane, as all 2D tilemaps do.

### ADR-0463: 1024 px texture cap on software rasterisers

**Status:** Accepted (2026-12-19).

**Context.** ADR-0435 makes the player upload RGBA8 on software rasterisers (llvmpipe, SwiftShader, WARP) because sampling BC/ASTC there is about 15x slower. The starter characters carry 2048 px maps that import as BC7, so on lavapipe each one became a 22 MB RGBA8 mip chain: the 3D template held 865 MB of textures instead of the roughly 220 MB it holds compressed, and `victus_perf_budgets` failed on CI for the 3D and multiplayer templates and the arena sample.

**Decision.** `runtime::GpuAssetCache::set_max_texture_size(px)` uploads textures larger than `px` from the first mip level that fits (`size_cap_level`), for loose and model-embedded textures and for mip-streaming re-uploads, which cannot raise a texture above the cap. The residency accounting counts only the uploaded levels. The player sets 1024 px when it detects a software rasteriser; `VICTUS_MAX_TEXTURE_SIZE` sets any cap (0 = none) on every device.

**Consequences.** The 3D template's textures on lavapipe drop from 865 MB to 395 MB (arena 830 to 361 MB, multiplayer 475 to 240 MB). That is still above the old budgets, which were measured with BC7 uploads, so the three `gpu.texture_bytes` budgets were raised to the new values plus 25%. Software-rendered runs show at most 1024 px texture detail, which their usual 640x360 to 1080p output does not resolve. Hardware GPUs are unchanged.

### ADR-0462: Sequencer Export Video

**Status:** Accepted (2026-12-19).

**Context.** ADR-0436 made `victus run --video` record a deterministic run with sound, but only from a terminal, and the component matrix listed the missing Studio button as the Sequencer's main gap. Recording inside the Studio process would need a second swapchain-sized render loop with its own fixed-step clock, offline audio and a scene copy, all while the editor keeps drawing.

**Decision.** The Sequencer toolbar gets Export Video..., a dialog with the output file (project-relative or absolute; the extension picks the format), frame rate (divisors of 60), length (0 = the open sequence's duration, at most 600 s) and size (0 = the project's window size). `Editor::video_export_command` builds `victus run <project> --scene <scene> --frames ceil(seconds*60) --video <file> --video-fps N --no-hot-reload [--width W --height H]`, and `start_video_export` runs it as a `process::ChildProcess` with the project as working directory. The CLI is found next to the Studio's executable, through `VICTUS_CLI`, or on `PATH`. The recording plays the saved files, so it is refused while the scene or the sequence has unsaved changes or while playing. `poll_video_export` runs every frame (also with the Sequencer closed), drains the child's output, and reports success only for exit code 0 and a non-empty file; otherwise the recorder's last line (for example a missing ffmpeg) is shown. Export can be cancelled, which kills the recorder.

**Consequences.** The recorder gets its own window, GPU device and audio, and the Studio stays responsive while it runs; on lavapipe a 1 s, 320x180 clip of the 3D starter scene takes about 12 s. The clip still starts at the scene's beginning: the dialog warns when no enabled SequencePlayer plays the sequence on start, because then the sequence will not appear. There is no preview of the encoded file in the Studio, no progress bar beyond the recorder's printed lines, and the recorder window opens on the desktop while it runs. Tests check the command line, the refusals, and success and failure through stand-in recorder scripts (POSIX); the real CLI and ffmpeg path was checked by hand with the same arguments.

### ADR-0461: Previous Versions for prefabs and victus.project

**Status:** Accepted (2026-12-19).

**Context.** ADR-0430 added File > Previous Versions for the open scene only. Prefabs and `victus.project` are also saved with `fs::write_safely`, so they already keep two verified earlier saves beside them. A bad Apply to a prefab, or a settings change that broke the game, still had no way back from the Studio.

**Decision.**
- `Editor::versioned_files()` lists every file with earlier saves: the open scene first, then `victus.project` and each prefab asset. `file_versions(file)` and `restore_file_version(file, generation)` work on any of them, and `scene_versions` and `restore_scene_version` now call them.
- The Previous Versions window has a file picker. Prefabs and scenes also get Previous Versions... in the Assets right-click menu, which opens the window on that file.
- Every restore checks the chosen version first: scenes load into a probe scene, prefabs go through `parse_prefab`, and project settings are opened from a scratch copy with `Project::open`. Then `fs::restore_generation` runs with the matching document validator, so the replaced save becomes version 1 and the restore can be undone the same way.
- After a restore, the open scene is reopened. A restored prefab updates its instances in the open scene and is recorded as the Studio's own write, so the hot reloader does not apply it twice. A restored `victus.project` replaces the in-memory settings.
- Restores are refused while playing. Restoring the open scene or a prefab is also refused while the scene has unsaved edits, because both rewrite the open scene.

**Consequences.** There are still only two generations per file, there is no preview or diff of a version, and materials, tile sets and editor layout keep no history. Settings that are read once at startup, such as the window size, take effect on the next Play or when the project is reopened.

### ADR-0460: Environment queries for behaviour trees

**Status:** Accepted (2026-12-19).

**Context.** Behaviour trees could only pick a random point near the entity (`random_point`). Cover, flanking, keeping distance and other "find a good spot" tasks had to be written as Luau actions with hand-rolled raycasts and path calls, so every game repeated the same code and none of it was visible in the tree editor.

**Decision.**
- A `query` leaf node holds an `EnvQuery` (`engine/ai/include/victus/ai/query.hpp`). It generates candidates around `self` or a blackboard key, either as rings (centre plus `rings` circles, alternate rings offset half a step) or as a grid (`spacing`, square shells outward, so the 1,024-candidate cap keeps the nearest points). Candidates are snapped to the navmesh when one is built (`project`), and points that snap together count once.
- Tests are `distance` (straight line, `min`/`max`), `visible` (a physics ray between eye heights, `want` true or false; a filter only) and `reachable` (a complete navmesh path, `min`/`max` on its length; straight-line distance without a navmesh). Every test filters. A test with `prefer: near|far` also scores: its raw value is normalised to 0..1 over the survivors and multiplied by `weight`. Candidates are ranked by total score, and ties go to the earlier candidate, so results are deterministic.
- The best point is written to `key` and its score to `<key>_score`. The node fails when a referenced key is unset or nothing survives. Queries run synchronously in one tick.
- The pure part (`query_candidates`, `run_query` over a `QueryWorld` of callbacks) does not depend on scenes, physics or navigation, so it is tested with fake worlds. The AI system supplies raycasts and navmesh callbacks.
- The Studio Behaviour Tree Editor has a "Find Best Point" task, with a cover search as its default, and edits the generator and the test list.

**Consequences.** There is no time slicing or caching: a 1,024-point query with line-of-sight and reachable tests costs one ray and one path per candidate in a single tick. There are no dot-product, overlap or custom script tests. The AI Debugger draws the last query each tree ran (rejected, passed and best points); queries run from scripts are not drawn. Visual scripts get two fixed-shape nodes, Find Cover (`ai.find_cover`: hidden from a position or entity, nearest first) and Find Point Away (`ai.find_point_away`: reachable, farthest from it), which compile to `ai.query` calls; graphs cannot build arbitrary test lists. Scripts call `ai.query(entity, spec)` with the node's fields, where `around` and `from` may also be vectors or entities, passed as private keys that are resolved before the blackboard.

### ADR-0459: Hardware validation script and manual self-hosted workflow

**Status:** Accepted (2026-12-19).

**Context.** No VICTUS rendering result comes from a physical GPU yet. Compute that could change this (cloud credits, donated machines, lab VMs) arrives as short-lived or borrowed Linux machines, often without anyone who knows the CI steps by heart. A run that is not written down the same way every time cannot update the platform matrix, and a software Vulkan device can be mistaken for a GPU.

**Decision.**
- `tools/hardware/run_validation.sh` does one complete, repeatable run on Linux: build packages, Release build with tests and benchmarks, machine and driver reports, the GPU suite on Vulkan and on OpenGL ES, the full ctest suite, a 300-frame windowed player run, the render showcase at 1920x1080 and every benchmark executable as `victus.bench.v1` JSON. Each step's pass or fail is recorded and the run continues, so one failure does not hide the rest. Results go into a dated, revision-named folder and a `.tar.gz`.
- A run is called hardware only when `vulkaninfo` reports a discrete or integrated GPU. Otherwise the script exits with code 3, or with `--allow-software` labels the summary as a software run.
- `.github/workflows/hardware.yml` runs the script on a self-hosted runner selected by label, only through `workflow_dispatch`, with read-only permissions, and uploads the results folder. It never runs on pull requests, because self-hosted runners in a public repository must not run code from forks.
- The script does not install GPU drivers, upload anything, or edit documentation; results are attached to the change that updates the platform matrix.

**Consequences.** Linux only; Windows, macOS and Android devices are still manual. GPU timings come from the benchmark executables only, with no per-pass GPU timestamps yet. The workflow needs a maintainer to register a runner, so nothing changes until a GPU machine is available.

### ADR-0458: Saved audio mix in victus.project

**Status:** Accepted (2026-12-19).

**Context.** The Studio Audio Mixer (ADR-0455) edited the live audio engine only. Its settings were lost when the Studio closed, and the low-pass, reverb sends and ducking were also lost on Play, because `AudioEngine::stop_all` clears bus effects. Games had to repeat the mix in Luau.

**Decision.**
- `victus/audio/mix.hpp`: `Mix` (per bus volume, mute, low-pass, reverb send and ducking, plus reverb decay and damping), `capture_mix`, `apply_mix`, and `mix_to_json` / `mix_from_json`, which write only values that differ from the defaults and reject unknown buses, out-of-range values and invalid ducking with a reason.
- Projects keep the mix in the `"audio"` key of `victus.project`, read through `ProjectSettings::extra`, so `engine/project` does not depend on audio and older projects are unchanged.
- The player applies the mix at start and after every scene change. Scene changes keep the player's current volumes and mutes, which are game settings, and restore the effects.
- The Studio applies the mix when audio starts and keeps the mixer as it was across Play: captured on Play, restored after `stop_all`, and on Stop. The Audio Mixer has Save to Project, Revert and an unsaved-changes marker; saving is disabled during Play.

**Consequences.** One mix per project: there are no snapshots or per-scene mixes yet. An invalid `"audio"` section stops the player with the parser's message, like other invalid project settings.

### ADR-0457: Studio 2 polish from screenshots, four graph nodes and course screenshots

**Status:** Accepted (2026-12-19).

**Context.** Screenshots of each Studio 2 workspace taken with `victus_editor --screenshot` showed defects you cannot see in tests: Place tile captions clipped mid-letter, the Art and Audio workspaces opening with their main tool hidden behind another tab, Audio Mixer strips running past the panel edge, Character Creator preset buttons clipped, and four Environment looks sharing one icon. The courses (ADR-0456) also needed visual-script nodes for cutscenes and AI hearing that did not exist, and had no screenshots.

**Decision.**
- Tile captions are cut at a word boundary with "..." (UTF-8 safe). Workspace layouts can name a panel to focus: Art focuses Environment, Audio focuses Audio Mixer.
- Mixer strips size from the panel width (78 to 132 px) and wrap to new rows; bus names read "SFX" and "UI". Preset buttons in the Character Creator wrap at the panel edge.
- New icons Moon, Cloud, Fog, Rain and Snow, so each Environment look has its own icon.
- New graph nodes: Play Sequence and Stop Sequence (`sequence.play`, `sequence.stop`), Report Noise (`ai.report_noise`, Navigation, emits `ai.report_noise(position, loudness, self.entity)`) and the pure Find Child (`entity.find_child`). The existing test that every library node compiles to valid Luau covers them.
- Six screenshots (`s2_build`, `s2_world`, `s2_art`, `s2_audio`, `s2_characters`, `s2_debug`) are added to `tools/website/screenshots.py` and placed in the Studio 2 course. The FPS and hybrid courses use the new nodes.

**Consequences.** The screenshots need retaking when the panels change; `screenshots.py` can regenerate them. Mixer settings are still session-only, not saved to an asset.

### ADR-0456: Long game courses on the website

**Status:** Accepted (2026-12-19).

**Context.** The website's lessons build one small game each in about fifteen minutes. They show the Behaviours but none of Studio 2 (ADR-0450 to ADR-0455), visual scripts, Luau, AI, audio, streaming or characters, so there was no path from a first game to a full one.

**Decision.** Six long courses in `tools/website/courses.py`, written into `website/learn/course-*.html` by `build_pages.py` with the same `tutorial()` page template: a Studio 2 tour, a 2D arcade shooter, a top-down 2D adventure, a hybrid 2.5D world, a first-person game and a third-person city. Each names the engine feature behind every part of the game and shows the same feature with Behaviours, a visual script and Luau where it helps. Node titles, field names, menu paths and Luau calls are taken from the engine source (graph node registry, reflected behaviour fields, the script bindings and the Studio menus).

**Consequences.** The courses must be edited when a node, field, menu or function they name changes; `check_website.py` catches broken links but not renamed UI. They have no screenshots or videos yet: capture them with `victus_editor --screenshot` when the Studio 2 panels settle.

### ADR-0455: Studio panels for engine systems that had none

**Status:** Accepted (2026-12-19).

**Context.** The engine matrix lists systems that only had APIs, scripts or CLI commands: MIMIC humans (`victus human`, `.mhm` import), world partitioning (`victus world`), audio buses (`audio.set_volume` in Luau), and the Environment component (dozens of fields in one long Inspector list). People who do not write code could not reach them, and the Studio gave no overview of what the engine can do.

**Decision.** Five new panels, each in its own source file and each built only on existing public engine APIs:
- **Systems** (`studio_systems.cpp`): a catalogue of 35 engine systems grouped by area, with what each does, its maturity from `docs/ENGINE_COMPONENT_MATRIX.md`, how many objects in the open scene use it (counted from ECS archetypes), a button that opens its Studio tool and an "Add to selected" menu for its components.
- **Environment** (`studio_environment.cpp`): one-click looks (Clear Day, Golden Hour, Overcast, Night, Foggy, Rain, Snow, Neutral Studio), the quality tier, the Environment fields split into sky, camera, lens, shadows, fog, clouds and weather sections (reflected field editors, one undo step per drag), Bake Lighting, and the scene's post-process, fog, reflection and light probe volumes.
- **Audio Mixer** (`studio_audio.cpp`): a strip per engine bus with volume, mute, ducking meter, reverb send, low-pass and sidechain ducking, the shared reverb, voice statistics, every sound source with preview, and "Copy as Luau" for the settings.
- **World** (`studio_world.cpp`): a top-down map of the scene with the streaming grid, the `.vworld` the scene streams and its cells, "Create World" through `world::partition_scene` (the code `victus world` uses; the scene is saved first and reopened as the persistent scene, after a confirmation), and the scene's streaming sources, cities, traffic, trees, water and nav mesh surfaces.
- **Character Creator** (`studio_character.cpp`): MakeHuman's macro sliders (`human::Phenotype`), all modelling modifiers from the vendored `modeling_modifiers.json`, presets and randomize; saving writes `assets/characters/<name>.mhm`, which ADR-0431 imports as a rigged Humanoid, and "Save & Place" puts it in the scene.

**Consequences.** Every system in the matrix is reachable from the Studio. The panels change no file formats. Mixer settings belong to the Studio session (the engine has no saved mixer asset yet); "Copy as Luau" is the bridge until one exists. The Character Creator has no live 3D preview; the character appears after saving. Create World rewrites the scene file, so it asks first.

### ADR-0454: Studio Place panel

**Status:** Accepted (2026-12-19).

**Context.** Adding a light, a character or a particle effect meant knowing which menu or which component to add to an empty object. Unity's GameObject menu, Unreal's Place Actors panel and Roblox's Toolbox show ready objects as a gallery.

**Decision.** A Place panel with category chips (Shapes, Lights & Camera, Characters, Gameplay, 2D, Effects, World, UI), search and a tile per ready-made object. Each tile calls the same Studio functions as the menus (`create_entity`, `make_role`, `add_character`, `add_effect` for every particle preset, `create_terrain`, `add_component`, `create_ui_element`), so placing is one undo step and produces exactly what the menus did.

**Consequences.** New objects need a tile to be discoverable here; the menus keep working as before.

### ADR-0453: Systems catalogue in the Studio

**Status:** Accepted (2026-12-19).

**Context.** See ADR-0455; the catalogue is the entry point for "what can this engine do".

**Decision.** The catalogue is a static table in `studio_systems.cpp`. Maturity labels copy `docs/ENGINE_COMPONENT_MATRIX.md` by hand.

**Consequences.** When a system's maturity changes in the matrix, the table must be updated too.

### ADR-0452: Redesigned Inspector

**Status:** Accepted (2026-12-19).

**Context.** The Inspector drew labels after widgets, in ImGui's default style, with every component as a plain header, so long components (Environment, Character Controller) were hard to scan.

**Decision.** A header with the object's icon, name, prefab/children/component chips and a filter box that matches component names, categories and field names; each component is a card with a colour and icon from its reflected category and its remove control in the header; every field is a labelled row (label left, widget right, `kit::prop`). The reflected field editors are unchanged, so every component keeps working.

**Consequences.** Tests that look widgets up by label keep working because `kit::prop` keeps the original `##id`.

### ADR-0451: Experience levels

**Status:** Accepted (2026-12-19).

**Context.** The engine serves people making a first game and people tuning a renderer. Showing every setting overwhelms the first; hiding settings frustrates the second.

**Decision.** Guided, Creator (default) and Expert, switched from the workspace bar and saved in the Studio preferences (`experience`). Guided shows tips and hides expert-only sections (unknown components, lens effects, cloud details); Expert adds component categories, UUIDs and engine module names. Nothing is disabled at any level, only shown or hidden.

**Consequences.** Panels check `experience()` where they hide detail; new panels should follow the same rule.

### ADR-0450: VICTUS Studio 2 front end

**Status:** Accepted (2026-12-19). Research and plan: `docs/STUDIO_REDESIGN.md`.

**Context.** The Studio had panels for many systems but no overall structure: one default layout, no task-focused workspaces, and many engine systems with no UI at all.

**Decision.** Keep Dear ImGui (ADR-0005) and the existing panels; add a design kit (`widgets_v2.cpp`: property rows, component cards, tiles, segmented controls, status dots), a workspace bar under the toolbar with Build, World, Logic, Art, Animate, Characters, Audio, UI and Debug tabs (Blender-style workspaces mapped onto layout presets; four new presets: Art, Characters, Audio, Interface), and the panels in ADR-0451 to ADR-0455. Open-panel masks grow to 64 bits.

**Consequences.** Saved custom layouts from older Studio versions load as before (their masks fit in the low bits). New panels are in new files so parallel work on existing panels does not conflict.

### ADR-0440: Top-down 2D navigation on a walkability grid

**Status:** Accepted (2026-12-19).

**Context.** Navigation was 3D only: Recast builds navmeshes from 3D colliders and terrains, so a 2D game (tilemaps, Collider2D walls) had no way to make an enemy walk to the player around walls short of hand-written steering. Godot (NavigationRegion2D), GameMaker (mp_grid) and GDevelop (pathfinding behaviour) all ship this, and "enemy chases the player" is one of the first things a 2D game needs.

**Decision.** `engine/navigation/grid2d.hpp` adds a uniform walkability grid over the XY plane. Obstacles are Collider2D shapes on entities without a RigidBody2D or with a Static one (boxes, circles and capsules as polygons, polygons, closed outside-colliding chains filled, open chains and inside loops as walls; triggers and one-way platforms ignored) and the boxes and loops of StaticShapes2D, which tilemaps write (loops filled even-odd, so holes stay walkable; one-way boxes ignored), all in world space through `world_matrix`. A cell is blocked when its centre is inside an obstacle or within `agent_radius` of an edge; only the cells in each obstacle's grown bounds are tested. Bounds default to the obstacles' plus a margin, and areas above 4M cells fail with a message instead of allocating. Paths use A* with an octile heuristic, 8-way moves that never cut a blocked corner, a straight line when the way is clear, the nearest free cell when an end is inside an obstacle, and the reachable node closest to the goal (partial) when it is walled off; string pulling over grid line of sight keeps only corner points. `Navigator2D` lives inside `NavigationSystem` (`nav2d()`), so every host that already runs navigation (player, editor Play, simulate, server) gets it with no new wiring; it does nothing in scenes without NavAgent2D. The grid rebuilds when a signature of static 2D geometry and the NavGrid2D settings changes (checked every 0.25 s). Agents re-plan every `repath_interval`, after rebuilds and on a new destination, and move by `move_character` (CharacterController2D, x/y for top-down controllers), `set_linear_velocity` (2D bodies) or their Transform. The script API reuses `entity:set_destination/stop/nav_state` (routed to the 2D navigator for NavAgent2D entities) and adds `nav.find_path_2d`; `nav.rebuild()` rebuilds the grid too.

**Consequences.** Tests cover straight paths, detours with clearance and near-shortest length, walled-off goals, tilemap boxes and loops with holes, one-way boxes, oversized grids, rebuilds on a new wall, Transform agents and top-down CharacterController2D agents, and the script API. Limits: a uniform grid (cost grows with area / cell_size^2; no navmesh, area costs or crowd avoidance between agents), planning on the main thread, a change check that walks every 2D collider, kinematic and dynamic 2D bodies ignored, no editor overlay, and no side-view platformer navigation (jump links, gravity).

### ADR-0439: Linux AppImage exports

**Status:** Accepted (2026-12-19).

**Context.** A Linux export was a folder with an executable and `game/`. Players had to unpack an archive, keep the folder together and start the binary from a terminal or file manager; there was no name or icon for the desktop, and sharing meant zipping a folder. AppImage is the distribution-neutral single-file format Linux players already know.

**Decision.** `victus export --bundle appimage` (`ExportOptions::bundle = "appimage"`) writes the export into `<Name>.AppDir/usr/bin` (player, `game/`, `export.json`, notices), adds an `AppRun` launcher script, a freedesktop entry (`Categories=Game;`), and a 256 px PNG icon from `window.icon` or the VICTUS icon (also as `.DirIcon`), then runs appimagetool to write `<Name>.AppImage` and removes the AppDir. appimagetool is found through `VICTUS_APPIMAGETOOL` or `PATH` before anything is exported, so a missing tool fails at once with a link to it; `APPIMAGE_EXTRACT_AND_RUN=1` is set so it also works without FUSE (containers, CI). The engine links nothing new. `auto` stays a plain folder on Linux because the tool is optional.

**Consequences.** The 3D horror template exports to a 72 MB AppImage that runs with `--frames 2` and writes a screenshot. A failed appimagetool run keeps the AppDir for inspection. The AppImage is not signed (no `--sign`), has no update information and does not install a menu entry; players on systems without FUSE 2 or 3 need `--appimage-extract-and-run` or `APPIMAGE_EXTRACT_AND_RUN=1`, as with any AppImage.

### ADR-0438: Game icon in exported Windows executables

**Status:** Accepted (2026-12-19).

**Context.** ADR-0433 gave exported games their `window.icon` at run time, but the `.exe` itself kept the VICTUS icon embedded in `victus_player.exe`, so Explorer, desktop shortcuts, Start menu entries and pinned taskbar buttons all showed the engine's logo instead of the game's.

**Decision.** `player::make_ico` turns any image into a Windows icon (16, 24, 32, 48 and 64 px as 32-bit DIBs with alpha, 256 px as PNG, non-square sources centred on transparency). On Windows, `export_game` writes it into the copied player with `set_windows_executable_icon`: it reads the executable's icon groups with `LoadLibraryEx` as a data file, deletes every group (in every language) and the icon images they use, and adds one language-neutral group under the first group's name, through `BeginUpdateResource`/`UpdateResource`/`EndUpdateResource`. It runs only when the project sets `window.icon`; a failure (an unreadable image, a player that is not a PE file) is a warning, not an export error.

**Consequences.** A Windows export shows the game's icon everywhere Windows shows a program. Exporting for Windows still needs a Windows host (the API edits the file in place), and the version resource still says VICTUS (product name and description). The resource editing runs only on Windows and is covered by a Windows test that rewrites a copy of the test executable and reads the group back; on Linux the `.ico` encoder is tested.

### ADR-0437: macOS application bundles for exported games

**Status:** Accepted (2026-12-19).

**Context.** A macOS export was a folder holding a bare Unix executable and `game/`: double-clicking it opened Terminal, the Dock showed a generic icon and name, and the folder could not be dragged into Applications like other games. The player also found its game through `argv[0]`, which is wrong when it is started through a symlink or from `PATH`.

**Decision.** `ExportOptions::bundle` (`victus export --bundle auto|app|none`) wraps the export in `<Name>.app`: the player goes to `Contents/MacOS/<Name>`, and the pack, `export.json`, notices and credits go to `Contents/Resources` (so `pack_open_options` still finds the manifest next to `game/`). `Contents/Info.plist` names the executable, a reverse-DNS identifier made from the game name (`io.victus.game.my-game`), the icon, the engine version, the games category, high-resolution support and the microphone usage text the opt-in microphone (ADR-0393) needs. The icon is an `.icns` written by the engine (PNG members at 16 to 512 px, resized from `window.icon` or the embedded VICTUS icon, non-square sources centred on transparency), so no Apple tools are needed. `auto` makes a bundle when a macOS host ships its player. The player resolves its default game folder from `fs::executable_dir()` through `player::default_game_folder`, which also tries `Contents/Resources/game` when it runs from `Contents/MacOS`. A previous bundle export counts as a previous export when re-exporting into the same folder.

**Consequences.** Mac players get a normal, draggable app with the game's name and icon. The bundle is not code-signed or notarized (that needs the developer's Apple ID), so Gatekeeper asks for right-click > Open on first launch; plugins still go to `Resources/game/plugins` and are not signed either. The layout, Info.plist and icon were checked on Linux (`--bundle app` with the Linux player, which runs from `Contents/MacOS` and finds its game; Pillow reads all six icon sizes); a launch from Finder has not been tried on a Mac in this change.

### ADR-0436: Video recording from `victus run`

**Status:** Accepted (2026-12-19).

**Context.** Cutscenes made with the Sequencer, trailers and bug reports all end in a video, but the engine could only write PNG frames (`--capture-dir`, ADR-0102) without sound, leaving users to assemble frames and re-record the audio by hand. The component matrix listed this as the Sequencer's main gap.

**Decision.** `victus run <project> --frames N --video clip.mp4 [--video-fps 30]` records the fixed-step run (`player::PlayerOptions::video`, `video_fps`). Frames are read back and piped as raw RGBA to an ffmpeg child process (`player::VideoEncoder`, through `process::ChildProcess`), so no codec is linked into the engine or shipped with games; ffmpeg is found through `VICTUS_FFMPEG` or `PATH`, and a missing ffmpeg is a clear error that points to `--capture-dir`. The frame rate must divide 60: every `60/fps`-th 1/60 s step is encoded, so recordings stay as deterministic as captures. The audio engine runs without a device during a recording and its mix is pulled for every step (sample-exact over the run), written to a temporary WAV and muxed in at the end with the video stream copied. The extension picks the format: `.mp4`/`.mov`/`.mkv` use 4:2:0 at CRF 18 (with odd sizes padded by a pixel), `.webm` uses CRF 32, `.gif` uses a single generated palette and no audio.

**Consequences.** The horror template's first 2 s record to an H.264/AAC MP4 with audible audio in about 19 s on lavapipe. Recording was a CLI feature at first (the Sequencer's Export Video button came with ADR-0462); the clip always starts at the scene's beginning (sequences with `play_on_start` play as in the game), input cannot be scripted beyond what the scene does on its own, and resolution follows `--width`/`--height`. A frame-size change during a recording (a window resize) stops the run with an error.

### ADR-0435: Export-time texture compression

**Status:** Accepted (2026-12-19).

**Context.** Textures import as RGBA8 unless their settings ask for `compression: auto`, and compressing at import made `victus new` for the 3D template take minutes, so the default stayed `none`. Shipped games therefore sampled RGBA8 (four to eight times the GPU memory and bandwidth of BC7/ASTC) and carried both RGBA8 and any compressed copies in their packs. Godot compresses 3D textures automatically ("Detect 3D") and Unity and Unreal compress by default per platform.

**Decision.** `victus export` (and the Studio's export, which uses the same options) compresses at export time. `TextureExportProfile::compress_codecs` is BC7 for `desktop` and ASTC 4x4 for `android` (`all` keeps the cache as is). A texture is compressed when the target has no usable variant, it is at least 64 px, and it is a 3D surface: a texture embedded in a model, or one referenced by a material whose filter is linear (nearest-filtered materials are pixel art; textures used by no material may be sprites or UI and stay exact). Desktop exports now also drop the RGBA8 copy of levels above 64 px when a BC variant remains, like Android exports with ASTC; the GLES fallback decodes those levels on the CPU at load (`rgba8_level`). Encoded results are kept in `.victus/export_cache`, keyed by the cooked bytes, the profile and the engine version. `--no-texture-compression` (`ExportOptions::compress_textures`) turns it off; `export.json` records `textures_compressed`.

**Consequences.** The 3D template's desktop pack goes from 97.6 MB to 75.8 MB and its 16 material textures use a quarter of the GPU memory; the first export took about 10 s more, re-exports reuse the cache. The editor and `victus run` still sample what the import produced, so GPU memory there is unchanged. BC7 is lossy: a material texture that must stay exact needs a nearest filter or export with `--no-texture-compression`. Import-time `compression` settings still win (their variants are kept). Software rasterisers (llvmpipe, SwiftShader, WARP) decode block formats on every sample, which made the compressed 3D template about 15x slower per frame on lavapipe; the player therefore uploads RGBA8 there (decoding BC/ASTC-only levels once at load through `assets::rgba8_level`), bringing it back to about 1 s per frame, and `VICTUS_COMPRESSED_TEXTURES=1` keeps the compressed upload for testing that path.

### ADR-0434: Luau definition file for external editors

**Status:** Accepted (2026-12-19).

**Context.** Scripts are edited outside the Studio (its source view is read-only), but editors knew nothing about the engine: no completion for `scene.find` or `entity:play_animation`, and a misspelt engine name only showed up as a runtime error. Roblox recommends luau-lsp for external editors, and luau-lsp loads custom environments through definition files (`luau-lsp.types.definitionFiles`); Godot and Unity ship editor integrations with their APIs.

**Decision.** `script::luau_definitions` turns the API description (`describe_api`, the same data as the frozen snapshots, ADR-0155) into a definition file: `declare extern type Entity with`/`Bridge` (the current Luau definition syntax; luau-lsp 1.71 rejects the older `declare class`) with their properties and methods, `declare <library>: { fn: (...any) -> any }` for each library and `declare function` for top-level functions. `victus script-api --luau-defs FILE` writes it; given a project folder it calls `project::write_script_editor_support`, which writes `victus.d.luau` plus `.vscode/settings.json` (loading it, Roblox types off) and `.vscode/extensions.json` (recommending luau-lsp) when those do not exist. New projects get all three.

**Consequences.** Completion and unknown-global checks work in VS Code and other luau-lsp editors with no setup beyond installing the extension. Functions are typed `(...any) -> any` because the snapshot records names only; argument and return types need signatures in the API description first. The file is not refreshed automatically when the engine is upgraded; `victus script-api --luau-defs <project>` does it.

### ADR-0433: Window icons and Windows GUI executables

**Status:** Accepted (2026-12-19).

**Context.** The Studio and every game opened with the operating system's generic window icon, and on Windows `victus_editor.exe` and exported games were console-subsystem programs: double-clicking one opened a black console window beside the game, with a blank executable icon in Explorer and the taskbar. Unity, Godot and Unreal ship GUI executables with the product (or game) icon and version information, and let projects choose the game's icon.

**Decision.** `platform::Window::set_icon` sets an RGBA icon through SDL. The VICTUS icon (192 px PNG, `engine/player/src/victus_icon_png.inc`, regenerated by `tools/brand/embed_icon.py`) is embedded in the player library; the Studio uses it and so do games without an icon. Projects choose theirs with `window.icon` in `victus.project` (a project-relative PNG/JPEG/TGA/BMP, scaled down to 256 px); `victus export` packs the file verbatim at `.victus/window_icon` (an `assets/` copy may be cooked to a GPU texture) and fails the export when it is missing. On Windows, `victus_editor` and `victus_player` (the executable exported games ship) are GUI-subsystem programs (`WIN32_EXECUTABLE`, keeping `int main` through `/ENTRY:mainCRTStartup` on MSVC) with `assets/brand/victus.ico` and version information as resources; `Platform::attach_parent_console` reattaches the terminal when they are started from one with unredirected output, so `--help`, errors and logs still print. The `victus` command-line tool stays a console program.

**Consequences.** Studio and games look like normal desktop applications. The Windows executable resource is always the VICTUS icon: an exported game's `.exe` file shows it in Explorer while its window and taskbar button use `window.icon` (rewriting the resource at export needs a resource editor and is left for later). Run from a terminal, the GUI executables print to it, but `cmd.exe` does not wait for them; scripts that need the exit code should use `start /wait` or PowerShell's `Start-Process -Wait`. The Studio has no Project Settings field for the icon yet; it is set in `victus.project`.

### ADR-0432: Fixed-step physics interpolation

**Status:** Accepted (2026-12-19).

**Context.** Physics and every FixedUpdate system run at a fixed 60 Hz while frames arrive at the display rate. On a 144 Hz or 165 Hz monitor, a frame runs zero or one fixed steps, so bodies move in uneven jumps (stutter) even at high frame rates. Unity (Rigidbody interpolation), Godot 4 (physics interpolation) and Unreal (async physics smoothing) all show bodies between their last two simulated poses; Victus drew the raw simulated pose.

**Decision.** `gameplay::Simulation::interpolate` (off by default). Before the last fixed step of a tick the simulation copies every Transform; after the steps, entities whose Transform that step changed are shown at `lerp`/`slerp(before, after, accumulator / fixed_dt)` before the Update phase runs, so follow cameras, rendering, audio and UI see the smooth pose. At the start of the next tick the simulated pose is put back, so FixedUpdate systems and physics never see the shown one. If something else changed the Transform in between (a script, the Inspector, a respawn) that change wins and the entity stops interpolating; a step longer than `interpolation_teleport_distance` (5 m) is not smoothed. The player turns it on for real-time windowed runs and keeps it off for `--frames`, `--record`, `--replay`, `--host` and `--connect`; the Studio turns it on for interactive Play (not while recording, replaying or hosting, and not in tests or `--frames` runs).

**Consequences.** Smooth motion at any display rate, at the cost of showing poses up to one fixed step (16.7 ms) behind the simulation, the same trade-off as the other engines. Update systems that read a body's Transform get the shown pose; anything needing the exact one should run in FixedUpdate. Only the entity's own Transform is interpolated: a child of a moving parent follows through its parent, but an entity moved through world-space writes is smoothed in local space. Captures, replays and network sessions are unchanged and stay deterministic.

### ADR-0431: `.mhm` characters are model assets

**Status:** Accepted (2026-12-19).

**Context:** The MIMIC generator (ADR-0423, ADR-0425) builds a full Humanoid character from a MakeHuman `.mhm` file, but only `victus human` on the command line could run it, and release archives did not ship the MakeHuman data it needs. A normal user who saved a character in MakeHuman or MPFB2 had no way to put it in a scene.

**Decision:** The asset database treats `.mhm` as a model: it cooks through `assets::import_mhm`, which reads the file with `human::parse_mhm` and builds it with `build_human_model` (eyes, ARKit face shapes, sockets; no clips). The data folder comes from `assets::find_makehuman_dir`: `VICTUS_MAKEHUMAN_DIR`, then `data/makehuman` beside the executable's `bin/`, then the source tree the build came from. `tools/release/release.py` copies `third_party/makehuman` (CC0, 38 MB) into archives as `data/makehuman`.

**Consequences:** Dropping an `.mhm` into a project's assets yields a rigged character that validates like a starter character; it animates with an Animator whose clip source is a starter character. Release archives grow by the data size. Editing the character still happens outside the Studio until a creator panel exists; the MakeHuman coupling noted in KNOWN_LIMITATIONS is unchanged.

### ADR-0430: Studio restores earlier scene saves

**Status:** Accepted (2026-12-19).

**Context:** Every scene save keeps two verified previous generations beside the file (`fs::write_safely`, ".<name>.vbak<g>"), and loading falls back to them when the current file is damaged. Nothing in Studio showed them, so a user who saved a bad change had no way back without knowing about hidden files. Comparable editors expose this (Unity and Godot rely on version control; GDevelop and Construct have local revision/backup restore in the UI). For people who do not use git, a visible restore is the safety net.

**Decision:** File > Previous Versions opens a window listing the open scene's generations (age, object count, damaged marker) with Restore. `Editor::scene_versions` reads them; `Editor::restore_scene_version` refuses while playing or with unsaved edits, parses and loads the chosen version into a probe scene first, then calls `fs::restore_generation` with the scene validator and reopens the scene. Because restoring is itself a safe write, the replaced save becomes version 1 and the restore can be undone from the same window.

**Consequences:** Scenes only; prefabs and `victus.project` keep their generations without UI. Only the default two generations exist, and a restore rotates them, so restoring version 2 drops the oldest copy (it becomes the current file). Covered by `editor_tests` ("File > Previous Versions").

### ADR-0429: Exports default to the texture profile of the player they ship

**Status:** Accepted (2026-12-19).

**Context:** `victus export` and Studio's File > Export Game defaulted to `--target all` (ADR-0149), which ships every cooked texture variant: BC for desktop GPUs and ASTC for phones. An export with the player is a desktop game for the host (Linux, Windows or macOS), so the ASTC variants are dead weight. On the 3D template that was a 73 MB `game.vpak` instead of 43 MB with `--target desktop` (measured 2026-11-22, PERFORMANCE_STRATEGY "Iteration times"). Studio users never saw the option, so every game they sent to a friend carried the waste. CI's Android job also exported with `all`, so its APK carried BC variants no phone uses.

**Decision:** `ExportOptions::target` and the CLI's `--target` default to `auto`. `player::resolve_export_target` turns `auto` (or empty) into `desktop` when the desktop player is shipped and into `all` for `--pack-only`, whose destination is unknown. Explicit `all`, `desktop` and `android` are unchanged. `export.json` records the resolved profile. CI's Android job passes `--target android`, as docs/ANDROID.md already tells users to.

**Consequences:** Desktop exports from Studio and the CLI drop ASTC variants and shrink (about 41 % on the 3D template by the 2026-11-22 measurement; not re-measured in this change). A desktop export copied to an ASTC-only device would decode textures on the CPU (ADR-0149 fallback) rather than fail. Pack-only exports keep every variant. `export_tests` covers the resolution rules.

### ADR-0428: MakeHuman's height, proportions and breast macros

**Status:** Accepted (2026-12-19).

**Context:** ADR-0423 left out four MakeHuman macro sliders: Height, BodyProportions, BreastSize and BreastFirmness. `.mhm` files that set them loaded but looked different from MakeHuman, and generated women had one fixed bust. MakeHuman ships CC0 targets for them, weighted by gender, age, muscle and weight like the universal targets.

**Decision:** `Phenotype` gains `height`, `proportions`, `breast_size` and `breast_firmness` (0..1, 0.5 average), read from and written to `.mhm` under MakeHuman's modifier names. `macro_targets` weights them with MakeHuman's min/average/max split (`max(0, 1 - 2v)`, `max(0, 2v - 1)`, the rest average) times the gender, age, muscle and weight weights, emitting only the files upstream has: `min/maxheight` for every age, `uncommon/idealproportions` from child age up, and `{min,average,max}cup-{min,average,max}firmness` (except average-average) for women from child age up. `vendor_makehuman.py` adds the 468 targets from the pinned commit.

**Consequences:** Saves from MakeHuman and MPFB2 now reproduce their height, proportions and bust, and the Studio creator can expose the full MakeHuman macro set. The repository grows by about 27 MB, mostly the height targets, which move every vertex. `rig_human` still normalises height when `RigOptions::height` is set; leave it at 0 to keep the Height slider's absolute size.

### ADR-0427: ARKit face shapes from MakeHuman's CC0 Faceunits 01 pack

**Status:** Accepted (2026-12-19).

**Context:** Expression (ADR-0364), Eyes and lip sync (ADR-0349) drive ARKit-named blend shapes, but the starter characters carry 26 shapes baked from MakeHuman's bone-based face pose units, and generated humans (ADR-0425) had none. Sculpting 52 shapes per body is not realistic; MakeHuman's community published all 52 ARKit shapes as hm08 targets ("Faceunits 01", CC0, also mirrored in NAVER Anny's data).

**Decision:** `tools/characters/vendor_makehuman.py` fetches the pack's zip pinned by SHA-256, checks that every entry is CC0 and stores the 52 targets gzip-compressed with the pack metadata under `third_party/makehuman/faceunits`. `human::read_face_units` reads them in ARKit order and `assets::build_human_model` adds them to the body as sparse morph targets, positions scaled like the body and normal deltas from re-computed smooth normals. Face clips taken from a starter character have their weight channels mapped onto the 52 shapes by ARKit name, side aware (`eyeBlink_L` drives `eyeBlinkLeft`, `browInnerUp_L` drives `browInnerUp`, `mouthUpperUp` drives both `mouthUpperUp` sides).

**Consequences:** Every generated human has the full ARKit set, so expressions, blinks, gaze lids and lip sync play without per-character work, and ARKit capture data (MediaPipe, Live Link Face) maps one to one. Deltas are applied to the shaped body without per-shape re-fitting, which is exact for the head because the rig's A-pose does not move it. The eyes and teeth helper geometry is not rendered, so `tongueOut` and the jaw shapes move only the skin. The starter characters keep their 26 baked shapes until they are rebuilt on the same data.

### ADR-0426: TextRender takes string-table keys and project fonts

**Status:** Accepted (2026-12-19).

**Context:** ADR-0424 left TextRender with built-in fonts only, no localisation and a hard 2048 px cut-off, so signs could not be translated, CJK text showed boxes and long lines lost their end.

**Decision:** `TextRenderComponent` gains `key`, `plural`, `count` and `font`. The rule a keyed `UiText` uses moves into `gameui::shown_text(text, key, plural, count, loc)`, and extraction calls it with the scene's bound localization, so TextRender follows `loc.set_locale` and hot-reloaded tables like UI text. `GpuAssetCache::world_text` takes the font path: the file is read once under the database's assets folder and put in front of the built-in faces (missing or broken fonts warn once and use the built-in faces); the cache key includes the font. Before drawing, the text is laid out once; if it would be wider or taller than 4096 px it is drawn at proportionally fewer pixels per line (at least 4), and `WorldText::pixels_per_line` tells extraction the scale. The Luau text functions accept TextRender, and `victus check` adds TextRender keys to the localization-key check.

**Consequences:** Translations and fonts are shared with game UI. Each translated string is its own cached texture, like any other distinct text. Very wide text gets blurrier rather than truncated. Placeholders other than `{count}` still need a script (`loc.text` and `set_text`).
### ADR-0425: Rigged MIMIC humans: MakeHuman's rig, weights and proxies, fitted in C++

**Status:** Accepted (2026-12-19).

**Context:** ADR-0423 shapes the hm08 body but leaves a static mesh. The starter characters get their skeleton, skin weights, eyes and sockets from the offline Python pipeline in `tools/characters` (fit.py, build_characters.py), which cannot run in the engine or a shipped game. MakeHuman already solves rig fitting: its CC0 `default.mhskel` places every joint at the mean of reference vertices and `default_weights.mhw` paints the weights, and its `.mhclo` proxy format fits eyes, clothes and hair to any shaped body.

**Decision:** `engine/human` reads `.mhskel`, `.mhw` and `.mhclo` and ports fit.py exactly (joint placement, the arm rest rotations, the bone map onto the 60-joint VICTUS Humanoid, twist weight redistribution, top-4 weights); tests compare against golden values from the Python pipeline. `assets::build_human_model` turns a `HumanSpec` into a `CookedModel` in the starter characters' layout: a Rig root, the skinned body, MakeHuman's CC0 high-poly eyes fitted by their proxy and bound rigidly to the eye joints, the eight sockets placed as build_characters.py places them, skin and eye materials, and optionally the clip library of a starter character retargeted by joint name (Hips translation scaled by hip height). `victus human [file.mhm] --out MODEL.gltf` exposes it on the command line.

**Consequences:** Any MakeHuman or MPFB2 save becomes a character that passes `validate_character` and plays the shared controller and clips with no offline step, and the same code path can later drive a Studio creator. Materials are untextured factors (skin tone from the ethnicity mix) and there are no LODs or face morphs yet; clothes, hair and eyebrow proxies can be fitted with the same `.mhclo` code but are not vendored or loaded from `.mhm` yet.

### ADR-0424: TextRender draws text through a cached texture on a plane card

**Status:** Accepted (2026-12-19).

**Context:** Unreal has TextRender and Unity has TextMeshPro 3D text for signs, labels and name tags. VICTUS could only show text in screen-space UI, so world text meant a hand-made texture per sign.

**Decision:** `gameplay::TextRenderComponent` (text, size in metres per line, colour, align, pivot, max width, bold, billboard none/upright/full, unlit, intensity, cast shadows, visible) is drawn by scene extraction as the built-in plane primitive with alpha blending and both sides visible. `text::rasterize_text` lays the text out with the engine's shaper and copies glyph coverage into one bitmap; `GpuAssetCache::world_text` turns it into a white texture with the coverage as alpha (64 px per line, at most 2048 px wide), cached by text, weight, alignment and wrap, and freed after 120 frames unused. The material colour tints it, so recolouring is free. Text that has no ink (empty or only spaces) draws nothing. Studio estimates the text box from the longest line for picking and framing.

**Consequences:** Only the built-in fonts are available and there is no string-table lookup (both added by ADR-0426). Each distinct text is its own texture, so fast-changing text (timers) makes a new texture per value, freed after 120 frames (two seconds at 60 fps) unused; a glyph-atlas mesh would be better for that. A line longer than 2048 px (roughly 55 characters at 64 px per line) is cut off (ADR-0426 scales it down instead). Seen from behind, `none` billboard text reads mirrored, like a window sign.
### ADR-0423: MakeHuman-compatible human generator on MakeHuman's own CC0 data

**Status:** Accepted (2026-12-19).

**Context:** MIMIC characters come from the MakeHuman base mesh (ADR-0179), but the only run-time body control is BodyShape (ADR-0352), which rescales joints; it cannot add muscle, fat, cheekbones or a different nose. MakeHuman, the mature open-source character creator, solves this with artist-made sparse vertex targets driven by macro sliders and detail modifiers, and its assets are CC0. Its program code is AGPL-3.0 and Python, so it cannot be linked. Re-inventing a body model would be weaker than MakeHuman's twenty years of targets.

**Decision:** A layer-2 `human` module re-implements MakeHuman's documented model in C++ and reads its formats: `.target` files, `modeling_modifiers.json`, `.mhm` character files (MakeHuman and MPFB2) and the hm08 OBJ. Macro weights follow MakeHuman's breakpoints (age 1/11/25/90 years, three muscle and weight levels, ethnicity normalised), detail modifiers add their decr/incr target by the slider's sign. The CC0 macro targets for every age and every detail target except genitals and macro-dependent BreastSize/Height/BodyProportions are vendored gzip-compressed by `tools/characters/vendor_makehuman.py` from the pinned upstream commit. gzip is decoded by libdeflate 1.27 (MIT) rather than a hand-written inflater.

**Consequences:** Any `.mhm` made in MakeHuman or MPFB2 reproduces the same shape in VICTUS, and the engine has MakeHuman's full sculpted range. The repository grows by about 9 MB of compressed targets. Output is a deformed static mesh: rigging, skin weights, proxies, clothes and the Studio creator are follow-up work. Ignored modifiers are kept in the spec so files round-trip.

### ADR-0422: Soft 2D shadows with contact hardening

**Status:** Accepted (2026-12-19).

**Context:** 2D shadows (ADR-0255) were a binary mask: every edge was one aliased pixel wide, whatever the size of the lamp or the distance from the caster. Lit 2D games (Godot's PCF filters, Unity URP's Light 2D shadow softness) soften these edges, and a real light source of any size gives a penumbra that is sharp where the shadow touches its caster and wider further away.

**Decision:** `Light2D::shadow_softness` (and the `Light2D` component's `shadow_softness`) is the radius of the light's emitting disc in world units; 0 keeps the hard mask exactly as before. The shadow mask becomes RGBA8: red is still the mask and green the distance from the light to the caster edge each volume was extruded from, over the light's radius (each extruded vertex keeps its edge vertex's distance, so it is constant along every shadow ray). When softness is above 0, `light2d.frag` runs a PCSS-style filter: a 16-tap blocker search over a disc of three source radii finds the average occluder distance, the penumbra is source size x (receiver - occluder) / occluder by similar triangles, and a 24-tap golden-angle disc of that width over the bilinearly sampled mask gives the shadow amount. The filter radius is capped at 48 target pixels. Taps are fixed (no noise), so frames are deterministic without TAA.

**Consequences:** Shadows get soft, distance-dependent edges in one parameter, with no extra pass. A soft shadowed light costs about 40 mask fetches per covered pixel instead of one. Overlapping volumes keep the last-drawn caster's distance, so the penumbra of a thick caster is measured from its front or back edge, not always the nearest. Lit caster interiors (non-self-shadowing casters) take part in the filter, so their rim darkens slightly where the penumbra crosses it. Very large sources hit the 48-pixel cap and stop widening. The mask is 8-bit, so occluder distance has 256 steps over the light's radius.

### ADR-0421: LineRenderer reuses the particle ribbon pass and adds a Vec3List field kind
**Status:** Accepted (2026-12-19).
**Context:** Unity's LineRenderer and Unreal's spline/beam meshes cover lasers, ropes, cables and aiming guides. VICTUS already draws camera-facing ribbons for particle trails (`SceneRenderer::submit_ribbons`, ADR-0110) but had no component for authored lines, and reflection had no list of 3D points.
**Decision:** `gameplay::LineRendererComponent` holds `points` (a new reflected `Vec3List` kind, `[[x, y, z], ...]`, at most `kMaxListLength` entries, edited row by row in the Inspector), `world_space`, `loop`, start/end width and colour, `intensity`, `texture`, `additive` and `softness`. `gameplay::line_points()` turns it into world-space ribbon points with width, colour and `v` interpolated by distance along the line (by index when it has no length), skipping non-finite points. Scene extraction submits one ribbon strip per line through the particle pass, so lines are depth sorted with particles, fade softly into geometry and need no new shaders. `ExtractStats::line_renderers` counts them.
**Consequences:** Lines are unlit and do not cast shadows. The texture runs once along the line; tiling by length, corner and end-cap rounding and per-point width curves are not supported yet. Very long lines are culled as one bounding box.

### ADR-0420: Viewport camera bookmarks are per scene and local to the project checkout
**Status:** Accepted (2026-12-19).
**Context:** Large scenes need quick jumps between views. Unreal stores viewport bookmarks with Ctrl+number and recalls them with the number; in VICTUS the bare number keys already pick terrain brush modes.
**Decision:** Ctrl+Shift+1..9 stores the whole editor camera (3D orbit target, distance, yaw and pitch; 2D position, zoom, rotation and view height) and Ctrl+1..9 recalls it. Edit > Camera Bookmarks and the command palette expose the same slots. Bookmarks are keyed by scene path (unsaved scenes share one key) in `.victus/camera_bookmarks.json`, read on demand, so they survive restarts without touching scene files or version control.
**Consequences:** Bookmarks are not shared with teammates and do not follow a scene that is renamed; a missing or unreadable file means no bookmarks.

### ADR-0419: Drop to Floor settles the selection on bounds and terrain below it
**Status:** Accepted (2026-12-19).
**Context:** Placing props on floors, tables and terrain needed manual Y edits. Unreal's End key and Unity's surface snapping put objects on what is underneath.
**Decision:** `Editor::drop_to_floor()` moves each selected root (a selected entity without a selected ancestor) by a world-space Y offset so that the bottom of its subtree's world bounds meets the highest surface below the bounds centre. Surfaces are the picking bounds of every other entity with a mesh, sprite or tilemap (oriented, via the same slab test as picking), skipping boxes the ray starts inside, plus `terrain::raycast`. The move keeps rotation and scale and is recorded as one undo step. It is bound to End, Edit > Drop to Floor and the command palette, and is unavailable in 2D scenes and Play mode.
**Consequences:** Placement is against bounds, not triangles, so an object dropped onto an irregular mesh rests on its bounding box; physics colliders without a mesh are not surfaces. Objects with nothing below them stay where they are and the Studio says so.

### ADR-0418: Post-process volumes blend over the scene Environment

**Status:** Accepted (2026-12-19).

**Context:** The scene's look came from one `Environment` component, so a cave, an interior or a flashback could only change exposure or grading through a script that edited the Environment every frame. Unity (Volume) and Unreal (PostProcessVolume) both let designers place boxes that change post-processing as the camera enters them.

**Decision:** `PostProcessVolume` is a box in the entity's space, or `global`, with `weight`, `priority`, `blend_distance` and grouped overrides: exposure, colour grading, vignette, bloom, lens effects, distance fog and ambient occlusion. Each group has one tick box rather than one per value, which keeps the inspector short and matches how the values are tuned together. `gameplay::blend_post_volumes` starts from the Environment, takes the volumes whose factor at the camera is above zero (weight times a linear fade over the distance to the oriented box, measured in metres) and lerps each ticked group, lowest priority first. Volumes with the same priority apply in scene order. The renderer calls it where it reads the Environment, so the editor viewport, play mode and exported games agree, and the code is testable without a GPU.

**Consequences:** Areas get their own look without scripts, and transitions are smooth. Only values that are cheap to change per frame are covered. Sky, sun, shadows, volumetric fog and clouds stay scene-wide, and fog mode and tonemapper do not blend. Volumes are boxes. A scene without an Environment ignores them.

### ADR-0417: NavLink: authored off-mesh connections

**Status:** Accepted (2026-12-19).

**Context:** Agents could only walk where Recast found continuous walkable ground. A gap between two roofs, a ledge to drop from or a ladder split the navmesh, so `set_destination` gave a partial path. Unity (NavMesh Link) and Unreal (Nav Link Proxy) let designers place such connections by hand, and VICTUS listed the lack of them as a limitation.

**Decision:** A `NavLink` component holds a `start` and an `end` point in the entity's space, a `radius`, `bidirectional` and `enabled`. Enabled links are gathered with the colliders, take part in the change signature (so moving or editing one rebuilds) and in the per-tile hashes of the tiles around both ends, and are passed to Detour as off-mesh connections for every tile; Detour keeps each link in the tile where it starts and joins its end across tiles. DetourCrowd already walks agents along a connection. Agents placed on the surface follow it directly. Agents with a CharacterController are placed along the link each frame, which the physics layer treats as a teleport, and get their walking velocity back when they land. Their external-move sync is skipped while crossing. `AgentState::on_link` and `nav_state().on_link` expose the crossing, and the navmesh debug lines draw each link as an arc.

**Consequences:** Levels with gaps, drops and ladders become reachable without fake geometry. Crossing is Detour's straight-line move at twice walking speed, with no jump arc, no hook to play a climb or jump animation and no per-link cost. Those are left for later.

### ADR-0416: `victus strings` fills the default string table from dialogue ids

**Status:** Accepted (2026-12-19).

**Context:** With ADR-0415 a screenplay's lines are translated by `#id`, but the default locale's table must also list those ids: otherwise `victus check` warns about each one, and the per-locale check cannot tell translators which keys they still lack, because it compares against the default table. Copying every line into `en.vstrings` by hand is slow and drifts as the writer edits lines.

**Decision:** `victus strings <project>` parses every `.vdlg` under `assets`, and reports the ids, plus `speaker.<Name>` for their speakers unless `--no-speakers`, that `localization/<default_locale>.vstrings` does not have. `--write` adds them as nested objects with the screenplay text as the value, creating the file when needed. Entries that exist, in nested or dotted form, are never changed, so edited source text stays the writer's choice; a key whose prefix is already a string is reported as a conflict (exit 1). Without `--write` it exits 3 when keys are missing, like `victus migrate`. The merge is `gameplay::add_dialogue_strings`, so the Studio can use it later.

**Consequences:** One command turns a screenplay into a complete source table, and the existing locale check then lists what each language lacks. Because the default locale shows the screenplay itself (ADR-0415), an edited line is right in that language at once; its old default-table text only misleads translators until `victus strings` gains a way to refresh it. Detecting stale translations is left for later, as is a spreadsheet or PO export.

### ADR-0415: Dialogue lines are localized through `#id` string ids

**Status:** Accepted (2026-12-19).

**Context:** Scenes and scripts could be translated through string tables (ADR-0301), but dialogue screenplays (ADR-0350) could not: a game with conversations could only ship in one language. Translating whole `.vdlg` files per language would duplicate the branching logic, so every fix to a condition or jump would have to be repeated in each copy.

**Decision:** A line or a choice opts in with an `#id=key` tag. The screenplay stays the single source of logic and of the source-language text; `DialogueRunner::set_translator` looks the id up, and a missing or empty translation falls back to the written text. Interpolation runs on the translated text, so placeholders can move. Choices accept trailing `#name` tags before or after `-> target`, and only those, so text such as `Room #2` is unchanged. Speaker names are looked up as `speaker.<Name>` and exposed as `DialogueLine::speaker_label`, while `speaker` stays the entity name used for lip sync and gaze. The Conversation behaviour wires the translator to the scene's active localization: line and choice ids are looked up only in the current locale's own table and not at all in the default locale, whose text is the screenplay itself; speaker keys use the normal lookup with the default-table fallback, since a display name is not in the screenplay. `victus check` reports ids missing from the default locale through the existing key check; reusing an id for different text is a compile warning and an empty `#id=` is an error. `dialogue_strings()` lists all ids for tooling.

**Consequences:** Conversations follow `loc.set_locale` like the rest of the UI with no change to existing screenplays, which simply have no ids. Ids are written by hand; generating them and exporting a translator sheet are left for later.

### ADR-0414: Export defaults to a folder next to the project; demo timelines can export

**Status:** Accepted (2026-12-18).

**Context:** The Export dialog suggested `<project>/build/<GameName>`, but the exporter refuses any folder inside the project, because the next export would pack the previous one. A beginner who opened File > Export Game and pressed Export without changing anything got "export folder must be outside the project folder". No test pressed Export with the suggested folder, so this went unnoticed. Separately, demo timelines (ADR-0396) could not show exporting, so the Ship your game tutorial had no video.

**Decision:** The suggested folder is now `<project> Export` next to the project folder, for example `VICTUS Projects/My Game Export`. When the folder field points inside the project, the dialog says so in red, offers "Use the suggested folder" and disables Export. Demo timelines gain `export open` (the toolbar's Export Game button), `export run` (the dialog's Export button, waiting for the project check) and `export close`, each with a pointer target. The Studio exposes `request_export_run` and `request_export_close` for this.

**Consequences:** Export works on the first press with the defaults, which a test now covers end to end. Exports no longer sit inside the project, so they stay out of version control without a .gitignore entry. The exporter's rule is unchanged.

### ADR-0413: New Project points first-timers to the guided lessons

**Status:** Accepted (2026-12-18).

**Context:** The start screen opens on New Project, and its first card is the coded 3D Scene template. A first-time user looking at the start screen had no reason to open Learn, so they never found the lessons from ADR-0401.

**Decision:** Under the New Project subtitle, one line reads "First time making a game?" followed by a link, "Try a guided lesson: it builds a game with you, step by step", which opens the Learn page.

**Consequences:** One extra line on New Project, and the lessons are two clicks from launch. Experienced users can ignore it; the template grid does not move down noticeably.

### ADR-0412: Eye shading: cornea refraction, a recessed iris and the limbal ring

**Status:** Accepted (2026-12-18).

**Context:** Eyes (ADR-0362) moved well, but the eyeball was drawn like any glossy ball: the iris was a picture on its surface, so it did not shift with the viewing angle, the highlight and the diffuse light shared one convex normal, and the limbal ring stayed the same at every angle. KNOWN_LIMITATIONS listed "no eye shading model (cornea, refraction, wet line)". Unreal's eye shading model, Unity HDRP's Eye shader and the Activision/Jimenez eye work refract the view ray through the cornea onto a recessed iris, light the iris with a concave normal and keep the specular on the cornea.

**Decision:**
- `runtime::find_eyes` finds eyeballs on any skinned model mesh: for each joint whose name names an eye (`Eye.L`, `LeftEye`, `eye_r`, `mixamorig:RightEye`, ...; not lids, lashes, brows or look targets), the vertices weighted mostly to it must lie on a sphere 5-40 mm across (90 % within 0.8-1.25 of the median radius) around the joint's bind position, or around their bounds' centre when the pivot is elsewhere. Lids and faces skinned to eye joints fail the sphere test. The gaze axis is the model's +Z (the glTF and VICTUS humanoid front). The farthest vertex is no guide, because MakeHuman-style proxies carry tissue behind the ball.
- Those meshes draw with a built-in surface shader (`runtime::eye_surface_code`, compiled once like the terrain shader). Their material, textures and clear coat stay as imported. Per pixel, on the eyeball only (parts sharing the material, such as teeth, are left alone):
  - It refracts the view ray at the cornea (IOR 1.376) onto an iris plane recessed 12 % of the radius behind the limbus.
  - It converts the object-space offset to a texture offset through the screen-derivative frame and samples the iris there with `textureGrad`.
  - It bends the iris normal into a shallow bowl, so the base layer is lit concave while the clear coat keeps the vertex (cornea) normal.
  - It makes the iris base rough, because the gloss is the cornea's.
  - It darkens the limbal ring more at grazing angles.
  - It shades the sclera's corners slightly.
- Parameters: rows 0 and 1 hold the eye centres and radii in object metres, row 2 the gaze axis and cos(iris half-angle 30°), row 3 the depth, IOR, ring strength and an on flag. They are scaled per draw by the entity's world scale (`eye_shader_params`), for mesh renderers and crowds. A material asset on the renderer replaces the eye shading.

**Consequences:** Nova's and any VICTUS-humanoid character's eyes gain depth and a cornea highlight with no authoring. The frame cost is one extra texture fetch and a few dozen ALU ops on eye pixels only. The tear line (wet meniscus on the lid edge), caustics through the cornea and eye-specific ambient occlusion are not modelled. The iris size is the 30° default, not read from the texture. Tests: `victus_gpu_tests -tc="*eye shading*"` (name rules, synthetic eyes with and without a cornea bulge, lids rejected, Nova's eyes found only on her Eye primitive, and the shader changing her image only on the eyes, front and side).

### ADR-0411: Terrain holes cut the surface, collision, queries, foliage and navmesh

**Status:** Accepted (2026-12-18).

**Context:** Terrain (ADR-0063) was a closed heightfield, so a cave mouth, tunnel entrance, mine shaft or well could not be made: the ground covered every opening and its collider stopped the player. KNOWN_LIMITATIONS listed "no terrain holes". Unreal (Landscape visibility layer), Unity (`TerrainData.SetHoles`, the Paint Holes tool) and Godot plugins (Terrain3D) all cut holes with a brush. Jolt's height field already supports holes: a sample of `cNoCollisionValue` removes every triangle touching it. Separately, navmeshes ignored in-place height edits (only a collider rebuild changed their hash), so run-time digging never re-cooked them.

**Decision:**
- `Heightfield::holes`: one byte per sample, nonzero = hole, empty = no holes. A surface triangle is gone when any of its three samples is a hole, with the x = z diagonal split the mesh, `local_height` and Jolt all use, so what you see, what you stand on and what rays meet match exactly. `hole_at`, `local_hole` answer it.
- Mesh: chunks drop those triangles and the skirt quads under hole samples. A chunk with a hole keeps only full detail (no coarser LODs), because coarse cells would either cut too much or crack against the cut ones.
- Collision: hole samples become `physics::kHeightfieldHole` (= Jolt's no-collision value) in the collider, both on rebuild and in the in-place dirty-rectangle update, which skips the range check for them and wakes bodies over the whole height range so things standing there fall.
- Queries: `raycast_local` falls through holes (only a crossing from above counts after a hole), `height_at` / `sample_at` / `terrain.height` return nothing over a hole, foliage does not scatter there.
- Navmesh: height-field triangles touching a hole (a strided coarse cell when any sample inside is a hole) are left out. The navmesh change hash now includes `height_revision`, so any in-place edit (sculpting, holes, run-time `terrain.brush`) re-cooks the tiles it touches.
- `BrushMode::Hole` / `Fill` cut or close samples where the brush weight is at least one half (binary, strength only gates it). Studio Terrain Tools gain Hole (8) and Fill (9), Shift swaps them, strokes are one "Cut terrain holes" undo step; regions carry the mask. `terrain.brush` takes `mode = "hole"` / `"fill"` (no new Luau name).
- `.vterrain` version 3 uses the header flags (1 = foliage mask, 2 = holes) and appends the hole bytes after the foliage section; files are still written with the lowest version that holds their data (1 without masks, 2 with only foliage).

**Consequences:** Cave and tunnel entrances are a brush stroke, saved with the terrain and undoable. The terrain stays a single surface: the cave itself is a mesh under the hole, and hole edges are as coarse as the sample spacing. Chunks with holes cost full-detail triangles at any distance. Tests: `victus_terrain_tests -tc="*holes*"`, `victus_navigation_tests -tc="*holes*"`, `victus_script_tests -tc="*terrain.brush*"`.

### ADR-0410: Body shape shapes the face through the head, jaw and eye joints

**Status:** Accepted (2026-12-18).

**Context:** BodyShape (ADR-0352) reshaped the body but scaled the head only as a whole, so every character made from one model had the same face; KNOWN_LIMITATIONS listed "no face shaping". MakeHuman, MetaHuman Creator and game character creators (Skyrim, Black Desert) all expose at least face width, face length, jaw, chin and eye size. The starter characters' bare heads weight the face to Head and the lower face and chin to Jaw, and carry Eye.L/R joints, so the joints already split the face into regions that can be scaled.

**Decision:**
- New `BodyShapeComponent` fields, all 1 = as authored: `face_width`, `face_length`, `jaw`, `chin` (clamped to 0.75..1.25) and `eyes` (0.85..1.15).
- `BodyRig::Joint` gains `face` (`FacePart::Head`, `Jaw`, `Eye`, found by the VICTUS humanoid names) and the model's side, up and forward axes in the joint's bind frame, from the accumulated rest rotation.
- Head skin scales by face width along side and face length along up; Jaw skin by jaw width along side and chin along forward-down (0.8 forward, 0.6 down); Eye skin uniformly. The skin scales multiply the existing head-group scale and, like girth, are not inherited.
- Child offsets under a face joint get the same scale, so eyes, jaw, teeth and head sockets stay in place on a wider or longer face, while their own size does not change (a hat in `Socket.Head` moves up with a longer head, not bigger).
- Presets set only the body and keep the face; `body_is_neutral` includes the face fields. `entity:set_body` / `entity:body` take and report the new fields (no new Luau name).

**Consequences:** Every starter character can get a distinct face from the inspector or a script at no extra cost. It is joint-based, not sculpted targets: no nose, cheekbone, brow or lip shapes, and a rig whose face is skinned only to Head gets width and length but no jaw or chin. Tests: `victus_asset_tests -tc="*face width*"`, `victus_script_tests -tc="*body shape API*"`.

### ADR-0409: Plant and Clear brushes paint a saved foliage density mask

**Status:** Accepted (2026-12-18).

**Context:** Foliage (ADR-0063) grew wherever its splat layer was painted, so the only way to clear a path or a camp site was to repaint the ground texture, and species on `layer = -1` (everywhere) could not be removed at all. KNOWN_LIMITATIONS listed "no foliage paint/erase brush". Unreal (Foliage mode paint/erase), Unity (Paint Details) and Godot plugins (Spatial Gardener) all paint vegetation directly.

**Decision:**
- `Heightfield::foliage`: one byte of foliage density per sample, empty meaning 255 everywhere, so existing fields cost nothing. `foliage_density(u, v)` samples it bilinearly. One mask per terrain thins every species on it; `Foliage.use_density = false` lets a species ignore it (for example rocks that stay in a clearing).
- Scatter keeps a candidate when its fixed random `keep` is below `layer weight * density` (or `density` for layer -1). The candidate set and its randoms do not change, so planting density back restores exactly the plants that were cleared.
- `BrushMode::Plant` and `Clear` move the density toward 255 or 0 like Paint moves splat weights (at least one step per dab). Clear makes the mask on first use; Plant on a field without one changes nothing. Regions for undo carry the mask; a region copied before the first stroke pastes back as full density.
- `.vterrain` version 2 appends the mask before the checksum; fields without a mask are still written as version 1, so older builds open them. Studio Terrain Tools gain Plant (6) and Clear (7) with Shift swapping them; strokes are one "Paint foliage" undo step. `terrain.brush` takes `mode = "plant"` and `"clear"`, on the run-time copy (ADR-0406).

**Consequences:** Paths, clearings and hand-placed groves are a brush stroke and survive saving. The mask is per terrain, not per species, and at heightfield resolution (about 0.5 m on a 64 m, 129-sample terrain); painting one species over another still uses splat layers. Tests: `victus_terrain_tests -tc="*Plant and Clear*"`, the editor terrain test, `victus_script_tests -tc="*terrain.brush*"`.

### ADR-0408: Eyes avert their gaze in conversation, modulated by speech and emotion

**Status:** Accepted (2026-12-18).

**Context:** Eyes (ADR-0362) locked onto a `target` or attended entity and held it for as long as it was there, so every talking character stared without a break; KNOWN_LIMITATIONS listed "no gaze avoidance or emotion-driven gaze". People hold mutual gaze about 70-75 % of the time when listening and about 40 % when speaking, look away in glances of about a second, more when thinking or ashamed and less when angry (Argyle and Cook, Gaze and Mutual Gaze; Doherty-Sneddon on gaze aversion during thought). Character systems in games (Unreal MetaHuman gaze tools, Ready At Dawn and Naughty Dog GDC talks) add exactly this to keep conversations alive.

**Decision:**
- `EyesComponent::gaze_aversion` (0.25) and `speaking_aversion` (0.55): share of time away from the focus while listening, and while the character's LipSync is playing. 0 stares as before.
- While a focus exists the eyes alternate holds and look-aways with lognormal durations: look-aways average 1.1 s, holds are as long as the share needs (clamped 0.4-20 s); a new focus is always looked at first. A look-away offsets the fixation by 9-22 degrees to one side and 4-13 degrees down, or 6-13 degrees up when the emotion raises the eyes (thinking). Each switch starts a saccade, so gaze blinks and head follow work as for any gaze shift.
- Expression profiles carry an aversion multiplier in `EyeBias::aversion` (shy 2.4, thinking 2.0, sad 1.7, afraid 1.5, worried 1.4, tired 1.3, confused 1.2; listening and contempt 0.6, determined 0.4, angry 0.3), blended with the emotion mix and intensity like the other gaze biases.
- `EyesStatus::averted`/`aversions` and `entity:gaze().averted` report it (no new Luau name).

**Consequences:** Conversations and NPCs that attend to the player look alive instead of locked on. Existing scenes change: anything with Eyes and a focus now looks away part of the time (set `gaze_aversion` and `speaking_aversion` to 0 for the old stare). Aversion is stochastic, not timed to phrase boundaries or turn-taking in the dialogue. Tests: `victus_animation_tests -tc="*social gaze*"`, `-tc="*avert their gaze*"`.

### ADR-0407: Foliage dissolves at its draw distance

**Status:** Accepted (2026-12-18).

**Context:** Foliage instance groups (ADR-0164) were cut per cluster at `draw_distance`: walking forward, whole clusters of 32 plants popped into view at once, the most visible artefact of the terrain foliage. Unreal (cull distance with dithered fade), Unity (LOD cross-fade on SpeedTree) and Godot (visibility range fade) all dissolve vegetation at its range.

**Decision:**
- `SceneRenderer::InstanceGroupDraw::fade_distance`: a cluster whose nearest point lies within this band before `max_distance` keeps a share of its pixels that falls linearly to zero at `max_distance`, quantised to 16 steps so neighbouring clusters at one step still merge into one draw. 0 keeps the old hard cut, pixel for pixel.
- The share rides on the LOD cross-fade dither (`Draw::lod_fade`), like peripheral visibility (ADR-0284): no new shader permutation, the depth pre-pass and batching already handle it, and TAA turns the screen-door into a soft fade. When both apply, the smaller share wins; a fading cluster draws no LOD complement. Shadows are unchanged (they end at the tier's shadow fraction, before the band).
- `Foliage.fade_distance` (default 20 m, scaled with the tier's foliage range) drives it; `SceneStats::distance_faded` counts dissolving clusters.

**Consequences:** The foliage edge dissolves instead of popping. The fade is still per cluster (a cluster's plants fade together, chosen by its nearest point) rather than per instance; without TAA (Low, Medium) the dither pattern is visible in the band. Tests: `victus_gpu_tests -tc="*dissolve over the fade distance*"`.

### ADR-0406: Scripts sculpt and paint terrain on a private run-time copy

**Status:** Accepted (2026-12-18).

**Context:** Terrain was read-only to games: scripts could query height, normal and layer weights (`terrain.height`, `terrain.sample`, `terrain.raycast`) but not change them, so craters, digging, building pads or paths worn into grass needed C++. Unity (`TerrainData.SetHeights`), Unreal (Landscape edit layers at run time through plugins) and Godot (Terrain3D `set_height`) all allow it. The heightfield is shared between every scene showing the asset, and the Studio runs edit and Play scenes on one TerrainSystem, so writing to it from Play would have dirtied the saved level.

**Decision:**
- `TerrainRuntime::local`: the first run-time edit of a terrain copies its heightfield, and every later update of that entity uses the copy instead of the shared data. The asset, the edit scene and any other scene showing the same terrain never change. The copy is dropped when the component points at different data.
- The copy is identical when made, so it inherits the built chunk meshes, the collider and the foliage scatters: only the chunks a dab touches are re-meshed, re-scattered and passed to Jolt as a dirty rectangle, exactly like a Studio brush stroke.
- `terrain::deform(scene, entity, brush, world_x, world_z, amount, world_target)` runs the Studio's brush maths (`apply_brush`) at a world point; a Flatten target is a world height in metres. `reset_edits` and `has_edits` complete it.
- Luau: `terrain.brush(x, z, { mode, radius = 4, strength = 1, falloff = 0.5, amount = 1, depth, height, layer, entity }) -> changed samples` (modes `raise`, `lower`, `smooth`, `flatten`, `paint`; `depth` is metres at the centre for raise/lower, `height` the world level for flatten; without `entity` the first terrain under the point) and `terrain.reset(entity?) -> boolean`. Script API 1.2 is extended in place (no release yet).

**Consequences:** Games can deform and repaint terrain with one call; edits are not saved (a game that wants them back stores its own list of dabs in its save slot and replays them). The first edit costs one copy of the heightfield (about 8 bytes per sample: 134 MB at the largest 4097 resolution). Navmesh tiles are not re-cooked from run-time edits yet. Tests: `victus_terrain_tests -tc="*run-time edits*"`, `victus_script_tests -tc="*terrain.brush*"`.

### ADR-0405: sample.json gives start-screen samples a beginner summary, tags and order

**Status:** Accepted (2026-12-18).

**Context:** The start screen's Samples page showed the first paragraph of each sample's README, which is written for contributors. A first-time user read "perceptual rendering checks (ADR-0104)", "chase you over the navmesh" and "loops its `Idle_Hover` clip". The list was sorted by name, so a renderer test set sat among the games with nothing saying it was not one.

**Decision:** A sample folder can hold an optional `sample.json` with `summary` (plain language, shown instead of the README paragraph), `tags` (shown in the card footer, for example "2D - Platformer"), `audience` ("developers" sorts the sample last and labels it "For engine developers") and `order` (lower first). Without the file the README paragraph is used, as before. All shipped samples have one; Reference Scenes is marked for developers.

**Consequences:** The Samples page reads like a games list, beginners first. READMEs stay technical for contributors. Samples outside the repo work unchanged.

### ADR-0404: Graphics settings from scripts (`graphics`, `game.quit`)

**Status:** Accepted (2026-12-18).

**Context:** The quality tier and render scale were fixed at launch (`--quality`, `rendering.quality` in the project), so a game could not offer the options screen every shipped PC and phone game has: a player on a weak GPU had no way to lower the tier, and a main menu had no Quit. Unity (`QualitySettings.SetQualityLevel`), Unreal (`UGameUserSettings::SetOverallScalabilityLevel`, `ApplySettings`) and Godot (`RenderingServer`/`Viewport.scaling_3d_scale`) all change these at run time from game code.

**Decision:** A `GraphicsSettings` scene resource (gameplay) carries requests from scripts to the host. Luau: `graphics.quality()`, `graphics.set_quality(name)` (`low`, `medium`, `high`, `ultra`, `auto`; returns false for anything else), `graphics.render_scale()`, `graphics.set_render_scale(s)` (clamped 0.25..2), `graphics.fps()` (measured by the host, smoothed over about a second), `graphics.set_draw_world(on)` / `graphics.draw_world()` (off: the 3D world is not extracted or rendered at all and the frame is black under the UI, for a title or loading screen that covers everything; turning it back on resets TAA history and auto exposure so the first frame back is clean) and `game.quit()`. The player applies requests between frames: a new tier rebuilds `RenderSettings` from the tier preset with the same project and command-line overrides, keeps the current render scale, and resets dynamic resolution to the new maximum; `auto` returns to the tier the device classification chose at launch. `game.quit()` ends the run after the frame. Escape quits a windowed run only when no input action is bound to it: a game that binds Escape (a pause or back input) handles it and offers its own Quit, so pressing Escape on a pause screen with the cursor free no longer closes the window. It still releases a captured cursor first. Headless runs keep the requests pending and report them back, so a game's settings logic runs under `victus simulate`. Persisting the choice is the game's job (its save slot), as with every other option.

**Consequences:** What stays fixed for the run: the packed HDR format and half precision (chosen from the launch tier, ADR-0050/0126) and the Low environment bake size; the log says so when the tier changes. Script API 1.2 gains `graphics.*` and `game.quit` (extended in place, no release yet). Tests: script test "graphics settings and game.quit (ADR-0404)".

### ADR-0403: Camera white balance in the tonemap pass

**Status:** Accepted (2026-12-18).

**Context:** The renderer always showed linear Rec.709 radiance as if the viewer were adapted to D65. A room lit by 2700 K bulbs therefore came out as one uniform orange, while a camera or an eye in that room balances most of the cast away, so warm light reads warm and moonlight reads blue only relative to each other. Unreal (post-process White Temp/White Tint), Unity HDRP/URP (White Balance override) and Godot 4 (no white balance) were compared; Unreal and Unity expose temperature and tint and apply a chromatic adaptation before tonemapping.

**Decision:**
- `Environment` (gameplay and render) gains `white_balance` (kelvin shown as white, 1667-25000, default 6500) and `white_balance_tint` (-1..1, positive removes green, 1 = Duv 0.02).
- `render/white_balance.hpp` builds a 3x3 Bradford chromatic adaptation in linear Rec.709 on the CPU from the source white to D65. The source white is the Planckian point (Kim et al. 2002 cubic fit) below 3000 K, so a bulb at the balance temperature is exactly neutral, and blends with a smoothstep to the daylight-locus offset that makes 6500 K exactly D65 (identity). The tint moves the white along the locus normal in CIE 1960 uv.
- The tonemap pass uses its own uniform block (`TonemapUniforms`: the post block plus three matrix rows; `wb0.w` enables it) and applies the matrix after exposure and before the curve, then clamps negatives. Other post passes keep `PostUniforms`.
- It is skipped for 6500 K and no tint, for linear (probe capture) output and in capture mode, so captured radiance stays scene-referred and old scenes render bit-identically.

**Consequences:**
- One 3x3 multiply per pixel on every tier, including GLES 3.0; no new textures or passes.
- Applied after bloom composition, so bloom is balanced with the image. Lightmap and probe bakes are unaffected (they store radiance).
- No per-light or per-area balance, and no automatic white balance: the balance is a creative grade on the Environment, like exposure compensation.
### ADR-0402: Viewport tool bar above the image

**Status:** Accepted (2026-12-18).

**Context:** The gizmo strip (move, rotate, scale, space, snap, options) and the render summary floated over the top corners of the viewport image. In Edit mode they covered the game's own HUD where most templates put it: the 2D template's "Coins 0 / 3" sat under the gizmo strip, and the summary pill clipped its Controls panel. ADR-0397 fixed this only for Play mode. Godot puts its 2D and 3D editor tools in a bar above the viewport for the same reason.

**Decision:** The Viewport window reserves a bar one frame height plus padding tall above the image. The gizmo strip sits at its left (Edit mode only) and the one-line render summary at its right, in both modes. Hovering the summary still opens the full stats over the image. The bar stays in Play too, so the game gets the same aspect ratio in Edit and Play and the layout does not jump when Play starts.

**Consequences:** The game's HUD is never covered by Studio tools in either mode, and what you see in Edit mode is what the player sees. The image is about 36 px shorter. The ADR-0397 rule hiding the summary in Play is no longer needed. Viewport picking, gizmos and the demo pointer use the image's origin, so they are unchanged.

### ADR-0401: Guided lessons start from the start screen

**Status:** Accepted (2026-12-18).

**Context:** The two guided lessons (ADR-0396) could be started only from the Getting Started panel inside an open project. A beginner on the start screen first had to pick a template, name a project and create it, and nothing told them a lesson was waiting. Unity offers its tutorials from the Hub and Construct's guide starts at New Project (docs/FIRST_HOUR_COMPARISON.md).

**Decision:** The start screen's Learn page opens with "Learn by building": Start the 2D lesson, Start the 3D lesson and Watch it first (the narrated video on the website). `Editor::start_lesson_project` creates "My First 2D Game" or "My First 3D Game" (numbered "2", "3" and so on when the name is taken) in the New Project location from the empty 2D or 3D template, opens it and starts the lesson.

**Consequences:** One click from the start screen to step 1. The project location is the same as New Project's, so a beginner finds the lesson project in Recent afterwards. Watch it first needs a browser and a connection; the lessons themselves work offline.

### ADR-0400: Demo recordings show a pointer; narrow Inspector fields fit their numbers

**Status:** Accepted (2026-12-18).

**Context:** The narrated tutorial videos (ADR-0398) showed things happening with nothing showing what was clicked. Demo actions call Studio functions directly, so there is no real mouse to capture. The recordings also showed two beginner problems: narrow Inspector columns cut numbers off ("1.0" for "1.000" in Tint and UV Region), and in a short Getting Started panel the current step's button from step 3 onwards was below the fold with nothing showing that it was there.

**Decision:** Controls a timeline presses register a named screen rectangle with `kit::mark_anchor` (clipped to what their window shows): `lesson.step`, `toolbar.play`, `toolbar.stop`, `toolbar.save` and `viewport`. `DemoDirector::draw_pointer` draws an arrow pointer on the foreground draw list that glides to the control of the next action over 0.6 s, arrives 0.1 s before it runs and shows an orange click ripple; the first key after Play aims at the lower right of the viewport ("click the viewport"). A `pointer on|off` verb hides it. `kit::fit_float_format` picks the most decimals (up to the field's own) that fit every value of a 2-, 3- or 4-component drag field at the current width; `kit::color_edit` shows the R G B A numbers when they fit and only a swatch (values in its tooltip, picker on click) when they do not, like Unity's and Godot's colour fields. The Getting Started panel scrolls a newly current step's button into view once.

**Consequences:** Recordings show every click. Display rounding never changes stored values: dragging and Ctrl+click typing keep full precision. Anchors are kept from the previous frame, so a control that moves in the frame its action runs is clicked where it was. docs/FIRST_HOUR_COMPARISON.md records the first-hour comparison with other engines that found these problems.

### ADR-0399: The 3D lesson runs away from the camera

**Status:** Accepted (2026-12-18).

**Context:** Recording the 3D lesson (ADR-0396) showed that pressing W, the key the lesson teaches for walking, walked the player off the side of the floor. The level was laid out along X, as in 2D, but the follow camera sits behind the player along +Z, so "forward" pointed across the level. Every first-person and third-person beginner reaches for W first.

**Decision:** In the 3D lesson the floor is 6 x 22 along Z and the start, coin, enemy and goal sit one behind the other ahead of the camera (Z 8, 4, 0, -8.5); the enemy patrols across the path. The 2D lesson is unchanged.

**Consequences:** Holding W collects the coin and reaches the goal, as the step text says. Projects that already finished the 3D lesson keep their old layout.

### ADR-0398: Narrated lesson videos built from the Studio itself

**Status:** Accepted (2026-12-18).

**Context:** Beginners learn an editor fastest by watching someone use it while it is explained (Unity Learn, Godot's and GameMaker's starter videos). Hand-made screencasts go stale with every UI change and cannot be re-cut. ADR-0396 lets the Studio play and record a timeline; the missing piece is a voice and captions that stay in step with it.

**Decision:**
- A video is described by one JSON file in `tools/website/demos/`: narrated segments, each with the Studio actions to run at seconds from the start of its words (ADR-0396 verbs).
- `tools/website/build_video.py SPEC VOICE_DIR OUT` reads each segment's spoken length from `seg_NN.wav`, lays the segments end to end with a 0.6 s pause, writes the timeline, records it, mixes the voice to -16 LUFS, and writes MP4 (H.264 + AAC), WebVTT captions and a poster frame. Without voice files it falls back to reading speed and makes a silent video, so the pictures can be rebuilt by anyone.
- Recording now follows the fixed clock rather than the drawn frames: a frame the Studio could not draw repeats the last picture, so a 96 s timeline gives a 96 s video and the voice never drifts.
- The website shows videos with a `video()` block (controls, captions on by default, poster, download link). The first one, "Your first 2D game", opens that lesson; its voice is synthetic (Gemini TTS) and says so nowhere it would mislead: the page states the video was recorded straight from the Studio.
- The site generator now also carries the hand-edited Meet Vix section, so regenerating the pages no longer drops it.

**Consequences:** Lesson videos are re-recorded after a UI change with one command. Voice files are not in the repository (they are inputs, like a narrator's takes), so re-voicing needs a text-to-speech or a person reading the segment texts. There is still no pointer or click highlight in the picture.

### ADR-0397: The game's HUD wins over Studio overlays in Play, headings wrap

**Status:** Accepted (2026-12-18).

**Context:** Watching the 2D lesson recorded with ADR-0396 as a first-time user showed two things that look broken: in Play the viewport's render summary sat on top of the game's own "Lives" counter in the top-right corner, and in a narrow Getting Started panel the lesson title was cut off ("Lesson: your first 2D ga"). Unity's Game view hides its Stats overlay until asked; Godot draws nothing over a running game.

**Decision:**
- While playing (or paused), the render summary is drawn only when the pointer is in its corner; hovering still opens every line. In Edit mode it stays as before.
- `kit::heading` wraps at the panel edge, so every title in a docked panel (29 call sites) wraps instead of clipping.

**Consequences:** The running game's corners belong to the game. Render numbers in Play are one hover away; the Profiler still shows them all the time.

### ADR-0396: Demo timelines and frame recording in the Studio

**Status:** Accepted (2026-12-18).

**Context:** The website's lessons are still pictures. A beginner learns faster from watching the Studio build a game, but a screen recording made by hand drifts out of date with every UI change, and on a headless machine (lavapipe, no GPU) frames are drawn slower than real time, so a wall-clock capture plays in slow motion.

**Decision:**
- `victus_editor --demo FILE` plays a plain-text timeline of timed Studio actions: `lesson 2d|3d`, `step` (the lesson step's "do it for me"), `play`, `stop`, `select NAME`, `save`, `key NAME down|up`, `tap NAME`, `notify TEXT`, `quit`. Parsing (`victus/editor/demo_script.hpp`) names the line of any mistake.
- Game input from `key`/`tap` goes through the existing game-input override (a `ManualInput`), so the timeline plays the game exactly as a player's keys would.
- `--record PATH` writes every frame as raw RGBA8 (a file or a fifo read by ffmpeg); `--record-every N` keeps one frame in N. With `--demo` or `--record` the Studio runs on a fixed 60 fps clock, so recordings play at real speed however slowly they are drawn.
- `tools/website/record_demo.sh` records a timeline to MP4 under Xvfb; timelines for the website live in `tools/website/demos/`.

**Consequences:** Lesson videos can be re-recorded from a timeline after any UI change. There is no mouse pointer in the recording (actions press buttons directly), and the fixed clock means a demo shows no real frame-rate problems.

### ADR-0395: entity:speak follows a voice clip

**Status:** Accepted (2026-12-18).

**Context:** Lip sync (ADR-0349) aligns a line to a recording's loudness, but only conversations (`#voice=` lines) and C++ could hand it the envelope. A script playing a voiced line had to guess `duration`, so mouths ran ahead of or behind the voice, and nothing linked the mouth to the AudioSource that was speaking.

**Decision:**
- `entity:speak(text, opts)` takes a table as well as the old number: `{ voice = path | true, play = true, volume = 1, bus = "Voice", duration = 0 }`.
- `voice = path` decodes the clip once per path through the cache conversations already use, aligns the line to its voiced frames and (with `play`) starts it as a one-shot at the entity on the Voice bus. `voice = true` takes the entity's own AudioSource clip and starts that source, so its spatial, filter and binaural settings apply.
- Empty text lip-syncs from the recording alone. An unreadable clip warns once and the line falls back to the text (fitted to `duration`); no audio engine means the mouth moves silently.
- `entity:speech()` gains `voiced`. No new names, so the 1.2 API snapshot is unchanged in shape.

**Consequences:** Voiced lines in scripts need one call. Decoding is synchronous on first use, and a streamed or live source (the microphone, ADR-0393) cannot drive the mouth yet.

### ADR-0394: Lights and sprites can be switched off without losing their settings

**Status:** Accepted (2026-12-18).

**Context.** A `MeshRenderer` has `visible`, a `Light2D` has `enabled`, but a 3D `Light` and a `Sprite` had no switch. The Trigger Show and Hide actions (ADR-0120) therefore left lights burning, and hid sprites by setting the tint's alpha to 0, so a half-transparent ghost came back fully opaque. Scripts had to zero a light's intensity and remember it, which fights Flashlight and LightFlicker, since those write the intensity every frame. `entity:set_visible` raised an error on a sprite or light.

**Decision.** `LightComponent::enabled` (default on) and `SpriteComponent::visible` (default on), saved only when off, so existing scenes are unchanged. A disabled light is skipped by the renderer and by the lightmap bake. A hidden sprite is not drawn in 2D or as a 3D card, and its `ShadowCaster2D` casts nothing. The inspector has an Enabled checkbox on Light and a Visible checkbox on Sprite. Trigger Show/Hide now switches meshes, sprites, lights and 2D lights in the target's tree, and leaves tints and intensities alone. `entity:set_visible` / `entity:visible` fall through MeshRenderer → Sprite → Light → Light2D after the UI cases, so every call that worked before does the same thing.

**Consequences.** A hidden light keeps its intensity, and the Flashlight or LightFlicker on it carries on, so it reappears in step. Tests: `victus_scene_tests -tc="scene: save/load round trip*"` (off states and kept values round-trip, defaults write nothing) and `victus_script_tests -tc="behaviours: Show and Hide switch lights*"` (a 0.5-alpha ghost with a lamp and a 2D glow is revealed with its alpha and intensity intact, and scripts switch the same flags). Particle emitters are still not touched by Show/Hide.

### ADR-0393: Opt-in microphone with voice activity detection

**Status:** Accepted (2026-12-18).

**Context.** Games increasingly listen: a horror game that hears you gasp, a vigil where you answer aloud, a party game that wants to know someone is talking. VICTUS had no capture path at all. Speech recognition is a much larger problem (models, languages, licences); what most of these games need first is a reliable "someone is speaking now" and a level, with the player's privacy respected.

**Decision.** `audio::Microphone`, owned by every `AudioEngine` and reached with `engine.microphone()`. It never opens a device unless the game calls `start()` (Luau `audio.microphone_start(opts)`, which returns `false, reason` instead of raising when there is no microphone, permission is refused, or the run has no devices: a null-device engine or `VICTUS_NO_AUDIO`). The capture device is mono float at 16 kHz through miniaudio, separate from the output device. Samples are analysed in the device callback by `audio::VoiceDetector` and discarded; only `{active, speaking, level_db, floor_db, speech_seconds, last_utterance_seconds, utterances}` leave the engine (`audio.microphone()`). Detection: a 100 Hz one-pole high-pass, 10 ms frames, a noise floor by minimum statistics (the quietest frame of the last 3 s, rising with a 0.5 s time constant and falling at once), a frame counted as speech when at least 10 dB above the floor and above -50 dBFS, `speaking` after 60 ms of speech frames and until 300 ms without them. All seven settings are options. `Microphone::feed` accepts samples from elsewhere (a platform capture API, a recorded test clip) through the same detector, which is also how the tests and headless runs exercise it.

**Why not a fixed threshold or a rising floor.** A fixed threshold fails in every room but the one it was tuned in. A floor that rises slowly and freezes during speech never recovers when a fan switches on: the fan looks like speech, so the floor never learns it. With minimum statistics the gaps between words keep the floor at the room, and a steady new noise becomes the floor within the window.

**Consequences.** Games can react to the player's voice with no third-party code. Tests: `victus_audio_tests -tc="microphone*"` (6 cases: silence and steady noise, a syllabic voice over -40 dBFS noise turns on within 120 ms and off within 400 ms of the last syllable without teaching the floor, clicks and sub-threshold whispers, a fan switching on, 48 kHz single-sample feeding and NaN/infinity, the null-device engine refusing to open but accepting fed samples) and the Luau path in `victus_script_tests -tc="script: audio*"`. Limits (KNOWN_LIMITATIONS): energy only, so a loud cough or a radio in the room counts as speech; no speech recognition; no echo cancellation, so the game's own sound through speakers can trigger it (headphones avoid this); one default capture device, no device choice; Android needs the game to hold `RECORD_AUDIO`, which the player does not request yet; never tested on a physical microphone in CI.

### ADR-0392: Shadow-only render layer

**Status:** Accepted (2026-12-18).

**Context:** `Material::shadow_only` already draws a mesh into sun cascades and local-light shadow maps but never into the frame (tree crowns cut away to show what is under them). Scene entities could not reach it: render layers (ADR-0282) offered only `all`, `reflection_only` and `main_only`. Mary (R-08) needs a figure that exists only in glass to still throw a shadow when a lamp is behind the player.

**Decision:**
- `scene::RenderLayer::ShadowOnly`, serialized as `"shadow_only"`, appended to the enum so existing values keep their numbers. Luau `entity:set_render_layer("shadow_only")` and `entity:render_layer()` accept and return it.
- Extraction sets `Material::shadow_only` for the layer and forces `cast_shadows` on: a shadow-only mesh that does not cast would do nothing.
- A body that should be seen in reflections and cast a shadow in the room is two renderers with the same mesh: one `reflection_only` (not casting), one `shadow_only`.

**Consequences:**
- No renderer change; the shadow-only path keeps its existing GPU test (`gpu_light_tests`: the floor stays shadowed with the cube gone from the frame).
- Shadow-only meshes still cost shadow-map draws, and are not culled by the main frustum, only by each cascade or light.

### ADR-0391: Binaural voice: a spherical-head model per source

**Status:** Accepted (2026-12-18).

**Context:** miniaudio pans a spatial source by level only. That is fine across a room, but a voice at the ear (a whisper, a breath on the neck) sounds like a speaker to one side rather than someone beside you. A full HRTF needs measured data sets and convolution; games mostly need the cues that matter at close range: arrival-time difference, head shadow and the near-field level difference. Mary (R-04) needs "Who's that, Daddy?" at Paul's ear.

**Decision:**
- `AudioSourceComponent::binaural` and `OneShot::binaural` (Luau `audio.play` option `binaural`). They apply to spatial sources on a stereo engine; otherwise they are ignored.
- A binaural source keeps its position and distance model on the miniaudio sound, but miniaudio's spatializer is off. The engine evaluates the distance model on the CPU (the same function used for voice ranking) and transforms the source into the listener's head frame every update, one-shots included.
- `detail::Binaural` (in the per-voice node after the ADR-0390 filters) averages the input to mono and renders each ear: Woodworth ITD on the far ear through a fractional delay line (≤ 0.66 ms for a 8.75 cm head); Brown–Duda one-pole/one-zero head shadow with α = 1.05 + 0.95 cos(1.2 θ); each ear's 1/r distance relative to the head centre, clamped to ±12 dB; then the distance gain. Delay, gain and α ramp linearly across each block (α ramps the coefficients exactly, since b0 and b1 are linear in it), so moving sources do not click.
- Occlusion and voice ranking treat binaural sources as spatial.

**Consequences:**
- At 1 m to the right, 200 Hz differs by about 2 dB between the ears and 6 kHz by about 21 dB; the left ear is ~31 samples late at 48 kHz. A source 20 cm to the right is about 24 dB louder on the right (level panning gives about 14).
- No pinna cues: front and back, and elevation, are not resolved. Doppler is lost for binaural sources (miniaudio's spatializer computes it). Stereo clips are folded to mono.
- Per-sample coefficient updates cost a few multiplies and one division per ear; binaural is meant for a handful of close voices, not every source.

### ADR-0390: Per-source high-pass, low-pass and drive

**Status:** Accepted (2026-12-18).

**Context:** Games need individual sounds to sound like they come through a device: a baby monitor, a telephone, a radio, a television in another room. Bus filters (ADR-0273) change every sound on a bus, and the per-voice occlusion low-pass is driven by the engine, not by the game. Mary (R-05) needs a monitor receiver whose voice is band-limited and a little crunchy while the rest of the voice bus stays clean.

**Decision:**
- `AudioSourceComponent` and `OneShot` gain `highpass` (Hz), `lowpass` (Hz) and `distortion` (0..1). 0 turns each stage off. Values below 10 Hz or at or above 20 kHz (or Nyquist) turn a filter off; NaN and negative values are 0; drive is clamped to 0..1.
- `detail::VoiceFx` processes interleaved float frames: second-order Butterworth RBJ high-pass, then low-pass, then a `tanh` soft clip with gain `1 + 23·d²`, scaled by `0.25 / tanh(g·0.25)` so a -12 dBFS peak keeps its level (the waveform gets squarer, so RMS rises somewhat). Filters run in double precision so a 20 Hz high-pass stays stable. Parameters are written from the game thread and picked up by the audio thread at the next block through an atomic generation counter; state is per channel.
- In the node graph the effect sits between the sound and the occlusion low-pass (or the bus group). The node exists only while a stage is active; turning everything off detaches it, so sources without filters cost nothing.
- Entity sources read the fields every frame (as for volume and pitch), so `entity:set("AudioSource", {...})` changes them live. Luau `audio.play` accepts `highpass`, `lowpass` and `distortion` options.

**Consequences:**
- A telephone or monitor voice is `{highpass = 300, lowpass = 3400, distortion = 0.3}` on one source.
- Drive is memoryless and not oversampled; strong drive on bright material aliases slightly. Drive runs after the filters, as a small speaker clips after its electronics band-limit the signal; putting a second low-pass after the drive would hide the aliasing and is a possible refinement.
- Parameter changes switch coefficients at block boundaries without smoothing; sweeping a filter quickly can click. A smoothed version is the next step if a game sweeps.
### ADR-0371: Groom hair on every quality tier

**Status:** Accepted (2026-12-18).

**Context:** Strand coverage below a pixel is a dither that TAA resolves (ADR-0369). The Low and Medium tiers turn TAA off, so their hair showed as sparkling noise, and they paid the same strand cost as High although they run on weaker GPUs and CPUs.

**Decision:**
- `RenderSettings::hair_detail` scales the projected size that groom LOD is chosen from (ADR-0370): Low 0.35, Medium 0.6, High and Ultra 1. Strand counts fall with its square and segment counts linearly.
- The strand vertex stage takes a coverage floor (`shader_params[0].w`). The runtime sets it to 1 when the frame has no TAA, so widened strands draw solid: stable, slightly thicker hair rather than noise. With TAA it stays 0 and strands keep their true coverage.
- The Metal build of `strand.vert` now reads the strand points from buffer(2), after the two uniform buffers, as SDL_GPU binds them (it overlapped the frame uniforms before).

**Consequences:**
- Low tier draws about a tenth of the High tier's strands at the same distance and its hair is readable without TAA.
- Without TAA, sub-pixel hair looks heavier than with it. Hair cards remain the cheaper option for crowds.

### ADR-0370: VICTUS MIMIC Groom scene component and runtime

**Status:** Accepted (2026-12-18).

**Context:** Grooms could be grown, simulated and drawn (ADR-0367 to ADR-0369), but only from C++: no scene component, no per-frame update and no LOD choice. Unreal attaches a Groom component to a skeletal mesh socket and picks LODs by screen size; Unity's Hair package does the same with a HairInstance component. Characters in VICTUS are entity hierarchies (one entity per joint), and many heads have no painted hair masks.

**Decision:**
- `groom::GroomComponent` ("Groom", category Character), registered with the project components, describes a groom by regions (comma-separated names), seed, head radius, length, density and width scales, optional root and tip colour overrides (alpha 0 keeps each region's preset), curl, simulation (on/off, stiffness, wind, gravity), a LOD quality bias and the hair shading controls. It is reflected, so it saves with scenes and shows in the Studio inspector with no extra code.
- Until heads carry painted masks, the groom grows on `make_head_surface(head_radius)`, a smooth ellipsoid, with `region_mask()` per region: procedural masks in the head frame (+Y up, `forward` the face) for the scalp hairline, brows, upper lash lines, moustache, beard (mouth left clear), sideburns and full-coverage body. `build_component_groom()` is deterministic per component.
- The runtime keeps per-entity state in `GpuAssetCache::grooms()` (private `runtime::GroomCache`), rebuilt when the component changes. Each `extract_scene()` call steps every layer's `GuideSim` with the entity's world transform as attachment (steady-clock dt, clamped to 1/20 s; several views in one frame share one step; brows, lashes and `simulate = false` are kinematic), collides with the head sphere, deforms strands (in parallel on the cache's job system), packs chunks and submits them with the strand vertex stage. The groom follows whatever entity it is on, so put it on a character's head joint entity.
- `select_lod(pixels, quality, segments)` picks LOD from the projected head height: the strand fraction falls with the square of the size (constant strands per pixel) and the segment count linearly; quality scales the size. `deform_strands` widens kept strands so coverage holds.
- `ExtractStats` reports grooms, strands drawn, chunk draws and simulated guides.

**Consequences:**
- Any entity can carry hair for all seven regions from the inspector; LOD, simulation and shadows need no setup.
- Strand points are still built on the CPU each frame; a full-density scalp near the camera costs several milliseconds on low-end CPUs. Lower `density_scale` or `quality` on those tiers until GPU interpolation lands.
- The procedural head only fits roughly human proportions; real heads need painted masks or mesh-based growth (planned with the Studio groom panel). Strands are excluded from reflection-probe captures.

### ADR-0369: VICTUS MIMIC Groom strand rendering

**Status:** Accepted (2026-12-18).

**Context:** Groom strands (ADR-0367) and their simulation (ADR-0368) had no renderer; characters still drew hair cards. A full scalp is tens of thousands of strands, each far thinner than a pixel at normal distances, and must cast shadows, produce motion vectors for TAA and light like hair rather than plastic. The renderer already batches skinned instances, uploads CPU joint palettes, tracks previous palettes per `motion_id` for motion vectors and lets a material replace the vertex stage (`SurfaceVertexStage`, ADR-0244).

**Decision:**
- Strands are drawn as skinned instances of one small "strand chunk" mesh (`render/strands.hpp`, 64 strands per chunk). Each vertex encodes (strand, point, side); the instance's joint palette holds the strand points (xyz + width) and one colour per strand instead of matrices. A groom is many chunks of the same mesh and material, so it batches into a few instanced draws and reuses palette upload, culling, shadow casting and motion vectors unchanged. LOD is the number of chunks drawn (strands are stored shuffled, so any prefix thins evenly).
- `SceneRenderer::strand_vertex_stage()` provides the built-in vertex stage (`shaders/strand.vert`, forward, shadow and motion variants). Each segment becomes a ribbon facing the viewer of the pass; the view ray is derived from the pass's view-projection, so the same code serves the camera, orthographic sun cascades and perspective local-light shadows.
- Sub-pixel strands are widened to `min_pixels` (shader_params[0].x) and keep their true coverage as a per-fragment dither (interleaved gradient noise shifted per strand and per frame) that TAA resolves, so thin hair neither aliases nor thickens. Shadow passes widen strands to a minimum width so dense hair casts a solid shadow.
- `Material::hair` switches pbr.frag to a hair shading model written from the published Marschner et al. 2003 lobes in the energy-conserving form of Karis 2016 ("Physically Based Hair Shading in Unreal", SIGGRAPH course notes): R, TT and TRT longitudinal Gaussians with cuticle tilt, azimuthal approximations, absorption from the strand colour, an approximate multiple-scattering term, and a layered shadow lookup (three cascade samples toward the sun with Beer-Lambert density) for self-shadowing. Clustered local lights and ambient light (irradiance around a view-facing normal, environment reflection with fibre Fresnel) are included. No proprietary code was used.
- Strand fragments may discard, so strands skip the depth pre-pass and SSAO, like other cut-out surfaces.

**Consequences:**
- Strands get shadows, TAA, motion blur inputs, fog and every quality tier's post chain with no new render pass.
- Cost scales with strand count times points; the CPU still builds strand points (`deform_strands`) and uploads them each frame. GPU-side interpolation from guides is the next optimisation.
- Hair is not order-independent transparent: coverage is stochastic and depends on TAA (or many frames) to converge; with TAA off, thin hair shows dither noise. Depth of field and SSR treat strands as opaque.
- Rect lights are shaded as points for hair; there is no deep-opacity map for local lights.

### ADR-0368: VICTUS MIMIC Groom guide simulation

**Status:** Accepted (2026-12-18).

**Context:** Strands must move with inertia, gravity and wind and rest on the head and shoulders without stretching or exploding on hitches. Unreal's Niagara-based groom solver and Unity's Hair package both simulate guides and interpolate render strands; we keep the same split (ADR-0367) but need a solver cheap enough for low-end tiers.

**Decision:**
- `GuideSim` (`groom/simulation.hpp`) simulates only guides; render strands follow through `deform_strands`, which is exact under rigid motion.
- Position-based dynamics per substep: damped Verlet with gravity and a wind drag (per-guide gusts from two incommensurate sines, so no noise textures); roots pinned to the `Attachment` (bone position, rotation, scale) interpolated across substeps.
- Shape: a global pull toward the attached rest pose that fades from root to tip, and a local pull of each segment toward its rest bend relative to its parent segment; the first segment is held stiffly so roots keep their angle.
- Inextensibility by follow-the-leader with the DFTL velocity correction (Müller et al. 2012), with sphere and capsule contacts resolved point by point (contact wins over length) and tangential friction.
- Safety: dt clamped to 1/15 s, a speed limit, teleport detection that snaps to rest, and a `kinematic` mode that follows the rest pose (lashes, brows, far LOD).
- Guides run in parallel through the job system; results are bit-identical to serial.

**Consequences:**
- A 224-guide scalp at 13 points costs about 9 ms per frame in a debug build and well under 1 ms optimized; render-strand cost is the GPU's.
- No strand-to-strand collision or volume preservation yet; dense hair can interpenetrate itself, which the interpolation hides at normal viewing distance.
- Skinned roots on deforming faces (beards on a talking jaw) are not driven yet; they use the head attachment.

### ADR-0367: VICTUS MIMIC Groom: one strand representation for every region

**Status:** Accepted (2026-12-18).

**Context:** DIGITAL_HUMANS.md makes strand hair the immediate VICTUS MIMIC priority. The audit found no strand or groom code: character hair is alpha-tested, double-sided anisotropic cards (ADR-0232) baked into the `_Hair` mesh. Unreal (Groom/Hair Strands) and Unity (Hair package) render strands; Godot has none. Their weak points are per-region special cases, heavy Alembic import as the only authoring path and no automatic low-end fallback.

**Decision:**
- New layer-4 module `engine/groom` with no render or scene dependency, so cooking, tests and tools run headless.
- A groom is layers; each layer is one region (scalp, eyebrows, eyelashes, moustache, beard, sideburns, body) with a `Style` preset. Every region uses the same guides, interpolation, LOD and format; regions differ only by numbers.
- Guides are grown on a surface (positions, normals, indices, per-vertex mask) by area- and mask-weighted dart throwing; the rest shape comes from comb, lift and droop, kept outside a fitted head sphere.
- Render strands are interpolated from their 3 nearest guides (inverse-distance squared), keep their offset in a frame that turns with the guides, and add clumping, curl and frizz in that frame, so any guide motion (simulation, skinning) deforms them coherently and a rigid move is exact.
- LOD is a prefix: strands are stored shuffled so the first N are spread evenly, and width grows by 1/sqrt(fraction) to keep coverage. Segments can drop per LOD too.
- `.vgroom` JSON (`victus.groom` v1) stores layers, styles and guides; render strands are cooked deterministically from the mesh and seed, not stored.

**Consequences:**
- Brows, lashes and beards are presets, not features; a new region is a new preset.
- CPU deform of a full 20k-strand scalp at 13 points takes about 21 ms single-threaded (-O2); runtime will deform on the GPU from guides, the CPU path is the reference and fallback.
- No rendering, simulation or Studio panel yet; hair cards remain the shipped look until the strand slice is validated.

### ADR-0366: Motion matching: pose database locomotion

**Status:** Accepted (2026-12-18).

**Context:** Locomotion was a `.vanim` state machine with 1D/2D blend spaces: every start, stop, plant and strafe needs a state and transitions wired by hand, and the result still blends between a few clips. Unreal 5 ships Pose Search (motion matching), which picks the next frame from a clip database by matching the current pose and the desired trajectory; Unity and Godot have no built-in equivalent. ROADMAP "Animation depth" lists motion matching.

**Decision:**
- A `MotionMatching` component on the Animator entity (`animation/motion_matching.hpp`). While enabled it replaces the Animator's clip or controller; hands, body shape, IK, foot placement, springs and the face layers still run after it.
- Database (`MotionDatabase::build`): the listed clips (default: names starting Idle, Walk, Run, Sprint, Jog), sampled at 30 Hz. Clips whose name contains Start or Stop are one-shots; others loop. Each frame stores 27 features in the character frame: both feet's position and velocity, the hips velocity, and the trajectory position (xz) and facing (xz) 1/3, 2/3 and 1 s ahead.
- In-place clips: the root velocity is implied by the planted (lower) foot, which stays still in the world, plus any real hips travel, smoothed over 0.2 s. The starter characters' in-place library works unchanged.
- Normalisation: per-dimension mean and a per-group deviation (foot positions, foot velocities, hips velocity, trajectory positions, trajectory facing), times `pose_weight` or `trajectory_weight`.
- Query: the features of the frame on screen plus a predicted trajectory from a critically damped spring toward the desired velocity (Holden, "Spring-It-On"); facing turns toward the movement when `face_movement`. Desired velocity is measured from the entity's own movement (`follow_movement`, any mover) or set by a script (`desired_velocity`; the character's velocity then follows it with the same spring).
- Search every `search_interval` (0.1 s) or when a one-shot ends: a scan pruned by bounding boxes over 16 and 64 frames with early-out distance accumulation, identical to the brute-force result. Frames of the playing clip within 0.2 s of now count as continuing; a switch needs `switch_cost` improvement. One-shot frames in their last 0.2 s are never entered.
- Switches are inertialized (ADR-0262) over `transition`; `speed_warp` scales the playback rate by actual / clip speed within 0.8 to 1.25 to reduce foot sliding.
- Databases are cached per model and settings and shared by every character using them; evaluation runs in the parallel animator jobs.

**Consequences:**
- Adding clips adds behaviour without wiring states; the result is continuous motion with no cross-fade cost.
- Turns in place and actions (jump, interact) are not in the default database; list them explicitly. Clip loop status is inferred from names.
- There is no root motion from the database; the character's mover drives position, as with the starter controllers.
### ADR-0365: Collapse to Function

Status: Accepted (2026-12)

Context: Large Blueprint and Unity Visual Scripting graphs turn into spaghetti, and users on the Unity forums and r/unrealengine name missing refactoring tools as a main reason ([Unity discussions](https://discussions.unity.com/t/unity-visual-scripting-needs-a-serious-modernization/1737126)). Unreal has Collapse to Function; VICTUS had functions but no way to create one from existing nodes.

Decision: `Editor::graph_collapse_to_function` turns a selection with exactly one exec entry and at most one exec exit into a `GraphFunction`. Every data wire entering the selection becomes a function input (deduplicated by source pin), every data wire leaving it becomes an output, the body moves below the graph between new Function and Return nodes inside a comment frame, and a Call node at the selection's position is rewired to the outside. Selections holding events, Custom Events, Function or Return nodes, Delay or function locals are refused with a reason, since they cannot live in a synchronous function. The whole change is one undo step.

Consequences: Refactoring is one click and keeps behavior; graphs stay readable without writing code. Latent nodes still need to stay in event graphs.

### ADR-0364: Expression: emotion profiles, idle face motion and reactions

**Status:** Accepted (2026-12-18).

**Context:** Emotion reached a character only as one Animator parameter that picked a Face clip (smile, frown, surprise). `docs/DIGITAL_HUMANS.md` workstream 4 asks for emotion profiles that reach brows, eyes, cheeks, mouth, head pose, gaze and timing; idle micro-behaviour; listening and thinking reactions; and speech that blends with emotion. MetaHuman faces get this from authored rig controls and animation; Unity and Godot leave it to the project. VICTUS needs it procedurally so a screenplay line's `(angry)` produces a believable face with no animation authoring.

**Decision:**
- An `Expression` component on the character root (`animation/expression.hpp`), the first face layer of `AnimationSystem::update`, before Eyes and lip sync (ADR-0363).
- Seventeen emotion profiles (neutral, happy, amused, sad, angry, surprised, afraid, disgusted, contempt, thinking, confused, worried, determined, tired, shy, listening, skeptical) built from FACS action units mapped to ARKit blend shape names, with synonyms ("joy", "smirk", "nervous"...). `emotion` takes a name or a weighted mix ("happy 0.6, surprised 0.3"); `intensity` scales it; changes ease over `blend_time`.
- A profile also sets head pitch, yaw and roll and an eye bias (rest direction, lid droop, blink-rate and wander multipliers), passed to Eyes, which owns the head and eye joints, so the two never fight over a joint.
- Per-character `asymmetry`; one-sided profiles (contempt, skeptical, thinking) are authored per side.
- `idle_motion`: breathing-linked brow and nostril motion and a short micro expression every 4 to 10 seconds.
- Reactions over the emotion (`react`): nod, shake, brow_flash, think, hesitate, wince, laugh, gasp, listen, with attack and release envelopes and their own head motion.
- Mouth channels leave a `keep` share (`speech_mouth`, 0.5) for lip sync: while speaking the mouth follows speech plus that share of the emotion (a smile through a sentence); brows and eyes keep the full emotion.
- Fades with skeleton LOD like Eyes. Starter characters get `Expression` by default. Conversations set the speaker's emotion from each line's emotion (unknown words map through the Face clip families), keep the Face clip neutral, give neutral listeners `listening` and restore every participant's emotion at the end. Luau `entity:set_emotion`, `entity:emotion`, `entity:react`.

**Consequences:**
- A screenplay's emotions now reach the whole face, head and gaze, and starter characters are never fully still.
- Profiles are procedural approximations of FACS, not captured performances; they need the ARKit shapes (missing shapes are skipped). Authored expression poses and clips can still be layered by the Animator underneath.
- Head pose needs an Eyes component with a head joint.

### ADR-0363: Face channels: one composition order for face layers

**Status:** Accepted (2026-12-18).

**Context:** Eyes and lip sync each wrote blend shape weights after the Animator and each remembered "what I wrote over what base" per weight to avoid compounding when the Animator did not rewrite a weight. With a third layer (Expression) writing the same shapes (eyeBlink for tired lids, mouthSmile under speech), those private records disagree: one layer's base is another layer's output, and the face drifts frame to frame.

**Decision:**
- A shared resolver (`animation/src/face_channels.hpp`), `FaceChannelsState` on each entity holding morph weights. `AnimationSystem::update` starts a face frame; the first layer to touch a weight that frame resolves the Animator's value (the current weight, or, when it still equals last frame's final output, the base recorded then).
- Layers compose in a fixed order on the resolved weight: Expression adds, Eyes replaces the animated blink while keeping what Expression added (or keeps the larger with `own_blinks` off) and adds lid droop and widening, lip sync blends the mouth toward speech plus Expression's kept share.
- After all layers, final outputs are recorded; a weight no layer touched this frame that still holds the recorded output goes back to its base, so disabling or removing any layer hands the face back.

**Consequences:**
- Layers no longer track bases themselves; adding a face layer means calling `face_channel` in the right place in the order.
- A frame where the Animator writes exactly last frame's output is read as untouched; the result is the same value, so this is harmless.

### ADR-0362: Eyes: natural blinking, saccadic gaze and head-eye coordination

**Status:** Accepted (2026-12-18).

**Context:** Starter characters blinked from a looping Face clip (a perfectly periodic blink) and their eyes never moved; `docs/DIGITAL_HUMANS.md` names eyes, eyelids, blinking and gaze as the first behavioural workstream. Unreal's MetaHuman and Unity's digital-human samples ship eye aim and procedural blinks; Godot has neither built in. Eyes that stare, blink like a metronome or roll without the lids moving read as dead in close-ups and conversations.

**Decision:**
- An `Eyes` component on the character root (`animation/eyes.hpp`), evaluated in `AnimationSystem::update` after IK and foot placement and before spring bones (hair reacts to head turns) and lip sync.
- Blinks: log-normal intervals around `blink_rate` (17 a minute), durations varied by 25%, a fast close and slower open, partial and double blinks, and a blink with most gaze shifts over 20 degrees. `own_blinks` replaces animated eyeBlink weights.
- Gaze: an explicit `target` entity (its `Head` joint), else the nearest `attend_tag` entity in front, else idle glances within `wander` degrees, plus fixation micro-saccades. The gaze point is held in world space so the eyes stay on target while the head and body move (a vestibulo-ocular reflex). Saccades take the main-sequence duration (21 ms + 2.2 ms per degree) on a minimum-jerk profile; small errors are followed by smooth pursuit.
- Each eye aims at the gaze point separately (convergence on near targets) within yaw and pitch limits; neck and head take `head_follow` of the turn, settling over `head_speed`, so the eyes lead. Eye forward comes from the model's rest pose (+Z).
- Lids: eyeBlink_L/R carry the blink plus a droop when looking down; eyeWide_L/R open when looking up (ARKit and Ready Player Me names).
- Every write is blended over what the Animator left this frame by `weight` and handed back when disabled or removed. It fades with the Animator's skeleton-detail weight (ADR-0221), so a distant character's eyes rest with its other detail joints and cost nothing. Deterministic for a `seed`.
- Starter characters get `Eyes` by default. Conversations (`gaze`, default on) turn the speaker toward the listener and the listener toward the speaker, restoring each participant's own target at the end. Luau `entity:set_gaze(target|nil)`, `entity:blink()`, `entity:gaze()`.

**Consequences:**
- Every starter character blinks irregularly, glances around and looks at whoever it talks to, with no setup.
- The eyes are rotated joints; the eyelids are blend shapes, not a lid rig that wraps the eyeball, and there is no eye shading model (cornea, refraction) yet.
- The Face layer's own blink clip is overridden while `own_blinks` is on.

### ADR-0361: Math Expression node

**Status:** Accepted (2026-12-18).

**Context:** The most repeated complaint about visual scripting in Unity Visual Scripting, Unreal Blueprints and Godot's removed VisualScript is that simple arithmetic takes many nodes and wires: `x = a * 2 + b` is a one-liner in code but four nodes and six wires in a graph. Unreal answers this with its Math Expression node; Unity and Godot never did.

**Decision:** `math.expression` (Math > Math Expression) holds one formula in `config.expression` (default `a + b`). `parse_math_expression` lexes and parses it with a small recursive-descent parser (precedence `+ -` < `* / %` < unary `-` < `^`, right-associative power, as in Luau) and produces Luau with `{name}` placeholders, so the compiler inlines it like any pure node. Every name that is not a function or constant becomes a Number input pin in order of first use (up to 16). Constants: `pi`, `tau`, `e`. Functions: abs, sign, floor, ceil, round, frac, sqrt, exp, log, pow, sin, cos, tan, asin, acos, atan, atan2, min, max (2 to 8 values), clamp, lerp, saturate, deg, rad. The Studio shows the formula as the node title and edits it in the details panel with the error under the field.

**Consequences:** Formulas are checked at compile time with plain-language errors on the node ("the formula ends too early", "clamp takes 3 values"). While a formula is invalid its pins come from a lexical scan, so typing does not drop links. Only numbers are supported; vectors and comparisons still use their own nodes.

### ADR-0360: Blueprint-grade graph canvas and flow-control nodes

**Status:** Accepted (2026-12-18).

**Context:** The visual script canvas drew every node at 100 % with one selected node, no copy and paste, no box selection, no zoom, no reroute knots and fixed three-output Sequences. Unreal Blueprint users rely on all of these daily, and Godot users repeatedly cite the lack of Switch, Gate and Do Once style nodes and the clutter of long wires as reasons visual scripting "does not scale" (Godot 4 removed VisualScript partly for that reason). Drawing also scanned every link for every pin each frame (O(nodes x links)) and `find_node_desc` was a linear search through the whole library.

**Decision:**
- Canvas: zoom about the cursor (0.2x to 2.5x, Ctrl+0 resets) with level-of-detail labels and culling of off-screen nodes and wires; multi-selection (click, Ctrl/Shift+click, box drag, Ctrl+A) with group drag and grid snap; copy, cut, paste and duplicate as `.vgraph` JSON on the system clipboard (key `victus_graph_clipboard`), so nodes move between graphs and pasted variables are added; align (Shift+W/A/S/D), distribute, straighten (Q), comment around (C), frame selection (F) and frame all (Home); a minimap; wire hover highlight; double-click a wire for a reroute knot, Alt+click a pin or wire to break links, Ctrl+drag an input to move its link; highlighted compatible pins while dragging; node and wire context menus; Tab/Space or right-click opens a ranked search (title prefix first) with arrow-key navigation; a keyboard reference popup.
- Editor API (all one undo step): `graph_select`, `graph_select_all`, `graph_nodes_in_rect`, `graph_copy_selection`, `graph_paste`, `graph_duplicate_selection`, `graph_delete_selection`, `graph_align_selection`, `graph_distribute_selection`, `graph_straighten_selection`, `graph_insert_reroute`, `graph_break_pin_links`, `set_graph_zoom`, `graph_frame`, `graph_focus_node`, `graph_search_nodes`. `graph_set_config` now removes links to pins that no longer exist.
- Nodes: Switch on Number and Switch on Text (cases edited in the details panel, one output per case plus Default), Gate (Enter, Open, Close, Toggle, Start Closed), Cooldown (runs at most once per N seconds, else Blocked), Break (leaves the innermost For Range or While; an error elsewhere), For Range Step, Sequence with 2 to 16 outputs, and exec and value Reroute knots (a value knot takes the type of what feeds it). `PinDesc::label` lets dynamic pins show their case value.
- Performance: per-frame linked-pin sets and a node layout map replace the per-pin link scans; `find_node_desc` uses a hash index.

**Consequences:** Large graphs stay readable and fast to edit without code. Gate and Cooldown keep state on the script instance (`self._vg_gate_N`, `self._vg_cool_N`), so it resets when the instance restarts. Clipboard text is a plain graph document; pasting into a graph of a different domain (material vs script) is refused.

### ADR-0354: Conversations hold the player's controls

**Status:** Accepted (2026-12-18).

**Context:** The Conversation box reads Move Y to pick a choice and Interact to confirm, the same keys that walk and act, so choosing an answer also walked the player away (ADR-0351), and a first-person player kept looking around. Unreal and Unity dialogue set-ups switch the player to a UI input mode while a conversation runs; Godot add-ons pause the player's process.

**Decision:**
- `ConversationComponent::lock_player` (default on). While a conversation is on screen, the script host routes no input to the talking player: movement and other behaviours on it, and Luau or visual scripts on it, read no keys, mouse or pad.
- The dialogue box reads the same player's input through an unlocked route, so W/S/E (or the mapped actions) keep working. The lock follows the conversation that is on screen and is released the frame it ends, the player is destroyed or the component is removed.

**Consequences:**
- A choice can be picked without moving; nothing else needs code.
- Other players and NPCs keep their input; scripts on other entities that read input (a pause menu on a manager object, for example) are not affected.
- A game that wants the player to walk while an NPC talks (barks, walk-and-talk) unticks Lock Player.


**Status:** Accepted (2026-12-18).

**Context:** ADR-0349 can align a typed line to a recording's loudness envelope, but the Conversation behaviour (ADR-0351) only played a `#voice=` clip and lip-synced from the text at a guessed speed, so mouths drifted out of step with recorded dialogue. Unreal's and Unity's lip sync plug-ins analyse the audio; Godot has none built in.

**Decision:**
- `audio::decode_clip_mono(bytes, max_frames)` decodes a clip image with the engine's own decoders (the same path as `inspect_clip`, now one shared function) and averages the channels.
- A Conversation line with `#voice=` resolves the clip under the assets folder, decodes and analyses it once (`analyse_voice`, cached per path for the script host's lifetime) and passes the envelope to `speak`, so phrases start and stop with the recording. `#duration=` is ignored when a voice drives the line.
- A clip that cannot be resolved, read or decoded warns once for that speaker and the line falls back to text-only lip sync.

**Consequences:**
- Recorded dialogue is lip-synced without baking anything or writing code.
- The first line with a new clip decodes it on the game thread (a few milliseconds for a short line); a project with long voice lines should keep them short or accept a hitch the first time each plays. Edited clips are re-read only by a new script host (Play again in Studio).


**Status:** Accepted (2026-12-18).

**Context:** The starter characters are built offline from MakeHuman macro targets (ADR-0179), so a game could not make its own people: every NPC was Orion or Nova at their authored proportions. MetaHuman Creator, Unity's and Godot's character add-ons and MakeHuman itself give designers sliders for height, proportions, muscle and weight. Shipping MakeHuman's dense macro targets would only work on the raw base mesh, not on the processed starter meshes (smoothed, suited, subdivided) or on imported characters.

**Decision:**
- A `BodyShape` component on an Animator entity (`animation/body_shape.hpp`): `height`, `head`, `neck`, `torso`, `shoulders`, `chest`, `waist`, `hips`, `arms`, `legs`, `hands`, `feet` (1 = as authored) and `muscle`, `weight` (0..1, 0.5 average); nine presets. It reads joints by the VICTUS humanoid names, so it works on every rig with that layout.
- Lengths: after the controller, layers, twist drivers and hand poses, each body joint's local offset is stretched along its parent's bone axis (taken from the rest pose: toward the segment's child joint, or the parent's axis for twist joints) and its sideways part by the parent's width (hips; chest girth widens the shoulders by half). Joints inside the head, hands and feet scale uniformly. The pelvis offset grows with leg length, and everything below the pelvis with height, so feet stay on the ground.
- Girth: one 3x3 scale per joint in its bind frame (length along the bone, girth across it, times the group and height scale), published as `BodySkinComponent` on the Animator entity and multiplied into the skinning palette (`joint_world * scale * inverse_bind`). It is not inherited, so a thicker thigh does not inflate the foot, and sockets and attachments keep their size. Muscle and weight map to per-segment girth (upper arm +40 % / +30 % at the extremes, waist +50 % for weight ...).
- Neutral or disabled shapes cost nothing and remove the renderer data. Luau: `entity:set_body("heroic")` or `entity:set_body({ height = 1.1, muscle = 0.8, preset = "athletic" })`, `entity:body()`.

**Consequences:**
- Games can build a crowd of distinct people, a character creator screen or a child or giant variant from one model, at runtime and in Studio, without new assets.
- Girth is a scale, not a sculpt: muscle and fat do not change silhouettes the way MakeHuman's targets do (no bulging biceps or belly shape), and faces do not change. Very large values stretch textures.
- Character controller capsules, colliders, ragdolls and baked crowds do not follow the shape yet; scale the capsule yourself for large height changes.

### ADR-0351: Conversation behaviour and Dialogue assets

**Status:** Accepted (2026-12-18).

**Context:** ADR-0350 gave the engine a screenplay format and runner, but a designer still needed code to show it, to make characters talk and to react to choices. Unity's and Godot's dialogue add-ons ship a UI and hooks for lip sync assets; Unreal leaves it to each project.

**Decision:**
- A `Conversation` behaviour (no code): within `range` of the player, Interact starts the screenplay (a `.vdlg` asset or inline `script`). A dialogue box shows the speaker, typed-out text and up to six choices (Move Y picks, Interact confirms; Interact first completes the typing). Lines fire `dialogue_line`, choices `dialogue_choice`, `<<event name>>` fires `name`, and `conversation_started` / `conversation_ended` bracket it. Walking away ends it.
- Each speaker is the object of that name (or mapped by `speakers`): it lip-syncs the line (ADR-0349, `#duration=` fits it) and its Animator's `expression` parameter follows the line's emotion (smile/happy... = 2, frown/sad/angry... = 3, surprise/scared... = 4, else 0, as the starter characters' Face layer uses). A `#voice=` tag plays that clip at the speaker.
- Variables are shared by all conversations in a scene; conditions also read `score`, `health`, `item.<Name>` (count the player carries) and `talked.<Object>` (finished conversations with it).
- Scripts: `entity:talk([section])` starts an entity's Conversation wherever the player is (walking away does not end it), `entity:is_talking()`, and `dialogue.get/set` (shared variables), `dialogue.active()`, `dialogue.stop()`, `dialogue.check(text)`. Visual graphs get Start Conversation, End Conversation, Set Dialogue Variable and On Conversation Started / Ended, On Dialogue Line, On Dialogue Choice.
- `.vdlg` is a new asset kind (`AssetKind::Dialogue`): Studio accepts it on the field by drag and drop, `victus check` reports compile errors and unreachable sections, and export refuses a screenplay that does not compile.

**Consequences:**
- An NPC with a written scene, branching choices, talking mouth and facial expressions needs only a Conversation component.
- The box layout is fixed (bottom of the screen, six choices); restyle it by editing the `Dialogue (Conversation)` UI entities or build your own UI from the events.
- Movement keys also move the player while a choice is open (the behaviour does not lock movement; lifted by ADR-0354).

### ADR-0350: Branching dialogue written as a screenplay

**Status:** Accepted (2026-12-18).

**Context:** The Trigger behaviour could show `|`-separated lines, but games need branching conversations with choices, conditions, variables and events. Unreal ships no dialogue system (studios build one on Data Tables or buy one), Unity relies on Yarn Spinner, Ink or Dialogue System assets, Godot on the Dialogic or Dialogue Manager add-ons. The node-graph editors those tools use are slow to write a long scene in; the text formats (Ink, Yarn) are fast but need a separate compiler and runtime.

**Decision:**
- A `.vdlg` screenplay format in `gameplay/dialogue.hpp`, close to Yarn and Ink so writers can type a scene: `Speaker (emotion): text #tag=value`, narration lines, `# section`, `-> section` / `-> END`, choice groups of `* [if cond] text -> section` with `<<set>>`/`<<event>>` on the same or indented following lines, `<<if>>/<<elseif>>/<<else>>/<<endif>>`, `<<set x = expr>>` (and `+= -= *= /=`), `<<event name>>`, `<<wait s>>`, `<<stop>>`, `{expr}` interpolation and `//` comments.
- It compiles to a flat instruction list with resolved jumps; every condition, value and interpolation is checked at compile time and errors name the line. Unreferenced sections are warnings.
- A pure `DialogueRunner` plays it (Line / Choice / Waiting / Ended states, `advance`, `choose`, `update`), with persistent variables, `visited("section")`, a resolver for outside state such as inventory, and a step limit against loops without lines. It never touches a scene, so behaviours, scripts, servers and the editor share it.

**Consequences:**
- A whole branching scene is one readable text file that diffs and merges in version control.
- The emotion and tags of each line are data for the presentation layer (lip sync, facial expression, voice clip, camera); the runner does not interpret them.
- Expressions are interpreted from source text on each evaluation (cheap for dialogue rates, not for per-frame logic).

### ADR-0349: Lip sync from typed lines and recorded voice

**Status:** Accepted (2026-12-18).

**Context:** Characters had ARKit mouth blend shapes and a `Face_Talk` clip, but a typed line of dialogue could not move a mouth in sync, and a recorded voice line could not either. Unreal gets lip sync from MetaHuman Animator and plugins, Unity from third-party assets (SALSA, Oculus Lipsync), Godot has none built in. Speech-recognition models would add a dependency and a large download; the engine must work offline on phones.

**Decision:**
- A pure, deterministic pipeline in `animation/lipsync.hpp`: English text to ARPAbet with a small dictionary of irregular words and the NRL letter-to-sound rules (Elovitz et al. 1976, a US government work), numbers read out, `[ARPAbet]` brackets for names; phoneme durations from Klatt-style tables with punctuation pauses; the 15 Oculus/MPEG-4 visemes (diphthongs split in two, /h/ pre-shaping the next vowel); Cohen-Massaro dominance-function coarticulation (lip closures dominate, tongue visemes are weak so vowels show through); a viseme-to-facial-action table onto ARKit names (`jawOpen`, `mouthClose`, `mouthFunnel`, `mouthPucker`, `mouthStretch_L/R`, ...).
- `analyse_voice` reduces PCM to a 100 Hz loudness and brightness envelope (Hann-windowed RMS normalised between the 10th and 95th percentile, first-difference energy share). With text and a recording, phrases are warped onto voiced segments (one to one when the counts match, otherwise speech time is spread over the voiced time) and the mouth closes in silences. A recording alone drives open vowels, fricatives and closures.
- A `LipSync` component plays a line on a character: it finds every descendant mesh with mouth targets (or Oculus/Ready Player Me `viseme_*` targets, which are then driven directly), optionally turns a jaw joint, smooths each weight and blends over the Animator's output by `weight`, without compounding and without touching targets it does not own (blinks, brows). It runs last in `AnimationSystem::update`. Luau `entity:speak`, `stop_speaking`, `is_speaking`, `speech`; graph nodes Speak Line and Stop Speaking.

**Consequences:**
- Any character with ARKit or viseme blend shapes speaks typed dialogue with no authoring, and recorded lines align without manual keys.
- English only; letter-to-sound rules miss some irregular words (the dictionary covers the most common ones). Alignment uses loudness, not phoneme recognition, so a line read much faster in one place than another is aligned per phrase, not per syllable.
- Talking faces change morph weights every frame, so their CPU morphing and upload (ADR-0076) run every frame while speaking.

### ADR-0348: Ready-made particle effects library

**Status:** Accepted (2026-12-18).

**Context:** Unity ships sample effect packs, Unreal ships Niagara templates and emitter presets (Fountain, Simple Sprite Burst, Hanging Particulates), and Godot users rely on community libraries. Victus had every particle feature but no starting point: a beginner adding `ParticleEmitter` got a white cone of dots and had to discover gradients, buoyancy, prewarm and additive HDR by trial. The editor's Create menu had no effects at all.

**Decision:** `particles::create_effect(scene, id, parent, position)` (engine/particles/effects.hpp) builds one of 20 tuned, layered effects from ordinary components (no hidden runtime type), grouped Fire (fire, torch, embers), Smoke (smoke column, steam, ground mist), Impact (sparks, explosion, impact dust, blood), Weather (rain, snow, falling leaves), Ambient (dust motes, fireflies, fountain) and Magic (magic swirl, portal, healing aura, confetti). Each is a root entity named after the preset with child emitters, force fields (ADR-0346) and lights; fire carries flickering particle lights (ADR-0347) and a steady glow light, the explosion a light flash. Smoke, dust and mist layers are lit alpha (ADR-0214) so they take the scene's light; cores are additive HDR so bloom makes them glow. Looping effects prewarm. The same list feeds the editor (Create > World and Effects > Particle Effects, grouped by category with tooltips, one undo step; and "Entity: Add Effect: ..." in the command palette) and scripts (`scene.effect(id, {position, parent, lifetime})`, script API 1.2): one-shot effects get a `Lifetime` of `effect_duration` (longest delay + duration + lifetime) so they clean themselves up.

**Consequences:** Every effect is editable afterwards because it is just components; presets are code, so changing a preset does not alter effects already placed in scenes. Limits: the built-in soft disc is the only particle texture (no flipbook smoke or flame sheets ship yet, so flames are built from many overlapping additive discs and smoke from soft lit puffs); rain and blood use CPU collision (one raycast per particle per update, ADR-0306); confetti and leaves use mesh particles whose material is shared, so confetti uses one emitter per colour.

### ADR-0347: Particle lights

**Status:** Accepted (2026-12-18).

**Context:** Unity's Lights module and Niagara's Light Renderer let a share of particles carry real lights (sparks lighting a floor, flickering fire, fireflies lighting grass). Victus fire relied on a separate static point light, which does not flicker or move with the flames, and sparks lit nothing.

**Decision:** Emitter fields `lights` (share 0..1 of particles), `light_max` (per emitter, at most `kMaxEmitterLights` = 32), `light_range`, `light_intensity`, `light_particle_color` / `light_color` and `light_size_range`. The CPU path picks carriers by a hash of each particle's birth number, so a particle keeps its light for its whole life and the selection does not shimmer; carriers are scanned oldest first. A light's intensity is scaled by the particle's alpha, so it fades in and out with the particle. `EmitterView::lights` hands them to the scene extraction, which keeps the 64 nearest to the camera each frame and submits them as unshadowed point lights through the normal clustered light path (`ExtractStats::particle_lights`).

**Consequences:** Flicker and moving light come from simulation, not scripts. Limits: CPU emitters only (GPU particle state is not read back); particle lights do not cast shadows, do not affect baked lighting or lit particles (ADR-0214 applies sun and ambient only), and beyond 64 per frame the farthest are dropped without fading.

### ADR-0346: Particle force fields, start delay, prewarm, emission over distance, inherited velocity, new shapes and random tint

**Status:** Accepted (2026-12-18).

**Context:** Comparing the particle system feature by feature with Unity's Particle System (Shape module, Inherit Velocity, Emission Rate over Distance, Start Delay, Prewarm, Start Color "random between two colours", Particle System Force Field), Unreal Niagara (Point Attraction Force, Vortex Velocity, Wind Force, Inherit Velocity, Spawn per Unit) and Godot 4 (GPUParticlesAttractor sphere/box/vector field, preprocess, emission shapes ring/points) left gaps that every common effect hits: smoke and rain that start empty when a level loads, dust that cannot follow a running character, no swirl around a portal or pull into a vacuum, no shockwave ring, no strip of sparks along a cable, and every spark in an emitter the same colour.

**Decision:**
- `ParticleForceField` (Effects): an entity component with `kind` attract (towards its centre; negative strength repels), vortex (swirl about the entity's up axis, plus `pull` towards the axis) or wind (along the entity's up axis), `strength` in m/s^2, `radius` (0 = everywhere) and linear `falloff`. The system gathers up to `kMaxForceFields` = 8 enabled fields once per update in scene order; every emitter with `force_fields` (default on) adds their world-space acceleration to gravity and turbulence on both paths. Local-space emitters evaluate the field at the particle's world position and rotate the result back into emitter space. The same `force_field_acceleration` runs in `particle_sim.comp` (uniform arrays of 8; uniforms grow from 816 to 1248 bytes).
- `start_delay` holds a cycle's emission after play; `prewarm` (looping emitters) runs one cycle, or the longest lifetime for endless emitters, in 1/20 s steps before the first frame and skips the delay; its sub-emitter events are discarded.
- `rate_over_distance` spawns per metre the emitter moved (Unity's Rate over Distance, Niagara's Spawn per Unit); `inherit_velocity` gives new particles a fraction of the emitter's world velocity. Movement is the change of the emitter's world origin between updates; jumps of more than 100 m are teleports and count as no movement. Particles spawned in a moving frame are spread back along the frame's path so trails of dust are even rather than clumped at the end points.
- Shapes Hemisphere, Ring (circle of `radius` in XZ, within `angle` of +Y or radially with `ring_outward`) and Line (along X, length `box.x`).
- `tint_min`/`tint_max`: each particle multiplies its colour by a random mix chosen at birth. The CPU path draws from the emitter's RNG only when the tints differ, so existing emitters keep the exact same random sequence; the GPU path hashes (slot, birth serial) with a PCG hash (`gpu_tint`, mirrored in the shader) because its state has no spare per-particle channel.

**Consequences:** Effects that previously needed scripts (vacuum pulls, swirling portals, gusts through a corridor, dust trails, prewarmed fog) are now component settings. Limits: fields are spheres/infinite only (no box shapes or vector-field textures as in Godot), at most 8 fields per scene affect particles (the nearest are not prioritised; scene order wins), fields do not affect physics bodies or cloth, prewarm cost is paid on the first update (capped at 60 s of simulation), and GPU tints differ from the CPU path's sequence for the same seed.

### ADR-0345: First-person, horror and body-camera templates

**Status:** Accepted (2026-12-18).

**Context:** First-person games (and the P.T.-style horror and body-camera looks people ask for) had no starting point: every template used a third-person or side-on camera, and the first-person Behaviours of ADR-0343 were only reachable from the Roles menu.

**Decision:** Three no-code templates built only from Behaviours: Horror Hallway (an L-shaped hallway with failing lamps, volumetric fog, film grain, a draining flashlight, a key, a Show/Hide scare and a locked door), First-Person Explorer (a sunlit course of steps and ledges with coins and a goal) and Body Cam Night Shift (a rainy yard through a wide, distorted, grainy chest camera with a REC overlay and three pieces of evidence). Pickups use a generous invisible reach on the parent and a small visible prop child, so tiny items are collected by walking up to them. Their sounds are synthesised at creation like the other templates. The New Project page gains a First person filter.

**Consequences:** Each template is covered by a headless play-through test (start, walk, collect, unlock or score, win). Preview pictures were captured on lavapipe; Body Cam's lighting was raised afterwards, so its preview is darker than the game. The figure in Horror is a static silhouette; it does not chase the player.

### ADR-0344: The Behaviours' game for visual scripts: ready-made event nodes and game nodes

**Status:** Accepted (2026-12-18).

**Context:** Visual scripts could react to Behaviour events (damaged, collected, died, game_won...) only through the generic On Event node, which needs the exact event name typed in and gives the payload as one opaque value. They could not add score, win or lose, or hurt and heal through the Health rules (safety time, death, lives), because the script API had no way into the Behaviours' game. Unreal Blueprints and Unity Visual Scripting both ship typed event nodes for their built-in systems; beginners should not need the event reference to make "when I get hurt, shake the screen".

**Decision:**
- Ready-made On Event nodes (`event.damaged`, `event.healed`, `event.died`, `event.collected`, `event.triggered`, `event.score_changed`, `event.game_won`, `event.game_lost`, `event.footstep`, `event.flashlight_empty`) are `CustomEvent` nodes whose fixed event name is kept in `NodeDesc::method`. Their extra output pins read the payload fields of the same name. A node's own `event` config still wins, so old graphs and the generic node are unchanged; the duplicate-handler check uses the resolved name.
- Script API 1.2 (not yet released, so extended in place) gains `game.add_score`, `game.score`, `game.win`, `game.lose`, `entity:hurt(amount [, source])` and `entity:heal(amount [, source])`. They call the same functions the Behaviours use, so a scripted hit respects invulnerability, plays the death action and costs a life.
- Graph nodes: Add Score, Win Game, Lose Game, Hurt, Heal, Score, Health (Game); Capture Mouse, Mouse Movement (Input); Set Light Brightness, Set Light Range, Switch Flashlight (Lighting). The light nodes use `entity:set`, which keeps the fields they do not give.

**Consequences:**
- Ordinary game logic (scoring, winning, damage reactions, light changes) needs no typed names or code.
- Set Light Brightness on a light that has a Flashlight or Light Flicker is overwritten next frame by that behaviour; switch the Flashlight instead.

### ADR-0343: Mouse look capture and a no-code first-person player

**Status:** Accepted (2026-12-18).

**Context:** First-person, horror and body-camera games are among the most requested genres, and none could be made without code: there was no first-person movement Behaviour, and nothing captured the mouse (`Window::set_relative_mouse` existed but was unused), so mouse look stopped at the window edge. Unity's Starter Assets, Unreal's First Person template and Godot's FPS demos all pair a captured cursor with a body that turns on yaw and a camera that pitches. P.T.-style horror also leans on flashlights, flickering lights and scripted reveals.

**Decision:**
- Mouse capture is a request, not a command: a world resource `MouseCapture` holds what Behaviours and scripts want (`set_mouse_capture_by_behaviours`, `set_mouse_capture_by_script`, Luau `input.capture_mouse`), and whether the player suspended it. The host applies it: the standalone player switches relative mouse mode after each tick and only while focused, Escape releases the cursor (and quits as before when it is not captured), and a click recaptures. Studio Play captures only while the game viewport is focused and shows how to release it. Pausing releases the cursor.
- `FirstPersonMovement` drives the character controller (added when missing): WASD relative to the yaw, sprint, crouch (eye height eases down), jump, mouse and right-stick look with sensitivity, invert and pitch limits, head bob, strafe sway (body-cam roll), footstep sounds and a `footstep` event. The body turns on yaw only; the camera is its first Camera child (or grandchild), or the root primary camera, which it then moves to the eyes.
- `Flashlight` toggles a light with the new `flashlight` action (F, gamepad North), optionally drains a battery that flickers when low and sends `flashlight_empty`; `Collectible` kind `battery` recharges it. `LightFlicker` animates a light deterministically (Candle, Broken with cut-outs and a buzz sound, Pulse, Strobe). Trigger actions `show` and `hide` reveal or hide a target's meshes and sprites, for scares.
- New default input actions: `crouch` (C, Left Ctrl, right stick press) and `flashlight`. The Studio's "Make it a..." gains First-Person Player (with an Eyes camera), Flashlight, Flickering Light, Battery and Scare.

**Consequences:**
- First-person and horror templates (and beginners) build on Behaviours alone.
- Crouching lowers the eyes but not the capsule, so a crouched player does not fit under lower gaps. Show and Hide do not switch lights; hiding a sprite sets its alpha to 0 and showing it again restores full alpha (both fixed by ADR-0394).

### ADR-0342: Hello Vix sample, and screenshots rather than pictures on the website

**Status:** Accepted (2026-12-18).

**Context:** 3D Vix (ADR-0341) had no example that played it in the engine, and the sample projects were all full games. The owner asked for a small starter that puts Vix on a ground plane with a camera and light, loops `Idle_Hover` through an animation controller and switches to `Wave` and `Celebrate`. The no-code Trigger's Animate action (ADR-0288) can play a clip on another object, but only when a player touches the trigger, so it needs a player character that this scene does not have. The website said "every picture on this site is a real capture", which a preview of Vix rendered offline would contradict.

**Decision:**
- `samples/hello_vix` is a plain project with no new engine code: one scene (camera, sun, environment, ground plane, Vix with an `Animator` and a `Script`, and a HUD), the controller `assets/anim/vix.vanim` and a short Luau script. The controller's default state `Idle` loops `Idle_Hover`; any-state transitions on the `wave` and `celebrate` triggers cross-fade into the one-shot `Wave` and `Celebrate` states, which go back to `Idle` at `exit_time` 1. The script fires the triggers from the `wave` (1, W) and `celebrate` (2, C) input actions and shows the controller's state on the HUD.
- `scenes/autoplay.vscene` turns on the script's `autoplay` property, which fires the triggers in turn every 3.5 s. The `victus_sample_hello_vix` CTest runs it headless for 840 frames and checks that the status line reads "Waves 2    Celebrations 2". The script counts the states the controller entered, not the triggers it fired, so the test fails if the controller never plays the clips.
- Projects load assets only from their own `assets/` folder, so the sample keeps a copy of `victus_vix.glb`. `tools/library/vix_model.py` writes both copies, and `--check` and `--validate` (in CI) fail when they differ.
- The sample ships in release archives with the other samples, and the Studio launcher lists it, because it lists every project in the samples folder.
- The website's home page gets a Meet Vix section showing the offline preview, captioned as an offline render and not an engine capture. Its footers now say "every screenshot" is a real capture and call Vix's portraits artwork.

**Consequences:**
- The CTest is the first check that the engine imports and plays the node-animated Vix GLB. It runs only in builds with graphics and tools, like the other sample tests.
- Changing Vix means rerunning `vix_model.py`, which updates the sample too; CI catches a stale copy.
- The 3D Vix on the website is not an engine capture yet. Swap it for a `victus run --screenshot` of Hello Vix once one is taken.

### ADR-0341: Vix ships as a node-animated 3D library character generated in Python

**Status:** Accepted (2026-12-18).

**Context:** Vix existed only as 2D SVG (ADR-0340). The owner asked for Vix as a real 3D, animated asset that the engine ships, following the VICTUS Library conventions (ADR-0279, ADR-0283): CC0, generated by a script in `tools/library`, metadata in `extras.victus` and `catalogue.json`, a preview PNG. The props are modelled with Blender, which is not available on the build machine or in CI, and Vix is a soft, curved character rather than a hard-surface prop.

**Decision:**
- `tools/library/vix_model.py` builds Vix with numpy and writes `library/characters/victus_vix.glb` with the deterministic glTF writer the animation packs use (`tools/characters/gltf.py`). No Blender, no other dependencies. The shell is the 2D outline from `tools/brand/vix.py` turned on a lathe, and the fins are the mark's polygons extruded with a chamfer, so the 3D and 2D Vix cannot drift apart.
- Node animation, no skin: `Body`, `Eye`, both fins, `Antenna`, `Antenna_Tip`, both hands, four chest lights and `Plume` are separate nodes pivoted where they move. Ten clips (Idle_Hover, Happy_Bounce, Wave, Thinking, Celebrate, Sad_Droop, Error_Shake, Fly_Forward, Turn_Left, Turn_Right) are baked at 30 fps with linear keys on translation, rotation and scale of every animated node, so blending between clips never leaves a channel behind. Looping clips end on exactly their first key; turns end turned and record `rootYaw`, as the locomotion pack's turns do; `Fly_Forward` is in place with `rootMotion`.
- Nine PBR materials on the brand palette, using only extensions the importer reads: `KHR_materials_clearcoat` on the shell, visor and fins and `KHR_materials_emissive_strength` on the eye, lights, antenna tip and the flame, whose gradient is the only texture.
- The asset is a `model` in the Characters category with id `victus_vix`, outside the `victus_prop_` prefix, so the prop texture and triangle tests do not apply to it.
- Previews are rendered by `tools/library/vix_preview.py`, a small numpy rasteriser (shadow map, GGX with clearcoat, bloom), since there is no Blender to render them.
- `vix_model.py --validate` checks the committed GLB (glTF structure, accessor bounds, animation channel targets, loop seams) and runs the Khronos glTF-Validator when Node has it installed; CI runs it in the character-pipeline job. `--check` compares a rebuild byte for byte, which holds for a fixed numpy version.

**Consequences:**
- Vix can be dropped into any scene and played with an Animator; the same GLB feeds the Asset Store listing and the brand docs ([Brand](BRAND.md#3d-vix)).
- Changing Vix's outline or palette in the brand scripts and rerunning the generator updates the 3D model too.
- The 3D Vix has no Ink outline; it relies on lighting. No C++ test covers it yet; the Python validation in CI is the guard.
### ADR-0306: CPU particle collision through a pluggable collider
**Status:** Accepted (2026-12-18).
**Context:** CPU emitters passed through everything; only GPU emitters collided, and only with what the camera saw (depth buffer, ADR-0097). Sparks, rain, debris and shell casings need to land on the level, and sub-emitters could not react to impacts (ADR-0108 listed "no collision trigger"). Unity's particle Collision module offers World mode (raycasts against scene colliders), bounce, dampen, lifetime loss and "kill on collision", plus a Collision sub-emitter trigger; Godot's CPUParticles3D has no collision at all, and its GPU particles use separate collision shapes or heightfields. The particles module (layer 4) must not depend on physics (also layer 4).
**Decision:**
- `ParticleSettings::collider` / `ParticleSystem::set_collider` take a `ParticleCollider` (`bool(from, to, ParticleHit&)`, world space). The particle module stays physics-free; `runtime::physics_particle_collider(PhysicsWorld&)` adapts Jolt raycasts (triggers excluded) and the player, Studio Play sessions, Studio network clients and `victus run` install it.
- CPU emitters with `collision` on test each particle's step segment (point particles, local-space emitters through the entity transform). On a hit the particle is placed 1 mm off the surface, the normal velocity is reflected by `bounce` and the tangential velocity scaled by `1 - friction` (the same fields as the GPU path).
- New fields `collision_kill` (die on first contact) and `collision_life_loss` (fraction of the lifetime lost per contact); new `SubEmitterTrigger::Collision` bursts the sub-emitter at the contact point. Death sub-emitters also fire for particles killed by contact.
- `ParticleStats::collision_queries` and `collisions` count collider calls and contacts each update.
- The collider is called from the particle jobs, so it must be thread safe; particles update in PostUpdate after the physics step, when Jolt narrow-phase queries may run concurrently.
**Consequences:** existing CPU emitters with `collision` already on (previously ignored) now collide in the player. Cost is one raycast per moving colliding particle per update, including resting particles pressed into the ground by gravity, so large colliding emitters cost proportionally; no performance measurement was made. Particles have no radius, each step reacts to one surface (fast particles in corners can slip through a second surface for one frame), collision is 3D only (no 2D physics collider) and GPU emitters keep depth-buffer collision.

### ADR-0340: Keep the VICTUS name and complete the brand around Vix

**Status:** Accepted (2026-12-18).

**Context:** The owner asked whether VICTUS is a good name and for a finished identity: a mascot on the level of Godot's robot and a logo on par with Unreal and Unity. The mark and wordmark existed ([Brand](BRAND.md)), but Vix used its own colours, had one pose and no small version, and there were no lockups, splash or README artwork. "Victus" is also a registered HP mark for gaming computers, and in Canada HP's registration includes game software.

**Decision:**
- Keep the name VICTUS, and write "VICTUS Engine" wherever the name stands alone (repository description, website title, store pages, package names). [Naming](NAMING.md) compares about 220 engine names, scores VICTUS and checks 14 alternatives; none was clearly better. If the owner renames, do it before the first tagged release, to a coined V-name (Vixel fits best) after a lawyer's clearance search, so the mark and Vix survive.
- Keep the mark exactly as it is (51 by 39 grid, steps, slab and depth face); add a stacked logo and Vix lockups instead of a new logo.
- Redraw Vix on the brand palette (Paper shell, Ink outline and visor, Ember fins from the mark itself, orange plume), with one extra colour, Signal cyan, for the eye only. Vix is generated by `tools/brand/vix.py` as clean SVG with no fonts or external images: front, three-quarter and side views, six expressions and poses, and a simplified small variant for 16 to 64 px.
- Character sheet, do and don't sheet, lockups, Studio splash and README hero are generated by `tools/brand/sheets.py`, which also renders the PNGs in `assets/brand/png/`.

**Consequences:**
- Every brand image can be rebuilt from two scripts; colour changes are made once in the palette.
- The Studio splash is artwork only; the editor still shows its current splash until it is wired in.
- The HP collision remains a known risk, documented in [Naming](NAMING.md); the name has to be revisited before any commercial use of it.

### ADR-0321: Clip markers and animation events

**Status:** Accepted (2026-12-18).

**Context:** Nothing in the engine could say "the left foot lands now" or "the sword hits now". Scripts had only the normalized time of the current state, so footstep sounds, hit frames and effects were timed by hand and drifted when a blend space changed the cycle length. The roadmap's animation depth item asks for footstep markers on clips, and marker-based sync (ADR-0322) needs markers to exist first.

**Decision:**
- `Clip::markers` (`ClipMarker{name, time}` in seconds), checked by `validate`, and carried over by retargeting.
- A controller's top-level `"markers"` adds markers by clip name, normalized (`at`) or in seconds (`time`). They apply wherever the controller or its layers play that clip; layers cannot declare their own.
- Each update, each Animator records the markers its playback passed as `AnimationEvent{name, clip, state, layer, weight, time}`. They are read with `AnimationSystem::events` and Luau `entity:anim_events()`, and counted in `AnimationStats::events`.
- Crossings are tested on the unwrapped normalized time between the previous and the new playback position:
  - A state or clip that has just started includes its start point. On a loop, the end is the wrap point, not the start.
  - Backward playback is mirrored.
  - One update fires each marker at most once.
- Every playing state fires events: the current one, the one fading out, and a state entered by a transition this update at its entry point. `weight` is the state's cross-fade weight times the layer weight.
- A blend space fires only its highest-weight clip's markers.
- A marker name fires at most once per layer per update (the highest weight wins), and each Animator keeps at most 64 events per update.
- Paused animators fire nothing. LOD-skipped animators report no events, and the update that catches up fires what it passed.

**Consequences:**
- Footsteps, hits and effects can follow the animation exactly, at any playback rate or blend.
- Leader-only blend spaces mean markers on the non-leading clips of a blend never fire. Locomotion blends should name their markers the same on every clip.
- The once-per-name rule merges two genuinely different same-named markers that fall in one update. That only happens at very high playback rates or with very long frames.
- The cooked model format and the glTF and FBX importers do not carry markers yet, so imported clips get markers from controllers only.
- Luau gains `entity:anim_events`. It was added to API 1.2 in place: no release has shipped 1.2 yet, as with earlier 1.x additions.

### ADR-0320: Headless animation tests and end-to-end clip pipeline tests

**Status:** Accepted (2026-12-18).

**Context:** `victus_animation_tests` was built only with graphics on, so the headless CI job never ran any animation test. Nothing tested the shipped clips themselves: the 41 clips on each starter character, the 302 library clips, the starter `.vanim` controller driving them, retargeting onto Orion or root motion on real data. An audit with such tests found one broken clip: `Terminal_Type_Loop` popped its head 6 degrees at the loop wrap, because the pack's base pose did not key `head.yaw` back to 0.

**Decision:**
- The animation suite builds in every configuration. Only the foot placement tests, which need physics and the runtime, stay graphics-only. Headless builds compile cgltf into a small `victus_cgltf` library for the tests.
- `clip_pipeline_tests.cpp` loads the committed GLBs with cgltf the way the importer does (translation, rotation, scale and morph-weight channels; the `extras.victus.clips` metadata). It checks that:
  - every clip is valid, has the length and loop flag its metadata says, and every looping clip ends where it starts (within 1 degree and 5 mm);
  - every starter clip plays, loops or holds its last frame;
  - the starter controller from `characters.cpp` blends Idle, Walk and Run by speed, goes through Jump, Fall and Land, plays Interact and drives the Face layer;
  - library packs retarget onto Orion (clips whose names Orion already has are skipped);
  - root motion on the library clip with the most hip travel moves the entity by that distance and keeps the hips in place.
- `Terminal_Type_Loop` keys `head.yaw` to 0 in its base pose. Only the interaction pack GLB is rebuilt.

**Consequences:**
- Headless CI now runs the animation tests (81 cases), so animation regressions show up without a GPU.
- The tests read about 100 MB of GLBs and run in well under a second on the build machine.
- `build_library.py --check` reports all five packs as out of date even before this change, with numpy 2.5 on Linux, so the byte-exact check depends on the numpy and platform floating-point build. Only the pack whose source changed was rebuilt and committed.
### ADR-0305: Parallel gameplay systems by declared access

**Status:** Accepted (2026-12-18).

**Context:** The gameplay scheduler (ADR-0165) runs every system of a phase one after another on the main thread. The player already owns a worker pool for physics, visibility and asset decoding, and the ECS has parallel iteration within one query (`par_each`), but independent systems (say, an AI tick and a particle update) could not use spare cores at the same time. The ECS query cache was also filled in lazily without a lock, so two systems querying at once would race.

**Decision:**
- `SystemOptions` gains `parallel`, `reads` and `writes`. Keys are free-form names (components, resources, subsystems); `*` means everything. Two systems conflict when one writes a key the other reads or writes.
- After the topological order is built, each phase is grouped into batches. A parallel system joins the current batch when the batch is parallel and the system neither conflicts with nor has an `after`/`before` constraint with any member; otherwise it starts a new batch. Non-parallel systems are always alone in a batch, so a system that declares nothing runs exactly as before, in the same order.
- `Simulation::jobs` (null by default; the player sets its worker pool) runs a batch with two or more due systems on the pool, the first member on the calling thread; batches run in order and wait for each other. Without a pool, or with no workers, everything runs in order on the calling thread. Interval bookkeeping (`passes`, `pending_dt`, `runs`) stays on the calling thread, so intervals behave the same either way. `schedule_batches(phase)` exposes the grouping and `parallel_batches()` counts batches run on workers.
- `ecs::World::match` takes a mutex and `iterating_` is atomic, so queries from parallel systems are safe while no structural change runs. A batch that changed the world's structural version or entity count is reported in `schedule_diagnostics()`, naming its members.

**Consequences:**
- Game modules and engine systems can opt in one at a time; a test shows a parallel run is bit-identical to a sequential one when writes are disjoint, and that batch members really overlap.
- Correctness depends on accurate declarations: an undeclared shared write is a data race the scheduler cannot see. The structural-change check runs after the batch, so it reports the misuse but cannot prevent the race. No built-in system is marked parallel yet, each needs its access audited first, and no speed-up is claimed without measurements. Native plugins (C ABI, `victus.systems.1`) and Luau systems cannot opt in.

### ADR-0304: Curved roads for traffic

**Status:** Accepted (2026-12-18).

**Context:** Roads in `.vroads` (ADR-0167) were straight lines between nodes; only junction connectors curved. City layouts with bends, ring roads and on-ramps needed many short straight roads with fake two-road junctions between them, and cars took those kinks at full speed.

**Decision:**
- `Road.shape` (JSON `"shape": [[x, y, z], ...]`, written only when set) lists points the centre line passes through. `road_centerline` samples a centripetal Catmull-Rom curve (alpha 0.5, mirrored end points) through node a, the shape points and node b every `LaneGraphSettings::curve_spacing` (2 m). Centripetal parametrisation does not loop or overshoot between unevenly spaced points. Straight roads keep the old two-point lanes, so existing networks build identical graphs.
- Driving lanes of a curved road are the centre line trimmed by each end's clearance, offset along the local normal. All lanes of a direction take the trimmed centre-line distances as their `distance`, so neighbours share their length and a lane change keeps the position along the road (ADR-0289). The cost is that on a bend a car on the outer lane covers slightly more ground than its speed says, and one on the inner lane slightly less.
- Each lane lists `bends`: sample points where the bend radius (taken over about one sample spacing either side) caps speed below the limit at 3 m/s² lateral acceleration. Agents cap their desired speed so they reach each bend ahead on the current or next lane at its speed, and when they are already too fast they also brake at the constant deceleration that gets there. The free-flow time used by congestion-aware routing (ADR-0303) includes the bends.
- Junction connectors take their end tangents from the joined lanes' end segments rather than their chords, so they join curved roads smoothly. The incident direction of a curved road at a node is its tangent there.
- `validate` refuses shape points that are not finite, more than 1024 points, and bends whose radius is below half the road's width (the inner lanes would fold over).

**Consequences:**
- Networks can model bends, ring roads and ramps with real speed behaviour. Every existing straight network builds and drives as before (existing traffic tests unchanged).
- No banking, no superelevation, and heights interpolate along the curve (no terrain conformance); there is still no Studio road editor, so shapes are authored in the file. Bend speeds use one lateral acceleration for every car.

### ADR-0303: Congestion-aware routing for traffic

**Status:** Accepted (2026-12-18).

**Context:** Routed cars (ADR-0291) took the shortest way by distance, so they joined any queue on it, ignored speed limits and lights, and a broken-down car (ADR-0290) on a main road sent every routed car into the jam. The roadmap's city-scale item lists congestion-aware routing as open.

**Decision:**
- `TrafficAgent.avoid_traffic` (default on) makes a routed car pick, each time it enters a lane, the next lane on the quickest way by estimated travel time; off keeps the shortest-distance choice.
- Free-flow time per lane: length over the speed limit, plus on a signalled connector the mean red wait `red^2 / (2 * cycle)`.
- Every `kCongestionRefresh` (2 s) the per-lane delay is re-estimated from the agents on it: 2 s per stopped car (the saturation headway), the extra time of cars moving below the limit over the share of the lane they fill, and, while cars are stopped, the time since a car last left the lane beyond its red time (a blocked lane); arrived and disabled cars are not counted, and the estimate is smoothed (factor 0.5) so it decays when a jam clears. A lane is congested when its delay is over max(5 s, half its free time); `TrafficStats.congested_lanes` counts them.
- Per-goal route tables with time as the cost are cached and dropped on each refresh; distance tables stay as before. `route_next_fastest`, `route_time` and `lane_travel_time` expose the choice and its costs.

**Consequences:**
- Routed cars drive around blocked or queued roads and come back once they clear, which the new test checks with a broken-down truck and a detour.
- Existing routed cars now choose by time; scenes that relied on shortest-distance routes need `avoid_traffic = false`.
- The estimate is a heuristic from the cars present now, not a prediction: there is no route reservation, no driver memory, and many cars can switch to the same detour at once (they spread only as the detour itself fills).

### ADR-0302: Device-aware asset budgets and memory-aware world streaming with prefetch

**Status:** Accepted (2026-12-18).

**Context:** Issue #5 asked for a mobile-first visibility and world residency system. The audit ([VISIBILITY_AND_RESIDENCY.md](VISIBILITY_AND_RESIDENCY.md)) found frustum and Hi-Z occlusion culling, mesh LOD with hysteresis and cross-fade, asynchronous loading, a residency budget with idle-LRU eviction and mip streaming, cell streaming and simulation LOD already on `main`. Three things were missing: the residency budget was off unless a project set it, so phones kept every asset they had drawn; the world streamer loaded the same cells whether or not the cache was over its budget; and cells loaded only once a source was inside their radius, so fast sources reached cells still reading.

**Decision:**
- `rendering.asset_budget_mb` accepts -1, "auto", the new default. The player resolves it with `render::residency_policy(DeviceProfile, tier)`: on phones a sixth of system RAM, clamped to 256-1536 MB in 64 MB steps (512 MB when RAM is unknown, three quarters at the Low tier), with texture mip streaming on; on desktop no budget and streaming as the project says. An explicit 0 (unlimited) is now written to `victus.project`, so it survives a save.
- `world::residency_pressure(resident, budget, over_budget)` is 0 below 85 % of the budget, rises linearly to 1 at the budget, and is 1 when the cache reports every candidate was in recent use. The player sets it on the streamer each frame.
- `WorldStreamer::set_pressure(p)`: every load radius is multiplied by `1 - p * (1 - pressure_min_scale)` (default 0.5) and prefetch is off while `p > 0`. A cell whose bounds contain a source is always wanted and kept. `StreamerStats` gains `pressure`, `prefetching` and `pressure_unloads`.
- `StreamingSource` gains `velocity`. `gather_sources(scene, fallback, dt, fallback_velocity)` estimates it for StreamingSource entities from their position at the previous call (runtime `last`/`seen`, not saved); the player passes the camera's motion for the fallback and resets it on a level change. A source also wants the cells within its load radius of `position + velocity * prefetch_seconds` (default 2 s, the offset capped at twice the load radius); they rank after every cell wanted now (priority `1 + d / r`) and are kept while predicted.

**Consequences:**
- Phone builds get a memory cap and texture streaming without per-game tuning; desktop runs are unchanged. Projects saved before with the default 0 had no key and now load as auto, which is the intended change for phones and a no-op on desktop.
- Under memory pressure the world shrinks around the player instead of growing past the budget; unloaded cells keep their state (ADR-0090), and the player's own cell never unloads, so triggers and scripted sequences there keep running.
- The budgets are conservative estimates, not measured on phones. The pressure signal covers cache-owned textures and models only, and prefetch predicts a straight line, so a source that turns sharply prefetches cells it will not reach (they unload once out of radius plus margin).

### ADR-0301: `victus check` reports missing and untranslated localization keys

**Context:** A misspelt `UiText` key or `loc.text("...")` key fails silently (the fallback text or the key itself is shown), and a locale table that lags behind the default one shows the default language in places nobody notices until a player reports it. KNOWN_LIMITATIONS listed "no string extraction".

- `script::localization_references(source)` lists the string-literal first arguments of `loc.text`, `loc.plural`, `loc.ordinal` and `:set_text_key` (shared scanner with `scene_references`). Computed keys are skipped, as is `loc.has`, which asks whether a key exists.
- `StringTable::message_keys()` lists a table's messages, with plural forms grouped under their base key (`coins.one` + `coins.other` -> `coins`; a form suffix counts only when the `.other` form exists). `has_message(key)` is true for a plain key or a plural with an `.other` form.
- `validate_project` (`victus check`, the Problems panel) loads the project's tables like the player does, then: tables that do not parse are errors (new category `localization`); every key used by a `UiText` (in scenes and prefabs, attached to the entity) or a script literal that the default locale's table lacks is a warning; for each other locale, one warning lists how many of the default table's messages it lacks and the first five. Projects without string tables are not checked.

**Consequences:**
- Typos in keys and untranslated strings show up in the Problems panel and CI without running the game.
- Keys built at run time (`loc.text("item." .. id)`) are not checked; unused keys in a table are not reported; there is still no translation editor.

### ADR-0300: Pedestrians wait for the walk phase at signalled junctions

**Context:** ADR-0293 pedestrians cross when no car is on or near the crossing. At a signalled junction that meant stepping out during the approach's green whenever a gap appeared, so cars accelerating from the stop line braked hard for them, and a queue of cars at red (stopped, so not "moving towards") did not hold a pedestrian back from walking in front of cars about to go.

- Every crossing is 2 m into a road from its junction, just past the stop line of that road's inbound lane. `procgen::crossing_signals(city, graph)` finds, per crossing, the driving lane that ends within 8 m of it heading towards it into a signalled connector, and stores that connector's signal and phase. It runs once per traffic graph (cached in `CityWorld`).
- `walk_time_left(graph, cs, t)` uses the same split-phase timing as `LaneGraph::light`: 0 during the approach's green and amber, otherwise the seconds until its next green; infinite without a signal.
- A waiting pedestrian starts only when the walk time left covers the road width at its walking speed plus 1 s, and the ADR-0293 gap test also passes (cars turning in from other approaches). The give-up time at a light is the longer of 20 s and the signal cycle plus 5 s, so walkers do not abandon a crossing just before their phase. `CityStats` reports `signal_crossings` and `waiting_for_light`.

**Consequences:**
- Junction crossings follow the lights and cars leaving the stop line are no longer cut off; crossings at unsignalled junctions behave as before.
- There is no exclusive pedestrian phase or pedestrian signal head; turning cars from other approaches still rely on the obstacle braking.

### ADR-0299: Per-field Apply for prefab overrides

**Context:** ADR-0297 made Revert per field, but Apply... still wrote the instance's whole component into the prefab. Applying a tuned lamp intensity also pushed that instance's custom range into every other instance, which is the opposite of what a field-level override list suggests.

- `scene::apply_override(scene, e, component, level, load, field = {})`: with a field, every level from the outermost down to `level` gets only that field set in its copy of the component (a level that does not have the component gets the instance's whole component, with entity references remapped as before). Field overrides of that field are dropped at the outer levels and, when `level` is not the innermost, recorded at `level` as a field override of the next level unless a whole-component override already decides there. In the scene only that field's override is removed.
- A whole-component override at an outer level is kept: the applied value is written into that level too, so the result is the same, and its other fields stay that level's decision.
- `Editor::apply_prefab_override` forwards the field (undo label "Apply field"); the Overrides list passes the row's field.

**Consequences:**
- Revert and Apply now act on exactly what a row shows.
- Like component applies, a field value that references other entities of the instance can only go to the outermost prefab.

### ADR-0298: Trigger events name who set them off

**Context:** A Trigger fires for the player or any tagged entity that walks into it, but its `triggered` and `talked` events had an empty payload. A script reacting to a pressure plate could not tell which player (in multiplayer) or which crate stepped on it without repeating the overlap test itself.

- Both events now carry `by` (the entity's UUID string, which `scene.find_id` resolves) and `by_name`. The payload is an object as before, so `on_event` handlers that ignore it are unchanged; when no entity is known (none today) the fields are absent.
- The UUID string matches what `spawned` and `fired` use for `entity`, so scripts handle every behaviour event the same way.

**Consequences:**
- Per-player triggers, "who opened the door" messages and crate-on-plate puzzles work without extra script code.
- Visual graphs get the fields through the On Event node's `payload` pin; there is no dedicated "triggering entity" output pin yet.

### ADR-0297: Per-field Revert for prefab overrides

**Context:** ADR-0292 stores overrides per top-level field, but Studio could still only revert a whole component: undoing a lamp's dimmed intensity also threw away its custom range, and nothing in the component sections showed which values were the instance's own.

- `Editor::revert_prefab_override(e, component, field = {})` passes the field to `scene::remove_override`; with a field only that field's override goes and the instance update takes it from the prefab, other fields keep their values. Undo records "Revert field".
- The Overrides list shows one row per whole-component or field override, each with its own Revert. Apply... still writes the whole component (applying one field into a prefab level is a separate change to `apply_override`).
- In the reflected component sections, an overridden field gets a 3-pixel accent bar at the window's left edge, a tooltip and a right-click menu "Revert to Prefab" ("Revert Component to Prefab" for a whole-component override). The choice is deferred to after the inspector frame so a pending drag edit is recorded first. The override list comes from the prefab-levels cache the Prefab section refreshes, so no prefab is loaded per field per frame.

**Consequences:**
- Instances can be cleaned up one value at a time, the common case when tuning a prefab.
- Hand-written inspector sections (Transform, Light, Camera, MeshRenderer and others that are not schema-driven) show no per-field marker; their field overrides are still listed and revertible in the Overrides section.

### ADR-0296: Keyed UiText chooses its plural form

**Context:** After ADR-0286 and ADR-0294 a HUD counter ("3 coins", "2nd place") still needed a script calling `loc.plural` and `set_text` every time the number changed, and the result was literal text that did not follow a locale switch. No-code projects could not show grammatical counts at all.

- `UiTextComponent` gains `plural` (`none`, `cardinal`, `ordinal`; default `none`, so existing scenes are unchanged) and `count` (float). With a key and a plural mode, the draw list shows `Localization::find_plural(key, count, type)` with `{count}` filled; without a plural mode it behaves as before. A missing key still shows `text`.
- `{count}` is the shortest fixed-notation decimal that reads back as the same float (`3`, `2.5`, `1000000`, never `1e+06`), matching what players expect on a HUD.
- `gameui::shown_text(text, loc)` is the one function used by drawing and by the new `entity:shown_text()`; `entity:set_text_count(n, kind?)` sets the count and turns on cardinal mode unless a mode is already set. Script API 1.2 is extended in place (no release has shipped it).

**Consequences:**
- Counters stay keyed, so they follow `loc.set_locale` and hot reload, and a visual graph or Behaviour can drive them by setting one number.
- Only `{count}` is filled; other placeholders in a keyed text stay literal and still need `loc.text`.

### ADR-0295: `victus check` reports joints the engine will never create

**Context:** a 3D joint is only built between physics bodies: its own entity and, when `connected` is set, the other entity both need a Collider, and at least one must be dynamic. Otherwise the physics world skips it every frame without a message. A game (Mary) hinged ten doors to empty marker entities; the scene loaded, the doors had motors and scripts, and none of them ever swung. `joint_state().valid` was the only clue.

- `player::validate_project` (and so `victus check` and the export gate) checks every `Joint` and `Joint2D`: an error when its own entity has no Collider (Collider2D in 2D; a CharacterController does not count), when `connected` names an entity that does not exist, or names one with no collider; a warning when neither body is dynamic.
- The messages say the joint "is never created" and the fix: clear `connected` to attach to the world, or give the connected entity a collider.

**Consequences:**
- The silent case becomes a load-time error with the entity named. No run-time behaviour changes.
- Joints whose connected body is added later by a script are reported as errors; such a scene should author the body.

### ADR-0294: CLDR ordinal rules for localized text

**Context:** ADR-0286 gave counts the right grammar but left ordinals out. Race positions, leaderboard ranks, floor numbers and "3rd attempt" messages still needed English-only `n % 10` code in scripts, which is wrong in French (only 1 is special), Italian (8, 11, 80, 800 are special), Welsh, Swedish and the Indic languages.

- `victus::gameui::ordinal_category(locale, n)` implements the CLDR 44 ordinal rules in code for the languages that have more than `other`: English; one-at-1 (French, Filipino, Irish, Armenian, Lao, Malay, Romanian, Vietnamese); Hungarian; Italian/Sardinian/Sicilian; Swedish; Catalan; Welsh; Georgian; Kazakh; Macedonian; Albanian; Azerbaijani; Belarusian; Ukrainian; Turkmen; Hindi/Gujarati; Bengali/Assamese; Marathi; Nepali; Odia; Scottish Gaelic. Every other language, and any non-integer or non-finite number, is `other`, which is CLDR's ordinal rule for German, Russian, Spanish, Japanese and most languages (unlike cardinals, unknown languages do not use the English rule).
- `plural_category(locale, n, PluralType)` and `Localization::find_plural(key, n, PluralType)` select cardinal or ordinal; the lookup order (`=<n>`, category, `other`, key; current then fallback locale) is unchanged, so one form object serves both.
- Luau gains `loc.ordinal(key, n, params?)` and `loc.ordinal_category(n, locale?)`. Script API 1.2 is extended in place (no release has shipped it).

**Consequences:**
- "1st/2nd/3rd" and "1er/2e" read correctly without ICU or script arithmetic.
- Plural ranges, ordinal gender (Spanish 1.º/1.ª) and spelled-out ordinals ("first") are not covered; a project uses separate keys for those.

### ADR-0293: Pedestrians cross at zebra crossings

**Status:** Accepted (2026-12-17).

**Context:** The procedural city (ADR-0202) painted zebra crossings at every junction, but pedestrians only walked loops around their own block and cars never met them. The lane graph's junction clearance also ended inside the stripes, so cars waiting at a red light stood on the crossing.

**Decision:**
- `generate_city` records a `Crosswalk` where each pair of stripes is painted, 2 m into each road segment between two blocks. A crosswalk is a four-point path: the loop point of one block (`WalkLoop::nearest`), the kerb, the far kerb and the other block's loop point. `City::loop_crossings` indexes them per walking loop.
- A pedestrian passing a crossing end on its loop takes it with probability `cross_chance` (City and Pedestrian, default 0.3), decided by a hash of its id and a decision counter, so runs are deterministic. It walks to the kerb and waits until no traffic agent is within 3 m of the road part or moving (over 0.5 m/s) closer than max(8 m, 4 s of travel). Then it commits and crosses, and on the far side joins the other loop, walking either way. After 20 s without a gap it walks on.
- Each pedestrian carries a `TrafficObstacle` (radius 0.5 m) that is enabled only while it is on the road, so cars stop for it through ADR-0290's obstacle handling.
- The city builds its lane graph with `intersection_radius` = half the widest road + 4 m, so lanes end before the stripes.
- `CityStats` gains `crossings`, `crossing_now`, `waiting_now` and `crossed`.

**Consequences:**
- Cars and pedestrians now interact at junctions without signal phases. Pedestrians do not follow traffic lights, and a turning car can still meet one mid-crossing, in which case it brakes. Wider junction clearance makes turning connectors a few metres longer.

### ADR-0292: Prefab overrides per field

**Status:** Accepted (2026-12-17).

**Context:** A prefab override named a whole component (ADR-0270), so dimming one lamp's Light kept every Light setting of that instance and later changes to the prefab's colour, range or shadows never reached it. Moving a part of an instance froze its rotation and scale the same way. Other engines record overrides per property.

**Decision:**
- `PrefabOverride` gains `field`: one top-level field of the component's serialized object; empty means the whole component, as before. It is saved as an optional `"field"` key, so older files load unchanged and new files without field overrides are the same as before.
- `update_instance` keeps whole-component overrides as before, then writes each field override's value on top of the prefab's current component. If the prefab no longer has the component, the field override does nothing. If the instance no longer has the field, the prefab's value is used.
- `mark_override(..., field)` records a field override unless the whole component is already overridden; a whole-component override replaces that component's field overrides. `remove_override(..., field)` drops one, or with no field all of them. `is_field_overridden` and `overridden_fields` answer queries, and `is_overridden` is true for either kind.
- `override_changes(before, after)` turns two entity snapshots into {component, field} pairs: one pair per changed field when the component keeps the same set of fields, otherwise the whole component (added, removed or reshaped). The editor records inspector and gizmo edits with it, and `detect_nested_overrides` (Apply on nested instances and variants) diffs the same way, so prefab levels store field overrides too.
- Apply-to-level (`apply_override`) and Revert still act on the whole component, and they clear its field overrides at the levels they touch. The Prefab section of the inspector lists each component once, followed by its overridden fields.

**Consequences:**
- Prefab changes to fields an instance or variant did not touch now reach it. Overrides inside arrays or nested objects (one material slot, one curve key) are still the whole field.

### ADR-0291: Traffic routing to a destination

**Status:** Accepted (2026-12-17).

**Context:** Traffic agents chose every turn from a deterministic random sequence (ADR-0167), so a game could not send a taxi, a delivery van or a police car anywhere. Routing was one of the open city-scale items in the roadmap.

**Decision:**
- `TrafficAgentComponent` gains `route` ("Drive To Destination") and `destination` (graph space); scripts set them with `entity:set("TrafficAgent", {...})`. Each update a routed agent resolves the destination to the nearest point on a driving lane (`goal_lane`, `goal_distance`, runtime only) whenever `destination` changes.
- A reverse Dijkstra over the lane graph gives every lane's driving distance from its start to the start of the goal lane or a lane beside it (same road and direction, so a car arriving in the other lane still counts). Tables are cached per goal lane in `TrafficWorld::routes` (at most 256, cleared with the graph). Routed agents take the next lane with the smallest distance; when the goal is unreachable they fall back to their turn sequence. `route_next(scene, lane, goal)` exposes the choice.
- On the goal road, an agent that has not yet passed the destination sees a stopped leader there (offset by its minimum gap, so it stops on the point). When it is stopped within 1.5 m it sets `arrived` and emits `traffic_arrived` {lane, distance} to itself. Events are sent after the update loop because C++ listeners may change the world. A car already past the point drives round the block.
- `TrafficStats` gains `routed` and `arrivals`.

**Consequences:**
- Games can dispatch traffic cars with a component edit and react to their arrival in scripts. Routes do not consider congestion, signal timing or speed limits, and arriving cars stop in their lane (cars behind queue or overtake on multi-lane roads) rather than pulling over.

### ADR-0290: Traffic obstacles

**Status:** Accepted (2026-12-17).

**Context:** Traffic agents are kinematic (ADR-0167) and only saw each other, so the player's car, a character on the road or a roadblock was driven straight through. Querying physics from the traffic system would tie it to one physics backend and to body shapes, while a game usually needs only a handful of things traffic must respect.

**Decision:**
- `TrafficObstacleComponent` (`radius`, `enabled`) marks an entity traffic brakes for. Each update reads obstacles' world positions, takes them into the graph's space (`TrafficWorld::frame`, the entity the graph and agents live under, now passed to `set_traffic_graph` by `TrafficNetwork` and the city generator) and estimates their velocity from the previous update.
- `Lane::width` records the road's lane width. An agent looks for obstacles along its path within reach (its current lane from the rear bumper on, then the chosen next lane and single successors, up to the leader horizon): the first lane whose polyline passes within the obstacle's radius plus 1 m (half a car's width; heights within 4 m) gives a leader at that distance minus the radius, moving at the obstacle's speed along the lane. The IDM car-following then brakes, queues and follows as for a car ahead.
- MOBIL lane changes (ADR-0289) include obstacles in the leaders of the current and target lanes, refuse a target lane with an obstacle alongside, and let a car stopped by an obstacle (but not one waiting in a queue) pull out, so traffic passes a broken-down truck on a multi-lane road.
- `TrafficStats` gains `obstacles` and `held_by_obstacle`. With no obstacles in the scene nothing extra runs.

**Consequences:**
- Traffic stops for the player and follows a slow player car without any physics coupling. Agents do not swerve within a lane (single-lane roads stay blocked until the obstacle moves), and an obstacle that rams a car from the side only stops it.

### ADR-0289: MOBIL lane changes for traffic

**Status:** Accepted (2026-12-17).

**Context:** Traffic agents (ADR-0167) followed their lane for the whole road. On multi-lane roads a slow car held up everything behind it while the next lane stood empty, which looks wrong at once in a city and wastes road capacity. Lane changes were the first item of the city-scale roadmap entry.

**Decision:**
- Driving lanes record their neighbours on the same road and direction (`Lane::inner`, `Lane::outer`). Neighbours are parallel and trimmed by the same junction radius, so a distance on one is the same place on the other.
- Each simulated tick, a settled agent on a road with neighbours evaluates MOBIL (Kesting, Treiber & Helbing 2007) with the IDM accelerations the simulation already uses: the change must leave at least 1 m bumper gap ahead and behind, must not make the new follower brake harder than 4 m/s^2, and must gain more than 0.2 m/s^2 counting `politeness` (default 0.3) times the change in acceleration of the old and new followers. A 0.3 m/s^2 bias favours the kerb lane, so cars return to it once the road ahead is clear. Changes are not started within `speed x 3 s + 10 m` of the lane end, below 1 m/s, or on connectors.
- The agent moves to the target lane in the occupancy lists at once (others see it there the same frame, which keeps two cars from taking the same gap) and its Transform slides across over 3 s along a smoothstep, turned into the move. `change_from` and `change_progress` are saved so a save mid-change resumes.
- `TrafficAgentComponent` gains `change_lanes` (default on) and `politeness`; `TrafficStats::overtakes` counts changes started per frame. Single-lane roads skip the evaluation.

**Consequences:**
- Fast cars pass slow ones on multi-lane roads and keep to the kerb lane otherwise; dense two-lane grids keep every gap open. The evaluation costs a binary search per neighbouring lane per updated agent.
- Changes are discretionary only: without turn lanes there is no mandatory change, and cars do not change lanes inside junctions.

### ADR-0288: Trigger Animate action for opening doors and chests


**Context:** The VICTUS Library ships doors, chests, levers and gates with `Open` and `Close` clips, but a Trigger could only Start a platform, Remove an object or Win. The only no-code "door" was a key door that vanished, so a beginner could not make a door swing open when the player presses E without writing a script.

- `TriggerAction::Animate` plays a clip on the target (the trigger itself when Target is empty) or the first Animator among its descendants, through the animation system when present and by setting the Animator's clip otherwise.
- The trigger remembers whether it is open. With `animation` (default `Open`) and `animation_back` (default `Close`) each use toggles between them; with an empty `animation_back` every use plays `animation` and the object stays open.
- With `passable_when_open` (default on) opening makes the target's solid 2D and 3D colliders, and those of its descendants, triggers so the player can walk through; closing restores exactly the colliders it changed (by entity id), so colliders that were already triggers stay triggers. Physics re-creates bodies when a collider changes, so no new physics API is needed.
- A target without an Animator warns once and still fires the `triggered` event.
- In Studio, Make it a Door on an object that has an Animator (on itself or a child) sets up Animate with Press To Use instead of the key door.

**Consequences:**
- Library doors and chests open and close with E in a few clicks. The collider switch is immediate (it does not follow the animation), and the open state is runtime only: it is not saved or replicated.

### ADR-0287: Undo and redo in in-game text fields


**Context:** ADR-0274 and ADR-0280 gave `UiTextInput` keyboard and pointer selection and the clipboard, but a wrong paste or Ctrl+Backspace could not be taken back. Players expect Ctrl+Z in every text box, for chat, names and search fields alike.

- The UI frame keeps one `TextHistory` for the field being edited: up to 100 snapshots of text, caret and selection on an undo stack and a redo stack. Ctrl+Z restores the previous snapshot; Ctrl+Y or Ctrl+Shift+Z re-applies (Super counts as Ctrl, so Cmd works on macOS). Any new edit clears the redo stack.
- Edits are classified per update: plain typing, single code-point Backspace/Delete, or other (word deletes, typing over a selection, cut, paste). Consecutive typing or deleting at the caret where the last edit left it coalesces into one step; a typed space, a caret move or a different kind starts a new step, so Ctrl+Z removes a word at a time.
- The history is dropped when another field is edited or when the field's text no longer matches what the history last saw (a script, the inspector or a reload changed it), so an undo never restores text the player did not type.
- An undo or redo is an edit: it sends `on_value_changed` and resets the caret blink.

**Consequences:**
- Text fields behave like desktop text boxes for undo. History is per edited field only (switching fields loses it), it is not saved, and touch platforms have no undo gesture.

### ADR-0286: CLDR plural rules for localized text


**Context:** Every game shows counts ("3 coins", "1 life left"). `.vstrings` tables had no way to say how the text changes with the number, so projects either wrote English-only `if n == 1` code in scripts or shipped wrong grammar in Russian, Polish, Arabic, Bengali and other languages whose plural forms do not split at 1. ICU would bring CLDR data and its own formatting stack (tens of MB) for one lookup.

- `victus::gameui::plural_category(locale, n)` implements the CLDR 44 cardinal rules in code for about 80 languages, grouped into 22 rule families (one/other at 1; French/Portuguese 0-1; Hindi/Bengali "i = 0 or n = 1"; East Slavic, Serbo-Croatian, Polish, Czech/Slovak, Arabic, Hebrew, Lithuanian, Latvian, Romanian, Slovenian, Irish, Welsh, Filipino, Icelandic, Macedonian, Danish; and "other only" for Japanese, Chinese, Korean, Thai, Vietnamese, Indonesian and others). It uses CLDR operands (i, v, f) of the number rounded to six decimals. The locale is matched on its language subtag; `pt-PT` has its own rule; unknown languages use the English rule.
- A plural message is a key whose value is an object of forms. Because tables already flatten nested objects to dotted keys, `"coins": { "one": ..., "other": ... }` needs no format change and stays valid for older engines (they see `coins.one` and `coins.other`).
- `Localization::find_plural(key, n)` tries `key.=<n>` for an exact integer, then `key.<category>`, then `key.other`, then `key` itself, in the current locale with its own rule and then in the fallback locale with its rule.
- Luau gains `loc.plural(key, count, params?)` (fills `{count}` with the number as Luau prints it unless `params` sets it) and `loc.plural_category(count, locale?)`; `loc.has` is true for plural keys. Script API 1.2 is extended in place (no release has shipped it).

**Consequences:**
- Counts read correctly in every built-in language without ICU. Ordinals ("1st", "2nd"), plural ranges, compact exponents ("1.2c6") and gender selection are not covered; keyed `UiText` still shows one fixed key, so a HUD counter calls `loc.plural` from a script or visual graph.
- Rules are code, not CLDR data files: adding a language means adding one table row (or a family) and a test.
### ADR-0285: World-space axes for scripts

**Status:** Accepted (2026-12-17).

**Context:** `entity.forward`, `right` and `up` turn the axes by the entity's own (parent-relative) rotation. For a camera parented to a character body, which is how first-person controllers are built, `eyes.forward` ignores the body's yaw. The MARY game aimed its interaction ray and its peripheral figure with it and both pointed the wrong way whenever the player had turned.

**Decision:** Read-only Luau properties `world_forward`, `world_right` and `world_up`: the local -Z, +X and +Y axes through the entity's world matrix, normalised (the local axis when a zero scale collapses it). The parent-relative properties keep their meaning, since changing it would break existing scripts. Script API 1.2, extended in place while unreleased.

**Consequences:** Non-uniform parent scale skews the world axes the same way it skews the rendered mesh; they are then not exactly orthogonal.

### ADR-0284: Peripheral visibility

**Status:** Accepted (2026-12-17).

**Context:** Horror games rely on things glimpsed from the corner of the eye that are gone when the player turns to look. Scripts can approximate it by polling the camera and toggling visibility, but that pops, runs at script rate and cannot fade. The MARY game (FAHTHIZ/Mary) uses it for a figure that stands at the edge of view during sleep paralysis.

**Decision:**
- `Material::peripheral_inner_deg` / `peripheral_outer_deg` (0 = off). During classification the renderer measures the angle between the camera forward and the direction to the draw's bounds centre: at or below `inner` the draw is hidden; between `inner` and `outer` it keeps a smoothstep fraction of its pixels; at or beyond `outer` it is solid.
- The fade reuses the LOD screen-door dither (ADR-0184, `blend.w` in `pbr.frag`), so batching keys, the depth-prepass exclusion and shadow handling stay as they are; a faded draw never gets an LOD outgoing copy. No shader change.
- `RenderStats::peripheral_hidden` and `peripheral_faded`. Planar reflections use the same decision as the main view (one classification per frame).
- `MeshRendererComponent::peripheral_inner` / `peripheral_outer` (saved only when `outer > 0`; load rejects anything but `0 <= inner <= outer <= 180`), the inspector's "Peripheral Only" checkbox with a hidden/solid angle pair, and Luau `entity:set_peripheral(inner, outer)` / `entity:peripheral()` (script API 1.2, extended in place while unreleased).

**Consequences:** One angle per draw (its bounds centre), not per pixel: large meshes fade as a whole. Shadows are unaffected (a hidden figure still casts its shadow unless `cast_shadows` is off, which games can use deliberately). The angle always comes from the main camera, so a reflection shows or hides the object exactly as the main view does: something behind the player stays visible in a mirror ahead of them, which is what MARY wants.

### ADR-0283: VICTUS Library prop pack modelled in Blender

**Status:** Accepted (2026-12-17).

**Context:** The VICTUS Library (ADR-0279) had character animation only. The interaction clips (doors, levers, valves, chests, drawers) had nothing in the store to play against, and the third-party providers offer few CC0 props that animate, none with matching pivots and clip names.

**Decision:**
- `tools/library/textures.py` generates 23 tileable PBR texture sets (wood, painted and bare metals, cast and rusty iron, brass, concrete, three stones, rubber, fabric, tile) as 512 px base colour, normal and ORM JPEGs from seeded noise, grain, scratches, rust and edge wear.
- `tools/library/blender_props.py` models every prop headlessly in Blender 4.2+ / 5.x: bevelled and weighted-normal boxes, cylinders, tori and spheres with world-space box UVs on the textured materials, meshes joined per moving part, and empties as pivots. Each interaction is keyed on the pivot nodes, baked to one NLA track per clip and exported as a glTF animation (node animation, no skin). Sockets (`Socket_*` empties) mark where a hand or the player stands, so the ADR-0279 clips line up. Metadata goes in `extras.victus`. Every prop gets a Cycles preview.
- `tools/library/build_props.py` runs both steps and merges one `model` entry per prop into `library/catalogue.json`. Each entry has its clips, triangles, materials, sockets and size, and the animation entries are kept.
- 28 props ship in five categories: Doors (9), Containers (8), Interactive (3), Furniture (4) and Nature (4). Together they have 58 clips and 216,814 triangles, and take 15.4 MB of GLB with embedded textures.

**Consequences:**
- Props are hard-surface models with procedural textures, not photogrammetry. Close up, the wood and stone are believable but not film quality.
- The GLBs carry no collision shapes. Colliders come from the engine's mesh or primitive colliders, set up by the user.
- Glass is exported with alpha blending, which the importer currently renders alpha-tested, so the glass panes render invisible until the transparency pass lands.
- Unlike the animation packs, the Blender output is not byte-reproducible, so there is no `--check`.

### ADR-0282: Mirrors and render layers

**Status:** Accepted (2026-12-17).

**Context:** Planar reflections (ADR-0260) existed only for horizontal water. Interior and horror games need wall mirrors, windows that reflect at night and objects that exist only in reflections (or never appear in them). The MARY game (FAHTHIZ/Mary) builds its central mechanic on this. Its reflections were also lit by the sun and ambient light only, because the clustered local lights are built for the main view: a lamp-lit room went dark in the glass.

**Decision:**
- `planar_reflection_view(camera, aspect, normal, distance)` mirrors the camera about any plane `dot(n, x) = d` (Householder reflection; the oblique near plane, the clip-y flip and the stored-upside-down image of ADR-0260 are unchanged). The old horizontal overload calls it. The view carries `normal` and `distance`; draws are reflected when their box reaches the plane's positive side (`dot(n, c) + |n|.e > d`), which equals the old `max.y > height` test for water.
- `MirrorSurface` (centre, normal, up, half extent, tint, reflectance, haze, fallback colour, `planar_reflection`) and `SceneRenderer::add_mirror` (at most 64 submitted per frame). Mirrors whose reflecting side faces the camera and that intersect the frustum are drawn, nearest first, up to 16 (a house with glass in every wall submits dozens; only the nearest visible ones cost a draw). Water and mirrors share one planar view per frame: the nearest candidate wins (mirror distance against water distance).
- A `mirrors` pass after opaque geometry and decals, before fog, clouds and blended draws: a quad from `gl_VertexIndex`, alpha-blended by the reflectance, with a manual depth test against the opaque depth (as water does). The mirror that owns the planar view samples it; the others show `fallback`. Haze mixes a desaturated reflection with the fallback.
- The planar reflection gets its own light cluster: lights are kept when they reach the main frustum or the reflected side inside the mirrored frustum, and one extra cluster after the index list lists every kept light that reaches the reflected side (nearest first, capped at `max_lights_per_cluster`). `pbr.frag` reads cluster headers from `cluster_depth.z` (0 for the main view), and the planar pass sets a 1 x 1 x 1 grid there.
- Render layers: `Material::reflection_only` (left out of the main view, drawn in planar reflections) and `Material::main_only` (left out of planar reflections). `MeshRendererComponent::layer` (`all`, `reflection_only`, `main_only`; saved as `layer`, omitted when `all`), the MeshRenderer inspector's Render Layer combo, and Luau `entity:set_render_layer(name)` / `entity:render_layer()`. Shadows still follow `cast_shadows`.
- `MirrorComponent` ("Mirror", Rendering): the entity's local XY rectangle facing local +Z, `size` times the entity scale; `tint`, `reflectance`, `haze`, `fallback_color`, `planar_reflection`, `visible`. Extraction counts it in `ExtractStats::mirrors`; `SceneStats` gains `mirror_surfaces` and `mirror_reflection`, and the path report says when a mirror owns the reflection.
- Script API 1.2 extended in place (`set_render_layer`, `render_layer`); no release has shipped 1.2.

**Consequences:**
- One planar view per frame. A second mirror in view shows its fallback colour, not a reflection; scenes should keep one important mirror in view at a time or accept the sheen. Several views per frame (a per-view bit on each draw, per-view lists and passes) are the next step.
- The reflection pass culls against the whole mirrored frustum, not the mirror's rectangle, so a small mirror costs as much as a large one. It renders the opaque scene and sky only, without particles, glass, decals, fog volumes or clouds, like the water reflection. Screen-space ambient occlusion and contact shadows are off in it.
- Mirrors write no motion vectors or TAA reactive mask, so fast movement of reflected objects can smear slightly under TAA (the neighbourhood clamp limits it).
- A reflection-only object still casts shadows when `cast_shadows` is on, which can reveal it; that is the author's choice.

### ADR-0281: Sidechain ducking for audio buses

**Status:** Accepted (2026-12-17).

**Context:** Games constantly need music and ambience to dip under dialogue or a big sound. Without engine support every project scripted it with `audio.set_volume`, which fights the player's volume settings and steps audibly. miniaudio has no sidechain node in its graph, and the engine already knows every voice per bus.

**Decision:**
- Ducking is a per-bus rule (`DuckSettings`: trigger bus, depth, attack, release), evaluated in `AudioEngine::update`: the bus is "triggered" while any audible voice or one-shot plays on the trigger bus (virtual, paused, zero-volume, fading-out one-shots and a muted trigger bus do not count). The duck gain follows `1 - depth` or 1 with one-pole smoothing (time constants = attack / release seconds), snapping when within 0.001.
- The gain is a separate multiplier on the bus volume (miniaudio group volume and `bus_gain` for voice ranking), so the player's stored bus volume never changes.
- Master cannot be ducked or act as trigger; a bus cannot duck itself; values are clamped (depth 0..1, attack 0..10 s, release 0..30 s). Rules are scene effects, cleared by `stop_all` like low-pass and reverb sends.
- Script API 1.2 gains `audio.set_ducking` / `audio.ducking`; `AcousticState::duck` exposes gains.

**Consequences:**
- Dialogue-over-music works with one line of script, at update rate (no look-ahead, so a voice onset plays a frame or two over full music). Ducking on signal level (true sidechain compression) and a Studio mixer UI are not done.



**Status:** Accepted (2026-12-17).

**Context:** ADR-0274 gave `UiTextInput` keyboard selection and the clipboard, but the mouse could only start editing with the caret at the end: no click-to-place caret, no drag selection, no double-click word. Every desktop text field does these, so players notice. Glyph positions come from HarfBuzz shaping in the renderer, which `gameui` (layout and input, no fonts) cannot see.

**Decision:**
- The game UI renderer reports every text field it draws as caret stops (`gameui::CaretStop`: drawn byte offset, screen x and line span, one per code point boundary, from the same layout and scroll it drew) through `gameui::set_caret_stops`. Input then uses the previous frame's stops, which match what the player sees. Fields over 4 KB of text report none.
- A press on a text field starts editing and puts the caret at the nearest stop on the line under the pointer (`gameui::caret_at_point`); Shift+press extends the selection; holding the button drags it (and a drag inside a `drag_to_scroll` view selects instead of scrolling); a double-click (within 30 updates and 6 px) selects the word or run of other characters, and dragging then grows from that word; a triple-click selects everything. Password fields map `*` offsets back to bytes and never select a word (that would reveal word boundaries).
- `begin_editing` on the field already being edited keeps the caret, so the release that completes the click does not move it.
- A field the renderer has not reported (headless servers, the first frame) keeps the old behaviour: caret at the end.

**Consequences:**
- Text fields behave like desktop ones with a mouse or a touch press. The stops are one frame behind layout changes, which is invisible at interactive rates. Long-press menus, touch selection handles and undo are still missing.

### ADR-0279: First-party VICTUS Library and procedurally authored animation packs

**Status:** Accepted (2026-12-17).

**Context:** The Asset Store (ADR-0174) only listed third-party providers. None of them offers humanoid animation that is both CC0 and on the VICTUS skeleton: Mixamo forbids redistribution of its files, and CC0 motion-capture sets need cleaning and retargeting per clip. Games built with the 3D templates had the starter-controller clips of Orion and Nova and nothing for doors, levers, ladders, hit reactions, combat or emotes. Unreal ships such content as first-party sample packs; VICTUS had none.

**Decision:**
- A first-party library lives in the engine repository under `library/` and is generated by scripts in `tools/library`. `library/catalogue.json` (format `victus-library`, version 1) lists every asset with its type, tags, licence id, files (path, bytes, md5, sha256), preview image and type-specific metadata. Everything in it is CC0 1.0.
- Animation is authored procedurally in Python on the Orion skeleton (`humanoid.py` reads the rig from `victus_orion.glb`): keyed joint rotations with eased curves, two-bone IK for hand and foot targets (door handles, ladder rungs, floor contacts), a gait generator for cycles, and a floor guard that lifts the hips when a free foot, knee, toe, hand or elbow would go below the floor. The clips are reviewed on stick-figure contact sheets (`--sheets`) and checked by `victus_asset_tests` after retargeting onto Orion.
- 302 clips ship in five packs (interaction and doors 62, reactions 78, combat 58, locomotion 57, emotes 47). Each pack is one GLB: the 60-joint VICTUS rig with its 8 sockets, a skinned 11k-triangle \"VICTUS Puppet\" (three materials) so the file previews on its own, and the clips as glTF animations. Rotation channels that stay at rest are left out. Clip metadata (seconds, loop, layer, tags, description, root motion speed, contact frames) is stored in `extras.victus.clips`. Cycles are in place with their speed in `rootMotion`; one-shot moves (vaults, rolls, knockdowns) translate the hips.
- Previews are Cycles renders of five posed puppets per pack (`blender_preview.py`, Blender 5.0, 96 samples), optimised with Pillow. A rebuild without Blender keeps the committed previews. `build_library.py --check` rebuilds in memory and fails when a GLB differs from the committed one.
- A built-in `victus` provider (`make_victus`, listed first) reads the catalogue from `https://raw.githubusercontent.com/FAHTHIZ/VICTUS/main/library/` and installs the listed files, which the installer checks against their md5. Clip names are searchable. `AssetType::Animation` (\"animation\") is added; the Studio shows it as \"Animations\".
- The C++ engine is unchanged: the packs are plain glTF and play through `AnimatorComponent::clip_source` retargeting (ADR-0075).

**Consequences:**
- The motion is keyframed by script, not motion capture: it reads clearly but has less weight shift, overlap and noise than mocap. Fingers are posed (fist, grip, open hand) rather than animated per finger, and face morphs are not driven.
- Retargeting matches bones by name, so rigs with other names need `RetargetOptions::bone_map`; rest poses should be similar.
- The store needs network access to GitHub's raw endpoint; there is no offline copy inside Studio builds yet, although the files are in the source tree.
- The packs add about 11.2 MB of GLB and 1.4 MB of PNG to the repository, committed without LFS like the starter characters.

### ADR-0278: Italic, underline and strikethrough rich text

**Status:** Accepted (2026-12-17).

**Context:** `UiText.rich` (ADR-0169) supported only `<b>` and `<color>`. Dialogue, tutorials and menus routinely need emphasis, links styled as underlined text and crossed-out prices or completed objectives. KNOWN_LIMITATIONS listed it.

**Decision:**
- `parse_rich_text` also understands `<i>`, `<u>` and `<s>` with closers, nestable with each other, `<b>` and `<color>`; `TextRun` gains `italic`, `underline` and `strike`. Unknown tags still stay literal and unbalanced closers are ignored.
- Italic is a synthesized oblique: the game UI renderer shears each glyph quad about the baseline (0.2 px right per px of height, about 11 degrees). It does not change shaping or layout, so line breaking, caret maths and the layout cache are untouched, and it works for project fonts and every fallback script without shipping italic faces.
- Underline (0.1 em below the baseline) and strikethrough (0.28 em above it) are bars of `max(1, 0.06 em)` px, one per visual run of glyphs sharing the decoration and colour on each line, so they follow wrapping and bidi reordering and take the run's colour. Text shadows draw them too. `GameUiStats::decorations` counts them.

**Consequences:**
- Synthesized italic is not a designed italic (no true italic letterforms) and leans glyphs of right-to-left scripts the same way. No per-run size, font or link tags yet.

### ADR-0277: GameRules carry-over on script scene loads

**Status:** Accepted (2026-12-17).

**Context:** `GameRules.carry_over` (ADR-0120) keeps score, lives and elapsed time when a Goal loads the next level. Games that move between levels from a script or a visual-script graph (`scene.load`, a menu, a portal, a cutscene end) lost all three, so mixing Behaviours with a little scripting broke the run's score. KNOWN_LIMITATIONS listed it.

**Decision:**
- `behaviours_carry_for_load` remembers the current GameRules values (when `carry_over` is on and the rules have started) for every scene load request: a Goal and Luau `scene.load` both call it. The next scene's GameRules applies them on its first update as before (score; time only without a time limit; lives capped at the new level's lives).
- `scene.reload()` hands over what GameRules' own game-over restart does: the score the level began with and a fresh set of lives.
- `scene.load(path, { carry_over = false })` (or `scene.reload({ carry_over = false })`) starts the next scene fresh; the params still reach the scene as `scene.params()`. No new API name, so the 1.2 script API snapshot is unchanged.
- `save.restore` clears any remembered values: a checkpoint holds the GameRules state itself.
- GameRules' own restart after game over keeps its rule (the score the level began with, a fresh set of lives).

**Consequences:**
- Scripted level flow and Goal flow behave the same. A script that restarted a level with `scene.load` of its own path and `carry_over` on now keeps the current score; `scene.reload()` gives the game-over restart and `{ carry_over = false }` a fresh start.

### ADR-0276: Checkpoints keep character controller velocity

**Status:** Accepted (2026-12-17).

**Context:** `save.checkpoint` stamps each rigid body's live velocity into the saved scene as its initial velocity, so restored bodies keep moving. Character controllers (3D `CharacterController` on Jolt `CharacterVirtual`, 2D `CharacterController2D` on Box2D) had no initial-velocity field, so a quick save taken mid-jump or mid-fall restored the character hanging in the air at rest: it dropped straight down and lost its momentum. KNOWN_LIMITATIONS listed it.

**Decision:**
- `CharacterControllerComponent::velocity` (Vec3) and `CharacterController2DComponent::velocity` (Vec2), shown in the Inspector: the velocity a character starts with when its simulation object is created. Default zero, so existing scenes and their saved files are unchanged in behaviour.
- A character rebuilt because its component was edited keeps its live velocity, unless the edit changed `velocity` itself, which then applies (an editor or script way to launch a character).
- `save.checkpoint` writes each simulated character's live velocity (`character_state().velocity`) into that field in the saved scene copy only; the live component keeps its authored value, as for rigid bodies.

**Consequences:**
- A character restored mid-jump keeps rising and drifting sideways and lands where it would have.
- The walking input set by `move_character` is not saved (it persists in the live world until changed): scripts and Behaviours that call it every update are unaffected; a script that sets it once must set it again after `save.restore`. Pending jumps and drop-through timers are not saved either.

### ADR-0275: zstd-compressed save games

**Status:** Accepted (2026-12-17).

**Context:** Save slots (`.vsave`, `gameplay::SaveStore`) were indented JSON. A `save.checkpoint` holds the state of every entity and component in the scene, so checkpoint files grow with the level, and every write also reads back the previous file to keep it as the backup. Phone storage and cloud-sync quotas make that matter; KNOWN_LIMITATIONS listed "No compression". VICTUS already vendors zstd 1.5.7 for `.vpak` packs (ADR-0154), so no new dependency is needed.

**Decision:**
- `victus/core/compress.hpp`: `zstd_compress` (one frame, content size and zstd's content checksum recorded) and `zstd_decompress` (exactly one frame; refuses frames without a size, trailing bytes, truncation, checksum mismatch, and sizes above a caller limit before allocating), plus `is_zstd_frame`.
- `SaveStore::write` stores the document as one zstd frame (level 3) once its JSON is at least `kSaveCompressFrom` (4096) bytes and compression is smaller; smaller saves stay plain JSON so settings files remain readable. The file name, format version (1), document checksum, atomic write, verified backup and recovery are unchanged.
- `parse_save_document` takes the file bytes and decompresses a zstd frame first, with the same 256 MiB limit as text, so saves written before this change still load and tools reading either form keep one entry point. The robustness fuzz test seeds both forms.

**Consequences:**
- A 600-entity checkpoint-like save is stored more than 8x smaller (checked in `save_tests.cpp`, sizes in STATUS.md). Level 3 is zstd's default speed/size balance.
- Large `.vsave` files are no longer readable in a text editor; `zstd -d < slot.vsave` shows the JSON.
- An older engine build cannot read a compressed save (it reports "not a VICTUS save file" and falls back to the backup); no VICTUS version has been released yet, so no shipped game is affected.

### ADR-0274: Text field selection, clipboard, word editing and key repeat

**Status:** Accepted (2026-12-17).

**Context:** In-game `UiTextInput` fields (ADR-0169) handled typing, Backspace, Delete, Left/Right and Home/End one key press at a time. KNOWN_LIMITATIONS listed "no selection, clipboard, IME composition window or key repeat": holding Backspace deleted one character, a typed name could not be selected and replaced, and pasting a server address or a code was impossible. Two bugs came with it: the draw item dropped the caret offset during the caret's blink-off phase, so a field whose text was wider than its rect scrolled back to the start and jumped twice a second, and Studio play mode never started platform text input, so game text fields received no text there at all. Every desktop OS text box, Unity's `InputField` and Unreal's `UEditableText` have selection, clipboard, word moves and repeat.

**Decision:**
- `gameui` keeps an `anchor` next to the caret (`anchor == caret`: no selection). Shift with Left/Right/Home/End extends the selection; plain Left/Right collapse it to its start or end; Ctrl+A selects all. Typing, Backspace and Delete replace or delete the selection. Ctrl (or Super, Cmd on macOS) with Left/Right and Backspace/Delete works a word at a time; ASCII letters, digits, `_` and every non-ASCII code point count as word characters, so words in Bengali, Arabic or accented Latin move as a unit.
- Clipboard: `InputSource` gains `clipboard_text()` and `set_clipboard_text()` with empty defaults, so replays, network inputs and existing implementations are unchanged. `ManualInput` has an in-memory clipboard for tests and bots; `PlatformInput::set_clipboard_platform` connects the player's and the Studio's input to `Platform::clipboard`. Ctrl+C/X/V copy, cut and paste; password fields never copy or cut. Pasted text is sanitized: newlines and tabs become spaces (CRLF is one space), control characters and malformed UTF-8 are dropped, and it is cut at `max_length` code points.
- Key repeat for Backspace, Delete, Left and Right counts UI updates: the press acts at once, then after 30 updates (0.5 s at 60 Hz) every 3 updates (20 per second), close to the Windows and macOS defaults. Counting updates keeps it deterministic for replays and tests.
- `DrawItem` gains `caret_visible`, `selection_begin`, `selection_end` and `selection_color`; `caret` is reported in both blink phases, so scrolling follows it continuously. The runtime renderer draws the selection highlight under the glyphs between the visual caret positions of the range ends. `UiTextInput.selection_color` (default translucent blue) sets the colour. `gameui::text_selection` / `set_text_selection` expose the range to C++.
- The Studio starts platform text input while a game text field is being edited in a focused, running viewport, and stops it afterwards unless one of the Studio's own widgets wants text.

**Consequences:**
- Text fields behave like an OS text box for keyboard editing. Still single-line, with no mouse drag selection or click-to-place caret (the UI module does not have glyph positions; they live in the renderer), no IME composition window, no undo and no Luau API for the selection.
- Repeat is tied to the UI update rate: at 30 Hz updates it is half as fast.
- Mixed-direction text highlights the span between the two visual caret positions, which can include characters outside the logical selection.

### ADR-0273: Diffuse stereo reverb (Freeverb arrangement with early reflections)

**Status:** Accepted (2026-12-17).

**Context:** The shared reverb send (ADR-0083) was four `ma_delay_node`s at Freeverb comb lengths, averaged into Master. A plain feedback delay is a comb with no damping and no diffusion: an impulse came back as a train of distinct echoes 30-37 ms apart (normalized echo density 0.007 at 150 ms, where a diffuse tail is about 1), both channels were identical, the tail stayed as bright as the dry sound, and there were no early reflections. KNOWN_LIMITATIONS listed it ("a simple comb network, no all-pass diffusion, early reflections or convolution"). Freeverb (Jezar at Dreampoint, public domain) is the standard cheap fix and the arrangement used by many engines' built-in reverbs; Schroeder (1962) and Moorer (1979) are the underlying designs.

**Decision:**
- `engine/audio/src/reverb.hpp` (`detail::Reverb`): a VICTUS-owned stereo reverberator, no new dependency. The input is summed to mono, then: a tapped delay line with six early reflections (7.1-41.3 ms, falling gains, alternately panned); eight parallel low-pass-feedback combs per side (Freeverb's 1116-1617 sample tunings at 44.1 kHz, scaled to the engine rate, the right side 23 samples longer); four series all-pass diffusers per side (556, 441, 341, 225; feedback 0.5). Width mixes the two sides (1 = decorrelated, 0 = mono). Denormals are flushed in the feedback paths.
- The engine runs it in one custom miniaudio node (continuous processing, null input allowed, so the tail rings after the sends go quiet). Every bus send attaches to the node's input bus, replacing the splitter that fanned out to four combs; it returns into Master as before.
- Parameters are atomics read once per block, so the game thread never blocks the audio thread. `decay` keeps its meaning and range (comb feedback, [0, 0.95]). New: `damping` ([0, 1], default 0.25) on `AudioEngine::set_reverb_damping`, the `ReverbZone` component (blended like decay, shown in `AcousticState` and `audio.acoustics()`), and Luau `audio.set_reverb_damping` / `audio.reverb_damping` (script API 1.2, extended in place before any release).
- The late-tail input gain (0.021) was calibrated so a 50 ms blip's tail is within 0.94-1.18x of the old reverb's level at decays 0.3, 0.7 and 0.9: existing mixes and the 3D template's send keep their balance.

**Consequences:**
- Cost: 24 delay-line reads and writes per stereo frame plus 6 taps. Measured on the 2-vCPU Linux VM (GCC 15.2, 48 kHz stereo, 10 ms blocks): 2.6 ms of CPU per second of audio at `-O2` (0.26 % of one core), 45 ms at `-O0`. Memory: about 118 KB of delay lines at 48 kHz.
- Still no convolution, per-source rooms or HRTF; one reverb is shared by all buses and zones, so two zones cannot ring at once. Width and early-reflection level are C++-only (not on zones or in Luau).
- Not listened to on Android or through speakers by a person; verified by measurement only.

### ADR-0272: UI Editor multi-select and arrange tools

**Status:** Accepted (2026-12-17).

**Context:** The UI Editor (ADR-0193) moved, resized and anchored one element at a time. Laying out a menu of buttons meant typing coordinates in the Inspector to line them up.

**Decision:** The UI Editor uses the Studio's existing multi-selection. Ctrl or Shift+click toggles an element, a box dragged from an empty spot selects the outermost elements it touches, and pressing any selected element drags them all (the pressed one snaps to the grid; the rest keep their offsets). `Editor::move_ui_elements`, `align_ui_elements` (six edges and centres), `distribute_ui_elements` (equal gaps, outermost two fixed) and `match_ui_element_size` work in canvas units: each element's rectangle is its local rectangle plus its ancestors' offsets, so elements with different parents line up on screen. Each call is one undo step. Elements placed by a parent's Layout are counted for the bounds but not moved, and an element whose ancestor is also selected moves with it rather than twice.

**Consequences:**
- One selected element aligns with its parent; two or more align with their combined bounds.
- Resize handles and the Anchors picker still act on one element; with several selected they are hidden or disabled.
- Scroll offsets of a scroll view are not added to the canvas position of its children, so aligning a child of a scrolled view with an element outside it is off by the scroll amount.

### ADR-0271: Link conditioner profiles, view time in input and server-side rewind for hits

**Status:** Accepted (2026-12-17).

**Context:** Networking was tested on loopback only (KNOWN_LIMITATIONS "Networking (ENet)"). `with_conditions` (ADR-0020) already emulated latency, jitter, loss and a bandwidth cap, but nothing ran the session under it at realistic round trips, it could not duplicate or reorder packets, and shots were tested against the present on the server, so a client with 100 ms RTT had to lead moving targets by the full delay. Unreal (PktLag, PktLoss, PktDup, PktOrder), Unity Transport's network simulator and Valve's Source lag compensation (https://developer.valvesoftware.com/wiki/Lag_Compensation) are the references. Kernel `tc netem` is not available in the development VM (no `sch_netem` module), so emulation has to stay in-process.

**Decision:**
- `LinkConditions` gains `duplicate`, `reorder` and `reorder_ms` and `parse_conditions` accepts `profile=lan|good|average|poor|terrible`, with later keys overriding the preset. Reliable packets are never lost or duplicated (a lost one is delayed by a retransmit round trip) and stay in order. Every random choice comes from `seed`, and a random number is drawn only for a feature that is on, so existing seeded runs repeat exactly. The decorator sits on the `Transport` interface, above ENet, so tests, `victus serve/simulate/run --conditions` and Studio's Link conditions field use the same code.
- Protocol version 5: every client input packet ends with the client's render time (the server time, in ticks / 60 s, at which it shows remote entities). The server stores it with each input frame and uses the frame's value when the frame is consumed.
- The server records the local Transform of every networked root once per tick, for `max_rewind` plus one tick (`ServerOptions::max_rewind`, default 0.25 s, 0 = off). `NetContext::lag_view(shooter)` returns the claimed view time of the shooter's owner, clamped to `[now - max_rewind, now]`, and counts queries and clamps in `NetDiagnostics`/`ClientDiagnostics`. Server-owned shooters, the host's own player and other roles get no rewind.
- `net::rewind_raycast` tests a ray against the colliders of networked entities moved back to that time (sphere, box, capsule, cylinder as capsule, character controller as capsule) with the shooter's own hierarchy excluded and non-networked colliders, at their present pose, blocking the ray. Luau gets `net.rewind_raycast(origin, direction, max_distance?, mask?, shooter?)` (script API 1.2, a new minor version; 1.1 scripts are unchanged) and `net.stats()` reports `rewinds` and `rewinds_clamped`. The built-in Shooter behaviour stamps each projectile with its shooter's view time, and projectile hits on networked targets are tested against the target's pose at view time plus the projectile's age.
- Remote entities that stop moving are left out of delta snapshots. The interpolator now marks such an entity as still at the time of the snapshot that omitted it, so it does not extrapolate past its last pose and does not jump when it moves again. A spawn that arrives after newer snapshots (reliable channel slower than unreliable) uses the newest snapshot state.
- The server input queue keeps its existing behaviour: hold the last frame when the queue is empty and merge only when it is longer than `input_buffer`; merging now keeps the newest key state with the presses of the skipped frames. A skew-accounting variant (count held ticks and pay them back) was measured and rejected: at 100 ms RTT and 40 ms jitter it raised corrections from 0 to 28, and to 36-51 in every row without payback.

**Consequences:**
- Memory: about 16 poses per networked root (0.25 s at 60 Hz), a few KB for a typical session. One extra double per input packet (8 bytes, about 98 bytes per input packet at 60 Hz).
- A client can claim any view time; the server bounds the advantage to `max_rewind`. Shots are judged as the shooter saw them, so a target can be hit just after it reached cover on its own screen (the usual trade-off of server rewind).
- Only transforms are rewound; animation poses and non-networked moving objects are not. Physics queries other than `rewind_raycast` still see the present.
- Old clients (protocol 4) are refused, as every protocol change does.
- Real-socket tests under kernel netem, NAT traversal and host migration remain open.

### ADR-0270: Nested prefabs and prefab variants

**Status:** Accepted (2026-12-17).

**Context:** ADR-0023 shipped prefabs with component-level overrides but flattened any prefab placed inside another one: the inner copy lost its link, so a change to a wheel prefab did not reach the cars built from it, and there was no way to make a "red car" that follows the car prefab except where it differs. Unity (nested prefabs and prefab variants, https://docs.unity3d.com/Manual/NestedPrefabs.html, https://docs.unity3d.com/Manual/PrefabVariants.html) and Godot (inherited and instanced scenes, https://docs.godotengine.org/en/stable/tutorials/scripting/nodes_and_scene_instances.html) both keep these links.

**Decision:**
- A `.vprefab` may contain instances of other prefabs, stored the same way a scene stores one: the nested root carries `PrefabInstance` (the inner prefab's asset UUID and the overrides this prefab makes, keyed by the inner prefab's local uuids) and the inner entities carry `PrefabPart`. The saved inner content is a cache. `scene::resolve_prefab` rebuilds it from the current inner prefab files, depth first, with the overrides of each level, so an edit to the inner prefab reaches every outer prefab and every instance on the next load.
- A variant is a prefab whose root is an instance of its base. Changes to the base flow into the variant except the components the variant overrides. `make_variant` creates one; Studio has Assets > Create Variant.
- Precedence: the outermost override wins. Scene overrides win over the outer prefab, whose overrides win over the inner prefab's. Overrides stay component-level, as in ADR-0023.
- Scene instances stay flat: the scene root has `PrefabInstance`, every other entity `PrefabPart` with its uuid in the outer prefab. `PrefabPart` gains an optional `prefab` field that marks a nested root, written only when set, so the hierarchy can mark it and the inspector can list the levels (`prefab_levels`).
- Reference cycles (a prefab that contains or is based on itself through any chain) are an error naming the chain, from resolving, from Apply in Studio, from `victus check` and from `victus export`. A missing inner prefab or base keeps the cached content; `victus check` and `victus export` report it.
- `apply_override` writes one component to a chosen level (the scene instance's prefab or a deeper one) and drops the overrides of that component at outer levels so the value shows through. Values that refer to other entities can only be applied to the outermost level.
- Prefab format version 2 (a no-op migration from 1). Files without nested instances or a base are still written as version 1, byte for byte as before, as ADR-0269 did for `.vgraph`. Component names in overrides follow the serializer registry's former names.
- Loaders are passed in (`scene::PrefabLoader`): the asset database in Studio and `victus export`, the `.meta` files in `victus check` and scripts, the pack index in the player. Exports need no new packing step because every prefab is already packed as an asset.

**Consequences:**
- Each load resolves the referenced prefabs again; deep nesting costs one temporary scene per level.
- Creating a prefab from an instance root unpacks that root's own instance; instances below it stay nested.
- The root Transform and name of a nested instance or variant belong to the instance, so a base's root rotation or scale does not reach a variant.
- Deleting an entity that comes from a nested prefab is not kept as an override; it comes back on the next update.
- As before (ADR-0023), a scene file keeps the instance content saved in it. Studio updates the instances of the open scene when a prefab changes (Apply, a file change); other scene files pick up the change when they are open in Studio at that time, and the player loads scenes as saved.
- This meets ADR-0023's revisit trigger for nesting and variants; per-property overrides remain open.

### ADR-0269: Visual script functions, custom events, latent nodes, comment frames and node breakpoints

**Status:** Accepted (2026-12-17).

**Context:** Visual scripts could only react to built-in events and run straight-line logic. A graph could not define a reusable piece of logic, react to a gameplay event sent by another entity, wait without a hand-built timer, or be paused at a node. Unreal Blueprints, Unity Visual Scripting and Godot's former VisualScript all offer functions, custom events and a Delay node, and both Unreal and Unity stop at node breakpoints. Without these, anything beyond a small prototype has to move to Luau, which breaks the promise that one engine covers no-code through professional work.

**Decision:**
- Graphs gain user functions (`functions`: name, typed inputs and outputs). A Function Entry node starts the body, Return hands back the outputs, and Call Function runs it. Functions compile to `M:<name>(...)` methods of the generated module, so recursion and calls from Luau (`self:<name>()`) work.
- On Event (`event.custom`) runs when `events.emit` or the Send Event node sends its name; all handlers share one generated `on_event`. Names starting with `vg.` are reserved.
- Delay starts a one-shot entity timer named `vg.delay.<node>`; its Completed pin runs from `on_event` when the timer fires. While, Flip Flop and Select join the flow nodes, and about 50 nodes cover UI, network messages, tags, attributes, timers, character movement, raycasts, sprites, particles and more math and string functions.
- Comment frames (`comments`) are editor-only boxes with a title and colour. Dragging a frame's header moves the nodes inside it. They never affect the compiled script.
- A node's `breakpoint` flag is saved in the graph. In play mode the Studio compiles the graph the same way the play session does (tracing on), turns each flagged node into the first Luau line it generated, and hands those lines to the existing source debugger (ADR-0099/ADR-0106) together with any line breakpoints of the file. When the script stops inside the open graph, the Graph Editor marks the paused node and shows the values of the pins in scope. Pin values come from generated locals named `n<node>_<pin>` (`graph::pin_of_local`) and graph variables from `self`.
- Graphs that use none of these features are still written as format version 1, byte for byte the same as before, so existing projects do not change. Version 2 files load in this build and later.

**Consequences:**
- Continue and step happen in the Script Debugger panel (F5/F10); while stopped, the rest of the Studio stays read-only as before.
- A data pin's value is shown only while its local is in scope at the paused line. Pure nodes such as Add are inlined into expressions, so they have no local of their own; their value shows on the pin that uses them.
- A Delay restarted before it fires restarts its timer (it does not queue a second run), matching Unreal's Delay.
- Graph functions can declare local variables (`locals` in the function's JSON, written only when present). Each call starts them from their defaults; they compile to Luau locals `l_<name>` and Get/Set Variable nodes reach them only inside that function (elsewhere it is an error on the node). A local with the same name as a graph variable shadows it inside the function.

### ADR-0268: A 32-byte json::Value and bulk copies in the JSON reader and writer

**Status:** Accepted (2026-12-17).

**Context:** Scenes, prefabs, project files and asset metadata are JSON documents read by `core::json`. A `Value` held a string, an array pointer and an object pointer side by side (64 bytes), and the reader and writer handled strings one character at a time. Loading a 10,000-entity scene spent about 33 ms in parsing. An outside analysis of GTA Online's loading (https://nee.lv/2021/02/28/How-I-cut-GTA-Online-loading-times-by-70/) shows how a JSON catalogue can make a game load slowly when the parser rescans its input.

**Decision:**
- `Value` stores its type, a `double` (booleans as 0 or 1) and one `std::shared_ptr<void>` for a string, array or object, which shrinks it to 32 bytes and keeps copy-on-write.
- The reader copies runs of plain string characters in one go and builds arrays and objects on reusable scratch stacks, then moves them into vectors of exactly the right size.
- The writer appends plain runs in one go and formats integers with `std::to_chars`.
- Benchmarks `scene/parse_10k`, `scene/load_10k`, `json/parse_catalog_63k_items` and `json/parse_catalog_31k_items` measure the path and show parse time growing linearly with the number of items.

**Consequences:**
- On the 2-vCPU Linux test VM: `scene/parse_10k` takes 25.1 ms instead of 32.9 ms, `scene/stringify_10k` 14.0 ms instead of 20.0 ms, and a 16 MB catalogue parses in 78 ms instead of 112 ms and writes in 32 ms instead of 61 ms.
- Code outside `json.cpp` is unchanged; the public API is the same.

### ADR-0267: A beginner website on GitHub Pages

**Status:** Accepted (2026-12-17).

**Context:** The guides lived only as Markdown in `docs/`, with few pictures, so a beginner had to read the repository to learn the Studio. Godot, Unity and Unreal each publish step-by-step "your first 2D game" and "your first 3D game" tutorials with a screenshot for every step.

**Decision:**
- `website/` is a static site (plain HTML, CSS and a small script; no build step or framework): a home page, six lessons (install, Studio tour, first 2D game, first 3D game, hybrid 2.5D game, shipping) and a docs index that links to the Markdown guides on GitHub.
- Every picture is a real screenshot of the Studio or a template running, taken with `victus_editor --screenshot` on Mesa lavapipe and stored as WebP with an 800-pixel copy for phones.
- `tools/website/build_pages.py` writes the pages from one place so headers, navigation and footers stay the same. `tools/lint/check_website.py` checks local links and images, alt text and links into the repository.
- `.github/workflows/pages.yml` runs the checker and publishes `website/` to https://fahthiz.github.io/VICTUS/ when it changes on main.

**Consequences:**
- Screenshots must be retaken when the Studio changes how it looks.
- The site describes building from source; there is no prebuilt download yet.

### ADR-0266: Studio New Project page with previews, filters and a details panel

**Status:** Accepted (2026-12-17).

**Context:** The New Project page showed each template as an icon and two lines of text, so a beginner could not see what they would get before creating it. The template description only appeared in a tooltip that ran off the screen. The viewport overlay printed three lines of renderer diagnostics over the game's own UI. Unity Hub shows a picture for each template and a details pane for the selected one; Godot's project manager lists projects with their icons; both keep viewport statistics behind a toggle (Unity's Stats overlay, Godot's View Information).

**Decision:**
- Each template has a 480 x 270 JPEG of the template running in the engine (`editor/data/template_previews/`, taken with `victus run --screenshot`), embedded with `cmake/EmbedBinary.cmake` and uploaded to the GPU the first time the page draws it. A missing or broken picture falls back to the icon.
- Cards are 16:9 pictures with the title, a short tagline and tags; three columns when there is room, then two or one. Filter buttons above them select All, 2D, 3D, Hybrid or No code.
- When the window is at least 900 pixels wide, a panel to the right shows the selected template's picture, name, tags, the project form and Create Project, then the full description. Narrow windows stack the panel under the cards.
- `victus_editor --template X` without `--new` selects that card on the launcher.
- The viewport statistics become one line in the top-right corner, away from the gizmo strip and the game's HUD and control hints along the bottom (dimension, quality, draws, triangles, and sprites when there are any). Hovering it shows the full lines below it; the overdraw view keeps them open because they hold its colour key.
- `kit::tooltip` wraps text at about 30 font sizes.

**Consequences:**
- The pictures add about 120 KB to the editor binary and must be retaken when a template changes how it looks.
- Some previews are cropped to leave out a template's help panel. The 2D preview was retaken with its panel hidden when the template got drawn art.

### ADR-0265: Sprites in 3D scenes and a Hybrid 2.5D template

**Status:** Accepted (2026-12-17).

**Context:** A Sprite component was drawn only by the 2D sprite batch, so a perspective (3D) scene skipped sprites entirely and 2D characters could not stand in a 3D world. Hybrid games are a common request: HD-2D (Octopath Traveler, Triangle Strategy, the Dragon Quest remakes) puts pixel-art billboard sprites in fully 3D environments, with lights that make the sprites cast shadows on the 3D ground ([HD-2D](https://en.wikipedia.org/wiki/HD-2D), [Unreal Engine spotlight](https://www.unrealengine.com/en-US/spotlights/octopath-traveler-s-hd-2d-art-style-and-story-make-for-a-jrpg-dream-come-true)). Godot covers this with `Sprite3D`, whose `SpriteBase3D` has billboard modes, alpha scissor (0.5 by default), double-sided drawing and an optional shaded mode ([SpriteBase3D](https://docs.godotengine.org/en/stable/classes/class_spritebase3d.html)). Unreal's Paper 2D sprite is "a texture mapped planar mesh and associated material" with lit and unlit, opaque, masked and translucent materials, used for "2D and 2D/3D hybrid" projects ([Paper 2D sprites](https://dev.epicgames.com/documentation/unreal-engine/paper-2d-sprites-in-unreal-engine?application_version=5.2), [Paper 2D overview](https://dev.epicgames.com/documentation/unreal-engine/paper-2d-overview-in-unreal-engine?lang=en-US)).

**Decision:**
- In a 3D view, `extract_scene` draws every Sprite as a card: the plane primitive stood up to face +Z, `size` metres wide and high, offset by `pivot`, through the entity's world transform. One shared mesh, so cards batch with other plane draws.
- The card's material is built per sprite: the texture (nearest filtering when the texture asks for it), `tint`, the `uv` region and flips as a UV scale and offset, double sided, roughness 0.9 and no metal. `unlit` keeps the picture's own colours; lit cards take the 3D lights and an optional normal map.
- New fields: `billboard` (`none`, `upright` turns about Y toward the camera, as Godot's Y-billboard; `full` copies the camera's orientation), `cast_shadows` (default on) and `alpha_cutoff` (default 0.5, Godot's alpha scissor value). A cutoff above 0 draws the card opaque with discarded pixels, so it writes depth, sorts correctly and casts a cut-out shadow; 0 switches to alpha blending for soft edges, and blended cards cast no shadow (the renderer only draws opaque and alpha-tested casters). Fields are written only when not at their defaults, so existing scenes do not change.
- Billboarded shadows use the view camera's facing, as Godot does.
- The 2D path is unchanged: orthographic scenes still go through the sprite batch with 2D lights, so no sprite is drawn twice.
- Template `hybrid` ("Hybrid 2.5D", no code): the No-Code Platformer's sprite player, coins, slime, spikes and flag on lit 3D islands with procedural trees, a perspective side camera, sun shadows and the same Behaviours (Platformer Movement, Collectible, Patrol, Hazard, Checkpoint, Goal, Game Rules).

**Consequences:**
- Any 2D character or prop can be used in a 3D scene, and the Studio shows sprites in 3D views.
- Sprites with a pending texture are skipped for that frame rather than drawn white.
- Not done: sprite cards are not sorted against particles beyond the normal transparent sort, there is no fixed-pixel-size mode (Godot's `fixed_size`), and 2D lights and `ShadowCaster2D` do not affect cards.

### ADR-0264: Photo to mesh without machine learning

**Status:** Accepted (2026-12-17).

**Context:** Users asked for a way to turn one picture into a 3D model inside the engine, offline and without a trained network. One photo has no depth, so an exact metric replica is impossible from it alone. What is possible is a model whose front reproduces the photo pixel for pixel from the photo's camera, with plausible depth: the approach of Teddy (Igarashi et al. 1999) and Monster Mash (Dvoroznak et al. 2020) for silhouettes, plus a luminance bump map for surface detail. Unity, Unreal and Godot ship nothing like this; Blender users get it from add-ons that inflate image planes.

**Decision:**
- `assets/photo_mesh.hpp`: `photo_to_mesh(image, PhotoMeshSettings)` returns a `PhotoMesh` with a `CookedModel` (one node, mesh and material), the subject mask, a depth preview and statistics.
- Subject mask: alpha when at least 0.5% of the pixels are transparent. For a plain backdrop (nine in ten border pixels within `background_tolerance` of the border's median colour), a flood fill from the image border through backdrop-coloured pixels, so enclosed pixels that match the backdrop stay subject. Otherwise GrabCut (Rother et al. 2004): a border band (3% of the longer side) is fixed background, five-component full-covariance colour mixtures for background and subject, 8-neighbour contrast-sensitive smoothness (gamma 50), the Boykov-Kolmogorov max-flow, up to five rounds at up to 512 pixels, upsampled bilinearly. A frame with no separable subject becomes a relief panel. Pieces smaller than `min_island` of the image are dropped.
- Grid: `resolution` vertices along the longer side (16-2048). Only fully covered cells make triangles, and edges used by one triangle define the outline.
- Depth: the Poisson equation lap(u) = -1 on the interior with u = 0 on the outline, solved coarse to fine with red-black SOR (40 sweeps per level, 600 on the coarsest). The height is `inflation` x sqrt(4u) cells: a disc becomes a hemisphere and a strip a half-cylinder. High-passed luminance (mask-weighted box blur of radius `detail_radius`) times `detail` metres is added, faded to zero over three cells at the outline.
- Back: the same triangles reversed, at -sqrt(4u) x `back_depth`, sharing the outline vertices, so the mesh is closed (every edge has two triangles). `back = false` keeps the front shell.
- Material: the photo as base colour, with subject colours padded 16 pixels past the outline so filtering and mips never show the backdrop. A tangent-space normal map from the same relief at photo resolution (`normal_strength`). `unlit` shows the photo's own shading instead of relighting it.
- Placement: Y up, the front facing +Z, centred in X, the lowest point on y = 0, `width` metres along the longer side. Normals and tangents are computed, LODs generated and the mesh is optimised as the importers do.
- `encode_textured_glb` / `save_textured_glb` write a model as a binary glTF with positions, normals, tangents, UVs, 32-bit indices and PNG images, adding `KHR_materials_unlit` when needed. The existing `export_gltf` writes no images.

**Consequences:**
- Seen from the front the model matches the photo exactly; from the side the shape is a guess. Hair, thin parts and overlapping limbs inflate as one blob, and lighting baked into the photo is read as relief (dark means deep). Shapes with holes keep the holes.
- A real replica of a person or object needs many photos and photogrammetry (COLMAP, Meshroom); that is not part of this ADR.
- The work is CPU work. On the test VM (one core of a 2-vCPU Linux VM, Release), a 600 x 600 photo takes 0.6 s with a plain backdrop and 3 s with the graph cut; a 512 grid takes 1.9 s.
- GrabCut fails when the subject touches the frame edge or matches its surroundings in colour, and it keeps cast shadows next to the subject. `--mask-png` shows the result; a transparent PNG always wins.

### ADR-0263: Spring bones for secondary motion

**Status:** Accepted (2026-12-17).

**Context:** Hair, tails, cloth strips and accessories either stayed rigid or needed baked animation. Unreal has AnimDynamics and Rigid Body nodes, Unity has the VRM spring bone and Magica Cloth packages, Godot 4.3 added SkeletonModifier3D spring bones. VRM's spring bone (verlet tail per joint, stiffness back to the rest direction, drag, gravity, sphere colliders) is simple, cheap and widely understood by artists.

**Decision:**
- `SpringBone` component on the root joint of a chain: blend weight, stiffness, drag, gravity (strength and direction), wind, tail radius, collider mask, maximum depth, tip length (a virtual tail after leaf joints) and teleport reset distance. Naming follows VRM 1.0 `VRMC_springBone` (stiffnessForce, dragForce, gravityPower). `SpringCollider` components (sphere radius, offset, group bits) push tails out.
- `step_spring_tail` is the pure per-joint solver: verlet inertia times (1 - drag), stiffness toward the rest direction in the parent's current frame, gravity and wind, then length and collider constraints. The joint rotation is the shortest arc from rest to the new tail direction.
- `apply_spring_bones` runs after animation, IK and foot placement, at a fixed 60 Hz with up to four substeps per frame. Chains reset when their root moves more than `reset_distance` in a frame or the hierarchy changes, and the animated local rotation is restored before each step so springs never accumulate on themselves.
- `AnimationStats::springs` reports chains, joints, colliders, steps and resets; `spring_bone_lines` draws chains and colliders for the debug overlay.

**Consequences:**
- Secondary motion needs no physics bodies; bone lengths never change, so skinning stays rigid.
- Collisions are spheres only (no capsules or planes yet), and chains do not collide with each other.
- With the fixed 60 Hz substep, frames longer than four substeps (under 15 fps) run the simulation slower than real time instead of exploding.

### ADR-0262: Inertialized transitions

**Status:** Accepted (2026-12-17).

**Context:** Controller transitions cross-fade: both states are sampled and blended for the whole duration. That doubles sampling cost during transitions and reads as floaty on fast actions. Inertialization (Bollo, "Inertialization: High-Performance Animation Transitions in Gears of War", GDC 2018; used by Unreal's Inertialization node) switches to the new pose at once and decays the difference to the old pose's motion over the transition.

**Decision:**
- Transitions take `"blend": "crossfade"` (default) or `"inertial"`. Inertial blending is only allowed on the base layer.
- `spring.hpp`: critically damped spring helpers (Holden's exact `decay_spring`, half-life to damping), scaled-axis rotation conversions and the `Inertializer`, which takes the last two output poses before the switch, stores per-joint translation and rotation offsets and their velocities, and decays them with a half-life of 0.2 x the transition duration. It stops when offsets are under 1e-4 at the duration, and in any case at twice the duration.
- The animator records the previous output poses only for controllers that have inertial transitions, and the controller status shows the blend progress and an "(inertial)" previous state.

**Consequences:**
- An inertial transition samples one state, so it is cheaper than a cross-fade, and it keeps the velocity of the old motion instead of easing out of it.
- An interruption during an inertial transition starts a new one from the current output, so it never pops.
- Very different poses with long durations can overshoot slightly, as with any spring; short durations (0.1-0.3 s) behave best.

### ADR-0261: FFT ocean spectrum for water

**Status:** Accepted (2026-11-25).

**Context:** Water (ADR-0095) is four Gerstner waves derived from one primary wave. Up close that reads as a regular pattern, not a sea. Rendering gaps (ROADMAP) and GAP-16 listed an FFT ocean as the last open water item. Unity HDRP, Unreal (Water plugin) and Godot sample projects all use Tessendorf-style spectra. Buoyancy must see the same surface the player sees, on a headless server too.

**Decision:**
- `victus::ocean` in `core` (`core/ocean.hpp`): a Phillips spectrum (Tessendorf 2001) on an N x N grid of wave vectors, N a power of two from 16 to 256, over a world-aligned tile that repeats every `tile_size` metres. Settings: wave height, peak wavelength, direction, choppiness, speed and seed. The random amplitudes come from SplitMix64 plus Box-Muller, so a seed gives the same sea on every platform up to float maths. Waves running against the wind are scaled by 0.07, waves within two texels of the Nyquist limit are suppressed, and the spectrum is scaled so that 4 x the RMS height at t = 0 equals the requested significant wave height. The peak wavelength sets the Phillips L (peak at `2 pi sqrt(2) L`).
- `Spectrum::evaluate(time)` advances every wave by deep-water dispersion (phase in double precision). Four complex inverse FFTs give eight real fields, packed in pairs: height, the two choppy displacements (x = x0 - lambda D, so crests sharpen as with Gerstner Q > 0), the two slopes and three displacement derivatives. The result is a `Field` of displacement and of the exact normal of the displaced surface plus the Jacobian per texel. `sample()` returns the height above a world point by fixed-point inversion of the horizontal displacement, as for Gerstner waves. The FFT is an iterative radix-2 transform with precomputed twiddles and complex products written out: 0.35 ms per evaluation at 64 x 64 and 7.8 ms at 256 x 256 with `-O2` here.
- The `Water` component gains `waves` (`gerstner` or `spectrum`), `spectrum_tile` (100 m), `spectrum_resolution` (64) and `spectrum_seed`. For a spectrum, the existing fields map as follows: `wave_height` is the significant height, `wavelength` the peak, `wave_direction` the wind, `steepness` x 2 the choppiness and `wave_speed` the speed. `water_volumes()` attaches the tile at the water time, cached per entity: the spectrum is rebuilt when the settings change, the tile when the time does, and cache entries are dropped with their water. `sample_volume()` dispatches to the right model, and buoyancy and `query_water()` (scripts' `water.query` / `water.height`) use it.
- The renderer takes the tile through `WaterSurface::ocean`. It uploads two RGBA16F textures per drawn spectrum surface: displacement, and normal plus Jacobian. Their mip chains are box-filtered on the CPU, since the tile wraps. A tile is uploaded only when its evaluation `revision` changes, and `SceneStats::ocean_surfaces` and `ocean_uploads` count both. `water.vert` displaces the grid at the mip whose texel matches the grid cell, so a coarse grid does not alias; border vertices still keep their horizontal position. `water.frag` adds the tile's normal (as slopes) to the waves' and takes the smaller Jacobian for crest foam. Culling bounds grow by the tile's largest height and horizontal displacement. Runtime extraction passes the same tile the physics used during play; outside play, the editor preview evaluates one at wall-clock time.

**Consequences:**
- Spectrum seas look irregular and wind-driven, and bodies float on exactly the drawn surface. The buoyancy test sees at most 2 mm between the contact surface and the sampled spectrum.
- The work is CPU work per fixed step, and per frame in the editor. 64 x 64 is cheap; 256 x 256 costs several milliseconds and is meant for hero water. There is no compute-shader FFT, because GLES 3.0 has no compute.
- One tile without cascades, so wide seas repeat every `spectrum_tile` metres. Folding crests (Jacobian < 0) are not treated specially, and foam does not persist between frames.
- Gerstner water is unchanged, and Gerstner and spectrum share every other water feature (reflections, refraction, foam, fog, the TAA reactive mask).

### ADR-0260: Planar reflections for water

**Status:** Accepted (2026-11-25).

**Context:** Rendering gaps (ROADMAP, GAP-16): water reflected the scene only in screen space (ADR-0196). Objects above the top of the view, or hidden behind others, reflected the sky instead, which looks wrong on lakes and harbours where the camera looks down at the water. Unity HDRP, Unreal and Godot all offer planar reflections: the scene rendered a second time from the camera mirrored about the water plane.

**Decision:**
- One planar reflection per frame, for the nearest water surface in view whose `WaterSurface::planar_reflection` is set (default on) and that the camera is above. It is chosen before visibility, so draws are also culled against the mirrored frustum; draws whose bounds lie wholly below the plane are skipped. Other surfaces keep SSR.
- `planar_reflection_view(camera, aspect, height)` builds the mirrored view. The near plane is made oblique (Lengyel 2005, [0, 1] depth variant) so that it lies on the water plane, and nothing under the surface reaches the reflection. Clip y is negated, which cancels the mirror's change of handedness: front faces stay front faces, the normal back-face culled pipelines apply, and the texture is stored upside down. The sky uses the same view without the oblique plane, because the tilted far plane would skew its ray directions.
- The `planar_reflection` pass runs before the main forward pass. It reuses the opaque phase of the forward body, so every opaque material, vertex function, lightmap, probe, shadow cascade and the fog shade as in the main view. It has its own lighting copy: the mirrored camera position and direction, no SSAO or contact shadows, no opaque SSR, no volumetric fog, and no clustered local lights, since the light clusters belong to the main view's screen tiles. It does not use the occlusion-culling results either.
- The texture is the HDR format at `planar_reflection_scale` of the 3D render size: off on Low and Medium, 0.5 on High and 1.0 on Ultra.
- `water.frag` projects the fragment's point on the rest plane through the mirrored view-projection. It offsets the lookup by the wave normal (half the surface's refraction plus 0.01 in UV, reduced with distance) and clamps it to the texture. Fresnel, glint, foam and fog stay the same.
- The rendering-path report has a `planar_reflections` feature (size, draws, plane height). Without water, below the surface, in capture mode or when switched off it reports why. `SceneStats::planar_reflection_draws` counts the mirrored draws.

**Consequences:**
- On High and Ultra, objects off screen or behind others appear in the water. A planar water scene costs up to a second opaque pass (quarter-size on High).
- Reflections show no particles, blended materials (glass), decals, fog volumes, clouds or local lights, and rough water is not blurred.
- Draws in a LOD cross-fade show only the incoming level in the reflection.
- Surfaces at other heights in the same frame keep SSR. Several lakes at different heights get one planar reflection: the nearest.
- The Water component has no switch yet: all its surfaces allow the reflection, and the quality setting controls it.

### ADR-0259: Networked level travel

**Status:** Accepted (2026-11-24).

**Context:** Gameplay framework gaps (ROADMAP): a single-player game moves between levels with `scene.load` (ADR-0037), but a networked session could not. When the server loaded another scene, its tracked entities and every player character disappeared. Clients kept the old scene, and the new level's entities could not be matched by UUID. Unreal handles this with server travel, where the session and its players survive and every machine loads the next map.

**Decision:**
- `NetServer::travel(scene, level, params)` runs after the server's scene has loaded the level. It forgets the old level's tracked entities without despawn messages, because clients drop their whole scene. It sends a reliable `kTravel` message (20: level sequence, level path, params JSON, at most 16 KB). It then parks the new level's player templates, spawns new characters for the host and every connected client, announces the level's scene entities and sends the roster.
- Net ids keep counting across levels and are never reused. Delta-snapshot baselines from the old level stay valid: their entries simply match no entity, as after a despawn.
- Clients held for a rejoin lose their old character. When they come back, they get a new one in the current level. Every welcome after the first travel starts with `kTravel`, so a later joiner, which loaded the starting scene, switches to the level before it receives the world. A client already on that level (a rejoin) skips the load.
- `ClientOptions::on_travel(level, params)` loads the level on the client. A failure ends the connection with the reason. On travel the client clears its mirrored entities, prediction history and local player, then re-parks templates. Both sides queue a `level_changed` {level} net message for scripts.
- The player and the Studio play mode call `travel` from `on_scene_loaded` when hosting. A host's `scene.load` / `scene.reload` therefore takes its clients along, with `scene.params()` intact. Their clients use `ScriptHost::load_scene`. `ScriptHost::scene_params()` exposes the params.

**Consequences:**
- Multiplayer games move between levels with the same `scene.load` they use offline. Session state that must survive travel (scores, teams) lives in module-level Luau state or in components that the level's scripts restore from `scene.params()`.
- Travel is not seamless. Every machine loads synchronously, and nothing streams. A loading screen or a persistent transition level is future work.
- Clients do not validate that the level exists before the server commits. A client that cannot load it disconnects instead of desynchronising.

### ADR-0258: Replicated gameplay components

**Status:** Accepted (2026-11-24).

**Context:** Gameplay framework gaps (ROADMAP): attributes, effects, inventories and tags (ADR-0122) lived only on the machine that changed them. A networked game had to copy health or item counts into script network variables by hand. Clients never saw server-side damage, pickups or status effects in their own Attributes and Inventory components, so HUDs and `on_event` handlers built on those components did not work in multiplayer.

**Decision:**
- `ServerOptions::replicated_components` names registered components (SerializerRegistry names, default `Attributes`, `Inventory`, `Tags`) whose state the server mirrors to every client. The server checks them `component_rate` times per second (default 20). A component is sent again when its replication key changes. The key is the serialized state, minus effect timers (`remaining`, `next_tick`) for Attributes, so a ticking buff costs nothing.
- New reliable message `kComponents` (19): net id, count, then component name and JSON state per entry. A null state removes the component. Welcome and rejoin send the full state of every tracked entity after its spawn and variables, so late joiners start current. States over 64 KB are skipped with a warning.
- `ClientOptions::replicated_components` is the client's allow-list. Names outside it are ignored.
- `gameplay::apply_replicated` loads the state through the component's serializer. For Attributes, it keeps the client's previous values and marks the component `mirrored`, so the next `update_attributes` refresh emits `attribute_changed` and `attribute_depleted` as on the server. Mirrored effects only count their timers down; periodic application and expiry stay with the server. For Inventory, it emits `inventory_changed` {item, delta, count} for each changed item at once.
- `ReplicationInfo` gains `component_updates` and `component_bytes`.

**Consequences:**
- Server-side damage, effects, pickups and tags reach clients with the same events scripts already handle, with no extra code.
- Each change resends the whole component. That is cheap for typical attribute sets and inventories (hundreds of bytes), but large inventories changing every tick would cost bandwidth. A field-level delta is the next step if a game needs it.
- Client-side changes to mirrored components are local predictions. The next server state overwrites them.

### ADR-0257: Reused material for plain renderers in extraction

**Status:** Accepted (2026-11-24).

**Context:** CPU frame plan (ROADMAP): the 10,000-cube retained benchmark spent about 0.71 ms in `extract_scene`. A line-level profile (perf with `-g` objects) put about 40% of the per-renderer lambda's samples on one `rep stos`: value-initialising a fresh 312-byte `render::Material` for every renderer. That happened before the retained-record check found the renderer unchanged.

**Decision:**
- `extract_scene` keeps one `plain_material` for the whole extraction. A primitive renderer without a material asset rewrites only the fields it sets (`base_color`, `metallic`, `roughness`, `cast_shadows`) and resets the fields `MaterialOverridesComponent` may change (`uv_offset`, `emissive`, `emissive_strength`) to their defaults, then applies its own overrides.
- Renderers with a material asset, model meshes and procedural meshes still build their own Material, because they copy whole asset materials.
- `SceneRenderer` copies or compares the material during the call, so reusing the object between calls is safe.

**Consequences:**
- Extraction of the 10,000-cube scene drops from about 0.71 ms to 0.58-0.65 ms.
- A new field that `MaterialOverridesComponent` writes must also be reset in `plain()`. The MaterialOverrides GPU test draws a plain renderer after an overridden one and fails if the emissive override leaks.

