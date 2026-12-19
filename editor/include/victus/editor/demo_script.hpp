// SPDX-License-Identifier: Apache-2.0
// Demo timelines (ADR-0396): a plain-text list of timed Studio actions, so a lesson or a feature
// tour runs by itself for recorded videos, docs and smoke tests.
//
//   # seconds  action   arguments
//   0.0  lesson 2d
//   3.5  step                 # the current lesson step's "do it for me"
//   20   play
//   21   key D down           # game input while playing (key names as in the input map)
//   22.5 key D up
//   23   tap Space            # down for one frame
//   30   stop
//   31   select Player
//   32   save
//   33   pointer off          # hide the on-screen pointer (on by default)
//   35   export open          # the toolbar's Export Game button; then export run, export close
//   34   quit
//
// Authoring verbs (ADR-0490) build a scene from nothing on camera, the way a person would, so
// tutorials need no template and no lesson:
//
//   create sprite Player       # Hierarchy > Add: empty, cube, sphere, plane, cylinder, camera,
//                              # sun, point, spot, sprite, light2d, fog (selects it; optional name)
//   rename Ground              # the selected entity
//   move 0 -3.5 0              # Transform of the selected entity (x y z)
//   scale 18 1 1
//   rotate 0 45 0              # degrees
//   add Collider2D             # Inspector > Add Component (serialized component name)
//   set Sprite {"size": [18, 1], "tint": [0.3, 0.6, 0.3, 1]}
//                              # merges JSON into a component; "@path" strings become asset UUIDs
//   role Player                # Inspector > Make it a... (the button's label)
//   import art/player.png      # Assets > Import, relative to the demo's asset folder
//   spawn models/crate.glb     # instantiates an imported model or prefab, selects it
//   delete                     # removes the selected entity
//   duplicate                  # Ctrl+D on the selected entity (the copy is selected)
//   parent Main Camera         # makes the selected entity a child of the named one ('parent none')
//   camera 0 0 0 12            # glide the editor camera: target x y z and distance (2D: height)
//   camera 0 1 0 14 35 -25     # ... with yaw and pitch in degrees (3D)
//   panel assets               # show a panel (hierarchy, inspector, assets, console, problems,
//                              # environment, place, systems, graph, tiles, ui)
//   chapter Part 1 | The ground    # a title card for 3 s; '|' starts the subtitle
//   caption Hold D to run      # a caption strip at the bottom until 'caption off'
//   code scripts/coin.luau     # shows a project file in a code card until 'code off'
//   scene 2d My Level          # a new empty scene (2d: orthographic camera; 3d: camera + sun),
//                              # saved as scenes/<name>.vscene
//
// Times are absolute seconds from the start and must not go backwards. Blank lines and text after
// '#' are ignored.
//
// The director draws a pointer that glides to the control each action presses (the lesson's
// step button, Play, Stop, Save, Export and the Export dialog's buttons, and the viewport
// before the first key) and shows a click
// ripple there, so viewers of a recording see what was clicked (ADR-0400).
#pragma once

#include "victus/core/result.hpp"
#include "victus/gameplay/gameplay.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace victus::editor {

class Editor;

struct DemoAction {
    enum class Kind : std::uint8_t {
        Lesson, Step, Play, Stop, Select, Save, Key, Tap, Notify, Pointer, Export, Quit,
        // ADR-0490 authoring verbs
        Create, Rename, Move, Scale, Rotate, Add, Set, Role, Import, Spawn, Delete, Camera, Panel, Chapter, Caption, Code, Scene,
        Parent, Duplicate
    };
    float time{0};
    Kind kind{Kind::Quit};
    std::string arg;  // lesson name, entity name, key name or message
    bool down{false}; // Key: down or up; Pointer: on or off
    std::string arg2;      // Set: the JSON; Create/Scene: the name
    std::vector<float> nums; // Move/Scale/Rotate/Camera
};

// Parses a timeline; errors name the line.
[[nodiscard]] Result<std::vector<DemoAction>> parse_demo_script(std::string_view text);

// Plays a timeline against the Studio. Call update() once per frame before Editor::frame with the
// time since the start; it runs every action that is due and keeps the game input it holds.
class DemoDirector {
public:
    explicit DemoDirector(std::vector<DemoAction> actions);
    // Runs due actions. Returns false after `quit` (or when the timeline ended and quit_at_end).
    bool update(Editor& ed, float seconds);
    // Call once after the editor frame, so taps last one frame and key edges are seen.
    void end_frame();
    // Draws the pointer into the current ImGui frame; call after Editor::frame with the same time.
    void draw_pointer(float seconds);
    // The anchor (kit::mark_anchor name) action `i` moves the pointer to, or empty for none.
    [[nodiscard]] const std::string& target(std::size_t i) const { return targets_[i]; }
    [[nodiscard]] bool finished() const noexcept { return next_ >= actions_.size(); }
    [[nodiscard]] std::size_t next_index() const noexcept { return next_; }
    [[nodiscard]] gameplay::ManualInput& input() noexcept { return input_; }
    // Folder `import` paths are relative to (normally the demo file's folder).
    void set_asset_dir(std::string dir) { asset_dir_ = std::move(dir); }
    // The label shown beside the pointer when action `i` runs ("Add > Sprite"), or empty.
    [[nodiscard]] const std::string& label(std::size_t i) const { return labels_[i]; }

private:
    std::vector<DemoAction> actions_;
    std::size_t next_{0};
    gameplay::ManualInput input_;
    std::vector<std::string> taps_;
    bool input_installed_{false};
    std::vector<std::string> targets_;
    std::vector<std::string> labels_;
    std::string asset_dir_;
    // Overlays (ADR-0490).
    std::string chapter_, chapter_sub_, caption_, code_title_, code_text_;
    float chapter_time_{-100}, label_time_{-100};
    std::string label_;
    // Editor camera glide.
    bool cam_glide_{false};
    float cam_start_{0};
    float cam_from_[6]{}, cam_to_[6]{};
    Editor* editor_{nullptr};
    void apply(Editor& ed, const DemoAction& a, float seconds);
    void draw_overlays(float seconds);
    float pos_[2]{-1, -1}, from_[2]{0, 0};
    std::size_t glide_{static_cast<std::size_t>(-1)};
    float click_time_{-1};
    bool pointer_{true};
};

} // namespace victus::editor
