// SPDX-License-Identifier: Apache-2.0
// Demo timelines (ADR-0396).
#include "victus/editor/demo_script.hpp"

#include "victus/editor/editor.hpp"
#include "victus/editor/undo.hpp"
#include "widgets.hpp"

#include "victus/assets/database.hpp"
#include "victus/core/fs.hpp"
#include "victus/core/json.hpp"
#include "victus/project/project.hpp"
#include "victus/runtime/scene_view.hpp"
#include "victus/scene/scene.hpp"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <optional>
#include <cmath>

#include <charconv>
#include <filesystem>
#include <format>

namespace victus::editor {

namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

std::string_view next_word(std::string_view& s) {
    s = trim(s);
    const auto end = s.find_first_of(" \t");
    const std::string_view w = s.substr(0, end);
    s = end == std::string_view::npos ? std::string_view{} : trim(s.substr(end));
    return w;
}

bool parse_floats(std::string_view s, std::vector<float>& out) {
    while (!(s = trim(s)).empty()) {
        const std::string_view w = next_word(s);
        float v = 0;
        const auto [p, ec] = std::from_chars(w.data(), w.data() + w.size(), v);
        if (ec != std::errc{} || p != w.data() + w.size() || !std::isfinite(v)) return false;
        out.push_back(v);
    }
    return true;
}

struct PrimitiveName {
    std::string_view word, label;
    Primitive kind;
};
constexpr PrimitiveName kPrimitives[] = {
    {"empty", "Empty", Primitive::Empty},          {"cube", "Cube", Primitive::Cube},
    {"sphere", "Sphere", Primitive::Sphere},       {"plane", "Plane", Primitive::Plane},
    {"cylinder", "Cylinder", Primitive::Cylinder}, {"camera", "Camera", Primitive::Camera},
    {"sun", "Sun (Directional Light)", Primitive::DirectionalLight},
    {"point", "Point Light", Primitive::PointLight}, {"spot", "Spot Light", Primitive::SpotLight},
    {"sprite", "Sprite", Primitive::Sprite},       {"light2d", "2D Light", Primitive::Light2D},
    {"fog", "Fog Volume", Primitive::FogVolume},
};

const PrimitiveName* find_primitive(std::string_view w) {
    for (const auto& p : kPrimitives)
        if (p.word == w) return &p;
    return nullptr;
}

struct PanelName {
    std::string_view word;
    Panel panel;
};
constexpr PanelName kPanels[] = {
    {"hierarchy", Panel::Hierarchy}, {"inspector", Panel::Inspector},   {"assets", Panel::Assets},
    {"console", Panel::Console},     {"problems", Panel::Problems},     {"environment", Panel::Environment},
    {"place", Panel::Place},         {"systems", Panel::Systems},       {"graph", Panel::GraphEditor},
    {"tiles", Panel::TilePalette},   {"ui", Panel::UiEditor},           {"animation", Panel::Animation},
    {"guide", Panel::GettingStarted},
};

std::optional<Role> find_role(std::string_view label) {
    for (int i = 0; i <= static_cast<int>(Role::Scare); ++i)
        if (role_label(static_cast<Role>(i)) == label) return static_cast<Role>(i);
    return std::nullopt;
}

std::string slug(std::string_view name) {
    std::string out;
    for (const char c : name) {
        if (std::isalnum(static_cast<unsigned char>(c))) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        else if (!out.empty() && out.back() != '_') out += '_';
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out.empty() ? std::string("scene") : out;
}

} // namespace

Result<std::vector<DemoAction>> parse_demo_script(std::string_view text) {
    std::vector<DemoAction> out;
    std::size_t line_no = 0;
    float last = 0;
    while (!text.empty()) {
        ++line_no;
        const auto nl = text.find('\n');
        std::string_view line = text.substr(0, nl);
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        if (const auto hash = line.find('#'); hash != std::string_view::npos) line = line.substr(0, hash);
        line = trim(line);
        if (line.empty()) continue;
        const auto bad = [&](std::string_view why) {
            return make_error(ErrorCode::ParseError, std::format("demo line {}: {}", line_no, why));
        };
        const std::string_view ts = next_word(line);
        DemoAction a;
        const auto [p, ec] = std::from_chars(ts.data(), ts.data() + ts.size(), a.time);
        if (ec != std::errc{} || p != ts.data() + ts.size() || !(a.time >= 0)) return bad(std::format("'{}' is not a time in seconds", ts));
        if (a.time < last) return bad("times must not go backwards");
        last = a.time;
        const std::string_view verb = next_word(line);
        using K = DemoAction::Kind;
        if (verb == "lesson") {
            a.kind = K::Lesson;
            a.arg = std::string(next_word(line));
            if (a.arg != "2d" && a.arg != "3d") return bad("lesson takes 2d or 3d");
        } else if (verb == "step") {
            a.kind = K::Step;
        } else if (verb == "play") {
            a.kind = K::Play;
        } else if (verb == "stop") {
            a.kind = K::Stop;
        } else if (verb == "save") {
            a.kind = K::Save;
        } else if (verb == "quit") {
            a.kind = K::Quit;
        } else if (verb == "select" || verb == "notify") {
            a.kind = verb == "select" ? K::Select : K::Notify;
            a.arg = std::string(line);
            if (a.arg.empty()) return bad(std::format("{} needs text after it", verb));
            line = {};
        } else if (verb == "key") {
            a.kind = K::Key;
            a.arg = std::string(next_word(line));
            const std::string_view dir = next_word(line);
            if (a.arg.empty() || (dir != "down" && dir != "up")) return bad("key takes a key name and down or up");
            a.down = dir == "down";
        } else if (verb == "pointer") {
            a.kind = K::Pointer;
            const std::string_view v = next_word(line);
            if (v != "on" && v != "off") return bad("pointer takes on or off");
            a.down = v == "on";
        } else if (verb == "export") {
            a.kind = K::Export;
            a.arg = std::string(next_word(line));
            if (a.arg != "open" && a.arg != "run" && a.arg != "close") return bad("export takes open, run or close");
        } else if (verb == "tap") {
            a.kind = K::Tap;
            a.arg = std::string(next_word(line));
            if (a.arg.empty()) return bad("tap takes a key name");
        } else if (verb == "create") {
            a.kind = K::Create;
            a.arg = std::string(next_word(line));
            if (!find_primitive(a.arg)) return bad(std::format("create: unknown kind '{}'", a.arg));
            a.arg2 = std::string(line);
            line = {};
        } else if (verb == "rename" || verb == "add" || verb == "role" || verb == "import" || verb == "spawn" ||
                   verb == "chapter" || verb == "caption" || verb == "code") {
            a.kind = verb == "rename"  ? K::Rename
                     : verb == "add"   ? K::Add
                     : verb == "role"  ? K::Role
                     : verb == "import" ? K::Import
                     : verb == "spawn" ? K::Spawn
                     : verb == "chapter" ? K::Chapter
                     : verb == "caption" ? K::Caption
                                         : K::Code;
            a.arg = std::string(line);
            line = {};
            if (a.arg.empty()) return bad(std::format("{} needs text after it", verb));
            if (a.kind == K::Role && !find_role(a.arg)) return bad(std::format("role: no Make it a... button '{}'", a.arg));
        } else if (verb == "move" || verb == "scale" || verb == "rotate" || verb == "camera") {
            a.kind = verb == "move" ? K::Move : verb == "scale" ? K::Scale : verb == "rotate" ? K::Rotate : K::Camera;
            if (!parse_floats(line, a.nums)) return bad(std::format("{} takes numbers", verb));
            line = {};
            if (a.kind != K::Camera && a.nums.size() != 3) return bad(std::format("{} takes x y z", verb));
            if (a.kind == K::Camera && a.nums.size() != 4 && a.nums.size() != 6)
                return bad("camera takes x y z distance [yaw pitch]");
        } else if (verb == "set") {
            a.kind = K::Set;
            a.arg = std::string(next_word(line));
            a.arg2 = std::string(line);
            line = {};
            if (a.arg.empty() || a.arg2.empty()) return bad("set takes a component name and JSON");
            auto v = json::parse(a.arg2);
            if (!v || !v->is_object()) return bad("set: the JSON must be an object");
        } else if (verb == "delete" || verb == "duplicate") {
            a.kind = verb == "delete" ? K::Delete : K::Duplicate;
        } else if (verb == "parent") {
            a.kind = K::Parent;
            a.arg = std::string(line);
            line = {};
            if (a.arg.empty()) return bad("parent takes an entity name or none");
        } else if (verb == "panel") {
            a.kind = K::Panel;
            a.arg = std::string(next_word(line));
            bool known = false;
            for (const auto& panel : kPanels) known = known || panel.word == a.arg;
            if (!known) return bad(std::format("panel: unknown panel '{}'", a.arg));
        } else if (verb == "scene") {
            a.kind = K::Scene;
            a.arg = std::string(next_word(line));
            if (a.arg != "2d" && a.arg != "3d") return bad("scene takes 2d or 3d and a name");
            a.arg2 = std::string(line);
            line = {};
            if (a.arg2.empty()) a.arg2 = "Main";
        } else {
            return bad(std::format("unknown action '{}' (lesson, step, play, stop, select, save, key, tap, notify, pointer, "
                                   "export, create, rename, move, scale, rotate, add, set, role, import, spawn, delete, duplicate, parent, "
                                   "camera, panel, chapter, caption, code, scene, quit)",
                                   verb));
        }
        if (!trim(line).empty()) return bad(std::format("unexpected '{}'", trim(line)));
        out.push_back(std::move(a));
    }
    return out;
}

DemoDirector::DemoDirector(std::vector<DemoAction> actions) : actions_(std::move(actions)) {
    using K = DemoAction::Kind;
    targets_.resize(actions_.size());
    labels_.resize(actions_.size());
    bool aim_viewport = false;
    for (std::size_t i = 0; i < actions_.size(); ++i) {
        const DemoAction& a = actions_[i];
        switch (a.kind) {
        case K::Create:
            targets_[i] = "hierarchy.add";
            labels_[i] = std::format("Add > {}", find_primitive(a.arg)->label);
            break;
        case K::Select: targets_[i] = "entity." + a.arg; break;
        case K::Rename: targets_[i] = "inspector.name", labels_[i] = "Rename: " + a.arg; break;
        case K::Move: targets_[i] = "card.Transform", labels_[i] = "Position"; break;
        case K::Scale: targets_[i] = "card.Transform", labels_[i] = "Scale"; break;
        case K::Rotate: targets_[i] = "card.Transform", labels_[i] = "Rotation"; break;
        case K::Add:
            targets_[i] = "inspector.add_component";
            labels_[i] = "Add Component > " + kit::humanize(a.arg);
            break;
        case K::Set: targets_[i] = "card." + a.arg, labels_[i] = kit::humanize(a.arg); break;
        case K::Role: targets_[i] = "role." + a.arg, labels_[i] = "Make it a... > " + a.arg; break;
        case K::Import: targets_[i] = "panel.assets", labels_[i] = "Import " + std::filesystem::path(a.arg).filename().string(); break;
        case K::Spawn: targets_[i] = "panel.assets", labels_[i] = "Place " + std::filesystem::path(a.arg).filename().string(); break;
        case K::Delete: targets_[i] = "panel.hierarchy", labels_[i] = "Delete"; break;
        case K::Duplicate: targets_[i] = "panel.hierarchy", labels_[i] = "Duplicate (Ctrl+D)"; break;
        case K::Parent: targets_[i] = "entity." + a.arg, labels_[i] = "Drag onto " + a.arg; break;
        case K::Step: targets_[i] = "lesson.step"; break;
        case K::Play: targets_[i] = "toolbar.play", labels_[i] = "Play", aim_viewport = true; break;
        case K::Stop: targets_[i] = "toolbar.stop", labels_[i] = "Stop", aim_viewport = false; break;
        case K::Save: targets_[i] = "toolbar.save", labels_[i] = "Save"; break;
        case K::Export:
            targets_[i] = actions_[i].arg == "open" ? "toolbar.export" : actions_[i].arg == "run" ? "export.run" : "export.close";
            break;
        case K::Key:
        case K::Tap:
            // The lessons say "click the viewport" before playing, so the pointer does that.
            if (aim_viewport) targets_[i] = "viewport";
            aim_viewport = false;
            break;
        default: break;
        }
    }
}

namespace {

bool anchor_centre(const std::string& name, float out[2]) {
    ImVec2 lo, hi;
    if (name.empty() || !kit::find_anchor(name, lo, hi)) return false;
    // Buttons are clicked in the middle; the viewport off to the lower right, so the pointer
    // does not sit on the player the camera follows.
    const float fx = name == "viewport" ? 0.8f : 0.5f, fy = name == "viewport" ? 0.85f : 0.5f;
    out[0] = lo.x + (hi.x - lo.x) * fx;
    out[1] = lo.y + (hi.y - lo.y) * fy;
    return true;
}

} // namespace

namespace {

ImU32 rgba(int r, int g, int b, float a) { return IM_COL32(r, g, b, static_cast<int>(std::clamp(a, 0.0f, 1.0f) * 255)); }

// Text wrapped to `width`, returned as lines.
std::vector<std::string> wrap(ImFont* font, float size, std::string_view text, float width) {
    std::vector<std::string> lines;
    std::string line;
    std::string_view rest = text;
    while (!rest.empty()) {
        const auto sp = rest.find(' ');
        const std::string_view word = rest.substr(0, sp);
        rest = sp == std::string_view::npos ? std::string_view{} : rest.substr(sp + 1);
        const std::string trial = line.empty() ? std::string(word) : line + " " + std::string(word);
        if (!line.empty() && font->CalcTextSizeA(size, FLT_MAX, 0, trial.c_str()).x > width) {
            lines.push_back(line);
            line = std::string(word);
        } else {
            line = trial;
        }
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

} // namespace

void DemoDirector::draw_overlays(float seconds) {
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImFont* font = ImGui::GetFont();
    ImFont* bold = kit::bold_font() ? kit::bold_font() : font;
    const float base = ImGui::GetFontSize();
    // Code card: the right third of the window, over the Inspector.
    if (!code_text_.empty()) {
        const float w = std::min(display.x * 0.46f, 640.0f), x0 = display.x - w - 24, y0 = 70;
        const float size = base * 0.95f, line_h = size * 1.32f;
        std::vector<std::string_view> lines;
        std::string_view t = code_text_;
        while (!t.empty() && lines.size() < 40) {
            const auto nl = t.find('\n');
            lines.push_back(t.substr(0, nl));
            t = nl == std::string_view::npos ? std::string_view{} : t.substr(nl + 1);
        }
        const float h = 46 + line_h * static_cast<float>(lines.size()) + 16;
        dl->AddRectFilled(ImVec2(x0 + 4, y0 + 6), ImVec2(x0 + w + 4, y0 + h + 6), rgba(0, 0, 0, 0.35f), 10);
        dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + w, y0 + h), rgba(22, 24, 30, 0.97f), 10);
        dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + w, y0 + 36), rgba(36, 39, 48, 1), 10, ImDrawFlags_RoundTop);
        for (int i = 0; i < 3; ++i)
            dl->AddCircleFilled(ImVec2(x0 + 18 + i * 16.0f, y0 + 18), 5, i == 0 ? rgba(255, 95, 86, 1) : i == 1 ? rgba(255, 189, 46, 1) : rgba(39, 201, 63, 1));
        dl->AddText(bold, base, ImVec2(x0 + 72, y0 + 18 - base * 0.5f), rgba(230, 232, 238, 1), code_title_.c_str());
        float y = y0 + 46;
        for (const auto& l : lines) {
            const std::string line(l);
            const auto first = line.find_first_not_of(' ');
            const bool comment = first != std::string::npos && line.compare(first, 2, "--") == 0;
            dl->PushClipRect(ImVec2(x0 + 12, y0), ImVec2(x0 + w - 12, y0 + h), true);
            dl->AddText(font, size, ImVec2(x0 + 18, y), comment ? rgba(120, 170, 120, 1) : rgba(214, 220, 232, 1), line.c_str());
            dl->PopClipRect();
            y += line_h;
        }
    }
    // Chapter card: centred, fades in and out over 3.2 s.
    if (const float age = seconds - chapter_time_; age >= 0 && age < 3.2f && !chapter_.empty()) {
        const float a = std::min({1.0f, age / 0.35f, (3.2f - age) / 0.5f});
        const float big = base * 2.4f, small = base * 1.25f;
        const ImVec2 ts = bold->CalcTextSizeA(big, FLT_MAX, 0, chapter_.c_str());
        const ImVec2 ss = chapter_sub_.empty() ? ImVec2(0, 0) : font->CalcTextSizeA(small, FLT_MAX, 0, chapter_sub_.c_str());
        const float w = std::max(ts.x, ss.x) + 96, h = ts.y + (ss.y > 0 ? ss.y + 14 : 0) + 56;
        const ImVec2 c(display.x * 0.5f, display.y * 0.42f);
        const ImVec2 lo(c.x - w * 0.5f, c.y - h * 0.5f), hi(c.x + w * 0.5f, c.y + h * 0.5f);
        dl->AddRectFilled(ImVec2(lo.x + 4, lo.y + 8), ImVec2(hi.x + 4, hi.y + 8), rgba(0, 0, 0, 0.35f * a), 16);
        dl->AddRectFilled(lo, hi, rgba(18, 19, 24, 0.94f * a), 16);
        dl->AddRectFilled(lo, ImVec2(lo.x + 8, hi.y), rgba(234, 88, 12, a), 16, ImDrawFlags_RoundTopLeft | ImDrawFlags_RoundBottomLeft);
        dl->AddText(bold, big, ImVec2(c.x - ts.x * 0.5f, lo.y + 28), rgba(255, 255, 255, a), chapter_.c_str());
        if (ss.y > 0) dl->AddText(font, small, ImVec2(c.x - ss.x * 0.5f, lo.y + 28 + ts.y + 14), rgba(253, 186, 116, a), chapter_sub_.c_str());
    }
    // Caption strip: bottom centre, wrapped to two thirds of the width.
    if (!caption_.empty()) {
        const float size = base * 1.3f;
        const auto lines = wrap(bold, size, caption_, display.x * 0.62f);
        float w = 0;
        for (const auto& l : lines) w = std::max(w, bold->CalcTextSizeA(size, FLT_MAX, 0, l.c_str()).x);
        const float lh = size * 1.3f, h = lh * static_cast<float>(lines.size()) + 22;
        const ImVec2 lo(display.x * 0.5f - w * 0.5f - 22, display.y - h - 42), hi(display.x * 0.5f + w * 0.5f + 22, display.y - 42);
        dl->AddRectFilled(lo, hi, rgba(10, 10, 14, 0.86f), 10);
        float y = lo.y + 11;
        for (const auto& l : lines) {
            const float lw = bold->CalcTextSizeA(size, FLT_MAX, 0, l.c_str()).x;
            dl->AddText(bold, size, ImVec2(display.x * 0.5f - lw * 0.5f, y), rgba(255, 255, 255, 1), l.c_str());
            y += lh;
        }
    }
}

