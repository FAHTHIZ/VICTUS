// SPDX-License-Identifier: Apache-2.0
#include "victus/script/strings.hpp"

#include "victus/core/json.hpp"
#include "victus/gameui/localization.hpp"
#include "victus/scene/prefab.hpp"
#include "victus/script/script.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <optional>
#include <set>
#include <system_error>
#include <tuple>

namespace victus::script {

namespace {

constexpr std::uint64_t kMaxFileBytes = 64ull << 20;

// ---- Luau scanning -----------------------------------------------------------------------------

enum class Tok : std::uint8_t { Name, String, BadString, Punct, End };

struct Token {
    Tok kind{Tok::End};
    std::string text; // name, decoded string, or punctuation ("..", "(", ".", ":")
    std::uint32_t line{1};
};

class Lexer {
public:
    explicit Lexer(std::string_view s) : s_(s) {}

    Token next() {
        skip_space_and_comments();
        Token t;
        t.line = line_;
        if (pos_ >= s_.size()) return t;
        const char c = s_[pos_];
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            const std::size_t start = pos_;
            while (pos_ < s_.size() && (std::isalnum(static_cast<unsigned char>(s_[pos_])) || s_[pos_] == '_')) ++pos_;
            t.kind = Tok::Name;
            t.text = std::string(s_.substr(start, pos_ - start));
            return t;
        }
        if (c == '"' || c == '\'') return quoted(t);
        if (c == '`') { // interpolated string: never a plain literal key
            ++pos_;
            while (pos_ < s_.size() && s_[pos_] != '`') {
                if (s_[pos_] == '\\') ++pos_;
                else if (s_[pos_] == '\n') ++line_;
                ++pos_;
            }
            ++pos_;
            t.kind = Tok::BadString;
            return t;
        }
        if (c == '[') {
            if (const std::optional<std::size_t> level = long_bracket_level()) {
                t.kind = Tok::String;
                t.text = long_bracket(*level);
                return t;
            }
        }
        t.kind = Tok::Punct;
        if (s_.substr(pos_, 2) == "..") {
            t.text = "..";
            pos_ += s_.substr(pos_, 3) == "..." ? 3 : 2;
            return t;
        }
        t.text = std::string(1, c);
        ++pos_;
        return t;
    }

private:
    void skip_space_and_comments() {
        while (pos_ < s_.size()) {
            const char c = s_[pos_];
            if (c == '\n') {
                ++line_;
                ++pos_;
            } else if (std::isspace(static_cast<unsigned char>(c))) {
                ++pos_;
            } else if (s_.substr(pos_, 2) == "--") {
                pos_ += 2;
                if (pos_ < s_.size() && s_[pos_] == '[') {
                    if (const std::optional<std::size_t> level = long_bracket_level()) {
                        (void)long_bracket(*level);
                        continue;
                    }
                }
                while (pos_ < s_.size() && s_[pos_] != '\n') ++pos_;
            } else {
                return;
            }
        }
    }

    // At '[': the number of '=' of a long bracket "[==[", or nullopt when it is not one.
    std::optional<std::size_t> long_bracket_level() const {
        std::size_t i = pos_ + 1, level = 0;
        while (i < s_.size() && s_[i] == '=') ++i, ++level;
        if (i < s_.size() && s_[i] == '[') return level;
        return std::nullopt;
    }

    std::string long_bracket(std::size_t level) {
        pos_ += level + 2;
        if (pos_ < s_.size() && s_[pos_] == '\n') ++pos_, ++line_; // a first newline is skipped
        const std::string close = "]" + std::string(level, '=') + "]";
        const std::size_t end = s_.find(close, pos_);
        const std::size_t stop = end == std::string_view::npos ? s_.size() : end;
        std::string out(s_.substr(pos_, stop - pos_));
        line_ += static_cast<std::uint32_t>(std::count(out.begin(), out.end(), '\n'));
        pos_ = end == std::string_view::npos ? s_.size() : end + close.size();
        return out;
    }

