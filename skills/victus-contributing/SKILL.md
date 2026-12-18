---
name: victus-contributing
description: House rules for changing the VICTUS engine or Studio - building, running the right tests headless, writing the ADR and changelog entry, and keeping VICTUS generic. Use before committing any engine, Studio, script API or website change in this repository.
---

# Changing VICTUS

## Build and test

- Configure once: `cmake --preset dev` (Debug, warnings as errors) or a Ninja Release build for speed. Builds are long; run them in the background and poll.
- Headless Linux: install Mesa's Vulkan driver (`mesa-vulkan-drivers`) and run GPU or Studio suites under `xvfb-run -a -s "-screen 0 1600x900x24"` with `XDG_RUNTIME_DIR` set. `VICTUS_REQUIRE_GPU=1` turns a missing device into a failure.
- Run the narrowest suite that covers the change first (`./bin/victus_editor_tests -tc="*lesson*"`), then the label (`ctest -L editor`).

## Every change

1. One decision per commit, recorded as an ADR in `docs/TECHNOLOGY_DECISIONS.md`: `### ADR-0NNN: Title`, `**Status:** Accepted (date).`, then Context, Decision, Consequences. Newest first; take the next free number.
2. A line under `## [Unreleased]` / `### Added` (or Changed / Fixed) in `CHANGELOG.md` naming the ADR.
3. New Luau names go into `engine/script/api/victus_script_api_<version>.json` and `docs/SCRIPT_API.md`.
4. Update `docs/KNOWN_LIMITATIONS.md` when a limit changes, and `docs/USER_GUIDE.md` when a user-visible behaviour changes.
5. Tests next to the area (`tests/<area>/`); Studio behaviour in `tests/editor/studio_ux_tests.cpp`.

## Keep VICTUS generic

Games built on VICTUS (for example Mary) depend on it, never the reverse. No game names, assets or rules in engine code; a game that needs a new engine feature checks for it so it still runs on an older engine.

## The first-time user

`docs/FIRST_HOUR_COMPARISON.md` tracks what a beginner meets compared with Unity, Godot, Unreal, GameMaker and Construct. When you find friction (something clipped, hidden, off-screen or unexplained), fix it and add it to that table.
