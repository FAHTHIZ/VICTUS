# Studio and developer-tool gap audit (2026-12-20)

> Author's note: A list of everything that annoys a team using Studio all day, ranked. Some items
> are already fixed and keep their ADR number here as a receipt.

A critical, top-to-bottom pass over Gamut Studio from the point of view of a team developing a game in it every day, often over a remote-desktop link (TeamViewer). Every finding below was checked against the code on `main` on the date above, not against older status pages. Items move to [ROADMAP.md](../ROADMAP.md) as they are scheduled; finished ones keep their ADR number here.

Legend: **P0** blocks or badly slows daily work; **P1** expected by anyone coming from Unity, Godot or Unreal; **P2** polish.

For the overall verdict against the big engines, see [Engine critique](ENGINE_CRITIQUE.md).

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
| C1 | Done (ADR-0504). No New Script from a template | No "New Script" item in `editor/src/panels.cpp` Assets menu or asset context menu | P0 | Assets > New Script and the folder context menu create a `.luau` file from a behaviour template, select it, and attach it when an entity is selected; tested |
| C2 | Done (ADR-0504). No Open in code editor | Double-clicking a `.luau` attaches it to the selection; no external-editor launch anywhere in `editor/src` | P0 | Context menu "Open in Code Editor"; a preference for the editor command (VS Code `code -g {file}:{line}` by default, `$VISUAL`/`$EDITOR` fallback, system opener last); tested with a fake editor command |
| C3 | Done (ADR-0504). Errors cannot be opened at their line | Console and Problems show messages but no file:line jump to an editor | P0 | Script errors with `file:line` in the Console and Problems open the code editor at that line |
| C4 | Done (ADR-0504). No Show in file manager | No reveal action | P1 | Context menu "Show in Folder" on assets and folders |
| C5 | No integrated code editor | Done (ADR-0978): Script Editor panel with tabs, Luau colouring, every syntax error and Gamut API typo while typing, API autocomplete, find/replace, go to line/symbol, gutter breakpoints, hot reload on save; external editor remains a preference | P2 | Type inference, hover docs and cross-file navigation need Luau.Analysis or luau-lsp |

### Physics and project settings

| # | Gap | Evidence | Priority | Done when |
|---|-----|----------|----------|-----------|
| S1 | Done (ADR-0505). No named collision layers; the collision matrix is unreachable | `physics.hpp` colliders: `layer` 0..15, `mask` bits; `PhysicsSettings::layer_matrix` exists (Jolt and Box2D apply it) but no project setting fills it and layers have no names | P0 | Project Settings > Physics names 16 layers and edits a symmetric matrix; colliders pick a layer by name; matrix applies to 3D and 2D bodies; serialised in `project.json`; tested |
| S2 | Done (ADR-0510, 2026-12-20). No single Preferences window | Preferences live in View menu items and `studio_preferences.json` | P1 | Edit > Preferences lists interface size, redraw, code editor, autosave interval, experience level |

### Scene editing

