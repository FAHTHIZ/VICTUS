// SPDX-License-Identifier: Apache-2.0
#include "gamut/editor/shortcuts.hpp"

#include <algorithm>
#include <cctype>
#include <format>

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
    {ShortcutAction::GroupSelected, "group_selected", "Group under a new parent", "Edit", "Ctrl+Shift+G", ""},
    {ShortcutAction::RenameSelected, "rename_selected", "Rename selected (batch)", "Edit", "Ctrl+F2", ""},
    {ShortcutAction::HideUnselected, "hide_unselected", "Hide unselected (isolate)", "View", "Shift+H", ""},
    {ShortcutAction::SelectAll, "select_all", "Select all", "Edit", "Ctrl+A", ""},
    {ShortcutAction::InvertSelection, "invert_selection", "Invert selection", "Edit", "Ctrl+I", ""},
    {ShortcutAction::SelectSimilar, "select_similar", "Select similar (same mesh, prefab or sprite)", "Edit", "Shift+G", ""},
    {ShortcutAction::Copy, "copy", "Copy selected objects", "Edit", "Ctrl+C", ""},
    {ShortcutAction::Cut, "cut", "Cut selected objects", "Edit", "Ctrl+X", ""},
    {ShortcutAction::Paste, "paste", "Paste objects", "Edit", "Ctrl+V", ""},
    {ShortcutAction::MoveToView, "move_to_view", "Move selection to the view's focus", "Edit", "Ctrl+Alt+F", ""},
    {ShortcutAction::AlignWithView, "align_with_view", "Align selection with the view camera", "Edit", "Ctrl+Alt+Shift+F", ""},
    {ShortcutAction::SelectParent, "select_parent", "Select parent", "Edit", "[", ""},
    {ShortcutAction::SelectChildren, "select_children", "Select children", "Edit", "]", ""},
    {ShortcutAction::ResetTransform, "reset_transform", "Reset transform", "Edit", "Alt+R", ""},
    {ShortcutAction::FrameAll, "frame_all", "Frame everything", "View", "Home", ""},
    {ShortcutAction::SelectionBack, "selection_back", "Previous selection", "Edit", "Alt+Left", ""},
    {ShortcutAction::SelectionForward, "selection_forward", "Next selection", "Edit", "Alt+Right", ""},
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
    {"Backslash", "\\"}, {"GraveAccent", "`"}, {"KeypadDecimal", "Keypad."},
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

std::vector<ShortcutAction> ShortcutMap::assign_exclusive(ShortcutAction a, std::size_t slot, const KeyChord& chord) {
    std::vector<ShortcutAction> taken;
    if (a >= ShortcutAction::Count || slot > 1) return taken;
    if (!chord.empty()) {
        for (std::size_t i = 0; i < bindings_.size(); ++i) {
            for (std::size_t k = 0; k < 2; ++k) {
                if (static_cast<ShortcutAction>(i) == a && k == slot) continue;
                if (bindings_[i][k] == chord) {
                    bindings_[i][k] = {};
                    if (static_cast<ShortcutAction>(i) != a &&
                        (taken.empty() || taken.back() != static_cast<ShortcutAction>(i)))
                        taken.push_back(static_cast<ShortcutAction>(i));
                }
            }
        }
    }
    set(a, slot, chord);
    return taken;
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

namespace {

struct PresetBinding {
    const char* preset;
    const char* id;
    const char* primary;
    const char* secondary;
};
constexpr KeymapPreset kPresets[] = {
    {"gamut", "Gamut", "The Studio defaults (Unity and Unreal conventions)"},
    {"blender", "Blender", "G / R / S transform, Shift+D duplicate, X delete, Numpad . frames, F3 search"},
    {"unity", "Unity", "Ctrl+P play, Ctrl+Alt+P step, X toggles global / local, Ctrl+K search"},
    {"unreal", "Unreal Engine", "Alt+P play, Ctrl+W duplicate, Ctrl+` toggles world / local, Ctrl+H shows all"},
    {"godot", "Godot", "F5 play, Ctrl+D duplicate, W / E / R transform, F frames"},
};
// Only what differs from the defaults (kShortcuts).
constexpr PresetBinding kPresetBindings[] = {
    {"blender", "command_palette", "F3", "Ctrl+Shift+P"},
    {"blender", "redo", "Ctrl+Shift+Z", "Ctrl+Y"},
    {"blender", "duplicate", "Shift+D", ""},
    {"blender", "delete", "X", "Delete"},
    {"blender", "frame_selected", "KeypadDecimal", "F"},
    {"blender", "gizmo.move", "G", ""},
    {"blender", "gizmo.rotate", "R", ""},
    {"blender", "gizmo.scale", "S", ""},
    {"blender", "play", "Ctrl+P", "Alt+P"},
    {"blender", "group_selected", "Ctrl+G", "Ctrl+Shift+G"},
    {"unity", "step_frame", "Ctrl+Alt+P", "F6"},
    {"unity", "gizmo.space", "X", "T"},
    {"unity", "command_palette", "Ctrl+K", "Ctrl+Shift+P"},
    {"unreal", "play", "Alt+P", "Ctrl+P"},
    {"unreal", "duplicate", "Ctrl+W", "Ctrl+D"},
    {"unreal", "gizmo.space", "Ctrl+`", "T"},
    {"unreal", "show_all_hidden", "Ctrl+H", "Alt+H"},
    {"godot", "play", "F5", "Ctrl+P"},
};

} // namespace

std::string shortcut_keys_text(const ShortcutMap& map, std::span<const ShortcutAction> actions) {
    std::string out;
    if (actions.size() == 1) {
        const auto& b = map.bindings(actions[0]);
        for (const KeyChord& c : b) {
            if (c.empty()) continue;
            out += (out.empty() ? "" : " or ") + format_chord(c);
        }
        return out.empty() ? std::string("(none)") : out;
    }
    for (ShortcutAction a : actions) {
        const std::string l = map.label(a);
        out += (out.empty() ? "" : " / ") + (l.empty() ? std::string("(none)") : l);
    }
    return out;
}

std::string with_current_keys(std::string_view text, const ShortcutMap& map) {
    struct Swap {
        std::string from, to;
    };
    std::vector<Swap> swaps;
    for (const ShortcutInfo& info : kShortcuts) {
        const char* defaults[2] = {info.primary, info.secondary};
        for (std::size_t slot = 0; slot < 2; ++slot) {
            const std::string_view d = defaults[slot];
            const auto chord = parse_chord(d);
            if (d.empty() || !chord) continue;
            const bool fkey = chord->key.size() >= 2 && chord->key[0] == 'F' && std::isdigit(static_cast<unsigned char>(chord->key[1]));
            if (!chord->ctrl && !chord->alt && !chord->shift && !fkey) continue;
            const KeyChord& now = map.bindings(info.action)[slot];
            std::string to = now.empty() ? map.label(info.action) : format_chord(now);
            if (to.empty()) to = "(no key)";
            if (to != d) swaps.push_back({std::string(d), std::move(to)});
        }
    }
    if (swaps.empty()) return std::string(text);
    std::sort(swaps.begin(), swaps.end(), [](const Swap& a, const Swap& b) { return a.from.size() > b.from.size(); });
    const auto word = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '+'; };
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        const Swap* hit = nullptr;
        if (i == 0 || !word(text[i - 1])) {
            for (const Swap& s : swaps) {
                const std::size_t end = i + s.from.size();
                if (text.substr(i, s.from.size()) == s.from && (end == text.size() || !word(text[end]))) {
                    hit = &s;
                    break;
                }
            }
        }
        if (hit) {
            out += hit->to;
            i += hit->from.size();
        } else {
            out += text[i++];
        }
    }
    return out;
}

