// SPDX-License-Identifier: Apache-2.0
// Keyboard shortcuts in Studio (ADR-0582, audit E3): key lookup for the shortcut map, chord
// recording and the Keyboard Shortcuts section of Edit > Preferences.
#include "gamut/editor/editor.hpp"
#include "widgets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <string>
#include <unordered_map>

namespace gamut::editor {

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

bool Editor::apply_keymap_preset(std::string_view id) {
    auto m = keymap_preset(id);
    if (!m) return false;
    shortcuts_ = std::move(*m);
    shortcut_capture_.reset();
    save_preferences();
    return true;
}

fs::Path Editor::default_keymap_file() const { return preferences_file().parent_path() / "keymap.json"; }

Status Editor::export_keymap(const fs::Path& path, std::string_view name) const {
    return fs::write_text_atomic(path, keymap_to_text(shortcuts_, name));
}

Result<std::vector<std::string>> Editor::import_keymap(const fs::Path& path) {
    auto text = fs::read_text(path, 1u << 20);
    if (!text) return std::move(text).error();
    auto parsed = keymap_from_text(*text);
    if (!parsed) return std::move(parsed).error();
    shortcuts_ = std::move(parsed->map);
    shortcut_capture_.reset();
    save_preferences();
    return std::move(parsed->skipped);
}

std::vector<ShortcutAction> Editor::move_shortcut(ShortcutAction action, std::size_t slot, const KeyChord& chord) {
    auto taken = shortcuts_.assign_exclusive(action, slot, chord);
    shortcut_clash_.reset();
    save_preferences();
    return taken;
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
        set_shortcut(action, slot, c);
        if (shortcuts_.actions_for(c).size() > 1) shortcut_clash_ = ShortcutClash{action, slot, std::move(c)};
        else shortcut_clash_.reset();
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
    if (shortcut_clash_ && shortcuts_.bindings(shortcut_clash_->action)[shortcut_clash_->slot] != shortcut_clash_->chord)
        shortcut_clash_.reset(); // changed since
    if (shortcut_clash_) {
        std::string others;
        for (ShortcutAction o : shortcuts_.actions_for(shortcut_clash_->chord))
            if (o != shortcut_clash_->action) others += (others.empty() ? "" : ", ") + std::string(shortcut_info(o).label);
        if (others.empty()) {
            shortcut_clash_.reset();
        } else {
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(tk::kWarning, "%s is also used by %s.", format_chord(shortcut_clash_->chord).c_str(), others.c_str());
            ImGui::PopTextWrapPos();
            const ShortcutClash clash = *shortcut_clash_;
            if (ImGui::SmallButton("Move Here")) move_shortcut(clash.action, clash.slot, clash.chord);
            kit::tooltip(std::format("Only {} keeps {}", shortcut_info(clash.action).label, format_chord(clash.chord)).c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton("Keep Both")) shortcut_clash_.reset();
            kit::tooltip("Both commands run when the keys are pressed");
        }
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

    ImGui::Spacing();
    kit::heading("Keymaps");
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    if (ImGui::BeginCombo("Preset", "Apply a preset...")) {
        for (const KeymapPreset& p : keymap_presets()) {
            if (ImGui::Selectable(p.name)) {
                apply_keymap_preset(p.id);
                keymap_message_ = std::format("{} keymap applied", p.name);
                keymap_message_error_ = false;
            }
            kit::tooltip(p.description);
        }
        ImGui::EndCombo();
    }
    kit::tooltip("Replaces every shortcut with the preset's (your changes are lost unless exported)");
    if (keymap_path_.empty()) keymap_path_ = default_keymap_file().string();
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 10.0f);
    ImGui::InputText("##keymappath", &keymap_path_);
    kit::tooltip("Keymap file (JSON). Import also reads studio_preferences.json.");
    ImGui::SameLine();
    if (ImGui::Button("Export")) {
        const fs::Path path(keymap_path_);
        if (auto st = export_keymap(path, path.stem().string()); st.ok()) {
            keymap_message_ = std::format("Exported {} shortcuts to {}", static_cast<int>(ShortcutAction::Count), keymap_path_);
            keymap_message_error_ = false;
        } else {
            keymap_message_ = std::format("Export failed: {}", st.error().message);
            keymap_message_error_ = true;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Import")) {
        if (auto r = import_keymap(fs::Path(keymap_path_)); r) {
            keymap_message_ = r->empty() ? std::string("Keymap imported") : std::format("Keymap imported; skipped {}:", r->size());
            for (const std::string& s : *r) keymap_message_ += "\n  " + s;
            keymap_message_error_ = !r->empty();
        } else {
            keymap_message_ = std::format("Import failed: {}", r.error().message);
            keymap_message_error_ = true;
        }
    }
    if (!keymap_message_.empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(keymap_message_error_ ? tk::kWarning : tk::kSuccess, "%s", keymap_message_.c_str());
        ImGui::PopTextWrapPos();
    }
}

} // namespace gamut::editor
