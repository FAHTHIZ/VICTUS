# Studio and developer-tool gap audit (2026-12-20)

A critical, top-to-bottom pass over VICTUS Studio from the point of view of a team developing a game in it every day, often over a remote-desktop link (TeamViewer). Every finding below was checked against the code on `main` on the date above, not against older status pages. Items move to [ROADMAP.md](../ROADMAP.md) as they are scheduled; finished ones keep their ADR number here.

Legend: **P0** blocks or badly slows daily work; **P1** expected by anyone coming from Unity, Godot or Unreal; **P2** polish.

## Why Studio is not "finished"

Studio has a large amount of tooling (32 panels: material and graph editors, sequencer, terrain, tiles, behaviour trees, animation controllers, profiler, script and AI debuggers, play-in-editor with multiplayer, asset store, launcher, autosave and recovery). What is missing is mostly the connective tissue a programmer uses hundreds of times a day, and evidence outside one Linux VM:

1. **The everyday code loop is absent.** There is no "New Script", no "Open in code editor", no "Show in file manager", and errors cannot be opened at their file and line. A developer has to leave Studio, find the file by hand and come back.
2. **Settings that teams share are raw numbers.** Collision layers are integers 0-15 with bit masks on each collider. The physics backends already honour a 16x16 `PhysicsSettings::layer_matrix`, but projects cannot set it and layers have no names.
3. **Preferences are scattered** across the View menu (Interface Size, Redraw, Texture Preview), the launcher and hidden JSON keys; there is no single Preferences window.
4. **Nothing has been run by a person on Windows or macOS, or on a phone** (see ROADMAP item 1). Studio UI decisions are unverified on high-DPI Windows displays and macOS Retina.
5. **Remote use was not considered.** Until ADR-0503, Studio drew every frame even when idle, which makes TeamViewer stream a constantly changing picture.

## Findings by area

### Code and scripting

| # | Gap | Evidence in code | Priority | Done when |
|---|-----|------------------|----------|-----------|
| C1 | No New Script from a template | No "New Script" item in `editor/src/panels.cpp` Assets menu or asset context menu | P0 | Assets > New Script and the folder context menu create a `.luau` file from a behaviour template, select it, and attach it when an entity is selected; tested |
| C2 | No Open in code editor | Double-clicking a `.luau` attaches it to the selection; no external-editor launch anywhere in `editor/src` | P0 | Context menu "Open in Code Editor"; a preference for the editor command (VS Code `code -g {file}:{line}` by default, `$VISUAL`/`$EDITOR` fallback, system opener last); tested with a fake editor command |
| C3 | Errors cannot be opened at their line | Console and Problems show messages but no file:line jump to an editor | P0 | Script errors with `file:line` in the Console and Problems open the code editor at that line |
| C4 | No Show in file manager | No reveal action | P1 | Context menu "Show in Folder" on assets and folders |
| C5 | No integrated code editor | By design today; external editor is the intended path | P2 | Decide in an ADR (external-first like Unity, or built-in like Godot) |

### Physics and project settings

| # | Gap | Evidence | Priority | Done when |
|---|-----|----------|----------|-----------|
| S1 | Done (ADR-0505). No named collision layers; the collision matrix is unreachable | `physics.hpp` colliders: `layer` 0..15, `mask` bits; `PhysicsSettings::layer_matrix` exists (Jolt and Box2D apply it) but no project setting fills it and layers have no names | P0 | Project Settings > Physics names 16 layers and edits a symmetric matrix; colliders pick a layer by name; matrix applies to 3D and 2D bodies; serialised in `project.json`; tested |
| S2 | No single Preferences window | Preferences live in View menu items and `studio_preferences.json` | P1 | Edit > Preferences lists interface size, redraw, code editor, autosave interval, experience level |

### Scene editing

| # | Gap | Evidence | Priority | Done when |
|---|-----|----------|----------|-----------|
| E1 | No prefab isolation edit mode | Prefabs are edited as instances in the scene; no separate prefab stage | P1 | Open a prefab on its own (like Unity's Prefab Mode), save back, return |
| E2 | Editor-only hide and lock per entity | No hide/lock toggles in the Hierarchy | P1 | Eye and lock toggles that affect only Studio (not the game), saved per user |
| E3 | Keyboard shortcuts cannot be changed | Shortcuts are hard-coded | P2 | Shortcut editor with conflicts shown, saved in preferences |

### Debugging and profiling

| # | Gap | Evidence | Priority | Done when |
|---|-----|----------|----------|-----------|
| D1 | No memory profiler | Profiler shows CPU (and GPU passes on SDL 3.6 builds); no per-subsystem memory view | P1 | Profiler Memory tab: textures, meshes, audio, scripts, ECS chunks, with a capture diff |
| D2 | No frame debugger | No render-pass list with intermediate textures | P1 | Pause and step render-graph passes, view each target |
| D3 | No device console | Android runs cannot stream logs into Studio | P2 | Console source selector for a connected device (adb logcat filter) |
| D4 | No test runner in Studio | Project tests run only from the command line | P2 | Run project tests from Studio with results in Problems |

### Collaboration and version control

| # | Gap | Evidence | Priority | Done when |
|---|-----|----------|----------|-----------|
| V1 | No version-control view | No git integration in `editor/src` | P1 | Changed files with status, scene-aware diff summary, commit and pull from Studio |
| V2 | No real-time collaboration | KNOWN_LIMITATIONS "Studio collaboration: Missing" | P2 | See docs/COLLABORATION.md |

### UI critique

| # | Finding | Priority | Done when |
|---|---------|----------|-----------|
| U1 | Studio redrew every frame while idle: wasted CPU/GPU, battery and remote-desktop bandwidth | P0 | **Done, ADR-0503** (View > Redraw; idle waits for input, 10 fps in the background, Play unaffected) |
| U2 | README screenshot (`docs/images/studio.jpg`) shows the pre-Studio 2 shell, so new users see an outdated UI | P1 | Regenerate from the demo script and check it in |
| U3 | Many panels (32) and deep menus; discovery relies on the command palette | P1 | Audit menus for duplicates, group by task, make every panel reachable in two clicks; tested via the existing "every panel reopens from the Window menu" test |
| U4 | No remote-session profile: animations and fades still play over remote links | P2 | A "Remote session" preference that turns off UI animation and smooth scrolling |
| U5 | UI never reviewed on Windows high-DPI or macOS Retina by a person | P1 | Screenshots from real machines in docs/HARDWARE_VALIDATION.md |

## Order of work

1. U1 redraw when needed (ADR-0503).
2. C1-C4 code loop: New Script, Open in Code Editor with line jumps, Show in Folder.
3. S1 named collision layers and matrix.
4. S2 Preferences window.
5. U2 fresh screenshot, U3 menu audit.
6. E2 hide/lock, E1 prefab mode, D1 memory profiler, V1 version control.

Each piece lands with tests, docs (ADR, CHANGELOG, KNOWN_LIMITATIONS) and a push to `main`.