    // A quoted string. Escapes other than the simple ones make it a BadString (the key is then
    // reported as dynamic rather than guessed).
    Token& quoted(Token& t) {
        const char quote = s_[pos_++];
        bool ok = true;
        std::string out;
        while (pos_ < s_.size() && s_[pos_] != quote) {
            char c = s_[pos_++];
            if (c == '\n') { // unterminated
                ++line_;
                ok = false;
                break;
            }
            if (c == '\\' && pos_ < s_.size()) {
                const char e = s_[pos_++];
                switch (e) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case '\\': out += '\\'; break;
                    case '"': out += '"'; break;
                    case '\'': out += '\''; break;
                    case '\n': out += '\n'; ++line_; break;
                    default: ok = false; break;
                }
                continue;
            }
            out += c;
        }
        if (pos_ < s_.size() && s_[pos_] == quote) ++pos_;
        else ok = false;
        t.kind = ok ? Tok::String : Tok::BadString;
        t.text = std::move(out);
        return t;
    }

    std::string_view s_;
    std::size_t pos_{0};
    std::uint32_t line_{1};
};

// ---- Scenes and prefabs ------------------------------------------------------------------------

void scan_ui_text(const json::Value& node, const std::string& file, std::vector<StringUse>& uses, std::size_t depth = 0) {
    if (depth > 256) return;
    if (node.is_object()) {
        for (const auto& [name, value] : node.as_object()) {
            if (name == "UiText" && value.is_object()) {
                const json::Value* key = value.find("key");
                if (key && key->is_string() && !key->as_string().empty())
                    uses.push_back({key->as_string(), file, 0, false, value["text"].as_string_or("")});
            }
            scan_ui_text(value, file, uses, depth + 1);
        }
    } else if (node.is_array()) {
        for (const json::Value& v : node.as_array()) scan_ui_text(v, file, uses, depth + 1);
    }
}

std::string rel_path(const fs::Path& p, const fs::Path& root) {
    std::error_code ec;
    const fs::Path rel = std::filesystem::relative(p, root, ec);
    return (ec ? p : rel).generic_string();
}

