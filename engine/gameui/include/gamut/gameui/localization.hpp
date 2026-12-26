// SPDX-License-Identifier: Apache-2.0
// Gamut localization: per-locale string tables for UI text and scripts.
// - A table is `assets/localization/<locale>.vstrings`, JSON:
//     { "name": "Français", "strings": { "menu": { "start": "Commencer" }, "hud.score": "Score : {score}" } }
//   Nested objects flatten to dotted keys ("menu.start"). The file name (without extension) is the
//   locale code, e.g. "en", "fr", "pt-BR".
// - Lookups try the current locale, then the fallback locale (the project's "default_locale").
// - `{name}` in a string is a placeholder filled by format_text (scripts: loc.text(key, params));
//   `{{` and `}}` are literal braces.
// - Plurals (ADR-0286): a key whose value is an object of CLDR categories is a plural message,
//     "coins": { "=0": "No coins", "one": "{count} coin", "other": "{count} coins" }
//   find_plural(key, n) picks "=<n>" for an exact integer, then the locale's category
//   ("zero", "one", "two", "few", "many"; see plural.hpp), then "other", then the plain key.
// - Text is UTF-8. The runtime shapes and lays it out with gamut::text (HarfBuzz, Unicode bidi;
//   ADR-0224), so Bengali, Arabic and other complex or right-to-left scripts render correctly when
//   a font covers them (built in: Latin, Cyrillic, Greek, Bengali, Arabic).
#pragma once
#include "gamut/core/fs.hpp"
#include "gamut/core/result.hpp"
#include "gamut/gameui/plural.hpp"
#include "gamut/scene/scene.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gamut::gameui {

inline constexpr std::string_view kStringTableExtension = ".vstrings";
inline constexpr std::string_view kLocalizationFolder = "localization"; // under assets/
// Pseudo-localization (ADR-0561): the locale code of the generated test locale (the code Windows
// uses for its pseudo-locale). Its table is built from the fallback table, never read from disk.
inline constexpr std::string_view kPseudoLocale = "qps-ploc";

class StringTable {
public:
    // Parses a .vstrings document. Errors name the offending key.
    [[nodiscard]] static Result<StringTable> parse(std::string_view text);

    [[nodiscard]] const std::string* find(std::string_view key) const;
    [[nodiscard]] std::size_t size() const noexcept { return strings_.size(); }
    // The messages this table defines, sorted: plain keys as they are, and each plural key once
    // without its form suffix ("coins.one" + "coins.other" -> "coins"; ADR-0301).
    [[nodiscard]] std::vector<std::string> message_keys() const;
    // Every flattened key, plural forms included ("coins.one"), sorted.
    [[nodiscard]] std::vector<std::string> keys() const;
    // True when find(key) or a plural form of `key` ("key.other") exists in this table.
    [[nodiscard]] bool has_message(std::string_view key) const;
    [[nodiscard]] const std::string& display_name() const noexcept { return name_; }
    // Translator notes (ADR-1171): the optional top-level "notes" object maps flattened keys to
    // context for translators ({"notes": {"menu.start": "Title screen button, about 10 letters"}}).
    // note("coins.one") falls back to the note on "coins". Notes never show in the game.
    [[nodiscard]] const std::string* note(std::string_view key) const;
    [[nodiscard]] std::size_t note_count() const noexcept { return notes_.size(); }
    void set(std::string key, std::string value) { strings_[std::move(key)] = std::move(value); }
    // Every message pseudo-translated with pseudo_localize (plural forms included), named
    // "Pseudo (<display name>)". Used for kPseudoLocale.
    [[nodiscard]] StringTable pseudo_localized() const;

private:
    std::string name_;
    std::unordered_map<std::string, std::string> strings_;
    std::unordered_map<std::string, std::string> notes_;
};

// Replaces `{name}` placeholders with param(name); placeholders param() returns nullopt for are
// kept verbatim, so a missing parameter is visible instead of silently dropped.
[[nodiscard]] std::string format_text(std::string_view pattern,
                                      const std::function<std::optional<std::string>(std::string_view)>& param);

// Pseudo-translation of one message (ADR-0561), for finding layout and localization bugs without
// a translator: ASCII letters become accented look-alikes ("Start" -> "Šţåŕţ"), the text grows
// by about 30% with '~' padding, and the result is wrapped in "[" "]" so clipping and
// concatenated strings show. `{placeholders}` and `{{`/`}}` escapes are kept verbatim, other
// characters (including non-ASCII UTF-8) are copied. The accented letters are all in Latin-1 or
// Latin Extended-A, which the built-in fonts cover. An empty text stays empty.
[[nodiscard]] std::string pseudo_localize(std::string_view text);

// Editing .vstrings documents without losing their layout (ADR-0562, the Studio's String Tables
// window). Member order, nesting and "name" are kept, so a one-word change is a one-line diff.
// - set_table_string: sets `key` to `text`, or removes it when `text` is nullopt (empty parent
//   objects are removed too). An existing key is found whether it is nested ("menu": {"start"})
//   or dotted ("menu.start"); a new key goes into the deepest existing object on its path and
//   nests the rest, or stays dotted where part of the path is already a string.
// - An empty or whitespace-only document is treated as {"strings": {}}.
// Returns the new document text (pretty-printed, newline-terminated); errors for documents that
// StringTable::parse would reject at the top level, an empty key, or a key ending in '.'.
[[nodiscard]] Result<std::string> set_table_string(std::string_view table_json, std::string_view key,
                                                   const std::optional<std::string>& text);
// Several set_table_string edits applied in order with one parse and one write (CSV import,
// ADR-0566). An invalid key rejects the whole batch.
[[nodiscard]] Result<std::string> set_table_strings(std::string_view table_json,
                                                    std::span<const std::pair<std::string, std::optional<std::string>>> edits);
