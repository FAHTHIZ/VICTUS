// SPDX-License-Identifier: Apache-2.0
// In-game developer console (ADR-1001): line editing, history, completion, log capture, input
// read from a platform snapshot with key repeat, history files and drawing into an ImGui list.
#include "doctest.h"
#include "gamut/core/fs.hpp"
#include "gamut/core/hash.hpp"
#include "gamut/platform/platform.hpp"
#include "gamut/player/dev_console.hpp"
#include "gamut/project/project.hpp"

#include <imgui.h>

#include <cstdio>
#include <filesystem>

using namespace gamut;
using player::ConsoleInput;
using player::DevConsole;

namespace {
ConsoleInput typed(std::string text) {
    ConsoleInput in;
    in.text = std::move(text);
    return in;
}
ConsoleInput key(bool ConsoleInput::*field) {
    ConsoleInput in;
    in.*field = true;
    return in;
}
} // namespace

TEST_CASE("dev console: toggles, and ignores input while closed") {
    cvar::Registry reg;
    DevConsole c(reg);
    CHECK_FALSE(c.is_open());
    CHECK_FALSE(c.handle(typed("abc"))); // closed: the game keeps the input
    CHECK(c.line().empty());
    CHECK(c.handle(key(&ConsoleInput::toggle)));
    CHECK(c.is_open());
    // The toggle character typed with the key never reaches the line.
    CHECK(c.handle(typed("`a~")));
    CHECK(c.line() == "a");
    // Escape clears a line first, then closes.
    CHECK(c.handle(key(&ConsoleInput::escape)));
    CHECK(c.line().empty());
    CHECK(c.is_open());
    CHECK(c.handle(key(&ConsoleInput::escape)));
    CHECK_FALSE(c.is_open());
}

TEST_CASE("dev console: runs lines against the registry and shows replies and errors") {
    cvar::Registry reg;
    REQUIRE(reg.add_float("game.time_scale", 1.0, "speed", 0.0, 10.0));
    DevConsole c(reg);
    c.set_open(true);
    c.handle(typed("game.time_scale 0.5"));
    c.handle(key(&ConsoleInput::enter));
    CHECK(reg.find("game.time_scale")->get_float() == doctest::Approx(0.5f));
    CHECK(c.line().empty());
    REQUIRE(c.lines().size() >= 1);
    CHECK(c.lines().front().echo);
    CHECK(c.lines().front().text == "> game.time_scale 0.5");
    c.submit("no.such.thing 3");
    CHECK(c.lines().back().level == log::Level::Error);
    // help replies on several lines; each becomes its own console line.
    const std::size_t before = c.lines().size();
    c.submit("help");
    CHECK(c.lines().size() > before + 2);
    c.submit("clear");
    CHECK(c.lines().empty());
    // Blank lines run nothing and are not remembered.
    c.submit("   ");
    CHECK(c.history().size() == 4); // the three lines above and clear
}

TEST_CASE("dev console: caret editing is UTF-8 aware") {
    cvar::Registry reg;
    DevConsole c(reg);
    c.set_open(true);
    c.handle(typed("aé"));       // 'é' is two bytes
    CHECK(c.caret() == 3);
    c.handle(key(&ConsoleInput::left));
    CHECK(c.caret() == 1);       // jumped the whole character
    c.handle(typed("b"));
    CHECK(c.line() == "abé");
    c.handle(key(&ConsoleInput::del));
    CHECK(c.line() == "ab");
    c.handle(key(&ConsoleInput::home));
    c.handle(key(&ConsoleInput::del));
    CHECK(c.line() == "b");
    c.handle(key(&ConsoleInput::end));
    c.handle(key(&ConsoleInput::backspace));
    CHECK(c.line().empty());
    // Ctrl+Left/Right jump words; Ctrl+U deletes to the start.
    c.handle(typed("set r.quality low"));
    ConsoleInput w = key(&ConsoleInput::left);
    w.ctrl = true;
    c.handle(w);
    CHECK(c.caret() == 14);
    c.handle(w);
    CHECK(c.caret() == 4);
    ConsoleInput u;
    u.ctrl = true;
    u.key_u = true;
    c.handle(u);
    CHECK(c.line() == "r.quality low");
    CHECK(c.caret() == 0);
}

TEST_CASE("dev console: history browses older lines and keeps the draft") {
    cvar::Registry reg;
    REQUIRE(reg.add_int("a", 0, "", 0, 9));
    DevConsole c(reg, 100, 3);
    c.set_open(true);
    for (const char* l : {"a 1", "a 2", "a 2", "a 3", "a 4"}) c.submit(l);
    // Repeats are kept once and only the newest three are remembered.
    REQUIRE(c.history().size() == 3);
    CHECK(c.history().front() == "a 2");
    c.handle(typed("draft"));
    c.handle(key(&ConsoleInput::up));
    CHECK(c.line() == "a 4");
    c.handle(key(&ConsoleInput::up));
    c.handle(key(&ConsoleInput::up));
    c.handle(key(&ConsoleInput::up)); // stops at the oldest
    CHECK(c.line() == "a 2");
    c.handle(key(&ConsoleInput::down));
    c.handle(key(&ConsoleInput::down));
    c.handle(key(&ConsoleInput::down));
    CHECK(c.line() == "draft");
}