// Files under `dir` with extension `ext`, skipping hidden folders (".victus" caches), sorted.
std::vector<fs::Path> files_with(const fs::Path& dir, std::string_view ext) {
    std::vector<fs::Path> out;
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return out;
    for (auto it = std::filesystem::recursive_directory_iterator(dir, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (it->is_directory() && !name.empty() && name[0] == '.') {
            it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file() && it->path().extension() == ext) out.push_back(it->path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

// {"one": ..., "other": ...}: a plural entry, not a group of keys.
bool plural_group(const json::Value& v) {
    for (const auto& [k, x] : v.as_object())
        if (!gameui::parse_plural_category(k)) return false;
    return v.find("other") != nullptr;
}

bool is_plural_child(const std::string& key, const gameui::StringTable& table) {
    const std::size_t dot = key.rfind('.');
    if (dot == std::string::npos) return false;
    return gameui::parse_plural_category(std::string_view(key).substr(dot + 1)).has_value() &&
           table.find_plural(std::string_view(key).substr(0, dot)) != nullptr;
}

} // namespace

void scan_luau_strings(std::string_view source, std::string_view file, std::vector<StringUse>& uses,
                       std::vector<DynamicUse>& dynamic) {
    std::vector<Token> t;
    Lexer lex(source);
    for (Token tok = lex.next(); tok.kind != Tok::End; tok = lex.next()) t.push_back(std::move(tok));
    const auto punct = [&](std::size_t i, std::string_view p) {
        return i < t.size() && t[i].kind == Tok::Punct && t[i].text == p;
    };
    const auto name = [&](std::size_t i, std::string_view n) {
        return i < t.size() && t[i].kind == Tok::Name && t[i].text == n;
    };
    for (std::size_t i = 0; i + 2 < t.size(); ++i) {
        std::string fn;
        std::size_t open = 0;
        // `loc.text(` / `loc.plural(` / `loc.has(`, where `loc` is not itself a field (`x.loc`).
        if (name(i, "loc") && !(i > 0 && (punct(i - 1, ".") || punct(i - 1, ":"))) && punct(i + 1, ".") &&
            (name(i + 2, "text") || name(i + 2, "plural") || name(i + 2, "has")) && punct(i + 3, "(")) {
            fn = "loc." + t[i + 2].text;
            open = i + 3;
        } else if (punct(i, ":") && name(i + 1, "set_text_key") && punct(i + 2, "(")) {
            fn = "set_text_key";
            open = i + 2;
        }
        if (fn.empty()) continue;
        const std::size_t arg = open + 1;
        if (arg < t.size() && t[arg].kind == Tok::String && (punct(arg + 1, ",") || punct(arg + 1, ")")))
            uses.push_back({t[arg].text, std::string(file), t[arg].line, fn == "loc.plural", {}});
        else
            dynamic.push_back({std::string(file), t[open].line, fn});
        i = open;
    }
}

Result<StringReport> extract_strings(const fs::Path& root, std::string_view base_locale) {
    std::error_code ec;
    if (!std::filesystem::is_directory(root, ec))
        return make_error(ErrorCode::NotFound, std::format("{}: not a project folder", root.generic_string()));
    StringReport report;
    report.base_locale = std::string(base_locale);
    const fs::Path assets = root / "assets";
    const fs::Path table_file =
        assets / gameui::kLocalizationFolder / (report.base_locale + std::string(gameui::kStringTableExtension));
    report.table_path = rel_path(table_file, root);

    std::vector<fs::Path> documents = files_with(root / "scenes", ".vscene");
    for (fs::Path& p : files_with(assets, scene::kPrefabExtension)) documents.push_back(std::move(p));
    for (const fs::Path& p : documents) {
        const std::string rel = rel_path(p, root);
        auto text = fs::read_text(p, kMaxFileBytes);
        if (!text) {
            report.errors.push_back(std::format("{}: {}", rel, text.error().message));
            continue;
        }
        auto doc = json::parse(*text);
        if (!doc) {
            report.errors.push_back(std::format("{}: {}", rel, doc.error().message));
            continue;
        }
        scan_ui_text(*doc, rel, report.uses);
    }
    std::vector<fs::Path> scripts = files_with(assets, ".luau");
    for (fs::Path& p : files_with(assets, ".vgraph")) scripts.push_back(std::move(p));
    for (const fs::Path& p : scripts) {
        const std::string rel = rel_path(p, root);
        auto raw = fs::read_text(p, kMaxFileBytes);
        // Graph paths are passed relative to assets/, as the script host names them.
        auto source = raw ? luau_source(rel_path(p, assets), std::move(*raw)) : Result<std::string>(std::move(raw).error());
        if (!source) {
            report.errors.push_back(source.error().message.starts_with(rel_path(p, assets))
                                        ? "assets/" + source.error().message
                                        : std::format("{}: {}", rel, source.error().message));
            continue;
        }
        scan_luau_strings(*source, rel, report.uses, report.dynamic);
    }

    gameui::StringTable table;
    if (std::filesystem::is_regular_file(table_file, ec)) {
        report.table_exists = true;
        auto text = fs::read_text(table_file, kMaxFileBytes);
        auto parsed = text ? gameui::StringTable::parse(*text) : Result<gameui::StringTable>(std::move(text).error());
        if (!parsed) report.errors.push_back(std::format("{}: {}", report.table_path, parsed.error().message));
        else table = std::move(*parsed);
    }

    std::set<std::string> used, missing, not_plural;
    for (StringUse& u : report.uses) {
        used.insert(u.key);
        if (table.find_plural(u.key)) u.plural = true;
        else if (!table.find(u.key)) missing.insert(u.key);
        else if (u.plural) not_plural.insert(u.key); // loc.plural on a plain string
    }
    std::sort(report.uses.begin(), report.uses.end(), [](const StringUse& x, const StringUse& y) {
        return std::tie(x.key, x.file, x.line) < std::tie(y.key, y.file, y.line);
    });
    std::sort(report.dynamic.begin(), report.dynamic.end(),
              [](const DynamicUse& x, const DynamicUse& y) { return std::tie(x.file, x.line) < std::tie(y.file, y.line); });

    report.missing.assign(missing.begin(), missing.end());
    report.not_plural.assign(not_plural.begin(), not_plural.end());
    for (const std::string& key : table.keys()) {
        if (used.contains(key)) continue;
        if (is_plural_child(key, table)) continue; // reported through its plural entry
        if (table.find_plural(key)) {
            bool child_used = false;
            for (const std::string& u : used)
                if (u.size() > key.size() && u.starts_with(key) && u[key.size()] == '.') child_used = true;
            if (child_used) continue;
        }
        report.unused.push_back(key);
    }
    return report;
}

Result<std::size_t> write_missing_strings(const fs::Path& root, const StringReport& report) {
    if (report.missing.empty()) return std::size_t{0};
    const fs::Path file = root / report.table_path;
    json::Value doc = json::Value::object();
    std::error_code ec;
    if (std::filesystem::is_regular_file(file, ec)) {
        auto text = fs::read_text(file, kMaxFileBytes);
        if (!text) return std::move(text).error();
        auto parsed = json::parse(*text);
        if (!parsed) return make_error(parsed.error().code, std::format("{}: {}", report.table_path, parsed.error().message));
        if (!parsed->is_object())
            return make_error(ErrorCode::ParseError, std::format("{}: the string table must be a JSON object", report.table_path));
        doc = std::move(*parsed);
    } else {
        std::filesystem::create_directories(file.parent_path(), ec);
        if (ec)
            return make_error(ErrorCode::IoError,
                              std::format("{}: cannot create the folder: {}", report.table_path, ec.message()));
    }
    if (!doc.find("strings")) doc.set("strings", json::Value::object());
    json::Value* strings = nullptr;
    for (auto& [k, v] : doc.as_object())
        if (k == "strings") strings = &v;
    if (!strings->is_object())
        return make_error(ErrorCode::ParseError, std::format("{}: 'strings' must be an object", report.table_path));
    std::size_t added = 0;
    for (const std::string& key : report.missing) {
        bool plural = false;
        std::string text;
        for (const StringUse& u : report.uses) {
            if (u.key != key) continue;
            plural = plural || u.plural;
            if (text.empty()) text = u.default_text;
        }
        if (text.empty()) text = key;
        json::Value value(text);
        if (plural) {
            value = json::Value::object();
            for (const gameui::PluralCategory c : gameui::plural_categories(report.base_locale))
                value.set(gameui::to_string(c), text);
        }
        // Descend into existing groups ("hud": {...}) so "hud.lives" lands next to its siblings;
        // the rest of the key is written as one dotted name.
        json::Value* group = strings;
        std::string rest = key;
        for (std::size_t dot = rest.find('.'); dot != std::string::npos; dot = rest.find('.')) {
            json::Value* child = nullptr;
            for (auto& [k, v] : group->as_object())
                if (k == std::string_view(rest).substr(0, dot) && v.is_object() && !plural_group(v)) child = &v;
            if (!child) break;
            group = child;
            rest = rest.substr(dot + 1);
        }
        if (group->find(rest)) continue; // an entry with an unusable value; leave it to the user
        group->set(rest, std::move(value));
        ++added;
    }
    VICTUS_TRY_STATUS(fs::write_text_atomic(file, json::stringify(doc, true) + "\n"));
    return added;
}

} // namespace victus::script
