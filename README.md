<p align="center">
  <a href="https://fahthiz.github.io/gamut/">
    <img src="assets/brand/png/readme-hero.png" alt="Gamut: the Gamut identity mark beside the GAMUT wordmark, real-time 3D engine" width="880">
  </a>
</p>

<p align="center">
  An open-source engine for 2D, 3D and 2.5D games, with its own editor, Gamut Studio.
</p>

<p align="center">
  <a href="https://github.com/FAHTHIZ/gamut/actions/workflows/ci.yml"><img src="https://github.com/FAHTHIZ/gamut/actions/workflows/ci.yml/badge.svg?branch=main" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-Apache--2.0-C2410C" alt="License: Apache-2.0"></a>
  <a href="docs/PLATFORM_SUPPORT.md"><img src="https://img.shields.io/badge/platforms-Linux%20%7C%20Windows%20%7C%20macOS%20%7C%20Android%20%7C%20Web-3A3D45" alt="Platforms: Linux, Windows, macOS, Android, Web (experimental)"></a>
</p>

<p align="center">
  <a href="docs/GETTING_STARTED.md">Getting started</a> ·
  <a href="docs/USER_GUIDE.md">User guide</a> ·
  <a href="#coming-from-unreal-or-unity">Coming from Unreal or Unity</a> ·
  <a href="docs/KNOWN_LIMITATIONS.md">Known limitations</a> ·
  <a href="CONTRIBUTING.md">Contributing</a>
</p>

<p align="center">
  <img src="docs/images/studio.jpg" alt="Gamut Studio editing the No-Code 3D Adventure: Hierarchy, viewport with the Lit view-mode menu and move gizmo on the player, Inspector with axis-coloured Transform fields, and the Assets panel as a thumbnail grid" width="100%">
</p>

Gamut is a game engine written in C++20. You can build a level from ready-made Behaviours without code, add logic with visual scripts or Luau, and drop down to C++ and native plugins when you need the engine itself. All four run on the same runtime and the same project, so nothing is thrown away when you move up a level.

> **Pre-release.** No version has been tagged and no externally shipped game exists yet. Everything has been tested on software rendering (Mesa lavapipe/llvmpipe), CI's virtual Apple GPU and a headless NVIDIA T4. Gamut has not been tested on consumer GPUs or phones, and the Studio has only been used on Linux. [Known limitations](docs/KNOWN_LIMITATIONS.md) lists what works and how well, per subsystem.

<table>
  <tr>
    <td width="33%"><img src="docs/images/nocode_platformer.png" alt="The No-Code Platformer running: player, slimes, coins, spikes and the score, lives and timer HUD"><br><sub>No-Code Platformer, built only from Behaviours</sub></td>
    <td width="33%"><img src="docs/images/template_hybrid.jpg" alt="The Hybrid 2.5D template running: a pixel-art player on lit 3D islands casting real shadows"><br><sub>Hybrid 2.5D: sprites lit and shadowed in 3D</sub></td>
    <td width="33%"><img src="docs/images/nocode_3d.jpg" alt="The No-Code 3D Adventure running: the starter mannequin on grassy islands over lava with coins and a HUD"><br><sub>No-Code 3D Adventure</sub></td>
  </tr>
</table>

## Quick start

```bash
git clone https://github.com/FAHTHIZ/gamut.git && cd gamut
tools/setup/install_deps.sh          # Linux/macOS toolchain (Windows: Visual Studio 2022, see the guide)
python3 tools/setup/check_env.py     # verify the toolchain
cmake --preset release && cmake --build --preset release

B=build/release/bin
$B/gamut new MyGame --template nocode3d   # or: empty, empty2d, nocode, hybrid, 3d, 2d, firstperson ...
$B/gamut_editor MyGame                    # open it in Gamut Studio
$B/gamut run MyGame                       # or play it directly
$B/gamut export MyGame --out MyGame-export && ./MyGame-export/MyGame
```

CMake fetches every dependency from pinned, hash-verified archives. There are no prebuilt downloads yet, so the first build takes about 20 to 40 minutes on a desktop and about 1.5 hours on a 2-core machine. For development use `cmake --preset dev && cmake --build --preset dev && ctest --preset dev`. The `release-lto`, `asan` and `tsan` presets, Windows notes and troubleshooting are in [Getting started](docs/GETTING_STARTED.md).

**First five minutes in Studio:** choose **New Project**, pick **No-Code Platformer** and press **Play** (Ctrl+P or Alt+P). Stop, select the Player and change **Platformer Movement** in the Inspector. Select any object and use **Add Component** or **Make it a...** to turn it into an Enemy, Coin, Hazard or Jump Pad. **File > Export Game** writes a standalone build.

