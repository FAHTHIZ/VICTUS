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
    enum class Kind : std::uint8_t { Lesson, Step, Play, Stop, Select, Save, Key, Tap, Notify, Pointer, Export, Quit };
    float time{0};
    Kind kind{Kind::Quit};
    std::string arg;  // lesson name, entity name, key name or message
    bool down{false}; // Key: down or up; Pointer: on or off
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

private:
    std::vector<DemoAction> actions_;
    std::size_t next_{0};
    gameplay::ManualInput input_;
    std::vector<std::string> taps_;
    bool input_installed_{false};
    std::vector<std::string> targets_;
    float pos_[2]{-1, -1}, from_[2]{0, 0};
    std::size_t glide_{static_cast<std::size_t>(-1)};
    float click_time_{-1};
    bool pointer_{true};
};

} // namespace victus::editor
