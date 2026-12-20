// SPDX-License-Identifier: Apache-2.0
#include "victus/editor/redraw.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace victus::editor {

const char* redraw_mode_name(RedrawMode m) noexcept {
    switch (m) {
    case RedrawMode::WhenNeeded: return "when_needed";
    case RedrawMode::Always: return "always";
    case RedrawMode::Count: break;
    }
    return "when_needed";
}

bool parse_redraw_mode(const char* name, RedrawMode& out) noexcept {
    if (!name) return false;
    for (int i = 0; i < static_cast<int>(RedrawMode::Count); ++i)
        if (std::strcmp(name, redraw_mode_name(static_cast<RedrawMode>(i))) == 0) {
            out = static_cast<RedrawMode>(i);
            return true;
        }
    return false;
}

double redraw_wait_seconds(const RedrawInput& in) noexcept {
    if (in.mode == RedrawMode::Always || in.realtime) return 0.0;
    const auto finite_pos = [](double v, double fallback) { return std::isfinite(v) && v > 0 ? v : fallback; };
    const double idle = 1.0 / finite_pos(in.idle_wake_hz, 2.0);
    const double since_frame = std::isfinite(in.since_frame) ? std::max(0.0, in.since_frame) : 0.0;
    // Minimised: nothing is visible. Keep continuous work (Play, an export) ticking slowly.
    if (in.minimized) return std::max(0.0, (in.continuous ? 1.0 / finite_pos(in.background_fps, 10.0) : idle) - since_frame);
    if (in.continuous) {
        if (in.focused) return 0.0;
        return std::max(0.0, 1.0 / finite_pos(in.background_fps, 10.0) - since_frame);
    }
    const double since_input = std::isfinite(in.since_input) ? std::max(0.0, in.since_input) : 1e9;
    if (since_input < std::max(0.0, std::isfinite(in.settle_seconds) ? in.settle_seconds : 1.0)) {
        if (in.focused) return 0.0;
        return std::max(0.0, 1.0 / finite_pos(in.background_fps, 10.0) - since_frame);
    }
    return std::max(0.0, idle - since_frame);
}

} // namespace victus::editor