std::span<const KeymapPreset> keymap_presets() noexcept { return kPresets; }

std::optional<ShortcutMap> keymap_preset(std::string_view id) {
    if (std::none_of(std::begin(kPresets), std::end(kPresets), [&](const KeymapPreset& p) { return id == p.id; })) return std::nullopt;
    ShortcutMap m;
    for (const PresetBinding& b : kPresetBindings) {
        if (id != b.preset) continue;
        const auto a = shortcut_by_id(b.id);
        if (!a) continue;
        m.set(*a, 0, chord_or_empty(b.primary));
        m.set(*a, 1, chord_or_empty(b.secondary));
    }
    return m;
}

std::string keymap_to_text(const ShortcutMap& map, std::string_view name) {
    json::Value bindings = json::Value::object();
    for (const ShortcutInfo& s : kShortcuts) {
        json::Value pair = json::Value::array();
        for (const KeyChord& c : map.bindings(s.action)) pair.push(format_chord(c));
        bindings.set(s.id, std::move(pair));
    }
    json::Value root = json::Value::object();
    root.set("format", "gamut.keymap");
    root.set("version", 1);
    root.set("name", std::string(name));
    root.set("bindings", std::move(bindings));
    return json::stringify(root) + "\n";
}

Result<KeymapImport> keymap_from_text(std::string_view text) {
    auto doc = json::parse(text);
    if (!doc) return std::move(doc).error();
    if (!doc->is_object()) return make_error(ErrorCode::ParseError, "a keymap must be a JSON object");
    const json::Value* bindings = nullptr;
    KeymapImport out;
    if (const json::Value* f = doc->find("format")) {
        if (f->as_string_or("") != "gamut.keymap")
            return make_error(ErrorCode::ParseError, std::format("'{}' is not a Gamut keymap", f->as_string_or("?")));
        if (const json::Value* v = doc->find("version"); v && v->as_number(0) > 1)
            return make_error(ErrorCode::VersionMismatch, "the keymap was written by a newer Gamut");
        bindings = doc->find("bindings");
        if (const json::Value* n = doc->find("name")) out.name = n->as_string_or("");
    } else if (const json::Value* prefs = doc->find("shortcuts")) {
        bindings = prefs; // studio_preferences.json
    }
    if (!bindings || !bindings->is_object())
        return make_error(ErrorCode::ParseError, "no \"bindings\" object (or \"shortcuts\" in studio_preferences.json)");
    json::Value accepted = json::Value::object();
    for (const auto& [id, value] : bindings->as_object()) {
        if (!shortcut_by_id(id)) {
            out.skipped.push_back(std::format("unknown command '{}'", id));
            continue;
        }
        if (!value.is_array() || value.size() > 2) {
            out.skipped.push_back(std::format("'{}': expected a list of up to two shortcuts", id));
            continue;
        }
        bool ok = true;
        for (std::size_t i = 0; i < value.size(); ++i) {
            const std::string chord = value[i].as_string_or("");
            if (!value[i].is_string() || (!chord.empty() && !parse_chord(chord))) {
                out.skipped.push_back(std::format("'{}': cannot read '{}'", id, value[i].is_string() ? chord : std::string("?")));
                ok = false;
                break;
            }
        }
        if (ok) accepted.set(id, value);
    }
    out.map.from_json(accepted);
    return out;
}

} // namespace gamut::editor
