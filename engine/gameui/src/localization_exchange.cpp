// SPDX-License-Identifier: Apache-2.0
#include "gamut/gameui/localization_exchange.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <set>
#include <unordered_set>

namespace gamut::gameui {

namespace {

constexpr std::string_view kBom = "\xEF\xBB\xBF";

bool needs_quotes(std::string_view s) {
    if (s.empty()) return false;
    if (s.front() == ' ' || s.back() == ' ' || s.front() == '\t' || s.back() == '\t') return true;
    return s.find_first_of(",;\t\"\r\n") != std::string_view::npos;
}

void append_field(std::string& out, std::string_view s) {
    if (!needs_quotes(s)) {
        out += s;
        return;
    }
    out += '"';
    for (char c : s) {
        if (c == '"') out += '"';
        out += c;
    }
    out += '"';
}

std::string lower(std::string_view s) {
    std::string r(s);
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

struct Row {
    std::vector<std::string> cells;
    std::vector<bool> quoted; // the cell was written in quotes ("" is an empty translation)
    std::size_t line{0};
};

// RFC 4180 records; quoted fields may hold separators and line breaks ("" is a quote).
Result<std::vector<Row>> split_records(std::string_view text, char sep) {
    std::vector<Row> rows;
    Row row;
    std::string field;
    std::size_t line = 1;
    row.line = 1;
    bool quoted = false, any = false, was_quoted = false;
    auto end_field = [&] {
        row.cells.push_back(std::move(field));
        row.quoted.push_back(was_quoted);
        field.clear();
        was_quoted = false;
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quoted) {
            if (c == '"') {
                if (i + 1 < text.size() && text[i + 1] == '"') {
                    field += '"';
                    ++i;
                } else {
                    quoted = false;
                }
            } else {
                if (c == '\n') ++line;
                field += c;
            }
            continue;
        }
        if (c == '"' && field.empty() && !was_quoted) {
            quoted = true;
            was_quoted = true;
            any = true;
        } else if (c == sep) {
            end_field();
            any = true;
        } else if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
            continue; // CRLF: the LF ends the record
        } else if (c == '\n') {
            if (any || !field.empty()) {
                end_field();
                rows.push_back(std::move(row));
            }
            row = Row{};
            field.clear();
            was_quoted = false;
            any = false;
            row.line = ++line;
        } else {
            field += c;
            any = true;
        }
    }
    if (quoted) return make_error(ErrorCode::ParseError, std::format("line {}: a quoted cell is not closed", row.line));
    if (any || !field.empty()) {
        end_field();
        rows.push_back(std::move(row));
    }
    return rows;
}

bool valid_key(std::string_view k) { return !k.empty() && k.front() != '.' && k.back() != '.'; }

} // namespace