void DemoDirector::draw_pointer(float seconds) {
    draw_overlays(seconds);
    if (!pointer_) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    if (pos_[0] < 0) {
        if (!anchor_centre("viewport", pos_)) pos_[0] = display.x * 0.5f, pos_[1] = display.y * 0.5f;
    }
    // Glide toward the next action that presses something, arriving just before it runs.
    constexpr float kGlide = 0.7f, kSettle = 0.1f;
    for (std::size_t j = next_; j < actions_.size(); ++j) {
        if (targets_[j].empty()) continue;
        const float start = actions_[j].time - kGlide;
        if (seconds < start) break;
        float to[2];
        if (!anchor_centre(targets_[j], to)) break;
        if (glide_ != j) {
            glide_ = j;
            from_[0] = pos_[0], from_[1] = pos_[1];
        }
        const float u = std::clamp((seconds - start) / (kGlide - kSettle), 0.0f, 1.0f);
        const float s = u * u * (3.0f - 2.0f * u);
        pos_[0] = from_[0] + (to[0] - from_[0]) * s;
        pos_[1] = from_[1] + (to[1] - from_[1]) * s;
        break;
    }
    const ImVec2 p(std::round(pos_[0]), std::round(pos_[1]));
    if (click_time_ >= 0 && seconds - click_time_ < 0.45f) {
        const float k = (seconds - click_time_) / 0.45f;
        dl->AddCircle(p, 6.0f + 22.0f * k, IM_COL32(255, 170, 40, static_cast<int>(230 * (1.0f - k))), 32, 3.0f);
        dl->AddCircleFilled(p, 9.0f * (1.0f - k), IM_COL32(255, 170, 40, static_cast<int>(120 * (1.0f - k))));
    }
    // A classic arrow pointer, white with a dark outline, tip at the point.
    constexpr float kS = 1.35f;
    const ImVec2 arrow[] = {{0, 0}, {0, 17}, {4, 13}, {7, 20}, {10, 19}, {7, 12}, {12, 12}};
    ImVec2 pts[7];
    for (int i = 0; i < 7; ++i) pts[i] = ImVec2(p.x + arrow[i].x * kS, p.y + arrow[i].y * kS);
    ImVec2 shadow[7];
    for (int i = 0; i < 7; ++i) shadow[i] = ImVec2(pts[i].x + 1.5f, pts[i].y + 2.0f);
    dl->AddConcavePolyFilled(shadow, 7, IM_COL32(0, 0, 0, 90));
    dl->AddConcavePolyFilled(pts, 7, IM_COL32(255, 255, 255, 255));
    dl->AddPolyline(pts, 7, IM_COL32(20, 20, 24, 255), 1.5f, ImDrawFlags_Closed);
    // What was just clicked, in words ("Add > Sprite"), beside the pointer for 1.8 s (ADR-0490).
    if (const float age = seconds - label_time_; age >= 0 && age < 1.8f && !label_.empty()) {
        const float a = std::min(1.0f, (1.8f - age) / 0.4f);
        ImFont* bold = kit::bold_font() ? kit::bold_font() : ImGui::GetFont();
        const float size = ImGui::GetFontSize() * 1.05f;
        const ImVec2 ts = bold->CalcTextSizeA(size, FLT_MAX, 0, label_.c_str());
        ImVec2 lo(p.x + 22, p.y + 22);
        if (lo.x + ts.x + 20 > display.x) lo.x = p.x - ts.x - 30;
        if (lo.y + ts.y + 12 > display.y) lo.y = p.y - ts.y - 24;
        const ImVec2 hi(lo.x + ts.x + 20, lo.y + ts.y + 12);
        dl->AddRectFilled(lo, hi, IM_COL32(234, 88, 12, static_cast<int>(240 * a)), 7);
        dl->AddText(bold, size, ImVec2(lo.x + 10, lo.y + 6), IM_COL32(255, 255, 255, static_cast<int>(255 * a)), label_.c_str());
    }
}

