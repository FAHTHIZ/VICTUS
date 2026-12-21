// SPDX-License-Identifier: Apache-2.0
// Keyboard shortcuts in Studio (ADR-0582, audit E3): key lookup for the shortcut map, chord
// recording and the Keyboard Shortcuts section of Edit > Preferences.
#include "victus/editor/editor.hpp"
#include "widgets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <string>
#include <unordered_map>

namespace victus::editor {

namespace tk = ui::tokens;

namespace {
bool is_modifier(ImGuiKey k) {
    return k == ImGuiKey_LeftCtrl || k == ImGuiKey_RightCtrl || k == ImGuiKey_LeftShift || k == ImGuiKey_RightShift ||
           k == ImGuiKey_LeftAlt || k == ImGuiKey_RightAlt || k == ImGuiKey_LeftSuper || k == ImGuiKey_RightSuper;
}

// ImGui key for a shortcut-map key name ("P", "F1", "Equal"); ImGuiKey_None when unknown.
ImGuiKey key_for(const std::string& name) {
    static const std::unordered_map<std::string, ImGuiKey> keys = [] {
        std::unordered_map<std::string, ImGuiKey> m;
        for (int k = ImGuiKey_Tab; k <= ImGuiKey_Oem102; ++k) {
            const auto key = static_cast<ImGuiKey>(k);
            if (is_modifier(key)) continue;
            if (const char* n = ImGui::GetKeyName(key); n && *n) m.emplace(n, key);
        }
        return m;
    }();
    const auto it = keys.find(name);
    return it == keys.end() ? ImGuiKey_None : it->second;
}

ImGuiKeyChord imgui_chord(const KeyChord& c) {
    const ImGuiKey k = key_for(c.key);
    if (k == ImGuiKey_None) return ImGuiKey_None;
    ImGuiKeyChord chord = k;
    if (c.ctrl) chord |= ImGuiMod_Ctrl;
    if (c.shift) chord |= ImGuiMod_Shift;
    if (c.alt) chord |= ImGuiMod_Alt;
    return chord;
}
} // namespace

bool Editor::shortcuts_blocked() const {
    return shortcut_capture_.has_value() || shortcut_recorded_frame_ == ImGui::GetFrameCount();
}

bool Editor::shortcut_pressed(ShortcutAction action) const {
    if (action >= ShortcutAction::Count) return false;
    for (const KeyChord& c : shortcuts_.bindings(action)) {
        if (c.empty()) continue;
        const ImGuiKeyChord chord = imgui_chord(c);
        if (chord != ImGuiKey_None && ImGui::IsKeyChordPressed(chord)) return true;
    }
    return false;
}

void Editor::set_shortcut(ShortcutAction action, std::size_t slot, KeyChord chord) {
    shortcuts_.set(action, slot, std::move(chord));
    save_preferences();
}

void Editor::reset_shortcut(ShortcutAction action) {
    shortcuts_.reset(action);
    save_preferences();
}

void Editor::reset_shortcuts() {
    shortcuts_.reset_all();
    shortcut_capture_.reset();
    save_preferences();
}

void Editor::begin_shortcut_capture(ShortcutAction action, std::size_t slot) {
    if (action >= ShortcutAction::Count || slot > 1) return;
    shortcut_capture_ = std::pair{action, slot};
}

void Editor::poll_shortcut_capture() {
    if (!shortcut_capture_) return;
    const ImGuiIO& io = ImGui::GetIO();
    for (int k = ImGuiKey_Tab; k <= ImGuiKey_Oem102; ++k) {
        const auto key = static_cast<ImGuiKey>(k);
        if (is_modifier(key) || !ImGui::IsKeyPressed(key, false)) continue;
        const auto [action, slot] = *shortcut_capture_;
        shortcut_capture_.reset();
        shortcut_recorded_frame_ = ImGui::GetFrameCount();
        if (key == ImGuiKey_Escape && !io.KeyCtrl && !io.KeyShift && !io.KeyAlt) return; // cancel
        if (key == ImGuiKey_Backspace && !io.KeyCtrl && !io.KeyShift && !io.KeyAlt) {
            set_shortcut(action, slot, {});
            return;
        }
        KeyChord c;
        c.key = ImGui::GetKeyName(key);
        c.ctrl = io.KeyCtrl;
        c.shift = io.KeyShift;
        c.alt = io.KeyAlt;
        set_shortcut(action, slot, std::move(c));
        return;
    }
}

void Editor::draw_shortcut_preferences() {
    kit::heading("Keyboard Shortcuts");
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(tk::kTextMuted, "Click a shortcut and press the new keys. Escape cancels, Backspace removes it.");
    ImGui::PopTextWrapPos();
    const std::vector<ShortcutAction> clashes = shortcuts_.conflicts();
    if (!clashes.empty()) {
        std::string names;
        for (ShortcutAction a : clashes) names += (names.empty() ? "" : ", ") + std::string(shortcut_info(a).label);
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(tk::kWarning, "Same keys on more than one command: %s. Each of them runs when pressed.", names.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##shortcutfilter", "Filter commands or keys", &shortcut_filter_);
    const auto lower = [](std::string s) {
        for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return s;
    };
    const std::string filter = lower(shortcut_filter_);
    if (ImGui::BeginTable("##shortcuts", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Command", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableSetupColumn("Shortcut", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("Also", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("##reset", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 4.0f);
        ImGui::TableHeadersRow();
        for (int i = 0; i < static_cast<int>(ShortcutAction::Count); ++i) {
            const auto a = static_cast<ShortcutAction>(i);
            const ShortcutInfo& info = shortcut_info(a);
            const auto& b = shortcuts_.bindings(a);
            const std::string row_text = std::format("{} {} {} {}", info.category, info.label, format_chord(b[0]), format_chord(b[1]));
            if (!filter.empty() && lower(row_text).find(filter) == std::string::npos) continue;
            const bool clash = std::find(clashes.begin(), clashes.end(), a) != clashes.end();
            ImGui::TableNextRow();
            ImGui::PushID(i);
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            if (clash) ImGui::TextColored(tk::kWarning, "%s", info.label);
            else ImGui::TextUnformatted(info.label);
            kit::tooltip(info.category);
            for (std::size_t slot = 0; slot < 2; ++slot) {
                ImGui::TableNextColumn();
                ImGui::PushID(static_cast<int>(slot));
                const bool recording = shortcut_capture_ && shortcut_capture_->first == a && shortcut_capture_->second == slot;
                const std::string text = recording ? "Press keys..." : (b[slot].empty() ? "-" : format_chord(b[slot]));
                if (ImGui::Button(text.c_str(), ImVec2(-1, 0))) {
                    if (recording) shortcut_capture_.reset();
                    else begin_shortcut_capture(a, slot);
                }
                ImGui::PopID();
            }
            ImGui::TableNextColumn();
            ImGui::BeginDisabled(shortcuts_.is_default(a));
            if (ImGui::SmallButton("Reset")) reset_shortcut(a);
            ImGui::EndDisabled();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::TextColored(tk::kTextMuted, "Camera bookmarks (Ctrl+0..9, Ctrl+Shift+0..9) and panel-specific keys are fixed.");
}

} // namespace victus::editor
