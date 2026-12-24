// SPDX-License-Identifier: Apache-2.0
// Static checks and completions for Luau scripts (ADR-0978). The Studio Script Editor runs
// these while you type: every syntax error the Luau parser finds (not only the first), plus
// warnings for mistakes the compiler accepts but that break a Gamut behaviour at run time:
// misspelt globals, scene-API members that do not exist, callbacks named almost like a real
// one, and locals that are never used. Pure functions of the source text, so they are unit
// tested without a window and reusable by `gamut check` and other tools.
#pragma once

#include <cstddef>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace gamut::script {

enum class DiagnosticSeverity : unsigned char { Error, Warning };

struct ScriptDiagnostic {
    DiagnosticSeverity severity{DiagnosticSeverity::Error};
    int line{1};       // 1-based
    int column{1};     // 1-based
    int end_column{0}; // 1-based, exclusive; 0 = to the end of the token
    std::string message;
};

// A function the script defines, for the editor's outline and "go to symbol".
struct ScriptSymbol {
    std::string name; // "Player:update", "spawn_enemy", "Player.speed" (fields assigned on the table)
    int line{1};
    bool function{true};
};

struct ScriptAnalysis {
    std::vector<ScriptDiagnostic> diagnostics; // sorted by line, then column
    std::vector<ScriptSymbol> symbols;         // in source order
    [[nodiscard]] std::size_t error_count() const noexcept;
    [[nodiscard]] std::size_t warning_count() const noexcept;
};

// `api` is the flattened script API (script::api_symbols(describe_api())): "scene.find",
// "print", "Entity:get", "Entity.position", "callback:update". An empty set disables the
// API-aware warnings (syntax errors and unused locals are still reported).
[[nodiscard]] ScriptAnalysis analyze_script(std::string_view source, const std::set<std::string>& api);

// What the editor offers while typing.
enum class CompletionKind : unsigned char { Keyword, Function, Method, Property, Library, Callback, Local };
struct Completion {
    std::string text;   // inserted text (the member name only after "scene." or "self.entity:")
    CompletionKind kind{CompletionKind::Local};
    std::string detail; // "scene.find", "Entity method", "keyword", ...
};
// Completions for the word being typed at the end of `line_before_cursor` (the current line up
// to the caret). After "lib." the members of an engine or standard library; after "x:" entity
// methods; after "function T:" callback names; otherwise keywords, globals, libraries and the
// names used in `source`. Case-insensitive prefix match, exact-case matches first, at most
// `limit` entries; empty when the caret is inside a comment or string or nothing matches.
[[nodiscard]] std::vector<Completion> complete_script(std::string_view source, std::string_view line_before_cursor,
                                                      const std::set<std::string>& api, std::size_t limit = 40);

// Levenshtein distance capped at `cap` + 1 (used for "did you mean" suggestions).
[[nodiscard]] std::size_t edit_distance(std::string_view a, std::string_view b, std::size_t cap = 3) noexcept;

// The Luau keywords and the standard globals and libraries Gamut scripts may use.
[[nodiscard]] const std::vector<std::string_view>& luau_keywords() noexcept;
[[nodiscard]] const std::vector<std::string_view>& luau_builtin_globals() noexcept;

} // namespace gamut::script