TEST_CASE("dev console: Tab completes names and lists ambiguous matches") {
    cvar::Registry reg;
    REQUIRE(reg.add_string("r.quality", "high", "", {"low", "high"}));
    REQUIRE(reg.add_float("r.render_scale", 1.0, "", 0.25, 2.0));
    REQUIRE(reg.add_float("game.time_scale", 1.0, "", 0.0, 10.0));
    DevConsole c(reg);
    c.set_open(true);
    c.handle(typed("ga"));
    c.handle(key(&ConsoleInput::tab));
    CHECK(c.line() == "game.time_scale ");
    CHECK(c.suggestions().empty());
    c.handle(key(&ConsoleInput::escape));
    c.handle(typed("r."));
    c.handle(key(&ConsoleInput::tab));
    CHECK(c.line() == "r.");
    CHECK(c.suggestions().size() == 2);
    c.handle(typed("q"));
    CHECK(c.suggestions().empty()); // any edit hides the list
    c.handle(key(&ConsoleInput::tab));
    CHECK(c.line() == "r.quality ");
    // Arguments are not names...
    c.handle(typed("ga"));
    c.handle(key(&ConsoleInput::tab));
    CHECK(c.line() == "r.quality ga");
    // ...except after help, reset and toggle, and after ';' a new command starts.
    c.handle(key(&ConsoleInput::escape));
    c.handle(typed("reset r.re"));
    c.handle(key(&ConsoleInput::tab));
    CHECK(c.line() == "reset r.render_scale ");
    c.handle(typed("; ga"));
    c.handle(key(&ConsoleInput::tab));
    CHECK(c.line() == "reset r.render_scale ; game.time_scale ");
}

TEST_CASE("dev console: shows log records from any thread above its level, bounded") {
    cvar::Registry reg;
    DevConsole c(reg, 5);
    player::ConsoleLogSink sink;
    log::Record r;
    r.category = "player";
    r.message = "hello\nworld";
    sink.write(r);
    r.level = log::Level::Debug;
    r.message = "hidden";
    sink.write(r);
    c.pump(sink);
    REQUIRE(c.lines().size() == 2);
    CHECK(c.lines()[0].text == "[player] hello");
    CHECK(c.lines()[1].text == "world");
    CHECK(sink.take().empty());
    for (int i = 0; i < 10; ++i) c.print(std::to_string(i));
    CHECK(c.lines().size() == 5);
    CHECK(c.lines().back().text == "9");
}

TEST_CASE("dev console: PageUp scrolls and new lines keep the scrolled view") {
    cvar::Registry reg;
    DevConsole c(reg);
    c.set_open(true);
    c.set_page_lines(3);
    for (int i = 0; i < 20; ++i) c.print(std::to_string(i));
    c.handle(key(&ConsoleInput::page_up));
    CHECK(c.scroll() == 3);
    c.print("new");
    CHECK(c.scroll() == 4);
    c.handle(key(&ConsoleInput::page_down));
    c.handle(key(&ConsoleInput::page_down));
    CHECK(c.scroll() == 0);
    // Running a line jumps back to the newest output.
    c.handle(key(&ConsoleInput::page_up));
    c.submit("help");
    CHECK(c.scroll() == 0);
}

TEST_CASE("dev console: reads platform keys with auto-repeat") {
    cvar::Registry reg;
    DevConsole c(reg);
    platform::InputState s;
    s.begin_frame();
    s.set_key(platform::Key::Grave, true);
    s.add_text("`");
    ConsoleInput in = c.read_input(s, 1.0f / 60.0f);
    CHECK(in.toggle);
    CHECK(c.handle(in));
    CHECK(c.is_open());
    s.begin_frame();
    s.set_key(platform::Key::Grave, false);
    s.add_text("abc");
    c.handle(c.read_input(s, 1.0f / 60.0f));
    CHECK(c.line() == "abc");
    // Backspace held: one delete on the press, none for 0.4 s, then repeats.
    s.begin_frame();
    s.set_key(platform::Key::Backspace, true);
    c.handle(c.read_input(s, 0.1f));
    CHECK(c.line() == "ab");
    s.begin_frame();
    c.handle(c.read_input(s, 0.2f));
    CHECK(c.line() == "ab");
    s.begin_frame();
    c.handle(c.read_input(s, 0.25f));
    CHECK(c.line() == "a");
    s.begin_frame();
    c.handle(c.read_input(s, 0.05f));
    CHECK(c.line().empty());
}