| # | Gap | Evidence | Priority | Done when |
|---|-----|----------|----------|-----------|
| E1 | Done (ADR-0577, 2026-12-21). No prefab isolation edit mode | Prefabs are edited as instances in the scene; no separate prefab stage | P1 | Open a prefab on its own (like Unity's Prefab Mode), save back, return |
| E2 | Done (ADR-0509, 2026-12-20). Editor-only hide and lock per entity | No hide/lock toggles in the Hierarchy | P1 | Eye and lock toggles that affect only Studio (not the game), saved per user |
| E3 | Done (ADR-0582, 2026-12-21). Keyboard shortcuts cannot be changed | Edit > Preferences > Keyboard Shortcuts: record, clear and reset 20 Studio commands, clashes shown, saved in studio_preferences.json (`editor/src/shortcut_editor.cpp`) | P2 | Shortcut editor with conflicts shown, saved in preferences |

### Debugging and profiling

| # | Gap | Evidence | Priority | Done when |
|---|-----|----------|----------|-----------|
| D1 | Partial (2026-12-21, ADR-0565). Memory snapshots by category with capture diff and JSON | GPU textures/meshes per asset, other GPU, audio clips, ECS storage, script heaps; CPU-side asset copies, particles, physics and navigation are not itemised | P2 | Itemise CPU-side asset memory and particles/physics |
| D2 | Done (ADR-0581, 2026-12-21). No frame debugger | Window > Frame Debugger: render passes with their textures and GPU times, a copy of any pass's colour target (`editor/src/frame_debugger.cpp`) | P1 | Pause and step render-graph passes, view each target |
| D3 | Done (2026-12-24, ADR-0980): Android Device window streams the game's logcat | | P2 | |
| D4 | Done (ADR-0850, 2026-12-23). No test runner in Studio | Window > Test Runner runs `gamut test --json` (Luau `tests/**/*.test.luau` cases and `.vcapture` replays) in a child process, streams results, opens failures at their line (`editor/src/test_runner_panel.cpp`, `engine/project/src/tests.cpp`). Failures are listed in the Test Runner, not in Problems (Problems stays the saved-file validation) | P2 | Run project tests from Studio with results in Problems |

### Collaboration and version control

| # | Gap | Evidence | Priority | Done when |
|---|-----|----------|----------|-----------|
| V1 | Done (ADR-0580, 2026-12-21). No version-control view | Window > Version Control: status, scene-aware change summary, commit, pull, discard (`editor/src/vcs_panel.cpp`) | P1 | Changed files with status, scene-aware diff summary, commit and pull from Studio |
| V2 | No real-time collaboration | KNOWN_LIMITATIONS "Studio collaboration: Missing" | P2 | See docs/COLLABORATION.md |

### UI critique

| # | Finding | Priority | Done when |
|---|---------|----------|-----------|
| U1 | Studio redrew every frame while idle: wasted CPU/GPU, battery and remote-desktop bandwidth | P0 | **Done, ADR-0503** (View > Redraw; idle waits for input, 10 fps in the background, Play unaffected) |
| U2 | README screenshot (`docs/images/studio.jpg`) shows the pre-Studio 2 shell, so new users see an outdated UI | P1 | **Done, 2026-12-24.** The README and wiki use fresh CI captures of every workspace (`docs/images/studio-*.jpg`, from `.github/workflows/studio.yml`) |
| U3 | Done (ADR-1068, 2026-12-24). Many panels (32) and deep menus; discovery relies on the command palette | P1 | Audit menus for duplicates, group by task, make every panel reachable in two clicks; tested via the existing "every panel reopens from the Window menu" test |
| U4 | No remote-session profile: animations and fades still play over remote links | P2 | A "Remote session" preference that turns off UI animation and smooth scrolling |
| U5 | UI never reviewed on Windows high-DPI or macOS Retina by a person | P1 | Screenshots from real machines in docs/HARDWARE_VALIDATION.md |

## Order of work

1. U1 redraw when needed (ADR-0503).
2. C1-C4 code loop: New Script, Open in Code Editor with line jumps, Show in Folder (done, ADR-0504).
3. S1 named collision layers and matrix (done, ADR-0505).
4. S2 Preferences window.
5. U2 fresh screenshot, U3 menu audit.
6. E2 hide/lock, E1 prefab mode, D1 memory profiler, V1 version control.

Each piece lands with tests, docs (ADR, CHANGELOG, KNOWN_LIMITATIONS) and a push to `main`.

## Comparison with Unity, Unreal and Godot

Second pass (2026-12-20): what Gamut Studio lacks compared with Unity 6, Unreal Engine 5 and Godot 4, for beginners (everyday essentials) and for teams (profiling, debugging, animation, rendering, terrain, pipeline, platform, version control, localization, accessibility). Every Gamut cell was checked with `rg` against the code in this branch (based on `main` at `5817821c`); status docs were used only as pointers. Nothing was built or run.

How to read the tables:

- **Gamut status**: Has / Partial / Missing, with the file that shows it. "Missing" means a search of `editor/`, `engine/` and `tools/` found no implementation; the search terms are given where useful.
- **Competitor cells**: a linked cell was checked against that page of the official documentation on 2026-12-20. A plain "Yes" is from general knowledge and was **not verified** in this pass. "Add-on" means an official package or common plugin, not the core editor.
- **Priority** uses the legend at the top. **Effort**: S = days, M = 1-3 weeks, L = more than a month (one developer, with tests and docs).
- Items already being worked on are marked **(in progress)**. C1-C4 are done (ADR-0504).

### Everyday editing (beginner essentials)

| # | Feature | Unity | Unreal | Godot | Gamut status + evidence | Pri | Effort |
|---|---|---|---|---|---|---|---|
| E4 | Copy, paste and reset component values | Yes ([Use components](https://docs.unity3d.com/Manual/UsingComponents.html)) | Yes | Yes | **Has** (2026-12-20). Right-click a component header: Copy, Paste Values, Reset (`editor/src/component_clipboard.cpp`); test `editor: copy, paste and reset component values (audit E4)` |paste component\|reset component"`) | P1 | S |
| E5 | Grid and snap settings, vertex and surface snapping | Yes ([Grid snapping](https://docs.unity3d.com/Manual/GridSnapping.html)) | Yes | Yes | **Done (2026-12-23).** Vertex snap (hold V) and surface snap (hold Ctrl+Shift, ADR-0960: the selection's world box rests against the triangle or terrain under the pointer; no rotation alignment). **Grid and snap settings done (ADR-0563, 2026-12-21):** grid spacing, size, visibility and follow-camera in the viewport gear menu, Snap Move to Grid, all saved in Studio preferences (`editor/src/gizmo_tool.cpp`, test `studio: grid size, spacing and snap steps are settings that persist (ADR-0563, audit E5)`); vertex and surface snap were missing then. Was **Partial.** Gizmo snap toggle with steps (`editor/include/gamut/editor/editor.hpp` ~1577, `editor/include/gamut/editor/gizmo.hpp` `snap_value`), Drop to Floor; the ground grid is fixed at 20 m / 1 m (`editor/src/editor.cpp:1881`); no vertex snap (`rg -i "vertex snap"` empty) | P1 | M |
| E6 | Search the scene by component or type | Yes ([Unity Search](https://docs.unity3d.com/Manual/search-overview.html)) | Yes | Yes | **Done (2026-12-20).** Hierarchy search takes `t:Light` / `type:script` terms next to name words (`editor/src/hierarchy_search.cpp`); the Assets panel and a cross-panel search are not covered | P2 | S |
| E7 | Several viewports (split / quad view) | Yes (several Scene views) | Yes | Yes | **Done (ADR-1065, 2026-12-24).** Window > Viewport 2-4 and Quad View (`editor/src/extra_viewports.cpp`): own camera and renderer per view, select, frame, remembered per project. The gizmo, box select and brushes stay in the main viewport. Was **Missing** (one `Viewport` window) | P2 | M |
| E8 | Game view resolution and aspect presets, device simulator | Yes ([Device Simulator](https://docs.unity3d.com/Manual/device-simulator.html)) | Yes | Yes | **Done for sizes (ADR-0511, 2026-12-20).** Viewport bar picker: 7 aspect ratios and 8 fixed resolutions applied in Play (`editor/src/game_view.cpp`). **Device simulator done (ADR-1155, 2026-12-25):** seven device profiles with portrait/landscape, a frame overlay (rounded corners, notch or camera cutout, safe-area outline) and simulated safe insets for the game UI; touch emulation and DPI-based UI scaling remain open | P1 | M |
| E9 | Play controls: step one frame, time scale, play from here | Yes | Yes | Yes | **Done** (2026-12-21). Step Frame (F6) and Time Scale 0.1x-4x (`Editor::step_frame`, `set_play_time_scale`; test `editor: Play > Step Frame and Time Scale (audit E9)`); Play From Here (ADR-0586, `Editor::play_from_here`; test `editor: Play > Play From Here ...`) |frame_step\|time_scale"` in `editor/` empty) | P1 | S |
| E10 | Edit several scenes at once (additive scenes / sublevels) | Yes | Yes (sublevels, level instances) | Partial (scene instancing) | **Partial.** One open scene; large worlds go through streamed cells in the World panel (`editor/src/studio_world.cpp`, `engine/world/include/gamut/world/world.hpp`) | P2 | L |
| E11 | Reusable import presets / per-folder defaults | Yes ([Presets](https://docs.unity3d.com/Manual/Presets.html)) | Yes | Yes (import defaults) | **Done.** Saved import presets (`import_presets/*.json`, only non-default settings) applied or saved from the texture and model Import Settings, and per-folder defaults (`.importdefaults.json`, nearest folder wins) that new assets take, with Apply Defaults to Assets Here (`engine/assets/src/import_presets.cpp`, ADR-0605) | P2 | S |
| E12 | Asset labels / tags and saved searches | Yes | Yes (collections) | Partial (favorites) | **Done (ADR-0591).** `AssetRecord::labels` in the `.meta`, `l:` search terms, Labels dialog for the selection, saved searches in `.gamut/asset_searches.json` | P2 | S |
| E13 | Undo in every asset editor (Material Editor first) | Yes | Yes | Yes | **Material Editor done (ADR-0514, 2026-12-21):** its own undo/redo of saved states with Ctrl+Z/Ctrl+Y while focused (`editor/src/material_panel.cpp`, test `editor: Material Editor edits have their own undo and redo (audit E13)`). Was **Partial.** Scene, graph, controller, behaviour-tree, UI and sequencer edits have undo; Material Editor field edits are written to disk with no undo, only Assign/Clear material is undoable (`editor/src/material_panel.cpp` header lines 2-5, `record_edit` only at lines 151 and 573) | P1 | M |
| E14 | Editor extension: custom panels, inspectors and gizmos | Yes ([custom Editors](https://docs.unity3d.com/Manual/editor-CustomEditors.html)) | Yes ([Editor Utility Widgets](https://dev.epicgames.com/documentation/en-us/unreal-engine/editor-utility-widgets-in-unreal-engine)) | Yes ([EditorPlugin](https://docs.godotengine.org/en/stable/tutorials/plugins/editor/making_plugins.html)) | **Partial (ADR-0966).** `gamut.editor.2` adds dockable panels, per-component inspectors, line and circle gizmos with draggable point handles (ADR-1071) for selected entities, component types in Add Component and queued commands. `gamut.components.1` stores plugin data as JSON components, and Studio serves `gamut.ui.1` widgets (`editor/src/plugin_ui.cpp`). Missing: custom asset editors, viewport input and custom widgets | P2 | M |
| E1-E3 | Prefab mode, hide/lock, shortcut editor | Yes ([Prefab Mode](https://docs.unity3d.com/Manual/EditingInPrefabMode.html), [Scene visibility](https://docs.unity3d.com/Manual/SceneVisibility.html), [Shortcuts](https://docs.unity3d.com/Manual/ShortcutsManager.html)) | Yes | Yes ([editor customisation](https://docs.godotengine.org/en/stable/tutorials/editor/customizing_editor.html)) | **Done (ADR-0577, ADR-0509, ADR-0582).** see E1-E3 above | P1 | M |
| - | Already in Gamut (for balance) | | | | Undo History, command palette, multi-select editing (`editor/src/selection.cpp`), Find References and reference-safe rename (`editor/src/asset_refs.cpp`), hot reload of changed assets (`editor.hpp` ~442), autosave/recovery and Safe Mode (`editor/src/autosave.cpp`, `editor/src/safe_mode.cpp`), New Script / Open in Code Editor (ADR-0504) | | |

### Code and scripting

| # | Feature | Unity | Unreal | Godot | Gamut status + evidence | Pri | Effort |
|---|---|---|---|---|---|---|---|
| C6 | Runtime console commands and console variables | Partial | Yes ([console variables](https://dev.epicgames.com/documentation/en-us/unreal-engine/console-variables-cplusplus-in-unreal-engine)) | Partial | **Done in the Studio (ADR-0512, 2026-12-20).** `cvar::Registry` in core (`engine/core/src/cvar.cpp`); the Console has a command line with history and Tab completion; 8 Studio variables and 7 commands. Not yet in the exported player or scripts | P2 | M |
| C7 | Run project tests from Studio | Yes ([Test Framework](https://docs.unity3d.com/Packages/com.unity.test-framework@1.4/manual/index.html)) | Yes ([Automation Test Framework](https://dev.epicgames.com/documentation/unreal-engine/automation-test-framework-in-unreal-engine?lang=en-US)) | Add-on | **Done** (ADR-0850), see D4 | P2 | M |
| - | Already in Gamut | | | | Luau debugger with Variables, Watch and Breakpoints tabs (`editor/src/script_debugger.cpp:343-422`), DAP adapter, visual-script breakpoints (`editor/src/graph_panel.cpp`), exposed script fields in the Inspector (`editor/src/panels.cpp` ~2269) | | |

### Debugging and profiling

| # | Feature | Unity | Unreal | Godot | Gamut status + evidence | Pri | Effort |
|---|---|---|---|---|---|---|---|
| D1 | Memory profiler with snapshots and diff | Yes ([Memory Profiler](https://docs.unity3d.com/Packages/com.unity.memoryprofiler@1.1/manual/index.html)) | Yes ([Memory Insights](https://dev.epicgames.com/documentation/en-us/unreal-engine/memory-insights-in-unreal-engine)) | Partial (monitors) | **Partial.** Snapshots with categories, largest items, diff and JSON (ADR-0565, `engine/core/include/gamut/core/memory_snapshot.hpp`, Profiler > Memory snapshots); CPU-side asset copies not itemised | P2 | M |
| D2 | Frame debugger (pass list, targets) | Yes ([Frame Debugger](https://docs.unity3d.com/Manual/FrameDebugger.html)) | Yes ([RenderDoc plugin](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-renderdoc-with-unreal-engine)) | Partial | **Done (ADR-0581).** `editor/src/frame_debugger.cpp`, `RenderGraph::set_debug_capture`; colour targets only; per-draw list with step-through, pipeline and bound textures added (ADR-1156, 2026-12-25); was missing (render graph had no viewer) | P1 | M |
| D5 | Profile a standalone player or device from Studio | Yes ([Profiler](https://docs.unity3d.com/Manual/Profiler.html)) | Yes ([Unreal Insights](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-insights-in-unreal-engine)) | Yes ([remote profiler](https://docs.godotengine.org/en/stable/tutorials/scripting/debug/the_profiler.html)) | **Done (ADR-0964).** `gamut run --profile-port` and the exported player publish the rolling FrameReport over UDP (`engine/net/src/profile_link.cpp`); Profiler > Target: Remote Player shows it (`editor/src/profiler_panel.cpp`); `gamut profile-watch` for terminals. Gap left: summaries only, no remote zone capture or trace download; no device discovery | P1 | M |
| D6 | Live scene tree of a running game (remote inspector) | Partial | Yes | Yes ([Remote scene tree](https://docs.godotengine.org/en/stable/tutorials/scripting/debug/overview_of_debugging_tools.html)) | **Partial.** Play-in-editor runs in-process, so Hierarchy and Inspector show the live scene; an exported or device build started with `--profile-port` can be browsed read-only from the Profiler's Remote Scene section (ADR-1069), but values cannot be edited remotely and each refresh is a full snapshot | P2 | M |
| D7 | Custom counters / performance monitors from scripts | Yes | Yes ([stat commands](https://dev.epicgames.com/documentation/en-us/unreal-engine/stat-commands-in-unreal-engine)) | Yes ([custom monitors](https://docs.godotengine.org/en/stable/tutorials/scripting/debug/custom_performance_monitors.html)) | **Done.** Value and per-frame counters (`profiler::counter_set` / `counter_add` in `engine/core/include/gamut/core/profiler.hpp`), Luau `profiler.set/add/get/scope`, a Counters table in Studio's Profiler and `custom_counters` in `--profile` JSON (ADR-0602) | P2 | S |
| D8 | One-click GPU capture (RenderDoc / PIX) | Yes | Yes ([RenderDoc plugin](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-renderdoc-with-unreal-engine)) | Partial | **Done (2026-12-24, ADR-0979).** `platform::GpuCapture` (`engine/platform/src/gpu_capture.cpp`) over RenderDoc's in-application API; Capture GPU Frame / Open in RenderDoc in the Frame Debugger and Window menu, `gpu_capture` console command, Preferences > Debugging > Load RenderDoc when Studio starts. No PIX or Metal capture; the player does not connect | P2 | S |
| D3 | Device log console (adb logcat) | Yes ([Android Logcat](https://docs.unity3d.com/Packages/com.unity.mobile.android-logcat@1.4/manual/index.html)) | Yes | Yes (remote debug output) | **Done (2026-12-24, ADR-0980).** The Android Device window streams `adb logcat --pid` of the running game with level, tag and text filters; engine warnings and errors reach the Console | P2 | S |
| - | Already in Gamut | | | | Frame-time graph and percentiles, per-scope CPU timings, GPU pass timings on SDL 3.6 builds (`editor/src/profiler_panel.cpp:50`, :154), render summary with draws/tris/LOD counts (`editor/src/panels.cpp` ~1267), capture/replay, AI and network debuggers, Problems panel running `gamut check` (`editor/src/problems.cpp:2`), crash reports and diagnostics bundle (`engine/core/include/gamut/core/crash.hpp`) | | |

### Rendering tools (R)

| # | Feature | Unity | Unreal | Godot | Gamut status + evidence | Pri | Effort |
|---|---|---|---|---|---|---|---|
| R1 | Viewport view modes: unlit, wireframe, lighting only, normals, LOD and texel colouring | Yes ([view modes](https://docs.unity3d.com/Manual/ViewModes.html), [Rendering Debugger](https://docs.unity3d.com/Packages/com.unity.render-pipelines.universal@17.0/manual/features/rendering-debugger.html)) | Yes ([viewport modes](https://dev.epicgames.com/documentation/en-us/unreal-engine/viewport-modes-in-unreal-engine)) | Yes ([debug draw](https://docs.godotengine.org/en/stable/tutorials/rendering/viewports.html)) | **Partial (ADR-0567, 2026-12-21).** View > View Mode: Lit, Base Colour, Normals, Roughness, Metallic, Lighting Only, Overdraw (`render::DebugView`, `pbr.frag` `view_params`); physics collider and navmesh overlays exist (`editor/src/panels.cpp`). Wireframe and LOD colouring added (ADR-0806, 2026-12-23). Texel density view added (ADR-1061, 2026-12-24); particles, water, decals and sky keep their normal shading | P2 | M |
| R2 | Lighting bake UI with progress, per-object settings, HDRI sky | Yes | Yes | Yes | **Partial.** Assets > Bake Lighting (`editor/src/lighting_bake.cpp`), xatlas unwrap (`engine/runtime/src/scene_lightmap.cpp`); analytic sky only and constant material colour (KNOWN_LIMITATIONS "Baked lighting") | P2 | M |
| R3 | Real-time global illumination | Partial (APV) | Yes ([Lumen](https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-global-illumination-and-reflections-in-unreal-engine)) | Yes (SDFGI, VoxelGI) | **Partial.** Irradiance volumes and probes (`engine/render/include/gamut/render/irradiance_volume.hpp`, `reflection_capture.hpp`); screen-space diffuse GI on High/Ultra with TAA (ADR-0564, `ssgi_gather` in `pbr.frag`); no world-space radiance cache yet | P2 | L |
| R4 | Virtualized geometry and virtual shadow maps | No | Yes ([Nanite](https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-virtualized-geometry-in-unreal-engine), [VSM](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine)) | No | **Missing** (`rg -i "meshlet\|virtual shadow"` empty). Not recommended now: needs physical-GPU validation first | P2 | L |
| R5 | Material preview (sphere/cube, lighting presets) | Yes | Yes | Yes | **Done (ADR-1060, 2026-12-24).** The Material Editor shows the material on a sphere, cube, plane or cylinder under Studio, Daylight or Night light, turned by dragging (`editor/src/material_preview.cpp`). Not covered: custom preview mesh, HDRI backdrop | P2 | S |

### Animation (A)

| # | Feature | Unity | Unreal | Godot | Gamut status + evidence | Pri | Effort |
|---|---|---|---|---|---|---|---|
| A1 | Keyframe clip editor (dopesheet and curves for character and property clips) | Yes ([Animation window](https://docs.unity3d.com/Manual/AnimationEditorGuide.html)) | Yes ([Animation Sequence Editor](https://dev.epicgames.com/documentation/en-us/unreal-engine/animation-sequence-editor-in-unreal-engine)) | Yes ([animation editor](https://docs.godotengine.org/en/stable/tutorials/animation/introduction.html)) | **Partial.** The Sequencer has record-key and a curve editor for `.vseq` property tracks (`editor/src/sequencer_panel.cpp`, ADR-0190). Skeletal clips: the Animation window's Clip Keys section (ADR-1070, `editor/src/clip_keys_panel.cpp`) shows a per-bone dopesheet and keys bone layers (move and turn offsets) baked on re-import; the clip's own keys cannot be edited, there are no curves or tangents for them and no viewport pose gizmo | P1 | L |
| A2 | Animation events / notifies authored on clips | Yes ([Animation Events](https://docs.unity3d.com/Manual/script-AnimationWindowEvent.html)) | Yes ([Notifies](https://dev.epicgames.com/documentation/en-us/unreal-engine/animation-notifies-in-unreal-engine)) | Yes (method tracks) | **Done (ADR-0579).** The controller editor's Events section adds, drags, renames and deletes clip markers (`editor/src/controller_editor.cpp` `draw_controller_events`; `engine/animation/include/gamut/animation/controller_edit.hpp`); time-based markers are not drawn on the strip | P1 | M |
| A3 | Retargeting UI (source/target rig, pose fix-up, batch) | Yes (Humanoid avatar) | Yes ([IK Retargeter](https://dev.epicgames.com/documentation/en-us/unreal-engine/ik-rig-animation-retargeting-in-unreal-engine)) | Yes ([retargeting](https://docs.godotengine.org/en/stable/tutorials/assets_pipeline/retargeting_3d_skeletons.html)) | **Partial (ADR-1067, 2026-12-24).** Animation window Retargeting section (`editor/src/retarget_panel.cpp`): clip source picker, match report and per-bone explicit map stored in `AnimatorComponent::bone_map`; no humanoid pose fix-up, chain mapping or batch retarget to clip assets | P2 | M |
| A4 | Scrub a single clip on the selected character | Yes | Yes | Yes | **Done.** Animation window "Scrub a Clip" poses one clip outside the controller with a time slider, frame stepping, speed and loop, and restores the Animator after (`Editor::begin_clip_scrub` / `scrub_clip`, ADR-0607) | P2 | S |
| A5 | Controller graph edge/box selection and snapping | Yes | Yes | Yes | **Done (ADR-0961).** Box and Ctrl-click selection moving states together, transition picking, Delete, optional 20-unit grid snap (`editor/src/controller_editor.cpp`) | P2 | S |
| - | Already in Gamut | | | | State machines with layers, bone masks and blend spaces (`editor/src/controller_editor.cpp`), IK rig posing, foot placement, ragdoll and skeleton tools (`editor/src/ik_tools.cpp`, `foot_tools.cpp`, `ragdoll_tools.cpp`, `skeleton_tools.cpp`), motion matching (engine) | | |

### Terrain and vegetation (T)

| # | Feature | Unity | Unreal | Godot | Gamut status + evidence | Pri | Effort |
|---|---|---|---|---|---|---|---|
| T1 | Heightmap import/export (16-bit PNG / RAW) | Yes ([Terrain](https://docs.unity3d.com/Manual/script-Terrain.html)) | Yes ([Landscape](https://dev.epicgames.com/documentation/en-us/unreal-engine/landscape-outdoor-terrain-in-unreal-engine)) | Add-on | **Has** (Dec 20, 2026). `engine/terrain/src/heightmap_io.cpp` (8/16-bit PNG, raw 16-bit, bilinear resample, range and row flip); Terrain Tools Import Heightmap.../Export Heightmap with undo; `tests/terrain/heightmap_io_tests.cpp` plus the Studio round-trip test. No EXR/float import, no tiled (multi-file) heightmaps | P1 | S |
| T2 | Erosion, stamp and noise brushes | Add-on ([Terrain Tools](https://docs.unity3d.com/Packages/com.unity.terrain-tools@5.1/manual/index.html)) | Yes | Add-on | **Partial (ADR-0599, 2026-12-22).** Noise, Erode (water droplets and slope collapse) and Terrace brushes added to `BrushMode { Raise, Lower, Smooth, Flatten, Paint, Plant, Clear, Hole, Fill, Noise, Erode, Terrace }` (`engine/terrain/src/brush.cpp`), in Terrain Tools and Luau. **Done (ADR-0971):** Stamp brush with six presets and heightmap-image shapes, rotation and height; no on-terrain preview before the click | P2 | M |
| T3 | Foliage species palette (paint, erase, density per species) | Yes | Yes ([Foliage mode](https://dev.epicgames.com/documentation/en-us/unreal-engine/foliage-mode-in-unreal-engine)) | Add-on | **Has** (2026-12-23, ADR-0955). Terrain Tools lists each Foliage layer (mesh, live instances, density channel); Plant/Clear paint the shared density or one species' own channel (8 per terrain), and "Own" splits a layer off in one undo step. No multi-species brush that places several species in one stroke yet | P1 | M |
| T4 | Vegetation wind | Yes | Yes | Partial (shader) | **Done (ADR-0807, 2026-12-23).** Scene wind under Environment > Weather > Wind reaches every vertex function as `i.wind`; the starter foliage leans and flutters with it (`engine/project/src/starter_materials.cpp`). No wind zones (local gusts, radial wind) | P2 | M |
| T5 | Splines (roads, rivers, fences) | Yes ([Splines](https://docs.unity3d.com/Packages/com.unity.splines@2.6/manual/index.html)) | Yes | Yes (Path3D) | **Done (ADR-0596..0598, 2026-12-22).** `Spline` and `SplineFollower` components (`engine/gameplay/src/spline.cpp`, tests `tests/gameplay/spline_tests.cpp`), drawn in the Studio overlay; `SplineMesh` sweeps roads, walls and pipes and `SplineScatter` places copies along a curve (ADR-0597); points are dragged, added and deleted in the viewport with undo (ADR-0598). A dedicated road network tool (junctions, lanes) on top is still open. Was **Missing** as a general component; roads come from `.vroads` files (KNOWN_LIMITATIONS Traffic row), no road editor (ENGINE_COMPLETION_MATRIX Traffic row) | P2 | M |
| T6 | HLOD / impostors for distant content | Partial | Yes ([World Partition HLOD](https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition---hierarchical-level-of-detail-in-unreal-engine)) | Partial (visibility ranges) | **Partial (2026-12-23, ADR-0956).** Foliage layers switch to baked octahedral impostors past `impostor_distance`; no HLOD for buildings or other static meshes | P2 | L |
| T7 | Procedural content graph | Add-on | Yes ([PCG](https://dev.epicgames.com/documentation/en-us/unreal-engine/procedural-content-generation-overview)) | No | **Partial.** Fixed procedural city and tree generators (`engine/procgen/`), not an authoring graph (KNOWN_LIMITATIONS Procedural city row) | P2 | L |
| - | Already in Gamut | | Yes ([World Partition](https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition-in-unreal-engine)) | | World streaming with a Studio World panel and partitioning (`engine/world/include/gamut/world/world.hpp`, `editor/src/studio_world.cpp`); terrain holes, collision, navmesh | | |

### Pipeline, build and platform (P)

| # | Feature | Unity | Unreal | Godot | Gamut status + evidence | Pri | Effort |
|---|---|---|---|---|---|---|---|
| P1 | Build profiles / export presets per target in Studio | Yes ([Build profiles](https://docs.unity3d.com/Manual/build-profiles.html)) | Yes ([Project Launcher](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-the-project-launcher-in-unreal-engine)) | Yes ([export presets](https://docs.godotengine.org/en/stable/tutorials/export/exporting_projects.html)) | **Done (ADR-0965).** Named presets per target (desktop, web, Android pack, all) in `<project>/export_presets.json` (`engine/player/src/export_presets.cpp`), saved, applied and deleted in the Export dialog (`editor/src/export_dialog.cpp`) and used by `gamut export --preset`. Gap left: desktop exports are still for the host OS only (P3); the APK is built outside Studio (P2) | P1 | M |
| P2 | One-click run on an Android device (export, APK, install, logs) | Yes (Build and Run) | Yes | Yes ([one-click deploy](https://docs.godotengine.org/en/stable/tutorials/export/one-click_deploy.html)) | **Done (2026-12-24, ADR-0980).** File > Run on Android Device: export, Gradle assembleDebug, adb install, am start and the device log in one window (`editor/src/android_run_panel.cpp`). Debug APKs only; never run on a real phone (KNOWN_LIMITATIONS Android row) | P1 | M |
| P3 | Export for other OSes from one machine | Yes (with modules) | Partial | Yes | **Missing** (KNOWN_LIMITATIONS Packaging row; `export_dialog.cpp` "For other systems, export on that system") | P2 | L |
| P4 | Content bundles, DLC and patches | Yes ([Addressables](https://docs.unity3d.com/Packages/com.unity.addressables@2.3/manual/index.html)) | Yes | Yes (PCK patches) | **Missing.** One signed `.vpak` per export; "no patching" (KNOWN_LIMITATIONS Packaging row) | P2 | L |
| P5 | OS code signing and installers | Partial | Yes | Partial | **Missing** (KNOWN_LIMITATIONS Packaging row) | P2 | M |
| P6 | CI recipe for game projects (check, test, export headless) | Yes | Yes | Yes | **Done.** `gamut ci <project>` and Version Control > Add CI Workflow write a GitHub Actions (or `--provider gitlab`) workflow that builds Gamut at a pinned ref, then imports, checks, simulates, replays `tests/*.vcapture` and exports, uploading the game (`engine/project/src/ci.cpp`, ADR-0604) | P2 | S |
| - | Already in Gamut | | Yes ([Data Validation](https://dev.epicgames.com/documentation/en-us/unreal-engine/data-validation-in-unreal-engine)) | | Validated, reproducible, optionally signed packs; per-target texture profiles (`engine/assets/include/gamut/assets/export_profile.hpp`); Problems panel (`editor/src/problems.cpp`); texture preview "as shipped" (`editor/src/panels.cpp:902`) | | |

### Version control and collaboration

| # | Feature | Unity | Unreal | Godot | Gamut status + evidence | Pri | Effort |
|---|---|---|---|---|---|---|---|
| V1 | Version-control view (status, diff, commit) | Yes ([VCS integrations](https://docs.unity3d.com/Manual/Versioncontrolintegration.html)) | Yes ([Source Control](https://dev.epicgames.com/documentation/en-us/unreal-engine/source-control-in-unreal-engine)) | Add-on ([VCS](https://docs.godotengine.org/en/stable/tutorials/best_practices/version_control_systems.html)) | **Done (ADR-0580, ADR-1050).** `editor/src/vcs_panel.cpp`, `project/vcs.hpp`; push, branch switch/create, history with Restore and line diffs since ADR-1050; no branch merge or blame yet; was missing, see V1 above (`rg -i "git status\|libgit2\|perforce"` in `editor/` empty) | P1 | M |
| V3 | Scene and prefab merge tool (semantic JSON merge) | Yes (Smart Merge) | Partial (diff) | No | **Done (ADR-0578, 2026-12-21).** `gamut merge` structural three-way merge as a git merge driver (`engine/scene/src/merge.cpp`, `gamut merge install`, `.gitattributes` in new projects); no Studio conflict view yet | P1 | M |
| V4 | File locking for binary assets (Git LFS locks) | Yes (Plastic/Perforce) | Yes | No | **Done (ADR-0608, 2026-12-22).** Version Control > File Locks and `gamut lock` list, take and release Git LFS locks; changed files locked by someone else are marked (`project::vcs_locks` / `vcs_lock` / `vcs_unlock`, `editor/src/vcs_panel.cpp`) | P2 | M |
| V2 | Real-time multi-user editing | Partial | Yes ([Multi-User Editing](https://dev.epicgames.com/documentation/en-us/unreal-engine/multi-user-editing-in-unreal-engine)) | No | **Missing**, see V2 above | P2 | L |

### Localization (project settings, S)

| # | Feature | Unity | Unreal | Godot | Gamut status + evidence | Pri | Effort |
|---|---|---|---|---|---|---|---|
| S3 | String table editor in Studio | Yes ([Localization](https://docs.unity3d.com/Packages/com.unity.localization@1.5/manual/index.html)) | Yes ([Localization Dashboard](https://dev.epicgames.com/documentation/unreal-engine/localization-tools-in-unreal-engine)) | Partial ([CSV/PO import](https://docs.godotengine.org/en/stable/tutorials/i18n/internationalizing_games.html)) | **Done (ADR-0562, 2026-12-21).** Window > String Tables: keys x languages grid with missing marks, filter, add key/language, edit, clear, delete, own undo (`editor/src/string_tables_panel.cpp`); test `editor: String Tables window edits translations with undo (ADR-0562, audit S3)`. CSV sheet export/import with one-step undo (ADR-0566); gettext PO and XLIFF per language (ADR-1002) | P1 | M |
| S4 | Play in another locale, pseudo-localization | Yes | Yes | Yes ([pseudolocalization](https://docs.godotengine.org/en/stable/tutorials/i18n/pseudolocalization.html)) | **Done (ADR-0561, 2026-12-21).** Play > Language (project default, each `.vstrings` table, Pseudo-Localization) with live switching in Play; `gamut run --locale` / `--pseudo-locale`; test `editor: Play > Language and pseudo-localization (ADR-0561, audit S4)` | P1 | S |

### Accessibility (UI, U)

| # | Feature | Unity | Unreal | Godot | Gamut status + evidence | Pri | Effort |
|---|---|---|---|---|---|---|---|
| U6 | Game accessibility kit: screen-reader names, subtitles, colour-vision filters, text scale | Yes (screen reader APIs; page not fetched) | Yes | Yes ([Godot 4.5 screen reader](https://godotengine.org/releases/4.5/)) | **Partial (ADR-0609, 2026-12-22).** `gamut/gameui/accessibility.hpp`: text scale, subtitles, colour-vision correction and simulation, high contrast, `UiAccessible` names with focus announcements, Luau `accessibility`; left: a bridge to OS screen readers and the colour filter on the 3D frame | P2 | M |
| U7 | Editor accessibility: screen reader, high-contrast theme | No | Partial | Partial (4.5: Project Manager, inspector, standard controls) | **Partial (ADR-1066, 2026-12-24).** Interface Size scaling (`editor.hpp`, `editor/src/guide.cpp:56`) and View > Theme > High Contrast (7:1 text, outlined fields, `editor/src/theme.cpp`); no Studio screen reader bridge or light theme yet | P2 | M |

### Notable others

- **Defold**: live [hot reload](https://defold.com/manuals/hot-reload/) of resources onto a running device and a web-based [profiler](https://defold.com/manuals/profiling/) for device builds. Gamut has hot reload inside Studio only; device profiling is D5/P2.
- **O3DE**: [profiling tools](https://www.docs.o3de.org/docs/user-guide/profiling/) include a capture-and-load workflow. Gamut writes Chrome traces but cannot load them back into Studio (D7/D5).
- **Bevy**: no official editor yet; the work lives in [bevy_editor_prototypes](https://github.com/bevyengine/bevy_editor_prototypes). Gamut Studio is far ahead here; Bevy is not a reference for editor features.

### Next 15 highest-value items

Ranked by daily usability and reliability for teams (lost work, wrong results, slow loops), then by how many users notice the gap, then by effort. Feature count was not the goal. Items in progress elsewhere (S2, E1, E2, D1) are left out of the ranking; they would rank in the top 10.

1. **E13** Undo in the Material Editor and every asset editor. Material Editor done (ADR-0514); other asset editors already had undo.
2. **R1** Viewport view modes: base colour, normals, roughness, metallic and lighting only done (ADR-0567); wireframe and LOD colouring done (ADR-0806); texel density remains. S.
3. **E9** Frame step, time scale and Play From Here in Play, `editor/src/panels.cpp:920`. S. Done (ADR-0586).
4. **E4** Copy, paste and reset component values, `editor/src/panels.cpp` ~1802. S.
5. **P1 + P2** Build profiles with an Android target and one-click run on a device (with D3 logcat), `editor/src/export_dialog.cpp:120-131`, `docs/ANDROID.md`. M.
6. **V1 + V3** Version-control view and a scene/prefab JSON merge tool, no VCS code in `editor/`. M.
7. **D5** Attach the Profiler to an exported player or device, `editor/src/profiler_panel.cpp`. M.
8. **S3 + S4** String table editor and Play in another locale with pseudo-localization (both done: S3 ADR-0562, S4 ADR-0561), `editor/src/editor.cpp:1621`. M.
9. ~~**A2** Animation event markers in Studio~~ Done (ADR-0579).
10. **T1** Heightmap import/export, `engine/terrain/include/gamut/terrain/terrain.hpp`. S.
11. **E8** Game view resolution and aspect presets, `editor/src/panels.cpp` ~1220. M.
12. **E5** Grid size and snap settings done (ADR-0563); vertex snap remains. M.
13. **T3** Foliage species palette, `engine/terrain/src/foliage.cpp`, `docs/VEGETATION.md`. M.
14. **E14** Editor extension API for panels and inspectors (partial since ADR-0966; draggable gizmo handles since ADR-1071; asset editors remain), `engine/plugin/include/gamut/plugin/gamut_plugin.h`. M.
15. **A1** Keyframe clip editor for character animation, `editor/src/animation_panel.cpp`. L.

Not verified in this pass: competitor cells without a link; Unity's accessibility page (fetch failed); whether templates ship a CI workflow (P6); typed script-field attributes; script-defined profiler counters (D7); a dedicated material preview (R5).
