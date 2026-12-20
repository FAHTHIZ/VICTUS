// SPDX-License-Identifier: Apache-2.0
// Studio redraw policy (ADR-0503): how long the Studio main loop may sleep waiting for input
// before drawing its next frame. Pure and GPU-free so it is unit tested on its own.
#pragma once

#include <cstdint>

namespace victus::editor {

// Studio preference "redraw" (studio_preferences.json, View > Redraw).
// - WhenNeeded (default): draw while something moves or the user is interacting; otherwise
//   sleep until input arrives, waking at `idle_wake_hz` so clocks, autosave and file watching
//   still run. The window in the background runs at most `background_fps`. Like Godot's
//   low-processor editor mode and Unity's Editor "Interaction Mode" preference.
// - Always: draw every frame at the display rate (the behaviour before ADR-0503).
enum class RedrawMode : std::uint8_t { WhenNeeded, Always, Count };
[[nodiscard]] const char* redraw_mode_name(RedrawMode m) noexcept; // "when_needed", "always"
[[nodiscard]] bool parse_redraw_mode(const char* name, RedrawMode& out) noexcept;

struct RedrawInput {
    RedrawMode mode{RedrawMode::WhenNeeded};
    bool focused{true};
    bool minimized{false};
    // The editor has work that changes the picture every frame: Play, previews, a background
    // task, a drag, a held key or mouse button (Editor::wants_continuous_frames).
    bool continuous{false};
    // Play mode: the game keeps its full frame rate in the background (a second Studio or a
    // player connected over the network must not see a 10 fps host), even minimised.
    bool realtime{false};
    double since_input{0};      // seconds since the last input or window event
    double since_frame{0};      // seconds since the last frame started
    // Frames keep coming for this long after input, so hover tooltips, menus and other
    // short UI animations finish (Dear ImGui's tooltip delay is 0.4 s).
    double settle_seconds{1.0};
    double idle_wake_hz{2.0};    // idle: wake at least this often
    double background_fps{10.0}; // unfocused cap while continuous
};

// Seconds to wait for an event before starting the next frame; 0 = draw now. Any event ends
// the wait early.
[[nodiscard]] double redraw_wait_seconds(const RedrawInput& in) noexcept;

} // namespace victus::editor