## Coming from Unreal or Unity

Gamut Studio uses the same mouse and keyboard conventions as the big engines, so most habits carry over.

| Unreal Engine | Unity | Gamut Studio |
|---|---|---|
| Level | Scene | Scene (`.vscene`) |
| Actor + Components | GameObject + Components | Entity + Components (archetype ECS underneath) |
| Outliner | Hierarchy | **Hierarchy**, with eye and lock toggles per row |
| Details | Inspector | **Inspector**, with X/Y/Z colour-coded vectors, a settings filter and Add Component |
| Content Browser | Project window | **Assets**, a thumbnail grid or list with folders, filters and drag-and-drop import |
| Blueprint Class | Prefab | Prefab, with overrides, nesting and variants |
| Blueprints (Event Graph) | Visual Scripting | Visual scripts (node graphs that compile to Luau) |
| C++ gameplay code | C# scripts | Luau scripts (sandboxed, hot reload, debugger) or C++ native plugins |
| Material Editor | Shader Graph | Material Editor (material graphs) or GLSL surface shaders |
| Behavior Tree | (packages) | Behaviour Tree editor with perception |
| Sequencer | Timeline | Sequencer |
| Output Log / Message Log | Console | Console / Problems |
| Viewport view modes (Lit, Wireframe, ...) | Draw modes | Viewport **view-mode menu**: Lit, Base Colour, Normals, Roughness, Metallic, Lighting Only, Overdraw, Wireframe, LOD Colouring |
| Play In Editor (Alt+P) | Play (Ctrl+P) | Play: **Ctrl+P** or **Alt+P**; F6 steps one paused frame |
| W / E / R, F, End | W / E / R, F | W / E / R move/rotate/scale, T world/local, F frame selection, End drop to floor |
| Ctrl+D, H | Ctrl+D | Ctrl+D duplicate, H hide, Alt+H show all hidden |

Every shortcut can be rebound under **Edit > Preferences > Shortcuts**, and **Ctrl+Shift+P** opens a command search over every menu item. Studio has three experience levels: **Guided** (fewer settings, with tips), **Creator** (the default) and **Expert** (every setting, IDs and denser panels). People moving from another engine usually want Expert.

## Four ways to build, one runtime

1. **Behaviours.** Twenty-two ready-made components such as Platformer, Top-Down and First-Person Movement, Camera Follow, Health, Hazard, Collectible, Spawner, Patrol, Chase, Moving Platform, Projectile, Checkpoint, Goal, Trigger, Game Rules (score, lives, timer, HUD), Conversation and Inventory. **Make it a...** in the Inspector sets up eighteen common roles in one click (Player, Enemy, Coin, Door, Key, Switch, Jump Pad and others).
2. **Visual scripting.** Node graphs that compile to Luau, with functions, custom events, Delay, loops, comment frames, breakpoints and live pin values.
3. **Luau.** Sandboxed scripts with memory and time budgets, hot reload, a versioned API ([Script API](docs/SCRIPT_API.md)) and a source debugger over the Debug Adapter Protocol, with a [VS Code extension](tools/vscode-gamut/README.md).
4. **C++ and native plugins.** The engine's C++ API, plus plugins loaded through a versioned C ABI ([Plugins](docs/PLUGINS.md)).

Every Behaviour sends events (`collected`, `died`, `triggered`, `game_won` and others), so scripts and graphs can react to a no-code level without replacing it.

## What is in the engine

There are 36 modules under [`engine/`](engine/), plus the Studio in [`editor/`](editor/), the `gamut` command-line tool in [`tools/cli/`](tools/cli/) and the standalone player in [`apps/`](apps/). Maturity varies. [Known limitations](docs/KNOWN_LIMITATIONS.md) and the [completion matrix](ENGINE_COMPLETION_MATRIX.md) rate every subsystem and name the tests behind each rating.

- **Rendering.** One render graph over SDL_GPU: Vulkan and Metal, Direct3D 12 opt-in for built-in shaders, and an OpenGL ES 3 fallback. Features:
  - clustered forward PBR with clear coat, sheen, anisotropy and subsurface layers
  - cascaded, local and contact shadows
  - lightmaps, SH light probes, reflection probes and IBL
  - screen-space GI (High and Ultra)
  - a physical sky, SSAO, SSR, volumetric fog and clouds, weather, water, decals and mirrors
  - TAA and temporal upscaling
  - LODs, occlusion culling and cluster-based virtualised geometry (experimental)
  
  Quality tiers from Low to Ultra let one scene target desktops and phones.
