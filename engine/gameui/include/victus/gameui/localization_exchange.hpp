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
#include "victus/core/result.hpp"
#include "victus/gameui/localization.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace victus::gameui {

struct StringsSheet {
    std::vector<std::string> locales;                            // column order
    std::vector<std::string> keys;                               // row order
    std::vector<std::vector<std::optional<std::string>>> cells;  // [row][column]; nullopt = empty
};

// The sheet of `tables` (locale code, table) in the given column order; keys are the sorted union.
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

// Locale codes as file names allow: 1-32 of [A-Za-z0-9_-].
[[nodiscard]] bool valid_locale_code(std::string_view code) noexcept;

} // namespace victus::gameui
