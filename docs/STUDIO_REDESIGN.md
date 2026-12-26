# Gamut Studio 2: front-end redesign

> Author's note: Studio 2 started from one complaint: the engine could do far more than the editor
> let you find. This page records the research and the design that came out of it.

Status: in progress (started 2026-12-19). ADR-0450 to ADR-0459 are reserved for this work.

This document records the research behind the Studio redesign, the design it produced, and how each part maps onto engine systems. It is the reference for anyone changing the Studio shell, panels or widget kit.

## 1. Why a redesign

Gamut has 34 engine modules. The Studio exposes many of them, but mostly through one generic path: the reflected Inspector (`scene::Schema` fields), the `Entity` menu and the `Window` menu. A user can only find a system if they already know which component or window to look for. Examples found while auditing `editor/src` against `engine/*` on 2026-12-19:

| Engine system | What the engine can do | How the Studio exposed it before |
|---|---|---|
| `engine/human` (MIMIC) | Parametric humans with macros, ARKit face shapes and a fitted 60-joint rig | No Studio file references it; only `gamut human` on the command line |
| `engine/world` | `.vworld` cell streaming, `partition_scene` | No Studio entry point |
| `engine/traffic` | Lane graphs, IDM/MOBIL cars, signals | Only as raw components in Add Component |
| `engine/audio` | Buses, reverb zones, acoustic materials, voice budgets | Inspector fields only, no mixer |
| `engine/render` | Environment, sky, fog, post process volumes, probes, quality tiers | Inspector fields on whichever entity holds them; quality tier in a View submenu |
| `engine/particles` | 20 layered presets, CPU and GPU emitters | A nested menu inside `Entity` |
| `engine/procgen` | Cities, trees | Components only |
| `engine/net` | Listen servers, prediction, link emulation | A Play submenu and a Network window |

The panels themselves are capable but the shell around them was a flat menu bar, a toolbar with four play buttons and five layout presets. Beginners met all 26 panels through the same `Window` menu that experts use.

## 2. What other editors do (research summary)

Sources were read on 2026-12-19. Only public documentation and observable behaviour were used; no code or assets from other engines.

