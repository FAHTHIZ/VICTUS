# Gamut Roadmap

> Author's note: This is the honest to-do list. If something you need is not here, it is either done
> (check the changelog) or nobody has asked for it yet, so please ask.

What is still missing, in priority order. Items that were finished recently keep their place with an [x] so the numbering stays stable; everything else that is done has moved out: what each subsystem does today is in [docs/KNOWN_LIMITATIONS.md](docs/KNOWN_LIMITATIONS.md), what changed is in [CHANGELOG.md](CHANGELOG.md), and why is in the [decision records](docs/TECHNOLOGY_DECISIONS.md).

Legend: **[x]** done · **[~]** in progress · **[ ]** not started · **[!]** needs hardware or access only the maintainer has.

## Direction

1. **Anyone can make a game.** Someone who has never made a game creates a project, adds a player, enemies, pickups, a goal and a HUD, plays it and exports it without writing code. Luau, visual graphs and C++ plugins are the way to go further, never the entry fee.
2. **One engine from 2D to photoreal.** A pixel-art platformer, a 2.5D game and a photoreal body-cam shooter all use the same runtime, editor and project format. Lower-end devices may use cheaper algorithms, but keep the same visual intent.

## Adoption gap map (reviewed 2026-12-20)

Ranked by how many developer workflows a gap blocks and how much it erodes trust, from the code on `main` rather than older status pages. Each item lists what "done" means.

1. [!] **Physical-hardware evidence.** Nothing has run on a physical Android phone, Windows GPU PC or Apple Silicon Mac, so every platform claim is unproven. Done: `tools/hardware/run_validation.sh` results for each device in [docs/HARDWARE_VALIDATION.md](docs/HARDWARE_VALIDATION.md), with frame-time captures. Outranks everything else because it decides whether the engine is usable on its targets at all; it needs real devices, which is where you come in.
2. [~] **GPU cost visibility.** Per-pass GPU milliseconds in Studio's Profiler and `gamut run --profile` on builds with the SDL 3.6 preview (ADR-0500), tested on lavapipe in the `sdl-preview` CI lane. Remaining: move the default SDL pin to 3.6.0 once released and the full suite passes on it (then timings are in every build); record a Metal run and a physical-GPU capture; optionally feed GPU time into dynamic resolution.
3. [x] **Asset import workflow in Studio.** Model import settings got a dialog (ADR-0499), a clip list to rename, split and skip clips (ADR-0574), re-imports on the background queue (ADR-0575), applies changes to several models (ADR-0576), a per-clip loop flag that Animators and controller states follow (ADR-0588) and multi-selection in the Assets panel with bulk move, delete and import settings (ADR-0589), ping-pong clips (ADR-1052) and cancelling an import that has started (ADR-1143).
4. [x] **Same memory in Studio as in the shipped game.** Studio and `gamut run` sample uncompressed textures while exports compress them (ADR-0435), so memory and look differ between editing and shipping. Done: a project setting that previews export compression in Studio, with a memory comparison test. Shipped in ADR-0501 (`rendering.preview_textures`, View > Texture Preview; 256 px material texture 349,524 B cooked vs 87,408 B shipped, same as the export uploads). Open: encoding the first preview off the main thread.
5. [x] **CPU scaling.** No built-in ECS system ran in parallel batches (ADR-0305); particles added components during update. Shipped in ADR-0502: `particles.sync` (serial, structural changes) split from `particles.update`, which now runs in a parallel batch with `audio.update`, `builtin.rotator`, `builtin.uv_scroll` and `builtin.oscillator`; ThreadSanitizer Debug build of the gameplay, particles and audio parallel tests passes with no reports; `gamut_bench_schedule` on a 2-core VM: serial p50 0.196 ms vs parallel 0.144 ms (about 26% less). Open: a TSan CI lane, Luau and plugin systems declaring access, more cores measured.
6. [x] **Multiplayer at scale.** Done in ADR-0506: relevancy now gates variables and replicated components with catch-up on re-entry, a per-client bandwidth cap (token bucket), distance-scaled priority, Project Settings > Multiplayer, and a 100-client soak test (in-memory transport: 8.6 ms mean tick, max 95 kbit/s per client under a 96 kbit/s cap, all relevant pairs converged). Follow-ups: spatial grid for relevancy, distance-based spawn/despawn, soak over real sockets.
7. [~] **Studio developer workflow.** The critical audit in [docs/STUDIO_GAP_AUDIT.md](docs/STUDIO_GAP_AUDIT.md) lists what a programmer misses daily, with acceptance criteria. Done so far: redraw only when needed for remote desktop and battery (ADR-0503), New Script, Open in Code Editor and error-line jumps (ADR-0504), named collision layers and matrix (ADR-0505), editor-only hide and lock (ADR-0509), a Preferences window (ADR-0510), game view sizes (ADR-0511), console variables (ADR-0512, ADR-0513) and Material Editor undo (ADR-0514), String Tables (ADR-0562), grid and snap settings (ADR-0563) and profiler memory snapshots with capture diff (ADR-0565) and prefab mode (ADR-0577). Next: a fresh Studio screenshot and menu audit, version-control view, a frame debugger, a shortcut editor.

