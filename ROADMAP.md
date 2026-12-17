# VICTUS Roadmap

What is still missing, in priority order. Finished work is not listed: what each subsystem does today is in [docs/KNOWN_LIMITATIONS.md](docs/KNOWN_LIMITATIONS.md), what changed is in [CHANGELOG.md](CHANGELOG.md), and why is in the [decision records](docs/TECHNOLOGY_DECISIONS.md).

Legend: **[~]** in progress · **[ ]** not started · **[!]** needs hardware or access only the maintainer has.

## Direction

1. **Anyone can make a game.** Someone who has never made a game creates a project, adds a player, enemies, pickups, a goal and a HUD, plays it and exports it without writing code. Luau, visual graphs and C++ plugins are the way to go further, never the entry fee.
2. **One engine from 2D to photoreal.** A pixel-art platformer, a 2.5D game and a photoreal body-cam shooter all use the same runtime, editor and project format. Lower-end devices may use cheaper algorithms, but keep the same visual intent.

## Rendering

- [~] **OpenGL ES 3 fallback** for Android devices without Vulkan.
- [ ] **Remaining rendering gaps:** ray-traced or screen-space global illumination on high tiers, virtualised geometry for film-quality assets, volumetric clouds with multiple scattering.
- [~] **Adaptive geometry and significance budgets:** world statics on retained instance groups, Vulkan compute culling.

## Characters and animation

- [~] **Orion and Nova fidelity:** closer match to the model sheet in every view (plates, helmet, faces), more facial shapes for the bare heads.
- [~] **Animation depth:** weighted layer masks per bone, full-body IK solver for reach and look-at in one pass, motion matching.
- [~] **Finger animation:** hand pose library and per-finger curl and spread controls in Studio.

## Vehicles and simulation

- [~] **Vehicles:** tracked vehicles, motorcycles with lean, vehicle audio, networked and LOD-scaled vehicles.
- [ ] **City scale:** curved roads and congestion-aware routing for traffic (lane changes, obstacles, shortest-route driving and pedestrian crossings landed in ADR-0289 to ADR-0291 and ADR-0293), crowds handed between baked and full animation, HLOD and impostors.

## Studio

- [~] **Studio maturity:** layout polish, undo for every panel, tutorials for each template.
- [ ] **Real-time Studio collaboration:** shared sessions, presence, live scene and document editing, conflict-safe operations, permissions, asset transfer and reconnect/recovery. See [docs/COLLABORATION.md](docs/COLLABORATION.md).
- [ ] **Modding:** sandboxed, permissioned plugins, signed mod packages, plugin hot reload.

## Reliability and release

- [~] **Untrusted input:** coverage-guided fuzzing in a nightly lane.
- [~] **Packaging:** cross-platform export from one machine.
- [!] **Hardware validation:** the editor and every template on a Windows PC with a GPU, an Apple Silicon Mac and an Android phone, with frame-time captures and an updated platform matrix.
- [ ] **iOS, Web and XR:** feasibility first; consoles only with platform-holder access.
- [ ] **1.0:** external usability testing and stable release criteria.

## Working rules

A task is done when the code is on `main`, the tests pass, errors and fallbacks are handled, limits are written in [docs/KNOWN_LIMITATIONS.md](docs/KNOWN_LIMITATIONS.md), and the change is in [CHANGELOG.md](CHANGELOG.md).
