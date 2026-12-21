<p align="center">
  <a href="https://fahthiz.github.io/VICTUS/">
    <img src="assets/brand/readme-hero.svg" alt="VICTUS, with Vix the mascot waving" width="880">
  </a>
</p>

<p align="center">
  One engine, from no-code creation to professional game development.
</p>

<p align="center">
  <a href="https://github.com/FAHTHIZ/VICTUS/actions/workflows/ci.yml"><img src="https://github.com/FAHTHIZ/VICTUS/actions/workflows/ci.yml/badge.svg?branch=main" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-Apache--2.0-C2410C" alt="License: Apache-2.0"></a>
  <a href="docs/PLATFORM_SUPPORT.md"><img src="https://img.shields.io/badge/platforms-Linux%20%7C%20Windows%20%7C%20macOS%20%7C%20Android-3A3D45" alt="Platforms: Linux, Windows, macOS, Android"></a>
</p>

<p align="center">
  <a href="https://fahthiz.github.io/VICTUS/">Learn</a> ·
  <a href="docs/GETTING_STARTED.md">Getting started</a> ·
  <a href="docs/USER_GUIDE.md">User guide</a> ·
  <a href="docs/KNOWN_LIMITATIONS.md">Known limitations</a> ·
  <a href="CONTRIBUTING.md">Contributing</a>
</p>

## About

VICTUS is an open-source game engine for 2D, 3D and hybrid 2.5D games, written in C++20, with its own editor, VICTUS Studio. The engine you use for your first game should still be the engine you use when you know what you are doing: start by assembling a level from ready-made Behaviours without writing code, move on to visual scripts and Luau when you want your own logic, and drop down to C++ and native plugins when you need the engine itself. All four work on the same runtime and the same project, so nothing you made earlier is thrown away.

2D is a first-class workflow in VICTUS, not a flattened 3D mode, and the two mix: a Sprite can stand in a lit 3D world and cast a real shadow, which is how the Hybrid 2.5D template is built.

VICTUS is pre-release software. No version has been tagged and no externally shipped game is recorded yet. What works today, and how well, is written down per subsystem in [Known limitations](docs/KNOWN_LIMITATIONS.md).

<p align="center">
  <img src="docs/images/studio.jpg" alt="VICTUS Studio editing the No-Code Platformer: hierarchy, viewport, inspector with Platformer Movement, and the Getting Started guide" width="100%">
</p>

<table>
  <tr>
    <td width="33%"><img src="docs/images/nocode_platformer.png" alt="The No-Code Platformer template running: player, slime, heart, coins, spikes and a HUD"><br><sub>No-Code Platformer, built only from Behaviours</sub></td>
    <td width="33%"><img src="docs/images/template_hybrid.jpg" alt="The Hybrid 2.5D template: a 2D sprite player, coins and a slime on lit 3D islands with trees, casting shadows"><br><sub>Hybrid 2.5D: sprites lit and shadowed in 3D</sub></td>
    <td width="33%"><img src="docs/images/nocode_3d.jpg" alt="The No-Code 3D Adventure: Orion on grassy islands over glowing lava, with coins, a guard and a HUD"><br><sub>No-Code 3D Adventure</sub></td>
  </tr>
</table>

## Learn with videos