## Rendering

- [~] **OpenGL ES 3 fallback** for Android devices without Vulkan.
- [~] **Remaining rendering gaps:** screen-space diffuse GI shipped for High/Ultra (ADR-0564); still open: a world-space radiance cache so off-screen light persists, a half-resolution gather for mobile High, virtualised geometry for film-quality assets, volumetric clouds with multiple scattering.
- [~] **Adaptive geometry and significance budgets:** world statics on retained instance groups, Vulkan compute culling.

## Characters and animation

- [~] **the starter mannequins fidelity:** closer match to the model sheet in every view (plates, helmet, faces), more facial shapes for the bare heads.
- [~] **Animation depth:** weighted layer masks per bone, full-body IK solver for reach and look-at in one pass, motion matching (first version: ADR-0366).
- [~] **Finger animation:** hand pose library and per-finger curl and spread controls in Studio.
- [~] **GNM Head (ADR-1138):** Google's Apache-2.0 head is baked in as `gamut::anatomy::gnm`; next `gamut head --model gnm`, a Creator tab and GNM Prediction as a remote-compute photo fit. See [docs/TECHNOLOGY_SCAN_2026-12.md](docs/TECHNOLOGY_SCAN_2026-12.md).
- [~] **Motion capture pipeline:** FBX takes into `capture` done (ADR-1140), foot-contact cleanup done (ADR-1142, toe pins ADR-1164), root motion extraction done (ADR-1161), Live Link Face receiver, recorder and `gamut face-listen` done (ADR-1162, smoothing ADR-1163), face performance layer done (ADR-1165); next a Studio "Live Face" toggle, a CMU/100STYLE sample pack, then `gamut mocap video.mp4` through SAM 3D Body on remote compute. See [docs/research/2026-12/MOCAP_ANIMATION.md](docs/research/2026-12/MOCAP_ANIMATION.md).
- [ ] **Digital humans and character fidelity:** a major engine initiative covering strand-based hair and simulation, complete facial rigs and morph deformation, natural blinking and eyelids, eye rendering and gaze behaviour, expressive reactions, skin shading, dialogue performance, artist tooling, and scalable quality tiers. This is substantial engine work, not a small polish task. See [docs/DIGITAL_HUMANS.md](docs/DIGITAL_HUMANS.md).

## Vehicles and simulation

- [~] **Vehicles:** tracked vehicles, motorcycles with lean, vehicle audio, networked and LOD-scaled vehicles.
- [ ] **City scale:** a Studio road editor for traffic (lane changes, obstacles, routed driving, pedestrian crossings, congestion-aware routing and curved roads landed in ADR-0289 to ADR-0291, ADR-0293, ADR-0300, ADR-0303 and ADR-0304), crowds handed between baked and full animation, HLOD and impostors.

## Terrain and vegetation

