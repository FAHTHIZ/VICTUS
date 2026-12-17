// SPDX-License-Identifier: Apache-2.0
// Localization string extraction (ADR-0272): the library behind `victus strings extract`.
//
// It collects the localization keys a project uses and compares them with the base locale's
// string table (assets/localization/<default_locale>.vstrings):
//   - scenes (scenes/**/*.vscene) and prefabs (assets/**/*.vprefab): every UiText component with
//     a non-empty "key" (its "text" becomes the suggested base string);
//   - Luau scripts (assets/**/*.luau): loc.text / loc.plural / loc.has calls and
//     entity:set_text_key calls whose first argument is a string literal;
//   - visual scripts (assets/**/*.vgraph): compiled to Luau and scanned the same way.
// Calls whose key is not a single literal (a variable, a concatenation) are listed as dynamic;
// they make the "unused" list uncertain, because such a call may use any key.
#pragma once
#include "victus/core/fs.hpp"
#include "victus/core/result.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace victus::script {

// One place that uses a key. `file` is project-relative ("scenes/main.vscene",
// "assets/scripts/hud.luau"); `line` is 1-based (0 for scene and prefab entries).
struct StringUse {
    std::string key;
    std::string file;
    std::uint32_t line{0};
    bool plural{false};       // loc.plural, or a UiText whose key has plural forms in the base table
    std::string default_text; // UiText "text"; empty for script uses
};

// A call whose key argument is not a single string literal.
struct DynamicUse {
    std::string file;
    std::uint32_t line{0};
    std::string call; // "loc.text", "loc.plural", "loc.has" or "set_text_key"
};

struct StringReport {
    std::string base_locale;
    std::string table_path; // project-relative path of the base table
    bool table_exists{false};
    std::vector<StringUse> uses;       // sorted by key, then file and line
    std::vector<DynamicUse> dynamic;   // sorted by file and line
    std::vector<std::string> missing;  // used keys the base table lacks (sorted, unique)
    std::vector<std::string> unused;   // base table keys no literal use names (sorted)
    // Keys passed to loc.plural whose base entry is a plain string (no plural forms).
    std::vector<std::string> not_plural;
    // "path: message" for files that could not be read or parsed (scanning continues).
    std::vector<std::string> errors;

    // True when no key is missing and every file could be read.
    [[nodiscard]] bool clean() const noexcept { return missing.empty() && not_plural.empty() && errors.empty(); }
};

// The keys a Luau chunk uses (file and line filled in; `plural` set for loc.plural).
void scan_luau_strings(std::string_view source, std::string_view file, std::vector<StringUse>& uses,
                       std::vector<DynamicUse>& dynamic);

// Scans the project at `root` against `base_locale`'s table. Fails only when `root` is not a
// directory; unreadable files are reported in StringReport::errors.
[[nodiscard]] Result<StringReport> extract_strings(const fs::Path& root, std::string_view base_locale);

// Adds report.missing to the base table (created when absent): plain keys as "key": "<text>" with
// the first UiText default text (or the key itself), plural keys as an object with one entry per
// plural category of the base locale. Existing entries and their order are kept. Returns the
// number of keys added.
[[nodiscard]] Result<std::size_t> write_missing_strings(const fs::Path& root, const StringReport& report);

} // namespace victus::script