bool valid_locale_code(std::string_view code) noexcept {
    return !code.empty() && code.size() <= 32 &&
           std::ranges::all_of(code, [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_'; });
}

StringsSheet sheet_from_tables(const std::vector<std::pair<std::string, const StringTable*>>& tables) {
    StringsSheet sheet;
    std::set<std::string> keys;
    for (const auto& [code, table] : tables) {
        sheet.locales.push_back(code);
        if (table)
            for (std::string& k : table->keys()) keys.insert(std::move(k));
    }
    sheet.keys.assign(keys.begin(), keys.end());
    sheet.cells.resize(sheet.keys.size());
    for (std::size_t r = 0; r < sheet.keys.size(); ++r) {
        sheet.cells[r].resize(tables.size());
        for (std::size_t c = 0; c < tables.size(); ++c)
            if (const StringTable* t = tables[c].second)
                if (const std::string* s = t->find(sheet.keys[r])) sheet.cells[r][c] = *s;
    }
    // Notes (ADR-1171): the first table with a note for the row, normally the source language.
    std::vector<std::string> notes(sheet.keys.size());
    bool any = false;
    for (std::size_t r = 0; r < sheet.keys.size(); ++r)
        for (const auto& [code, table] : tables)
            if (const std::string* n = table ? table->note(sheet.keys[r]) : nullptr; n && !n->empty()) {
                notes[r] = *n;
                any = true;
                break;
            }
    if (any) sheet.notes = std::move(notes);
    return sheet;
}

std::string_view sheet_note(const StringsSheet& sheet, std::size_t r) noexcept {
    return r < sheet.notes.size() ? std::string_view(sheet.notes[r]) : std::string_view{};
}

std::string write_strings_csv(const StringsSheet& sheet) {
    std::string out(kBom);
    out += "key";
    const bool notes = std::any_of(sheet.notes.begin(), sheet.notes.end(), [](const std::string& n) { return !n.empty(); });
    if (notes) out += ",note";
    for (const auto& l : sheet.locales) {
        out += ',';
        append_field(out, l);
    }
    out += "\r\n";
    for (std::size_t r = 0; r < sheet.keys.size(); ++r) {
        append_field(out, sheet.keys[r]);
        if (notes) {
            out += ',';
            append_field(out, sheet_note(sheet, r));
        }
        for (std::size_t c = 0; c < sheet.locales.size(); ++c) {
            out += ',';
            if (r < sheet.cells.size() && c < sheet.cells[r].size() && sheet.cells[r][c]) {
                // An empty translation must survive the trip: write it as "" so it is not "no cell".
                if (sheet.cells[r][c]->empty()) out += "\"\"";
                else append_field(out, *sheet.cells[r][c]);
            }
        }
        out += "\r\n";
    }
    return out;
}

Result<StringsSheet> parse_strings_csv(std::string_view text) {
    if (text.starts_with(kBom)) text.remove_prefix(kBom.size());
    const std::string_view header = text.substr(0, text.find('\n'));
    char sep = ',';
    if (header.find(',') == std::string_view::npos) {
        if (header.find(';') != std::string_view::npos) sep = ';';
        else if (header.find('\t') != std::string_view::npos) sep = '\t';
    }
    // Empty quoted cells ("") are a translation that is the empty string; plain empty cells are none.
    auto records = split_records(text, sep);
    if (!records) return std::move(records).error();
    if (records->empty()) return make_error(ErrorCode::ParseError, "the sheet is empty (expected a header row \"key,<locale>...\")");
    const Row& head = records->front();
    if (lower(head.cells.front()) != "key")
        return make_error(ErrorCode::ParseError, std::format("line {}: the first header cell must be \"key\"", head.line));
    StringsSheet sheet;
    std::unordered_set<std::string> seen_locales;
    std::vector<std::size_t> column; // head cell of each locale
    std::size_t note_col = 0;        // 0 = none (ADR-1171)
    for (std::size_t i = 1; i < head.cells.size(); ++i) {
        const std::string& code = head.cells[i];
        if (lower(code) == "note" && note_col == 0) {
            note_col = i;
            continue;
        }
        if (!valid_locale_code(code))
            return make_error(ErrorCode::ParseError, std::format("line {}: '{}' is not a locale code (letters, digits, '-' and '_')", head.line, code));
        if (!seen_locales.insert(code).second)
            return make_error(ErrorCode::ParseError, std::format("line {}: locale '{}' appears twice", head.line, code));
        sheet.locales.push_back(code);
        column.push_back(i);
    }
    std::unordered_set<std::string> seen_keys;
    for (std::size_t r = 1; r < records->size(); ++r) {
        const Row& row = (*records)[r];
        if (row.cells.front().empty()) continue;
        const std::string& key = row.cells.front();
        if (!valid_key(key)) return make_error(ErrorCode::ParseError, std::format("line {}: '{}' is not a valid key", row.line, key));
        if (row.cells.size() > head.cells.size()) {
            // Trailing empty cells (a spreadsheet's extra columns) are harmless.
            const bool trailing_empty = std::all_of(row.cells.begin() + static_cast<std::ptrdiff_t>(head.cells.size()), row.cells.end(),
                                                    [](const std::string& c) { return c.empty(); });
            if (!trailing_empty)
                return make_error(ErrorCode::ParseError,
                                  std::format("line {}: {} cells but the header has {}", row.line, row.cells.size(), head.cells.size()));
        }
        if (!seen_keys.insert(key).second)
            return make_error(ErrorCode::ParseError, std::format("line {}: key '{}' appears twice", row.line, key));
        sheet.keys.push_back(key);
        auto& cells = sheet.cells.emplace_back(sheet.locales.size());
        for (std::size_t c = 0; c < sheet.locales.size(); ++c) {
            const std::size_t i = column[c];
            if (i < row.cells.size() && (!row.cells[i].empty() || row.quoted[i])) cells[c] = row.cells[i];
        }
        if (note_col) {
            sheet.notes.resize(sheet.keys.size());
            if (note_col < row.cells.size()) sheet.notes.back() = row.cells[note_col];
        }
    }
    if (note_col) sheet.notes.resize(sheet.keys.size());
    return sheet;
}

Result<std::string> apply_strings_sheet(std::string_view table_json, const StringsSheet& sheet, std::string_view locale,
                                        SheetImport& report) {
    report = {};
    const auto col = std::find(sheet.locales.begin(), sheet.locales.end(), locale);
    if (col == sheet.locales.end()) return make_error(ErrorCode::InvalidArgument, std::format("the sheet has no '{}' column", locale));
    const std::size_t c = static_cast<std::size_t>(col - sheet.locales.begin());
    StringTable current;
    if (table_json.find_first_not_of(" \t\r\n") != std::string_view::npos) {
        auto parsed = StringTable::parse(table_json);
        if (!parsed) return std::move(parsed).error();
        current = std::move(*parsed);
    }
    std::vector<std::pair<std::string, std::optional<std::string>>> edits;
    for (std::size_t r = 0; r < sheet.keys.size(); ++r) {
        const auto& cell = sheet.cells[r][c];
        if (!cell) continue;
        const std::string* have = current.find(sheet.keys[r]);
        if (!have) ++report.added;
        else if (*have != *cell) ++report.changed;
        else {
            ++report.unchanged;
            continue;
        }
        edits.emplace_back(sheet.keys[r], *cell);
    }
    if (edits.empty() && table_json.find_first_not_of(" \t\r\n") != std::string_view::npos) return std::string(table_json);
    return set_table_strings(table_json, edits);
}

} // namespace gamut::gameui
