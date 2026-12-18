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
//   34   quit
//
// Times are absolute seconds from the start and must not go backwards. Blank lines and text after
// '#' are ignored.
#pragma once

#include "victus/core/result.hpp"
#include "victus/gameplay/gameplay.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace victus::editor {

class Editor;

struct DemoAction {
    enum class Kind : std::uint8_t { Lesson, Step, Play, Stop, Select, Save, Key, Tap, Notify, Quit };
    float time{0};
    Kind kind{Kind::Quit};
    std::string arg;  // lesson name, entity name, key name or message
    bool down{false}; // Key: down or up
};

// Parses a timeline; errors name the line.
[[nodiscard]] Result<std::vector<DemoAction>> parse_demo_script(std::string_view text);

// Plays a timeline against the Studio. Call update() once per frame before Editor::frame with the
// time since the start; it runs every action that is due and keeps the game input it holds.
class DemoDirector {
public:
    explicit DemoDirector(std::vector<DemoAction> actions) : actions_(std::move(actions)) {}
    // Runs due actions. Returns false after `quit` (or when the timeline ended and quit_at_end).
    bool update(Editor& ed, float seconds);
    // Call once after the editor frame, so taps last one frame and key edges are seen.
    void end_frame();
    [[nodiscard]] bool finished() const noexcept { return next_ >= actions_.size(); }
    [[nodiscard]] std::size_t next_index() const noexcept { return next_; }
    [[nodiscard]] gameplay::ManualInput& input() noexcept { return input_; }

private:
    std::vector<DemoAction> actions_;
    std::size_t next_{0};
    gameplay::ManualInput input_;
    std::vector<std::string> taps_;
    bool input_installed_{false};
};

} // namespace victus::editor
