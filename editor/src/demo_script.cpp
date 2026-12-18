// SPDX-License-Identifier: Apache-2.0
// Demo timelines (ADR-0396).
#include "victus/editor/demo_script.hpp"

#include "victus/editor/editor.hpp"
#include "widgets.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>

#include <charconv>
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
        } else {
            return bad(std::format("unknown action '{}' (lesson, step, play, stop, select, save, key, tap, notify, pointer, export, quit)", verb));
        }
        if (!trim(line).empty()) return bad(std::format("unexpected '{}'", trim(line)));
        out.push_back(std::move(a));
    }
    return out;
}

DemoDirector::DemoDirector(std::vector<DemoAction> actions) : actions_(std::move(actions)) {
    using K = DemoAction::Kind;
    targets_.resize(actions_.size());
    bool aim_viewport = false;
    for (std::size_t i = 0; i < actions_.size(); ++i) {
        switch (actions_[i].kind) {
        case K::Step: targets_[i] = "lesson.step"; break;
        case K::Play: targets_[i] = "toolbar.play", aim_viewport = true; break;
        case K::Stop: targets_[i] = "toolbar.stop", aim_viewport = false; break;
        case K::Save: targets_[i] = "toolbar.save"; break;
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

void DemoDirector::draw_pointer(float seconds) {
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
        }
    }
    return true;
}

void DemoDirector::end_frame() {
    input_.end_frame();
    for (const auto& k : taps_) input_.set_key(k, false);
    taps_.clear();
}

} // namespace victus::editor
