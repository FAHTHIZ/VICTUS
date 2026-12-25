# The Gamut journey

> Author's note: This is the path I wish someone had handed me the first time I opened a game engine.
> Start at chapter one and walk. By the end you will have built a no-code platformer, a scripted 3D
> game, an online arena and an exported build a friend can run. After that it's up to you how
> ridiculous it gets. Bring snacks.

The [Getting started](../GETTING_STARTED.md) page gets Gamut running. The [User guide](../USER_GUIDE.md)
and the [Luau reference](../SCRIPT_REFERENCE.md) list everything Gamut can do. The journey sits
between them. It's a guided route, in order, where each chapter builds something you can play and
then explains why it works. Every API, component and command it uses was checked against the
engine source, so if a snippet doesn't run, that's a bug in the page and we'd like to hear about it.

## The map

| Stage | Chapter | You will build | Time |
|---|---|---|---|
| Base camp | [1. Set up your machine](01-setup.md) | Gamut built from source, the Studio open, a template running | 1 hour (mostly the compiler) |
| No code | [2. Your first game, no code](02-first-game-without-code.md) | A 2D platformer with coins, enemies, lives and a goal flag | 30 minutes |
| No code | [3. Into the third dimension](03-going-3d.md) | A 3D adventure, a first-person explorer and a horror hallway | 45 minutes |
| Code | [4. Your first scripts](04-first-scripts.md) | A coin rush mode with combos, a dash ability and a boss that spawns minions | 1 to 2 hours |
| Code | [5. Game systems](05-game-systems.md) | Health and stats, inventory, locked doors, dialogue, smart enemies, saves, levels | An afternoon |
| Content | [6. Worlds and content](06-worlds-and-content.md) | An imported, textured, terrain-sculpted, streamed outdoor level | An afternoon |
| Polish | [7. Feel and polish](07-feel-and-polish.md) | Particles, cameras, post effects, audio mixing, menus, a HUD and translations | An afternoon |
| Online | [8. Multiplayer](08-multiplayer.md) | A networked arena you host and join, tested under a bad connection | 1 to 2 hours |
| Quality | [9. Testing and performance](09-testing-and-performance.md) | Automated playtests, recorded regressions and a profile of your game | 1 hour |
| Ship | [10. Shipping](10-shipping.md) | A signed desktop build, an Android APK, a web build and CI | 1 hour |
| Summit | [11. Recipes for big games](11-recipes-for-big-games.md) | Blueprints for horror, open-world driving, action RPG, roguelike and co-op shooters | As long as you like |

You can skip around. If you already write code, read chapter 2 quickly anyway. The Behaviours it
introduces are the same building blocks your scripts will talk to in chapter 4, and knowing them
saves you writing a lot of code you don't need.

## How the chapters work

Every chapter has the same shape:

1. A short note on what you're about to make and why it matters.
2. Steps you can follow in the Studio or the terminal. Studio paths look like Window > Terrain Tools.
3. Code you can paste. Luau goes in `assets/scripts/` and is attached through a Script component.
4. A "why it works" section that ties it back to the engine.
5. Things to try. These are the bits where your game stops looking like the tutorial.

Commands assume you built the `studio` or `dev` preset and set a shortcut to the binaries:

```bash
B=build/dev/bin        # or build/studio/bin, build/release/bin
```

## Where to get help

1. Press F2 in the Studio for plain-language help topics with search.
2. The Problems panel (next to the Console) and `$B/gamut check MyGame` point at broken scripts, missing
   files and bad references, with the fix.
3. [Discussions](https://github.com/FenXtD/gamut/discussions) for questions, and
   [issues](https://github.com/FenXtD/gamut/issues) for bugs. A tiny project that reproduces the
   problem gets it fixed fastest.
