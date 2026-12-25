# Gamut Studio — UI/UX critique, redesign plan and workflow gaps

Date: 2026-12-25. Scope: Studio (editor) visuals, theme/styling code, daily developer workflow gaps.
Inputs: `docs/images/studio-*.jpg` (CI captures at 1600x900, Xvfb + lavapipe, `.github/workflows/studio.yml`), `assets/brand/*`, `docs/STUDIO_REDESIGN.md`, `STUDIO_GAP_AUDIT.md`, `UNREAL_EDITOR_PARITY.md`, `FIRST_HOUR_COMPARISON.md`, `ENGINE_CRITIQUE.md`, `BRAND.md`, `editor/src/**`, `engine/ui/**`, `third_party/**`. The repo was read only; nothing was built.

## TL;DR

- Toolkit: Dear ImGui 1.93.0 with docking and dynamic fonts, plus `imgui_color_text_edit`. ADR-0005 keeps ImGui. Tokens already live in one header (`engine/ui/include/gamut/ui/style.hpp`), and there is a widget kit (`editor/src/widgets*.cpp`). **Verdict: reskin plus shell refinement, not a rebuild.** Most of the problems are token values, overloaded accent meaning, fractional layout defaults, empty states and truncation. All of these can be fixed in ImGui.
- Five biggest visual problems:
  1. The viewport gets only about 19–32% of the window in most workspaces.
  2. Five stacked chrome bands take about 18% of the height before any content.
  3. Orange means at least eight different things.
  4. Surfaces are nearly the same luminance (raised vs panel 1.14:1, base vs panel 1.1:1), so input fields and panel edges disappear.
  5. Hint/disabled text measures 3.3–3.8:1 and fails WCAG 4.5:1.
- `BRAND.md` says `kAccent` is Gamut amber `#F7A33A`. That is wrong: the code uses `#F57A2E`. The brand Ink `#0A0B0D` also does not match `kSurfaceBase #131417`.
- There is no monospace font anywhere. The console, Script Editor and profiler tables all use proportional Inter. (Done 2026-12-25: JetBrains Mono, ADR-1160.)
- The parity doc is out of date. `UNREAL_EDITOR_PARITY.md` still lists Quad viewport and pilot as missing, but `extra_viewports.cpp` (ADR-1065) and "Eject Pilot" in `panels.cpp` ship.
- Top missing day-to-day features, none of which the gap audit marks done:
  1. Project-wide find in files
  2. Viewport icons for lights, cameras and audio
  3. Notification/background-task centre
  4. Luau LSP-grade hover and cross-file navigation
  5. VCS conflict/blame/visual scene diff
  6. Asset size map/audit
  7. Data tables and curve assets (done, ADR-1153, ADR-1154, ADR-1158, ADR-1159)
  8. Per-draw frame debugger (done, ADR-1156; remote trace download open)
  9. Device simulator
  10. Blender `.blend` import/live-link (import and Send to Gamut done, ADR-1157; live link open)

---

## 1. Visual critique of each screenshot

### Method and shared chrome

All captures are 1600x900. I estimated viewport share by eye from panel bounds, so treat the numbers as approximate (±3 points).

The same shell appears in every shot, from top to bottom:

1. Menu bar (~24 px)
2. Main toolbar (~31 px): save/undo/redo/export, an orange "+ Add", play/pause/step/stop/record in the centre, and "Search commands Ctrl+Shift+P"
3. Workspace bar (~28 px): Build World Logic Art Animate Characters Audio UI Debug, an unlabelled "Auto (Low)" quality dropdown, and the Guided/Creator/Expert segmented control
4. Dock tab row (~24 px)
5. Viewport toolbar (~38 px)

That is about **145 px (≈18% of the height) before the first content pixel**, plus a status bar.