// Sets the translator note on `key` (ADR-1171), or removes it when `note` is nullopt or empty
// (an empty "notes" object is removed too). The rest of the document is kept as set_table_string does.
[[nodiscard]] Result<std::string> set_table_note(std::string_view table_json, std::string_view key,
                                                 const std::optional<std::string>& note);
// Renames `from` to `to` in one table (ADR-1172): the key itself and, when `from` is a plural
// message, each of its forms ("coins.one" -> "loot.one"), plus its own translator note. A table
// without `from` comes back unchanged. Errors when `to` is invalid, equals `from`, or the table
// already has `to` or a plural form of it.
[[nodiscard]] Result<std::string> rename_table_key(std::string_view table_json, std::string_view from, std::string_view to);
// A new, empty table document with display `name` (may be empty).
[[nodiscard]] std::string new_table_document(std::string_view name);

// Placeholder checks (ADR-1174), for `gamut check`. text_placeholders gives the `{name}`
// placeholders format_text would fill in `pattern`, sorted and unique ("{{" and "}}" are literal
// braces, and a '{' with no closing '}' is text).
[[nodiscard]] std::vector<std::string> text_placeholders(std::string_view pattern);
struct PlaceholderMismatch {
    std::string key;                  // message key ("coins" for a plural message)
    std::vector<std::string> missing; // in the source text but in no form of the translation
    std::vector<std::string> extra;   // in the translation but not the source: shown as typed
};
// Messages both tables define whose placeholders differ, in key order. A plural message is
// compared as the union of its forms' placeholders, so a form may spell a number out ("one").
[[nodiscard]] std::vector<PlaceholderMismatch> placeholder_mismatches(const StringTable& source, const StringTable& translation);

// Unused string keys (ADR-1169), for `gamut check`. Returns the `keys` (message keys, as
// StringTable::message_keys gives them) that no source in `sources` mentions, in their order.
// A source mentions a key when it holds the key as a quoted string ("menu.start" or 'menu.start',
// so scene JSON, Luau literals and dialogue files all count), or when it holds a quoted prefix
// ending in '.' or '_' that the key starts with ("item." for keys built as "item." .. id).
// `#id=key` (screenplay line ids) and bare keys passed in `used` also count.
[[nodiscard]] std::vector<std::string> unused_message_keys(std::span<const std::string> keys,
                                                           std::span<const std::string_view> sources,
                                                           std::span<const std::string> used = {});

class Localization {
public:
    explicit Localization(std::string fallback_locale = "en");

    // Loads every <assets_dir>/localization/*.vstrings (loose files or a mounted pack). Unreadable
    // or invalid files are skipped and listed in errors(). The current locale starts at the
    // fallback when it has a table, else at the first locale in name order.
    [[nodiscard]] static std::shared_ptr<Localization> load(const fs::Path& assets_dir, std::string fallback_locale);

    void add(std::string locale, StringTable table);
    // Adds (or rebuilds) the kPseudoLocale table from the fallback locale's table, or the first
    // table when the fallback has none. False when there is no table to translate. Plural lookups
    // in the pseudo locale use the fallback locale's plural rules.
    bool add_pseudo_locale();
    // False (and no change) when there is no table for `locale`.
    bool set_locale(std::string_view locale);
    [[nodiscard]] const std::string& locale() const noexcept { return current_; }
    [[nodiscard]] const std::string& fallback_locale() const noexcept { return fallback_; }
    [[nodiscard]] std::vector<std::string> locales() const;
    [[nodiscard]] const StringTable* table(std::string_view locale) const;
    // Current locale, then the fallback; nullptr when neither has the key.
    [[nodiscard]] const std::string* find(std::string_view key) const;
    // The plural form of `key` for `count` (see the header comment): the current locale with its
    // own plural rule, then the fallback locale with its rule; nullptr when neither has any form.
    [[nodiscard]] const std::string* find_plural(std::string_view key, double count) const;
    // The same with the ordinal categories (ADR-0294): "place.one" = "{count}st" and so on.
    [[nodiscard]] const std::string* find_plural(std::string_view key, double count, PluralType type) const;
    // A select message (ADR-1196), as ICU `select` for grammatical gender or any other choice:
    // `key.<choice>` ("pronoun.female"), then `key.other`, then `key`, each in the current locale
    // and then the fallback. Choices are game-defined words; nothing is built in.
    [[nodiscard]] const std::string* find_select(std::string_view key, std::string_view choice) const;
    // The form of `key` for the range start..end ("{start}-{end} days", ADR-1194): the CLDR range
    // category (plural_range_category), then "other", then the plain key; "=N" forms are skipped.
    [[nodiscard]] const std::string* find_plural_range(std::string_view key, double start, double end) const;
    // True when find(key) or find_plural(key, ...) can find something.
    [[nodiscard]] bool has(std::string_view key) const;
    // Increases whenever the current locale or a table changes.
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] const std::vector<std::string>& errors() const noexcept { return errors_; }

private:
    std::string fallback_;
    std::string current_;
    std::map<std::string, StringTable, std::less<>> tables_;
    std::vector<std::string> errors_;
    std::uint64_t revision_{0};
};

// Makes `loc` the scene's localization: UiText components with a `key` show its translation.
// Hosts (the script host in the player, editor play mode and `gamut simulate`) bind it to every
// scene they run. Passing nullptr unbinds.
void bind_localization(scene::Scene& scene, std::shared_ptr<Localization> loc);
[[nodiscard]] Localization* localization_of(scene::Scene& scene);

} // namespace gamut::gameui