- **2D.** Sprite batching and animation, packed atlases, tilemaps with autotiling, pixel-art sampling, 2D lights with normal maps and shadows, and 2D grid navigation. Sprites can also stand lit and shadowed in 3D scenes.
- **Gameplay.** Archetype ECS with parallel systems, scenes with stable IDs, prefabs with overrides and variants, input actions with gamepad and touch, save games, attributes and tags, localisation with shaped bidirectional text, and an in-game UI toolkit.
- **Physics.** Jolt for 3D and Box2D for 2D: rigid bodies, triggers, queries, joints, character controllers, ragdolls, cloth, destruction and vehicles.
- **AI and navigation.** Recast/Detour navmeshes with avoidance and off-mesh links, behaviour trees with perception, and lane-graph traffic (experimental).
- **Animation and characters.** GPU skinning, state machines with blend spaces, layers, IK and foot placement, retargeting, morph targets, spring bones, motion matching, lip sync, strand hair, the MIMIC parametric human generator and two ready-made starter mannequins ([Characters](docs/CHARACTERS.md)).
- **Worlds.** Heightmap terrain with sculpt, paint and foliage scatter, procedural trees and cities, and world streaming in cells (experimental).
- **Audio.** miniaudio with 3D spatialisation, streaming, buses, voice budgets, reverb zones and acoustic occlusion.
- **Multiplayer.** Server-authoritative sessions over ENet, encrypted by default, with prediction, interpolation, delta snapshots, lag compensation, listen servers and a dedicated `gamut serve`. Tested on loopback only so far.
- **Assets.** Stable UUIDs with `.meta` files, a cooked cache, BC/ASTC texture compression, and import of glTF (including Draco and meshopt), FBX and OBJ. Also an Asset Store with the first-party [Gamut Library](library/README.md) and open CC0/CC BY providers, with licences tracked per asset.
- **Shipping.** `gamut export` builds compressed, optionally signed `.vpak` packs with a standalone player for desktop, plus Android APK packaging and an experimental Web (WebAssembly + WebGL 2) target ([Web](docs/WEB.md)). Also capture/replay regression tests, crash reports and `gamut diagnose` bundles.

Third-party libraries are pinned, hash-verified and kept behind Gamut-owned interfaces ([Third-party licenses](docs/THIRD_PARTY_AND_LICENSES.md), [Architecture](docs/ARCHITECTURE.md)).

## Templates and samples

| Template | `gamut new --template` | What you get |
|---|---|---|
| Empty 3D / Empty 2D | `empty` / `empty2d` | A camera and a sun (3D), or an orthographic camera (2D), and nothing else |
| No-Code Platformer | `nocode` | A side-scrolling level made only from Behaviours: double jump, coins, slimes, spikes, checkpoint, goal and HUD |
| No-Code 3D Adventure | `nocode3d` | A third-person obstacle course over lava with a patrolling robot, a turret, coins and a gate |
| Hybrid 2.5D | `hybrid` | Pixel-art sprites on lit 3D islands with procedural trees and real sun shadows |
| First-Person Explorer | `firstperson` | WASD and mouse look, steps, ledges, coins and a goal |
| Horror Hallway | `horror` | Failing lamps, volumetric fog, film grain and a flashlight battery |
| Body Cam Night Shift | `bodycam` | A rainy night through a distorted body camera; find three pieces of evidence |
| 2D Game / 3D Scene | `2d` / `3d` | Luau-scripted starters on Box2D and Jolt, with a navmesh companion, prefabs and save games in 3D |
| Simulation | `simulation` | 576 entities driven by native systems |
| Multiplayer Arena | `multiplayer` | A networked coin arena: host with `gamut serve`, join with `gamut run --connect` |

The games in [`samples/`](samples/) are made with engine features alone, and CTest plays each one to the end headlessly (`ctest -L samples`): [Ruin Runner](samples/platformer/README.md) (three-level 2D platformer), [Robot Arena](samples/arena/README.md) (waves of navmesh androids) and [Dungeon Crawler](samples/dungeon_crawler/README.md) (generated tilemap floors).

<table>
  <tr>
    <td width="50%"><img src="docs/images/sample_arena.jpg" alt="Robot Arena running: the player mannequin facing androids in a third-person arena with a wave HUD"><br><sub><a href="samples/arena/README.md">Robot Arena</a></sub></td>
    <td width="50%"><img src="docs/images/sample_dungeon.png" alt="Dungeon Crawler running: a pixel-art hero in a generated stone maze"><br><sub><a href="samples/dungeon_crawler/README.md">Dungeon Crawler</a></sub></td>
  </tr>
</table>

## The `gamut` command-line tool

