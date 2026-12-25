// SPDX-License-Identifier: Apache-2.0
// Data tables (ADR-1153): CSV with typed columns, keyed by the first column.
#include "gamut/gameplay/data_table.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <system_error>

namespace gamut::gameplay {

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

std::optional<std::int64_t> to_int(std::string_view s) {
    if (!s.empty() && s.front() == '+') s.remove_prefix(1);
    std::int64_t v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || end != s.data() + s.size() || s.empty()) return std::nullopt;
    return v;
}

std::optional<double> to_number(std::string_view s) {
    if (!s.empty() && s.front() == '+') s.remove_prefix(1);
    double v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || end != s.data() + s.size() || s.empty() || !std::isfinite(v)) return std::nullopt;
    return v;
}

std::optional<bool> to_bool(std::string_view s) {
    const std::string l = lower(s);
    if (l == "true" || l == "1" || l == "yes") return true;
    if (l == "false" || l == "0" || l == "no") return false;
    return std::nullopt;
}

bool needs_quotes(std::string_view s) {
    if (s.empty()) return false;
    if (s.front() == ' ' || s.back() == ' ') return true;
    return s.find_first_of(",\"\r\n") != std::string_view::npos;
}

void append_cell(std::string& out, std::string_view s) {
    if (!needs_quotes(s)) {
        out += s;
        return;
    }
    out += '"';
    for (const char c : s) {
        if (c == '"') out += '"';
        out += c;
    }
    out += '"';
}

} // namespace

const char* to_string(DataType type) noexcept {
    switch (type) {
    case DataType::String: return "string";
    case DataType::Int: return "int";
    case DataType::Number: return "number";
    case DataType::Bool: return "bool";
    case DataType::Asset: return "asset";
    }
    return "string";
}

std::optional<DataType> parse_data_type(std::string_view name) noexcept {
    for (const DataType t : {DataType::String, DataType::Int, DataType::Number, DataType::Bool, DataType::Asset})
        if (name == to_string(t)) return t;
    if (name == "float") return DataType::Number;
    if (name == "integer") return DataType::Int;
    if (name == "boolean") return DataType::Bool;
    return std::nullopt;
}

bool is_data_column_name(std::string_view name) noexcept {
    if (name.empty()) return false;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const char c = name[i];
        const bool alpha = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
        const bool digit = c >= '0' && c <= '9';
        if (!(alpha || (i > 0 && digit))) return false;
    }
    return true;
}

Status check_data_cell(DataType type, std::string_view text) {
    if (text.empty()) return {};
    switch (type) {
    case DataType::String: return {};
    case DataType::Int:
        if (!to_int(text)) return make_error(ErrorCode::InvalidArgument, std::format("expects a whole number, got '{}'", text));
        return {};
    case DataType::Number:
        if (!to_number(text)) return make_error(ErrorCode::InvalidArgument, std::format("expects a number, got '{}'", text));
        return {};
    case DataType::Bool:
        if (!to_bool(text)) return make_error(ErrorCode::InvalidArgument, std::format("expects true or false, got '{}'", text));
        return {};
    case DataType::Asset:
        if (text.front() == '/' || text.find('\\') != std::string_view::npos || text.find(':') != std::string_view::npos ||
            text.front() == ' ' || text.back() == ' ' || text == ".." || text.starts_with("../") || text.find("/../") != std::string_view::npos ||
            text.ends_with("/.."))
            return make_error(ErrorCode::InvalidArgument, std::format("expects an asset path under assets/ such as textures/icon.png, got '{}'", text));
        return {};
    }
    return {};
}

DataValue data_value(DataType type, std::string_view text) {
    switch (type) {
    case DataType::String:
    case DataType::Asset: return std::string(text);
    case DataType::Int: return to_int(text).value_or(0);
    case DataType::Number: return to_number(text).value_or(0.0);
    case DataType::Bool: return to_bool(text).value_or(false);
    }
    return std::string(text);
}

