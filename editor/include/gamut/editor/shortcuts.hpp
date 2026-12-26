// SPDX-License-Identifier: Apache-2.0
// Studio keyboard shortcuts (ADR-0582): the bindable actions, their default chords and
// the user's overrides, saved in studio_preferences.json. Pure and ImGui-free so it is unit
// tested on its own; Studio maps key names to ImGui keys when it checks for presses.
#pragma once

#include "gamut/core/json.hpp"
#include "gamut/core/result.hpp"

#include <span>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gamut::editor {

enum class ShortcutAction : std::uint8_t {
    CommandPalette,
    PlayStop,
    StepFrame,
    Save,
    Undo,
    Redo,
    Duplicate,
    Delete,
    FrameSelected,
    DropToFloor,
    HideSelected,
    ShowAllHidden,
    GizmoMove,
    GizmoRotate,
    GizmoScale,
    GizmoSpace,
    ZoomIn,
    ZoomOut,
    ZoomReset,
    Help,
    FindInFiles,
    GroupSelected,
    RenameSelected, // ADR-1242
    HideUnselected, // ADR-1245
    SelectAll,      // ADR-1246
    InvertSelection,
    SelectSimilar,
    Copy, // ADR-1247
    Cut,
    Paste,
    MoveToView, // ADR-1248
    AlignWithView,
    SelectParent, // ADR-1249
    SelectChildren,
    ResetTransform,
    FrameAll, // ADR-1250
    SelectionBack, // ADR-1253
    SelectionForward,
    Count
};

// A key with modifiers. `key` is an ImGui key name ("A", "F1", "Delete", "Equal", "Keypad+"...);
// empty means unbound.
struct KeyChord {
    std::string key;
    bool ctrl{false}, shift{false}, alt{false};
    [[nodiscard]] bool empty() const noexcept { return key.empty(); }
    friend bool operator==(const KeyChord&, const KeyChord&) = default;
};
// "Ctrl+Shift+P"; "Ctrl+=" for Equal; "" when unbound.
[[nodiscard]] std::string format_chord(const KeyChord& c);
// Inverse of format_chord, case-insensitive for modifiers ("ctrl+s", "Shift+Alt+F5"). Accepts
// "=", "-", "+" and the ImGui names. nullopt for text that is not a chord.
[[nodiscard]] std::optional<KeyChord> parse_chord(std::string_view text);

struct ShortcutInfo {
    ShortcutAction action;
    const char* id;       // stable, saved in preferences: "undo", "gizmo.move"
    const char* label;    // "Undo"
    const char* category; // "Edit", "Play", "Gizmo", "View"
    const char* primary;  // default chords (format_chord text); "" for none
    const char* secondary;
};
[[nodiscard]] const ShortcutInfo& shortcut_info(ShortcutAction a) noexcept;
[[nodiscard]] std::optional<ShortcutAction> shortcut_by_id(std::string_view id) noexcept;

// Two chords per action (for example Ctrl+Y and Ctrl+Shift+Z for Redo).
class ShortcutMap {
public:
    ShortcutMap(); // defaults
    [[nodiscard]] const std::array<KeyChord, 2>& bindings(ShortcutAction a) const noexcept {
        return bindings_[static_cast<std::size_t>(a)];
    }
    void set(ShortcutAction a, std::size_t slot, KeyChord chord);
    void reset(ShortcutAction a);
    void reset_all();
    [[nodiscard]] bool is_default(ShortcutAction a) const;
    // The text the menus and command palette show next to an action: its first chord.
    [[nodiscard]] std::string label(ShortcutAction a) const;
    // Every action bound to `chord` (one entry when there is no conflict).
    [[nodiscard]] std::vector<ShortcutAction> actions_for(const KeyChord& chord) const;
    // Actions that share at least one chord with another action, ascending.
    [[nodiscard]] std::vector<ShortcutAction> conflicts() const;
    // Binds `chord` to (a, slot) and clears it from every other action (ADR-1180). Returns the
    // actions it was taken from.
    std::vector<ShortcutAction> assign_exclusive(ShortcutAction a, std::size_t slot, const KeyChord& chord);

    // Only the actions that differ from the defaults: {"undo": ["Ctrl+Z", ""], ...}.
    [[nodiscard]] json::Value to_json() const;
    // Unknown ids and unparsable chords are skipped; missing actions keep their defaults.
    void from_json(const json::Value& v);

private:
    std::array<std::array<KeyChord, 2>, static_cast<std::size_t>(ShortcutAction::Count)> bindings_;
};

// Help text for the current keys (ADR-1178): one action gives "Ctrl+Shift+P or F1", several give
// their first chords joined by " / " ("W / E / R"); an unbound action shows "(none)".
[[nodiscard]] std::string shortcut_keys_text(const ShortcutMap& map, std::span<const ShortcutAction> actions);

// Guide, Help and lesson prose is written with the default chords; this rewrites each default
// chord that has a modifier or is an F key ("Ctrl+S", "F2") to the user's current one (ADR-1179).
// Plain letters and words ("F", "Delete") are left alone, as they also occur as ordinary text.
[[nodiscard]] std::string with_current_keys(std::string_view text, const ShortcutMap& map);

// Keymap files and presets (ADR-1177). A keymap file lists every action:
// {"format": "gamut.keymap", "version": 1, "name": "...", "bindings": {"undo": ["Ctrl+Z", ""], ...}}.
struct KeymapPreset {
    const char* id;          // "gamut", "blender", "unity", "unreal", "godot"
    const char* name;        // "Blender"
    const char* description;
};
[[nodiscard]] std::span<const KeymapPreset> keymap_presets() noexcept;
// The defaults with the preset's changes; nullopt for an unknown id.
[[nodiscard]] std::optional<ShortcutMap> keymap_preset(std::string_view id);
[[nodiscard]] std::string keymap_to_text(const ShortcutMap& map, std::string_view name);
struct KeymapImport {
    ShortcutMap map;
    std::string name;
    std::vector<std::string> skipped; // "unknown command 'x'", "'undo': cannot read 'Ctrl+'"
};
// Reads a keymap file, or the "shortcuts" object of studio_preferences.json. Actions the file
// does not list keep their defaults; unknown actions and unreadable chords are skipped and named.
[[nodiscard]] Result<KeymapImport> keymap_from_text(std::string_view text);

} // namespace gamut::editor
