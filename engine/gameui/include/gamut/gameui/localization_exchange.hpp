// SPDX-License-Identifier: Apache-2.0
#pragma once
// Spreadsheet exchange for string tables (ADR-0566): every key of every locale as one CSV sheet
// (RFC 4180) that translators open in Excel, LibreOffice or Google Sheets and send back.
// - Export: a header row "key,<locale>,<locale>..." then one row per flattened key (plural forms
//   are their own rows, "coins.one"), keys sorted. UTF-8 with a byte-order mark (so Excel does not
//   read it as ANSI), CRLF rows; fields with a comma, quote, line break or edge space are quoted.
// - Import: comma, semicolon (Excel in many European locales) or tab separated, detected from the
//   header; BOM optional; LF or CRLF. An empty cell means "no translation" and never deletes an
//   existing string, so a partial sheet is safe to import. Text is kept exactly (no trimming).
#include "gamut/core/result.hpp"
#include "gamut/gameui/localization.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gamut::gameui {

struct StringsSheet {
    std::vector<std::string> locales;                            // column order
    std::vector<std::string> keys;                               // row order
    std::vector<std::vector<std::optional<std::string>>> cells;  // [row][column]; nullopt = empty
    std::size_t skipped{0}; // PO / XLIFF entries read but not imported (fuzzy, needs translation)
    // Translator notes per row (ADR-1171); empty, or as many as `keys` ("" = no note). Written as
    // a CSV "note" column after "key", PO "#." comments and XLIFF <note>, and read back from them.
    // apply_strings_sheet never changes a table's notes: they belong to the source table.
    std::vector<std::string> notes;
};
// The note of row `r`, or "".
[[nodiscard]] std::string_view sheet_note(const StringsSheet& sheet, std::size_t r) noexcept;

// The sheet of `tables` (locale code, table) in the given column order; keys are the sorted union.
// A row's note is the first table's (in column order) that has one for the key.
[[nodiscard]] StringsSheet sheet_from_tables(const std::vector<std::pair<std::string, const StringTable*>>& tables);

[[nodiscard]] std::string write_strings_csv(const StringsSheet& sheet);

// Errors name the line: a header that does not start with "key", an invalid or repeated locale
// code, a repeated or invalid key, a row with more cells than the header, an unterminated quote.
// Rows whose key cell is empty are skipped (blank lines, notes under the table).
[[nodiscard]] Result<StringsSheet> parse_strings_csv(std::string_view text);

struct SheetImport {
    std::size_t added{0};     // keys the table did not have
    std::size_t changed{0};   // keys with different text
    std::size_t unchanged{0}; // keys with the same text
};

// Applies column `locale` of `sheet` to a .vstrings document (empty text = a new table) and returns
// the new document; `report` counts what changed. A document with no changes is returned as is.
[[nodiscard]] Result<std::string> apply_strings_sheet(std::string_view table_json, const StringsSheet& sheet,
                                                      std::string_view locale, SheetImport& report);

// Translation-tool exchange (ADR-1002): one file per target language, the form Poedit, Weblate,
// Crowdin, Lokalise, memoQ and Trados read. Both carry the key (PO msgctxt, XLIFF unit id), the
// source-language text for the translator and the translation.
// - gettext PO: header entry with "Language:" and UTF-8 charset; one entry per flattened key,
//   msgctxt = key, msgid = source text (the key itself, with a "#." note, when the source table
//   lacks it), msgstr = translation (empty = untranslated). An empty target writes a .pot template.
//   Import: msgctxt is the key (an entry without one is an error), empty msgstr and "#, fuzzy"
//   entries are not imported (counted in `skipped`) and "#~" obsolete entries are ignored.
//   Plural messages ("coins.one", "coins.other") are written as one msgid_plural entry with a
//   Plural-Forms header when the target language's gettext formula agrees with CLDR for 0..1000
//   (ADR-1181); otherwise, and in .pot templates, each form is its own key. Plural entries
//   from other tools (msgctxt = key, msgid_plural, msgstr[0..5]; ADR-1170) import as those keys:
//   the header's Plural-Forms formula is evaluated for the counts 0..1000 and each msgstr[i]
//   takes the CLDR category (plural.hpp) most of its counts have in the target language. A form
//   no category claims is skipped, and the last form also fills "other" when no form maps to it.
//   Without Plural-Forms the language's categories are taken in CLDR order, and the number of
//   forms must match.
// - XLIFF 1.2 (written) and 1.2 or 2.0 (read): trans-unit / unit id = key, <source>, <target>.
//   Targets in state "new" / "needs-translation" (1.2) or "initial" (2.0) are skipped. Inline
//   markup (<g>, <mrk>, <pc>) contributes its text; placeholders without text add nothing. DOCTYPE
//   declarations are refused (no entity expansion).
// Parsed sheets hold one column: `locale` when given, else the file's language (PO "Language:",
// XLIFF target-language / trgLang).
[[nodiscard]] std::string write_strings_po(const StringsSheet& sheet, std::string_view source_locale, std::string_view target_locale);
[[nodiscard]] Result<StringsSheet> parse_strings_po(std::string_view text, std::string_view locale = {});
[[nodiscard]] std::string write_strings_xliff(const StringsSheet& sheet, std::string_view source_locale, std::string_view target_locale);
[[nodiscard]] Result<StringsSheet> parse_strings_xliff(std::string_view text, std::string_view locale = {});

enum class ExchangeFormat { Csv, Po, Xliff };
// From a file name: .csv / .tsv / .txt, .po / .pot, .xlf / .xliff (any case); nullopt otherwise.
[[nodiscard]] std::optional<ExchangeFormat> exchange_format_for(std::string_view file_name);
// Parses `text` in `format` (`locale` as for the PO / XLIFF parsers; ignored for CSV).
[[nodiscard]] Result<StringsSheet> parse_strings_exchange(ExchangeFormat format, std::string_view text, std::string_view locale = {});

// Locale codes as file names allow: 1-32 of [A-Za-z0-9_-].
[[nodiscard]] bool valid_locale_code(std::string_view code) noexcept;

} // namespace gamut::gameui