bool DemoDirector::update(Editor& ed, float seconds) {
    while (next_ < actions_.size() && actions_[next_].time <= seconds) {
        const std::size_t index = next_;
        const DemoAction& a = actions_[next_++];
        using K = DemoAction::Kind;
        if (float at[2]; anchor_centre(targets_[index], at)) {
            pos_[0] = at[0], pos_[1] = at[1];
            click_time_ = seconds;
        }
        if (!labels_[index].empty()) label_ = labels_[index], label_time_ = seconds;
        switch (a.kind) {
        case K::Lesson: (void)ed.start_lesson(a.arg == "2d" ? Lesson::First2D : Lesson::First3D); break;
        case K::Step: ed.run_lesson_step(); break;
        case K::Play: ed.play(); break;
        case K::Stop: ed.stop(); break;
        case K::Save:
            if (auto st = ed.save_scene(); !st.ok()) ed.notify(st.error().message, true);
            break;
        case K::Select:
            if (const auto e = ed.edit_scene().find_by_name(a.arg); !e.is_null()) {
                ed.select(e);
                ed.frame_selected();
            }
            break;
        case K::Notify: ed.notify(a.arg); break;
        case K::Key:
        case K::Tap:
            if (!input_installed_) {
                ed.set_game_input_override(&input_);
                input_installed_ = true;
            }
            input_.set_key(a.arg, a.kind == K::Tap || a.down);
            if (a.kind == K::Tap) taps_.push_back(a.arg);
            break;
        case K::Pointer: pointer_ = a.down; break;
        case K::Export:
            if (a.arg == "open") ed.open_export_dialog();
            else if (a.arg == "run") ed.request_export_run();
            else ed.request_export_close();
            break;
        case K::Quit: return false;
        default: apply(ed, a, seconds); break;
        }
    }
    if (cam_glide_) {
        // Ease the editor camera to the goal over 1.2 s.
        const float u = std::clamp((seconds - cam_start_) / 1.2f, 0.0f, 1.0f);
        const float k = u * u * (3.0f - 2.0f * u);
        float c[6];
        for (int i = 0; i < 6; ++i) c[i] = cam_from_[i] + (cam_to_[i] - cam_from_[i]) * k;
        EditorCamera& cam = ed.camera();
        cam.target = {c[0], c[1], c[2]};
        cam.distance = c[3];
        cam.yaw = c[4];
        cam.pitch = c[5];
        cam.cam2d.position = {c[0], c[1]};
        cam.view_height = c[3];
        cam.cam2d.zoom = 1.0f;
        if (u >= 1.0f) cam_glide_ = false;
    }
    return true;
}

