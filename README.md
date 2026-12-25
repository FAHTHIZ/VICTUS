<p align="center">
  <a href="https://fenxtd.github.io/gamut/">
    <img src="assets/brand/png/readme-hero.png" alt="Gamut: the Gamut identity mark beside the GAMUT wordmark" width="880">
  </a>
</p>

<p align="center">
  <a href="https://github.com/FenXtD/gamut/actions/workflows/ci.yml"><img src="https://github.com/FenXtD/gamut/actions/workflows/ci.yml/badge.svg?branch=main" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-Apache--2.0-C2410C" alt="License: Apache-2.0"></a>
  <a href="docs/PLATFORM_SUPPORT.md"><img src="https://img.shields.io/badge/platforms-Linux%20%7C%20Windows%20%7C%20macOS%20%7C%20Android%20%7C%20Web-3A3D45" alt="Platforms: Linux, Windows, macOS, Android, Web (experimental)"></a>
  <a href="https://github.com/FenXtD/gamut/wiki"><img src="https://img.shields.io/badge/docs-wiki-3A3D45" alt="Wiki"></a>
</p>

<p align="center">
  <a href="docs/GETTING_STARTED.md">Getting started</a> ·
  <a href="docs/journey/README.md">The journey</a> ·
  <a href="docs/USER_GUIDE.md">User guide</a> ·
  <a href="docs/README.md">All docs</a> ·
  <a href="docs/KNOWN_LIMITATIONS.md">Known limitations</a> ·
  <a href="CONTRIBUTING.md">Contributing</a>
</p>

## About

Gamut is an open-source game engine for 2D, 3D and the slightly odd space in between, written in
C++20 and shipped with its own editor, Gamut Studio.

You can build a whole level out of ready-made Behaviours without writing a line of code. When that
stops being enough, add a visual script, then Luau, then C++ and native plugins. All four run on the
same runtime and the same project, so moving up a level never means starting over.

<p align="center">
  <img src="docs/images/studio-build-3d.jpg" alt="Gamut Studio with the No-Code 3D Adventure open: Hierarchy on the left, the level in the viewport, the Inspector on the right and the Assets panel below" width="100%">
</p>

