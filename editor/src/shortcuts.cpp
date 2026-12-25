// SPDX-License-Identifier: Apache-2.0
#include "gamut/editor/shortcuts.hpp"

#include <algorithm>
#include <cctype>

namespace gamut::editor {

namespace {
constexpr ShortcutInfo kShortcuts[] = {
    {ShortcutAction::CommandPalette, "command_palette", "Command search", "View", "Ctrl+Shift+P", "F1"},
    {ShortcutAction::PlayStop, "play", "Play / Stop", "Play", "Ctrl+P", "Alt+P"}, // Alt+P: Unreal's Play In Editor
    {ShortcutAction::StepFrame, "step_frame", "Step one frame (paused)", "Play", "F6", ""},
    {ShortcutAction::Save, "save", "Save scene", "File", "Ctrl+S", ""},
    {ShortcutAction::Undo, "undo", "Undo", "Edit", "Ctrl+Z", ""},
    {ShortcutAction::Redo, "redo", "Redo", "Edit", "Ctrl+Y", "Ctrl+Shift+Z"},
    {ShortcutAction::Duplicate, "duplicate", "Duplicate", "Edit", "Ctrl+D", ""},
    {ShortcutAction::Delete, "delete", "Delete", "Edit", "Delete", ""},
    {ShortcutAction::FrameSelected, "frame_selected", "Frame selection", "View", "F", ""},
    {ShortcutAction::DropToFloor, "drop_to_floor", "Drop to floor", "Edit", "End", ""},
    {ShortcutAction::HideSelected, "hide_selected", "Hide / show selection", "View", "H", ""},
    {ShortcutAction::ShowAllHidden, "show_all_hidden", "Show everything hidden", "View", "Alt+H", ""},
    {ShortcutAction::GizmoMove, "gizmo.move", "Move tool", "Gizmo", "W", ""},
    {ShortcutAction::GizmoRotate, "gizmo.rotate", "Rotate tool", "Gizmo", "E", ""},
    {ShortcutAction::GizmoScale, "gizmo.scale", "Scale tool", "Gizmo", "R", ""},
    {ShortcutAction::GizmoSpace, "gizmo.space", "Toggle world / local space", "Gizmo", "T", ""},
    {ShortcutAction::ZoomIn, "ui.zoom_in", "Larger interface", "View", "Ctrl+=", "Ctrl+Keypad+"},
    {ShortcutAction::ZoomOut, "ui.zoom_out", "Smaller interface", "View", "Ctrl+-", "Ctrl+Keypad-"},
    {ShortcutAction::ZoomReset, "ui.zoom_reset", "Default interface size", "View", "Ctrl+0", ""},
    {ShortcutAction::Help, "help", "Help", "View", "F2", ""},
    {ShortcutAction::FindInFiles, "find_in_files", "Find in files", "Edit", "Ctrl+Shift+F", ""},
};
static_assert(std::size(kShortcuts) == static_cast<std::size_t>(ShortcutAction::Count));

// Display text for ImGui key names that have a symbol.
struct Alias {
    const char* name;
    const char* shown;
};
constexpr Alias kAliases[] = {
    {"Equal", "="}, {"Minus", "-"}, {"KeypadAdd", "Keypad+"}, {"KeypadSubtract", "Keypad-"}, {"Comma", ","}, {"Period", "."},
    {"Slash", "/"}, {"Semicolon", ";"}, {"Apostrophe", "'"}, {"LeftBracket", "["}, {"RightBracket", "]"},
    {"Backslash", "\\"}, {"GraveAccent", "`"},
};

bool iequals(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

KeyChord chord_or_empty(const char* text) {
    if (!text || !*text) return {};
    auto c = parse_chord(text);
    return c ? *c : KeyChord{};
}
} // namespace

std::string format_chord(const KeyChord& c) {
    if (c.empty()) return {};
    std::string out;
    if (c.ctrl) out += "Ctrl+";
    if (c.shift) out += "Shift+";
    if (c.alt) out += "Alt+";
    std::string key = c.key;
    for (const Alias& a : kAliases)
        if (key == a.name) key = a.shown;
    return out + key;
}

std::optional<KeyChord> parse_chord(std::string_view text) {
    while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
    while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
    if (text.empty()) return std::nullopt;
    KeyChord c;
    // Modifiers are "Name+" prefixes; whatever remains is the key (which may itself be "+").
    for (;;) {
        const std::size_t plus = text.find('+');
        if (plus == std::string_view::npos || plus == 0) break;
        const std::string_view mod = text.substr(0, plus);
        if (iequals(mod, "ctrl") || iequals(mod, "control") || iequals(mod, "cmd")) c.ctrl = true;
        else if (iequals(mod, "shift")) c.shift = true;
        else if (iequals(mod, "alt") || iequals(mod, "option")) c.alt = true;
        else break;
        text.remove_prefix(plus + 1);
        if (text.empty()) return std::nullopt; // "Ctrl+"
    }
    std::string key(text);
    for (const Alias& a : kAliases)
        if (key == a.shown || iequals(key, a.name)) key = a.name;
    if (key == "+") key = "Equal"; // Shift is not implied; "+" on most layouts is the = key
    if (key.size() == 1 && std::isalpha(static_cast<unsigned char>(key[0])))
        key[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(key[0])));
    for (char ch : key)
        if (ch == ' ' || ch == '+') return std::nullopt;
    if (key.empty()) return std::nullopt;
    c.key = std::move(key);
    return c;
}

const ShortcutInfo& shortcut_info(ShortcutAction a) noexcept {
    return kShortcuts[std::min(static_cast<std::size_t>(a), std::size(kShortcuts) - 1)];
}

std::optional<ShortcutAction> shortcut_by_id(std::string_view id) noexcept {
    for (const ShortcutInfo& s : kShortcuts)
        if (id == s.id) return s.action;
    return std::nullopt;
}

ShortcutMap::ShortcutMap() { reset_all(); }

void ShortcutMap::set(ShortcutAction a, std::size_t slot, KeyChord chord) {
    if (a >= ShortcutAction::Count || slot > 1) return;
    bindings_[static_cast<std::size_t>(a)][slot] = std::move(chord);
}

void ShortcutMap::reset(ShortcutAction a) {
    if (a >= ShortcutAction::Count) return;
    const ShortcutInfo& s = shortcut_info(a);
    bindings_[static_cast<std::size_t>(a)] = {chord_or_empty(s.primary), chord_or_empty(s.secondary)};
}

void ShortcutMap::reset_all() {
    for (std::size_t i = 0; i < bindings_.size(); ++i) reset(static_cast<ShortcutAction>(i));
}

bool ShortcutMap::is_default(ShortcutAction a) const {
    const ShortcutInfo& s = shortcut_info(a);
    const auto& b = bindings(a);
    return b[0] == chord_or_empty(s.primary) && b[1] == chord_or_empty(s.secondary);
}

std::string ShortcutMap::label(ShortcutAction a) const {
    const auto& b = bindings(a);
    return format_chord(b[0].empty() ? b[1] : b[0]);
}

std::vector<ShortcutAction> ShortcutMap::actions_for(const KeyChord& chord) const {
    std::vector<ShortcutAction> out;
    if (chord.empty()) return out;
    for (std::size_t i = 0; i < bindings_.size(); ++i)
        for (const KeyChord& c : bindings_[i])
            if (c == chord) {
                out.push_back(static_cast<ShortcutAction>(i));
                break;
            }
    return out;
}

std::vector<ShortcutAction> ShortcutMap::conflicts() const {
    std::vector<ShortcutAction> out;
    for (std::size_t i = 0; i < bindings_.size(); ++i) {
        bool clash = false;
        for (const KeyChord& c : bindings_[i])
            if (actions_for(c).size() > 1) clash = true;
        if (clash) out.push_back(static_cast<ShortcutAction>(i));
    }
    return out;
}

json::Value ShortcutMap::to_json() const {
    json::Value out = json::Value::object();
    for (std::size_t i = 0; i < bindings_.size(); ++i) {
        const auto a = static_cast<ShortcutAction>(i);
        if (is_default(a)) continue;
        json::Value pair = json::Value::array();
        for (const KeyChord& c : bindings_[i]) pair.push(format_chord(c));
        out.set(shortcut_info(a).id, std::move(pair));
    }
    return out;
}

void ShortcutMap::from_json(const json::Value& v) {
    reset_all();
    if (!v.is_object()) return;
    for (const auto& [id, value] : v.as_object()) {
        const auto a = shortcut_by_id(id);
        if (!a || !value.is_array()) continue;
        std::array<KeyChord, 2> b{};
        bool ok = true;
        for (std::size_t s = 0; s < 2 && s < value.size(); ++s) {
            const std::string text = value[s].as_string_or("");
            if (text.empty()) continue;
            auto c = parse_chord(text);
            if (!c) {
                ok = false;
                break;
            }
            b[s] = std::move(*c);
        }
        if (ok) bindings_[static_cast<std::size_t>(*a)] = std::move(b);
    }
}

} // namespace gamut::editor
