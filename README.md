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

VICTUS is an open-source game engine for 2D, 3D and hybrid 2.5D games, written in C++20, with its own editor, VICTUS Studio. It is built around a simple idea: the engine you use for your first game should still be the engine you use when you know what you are doing. You can start by assembling a level from ready-made Behaviours without writing any code, move on to visual scripts and Luau when you want your own logic, and drop down to C++ and native plugins when you need the engine itself. All four work on the same runtime and the same project, so nothing you made earlier has to be thrown away.

2D is a first-class workflow in VICTUS, not a flattened 3D mode, and the two can be mixed: the Hybrid 2.5D template puts 2D sprites into a lit 3D world where they cast real shadows.

VICTUS is pre-release software. No version has been tagged and no externally shipped game is recorded yet. What works today, and how well, is written down in [Known limitations](docs/KNOWN_LIMITATIONS.md).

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

## Four ways to build, one runtime

1. **Behaviours.** Twenty-one ready-made components for platformer, top-down and first-person movement, flashlights, flickering lights, health, hazards, pickups, enemies, shooting, spawning, checkpoints, goals and game rules with a HUD. Add one to an object and it starts acting that way. The Inspector's "Make it a..." menu turns any object into a Player, Enemy, Coin, Door and more in one click.
2. **Visual scripting.** Node graphs that compile to Luau: functions, events, Delay and loops, with comment frames, node breakpoints and live pin values in the editor.
3. **Luau.** Sandboxed scripts with memory and time budgets, hot reload, a broad engine API and a source debugger over DAP.
4. **C++ and native plugins.** The engine's own C++ API, and plugins loaded through a versioned C ABI.

Every Behaviour sends events (`collected`, `died`, `triggered`, `game_won` and others), so scripts and graphs can react to a no-code level without replacing it. See [Make a game without code](docs/USER_GUIDE.md), the [Script API](docs/SCRIPT_API.md) and [Plugins](docs/PLUGINS.md).

## Getting started

### Build from source

```bash
git clone https://github.com/FAHTHIZ/VICTUS.git && cd VICTUS
tools/setup/install_deps.sh          # Linux/macOS toolchain (Windows: see the guide)
python3 tools/setup/check_env.py     # verify the toolchain
cmake --preset dev && cmake --build --preset dev && ctest --preset dev

B=build/dev/bin
$B/victus new MyGame --template nocode   # or nocode3d, hybrid, 3d, 2d, simulation, multiplayer
$B/victus_editor MyGame                  # open it in VICTUS Studio
$B/victus run MyGame                     # or play it directly
$B/victus export MyGame --out MyGame-export && ./MyGame-export/MyGame
```

CMake fetches every dependency from pinned, hash-verified archives; no account or sign-in is needed. The other presets (`release`, `release-lto`, `asan`, `tsan`), Windows notes and troubleshooting are in [Getting started](docs/GETTING_STARTED.md).

### Your first game

1. Open `victus_editor`, choose New Project, pick No-Code Platformer and press Create.
2. Press Play. The level is already a game: run with A/D, jump with Space, stomp slimes, collect coins and reach the flag. Click the viewport first so the game gets the keyboard.
3. Stop, select the Player and change Platformer Movement in the Inspector. Raise Jump Speed, or set Max Jumps to 3.
4. Select any object and use Add Component > Behaviours to add Patrol, Chase, Hazard, Collectible or Spawner.
5. Use File > Export Game to write a standalone build you can send to a friend.