> [!WARNING]
> Gamut is pre-release. The only tag is the [0.2.0-rc.1 release candidate](https://github.com/FenXtD/gamut/releases/tag/v0.2.0-rc.1), and nobody has shipped a
> game with it. It has been tested on physical NVIDIA hardware: two Tesla T4 datacenter GPUs on
> Kaggle, using headless Vulkan (no display, swapchain or presentation). It has not yet run on a
> consumer GPU or a phone. Other tested paths include software rendering (Mesa lavapipe and llvmpipe)
> and CI's virtual Apple GPU. Studio has only been used day to day on Linux. File formats and the
> C++ API still change. [Known limitations](docs/KNOWN_LIMITATIONS.md) lists what works and how
> well, subsystem by subsystem. Please read it before you plan a project around Gamut.

> Author's note: I started Gamut in November 2026 because I wanted one engine where a first-timer
> and a graphics programmer could open the same project and both get something done. It is a big
> project and a young one. Some parts are solid, some are held together with tests and optimism,
> and the docs try hard to tell you which is which. If something here is wrong, that is a bug, and
> I would like to hear about it.
>
> Fahim

## Contents

- [What it looks like](#what-it-looks-like)
- [Getting the engine](#getting-the-engine)
- [Your first five minutes](#your-first-five-minutes)
- [Four ways to build a game](#four-ways-to-build-a-game)
- [What is in the box](#what-is-in-the-box)
- [Templates and samples](#templates-and-samples)
- [Coming from Unreal or Unity](#coming-from-unreal-or-unity)
- [The command line](#the-command-line)
- [Where things stand](#where-things-stand)
- [Documentation](#documentation)
- [Community and contributing](#community-and-contributing)
- [License](#license)

## What it looks like

<table>
  <tr>
    <td width="50%"><img src="docs/images/studio-build-2d.jpg" alt="Studio editing the No-Code Platformer: the player selected in a tile level, its Platformer Movement settings in the Inspector"><br><sub>The No-Code Platformer, built only from Behaviours</sub></td>
    <td width="50%"><img src="docs/images/studio-hybrid.jpg" alt="Studio editing the Hybrid 2.5D template: a pixel-art player standing on lit 3D islands"><br><sub>Hybrid 2.5D: pixel-art sprites lit and shadowed in 3D</sub></td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/images/studio-world.jpg" alt="Studio in the World workspace: the lava level in the viewport with the World panel docked beside the Hierarchy"><br><sub>The World workspace, for terrain, lighting and streaming</sub></td>
    <td width="50%"><img src="docs/images/studio-characters.jpg" alt="Studio in the Characters workspace: the Character Creator showing a body preview next to the level"><br><sub>The Characters workspace, with the Character Creator</sub></td>
  </tr>
</table>

Every screenshot above comes straight out of `gamut_editor --screenshot` on CI. No mockups, no
Photoshop. The "Studio screenshots" workflow retakes them whenever the UI changes.

## Getting the engine

Prebuilt Studio and player archives for Windows x86_64, macOS arm64 and Linux x86_64, plus the web
build, are on the [0.2.0-rc.1 pre-release](https://github.com/FenXtD/gamut/releases/tag/v0.2.0-rc.1)
(check them against `SHA256SUMS.txt`). They are unsigned, so Windows SmartScreen and macOS Gatekeeper
warn on first launch. Main moves faster than the release; to build it from source, CMake fetches every dependency from
pinned, hash-verified archives, which means no SDK sign-ins and no "works on my machine" versions.

```bash
git clone https://github.com/FenXtD/gamut.git && cd gamut
tools/setup/install_deps.sh          # Linux or macOS toolchain (Windows: Visual Studio 2022, see the guide)
python3 tools/setup/check_env.py     # tells you what is missing
cmake --preset release && cmake --build --preset release
```

The first build takes 20 to 40 minutes on a desktop and about an hour and a half on a 2-core
machine. Good time to make tea. For development, use the `dev` preset and run the tests:

```bash
cmake --preset dev && cmake --build --preset dev && ctest --preset dev
```

Windows notes, the `release-lto`, `asan` and `tsan` presets and troubleshooting live in
[Getting started](docs/GETTING_STARTED.md).

Only working on one part? Download and build just that module and what it depends on. A physics
checkout is under 3 MB and builds in a few minutes:

```bash
curl -LO https://raw.githubusercontent.com/FenXtD/gamut/main/tools/components/get_gamut.py
python3 get_gamut.py clone physics && cd gamut
cmake -S . -B build -G Ninja -DGAMUT_MODULES=physics && cmake --build build
```

`python3 get_gamut.py list` shows every module. See [Modules](docs/MODULES.md).

## Your first five minutes

```bash
B=build/release/bin
$B/gamut new MyGame --template nocode3d   # or empty, empty2d, nocode, hybrid, 3d, 2d, firstperson...
$B/gamut_editor MyGame                    # open it in Gamut Studio
$B/gamut run MyGame                       # or just play it
$B/gamut export MyGame --out MyGame-export && ./MyGame-export/MyGame
```

In Studio, choose New Project, pick No-Code Platformer and press Play (Ctrl+P or Alt+P). Stop,
select the Player and change Platformer Movement in the Inspector. Make the jump absurdly high. Then
select any object and use Add Component or Make it a... to turn it into an Enemy, Coin, Hazard or
Jump Pad. File > Export Game writes a standalone build you can send to a friend.

## Four ways to build a game

1. Behaviours. Twenty-two ready-made components, among them Platformer, Top-Down and First-Person
   Movement, Camera Follow, Health, Hazard, Collectible, Spawner, Patrol, Chase, Moving Platform,
   Projectile, Checkpoint, Goal, Trigger, Game Rules (score, lives, timer and HUD), Conversation and
   Inventory. Make it a... in the Inspector sets up eighteen common roles in one click.
2. Visual scripting. Node graphs that compile to Luau, with functions, custom events, Delay, loops,
   comment frames, breakpoints and live pin values.
3. Luau. Sandboxed scripts with memory and time budgets, hot reload, a versioned
   [Script API](docs/SCRIPT_API.md) and a source debugger over the Debug Adapter Protocol, with a
   [VS Code extension](tools/vscode-gamut/README.md).
4. C++ and native plugins. The engine's own C++ API, plus plugins loaded through a versioned C ABI
   ([Plugins](docs/PLUGINS.md)).

Every Behaviour sends events (`collected`, `died`, `triggered`, `game_won` and more), so a script can
react to a no-code level without replacing it. Here is a whole script that spins a coin and cheers
when the player picks something up:

```lua
local Spinner = {}
Spinner.speed = 90 -- degrees per second, editable per entity in the Inspector

function Spinner:update(dt)
    self.entity:rotate(vector.create(0, 1, 0), self.speed * dt)
end

function Spinner:on_event(name, payload, sender)
    if name == "collected" then
        log.info("Got one!")
    end
end

return Spinner
```

The full list of callbacks and libraries is in the [Luau script reference](docs/SCRIPT_REFERENCE.md).

## What is in the box

There are 36 modules under [`engine/`](engine/), plus Studio in [`editor/`](editor/), the `gamut`
command-line tool in [`tools/cli/`](tools/cli/) and the standalone player in [`apps/`](apps/).
Maturity varies a lot between them, and [Known limitations](docs/KNOWN_LIMITATIONS.md) and the
[completion matrix](ENGINE_COMPLETION_MATRIX.md) rate each one and name the tests behind the rating.

| Area | Highlights |
|---|---|
| Rendering | One render graph over SDL_GPU (Vulkan, Metal, opt-in Direct3D 12, OpenGL ES 3 fallback). Clustered forward PBR with clear coat, sheen, anisotropy and subsurface; cascaded, local and contact shadows; lightmaps, light probes, reflection probes and IBL; screen-space GI; physical sky, SSAO, SSR, volumetric fog and clouds, weather, water, decals; TAA and temporal upscaling; LODs, occlusion culling and experimental cluster-based geometry. Quality tiers from Low to Ultra. |
| 2D | Sprite batching and animation, packed atlases, autotiling tilemaps, pixel-art sampling, 2D lights with normal maps and shadows, grid navigation. Sprites can also stand lit and shadowed in 3D scenes. |
| Gameplay | Archetype ECS with parallel systems, scenes with stable IDs, prefabs with overrides and variants, input actions with gamepad and touch, save games, attributes and tags, localisation with shaped bidirectional text, an in-game UI toolkit. |
| Physics | Jolt for 3D and Box2D for 2D: rigid bodies, triggers, queries, joints, character controllers, ragdolls, cloth, destruction and vehicles. |
| AI | Recast/Detour navmeshes with avoidance and off-mesh links, behaviour trees with perception, experimental lane-graph traffic. |
| Characters | GPU skinning, state machines with blend spaces, layers, IK and foot placement, retargeting, morph targets, spring bones, motion matching, lip sync, strand hair, the MIMIC human generator and two starter mannequins ([Characters](docs/CHARACTERS.md)). |
| Worlds | Heightmap terrain with sculpt, paint and foliage scatter, procedural trees and cities, experimental world streaming. |
| Audio | miniaudio with 3D spatialisation, streaming, buses, voice budgets, reverb zones and occlusion. |
| Multiplayer | Server-authoritative sessions over ENet, encrypted by default, with prediction, interpolation, delta snapshots, lag compensation and a dedicated `gamut serve`. Only tested over loopback so far. |
| Assets | Stable UUIDs in `.meta` files, a cooked cache, BC and ASTC compression, glTF (with Draco and meshopt), FBX, OBJ and `.blend` (through your Blender) import, and an Asset Store with the first-party [Gamut Library](library/README.md) plus CC0 and CC BY providers, licence tracked per asset. |
| Shipping | `gamut export` builds compressed, optionally signed `.vpak` packs with a standalone desktop player, Android APKs and an experimental Web target ([Web](docs/WEB.md)). Capture and replay regression tests, crash reports and `gamut diagnose` bundles. |

Third-party libraries are pinned, hash-verified and kept behind Gamut-owned interfaces, so swapping
one out later does not mean rewriting the engine ([Third-party licenses](docs/THIRD_PARTY_AND_LICENSES.md),
[Architecture](docs/ARCHITECTURE.md)).

## Templates and samples

| Template | `gamut new --template` | What you get |
|---|---|---|
| Empty 3D / Empty 2D | `empty` / `empty2d` | A camera and a sun, or an orthographic camera, and a lot of potential |
| No-Code Platformer | `nocode` | A side-scroller made only from Behaviours: double jump, coins, slimes, spikes, a checkpoint, a goal and a HUD |
| No-Code 3D Adventure | `nocode3d` | A third-person obstacle course over lava with a patrolling robot, a turret, coins and a gate |
| Hybrid 2.5D | `hybrid` | Pixel-art sprites on lit 3D islands with procedural trees and real sun shadows |
| First-Person Explorer | `firstperson` | WASD and mouse look, steps, ledges, coins and a goal |
| Horror Hallway | `horror` | Failing lamps, volumetric fog, film grain and a flashlight with a battery that never lasts long enough |
| Body Cam Night Shift | `bodycam` | A rainy night through a distorted body camera; find three pieces of evidence |
| 2D Game / 3D Scene | `2d` / `3d` | Luau-scripted starters on Box2D and Jolt, with a navmesh companion, prefabs and save games in 3D |
| Simulation | `simulation` | 576 entities driven by native systems |
| Multiplayer Arena | `multiplayer` | A networked coin arena: host with `gamut serve`, join with `gamut run --connect` |

The games in [`samples/`](samples/) use engine features only, and CTest plays each one to the end
headlessly (`ctest -L samples`), so if a change breaks a level, CI notices before you do:
[Ruin Runner](samples/platformer/README.md) (a three-level 2D platformer),
[Robot Arena](samples/arena/README.md) (waves of navmesh androids) and
[Dungeon Crawler](samples/dungeon_crawler/README.md) (generated tilemap floors).

## Coming from Unreal or Unity

Studio uses the same mouse and keyboard conventions as the big engines, so most of your muscle
memory carries over.

| Unreal Engine | Unity | Gamut Studio |
|---|---|---|
| Level | Scene | Scene (`.vscene`) |
| Actor + Components | GameObject + Components | Entity + Components (archetype ECS underneath) |
| Outliner | Hierarchy | Hierarchy, with eye and lock toggles per row |
| Details | Inspector | Inspector, with colour-coded X/Y/Z fields, a settings filter and Add Component |
| Content Browser | Project window | Assets, a thumbnail grid or list with folders, filters and drag-and-drop import |
| Blueprint Class | Prefab | Prefab, with overrides, nesting and variants |
| Blueprints (Event Graph) | Visual Scripting | Visual scripts (node graphs that compile to Luau) |
| C++ gameplay code | C# scripts | Luau scripts or C++ native plugins |
| Material Editor | Shader Graph | Material Editor (material graphs) or GLSL surface shaders |
| Behavior Tree | (packages) | Behaviour Tree editor with perception |
| Sequencer | Timeline | Sequencer |
| Output Log / Message Log | Console | Console / Problems |
| Viewport view modes | Draw modes | View-mode menu: Lit, Base Colour, Normals, Roughness, Metallic, Lighting Only, Overdraw, Wireframe, LOD Colouring and more |
| Play In Editor (Alt+P) | Play (Ctrl+P) | Ctrl+P or Alt+P; F6 steps one paused frame |
| W / E / R, F, End | W / E / R, F | W / E / R move, rotate and scale, T toggles world and local, F frames the selection, End drops to the floor |
| Ctrl+D, H | Ctrl+D | Ctrl+D duplicates, H hides, Alt+H shows everything hidden |

Every shortcut can be rebound under Edit > Preferences > Shortcuts, and Ctrl+Shift+P opens a command
search over every menu item. Studio has three experience levels: Guided (fewer settings, with tips),
Creator (the default) and Expert (every setting, IDs and denser panels). If you are coming from
another engine, you probably want Expert. For a row-by-row check against the Unreal editor, see
[Unreal editor parity](docs/UNREAL_EDITOR_PARITY.md).

## The command line

| Command | What it does |
|---|---|
| `new`, `templates`, `info` | Create a project, list templates, show a project's settings and assets |
| `import`, `check`, `migrate` | Import changed assets, validate scenes and scripts, upgrade older files |
| `run`, `simulate`, `test` | Play a scene (with screenshots, video, profiling or multiplayer), run gameplay headless, run project tests |
| `serve` | Host a dedicated multiplayer server |
| `export`, `pack` | Package a runnable game for desktop, Android or the Web; sign, verify and list `.vpak` packs |
| `bake-lighting`, `world` | Bake lightmaps and probes; split a scene into streamed world cells |
| `library` | Search and install Asset Store content |
| `human`, `body`, `photo`, `skeleton`, `character-check` | Characters: MIMIC humans, bodies, photo to mesh, skeleton tools |
| `sprites` | Pack sprite atlases, import Aseprite or TexturePacker sheets |
| `merge`, `lock`, `ci` | Three-way merge of scenes, Git LFS locks, CI workflow generation |
| `compute` | GPU jobs locally or on a remote provider ([Remote compute](docs/REMOTE_COMPUTE.md)) |
| `strings`, `strings-sheet`, `script-api`, `plugins` | Localisation, the frozen Luau API, native plugins |
| `compare`, `diagnose`, `debug-adapter` | Perceptual image diffs, diagnostics bundles, the script debugger |

`gamut <command> --help` has the options for each one.

## Where things stand

| Area | State |
|---|---|
| Builds | Linux, Windows and macOS in CI; Android APK packaged in CI; Web export experimental |
| Studio | Used daily on Linux; built but never used interactively on Windows or macOS |
| GPUs | Physical NVIDIA Tesla T4s on Kaggle (headless Vulkan; no display/present), software rasterisers and CI's virtual Apple GPU. Consumer NVIDIA/AMD/Intel/Apple and mobile GPUs remain untested |
| Phones | APK builds; never installed on a device |
| Releases | [0.2.0-rc.1](https://github.com/FenXtD/gamut/releases/tag/v0.2.0-rc.1) (GitHub pre-release built by `release.yml` from the `v0.2.0-rc.1` tag on `release/0.2.0`) |
| Experimental | Particles and VFX, terrain and foliage, Sequencer, networking, traffic, procedural cities, MIMIC, groom, motion matching, project tests, RenderDoc capture, Run on Android Device, Web export. Visual scripting is beta |
| Not started | Consoles, iOS, XR, multi-user editing |

Compared with Unreal, Unity or Godot, Gamut has a long feature list and very little mileage. What it
lacks most is shipped games, broad consumer-hardware validation, a community and a download button.
[Engine critique](docs/ENGINE_CRITIQUE.md) ranks those gaps without being polite about it, the
[roadmap](ROADMAP.md) orders the work, and [release readiness](docs/RELEASE_READINESS.md) lists what
blocks a first official release.

## Documentation

The [documentation index](docs/README.md) lists every page with a one-line summary. The usual
starting points:

- New to Gamut: [the journey](docs/journey/README.md), eleven chapters that take you from installing
  Gamut to shipping a big game. [Getting started](docs/GETTING_STARTED.md), the
  [User guide](docs/USER_GUIDE.md) and the lessons on the [website](https://fenxtd.github.io/gamut/)
  fill in the details.
- Writing gameplay: [Luau script reference](docs/SCRIPT_REFERENCE.md), [Script API](docs/SCRIPT_API.md),
  [AI](docs/AI.md), [Animation](docs/ANIMATION.md), [Dialogue](docs/DIALOGUE.md).
- Extending the engine: [Architecture](docs/ARCHITECTURE.md), [Plugins](docs/PLUGINS.md) and the
  [decision records](docs/TECHNOLOGY_DECISIONS.md), which the code cites as ADR numbers.

The [wiki](https://github.com/FenXtD/gamut/wiki) has a shorter guided tour of the same material.

## Community and contributing

Bug reports, ideas and pull requests are all welcome, including "this paragraph confused me".
[CONTRIBUTING.md](CONTRIBUTING.md) covers the build, the tests and how commits are written, and
[SUPPORT.md](SUPPORT.md) says where to ask what. Questions and show-and-tell go to
[Discussions](https://github.com/FenXtD/gamut/discussions). Please report security problems
privately, as described in [SECURITY.md](SECURITY.md). Everyone is expected to follow the
[Code of Conduct](CODE_OF_CONDUCT.md). The name, mark and colours are described in [Brand](docs/BRAND.md).

## License

Gamut is licensed under the [Apache License 2.0](LICENSE). Your games are yours. Third-party
components keep their own licences and notices; see [Third-party licenses](docs/THIRD_PARTY_AND_LICENSES.md).