| Command | What it does |
|---|---|
| `new`, `templates`, `info` | Create a project, list templates, show a project's settings and assets |
| `import`, `check`, `migrate` | Import changed assets, validate scenes and scripts, upgrade older files |
| `run`, `simulate`, `test` | Play a scene (screenshots, video, profiling, multiplayer), run gameplay headless, run project tests |
| `serve` | Host a dedicated multiplayer server |
| `export`, `pack` | Package a runnable game (desktop, Android, Web); sign, verify and list `.vpak` packs |
| `bake-lighting`, `world` | Bake lightmaps and probes; split a scene into streamed world cells |
| `library` | Search and install Asset Store content |
| `human`, `body`, `photo`, `skeleton`, `character-check` | Characters: MIMIC humans, bodies, photo-to-mesh, skeleton tools |
| `sprites` | Pack sprite atlases, import Aseprite or TexturePacker sheets |
| `merge`, `lock`, `ci` | Three-way merge of scenes, Git LFS locks, CI workflow generation |
| `compute` | GPU jobs locally or on a remote provider ([Remote compute](docs/REMOTE_COMPUTE.md)) |
| `strings`, `strings-sheet`, `script-api`, `plugins` | Localisation, the frozen Luau API, native plugins |
| `compare`, `diagnose`, `debug-adapter` | Perceptual image diffs, diagnostics bundles, the script debugger |

Run `gamut <command> --help` for options.

## Status, honestly

| Area | State |
|---|---|
| Builds | Linux, Windows and macOS in CI; Android APK packaged in CI; Web export experimental |
| Studio | Used daily on Linux; built but never used interactively on Windows or macOS |
| GPUs | Software rasterisers, CI's virtual Apple GPU and a headless NVIDIA T4. No consumer NVIDIA, AMD, Intel, Apple or mobile GPU run yet |
| Phones | APK built; never installed on a device |
| Releases | None tagged; `release.yml` builds archives when the first `v*` tag is pushed |
| Experimental (APIs and files may change, gaps listed in [Known limitations](docs/KNOWN_LIMITATIONS.md)) | Particles and VFX, terrain and foliage, Sequencer, networking, traffic, procedural cities, MIMIC Human and the human generator, groom (hair), motion matching, project tests, RenderDoc capture, Run on Android Device, Web export. Visual scripting is beta |
| Incomplete | Android (packaging works, no device runs) |
| Not started | Consoles, iOS, XR, multi-user editing |

Compared with Unreal or Unity, Gamut has broad features but little real-world use. What it lacks most is mileage: shipped games, physical-hardware validation, a community and prebuilt downloads. [Engine critique](docs/ENGINE_CRITIQUE.md) ranks these gaps, and the [roadmap](ROADMAP.md) orders the work. [Release readiness](docs/RELEASE_READINESS.md) lists what blocks a first official release.

## Documentation

- **Learning:** [Getting started](docs/GETTING_STARTED.md), [User guide](docs/USER_GUIDE.md), [Luau script reference](docs/SCRIPT_REFERENCE.md), and the [website](https://fahthiz.github.io/gamut/).
- **Making games:** [Script API](docs/SCRIPT_API.md), [Plugins](docs/PLUGINS.md), [AI](docs/AI.md), [Animation](docs/ANIMATION.md), [Sequencer](docs/SEQUENCER.md), [Dialogue](docs/DIALOGUE.md), [Characters](docs/CHARACTERS.md), [Digital humans](docs/DIGITAL_HUMANS.md), [Groom](docs/GROOM.md), [Vegetation](docs/VEGETATION.md), [Photo to mesh](docs/PHOTO_MESH.md), [Android](docs/ANDROID.md), [Web](docs/WEB.md), [Diagnostics](docs/DIAGNOSTICS.md).
- **Engine internals:** [Architecture](docs/ARCHITECTURE.md), [Performance](docs/PERFORMANCE_STRATEGY.md), [Visibility and residency](docs/VISIBILITY_AND_RESIDENCY.md), [Hardware validation](docs/HARDWARE_VALIDATION.md), [Release process](docs/RELEASE_PROCESS.md), [Component matrix](docs/ENGINE_COMPONENT_MATRIX.md), and the [decision records](docs/TECHNOLOGY_DECISIONS.md) cited as ADR numbers in the code.

## Contributing

Bug reports, ideas and pull requests are welcome. Start with [CONTRIBUTING.md](CONTRIBUTING.md) for the build, test and commit conventions, and [SUPPORT.md](SUPPORT.md) for where to ask questions. Please report security issues privately as described in [SECURITY.md](SECURITY.md). Everyone taking part is expected to follow the [Code of Conduct](CODE_OF_CONDUCT.md). The name, mark and colours are described in [Brand](docs/BRAND.md).

## License

Gamut is licensed under the [Apache License 2.0](LICENSE). Third-party components keep their own licences and notices; see [Third-party licenses](docs/THIRD_PARTY_AND_LICENSES.md).