void DemoDirector::apply(Editor& ed, const DemoAction& a, float seconds) {
    using K = DemoAction::Kind;
    if (a.kind == K::Chapter || a.kind == K::Caption || a.kind == K::Code || a.kind == K::Camera || a.kind == K::Panel) {
        switch (a.kind) {
        case K::Chapter: {
            const auto bar = a.arg.find('|');
            chapter_ = std::string(trim(std::string_view(a.arg).substr(0, bar)));
            chapter_sub_ = bar == std::string::npos ? std::string{} : std::string(trim(std::string_view(a.arg).substr(bar + 1)));
            chapter_time_ = seconds;
            break;
        }
        case K::Caption: caption_ = a.arg == "off" ? std::string{} : a.arg; break;
        case K::Code:
            if (a.arg == "off") {
                code_title_.clear(), code_text_.clear();
            } else if (auto* p = ed.project()) {
                auto text = fs::read_text(p->root() / "assets" / a.arg);
                if (!text) text = fs::read_text(p->root() / a.arg);
                if (text) code_title_ = a.arg, code_text_ = std::move(text).value();
                else ed.notify("demo: cannot read " + a.arg, true);
            }
            break;
        case K::Camera: {
            const EditorCamera& cam = ed.camera();
            const bool two_d = runtime::scene_view_mode(ed.active_scene()) == runtime::ViewMode::TwoD;
            cam_from_[0] = two_d ? cam.cam2d.position.x : cam.target.x;
            cam_from_[1] = two_d ? cam.cam2d.position.y : cam.target.y;
            cam_from_[2] = cam.target.z;
            cam_from_[3] = two_d ? cam.view_height : cam.distance;
            cam_from_[4] = cam.yaw, cam_from_[5] = cam.pitch;
            for (int i = 0; i < 4; ++i) cam_to_[i] = a.nums[static_cast<std::size_t>(i)];
            cam_to_[4] = a.nums.size() == 6 ? math::radians(a.nums[4]) : cam.yaw;
            cam_to_[5] = a.nums.size() == 6 ? math::radians(a.nums[5]) : cam.pitch;
            cam_start_ = seconds;
            cam_glide_ = true;
            break;
        }
        case K::Panel:
            for (const auto& p : kPanels)
                if (p.word == a.arg) ed.show_panel(p.panel);
            break;
        default: break;
        }
        return;
    }
    if (ed.play_state() != PlayState::Editing) ed.stop(); // authoring edits the edit scene
    scene::Scene& s = ed.edit_scene();
    auto& w = s.world();
    const scene::Entity e = ed.selected();
    const auto need_selection = [&]() {
        if (!e.is_null()) return true;
        ed.notify("demo: nothing is selected", true);
        return false;
    };
    switch (a.kind) {
    case K::Scene: {
        ed.new_scene();
        scene::Scene& ns = ed.edit_scene();
        if (a.arg == "2d") {
            scene::Entity cam;
            ns.world().each<scene::CameraComponent>([&](scene::Entity c, scene::CameraComponent&) { cam = c; });
            if (!cam.is_null()) {
                auto& c = *ns.world().get<scene::CameraComponent>(cam);
                c.projection = scene::CameraComponent::Projection::Orthographic;
                c.ortho_height = 10.0f;
                auto& t = *ns.world().get<scene::Transform>(cam);
                t.position = {0, 0, 10};
                t.rotation = math::Quat{};
            }
            ns.update_transforms();
            ed.camera().cam2d = {{0, 0}, 1.0f, 0.0f, 1.0f};
            ed.camera().view_height = 10.0f;
        } else {
            ed.camera().target = {0, 0.5f, 0};
            ed.camera().distance = 12.0f;
        }
        ns.name = a.arg2;
        if (auto st = ed.save_scene_as(std::format("scenes/{}{}", slug(a.arg2), project::kSceneExtension)); !st.ok())
            ed.notify(st.error().message, true);
        break;
    }
    case K::Create: {
        const scene::Entity n = ed.create_entity(find_primitive(a.arg)->kind);
        if (n.is_null()) break;
        ed.select(n);
        if (!a.arg2.empty()) ed.rename(n, a.arg2);
        break;
    }
    case K::Rename:
        if (need_selection()) ed.rename(e, a.arg);
        break;
    case K::Move:
    case K::Scale:
    case K::Rotate: {
        if (!need_selection()) break;
        auto* t = w.get<scene::Transform>(e);
        if (!t) break;
        auto before = capture(s, {s.uuid(e)});
        const math::Vec3 v{a.nums[0], a.nums[1], a.nums[2]};
        if (a.kind == K::Move) t->position = v;
        else if (a.kind == K::Scale) t->scale = v;
        else t->rotation = math::Quat::euler(math::radians(v.x), math::radians(v.y), math::radians(v.z));
        s.update_transforms();
        ed.record_edit(a.kind == K::Move ? "Move" : a.kind == K::Scale ? "Scale" : "Rotate", std::move(before));
        break;
    }
    case K::Add:
        if (need_selection() && !ed.add_component(e, a.arg)) ed.notify("demo: cannot add " + a.arg, true);
        break;
    case K::Set: {
        if (!need_selection()) break;
        const scene::ComponentSerializer* ser = scene::SerializerRegistry::instance().by_name(a.arg);
        if (!ser) {
            ed.notify("demo: unknown component " + a.arg, true);
            break;
        }
        auto before = capture(s, {s.uuid(e)});
        void* comp = w.get_raw(e, ser->id);
        if (!comp) {
            (void)ed.add_component(e, a.arg);
            before = capture(s, {s.uuid(e)});
            comp = w.get_raw(e, ser->id);
        }
        if (!comp) {
            ed.notify("demo: cannot add " + a.arg, true);
            break;
        }
        auto patch = json::parse(a.arg2);
        json::Value merged = ser->save(comp);
        if (!merged.is_object()) merged = json::Value::object();
        // "@path" strings name assets by path; the component stores their UUID.
        for (auto& [key, value] : patch->as_object()) {
            json::Value v = value;
            if (v.is_string() && v.as_string_or("").starts_with('@')) {
                const std::string path = v.as_string_or("").substr(1);
                const assets::AssetRecord* r = ed.assets() ? ed.assets()->find_path(path) : nullptr;
                if (!r) {
                    ed.notify("demo: no asset " + path, true);
                    continue;
                }
                v = json::Value(r->uuid.to_string());
            }
            merged.set(key, std::move(v));
        }
        if (auto st = ser->load(comp, merged); !st.ok()) {
            ed.notify(std::format("demo: {}: {}", a.arg, st.error().message), true);
            break;
        }
        s.update_transforms();
        ed.record_edit("Edit " + kit::humanize(a.arg), std::move(before));
        break;
    }
    case K::Role:
        if (need_selection()) (void)ed.make_role(e, *find_role(a.arg));
        break;
    case K::Import: {
        std::filesystem::path src(a.arg);
        if (src.is_relative() && !asset_dir_.empty()) src = std::filesystem::path(asset_dir_) / src;
        const auto r = ed.import_files({src});
        for (const auto& why : r.skipped) ed.notify("demo: " + why, true);
        break;
    }
    case K::Spawn: {
        const assets::AssetRecord* r = ed.assets() ? ed.assets()->find_path(a.arg) : nullptr;
        if (!r) {
            ed.notify("demo: no asset " + a.arg, true);
            break;
        }
        const scene::Entity n = r->kind == assets::AssetKind::Prefab ? ed.instantiate_prefab(r->uuid) : ed.instantiate_asset(r->uuid);
        if (!n.is_null()) ed.select(n);
        break;
    }
    case K::Delete:
        if (need_selection()) ed.delete_selected();
        break;
    case K::Duplicate:
        if (need_selection()) ed.duplicate_selected();
        break;
    case K::Parent: {
        if (!need_selection()) break;
        const scene::Entity p = a.arg == "none" ? scene::kNullEntity : s.find_by_name(a.arg);
        if (a.arg != "none" && p.is_null()) {
            ed.notify("demo: no entity " + a.arg, true);
            break;
        }
        (void)ed.reparent(e, p);
        break;
    }
    default: break;
    }
}

void DemoDirector::end_frame() {
    input_.end_frame();
    for (const auto& k : taps_) input_.set_key(k, false);
    taps_.clear();
}

} // namespace victus::editor
