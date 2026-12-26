// SPDX-License-Identifier: Apache-2.0
// Static checks and completions for Luau scripts (ADR-0978). The Studio Script Editor runs
// these while you type: every syntax error the Luau parser finds (not only the first), plus
// warnings for mistakes the compiler accepts but that break a Gamut behaviour at run time:
// misspelt globals, scene-API members that do not exist, callbacks named almost like a real
// one, and locals that are never used. Pure functions of the source text, so they are unit
// tested without a window and reusable by `gamut check` and other tools.
#pragma once

#include "gamut/core/result.hpp"

#include <cstddef>
#include <optional>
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
    bool deprecated{false}; // names a deprecated API symbol (ADR-1187); `gamut check` reports these (ADR-1192)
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

// Symbol navigation (ADR-1149): go to definition, find references and rename, within one script.
// A range is on one line: 1-based line and columns, end exclusive, in UTF-8 bytes.
struct SourceRange {
    int line{1};
    int column{1};
    int end_column{1};
    friend bool operator==(const SourceRange&, const SourceRange&) = default;
};
enum class SymbolScope : unsigned char {
    None,   // nothing navigable under the cursor (a keyword, number, comment or blank)
    Local,  // a local, parameter or loop variable: resolved exactly, shadowing respected
    Global, // a global function or variable defined or used in this script
    Member, // `x.name` or `x:name`: matched by member name across the script
};
struct SymbolInfo {
    std::string name;
    SymbolScope scope{SymbolScope::None};
    std::optional<SourceRange> definition; // where it is declared or first assigned in this script
    std::vector<SourceRange> references;   // every occurrence, the definition included, in order
    std::string require_path;              // the string when the cursor is in require("...")
};
// The symbol at 1-based `line` and `column` (a column just past the last character of a name
// still counts, like a caret at its end). Parses with the Luau parser; a script with syntax
// errors is still navigable where the parser recovered.
[[nodiscard]] SymbolInfo symbol_at(std::string_view source, int line, int column);
// Renames the local or global at `line`/`column` everywhere in the script. Members are not
// renamed (another script may use them), nor engine globals; the new name must be an identifier
// that is not a keyword.
[[nodiscard]] Result<std::string> rename_symbol(std::string_view source, int line, int column, std::string_view new_name);

// Hover documentation and signature help (ADR-1150). Entries are the `- \`symbol...\`: text`
// lines of docs/SCRIPT_REFERENCE.md, embedded at build time; check_docs keeps that page in step
// with the API snapshot, so every engine function has one.
struct ApiDoc {
    std::string symbol;    // "scene.find", "entity:get", "entity.position", "M:update", "require"
    std::string signature; // the code span, for example "scene.find(name) -> Entity?"
    std::string text;      // the description after the colon (may be empty)
};
// The embedded reference page as Markdown.
[[nodiscard]] std::string_view script_reference_markdown() noexcept;
// Every entry of the reference, in page order.
[[nodiscard]] const std::vector<ApiDoc>& api_docs();
// The entry for `symbol`, or nullptr.
[[nodiscard]] const ApiDoc* find_api_doc(std::string_view symbol);
// The entry for the name under 1-based byte `column` of `line_text`: `scene.find` resolves the
// library member, `x:get` an Entity (then Bridge) method, an unknown `x.position` an Entity
// property, `function M:update` a callback and a bare name a global.
[[nodiscard]] const ApiDoc* api_doc_at(std::string_view line_text, int column);
struct SignatureHelp {
    const ApiDoc* doc = nullptr;
    int argument = 0;           // 0-based index of the argument the caret is in
    std::string_view parameter; // that argument's name in the signature (may be empty)
};
// The innermost unclosed call of an engine function before 1-based byte `column` of
// `line_text` (calls spanning lines are not followed), with the active argument.
[[nodiscard]] SignatureHelp signature_help_at(std::string_view line_text, int column);

// Levenshtein distance capped at `cap` + 1 (used for "did you mean" suggestions).
[[nodiscard]] std::size_t edit_distance(std::string_view a, std::string_view b, std::size_t cap = 3) noexcept;

// The Luau keywords and the standard globals and libraries Gamut scripts may use.
[[nodiscard]] const std::vector<std::string_view>& luau_keywords() noexcept;
[[nodiscard]] const std::vector<std::string_view>& luau_builtin_globals() noexcept;

} // namespace gamut::script