std::size_t DataTable::column(std::string_view name) const noexcept {
    for (std::size_t i = 0; i < columns.size(); ++i)
        if (columns[i].name == name) return i;
    return npos;
}

void DataTable::reindex() {
    index_.clear();
    index_.reserve(rows.size());
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (!rows[i].cells.empty()) index_.emplace(rows[i].key(), i); // the first of duplicates wins
}

std::size_t DataTable::row(std::string_view key) const noexcept {
    if (index_.size() != rows.size() && !rows.empty()) {
        // Not indexed (rows edited without reindex, or duplicates): fall back to a scan.
        for (std::size_t i = 0; i < rows.size(); ++i)
            if (!rows[i].cells.empty() && rows[i].key() == key) return i;
        return npos;
    }
    const auto it = index_.find(std::string(key));
    if (it == index_.end() || it->second >= rows.size() || rows[it->second].cells.empty() || rows[it->second].key() != key) {
        for (std::size_t i = 0; i < rows.size(); ++i)
            if (!rows[i].cells.empty() && rows[i].key() == key) return i;
        return npos;
    }
    return it->second;
}

const DataRow* DataTable::find(std::string_view key) const noexcept {
    const std::size_t i = row(key);
    return i == npos ? nullptr : &rows[i];
}

DataValue DataTable::value(std::size_t row_index, std::size_t column_index) const {
    if (column_index >= columns.size()) return std::string{};
    const DataType t = columns[column_index].type;
    if (row_index >= rows.size() || column_index >= rows[row_index].cells.size()) return data_value(t, {});
    return data_value(t, rows[row_index].cells[column_index]);
}

std::vector<std::string> DataTable::problems() const {
    std::vector<std::string> out;
    if (columns.empty()) {
        out.emplace_back("line 1: the table has no columns");
        return out;
    }
    if (columns[0].type != DataType::String) out.push_back(std::format("line 1: the key column '{}' must be a string column", columns[0].name));
    for (std::size_t c = 0; c < columns.size(); ++c) {
        if (!is_data_column_name(columns[c].name))
            out.push_back(std::format("line 1: column {} name '{}' must be letters, digits and _ (not starting with a digit)", c + 1, columns[c].name));
        for (std::size_t d = 0; d < c; ++d)
            if (columns[d].name == columns[c].name) out.push_back(std::format("line 1: column '{}' appears twice", columns[c].name));
    }
    std::unordered_map<std::string_view, std::size_t> seen;
    for (std::size_t r = 0; r < rows.size(); ++r) {
        const DataRow& row = rows[r];
        const std::size_t line = r + 2;
        if (row.cells.size() != columns.size()) {
            out.push_back(std::format("line {}: {} cells, but the header has {} columns", line, row.cells.size(), columns.size()));
            continue;
        }
        if (row.key().empty()) out.push_back(std::format("line {}: the key ('{}') is empty", line, columns[0].name));
        else if (const auto [it, fresh] = seen.emplace(row.key(), line); !fresh)
            out.push_back(std::format("line {}: key '{}' is already used on line {}", line, row.key(), it->second));
        for (std::size_t c = 1; c < columns.size(); ++c)
            if (auto st = check_data_cell(columns[c].type, row.cells[c]); !st)
                out.push_back(std::format("line {}: {} {}", line, columns[c].name, st.error().message));
    }
    return out;
}

