// SPDX-License-Identifier: Apache-2.0
// VICTUS localization: per-locale string tables for UI text and scripts.
// - A table is `assets/localization/<locale>.vstrings`, JSON:
//     { "name": "Français", "strings": { "menu": { "start": "Commencer" }, "hud.score": "Score : {score}" } }
//   Nested objects flatten to dotted keys ("menu.start"). The file name (without extension) is the
//   locale code, e.g. "en", "fr", "pt-BR".
// - Lookups try the current locale, then the fallback locale (the project's "default_locale").
// - `{name}` in a string is a placeholder filled by format_text (scripts: loc.text(key, params));
//   `{{` and `}}` are literal braces.
// - Plural forms (ADR-0272): an entry whose value is an object holding only CLDR plural category
//   names and "other" is also a plural entry:
//     "hud.coins": { "one": "{count} coin", "other": "{count} coins" }
//   loc.plural / Localization::find_plural pick the form for a count with the locale's CLDR
//   cardinal rules (plural_category). The object still flattens to "hud.coins.one" and
//   "hud.coins.other", as such objects always did, so older lookups keep working.
// - Text is UTF-8. The runtime shapes and lays it out with victus::text (HarfBuzz, Unicode bidi;
//   ADR-0224), so Bengali, Arabic and other complex or right-to-left scripts render correctly when
//   a font covers them (built in: Latin, Cyrillic, Greek, Bengali, Arabic).
#pragma once
#include "victus/core/fs.hpp"
#include "victus/core/result.hpp"
#include "victus/scene/scene.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace victus::gameui {

inline constexpr std::string_view kStringTableExtension = ".vstrings";
inline constexpr std::string_view kLocalizationFolder = "localization"; // under assets/

// CLDR plural categories (https://cldr.unicode.org/index/cldr-spec/plural-rules), in CLDR order.
enum class PluralCategory : std::uint8_t { Zero, One, Two, Few, Many, Other };
inline constexpr std::size_t kPluralCategoryCount = 6;
[[nodiscard]] std::string_view to_string(PluralCategory c) noexcept; // "zero", "one", ... "other"
[[nodiscard]] std::optional<PluralCategory> parse_plural_category(std::string_view name) noexcept;

// The CLDR cardinal category of `n` in `locale` ("pt-BR" uses "pt-BR" rules if listed, else
// "pt"). Locales without rules (and ja, zh, ko, ...) always give Other. Decimal counts use the
// visible fraction digits of the shortest form of `n` (1.5 has v = 1). Data: plural_rules().
[[nodiscard]] PluralCategory plural_category(std::string_view locale, double n);
// Categories `locale` distinguishes, in CLDR order; always ends with Other.
[[nodiscard]] std::vector<PluralCategory> plural_categories(std::string_view locale);
// True when the built-in table has rules for `locale` or its language.
[[nodiscard]] bool has_plural_rules(std::string_view locale);
// The built-in table: per locale, one CLDR rule string per category other than Other
// (cardinal rules from CLDR 44 plurals.xml, e.g. ru few = "v = 0 and i % 10 = 2..4 and i % 100 != 12..14").
struct PluralRuleSet {
    std::string_view locales; // space-separated codes sharing the rules
    std::array<std::string_view, kPluralCategoryCount - 1> rules; // zero, one, two, few, many ("" = unused)
};
[[nodiscard]] const std::vector<PluralRuleSet>& plural_rules();
// Evaluates one CLDR rule string ("i = 1 and v = 0") for `n`. Malformed rules are false.
[[nodiscard]] bool plural_rule_matches(std::string_view rule, double n);
// `n` as {count} shows it: integers without a fraction ("3"), others in shortest form ("1.5").
[[nodiscard]] std::string format_count(double n);

// The forms of one plural entry; unset categories are empty optionals.
struct PluralForms {
    std::array<std::optional<std::string>, kPluralCategoryCount> forms;
    [[nodiscard]] const std::string* get(PluralCategory c) const noexcept {
        const auto& f = forms[static_cast<std::size_t>(c)];
        return f ? &*f : nullptr;
    }
};

class StringTable {
public:
    // Parses a .vstrings document. Errors name the offending key.
    [[nodiscard]] static Result<StringTable> parse(std::string_view text);

    [[nodiscard]] const std::string* find(std::string_view key) const;
    [[nodiscard]] std::size_t size() const noexcept { return strings_.size(); }
    [[nodiscard]] const std::string& display_name() const noexcept { return name_; }
    void set(std::string key, std::string value) { strings_[std::move(key)] = std::move(value); }
    // The plural entry `key` (see the header comment), or nullptr.
    [[nodiscard]] const PluralForms* find_plural(std::string_view key) const;
    void set_plural(std::string key, PluralForms forms) { plurals_[std::move(key)] = std::move(forms); }
    // Every flattened key, sorted (plural entries add their own key besides "<key>.<category>").
    [[nodiscard]] std::vector<std::string> keys() const;
    [[nodiscard]] std::vector<std::string> plural_keys() const;

private:
    std::string name_;
    std::unordered_map<std::string, std::string> strings_;
    std::unordered_map<std::string, PluralForms> plurals_;
};

// Replaces `{name}` placeholders with param(name); placeholders param() returns nullopt for are
// kept verbatim, so a missing parameter is visible instead of silently dropped.
[[nodiscard]] std::string format_text(std::string_view pattern,
                                      const std::function<std::optional<std::string>(std::string_view)>& param);

class Localization {
public:
    explicit Localization(std::string fallback_locale = "en");

    // Loads every <assets_dir>/localization/*.vstrings (loose files or a mounted pack). Unreadable
    // or invalid files are skipped and listed in errors(). The current locale starts at the
    // fallback when it has a table, else at the first locale in name order.
    [[nodiscard]] static std::shared_ptr<Localization> load(const fs::Path& assets_dir, std::string fallback_locale);

    void add(std::string locale, StringTable table);
    // False (and no change) when there is no table for `locale`.
    bool set_locale(std::string_view locale);
    [[nodiscard]] const std::string& locale() const noexcept { return current_; }
    [[nodiscard]] const std::string& fallback_locale() const noexcept { return fallback_; }
    [[nodiscard]] std::vector<std::string> locales() const;
    [[nodiscard]] const StringTable* table(std::string_view locale) const;
    // Current locale, then the fallback; nullptr when neither has the key.
    [[nodiscard]] const std::string* find(std::string_view key) const;
    // The pattern for `key` and count `n`: the current locale's form for its category, then its
    // "other" form, then the same in the fallback locale (with the fallback's rules), then a
    // plain string under `key` (find). nullptr when none exists.
    [[nodiscard]] const std::string* find_plural(std::string_view key, double n) const;
    // True when the current or the fallback locale has plural forms for `key`.
    [[nodiscard]] bool has_plural(std::string_view key) const;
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
// Hosts (the script host in the player, editor play mode and `victus simulate`) bind it to every
// scene they run. Passing nullptr unbinds.
void bind_localization(scene::Scene& scene, std::shared_ptr<Localization> loc);
[[nodiscard]] Localization* localization_of(scene::Scene& scene);

// Plural entries that lack a category their locale uses ("other" is required everywhere), for
// `victus check`. One line per entry: "localization/ru.vstrings: 'hud.coins' has no 'few' form
// (ru uses one, few, many, other)".
[[nodiscard]] std::vector<std::string> missing_plural_forms(const Localization& loc);

} // namespace victus::gameui