TEST_CASE("dev console: history file round trip") {
    const fs::Path dir = std::filesystem::temp_directory_path() / ("gamut_console_" + Uuid::generate().to_string().substr(0, 8));
    const fs::Path file = dir / "saves" / "console_history.txt";
    {
        cvar::Registry reg;
        DevConsole c(reg);
        CHECK(c.load_history(file).ok()); // missing is fine
        c.submit("help");
        c.submit("find r.");
        REQUIRE(c.save_history(file).ok());
    }
    {
        cvar::Registry reg;
        DevConsole c(reg);
        REQUIRE(c.load_history(file).ok());
        REQUIRE(c.history().size() == 2);
        CHECK(c.history().back() == "find r.");
        c.set_open(true);
        c.handle(key(&ConsoleInput::up));
        CHECK(c.line() == "find r.");
    }
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

TEST_CASE("dev console: draws a panel, the scrollback and the input line") {
    cvar::Registry reg;
    DevConsole c(reg);
    c.set_open(true);
    ImGuiContext* ctx = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = {640, 360};
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // glyphs are baked on demand (ImGui 1.92+)
    auto vertices = [&] {
        ImGui::NewFrame();
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        player::draw_dev_console(dl, c, 640, 360, 1.0f, 0.0);
        const int n = dl->VtxBuffer.Size;
        ImGui::EndFrame();
        return n;
    };
    const int empty = vertices();
    CHECK(empty > 0); // the panel and the prompt
    for (int i = 0; i < 40; ++i) c.print("line " + std::to_string(i));
    c.handle(typed("game.time"));
    const int full = vertices();
    CHECK(full > empty + 100); // scrollback and input glyphs
    c.set_open(false);
    CHECK(vertices() == 0);
    ImGui::DestroyContext(ctx);
}

TEST_CASE("dev console: enabled by the project setting, exports only with always") {
    CHECK(player::console_enabled("development", false));
    CHECK_FALSE(player::console_enabled("development", true));
    CHECK(player::console_enabled("always", true));
    CHECK_FALSE(player::console_enabled("off", false));

    const fs::Path dir = std::filesystem::temp_directory_path() / ("gamut_console_proj_" + Uuid::generate().to_string().substr(0, 8));
    auto proj = project::Project::create(dir, "Console", "empty");
    REQUIRE(proj);
    CHECK(proj->settings().developer_console == "development");
    proj->settings().developer_console = "always";
    REQUIRE(proj->save().ok());
    auto again = project::Project::open(dir);
    REQUIRE(again);
    CHECK(again->settings().developer_console == "always");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

TEST_CASE("dev console: screenshot names stay inside the screenshot folder") {
    const fs::Path dir = std::filesystem::temp_directory_path() / "gamut_screenshot_names";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    auto first = player::screenshot_path(dir, "");
    REQUIRE(first);
    CHECK(first->filename() == "screenshot_0001.png");
    { std::FILE* f = std::fopen(first->string().c_str(), "wb"); REQUIRE(f); std::fclose(f); }
    auto second = player::screenshot_path(dir, "");
    REQUIRE(second);
    CHECK(second->filename() == "screenshot_0002.png");
    auto named = player::screenshot_path(dir, "boss fight");
    REQUIRE(named);
    CHECK(*named == dir / "boss fight.png");
    auto jpg = player::screenshot_path(dir, "title.v2.png");
    REQUIRE(jpg);
    CHECK(jpg->filename() == "title.v2.png");
    for (const char* bad : {"../escape", "a/b", "a\\b", "..", "C:x", "tab\there"})
        CHECK_FALSE(player::screenshot_path(dir, bad));
    CHECK_FALSE(player::screenshot_path(dir, std::string(200, 'a')));
    std::filesystem::remove_all(dir);
}

TEST_CASE("dev console: the FPS overlay text and drawing") {
    CHECK(player::fps_overlay_text(59.6f, 16.74f) == "60 fps  16.7 ms");
    CHECK(player::fps_overlay_text(-1.0f, -2.0f) == "0 fps  0.0 ms");
    ImGuiContext* ctx = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = {640, 360};
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    ImGui::NewFrame();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    player::draw_fps_overlay(dl, 60.0f, 16.7f, 640, 1.0f);
    CHECK(dl->VtxBuffer.Size > 40); // the backing and the glyphs
    bool right = true;
    for (const auto& v : dl->VtxBuffer) right = right && v.pos.x > 400 && v.pos.x <= 640;
    CHECK(right); // in the top-right corner
    ImGui::EndFrame();
    ImGui::DestroyContext(ctx);
}
