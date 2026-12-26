// SPDX-License-Identifier: Apache-2.0
// Engine glossary (Studio 3): what Unity, Unreal and Godot call each Studio tool, so someone
// arriving from another engine can type the word they know ("Details", "Outliner", "Content
// Browser", "Blueprint", "FileSystem") into the command search and land on the Gamut tool, and
// so tooltips can say "called Details in Unreal" for the engine the user picked in Preferences.
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace gamut::editor {

enum class OtherEngine : std::uint8_t { None, Unity, Unreal, Godot, Count };
[[nodiscard]] const char* other_engine_name(OtherEngine e) noexcept;      // "Unity", "Unreal", "Godot", "None"
[[nodiscard]] bool parse_other_engine(std::string_view s, OtherEngine& out) noexcept; // case-insensitive

struct GlossaryEntry {
    const char* gamut;   // the Studio's word: "Inspector"
    const char* command; // exact command-palette name that opens it, or nullptr for concepts
    const char* unity;   // nullptr when the engine has no equivalent
    const char* unreal;
    const char* godot;
};

[[nodiscard]] std::span<const GlossaryEntry> glossary() noexcept;
// The other engine's word for the Studio term `gamut` (exact, case-insensitive), or nullptr.
[[nodiscard]] const char* glossary_term(std::string_view gamut, OtherEngine engine) noexcept;
[[nodiscard]] const char* glossary_term(const GlossaryEntry& entry, OtherEngine engine) noexcept;

} // namespace gamut::editor
