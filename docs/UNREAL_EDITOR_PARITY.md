# Gamut Studio vs the Unreal Editor: parity checklist (2026-12-23)

> Author's note: For people moving over from Unreal: what you will find, what is smaller and what is
> missing. No spin. It is a checklist, not a sales pitch.

This is a feature-by-feature check of Gamut Studio against the Unreal Engine 5 editor, written for people moving over from Unreal. Each row was checked against `editor/src` and `engine/` on `main` on the date above. "Have" means the feature exists and has a test. "Partial" means it exists but is noticeably smaller than Unreal's. "Missing" means it does not exist yet.

Short answer: **the engine is not finished.** The everyday editing loop is covered. What is missing is mostly the larger production tools (multi-viewport layouts, data tables, level instances, dedicated asset editors) and, most of all, evidence on real GPUs, Windows, macOS and phones.

## Layout and navigation

| Unreal | Gamut | Status |
|---|---|---|
| Level viewport, Outliner, Details, Content Browser, Output Log | Viewport, Hierarchy, Inspector, Assets, Console, Problems | Have |
| Dockable, saveable layouts | Dock layouts plus workspaces (Getting Started, Level, Animation, Scripting) | Have |
| Main toolbar with Play, Simulate, Platforms | Toolbar with Play/Pause/Step, Quick Add, Build | Have |
| Quick Add (place actors from the toolbar) | Toolbar "Add" menu, same items as the Hierarchy create menu | Have |
| Perspective plus Top/Bottom/Front/Back/Left/Right orthographic views | Projection menu; Alt+G perspective, Alt+J top, Alt+K front, Alt+L left, add Shift for the opposite side (ADR-0954; Alt+H stays "show hidden") | Have |
| Camera speed (1 to 8), RMB+wheel to change it | Speed chip, RMB+wheel, saved in preferences (ADR-0954) | Have |
| WASD fly, Alt+LMB orbit, MMB pan, F to frame | Same bindings | Have |
| View modes (Lit, Unlit, Wireframe, Lighting only, buffer views) | View mode menu with debug views | Have |
| Camera bookmarks (Ctrl+0..9) | Camera bookmarks | Have |
| Play in Editor, Simulate, multiple clients | Play-in-editor with multiplayer clients | Have |
| Game view (G) | Game view toggle | Have |
| Quad viewport layout (2x2) | One viewport | Missing |
| Pilot actor / lock viewport to a camera actor | Not available | Missing |
| Show flags (collision, icons, bounds, navigation) | Viewport Show menu: grid, gizmo, icons (lights, cameras, sounds, particle emitters, reflection probes; ADR-1146), colliders, navigation mesh, bounds, bones, IK, skin weights. No custom per-component icons | Partial |
| Editor Preferences / Project Settings windows | Edit > Preferences, Project Settings | Have |

## Placing and editing objects

| Unreal | Gamut | Status |
|---|---|---|
| Translate/rotate/scale gizmos, local/world space | Gizmos with local/world toggle | Have |
| Grid snap, rotation snap, scale snap values | Snap steps popup | Have |
| Alt+drag to duplicate | Alt+drag on a gizmo handle duplicates and moves the copy (ADR-0954) | Have |
| Ctrl+D duplicate, Delete, copy/paste | Same | Have |
| Snap to floor (End) | Edit > Drop to Floor (End), onto meshes and terrain, one undo step | Have |
| Vertex snapping (V) | Hold V while dragging the Move gizmo: the pivot snaps to the nearest vertex of another object (primitives and imported models) | Done |
| Surface snapping | Hold Ctrl+Shift while dragging the Move gizmo: the selection rests against the mesh triangle or terrain under the pointer (ADR-0960); no align-to-normal rotation | Done |
| Undo history window | History panel | Have |
| Prefab-like reuse (Blueprint classes, Packed Level Actors) | Prefabs with a prefab stage | Have |
| Level instances / sub-levels | Nested prefabs only; no scene-in-scene instances | Missing |
| World Partition streaming | Engine-side streaming of large worlds; no editor grid view | Partial |
| Modeling mode (mesh editing in the editor) | Not available; meshes come from DCC tools | Missing |

## Content Browser and assets

| Unreal | Gamut | Status |
|---|---|---|
| Content Browser with folders, grid/list, thumbnails, filters, search | Assets panel with grid/list, thumbnails, search | Have |
| Reference Viewer, safe rename and move | Find References, reference-safe rename | Have |
| Static Mesh editor (LODs, collision, sockets) | Inspector import settings only | Missing |
| Texture editor (compression, mip preview) | Texture preview in the Inspector | Partial |
| Size Map / asset audit | Not available | Missing |
| Data Tables / Data Assets | Not available; JSON assets edited by hand | Missing |
| Curve assets and Curve Editor | Curves inside the Sequencer only | Partial |
| Marketplace / Fab | Asset store panel | Have |

## Authoring tools

| Unreal | Gamut | Status |
|---|---|---|
| Material Editor | Material graph editor | Have |
| Blueprints | Graph (visual scripting) plus Luau scripts | Have |
| Behavior Trees | Behaviour tree editor plus AI debugger | Have |
| UMG UI designer | UI editor | Have |
| Sequencer | Sequencer | Have |
| Animation Blueprints / state machines | Animation controller editor | Have |
| Control Rig / IK | IK tools | Partial |
| Physics Asset editor | Ragdoll tool | Partial |
| Niagara | Effect editor with live preview | Partial |
| Landscape and Foliage modes | Terrain and foliage tools | Have |
| Splines | Spline components | Partial |
| Localization dashboard | String tables | Have |
| Navigation mesh build and preview | Nav mesh build | Have |
| Lightmass / GPU Lightmass | Lightmap baking | Have |

## Debugging and shipping

| Unreal | Gamut | Status |
|---|---|---|
| Unreal Insights / stat commands | Profiler panel | Have |
| RenderDoc-style frame capture | Frame debugger | Have |
| Gameplay Debugger | AI debugger and script debugger | Have |
| Source control (Perforce, Git) | Git version-control panel | Have |
| Live Coding / hot reload | Script and shader hot reload | Have |
| Packaging for Windows, macOS, Linux, Android, iOS, consoles | Build for Linux, Windows, Android, Web; macOS/iOS untested; no consoles | Partial |

## Runtime gaps that matter more than any panel

1. **No hardware GPU evidence.** CI and development run on a software rasteriser (llvmpipe). Performance claims are unproven on real GPUs.
2. **Windows, macOS and phones have not been checked by a person.** See [HARDWARE_VALIDATION.md](HARDWARE_VALIDATION.md).
3. **Orthographic game cameras in 3D.** The editor's orthographic views use the 3D renderer (ADR-0954), but a `CameraComponent` set to Orthographic still switches the scene to the 2D path.
4. **No Nanite/Lumen equivalents.** Gamut uses LODs, clustered lighting, probes and baked lightmaps. This is a deliberate scope choice.

## Order of work

1. Quad viewport layout and pilot/lock-to-actor.
2. ~~Viewport icons for lights, cameras, sounds and other objects without a mesh (clickable, with a Show flag).~~ Done (ADR-1146).
3. Data tables with a table editor.
4. Static mesh and texture asset editors.
5. Level instances.
6. Standalone curve assets and a curve editor.
7. Orthographic 3D game cameras.
