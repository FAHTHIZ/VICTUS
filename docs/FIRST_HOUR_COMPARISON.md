# The first hour: Gamut next to other engines

> Author's note: This page follows the official first lesson of six engines side by side. Where
> another engine is friendlier to a beginner, it says so.

This page compares what a complete beginner meets in their first hour with Gamut Studio against the official beginner paths of Unity, Godot, Unreal Engine, GameMaker and Construct 3. It was written on 2026-12-18 after recording both Getting Started lessons end to end (ADR-0396 to ADR-0399). Its purpose is to steer Gamut work, not to market it: where another engine is friendlier, it says so.

## What each engine's official first lesson asks of a beginner

| Engine | Official first lesson | Time | Code needed | What you have at the end |
|---|---|---|---|---|
| Unity | [Unity Essentials pathway](https://learn.unity.com/pathway/unity-essentials?language=en), plus no-code [microgames](https://unity.com/learn/get-started) launched from the Hub | Two weeks for the pathway, 30 minutes per microgame | C# from the Programming Essentials mission; microgames need none | Rooms of a house, then a portfolio build |
| Godot | [Your first 2D game](https://docs.godotengine.org/en/latest/getting_started/first_2d_game/) ("Dodge the Creeps"), after the [Step by step](https://docs.godotengine.org/en/stable/getting_started/step_by_step/) series | Several hours | GDScript; the page assumes programming experience | A complete dodge game with score and HUD |
| Unreal Engine | [Your First Hour in Unreal Engine](https://dev.epicgames.com/documentation/unreal-engine/first-hour-in-unreal-engine?lang=en-US), a video series | About an hour | Blueprints | A small 3D platformer with pickups, HUD, end screen and a packaged build |
| GameMaker | [Hello World](https://manual.gamemaker.io/beta/en/Hello_World.htm) and [Make Your First Platformer](https://gamemaker.io/en/tutorials/your-first-platformer) | Under an hour | GML Visual blocks or GML Code | A one-room platformer: spikes and a flag |
| Construct 3 | [Make Your Own Game](https://www.construct.net/en/make-your-own-game) (11 steps) and the [Beginner's guide](https://www.construct.net/en/tutorials/beginners-guide-to-construct-3-1) | 30 to 60 minutes | None: behaviours plus event sheets | A platformer or a top-down shooter, publishable to the Scirra Arcade |
| Gamut | Getting Started panel inside the Studio: a 2D platformer and a 3D adventure, seven steps each | 5 to 20 minutes | None (Luau and visual scripting come later) | A playable level with a coin, an enemy and a goal, saved |

## Where Gamut is already ahead

- **The lesson lives in the editor and checks itself.** Each step ticks off when the Studio sees it done, and an orange button does the step for you. Unity's in-editor tutorials and microgames are the nearest equivalent; Godot, Unreal, GameMaker and Construct teach from a web page or video in a second window.
- **Nothing to download for the lesson.** Godot's first game starts by downloading an assets archive and editing project settings by hand ([project setup](https://docs.godotengine.org/en/4.4/getting_started/first_2d_game/01.project_setup.html)); Construct's 11-step guide starts with a Kenney asset pack ([Make Your Own Game](https://www.construct.net/en/make-your-own-game)). Gamut lessons use built-in shapes and sprites.
- **2D, 3D and 2.5D in one editor with the same steps.** The 2D and 3D lessons are the same seven steps, so learning one teaches the other. Unity and Godot cover both but with different tutorials; GameMaker and Construct are 2D-first (Construct has 3D shapes but no full 3D renderer); Unreal is 3D-first.
- **No-code gameplay that is not a toy.** Twenty-two behaviour components (movement, health, pickups, enemies, goals, game rules, conversations) cover what Construct's behaviours and event sheets cover in a first lesson, and a project can move to Luau or visual scripts without starting over.
- **Rendering quality out of the box.** The 3D lesson opens with physically based lighting, soft shadows and a sky, without the lighting setup Unreal's and Unity's first lessons spend time on.

## Where Gamut is behind, and what to do about it

1. **No prebuilt download.** Every other engine here installs from a launcher, a download or a browser tab (Construct runs at editor.construct.net). A Gamut beginner has to build from source before the first lesson. This is the single largest first-hour cost. The release workflow (`.github/workflows/release.yml`) already builds and packages Linux, Windows and macOS archives into a draft release; publishing one is an owner decision (docs/RELEASE_PROCESS.md).
2. **No browser or phone target for sharing.** Construct publishes to its arcade and the web in one click, and Unreal's and Unity's first lessons end with a shareable build. `gamut export` builds for the host desktop only; Web is missing and Android has never run on a device (docs/KNOWN_LIMITATIONS.md).
3. **Few lessons after the first.** Unity has microgames and the Essentials pathway, GameMaker has a library of [complete-game tutorials](https://gamemaker.io/en/tutorials), and Construct has a [video course](https://www.construct.net/en/courses/beginning-game-development-1). Gamut has two in-editor lessons, website tutorials, and (from ADR-0398) narrated videos. Next lessons worth writing: a first script, a second level with a scene change, importing a model from Blender, and shipping.
4. **Untested by real beginners.** Every finding on this page comes from recordings and automated tests, not from a moderated session with a person who has never used a game engine.

## Friction found by recording the lessons, and its status

| Found | Status |
|---|---|
| Stats pill and gizmo strip covered the game's own HUD in Play | Fixed (ADR-0397): the pill shows only when the pointer is over its corner |
| Long panel headings ran off the edge | Fixed (ADR-0397): `kit::heading` wraps |
| Recorded videos ran shorter than their timelines | Fixed (ADR-0398): recording follows the fixed clock |
| In the 3D lesson, W (forward) walked the player off the side of the floor | Fixed (ADR-0399): the level runs ahead of the camera |
| Inspector colour and UV fields cut numbers off ("1.0" for "1.000") in a narrow column | Fixed (ADR-0400): numbers round to fit, colours fall back to a swatch |
| The lessons could only be started from inside a project, so the start screen never mentioned them | Fixed (ADR-0401): the Learn page starts either lesson in one click |
| Pressing Export with the suggested folder failed: it was inside the project, which the exporter refuses | Fixed (ADR-0414): the suggestion is a folder next to the project, and the dialog warns first |
| Samples page showed contributor READMEs (ADR numbers, "navmesh") and listed a renderer test set among the games | Fixed (ADR-0405): plain summaries and tags from sample.json; developer samples last and labelled |
| In Edit mode the gizmo strip still overlaps the game HUD at the top left of the 2D template | Fixed (ADR-0402): the gizmo strip and render summary sit in a tool bar above the image |
| Recordings show no mouse pointer, so viewers cannot see what is clicked | Fixed (ADR-0400): the demo director draws a pointer that glides to each control a timeline presses and shows a click ripple |