- [~] **Vegetation foundation:** CC0 OBJ blockout meshes and SVG 2D card sources plus a separate catalogue are committed; full species runtime, LOD transitions, wind, biome authoring and brushes remain open. See [docs/VEGETATION_PRODUCTION_SPEC.md](docs/VEGETATION_PRODUCTION_SPEC.md).
- [ ] **Vegetation framework:** extend the existing terrain foliage scatter into species assets with 3D LODs, 2D cards/impostors, hybrid transitions, wind, per-instance fade, spatial clustering, density tiers and biome rules. Preserve deterministic placement and existing `.vterrain` compatibility. See [docs/VEGETATION.md](docs/VEGETATION.md).
- [ ] **First-party vegetation library:** CC0 grass, ground cover, ferns, shrubs, trees, forest-floor props, 2D cards and impostor atlases, with previews, reproducible generation and catalogue integration. See [library/vegetation/README.md](library/vegetation/README.md).
- [ ] **Terrain vegetation authoring:** species palette, paint/erase/replace brushes, filters, density controls, per-stroke undo/redo and a terrain forest sample.

## Studio

- [~] **Studio maturity:** layout polish, undo for every panel, tutorials for each template.
- [~] **Studio reskin:** tokens, brand-amber accent semantics and WCAG-passing hints done (ADR-1141); JetBrains Mono for code and data done (ADR-1160); next field outlines, a Light theme; Lucide icons; viewport at least 45% of the window. See [docs/research/2026-12/STUDIO_UX.md](docs/research/2026-12/STUDIO_UX.md).
- [~] **Day-to-day Studio gaps:** find in files (ADR-1144), an asset size audit (ADR-1145), viewport icons (ADR-1146), a background-task centre (ADR-1147) a notification history (ADR-1148) Script Editor go to definition, references and rename (ADR-1149) hover documentation with signature help (ADR-1150) and a VCS conflict view with blame (ADR-1151) and a Reference Viewer dependency graph (ADR-1152) and data tables with a Studio grid editor (ADR-1153, ADR-1154) and a device simulator with engine safe areas (ADR-1155) and a per-draw frame debugger (ADR-1156) and `.blend` import with a separate GPL "Send to Gamut" Blender add-on (ADR-1157) and curve assets with a Studio Curve Editor (ADR-1158, ADR-1159) done.
- [ ] **Real-time Studio collaboration:** shared sessions, presence, live scene and document editing, conflict-safe operations, permissions, asset transfer and reconnect/recovery. See [docs/COLLABORATION.md](docs/COLLABORATION.md).
- [ ] **Modding:** sandboxed, permissioned plugins, signed mod packages, plugin hot reload.

- [~] **Remote compute (ADR-0508):** Kaggle provider, `gamut-compute` and `gamut compute` done; next a Studio Window > Compute panel, asset-pipeline import of upscaled textures, remote visual-regression and benchmark runs, and a Colab provider once the owner has signed in. See [docs/REMOTE_COMPUTE.md](docs/REMOTE_COMPUTE.md).

## Reliability and release

- [~] **Untrusted input:** coverage-guided fuzzing in a nightly lane.
- [~] **Packaging:** cross-platform export from one machine.
- [!] **Hardware validation:** the editor and every template on a Windows PC with a GPU, an Apple Silicon Mac and an Android phone, with frame-time captures and an updated platform matrix. Linux GPU runs are scripted (`tools/hardware/run_validation.sh`, [docs/HARDWARE_VALIDATION.md](docs/HARDWARE_VALIDATION.md)); the hardware itself is still missing.
- [ ] **iOS, Web and XR:** feasibility first; consoles only with platform-holder access.
- [ ] **1.0:** external usability testing and stable release criteria.

## Working rules

A task is done when the code is on `main`, the tests pass, errors and fallbacks are handled, limits are written in [docs/KNOWN_LIMITATIONS.md](docs/KNOWN_LIMITATIONS.md), and the change is in [CHANGELOG.md](CHANGELOG.md).