The [VICTUS website](https://fahthiz.github.io/VICTUS/learn/videos.html) has narrated video courses recorded in the real Studio. Each one opens an **empty** project (no template content) and builds a complete, winnable game step by step. The [2D platformer course](https://fahthiz.github.io/VICTUS/learn/video-2d.html) is up; hybrid 2.5D and 3D courses, built the same way, are being recorded. Every click in the videos is replayed by the Studio itself from a timeline in [`tools/website/demos/`](tools/website/demos/), so a course can be re-recorded with one command when the Studio changes. The written lessons beside them cover installing, a Studio tour and exporting a game.

## Four ways to build, one runtime

1. **Behaviours.** Twenty-two ready-made components: Platformer, Top-Down and First-Person Movement, Camera Follow, Health, Hazard, Collectible, Spawner, Patrol, Chase, Moving Platform, Jump Pad, Projectile, Shooter, Lifetime, Checkpoint, Goal, Trigger, Game Rules (score, lives, timer and HUD), Flashlight, Light Flicker and Conversation, plus an Inventory. Add one to an object and it starts acting that way. The Inspector's **Make it a...** menu sets up eighteen roles in one click: Player, Enemy, Coin, Hazard, Checkpoint, Goal, Moving Platform, Key, Door, Sign, Jump Pad, Switch, Talker, First-Person Player, Flashlight, Flickering Light, Battery and Scare.
2. **Visual scripting.** Node graphs that compile to Luau: functions, custom events, Delay and loops, comment frames, node breakpoints and live pin values in the editor.
3. **Luau.** Sandboxed scripts with memory and time budgets, hot reload, a versioned engine API ([Script API](docs/SCRIPT_API.md)) and a source debugger over the Debug Adapter Protocol (`victus debug-adapter`, with a [VS Code extension](tools/vscode-victus/README.md)).
4. **C++ and native plugins.** The engine's own C++ API, and plugins loaded through a versioned C ABI ([Plugins](docs/PLUGINS.md)).

Every Behaviour sends events (`collected`, `died`, `triggered`, `game_won` and others), so scripts and graphs can react to a no-code level without replacing it.

## Getting started

### Build from source

```bash
git clone https://github.com/FAHTHIZ/VICTUS.git && cd VICTUS
tools/setup/install_deps.sh          # Linux/macOS toolchain (Windows: Visual Studio 2022, see the guide)
python3 tools/setup/check_env.py     # verify the toolchain
cmake --preset release && cmake --build --preset release

B=build/release/bin
$B/victus new MyGame --template empty2d  # start from zero, or: nocode, nocode3d, hybrid, 3d, 2d ...
$B/victus_editor MyGame                  # open it in VICTUS Studio
$B/victus run MyGame                     # or play it directly
$B/victus export MyGame --out MyGame-export && ./MyGame-export/MyGame
```

CMake fetches every dependency from pinned, hash-verified archives; no account or sign-in is needed. For development use the `dev` preset (`cmake --preset dev && cmake --build --preset dev && ctest --preset dev`); the other presets (`release-lto`, `asan`, `tsan`), Windows notes and troubleshooting are in [Getting started](docs/GETTING_STARTED.md).

### Your first game

1. Open `victus_editor`, choose **New Project**, pick **No-Code Platformer** and press **Create Project**.
2. Press **Play**. The level is already a game: run with A/D, jump with Space, stomp slimes, collect coins and reach the flag. Click the viewport first so the game gets the keyboard.
3. Stop, select the Player and change **Platformer Movement** in the Inspector. Raise Jump Speed, or set Max Jumps to 3.
4. Select any object and use **Add Component > Behaviours**, or **Make it a...**, to turn it into an Enemy, Coin, Hazard or Jump Pad.
5. Use **File > Export Game** to write a standalone build you can send to a friend.

Prefer a blank page? Pick **Empty 2D** or **Empty 3D** and follow the video courses on the website. The Getting Started panel inside Studio walks through the same first steps.

## Templates and samples

`victus templates` lists them; every template is also a card on the Studio start screen.

| Template | Command | What you get |
|---|---|---|
| Empty 2D | `--template empty2d` | An orthographic camera and a light. Nothing else: the start of the 2D video course |
| Empty 3D | `--template empty` | A camera and a sun. The start of the 3D and hybrid video courses |
| No-Code Platformer | `--template nocode` | A complete side-scrolling level made only from Behaviours: double jump, coins, slimes, spikes, checkpoint, goal and a HUD |
| No-Code 3D Adventure | `--template nocode3d` | A third-person obstacle course over lava with an animated character, a patrolling robot and a turret |
| Hybrid 2.5D | `--template hybrid` | Pixel-art sprites on lit 3D islands with procedural trees and real sun shadows |
| First-Person Explorer | `--template firstperson` | A sunny first-person course: WASD and mouse look, steps, ledges, coins and a goal |
| Horror Hallway | `--template horror` | A dark first-person hallway with failing lamps, volumetric fog, film grain and a flashlight battery |
| Body Cam Night Shift | `--template bodycam` | A rainy night through a distorted body camera with a REC overlay; find three pieces of evidence |
| 2D Game | `--template 2d` | A Box2D platformer whose gameplay is written in Luau |
| 3D Scene | `--template 3d` | A third-person Orion or Nova starter character, a navmesh companion, physics crates, a gate, particles, prefabs and save games |
| Simulation | `--template simulation` | 576 entities driven by native systems |
| Multiplayer Arena | `--template multiplayer` | A networked coin arena: host with `victus serve`, join with `victus run --connect` |

Each command is `victus new MyGame --template ...`. The sample games in [`samples/`](samples/) are finished games made with engine features alone, and CTest plays each of them to the end headlessly (`ctest -L samples`):

- [Ruin Runner](samples/platformer/README.md): a three-level 2D platformer.
- [Robot Arena](samples/arena/README.md): five waves of androids that chase you over the navmesh.
- [Dungeon Crawler](samples/dungeon_crawler/README.md): generated tilemap floors, gems and slimes.
- [Hello Vix](samples/hello_vix/README.md): one scene with the animated mascot; press 1 or 2 to play its Wave and Celebrate clips.
- [Reference scenes](samples/reference_scenes/README.md): deterministic scenes for perceptual rendering checks.

<table>
  <tr>
    <td width="50%"><img src="docs/images/sample_arena.jpg" alt="Robot Arena: Orion fights crimson Nova androids in a third-person arena with pillars and a wave HUD"><br><sub><a href="samples/arena/README.md">Robot Arena</a></sub></td>
    <td width="50%"><img src="docs/images/sample_dungeon.png" alt="Dungeon Crawler: a pixel-art hero and slime in a stone maze"><br><sub><a href="samples/dungeon_crawler/README.md">Dungeon Crawler</a></sub></td>
  </tr>
</table>

## What is in the engine

The engine is 34 modules under [`engine/`](engine/), each with its own public headers, plus the Studio in [`editor/`](editor/), the `victus` command-line tool in [`tools/cli/`](tools/cli/) and the standalone player in [`apps/`](apps/). Maturity varies a lot: the table in [Known limitations](docs/KNOWN_LIMITATIONS.md) rates each subsystem as Usable, Beta, Experimental, Incomplete or Missing and names the tests behind the rating. No subsystem is rated production-ready.

- **Rendering** (`render`, `rhi`, `shadercompiler`). One render graph over SDL_GPU (Vulkan and Metal; Direct3D 12 is opt-in and limited to built-in shaders) with an OpenGL ES 3 fallback. Clustered forward PBR with clear coat, sheen, anisotropy and subsurface layers, cascaded and local shadows, contact shadows, baked lightmaps and SH light probes, reflection probes, IBL, a physical sky, SSAO, screen-space reflections, volumetric fog and clouds, weather, water, decals, mirrors, TAA and temporal upscaling, white balance, LODs and occlusion culling. Materials are `.vmat` assets, material graphs or GLSL surface shaders compiled at run time with a disk cache. Low to Ultra quality tiers let one scene target desktops and phones. There is no dynamic global illumination.
- **2D** (`render`, `tilemap`, `navigation`). Sprite batching, sprite sheets and sprite animation, tilemaps with autotiling, pixel-art sampling, 2D lights with normal maps and shadow casters, 2D grid navigation, and Sprites that can billboard and cast shadows in 3D scenes.
- **Gameplay** (`ecs`, `scene`, `gameplay`, `gameui`, `ui`, `text`). Archetype ECS with ordered systems and simulation LOD, scenes with stable IDs, prefabs with overrides, nested prefabs and variants, input actions with gamepad and touch, save games with checkpoints, attributes and tags, localisation with shaped bidirectional text, and an in-game UI toolkit (canvases, layout, buttons, sliders, toggles, text fields, scroll views).
- **Physics** (`physics`). Jolt for 3D and Box2D for 2D: rigid bodies, triggers, queries, joints, character controllers, convex and mesh colliders, terrain heightfields, ragdolls, cloth, destruction and vehicles.
- **AI and navigation** (`ai`, `navigation`, `traffic`). Recast/Detour navmeshes, agents with avoidance and off-mesh links, behaviour trees with perception and a visual editor, and a lane-graph traffic system (experimental).
- **Animation and characters** (`animation`, `human`, `groom`, `sequencer`). GPU skinning, `.vanim` state machines with blend spaces, layers, IK and foot placement, retargeting, morph targets, spring bones, motion matching, procedural eyes and facial expression, lip sync, a body-shape creator, the MIMIC parametric human generator, strand hair grooms and a timeline sequencer for cutscenes. Orion and Nova are ready-made starter characters ([Characters](docs/CHARACTERS.md)).
- **Worlds** (`terrain`, `procgen`, `world`). Heightmap terrain with sculpt and paint tools and foliage scatter, procedural trees and a seeded procedural city, and world streaming in cells (all experimental).
- **Audio** (`audio`). miniaudio with 3D spatialisation, streaming, buses, voice budgets, reverb zones and acoustic materials.
- **Dialogue** (`script`). `.vdlg` screenplays with choices, conditions, variables and events, played by the Conversation Behaviour ([Dialogue](docs/DIALOGUE.md)).
- **Multiplayer** (`net`). Server-authoritative sessions over ENet, encrypted by default, with prediction, interpolation, delta snapshots, lag compensation, listen servers and a dedicated `victus serve`. Tested on loopback only so far.
- **Assets** (`assets`, `library`). Stable UUIDs with `.meta` files, a cooked cache, textures with BC/ASTC compression, glTF, FBX and OBJ, audio, meshoptimizer LODs, a [photo-to-mesh](docs/PHOTO_MESH.md) tool, and an Asset Store with the first-party [VICTUS Library](library/README.md) (CC0 characters, props, vegetation and animations) plus open CC0/CC BY providers, with per-asset licence tracking.
- **Studio** (`editor`). Start screen with template previews and guided lessons, docked layouts, gizmos, undo, multi-select, Make it a... roles, asset browser with drag-and-drop import, material graphs, visual script and behaviour tree editors, terrain tools, tile painter, UI editor, sequencer, Problems panel, command palette, profiler, play-in-editor (with networked clients) and autosave with recovery.
- **Shipping** (`player`, `platform`, `runtime`, `plugin`). `victus export` builds compressed, optionally signed `.vpak` packs and a standalone player; Android APK packaging; `victus check` validation; capture and replay for regression tests; crash reports and `victus diagnose` bundles; native plugins.

Third-party libraries are pinned, hash-verified and kept behind VICTUS-owned interfaces. The full list and licences are in [Third-party licenses](docs/THIRD_PARTY_AND_LICENSES.md); the design is described in [Architecture](docs/ARCHITECTURE.md).

## The `victus` command-line tool

| Command | What it does |
|---|---|
| `new`, `templates`, `info` | Create a project from a template, list templates, show a project's settings and assets |
| `import`, `check`, `migrate` | Import changed assets, validate scenes and scripts, upgrade files from older versions |
| `run`, `simulate` | Play a scene (with screenshots, video capture, profiling, multiplayer), or run gameplay headless |
| `serve` | Host a dedicated multiplayer server |
| `export`, `pack` | Package a runnable game folder; sign, verify and list `.vpak` packs |
| `bake-lighting`, `world` | Bake lightmaps and probes; split a scene into streamed world cells |
| `library` | Search and install Asset Store content into a project |
| `human`, `photo`, `skeleton`, `character-check` | Generate MIMIC humans, make a mesh from a photo, inspect and migrate skeletons |
| `sprites` | Pack a folder of images into a sprite atlas, import Aseprite or TexturePacker sheets |
| `compute` | Run GPU jobs (texture upscaling) locally or on a remote provider ([Remote compute](docs/REMOTE_COMPUTE.md)) |
| `strings`, `script-api`, `plugins` | Localisation keys, the frozen Luau API, native plugins |
| `compare`, `diagnose`, `debug-adapter` | Perceptual image diffs, diagnostics bundles, the script debugger |
| `version` | Print the engine and script API versions |

Run `victus <command> --help` for options.

## Status

VICTUS builds on Linux, Windows and macOS, and the Android player is packaged in CI. Studio is usable on Linux; nobody has used it on Windows or macOS yet. Every rendering result so far comes from Mesa's software renderers or CI's virtualised Apple GPU, so performance on physical GPUs and phones is not yet measured, and the Android build has not been installed on a device. Multi-user collaboration in Studio, iOS, Web, XR and consoles are not started.

- [Known limitations](docs/KNOWN_LIMITATIONS.md): the maturity of each subsystem and its concrete limits.
- [Platform support](docs/PLATFORM_SUPPORT.md): what has actually been built and run on each platform.
- [Roadmap](ROADMAP.md) and [Changelog](CHANGELOG.md): what is next and what changed.

## Documentation

All documents are also browsable on the [website's documentation pages](https://fahthiz.github.io/VICTUS/docs/).

- Learning: the [video courses and lessons](https://fahthiz.github.io/VICTUS/) (source in [`website/`](website/)), [Getting started](docs/GETTING_STARTED.md) and the [User guide](docs/USER_GUIDE.md).
- Making games: [Luau script reference](docs/SCRIPT_REFERENCE.md), [Script API versioning](docs/SCRIPT_API.md), [Plugins](docs/PLUGINS.md), [Gameplay AI](docs/AI.md), [Animation](docs/ANIMATION.md), [Sequencer](docs/SEQUENCER.md), [Dialogue](docs/DIALOGUE.md), [Characters](docs/CHARACTERS.md), [Digital humans](docs/DIGITAL_HUMANS.md), [Groom](docs/GROOM.md), [Vegetation](docs/VEGETATION.md), [Photo to mesh](docs/PHOTO_MESH.md), [Android](docs/ANDROID.md) and [Diagnostics](docs/DIAGNOSTICS.md).
- Engine internals: [Architecture](docs/ARCHITECTURE.md), [Performance](docs/PERFORMANCE_STRATEGY.md), [Visibility and residency](docs/VISIBILITY_AND_RESIDENCY.md), [Hardware validation](docs/HARDWARE_VALIDATION.md), [Release process](docs/RELEASE_PROCESS.md), [Engine ownership and component research](docs/ENGINE_OWNERSHIP_AND_RESEARCH.md) with its [component matrix](docs/ENGINE_COMPONENT_MATRIX.md), and the [decision records](docs/TECHNOLOGY_DECISIONS.md) cited as ADR numbers in the code.

## Community and contributing

Bug reports, ideas and pull requests are welcome. Start with [CONTRIBUTING.md](CONTRIBUTING.md) for the build, test and commit conventions, and [SUPPORT.md](SUPPORT.md) for where to ask questions. Please report security issues privately as described in [SECURITY.md](SECURITY.md). Everyone taking part is expected to follow the [Code of Conduct](CODE_OF_CONDUCT.md).

The name, logo, colours and Vix the mascot are described in [Brand](docs/BRAND.md); the study of the name is in [Naming](docs/NAMING.md). Vix is also an animated 3D character in the [VICTUS Library](library/README.md#characters) (CC0, ten clips), used by the Hello Vix sample.

<p align="center"><img src="library/characters/victus_vix_clips.png" alt="One frame from each of 3D Vix's ten animation clips" width="800"></p>

## License

VICTUS is licensed under the [Apache License 2.0](LICENSE). Third-party components keep their own licences and notices; see [Third-party licenses](docs/THIRD_PARTY_AND_LICENSES.md).