By comparison, Godot puts the menus, the main-screen switcher (2D/3D/Script/AssetLib) and the play buttons in a **single** top row ([Godot first look](https://docs.godotengine.org/en/stable/getting_started/introduction/first_look_at_the_editor.html)). Unreal 5 introduced compact toolbar icons and an option to maximise the viewport ([UE 5.0 release notes](https://dev.epicgames.com/documentation/unreal-engine/unreal-engine-5.0-release-notes?application_version=5.0)), and it has a "use small toolbar icons" preference ([UE editor preferences](https://dev.epicgames.com/documentation/es-mx/unreal-engine/unreal-editor-preferences?application_version=5.1)).

Problems seen in every screenshot:

- **Accent overload.** The orange `#F57A2E` is used for primary buttons (+Add, Import), the selected experience level (Creator), the active gizmo tool, the selected hierarchy row, the Transform card stripe, every checkmark, slider grabs, the thumbnail toggle, the step-button outline and the active-tab overline. On top of that, the lava in the sample scene is orange. When everything is highlighted, nothing is. Unity's guidelines keep the brand colour out of state: selection is `#2C5D87` blue, inputs are neutral `#2A2A2A`, and they explicitly say "avoid hard-coded colours" ([Unity Foundations colour palette](https://www.foundations.unity.com/fundamentals/color-palette)).
- **Flat surfaces.** Measured with WCAG relative luminance:
  - raised (inputs) vs panel: 1.14:1
  - base vs panel: 1.1:1
  - border vs panel: 1.4:1

  Input fields are told apart only by a faint fill. WCAG 1.4.11 asks for 3:1 on the visual information that identifies a control ([W3C Understanding 1.4.11](https://www.w3.org/WAI/WCAG22/Understanding/non-text-contrast?-=)).
- **Hint text fails contrast.** `kTextDisabled #737885` is used for `ImGuiCol_TextDisabled`, which ImGui also uses for input hints, menu group captions and secondary labels. It measures 3.78:1 on panel and 3.33:1 on raised, below the 4.5:1 that [WCAG 1.4.3](https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum) requires for body text. Because "Search assets…" and similar hints are *active* content, the inactive-control exemption does not cover them.
- **Every tab has a close "x"**, including Hierarchy and Inspector. A beginner can close a core panel with one click and has no obvious way back other than Window ▸ Reset.
- **Typography.** Inter Medium at 15 px is used everywhere, with a Bold weight for headings. There is no Regular weight and no monospace. At 15 px Medium the UI looks heavy and wastes width; Unity's editor uses Inter at a 12 px default ([Unity typography](https://www.foundations.unity.com/fundamentals/typography)). Numbers in fields are not tabular, so columns of values jitter when they change.
- **Icons.** About 60 hand-drawn `ImDrawList` icons (`kit::Icon`) have a consistent stroke, but several are ambiguous. For example, the Player entity gets the same sine-wave glyph as animation assets, and audio uses a generic speaker. Silhouettes at 14–16 px are weak compared with Lucide/Phosphor-class icon sets.
- **Status bar is good**: project, scene, Saved state, entity count, last message, problem counts, fps. Keep it.

### Per-screenshot notes

| Shot | Viewport share | What works | Main issues |
|---|---|---|---|
| studio-build-3d | ≈32% | Inspector header card (icon, name, "4 components" pill); filter field; component cards with category stripe; clear status bar | The Getting Started dock takes 40% of the left column at 1600 px. Vector fields are identified by a colour stripe only, with no X/Y/Z letters, which fails colour-blind users (WCAG 1.4.1). The component "X" remove button is a one-click destructive action next to the fold arrow. The Assets panel has an unexplained "88 px" thumbnail slider and truncated names ("gamut_loco.."). The Player icon is the same as the animation icon. |
| studio-build-2d | ≈32% | Same shell as 3D, consistent | The Sprite card shows "Texture: player.png  Clear" as plain text while Environment Map uses a proper asset field, so similar fields look different. Unchecked Flip X/Y boxes look disabled. UV Region shows 4 unlabelled numbers. |
| studio-logic | 0% (graph instead of viewport) | Graph editor and console docked | The graph empty state is top-left text plus two buttons over a huge blank canvas. That differs from the centred `kit::empty_state` the Inspector uses. The left-bottom Assets column is too narrow: "Search asset" and the "+" import button are clipped. The Console has a horizontal scrollbar and clipped lines. Filter toggles are orange checkboxes. |
| studio-art | ≈27% | Looks/Place tiles are friendly | Look names are truncated ("Neutral…"). The viewport stats pill is cut mid-word ("27 draw") because `panels.cpp` ~1479 builds a single string and clips it. Place tiles use big orange circles, which is accent overload again, and their descriptions are truncated. |
| studio-animate | ≈19% | Sequencer/Animation docks present | About 60% of the window is empty states ("Nothing selected", "Select an entity with an Animator.", empty Sequencer). The workspace should list animated entities or offer a "Pick an animated object" chooser, not three blanks. |
| studio-world | ≈50% (best) | Viewport finally dominates | The World workspace does not put its own tools first: the World tab sits behind Hierarchy, and Terrain/Environment are not visible. Left-bottom tab overflow is shown as "P◀▶". |
| studio-characters | ≈27% | Good in-panel character preview | Tab label truncated ("Charact…"); preset chips clipped at the panel edge. |
| studio-audio | ≈27% | Mixer is a real mixer | Strips wrap onto a second row instead of scrolling horizontally. "Duck…" is truncated. Meters show full green height while the header says "0 playing", which is misleading. |
| studio-ui | ≈16% canvas | Hierarchy + Inspector for widgets | Dark canvas on a dark panel, with no checkerboard, device frame or safe-area guides. A "Help" dropdown is the first toolbar item. |
| studio-debug | ≈23% | Profiler, Network, Console | The profiler says "1467.28 ms (1 fps)" while the status bar says "60 fps". That is contradictory in a marketing image; it comes from the lavapipe CI capture. Right side is Inspector/Network empty states. |
| studio-hybrid | ≈32% | Fine | Same inspector issues as Build. |

### Comparison with other editors

- **Unreal 5.x**: darker theme with user-editable Themes, compact toolbar icons, a Content Drawer (Ctrl+Space) that keeps the browser off the main layout, and maximise viewport ([UE 5.0 notes](https://dev.epicgames.com/documentation/unreal-engine/unreal-engine-5.0-release-notes?application_version=5.0); [Customizing UE](https://dev.epicgames.com/documentation/en-us/unreal-engine/customizing-unreal-engine)). UE 5.8 added Details-panel favourites and a "modified properties" filter, unified settings and a shortcut manager ([UE 5.8 notes](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-5-8-release-notes)). Gamut's three-column default with a big bottom dock is close to UE, but UE's default viewport share is higher because the Content Browser is a drawer.
- **Unity 6**: Inter at 12 px with a 9/10/11/12/14/19 scale ([typography](https://www.foundations.unity.com/fundamentals/typography)); Inter is the default editor font ([Preferences](https://docs.unity.com/en-us/engine/6000.3/manual/unity-editor/editor-settings-reference/preferences/general)). Neutral greys (#191919 toolbar, #383838 window, #2A2A2A inputs) and a blue selection ([palette](https://www.foundations.unity.com/fundamentals/color-palette)). Scene-view Overlays keep tools inside the viewport rather than in extra bands ([Overlays](https://docs.unity3d.com/6000.6/Documentation/Manual/overlays.html)).
- **Godot 4.x**: themeable through base colour, accent colour, contrast, base spacing / spacing preset, corner radius, extra borders, icon saturation, follow-system theme and a separate code font and size ([EditorSettings](https://docs.godotengine.org/en/stable/classes/class_editorsettings.html)). Ships Light and Black (OLED) presets ([Customizing the editor](https://docs.godotengine.org/en/stable//tutorials/editor/customizing_editor.html)). This "few seed values generate the whole theme" model fits Gamut's token header well.
- **Blender 4.x/5.x**: a Resolution Scale plus Line Width preference ([Interface prefs](https://docs.blender.org/manual/en/latest/editors/preferences/interface.html)), full theme presets ([Themes](https://docs.blender.org/manual/en/4.5/editors/preferences/themes.html)) and task workspaces ([Workspaces](https://docs.blender.org/manual/en/latest/interface/window_system/workspaces.html)). Gamut's workspace bar is directly comparable and done well. Blender keeps the active workspace's main editor large.
- **Defold**: six panes, with F6/F7/F8 to toggle panes, project search (Ctrl+Shift+F), a Changed Files pane with Diff/Revert, dependency tracking from the context menu, an editor HTTP server with an OpenAPI spec, and editor styling ([Defold editor manual](https://defold.com/manuals/editor/)). Also hot reload ([manual](https://defold.com/manuals/hot-reload/)).
- **O3DE**: Entity Outliner / Asset Browser / Entity Inspector, custom entity icons, a pinnable inspector, a Console Variables editor and Python editor automation ([O3DE editor guide](https://www.docs.o3de.org/docs/user-guide/editor/); [editor tour](https://docs.o3de.org/docs/welcome-guide/tours/editor-tour/)).
- **Bevy**: no official editor yet; work happens in [bevy_editor_prototypes](https://github.com/bevyengine/bevy_editor_prototypes). Gamut is far ahead here.

Beginner clarity verdict: the Guided/Creator/Expert levels, Getting Started guide, empty states with actions and plain-language labels ("A bulb that lights everything around it") are better than any of the above for a first hour. The weakness is visual: too many bands, too many orange things, and too much space given to helpers instead of the scene.

---

## 2. Redesign proposals (feasible in Dear ImGui 1.93)

### 2.1 Reskin vs rebuild

A reskin plus shell refinement is the better choice. Reasons:

1. All base colours, spacing, radii and type scale already come from `gamut::ui::tokens`.
2. ImGui 1.92+ dynamic fonts allow any size at runtime, no glyph ranges, merged icon fonts and automatic oversampling ([ImGui 1.92.0 release](https://github.com/ocornut/imgui/releases/v1.92.0); [FONTS.md](https://skia.googlesource.com/external/github.com/ocornut/imgui/+/refs/tags/v1.92.6/docs/FONTS.md)).
3. The test suite drives `Editor` methods, so a toolkit swap would invalidate most of it.
4. The visible defects listed above are token and layout issues.

The one hard ImGui limitation is **no text shaping, RTL or bidi** (same 1.92 release note). The vendored Noto Arabic and Bengali fonts therefore cannot render a correctly shaped Arabic or Bengali *editor* UI. That is a localisation problem, not a reason to rebuild. If editor RTL ever matters, pre-shape strings with HarfBuzz into glyph runs. Do not swap the toolkit.

### 2.2 Theme tokens (exact values)

The goal is to align with the brand, give surfaces clearer steps, reserve the accent for specific meanings and pass WCAG. Contrast was computed with the WCAG formula; ratios are against `panel` unless stated.

| Token | Current | Proposed | Use | Contrast |
|---|---|---|---|---|
| kSurfaceBase | #131417 | **#0E0F12** | menu/toolbar/status, tab strip | — |
| kSurfacePanel | #1C1E22 | **#17191D** | panel bodies | — |
| kSurfaceSunken (new) | — | **#111216** | viewport letterbox, asset grid well, graph canvas | — |
| kSurfaceRaised | #26282D | **#22252B** | inputs, cards | 1.15 fill + border below |
| kSurfaceHover | #32343B | **#2C3038** | hover | — |
| kSurfaceActive | #3D4049 | **#363B45** | pressed, active tool | — |
| kBorder | #34373E | **#2E323A** | decorative dividers | 1.37 (decorative, OK) |
| kBorderField (new) | — | **#646A77** | 1 px input/checkbox outline | **3.24** on panel (passes 1.4.11) |
| kText | #ECEEF2 | **#E8EAEE** | body | 14.6 |
| kTextMuted | #A3A9B6 | **#A4AAB6** | labels, captions | 7.55 |
| kTextHint (new) | — | **#8C929E** | placeholders, group captions | **5.63** (4.91 on raised) |
| kTextDisabled | #737885 | **#6A707C** | truly inactive only | 3.54 (exempt) |
| kAccent | #F57A2E | **#F7A33A** (brand amber) | primary CTA, focus, selection marker | 8.59; Ink on amber 9.61 |
| kAccentHover | — | **#FFC766** (light amber) | | |
| kAccentPressed | — | **#D9661A** (deep amber) | | Ink on it 5.5 |
| kTextOnAccent (new) | kSurfaceBase | **#0A0B0D** (Ink) | text on amber | 9.61 |
| kSelection (new) | AccentSoft α.45 | **#3A2E1E** (amber ≈18% over panel) + 2 px #F7A33A left bar | selected rows/items | text on it 10.97 |
| kSelectionInactive (new) | — | **#2A2D33** | selection in unfocused window | — |
| kFocusRing (new) | — | **#F7A33A**, 2 px | keyboard nav focus | WCAG 2.4.13 style |
| kSuccess / kWarning / kDanger / kInfo | various | **#5CCB7A / #F2C14E / #F2665C / #6FAEF5** | status | 8.6 / 10.5 / 5.7 / 7.6 |
| kAxisX/Y/Z | #E34F4A / … / #4A87F5 | **#E5534B / #6CC24A / #4C8DF6** | always paired with X/Y/Z letters | 4.75 / 7.9 / 5.4 |

Accent rules, written into `style.hpp` comments and enforced by review:

- Amber is used **only** for the primary action per panel, focus, the selection marker and the active workspace/tab overline.
- Checkmarks, slider grabs, toggles-on and the selected segmented item use `kText` on `kSurfaceActive`, which is how Unity and Godot handle these states.
- Active viewport tool: `kSurfaceActive` fill + 2 px amber underline, not a full orange fill.
- Add `kCategory*` tokens (Transform, Rendering, Physics, Audio, Script, UI, Animation) for card stripes, and `kGraphPin*` tokens (exec, bool, int, float, vec, string, entity, asset). These replace the 62 `IM_COL32` literals in `graph_panel.cpp` (pin colours at lines ~48–55) and the 32 in `sequencer_panel.cpp`.

Density and size tokens:

- `kFontBase` 15 → **14 px** (Unity uses 12, Godot defaults to 14).
- Add a "Compact" density for Expert: FramePadding (6,3), ItemSpacing (6,4). Default stays at (8,5)/(8,6). This is similar to Godot's spacing preset.
- Keep the radii at 3/5/8 and the 2–32 spacing scale.

Fonts:

- Body: **Inter Regular 14 px** plus Medium for labels and SemiBold for headings. This means vendoring Inter Regular/SemiBold alongside the existing Medium/Bold (OFL 1.1; licence already in `third_party/fonts/inter/LICENSE.txt`).
- Enable Inter's `tnum` style by using a tabular-figures build, or else set numbers in mono.
- Code and data: **JetBrains Mono Regular 13 px** (OFL 1.1, [JetBrains Mono](https://www.jetbrains.com/lp/mono/)) for the console, Script Editor (`imgui_color_text_edit`), profiler/frame-debugger tables, numeric drag fields (optional) and the cvars console.
- Remove the manual `OversampleH = 2`; since 1.91.8/1.92, automatic oversampling is recommended ([FONTS.md](https://skia.googlesource.com/external/github.com/ocornut/imgui/+/refs/tags/v1.92.6/docs/FONTS.md)).

Themes:

- Dark (default), High Contrast (exists, ADR-1066) and a new **Light** theme:
  - panel #F4F4F2, base #E6E6E3, raised #FFFFFF, text #16181D (16.1), muted #4E535C (7.0), hint #6B7079 (4.52)
  - accent text #A8540F (4.84); amber fills keep Ink text
  - field border #8A8F98 (3.25 on white)
- Brand amber on light is only 1.86:1, so in Light use amber as a *fill* with Ink text, never as text.
- This matches Godot's Light and Black presets ([Godot](https://docs.godotengine.org/en/stable//tutorials/editor/customizing_editor.html)) and Blender's theme presets.

### 2.3 Icon set

Replace the hand-drawn vector icons with an **icon font merged into the ImGui atlas** (private-use codepoints) and keep `kit::Icon` as the public enum. `draw_icon` becomes a lookup table from enum to codepoint, falling back to the old `ImDrawList` path for anything unmapped.

- First choice: **Lucide** (ISC; a few glyphs derived from Feather under MIT), shipped as `lucide.ttf` in `lucide-static` ([npm](https://www.npmjs.com/package/lucide-static), [licence](https://lucide.dev/license)). It has a consistent 2 px stroke, 1,500+ glyphs and matches the current line style.
- Alternative: **Phosphor** (MIT, 6 weights including fill/duotone; PUA webfonts, [phosphor-icons/web](https://github.com/phosphor-icons/web)). Useful if filled "active" states are wanted.
- Avoid as primary: **Material Symbols** (Apache 2.0, variable fill/wght/grad/opsz axes, [docs](https://developers.google.com/fonts/docs/material_symbols), [repo](https://github.com/google/material-design-icons)). ImGui does not drive variable axes, so you would bake static instances.
- Specific fixes:
  - distinct glyphs for Player/Character (user), Animation (clapperboard/film), Script (file-code), Audio source (audio-lines) vs audio asset (file-audio), Light (lightbulb/sun), Camera (video)
  - add licence text to `third_party/fonts/lucide/LICENSE`
  - add an entry to `docs/THIRD_PARTY` (or the equivalent notices file)

### 2.4 Layout defaults per resolution

`Editor::build_layout` (`editor/src/workspace.cpp` ~509) uses fractions only (left 0.18, right 0.23, bottom 0.25; Getting Started 0.40 of left). Change this to **pixel-clamped columns based on `io.DisplaySize` / UI scale**, and set **viewport ≥45% of window** as a design rule checked by the screenshot test.

| Logical width | Left column | Right (Inspector) | Bottom | Helpers |
|---|---|---|---|---|
| ≤1366 | 220 px | 300 px | collapsed to a tab strip; Assets as an overlay drawer (Ctrl+Space, like UE Content Drawer) | Getting Started becomes a floating card / toast-style coach, not a dock |
| 1367–1919 (incl. 1600 CI) | 240 px | 320 px | 220 px | Getting Started tab behind Hierarchy in Creator/Expert; 30% split only in Guided |
| 1920–2559 | 280 px | 360 px | 260 px | as today |
| ≥2560 | 320 px | 420 px | 300 px | optional second right column (Material/Environment) |

Per-workspace fixes:

- World: focus the World/Terrain tab and show the Environment inspector.
- Animate: give the bottom dock 0.45 only when an Animator is selected; otherwise show an "Animated objects" list in the Animation panel.
- Logic: keep a small viewport (or a picture-in-picture viewport overlay) so you can see the result of the graph.
- Audio: mixer scrolls horizontally.

### 2.5 Shell, panel headers, inspector, toolbar

Toolbar and shell (`studio_shell.cpp`, `panels.cpp::draw_toolbar`):

- Merge the main toolbar and the workspace bar into **one 36 px row**: left = workspaces; centre = play cluster; right = quality, experience level, command search. This saves about 28 px.
- Give the quality dropdown a label ("Preview quality: Auto (Low)") or an icon with a tooltip.
- Make the step/record buttons secondary (neutral) so Play is the only amber control.

Docking and tabs:

- For core panels (Hierarchy, Inspector, Viewport, Assets) set `ImGuiWindowFlags_NoClose` or use `ImGuiTabItemFlags_NoCloseButton`. Closing moves to the tab's context menu.
- Tab overflow should use ImGui's tab-list popup button (`ImGuiTabBarFlags_TabListPopupButton` / `FittingPolicyScroll`) instead of "P◀▶" truncation.
- Panel header: icon + title + overflow "⋯" menu (pin/lock, help, reset). An O3DE-style **pin/lock inspector** is a real gap (no hits for lock/pin inspector in `editor/src`).

Inspector (`widgets_v2.cpp::prop`, `widgets.cpp::component_card`, `kit::axis_drag`):

- Axis fields: draw an "X/Y/Z" letter inside the colour stripe.
- Move component remove into the card's "⋯" menu (Remove, Reset, Copy/Paste, Move up/down). One-click X removal is risky even with undo.
- Use one **asset field** widget everywhere: thumbnail, name, picker button, clear, drag-drop target, "show in Assets". This replaces "Texture: player.png Clear" in Sprite.
- Show a modified-from-default/prefab marker: an amber 2 px left tick plus a "Revert" item, as in Unity's prefab overrides.
- Add **Favourites** and a **"Modified only" filter** next to the inspector search (UE 5.8).
- Use tabular numbers and label unlabelled vectors (UV Region → X, Y, W, H).

Empty states:

- Every panel uses the centred `kit::empty_state` (icon, one sentence, 1–2 actions), including Graph, Animation and Sequencer, which are top-left today.
- Prefer "show the likely thing" (a list of animated entities) over "Nothing selected".

Viewport stats:

- Build the summary from segments in priority order (tier, draws, tris, sprites, view) and drop segments that do not fit instead of clipping mid-word (`panels.cpp` ~1479–1500).

Assets panel:

- Replace the "88 px" slider with a S/M/L segmented control.
- Middle-truncate names ("gamut_lo…motive") and show the full name in a tooltip.

Audio and Profiler:

- Meters should fall to the floor when nothing plays.
- Profiler: in CI screenshots, make the lavapipe frame-time contradiction disappear. Either show "CPU-rendered capture" in the header, or have the status bar and profiler read from the same source.

---

## 3. Missing day-to-day features (ranked)

Each item was checked against `STUDIO_GAP_AUDIT.md`. Items it marks done are excluded: script open/new, integrated Script Editor, collision layers, Preferences, prefab mode, shortcut editor, frame debugger (colour targets), logcat, test runner, VCS panel (push/branches/history), LFS locks, Find References + safe rename, hot reload, quad view, CI workflow generator, string tables + pseudo-loc, RenderDoc capture, remote profiler, remote scene read-only, cvars console, export presets, High Contrast, and others. "rg" means I searched `editor/src` and `editor/include` for the term.

| # | Feature | Evidence it is missing | Peer reference | Why it ranks here |
|---|---|---|---|---|
| 1 | **Project-wide find in files** (text in scripts, graphs, scenes, string tables) with a results pane | rg: 0 hits for find-in-files. The command palette fuzzy-searches actions/assets/entities, which covers quick open, but not file contents. | Defold Ctrl+Shift+F ([manual](https://defold.com/manuals/editor/)); Godot Find in Files | Used hourly by anyone who writes Luau |
| 2 | **Viewport icons/billboards for lights, cameras, audio sources, triggers** (clickable, scale with distance, toggle in Show menu) | Parity doc lists it missing; `panels.cpp` icons are Hierarchy-only | O3DE custom entity icons ([guide](https://www.docs.o3de.org/docs/user-guide/editor/)); UE/Unity gizmo icons | Without them you cannot see or select empty-mesh objects |
| 3 | **Notification + background-task centre** (import, bake, export, Android build progress with cancel; history of toasts) | Only status-bar `notify`; no task/progress centre | Godot toast notifications ([EditorSettings](https://docs.godotengine.org/en/stable/classes/class_editorsettings.html)); UE notification area | Long bakes and exports currently have no single place to watch or cancel |
| 4 | **Luau language intelligence**: hover docs, go-to-definition across files, signature help (luau-lsp) | Audit C5 remainder; Script Editor has no LSP | Godot built-in script editor; VS Code + luau-lsp | Biggest friction point for coders who stay in Studio |
| 5 | **VCS conflict view, blame and visual scene diff** | Audit: no Studio conflict view for `gamut merge` (ADR-0578); rg: no blame | Defold Changed Files with Diff/Revert; UE Diff tool | Team projects break at the first merge |
| 6 | **Asset size map / audit** (per-asset cooked size, unused assets, largest textures) and a graph view of dependencies | rg: 0 hits for size map/asset audit. `asset_refs.cpp` lists dependencies but has no graph or size view. | UE Size Map / Reference Viewer; Defold dependency tracking | Needed for mobile size budgets, which `docs/` stresses |
| 7 | **Data tables and curve assets** (spreadsheet-like typed rows; reusable curves) | rg: 0 hits | UE Data Tables / Curve assets; Unity ScriptableObjects | Designers currently hard-code balance values in scripts |
| 8 | **Frame debugger per-draw list** (draw call tree, state, bound textures, step through) + remote trace download | Audit: frame debugger covers colour targets only; remote profiler summaries only | Unity Frame Debugger; RenderDoc is external | Rendering bugs need per-draw inspection without leaving Studio |
| 9 | **Device simulator** (safe areas, notches, DPI, touch emulation, orientation) | Game view sizes exist; rg: no safe-area/notch | Unity Device Simulator | Mobile-first engine without notch preview |
| 10 | **Blender `.blend` import + live-link / auto-reimport on save** | `import_files.cpp:55` rejects `.blend` ("not supported yet. Export it as glTF") | Godot imports `.blend` via a configured Blender path ([EditorSettings](https://docs.godotengine.org/en/stable/classes/class_editorsettings.html)) | Removes the export step from the art loop |
| 11 | **Light theme + theme editor (seed colours) + remote-session profile** | rg: 0 hits for Light theme; Audit U4 open | Godot base/accent/contrast; Blender themes | Accessibility and preference; U4 is already tracked |
| 12 | **Level instances / multi-scene editing** | Audit E10 open; rg: 0 hits for level instances | UE Level Instances; Unity multi-scene | Large worlds and team splits |
| 13 | **Static mesh and texture asset editors** (LODs, collision, sockets, compression preview) | Only import presets + material editor | UE Static Mesh Editor | Fixing a mesh currently means a full reimport |
| 14 | **Editor automation API** (scriptable editor commands, local HTTP/JSON-RPC server for tools/CI/AI agents) | Plugin API partial (ADR-0966); rg: no editor server | Defold editor HTTP server + OpenAPI; O3DE Python automation | Batch fixes, CI checks, external tooling |
| 15 | **Console quality-of-life**: timestamps, collapse duplicates, category colours, mono font, click-to-source on every line | Console uses Inter; no timestamps/collapse found | Unity Console collapse; Godot output filters | Small cost, used constantly |

Also worth tracking (smaller): pin/lock inspector; inspector favourites/modified filter; tooltip delay preference; hi-DPI human review (audit U5); real-time collaboration (V2, long-term).

---

## 4. Theme/style source files and patch plan

### Files that own the look today

- `engine/ui/include/gamut/ui/style.hpp`: `namespace gamut::ui::tokens` holds all colours, spacing, radii, type scale and `kFontBase`, plus the `relative_luminance` and `contrast_ratio` helpers.
- `engine/ui/src/theme.cpp`: `apply_gamut_theme(ImGuiStyle&)` calls `StyleColorsDark`, then sets token overrides, FramePadding (8,5), ItemSpacing (8,6), DockingSeparatorSize 2, `DockingNodeHasCloseButton=false`, `TabSelectedOverline=accent`, `CheckMark=accent` and `HeaderActive=AccentSoft`.
- `editor/src/theme.cpp`: `Editor::apply_theme_colors(ImGuiStyle&, Theme)`, which handles High Contrast only (ADR-1066).
- `editor/src/guide.cpp:488`: `Editor::apply_ui_scale()` restores `base_style_`, re-applies the theme, then applies `ScaleAllSizes`, `FontScaleMain` and `FontScaleDpi`.
- `editor/src/editor.cpp` ~133: `base_style_` is captured after `kit::install_fonts()`.
- `editor/src/widgets.cpp` ~585–625: `add_font`, `install_fonts`, `body_font()`, `bold_font()`.
- `engine/runtime/include/gamut/runtime/builtin_fonts.hpp`: embedded font spans (Inter Medium/Bold + subsets, Noto Arabic/Bengali).
- `editor/src/widgets.hpp` / `widgets.cpp` / `widgets_v2.cpp`: `kit::Icon`, `draw_icon`, `icon_button`, `icon_text_button`, `axis_drag`, `component_card`, `category_style`, `prop`, `segmented`, `toggle`, tiles, `empty_state`, `search_input`.
- `editor/src/workspace.cpp`: `Editor::build_layout` (~509) and `window_menu_groups()`.
- `editor/src/studio_shell.cpp`: `Editor::draw_workspace_bar()` (~74). `editor/src/panels.cpp`: `draw_toolbar()` (~1097), `draw_status_bar()` (~1254), viewport stats summary (~1479).
- Hardcoded colour hot spots: 159 `IM_COL32` literals (graph_panel.cpp 62, sequencer_panel.cpp 32, controller_editor.cpp 17, demo_script 8, spline_edit 7, panels 5, gizmo_tool 5), 22 `ImVec4` literals and 82 `PushStyleColor` calls.

### Patch plan, in merge order (each step is small and reviewable)

1. **Tokens (no visual change yet).** In `style.hpp`:
   - Add `kSurfaceSunken`, `kBorderField`, `kTextHint`, `kTextOnAccent`, `kAccentHover`, `kAccentPressed`, `kSelection`, `kSelectionInactive`, `kFocusRing`, `kCategory{Transform,Rendering,Physics,Audio,Script,UI,Animation}` and `kGraphPin{Exec,Bool,Int,Float,Vector,String,Entity,Asset}`.
   - Add `kFontMono = 13.0f` and a `Density {Comfortable, Compact}` enum with padding tables.
   - Add a unit test (e.g. `tests/ui/test_tokens_contrast.cpp`) that asserts the following with `contrast_ratio`: text/muted/hint ≥4.5 on panel and raised; field border ≥3.0 on panel; text on accent ≥4.5; the same checks for High Contrast and Light. This locks in accessibility.
2. **Token values.** Change the values to the table in §2.2 (accent → brand amber `#F7A33A`, surfaces, hint/disabled split). Update `BRAND.md` so it is true.
3. **`apply_gamut_theme`** (`engine/ui/src/theme.cpp`):
   - `TextDisabled` = `kTextHint`; keep real disabled controls via `BeginDisabled` alpha.
   - `CheckMark` and `SliderGrab` = `kText`; `SliderGrabActive` = `kAccent`.
   - `Header*` and `TabSelected` backgrounds: selection = `kSelection`.
   - `FrameBorderSize = 1` with `Border` = `kBorderField` for frames. If borders on all frames look too busy, apply the border only to `FrameBg` via `PushStyleColor` in `kit` input helpers.
   - `NavCursor` = `kFocusRing`; `DockingSeparatorSize` 1 with hover highlight.
   - Add `apply_density(ImGuiStyle&, Density)`.
4. **`Editor::apply_theme_colors`** (`editor/src/theme.cpp`): add `Theme::Light` (values in §2.2) and an optional "custom seed" (base, accent, contrast) in Godot style. Expose it in Preferences (`preferences` panel, ADR-0510). Call `apply_density` from `apply_ui_scale()` in `guide.cpp`, keyed by Experience (Expert → Compact by default).
5. **Fonts** (`widgets.cpp::install_fonts/add_font`, `builtin_fonts.hpp`):
   - Embed Inter Regular/SemiBold and JetBrains Mono Regular (+ Lucide, step 6).
   - Add `kit::mono_font()`.
   - Drop `OversampleH = 2`.
   - Set the body default to Regular 14 and keep Medium for labels.
   - Add `PushFont(mono_font())` in `console.cpp`, `script_editor_panel.cpp` / code editor, `profiler_panel.cpp`, `frame_debugger.cpp` tables and the cvars console.
   - Re-capture `base_style_` as today (`editor.cpp` ~133).
6. **Icons** (`widgets.hpp/.cpp::draw_icon`):
   - Merge `lucide.ttf` (`MergeMode`, PUA range) into the body font.
   - Add `constexpr std::array<ImWchar, Icon::Count> kIconGlyph`; `draw_icon` uses `AddText` with the glyph at the icon size, falling back to the old vector path.
   - Fix ambiguous mappings in `panels.cpp` ~113–132 (Player/Animator/Script/Audio).
7. **Layout** (`workspace.cpp::build_layout`):
   - Replace fractional splits with `std::clamp(px * scale, min, max) / avail` according to the tier table in §2.4.
   - Getting Started gets a dock only in Guided; at ≤1366 the bottom dock starts collapsed and Assets opens as an overlay drawer.
   - World workspace focuses World/Environment.
   - Add a screenshot assertion in `.github/workflows/studio.yml` (or the existing layout tests) that the viewport rect is ≥45% in Build/World/Art at 1600x900.
8. **Shell** (`studio_shell.cpp::draw_workspace_bar`, `panels.cpp::draw_toolbar`):
   - Merge into one row.
   - Label the quality dropdown.
   - Core panels get `ImGuiTabItemFlags_NoCloseButton` (or `ImGuiWindowFlags_NoClose`); closing moves to the context menu.
   - Tab bars use `ImGuiTabBarFlags_FittingPolicyScroll | TabListPopupButton`.
9. **Inspector widgets** (`widgets_v2.cpp::prop`, `widgets.cpp::component_card`, `axis_drag`):
   - Axis letters inside stripes.
   - "⋯" card menu replaces the X button.
   - Shared `kit::asset_field()` used by Sprite/Texture/Audio/Material fields.
   - Modified marker + revert.
   - Favourites + "Modified only" filter in the inspector header; pin/lock inspector toggle.
10. **Literal colours → tokens**:
    - `graph_panel.cpp` pin colours (~48–55) → `kGraphPin*`.
    - `sequencer_panel.cpp` and `controller_editor.cpp` lane/track colours → `kCategory*`.
    - Remaining `IM_COL32` / `ImVec4` literals → tokens.
    - Add a CI grep guard (fail on new `IM_COL32(` outside `engine/ui` and `widgets*.cpp`). Unity's "avoid hard-coded colours" rule is the precedent.
11. **Panel polish**:
    - Centred `kit::empty_state` in graph/animation/sequencer.
    - Animation panel "animated objects" list.
    - Segment-dropping viewport summary (`panels.cpp` ~1479).
    - Asset tile middle-truncation + S/M/L size.
    - Mixer horizontal scroll and idle meters.
    - UI Editor canvas checkerboard + safe-area guides.
12. **Docs**:
    - Fix `BRAND.md` (accent and Ink claims).
    - Fix `UNREAL_EDITOR_PARITY.md` stale rows (Quad viewport and pilot ship).
    - Add an ADR "Studio visual language v3" recording accent semantics and the contrast test.

Estimated effort: steps 1–5 take 2–4 days; 6–8 take about a week; 9–11 take 1–2 weeks. None of it needs to change the toolkit or break the existing `Editor`-method tests. Steps 2–3 will change the CI screenshots, so re-baseline them.

## Caveats

- Viewport-share percentages were estimated from the 1600x900 PNG/JPG captures, not measured from the dock rects.
- Contrast ratios for the current tokens were computed from the hex values in `style.hpp`. Alpha-blended tokens were approximated over `kSurfacePanel`.
- `USER_GUIDE.md` was not reviewed in this pass because of the time budget.
- "Missing" items are based on `rg` searches of `editor/src` and `editor/include`, plus the audit's own open items. A feature could exist under an unexpected name; confirm before scheduling.