Result<std::vector<std::vector<std::string>>> parse_csv(std::string_view text, std::vector<std::size_t>* lines) {
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    std::vector<std::vector<std::string>> records;
    std::vector<std::string> record;
    std::string field;
    std::size_t line = 1, record_line = 1;
    bool quoted = false, after_quote = false, any = false;
    const auto end_record = [&] {
        record.push_back(std::move(field));
        field.clear();
        // A blank line is not a record.
        if (!(record.size() == 1 && record[0].empty() && !any)) {
            records.push_back(std::move(record));
            if (lines) lines->push_back(record_line);
        }
        record.clear();
        any = false;
        after_quote = false;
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
                    after_quote = true;
                }
            } else {
                if (c == '\n') ++line;
                field += c;
            }
            continue;
        }
        if (c == ',') {
            record.push_back(std::move(field));
            field.clear();
            after_quote = false;
            any = true;
        } else if (c == '\n' || c == '\r') {
            if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
            end_record();
            ++line;
            record_line = line;
        } else if (c == '"') {
            if (!field.empty() || after_quote)
                return make_error(ErrorCode::InvalidArgument, std::format("line {}: a quote inside an unquoted cell (quote the whole cell and double the quote)", line));
            quoted = true;
            any = true;
        } else {
            if (after_quote) return make_error(ErrorCode::InvalidArgument, std::format("line {}: text after a closing quote", line));
            field += c;
            any = true;
        }
    }
    if (quoted) return make_error(ErrorCode::InvalidArgument, std::format("line {}: a quoted cell is not closed", record_line));
    if (any || !field.empty() || !record.empty()) end_record();
    return records;
}

Result<DataTable> parse_data_table(std::string_view text, std::string_view name) {
    std::vector<std::size_t> lines;
    auto records = parse_csv(text, &lines);
    if (!records) return make_error(ErrorCode::InvalidArgument, std::format("{}:{}", name, records.error().message.substr(5)));
    if (records->empty()) return make_error(ErrorCode::InvalidArgument, std::format("{}:1: the table has no header line", name));
    DataTable t;
    for (const std::string& h : records->front()) {
        DataColumn col;
        const std::size_t colon = h.find(':');
        col.name = h.substr(0, colon);
        if (colon != std::string::npos) {
            const std::string type = lower(h.substr(colon + 1));
            const auto parsed = parse_data_type(type);
            if (!parsed)
                return make_error(ErrorCode::InvalidArgument,
                                  std::format("{}:{}: column '{}' has unknown type '{}' (string, int, number, bool or asset)", name, lines[0], col.name, type));
            col.type = *parsed;
        }
        t.columns.push_back(std::move(col));
    }
    for (std::size_t r = 1; r < records->size(); ++r) t.rows.push_back(DataRow{std::move((*records)[r])});
    // Report problems against the real file lines (quoted line breaks shift them).
    const std::vector<std::string> problems = t.problems();
    if (!problems.empty()) {
        std::string p = problems.front();
        std::size_t at = 1;
        if (p.starts_with("line ")) {
            std::size_t n = 0;
            const auto [end, ec] = std::from_chars(p.data() + 5, p.data() + p.size(), n);
            if (ec == std::errc{} && n >= 1) {
                const std::size_t rec = n - 1; // header is record 0 at line 1
                at = rec < lines.size() ? lines[rec] : n;
                p = std::string(end);
                if (p.starts_with(": ")) p.erase(0, 2);
            }
        }
        return make_error(ErrorCode::InvalidArgument, std::format("{}:{}: {}", name, at, p));
    }
    t.reindex();
    return t;
}

std::string write_data_table(const DataTable& table) {
    std::string out;
    for (std::size_t c = 0; c < table.columns.size(); ++c) {
        if (c) out += ',';
        std::string h = table.columns[c].name;
        if (table.columns[c].type != DataType::String) h += std::string(":") + to_string(table.columns[c].type);
        append_cell(out, h);
    }
    out += '\n';
    for (const DataRow& row : table.rows) {
        for (std::size_t c = 0; c < row.cells.size(); ++c) {
            if (c) out += ',';
            append_cell(out, row.cells[c]);
        }
        // A single empty cell would read back as a blank line; quote it.
        if (row.cells.size() == 1 && row.cells[0].empty()) out += "\"\"";
        out += '\n';
    }
    return out;
}

} // namespace gamut::gameplay