The Getting Started panel in Studio walks through the same steps, and the [lessons on the website](https://fahthiz.github.io/VICTUS/) build a whole 2D, 3D or hybrid game with real Studio screenshots.

## What is in the engine

Maturity varies by subsystem. Particles, terrain and foliage, the sequencer and networking are still experimental; [Known limitations](docs/KNOWN_LIMITATIONS.md) has the details.

- **Rendering.** One render graph over SDL_GPU (Vulkan, Metal, D3D12) with an OpenGL ES 3 fallback. Clustered forward PBR with clear coat, sheen, anisotropy and subsurface layers, cascaded and local shadows, baked lightmaps and probes, IBL, physical sky, SSAO, screen-space reflections, volumetric fog and clouds, TAA and temporal upscaling, decals, terrain and foliage, GPU particles, LODs and occlusion culling. Low to Ultra quality tiers let one scene target both desktops and phones. There is no dynamic global illumination.
- **2D.** Sprite batching, sprite sheets and animation, tilemaps with autotiling, pixel-art sampling and 2D lights.
- **Gameplay.** Archetype ECS, scenes with stable IDs, prefabs with overrides, input actions with gamepad support, 2D and 3D character controllers, save games, localisation with shaped and right-to-left text, and in-game UI.
- **Physics.** Jolt for 3D and Box2D for 2D: joints, triggers, convex and mesh colliders, ragdolls, destruction and vehicles.
- **AI.** Recast/Detour navmeshes and crowds, and behaviour trees with perception, a visual editor and a debugger.
- **Animation.** GPU skinning, state machines and blend spaces, IK, layers, retargeting, morph targets, spring bones and a timeline sequencer.
- **Audio.** miniaudio with 3D spatialisation, streaming, buses, voice budgets and reverb sends.
- **Multiplayer.** Server-authoritative sessions over ENet, encrypted by default, with prediction, interpolation, delta snapshots, listen servers and a dedicated `victus serve`. Tested on loopback only so far.
- **Studio.** Start screen with templates, docked layouts, gizmos, undo, multi-select, asset browser with drag-and-drop import, material graphs, terrain tools, UI editor, Problems panel, command palette, profiler and play-in-editor with networked clients.
- **Shipping.** `victus export` builds compressed, optionally signed `.vpak` packs and a standalone player. Android packaging, `victus check` validation, crash reports and per-asset licence tracking are built in.

Third-party libraries are pinned, hash-verified and kept behind VICTUS-owned interfaces. The full list and licences are in [Third-party licenses](docs/THIRD_PARTY_AND_LICENSES.md); the design is described in [Architecture](docs/ARCHITECTURE.md).

## Templates and samples

| Template | Command | What you get |
|---|---|---|
| No-Code Platformer | `victus new MyGame --template nocode` | A complete 2D level made only from Behaviours |
| No-Code 3D Adventure | `victus new MyGame --template nocode3d` | A 3D island level with an animated character, made only from Behaviours |
| Hybrid 2.5D | `victus new MyGame --template hybrid` | 2D sprite characters on lit 3D islands, made only from Behaviours |
| 2D platformer | `victus new MyGame --template 2d` | A Box2D platformer written in Luau |
| 3D | `victus new MyGame --template 3d` | A third-person Orion, Nova or basic mannequin starter character, physics, particles, prefabs and save games |
| Simulation | `victus new MyGame --template simulation` | Hundreds of entities driven by native systems |
| Multiplayer | `victus new MyGame --template multiplayer` | A networked coin arena: host with `victus serve`, join with `victus run --connect` |

The sample games in [`samples/`](samples/) are finished games made with engine features alone, and CTest plays each of them to the end headlessly (`ctest -L samples`).

<table>
  <tr>
    <td width="50%"><img src="docs/images/sample_arena.jpg" alt="Robot Arena: Orion fights crimson Nova androids in a third-person arena with pillars and a wave HUD"><br><sub><a href="samples/arena/README.md">Robot Arena</a>: five waves of androids that chase you over the navmesh</sub></td>
    <td width="50%"><img src="docs/images/sample_dungeon.png" alt="Dungeon Crawler: a pixel-art hero and slime in a stone maze"><br><sub><a href="samples/dungeon_crawler/README.md">Dungeon Crawler</a>: generated tilemap floors, gems and slimes</sub></td>
  </tr>
</table>

To start smaller, [Hello Vix](samples/hello_vix/README.md) is one scene: the animated mascot hovers on a stage, and an animation controller plays its Wave and Celebrate clips when you press 1 or 2.

## Status

VICTUS builds on Linux, Windows and macOS, and the Android player is packaged in CI. Studio is usable on Linux; nobody has used it on Windows or macOS yet. Every rendering result so far comes from Mesa's software renderers or CI's virtualised Apple GPU, so performance on physical GPUs and phones is not yet measured, and the Android build has not been installed on a device. iOS, Web, XR and consoles are not started.

- [Known limitations](docs/KNOWN_LIMITATIONS.md): the maturity of each subsystem and its concrete limits.
- [Platform support](docs/PLATFORM_SUPPORT.md): what has actually been built and run on each platform.
- [Roadmap](ROADMAP.md) and [Changelog](CHANGELOG.md): what is next and what changed.

## Documentation

- Learning: the [step-by-step lessons](https://fahthiz.github.io/VICTUS/) (source in [`website/`](website/)), [Getting started](docs/GETTING_STARTED.md) and the [User guide](docs/USER_GUIDE.md).
- Using VICTUS: [Script API](docs/SCRIPT_API.md), [Plugins](docs/PLUGINS.md), [Gameplay AI](docs/AI.md), [Animation](docs/ANIMATION.md), [Sequencer](docs/SEQUENCER.md), [Characters](docs/CHARACTERS.md), [Photo to mesh](docs/PHOTO_MESH.md), [Android](docs/ANDROID.md) and [Diagnostics](docs/DIAGNOSTICS.md).
- Engine internals: [Architecture](docs/ARCHITECTURE.md), [Performance](docs/PERFORMANCE_STRATEGY.md), [Engine ownership and component research](docs/ENGINE_OWNERSHIP_AND_RESEARCH.md) with its [component matrix](docs/ENGINE_COMPONENT_MATRIX.md) and the [decision records](docs/TECHNOLOGY_DECISIONS.md) cited as ADR numbers in the code.

## Community and contributing

Bug reports, ideas and pull requests are welcome. Start with [CONTRIBUTING.md](CONTRIBUTING.md) for the build, test and commit conventions, and [SUPPORT.md](SUPPORT.md) for where to ask questions. Please report security issues privately as described in [SECURITY.md](SECURITY.md). Everyone taking part is expected to follow the [Code of Conduct](CODE_OF_CONDUCT.md).

The name, logo, colours and Vix the mascot are described in [Brand](docs/BRAND.md); the study of the name is in [Naming](docs/NAMING.md). Vix is also an animated 3D character in the [VICTUS Library](library/README.md#characters) (CC0, ten clips), used by the Hello Vix sample.

<p align="center"><img src="library/characters/victus_vix_clips.png" alt="One frame from each of 3D Vix's ten animation clips" width="800"></p>

## License

VICTUS is licensed under the [Apache License 2.0](LICENSE). Third-party components keep their own licences and notices; see [Third-party licenses](docs/THIRD_PARTY_AND_LICENSES.md).
