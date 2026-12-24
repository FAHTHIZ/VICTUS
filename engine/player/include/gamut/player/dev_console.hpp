// SPDX-License-Identifier: Apache-2.0
// In-game developer console (ADR-1001): the drop-down console of a running game, opened with the
// backquote key (` / ~) in the style of Quake and Unreal. It runs console variable and command
// lines (cvar::Registry::execute), keeps a history (Up/Down, saved between runs), completes names
// with Tab and shows the engine log. While it is open the game receives no keyboard, mouse or
// gamepad input.
//
// The console itself is headless: it is fed one frame of keys and typed text at a time and keeps
// the text to show, so tests drive it without a window. The player draws it over the frame.
#pragma once
#include "gamut/core/cvar.hpp"
#include "gamut/core/fs.hpp"
#include "gamut/core/log.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

struct ImDrawList;

namespace gamut::platform {
class InputState;
}

namespace gamut::player {

// One frame of console input. `text` is the UTF-8 typed this frame (IME and keyboard layouts
// already applied); the other fields are key presses (true on the frame the key went down, and
// again on every auto-repeat while held).
struct ConsoleInput {
    bool toggle{false}; // backquote / tilde
    bool enter{false}, escape{false}, tab{false};
    bool backspace{false}, del{false};
    bool left{false}, right{false}, home{false}, end{false};
    bool up{false}, down{false}, page_up{false}, page_down{false};
    bool ctrl{false}; // held: Ctrl+L clears, Ctrl+U clears the line, Ctrl+Left/Right jump words
    bool key_l{false}, key_u{false};
    std::string text;
};

// Collects log records from any thread; the console takes them on the main thread.
class ConsoleLogSink final : public log::Sink {
public:
    void write(const log::Record& record) override;
    [[nodiscard]] std::vector<log::Record> take();

private:
    std::mutex mutex_;
    std::vector<log::Record> pending_;
};

class DevConsole {
public:
    struct Line {
        std::string text;
        log::Level level{log::Level::Info};
        bool echo{false}; // a line the user typed ("> ...")
    };

    explicit DevConsole(cvar::Registry& registry, std::size_t scrollback = 1000, std::size_t history = 100);

    [[nodiscard]] bool is_open() const noexcept { return open_; }
    void set_open(bool open) noexcept;
    void toggle() noexcept { set_open(!open_); }

    // Applies one frame of input. Returns true when the console used the frame (it was open or
    // was opened or closed by it), so the game must not see that frame's input.
    bool handle(const ConsoleInput& in);

    // Builds ConsoleInput from a platform snapshot, with key auto-repeat for held editing keys
    // (first repeat after 0.4 s, then every 0.035 s). Call once per frame with the frame time.
    [[nodiscard]] ConsoleInput read_input(const platform::InputState& state, float dt);

    // Runs a line as if typed and Enter pressed (history and echo included).
    void submit(std::string_view line);
    void print(std::string text, log::Level level = log::Level::Info);
    void add_log(const log::Record& record);
    // Drains a sink's records into the scrollback (main thread).
    void pump(ConsoleLogSink& sink);
    void clear() noexcept;

    // Edit line and caret (byte offset, always on a UTF-8 boundary).
    [[nodiscard]] const std::string& line() const noexcept { return line_; }
    [[nodiscard]] std::size_t caret() const noexcept { return caret_; }
    [[nodiscard]] const std::deque<Line>& lines() const noexcept { return lines_; }
    [[nodiscard]] const std::vector<std::string>& history() const noexcept { return history_; }
    // Lines scrolled up from the bottom (0 = newest visible).
    [[nodiscard]] std::size_t scroll() const noexcept { return scroll_; }
    // Names that matched the last ambiguous Tab, shown under the line until the next edit.
    [[nodiscard]] const std::vector<std::string>& suggestions() const noexcept { return suggestions_; }
    // Lines the view shows per page (PageUp/PageDown step); set by the renderer from its height.
    void set_page_lines(std::size_t n) noexcept { page_lines_ = n == 0 ? 1 : n; }

    // History file: one line per entry, newest last. Missing files are fine; a load keeps at
    // most the history size and skips empty lines.
    Status load_history(const fs::Path& path);
    Status save_history(const fs::Path& path) const;

    // Log records below this level are not shown (default Info).
    void set_min_level(log::Level level) noexcept { min_level_ = level; }

private:
    void complete();
    void insert(std::string_view text);
    void erase_before();
    void erase_after();
    void history_step(int dir);
    void push_line(Line line);

    cvar::Registry& registry_;
    std::size_t scrollback_, history_cap_;
    bool open_{false};
    std::string line_;
    std::size_t caret_{0};
    std::deque<Line> lines_;
    std::vector<std::string> history_;
    // Position while browsing history: history_.size() = the line being typed.
    std::size_t history_pos_{0};
    std::string draft_; // the line being typed before browsing history
    std::size_t scroll_{0};
    std::size_t page_lines_{10};
    std::vector<std::string> suggestions_;
    log::Level min_level_{log::Level::Info};
    // Auto-repeat state per editing key (index into a fixed key list in read_input).
    struct Repeat {
        float held{0};
        float next{0};
    };
    std::vector<Repeat> repeat_;
};

// Draws the console as a translucent panel over the top `height_fraction` of a width x height
// frame into `dl` (the current Dear ImGui context's font), sets its page size from the panel
// height and blinks the caret from `time` (seconds). `scale` multiplies text size and padding.
void draw_dev_console(ImDrawList* dl, DevConsole& console, float width, float height, float scale, double time,
                      float height_fraction = 0.45f);

// Whether the console is available: "off" never, "development" in `gamut run` and Studio
// projects but not exported games, "always" also in exports. Unknown words read as "development".
[[nodiscard]] bool console_enabled(std::string_view setting, bool packaged) noexcept;

} // namespace gamut::player