- **Unreal Engine 5.** Menu bar, main toolbar with Play and platform launch, the level viewport with its own toolbar for transform tools, snapping and view modes, Outliner, Details panel, and a Content Drawer that opens from the bottom bar or Ctrl+Space and closes when it loses focus ([Unreal Editor interface, UE 5.9](https://dev.epicgames.com/documentation/unreal-engine/unreal-editor-interface?lang=en-US), [Intro to UE](https://dev.epicgames.com/documentation/unreal-engine/intro-to-ue?lang=en-US)). Each asset type has its own editor (Blueprint, Material, Niagara, MetaSound, Sequencer).
- **Unity 6.** The Scene view hosts overlays: toolbars and panels that dock to the edges of the view, show contextual tools for the selection, and can be saved as configurations ([Unity Overlays](https://docs.unity3d.com/6000.6/Documentation/Manual/overlays.html)). Unity 6.4 adds collapsible dynamic overlay panels on either side of the Scene view ([New in Unity 6.4](https://docs.unity3d.com/6000.4/Documentation/Manual/WhatsNewUnity64.html)). Shader Graph and VFX Graph give artists node-based authoring with live preview ([Unity graphics features](https://unity.com/features/graphics)).
- **Godot 4.8.** Main menu on the left, workspace switch buttons (2D, 3D, Script, Game, Asset Library) in the centre, playtest buttons on the right, docks on both sides and a bottom panel; a distraction-free toggle maximises the viewport ([First look at Godot's interface](https://docs.godotengine.org/en/stable/getting_started/introduction/first_look_at_the_editor.html)). In 4.8 the main screens became regular docks that can float or close ([Godot 4.8 release](https://godotengine.org/releases/4.8/)).
- **CRYENGINE Sandbox.** Flow Graph for level logic "without requiring any knowledge of scripting or coding", and Schematyc for reusable entity logic with components, signals, state machines and timers ([Flow Graph](https://www.cryengine.com/docs/static/engines/cryengine-5/categories/23756816/pages/29450509), [Schematyc](https://www.cryengine.com/docs/static/engines/cryengine-5/categories/23756816/pages/36868211)). Tools menu lists dedicated editors for environment, particles, terrain, vegetation, audio controls, dialogue and Track View ([Sandbox menu bar](https://www.cryengine.com/docs/static/engines/cryengine-5/categories/23756816/pages/35848624)).
- **Blender.** Workspaces are predefined layouts geared to one task (Layout, Modeling, Shading, Animation, Scripting) switched with tabs along the top ([Blender workspaces](https://docs.blender.org/manual/en/latest/interface/window_system/workspaces.html)).
- **Roblox Studio.** Explorer (data model tree), Properties grouped into sections, a Toolbox of insertable assets, and a Command Bar ([Roblox Studio interface](https://create.roblox.com/docs/en-us/studio/overview)).
- **GDevelop.** Event sheets of conditions on the left and actions on the right; when every condition is true the actions run ([GDevelop standard events](https://wiki.gdevelop.io/gdevelop5/events/standard/)).
- **Unreal MetaSounds.** Node graphs for procedural audio, previewed live in the editor ([MetaSounds](https://dev.epicgames.com/documentation/unreal-engine/metasounds-the-next-generation-sound-sources-in-unreal-engine?lang=en-US)).

Patterns that recur across all of them, and which Gamut adopts:

1. **Task workspaces** (Blender, Godot) rather than one layout plus a long Window menu.
2. **A placement palette** (Unreal Place Actors, Roblox Toolbox) so creating things is visual and categorised.
3. **Viewport overlays** (Unity) for transform tools, view modes and contextual tools, instead of extra windows.
4. **A content drawer** (Unreal) so assets are one shortcut away without permanently costing screen space.
5. **Dedicated tools per system** (Unreal, CRYENGINE) with a single place that lists them all.
6. **Logic without code** at two levels: ready-made behaviours (Roblox, GDevelop) and node graphs (Blueprint, Flow Graph), with text scripting beside them.

## 3. Design principles

1. **Every engine system is reachable in two clicks** from the Systems hub, which lists each system, what it does, its maturity, how much of it the open scene uses, and actions to add it or open its tool.
2. **One Studio, three densities.** An Experience setting (Guided, Creator, Expert) changes what is shown, never what the project can do. Guided hides expert fields and keeps the guide visible; Expert shows every field, IDs, statistics and dense spacing. All three edit the same files.
3. **Keep the operations, replace the presentation.** `Editor` keeps its plain methods (tests and the CLI drive them). The shell, toolbars, inspector layout and panel chrome are rewritten on top of them. Window names stay the same so saved layouts and tests keep working.
4. **Dear ImGui stays** (ADR-0005, reconfirmed in `docs/ENGINE_COMPONENT_MATRIX.md` §2.13). The redesign is a design system and shell on top of it, not a toolkit swap.
5. **Plain language first, exact numbers available.** Labels say what a value does; tooltips give units and ranges.
6. **No hidden state.** Workspaces, experience level and panel visibility are saved in `studio_preferences.json` and `editor_layout.ini` beside the existing preferences.

## 4. The new shell

```
+----------------------------------------------------------------------------------+
| File Edit Create Assets View Window Play Help                        (menu bar)  |
+----------------------------------------------------------------------------------+
| [save undo redo] | Build  Logic  Art  Animate  World  Characters  Audio  UI      |
|                  | Debug  Ship    (workspace tabs)     [> || []  o]  Quality  Me |
+----------------------------------------------------------------------------------+
|  Place  | Hierarchy |                VIEWPORT                     | Inspector    |
|  (tool  |           |  [transform tools] [view modes] [snap]      |              |
|  box)   |           |                                              |              |
|         |           |                                              |              |
+----------------------------------------------------------------------------------+
| Assets / Console / Problems (bottom dock)                                        |
+----------------------------------------------------------------------------------+
| project · scene · saved | status message | problems · errors · warnings · fps    |
+----------------------------------------------------------------------------------+
```

### 4.1 Workspaces

| Workspace | Purpose | Panels |
|---|---|---|
| Build | Assemble a level | Place, Hierarchy, Viewport, Inspector, Assets, Console |
| Logic | Visual scripts, behaviour trees, script debugging | Graph Editor, Behaviour Tree, Hierarchy, Inspector, Script Debugger, Console |
| Art | Materials, shaders, imported assets, Asset Store | Material Editor, Graph Editor, Assets, Asset Store, Inspector |
| Animate | Animation state machines and the Sequencer | Animation, Sequencer, Hierarchy, Inspector |
| World | Terrain, tilemaps, environment and lighting, streaming, traffic | Environment, Terrain Tools, Tile Palette, World, Hierarchy, Inspector |
| Characters | Gamut Anatomy bodies, ragdolls, skeletons | Character Creator, Hierarchy, Inspector |
| Audio | Mixer and sound placement | Audio Mixer, Hierarchy, Inspector, Assets |
| UI | HUDs and menus | UI Editor, Hierarchy, Inspector |
| Debug | Profiling, networking, AI | Profiler, Network, AI Debugger, Console, Problems |
| Ship | Validate and export | Problems, Project Settings, Systems |

Workspaces are a superset of the earlier five layout presets (Default, Level Design, Animation, Scripting, Debugging), which remain available as custom layouts.

### 4.2 Panels added

- **Place**: a categorised, searchable grid of everything that can be created: shapes, lights, cameras, 2D, characters, gameplay roles, environment, effects, audio, UI, physics, AI, cinematics.
- **Systems**: the engine system catalogue described in §3.1.
- **Environment**: the scene's sky, sun, fog, exposure and post process in one place, plus quality tier and lighting bake.
- **Character Creator**: Gamut Anatomy bodies (ADR-0600, ADR-0601) from grouped sliders (Body, Torso, Legs, Arms, Head) with a filter, reset arrows, presets, randomize, skin swatches and a Measure card; saved as `.gbody` parameters plus a rigged `.glb` with the starter clips.
- **Audio Mixer**: bus levels and the audio entities in the scene.
- **World**: streaming partitions and large-world tools.

### 4.3 Inspector

The Inspector shows a header card (type icon, name, active toggle, prefab state), a property filter, and component cards. Each card has a coloured category stripe, its icon, a menu (reset, copy, paste, remove, help) and a two-column grid with labels on the left, as in Unity's Inspector, Godot's Inspector and Unreal's Details panel. In Guided mode cards start with the most common fields.

## 5. Studio 3: depth without more tabs

Studio 2 gave every task a workspace. A review of the 0.2.0-rc.2 screenshots found that several workspaces were shells: Logic, Animate and UI opened on empty panels, every workspace showed the full Hierarchy (222 entities in the sample) and the unfiltered Assets panel, and the Inspector still showed raw strings where a picker belongs. Studio 3 keeps the shell and the panel count and makes each workspace useful on its own. The rule is unchanged: no new top-level tabs; a feature is reached from the workspace that needs it, the command palette, or a context menu.

### 5.1 Workspaces focus the shared panels

- Switching workspace scopes the Hierarchy with an ordinary search term (Animate and Characters: `t:animator`; Audio: `t:audio`; Logic: `t:script`; UI: `t:ui`). A pill above the tree says what is shown ("Showing animated objects (3)") and Show all clears it. When nothing in the scene matches, the scope turns itself off so a workspace never opens on an empty tree.
- The Assets panel opens on the workspace's kind (Audio: sounds, Logic: scripts, Art: materials); the kind filter stays one click away.

### 5.2 No empty dead ends

Panels that need a selection or a file now list what can be opened instead of only saying "nothing selected": the Animation panel lists entities with an Animator, the Graph Editor lists visual scripts and material graphs next to its New buttons, and the Sequencer lists sequence assets. The shared widget is `kit::start_list`.

### 5.3 Speak the user's previous engine

Edit > Preferences > Coming from (Unity, Unreal Engine, Godot) adds that engine's names to Window menu tooltips ("Inspector (Details in Unreal)") and to the command palette: typing "Details", "Outliner", "Content Browser", "PackedScene" or "GameObject" finds the Gamut equivalent and opens it. The glossary (`editor/src/glossary.cpp`) has about 30 entries and is the single source for both. Shortcuts already follow the common Unity/Unreal conventions (W/E/R, F, End, Alt+P), so there is no separate keymap preset.

### 5.4 Inspector: pickers, not strings

- Fields named `*_action` (Player Movement, Character Controller and similar) are a dropdown of the project's input actions. A name that is not in Project Settings > Input stays shown, marked "not in Input", so nothing is lost silently.
- Sprite UV Region is two labelled corners (UV Top Left, UV Bottom Right) instead of four unlabelled numbers.
- Sprite Texture and Normal Map have a Pick button: a searchable list of the project's textures with None. Dropping from Assets still works.
- Component cards show the everyday fields first. Input actions fold into "Controls (n)" and fine tuning marked `FieldOptions::advanced` (coyote time, jump buffer, head sway, step length and similar) into "Advanced (n)". Expert mode, or typing in the property filter, shows every field in place; a fold with a prefab override opens itself so the marker is seen.

### 5.5 Honest numbers

The status bar fps is measured from the wall clock rather than the host's fixed timestep, so it agrees with the Profiler; frames slower than 1 fps show as seconds per frame.

### 5.6 Still to do

- Texture thumbnails in asset slots; units in every field tooltip; `advanced` marked on more engine components (physics, rendering, audio).
- One Add button per panel and amber only on the primary action (check marks and slider grabs are already neutral, ADR-1141; the viewport toolbar icons already have tooltips).
- A larger preview for the Character Creator in the Characters workspace.
- Studio coverage for World, Terrain, Traffic, Navigation, Motion Matching and Groom.
- Usability sessions with Unity, Unreal and Godot users, and interactive use on Windows and macOS; none has been done yet.

## 6. Tutorials

The website gets long-form, multi-chapter tutorials that use the new Studio to build complete games: a 2D arcade shooter, a top-down adventure, a 2.5D hybrid platformer, a first-person game and a third-person game. Each chapter states which systems it uses so that, across all tutorials, every engine system is used at least once.

## 7. Verification

- `gamut_editor_tests` (doctest under Xvfb) must stay green; new panels get tests that drive them through `Editor` methods.
- Screenshots in `docs/images` and the website are captured from the real Studio under Xvfb with lavapipe.
- Nothing in this document claims hardware, Windows or macOS validation that has not been done.
