// SPDX-License-Identifier: Apache-2.0
#include "gamut/gameui/localization.hpp"

#include "gamut/core/json.hpp"

#include <algorithm>
#include <span>
#include <cctype>
#include <unordered_set>
#include <cmath>
#include <format>
#include <iterator>

namespace gamut::gameui {

namespace {

constexpr std::size_t kMaxDepth = 16;
constexpr std::uint64_t kMaxTableBytes = 16ull << 20;

Status flatten(const json::Value& node, const std::string& prefix, std::size_t depth, StringTable& out) {
    if (depth > kMaxDepth) return make_error(ErrorCode::LimitExceeded, std::format("'{}' is nested too deeply", prefix));
    for (const auto& [key, value] : node.as_object()) {
        if (key.empty()) return make_error(ErrorCode::ParseError, std::format("empty key under '{}'", prefix));
        std::string full = prefix.empty() ? key : prefix + "." + key;
        if (value.is_string()) {
            out.set(std::move(full), value.as_string());
        } else if (value.is_object()) {
            GAMUT_TRY_STATUS(flatten(value, full, depth + 1, out));
        } else {
            return make_error(ErrorCode::ParseError, std::format("'{}' must be a string or an object of strings", full));
        }
    }
    return {};
}

struct LocalizationBinding {
    std::shared_ptr<Localization> loc;
};

} // namespace

Result<StringTable> StringTable::parse(std::string_view text) {
    auto doc = json::parse(text);
    if (!doc) return std::move(doc).error();
    if (!doc->is_object()) return make_error(ErrorCode::ParseError, "a string table must be a JSON object");
    StringTable t;
    if (const json::Value* name = doc->find("name")) {
        if (!name->is_string()) return make_error(ErrorCode::ParseError, "'name' must be a string");
        t.name_ = name->as_string();
    }
    const json::Value* strings = doc->find("strings");
    if (!strings || !strings->is_object()) return make_error(ErrorCode::ParseError, "a string table needs a 'strings' object");
    GAMUT_TRY_STATUS(flatten(*strings, {}, 0, t));
    if (const json::Value* notes = doc->find("notes")) {
        if (!notes->is_object()) return make_error(ErrorCode::ParseError, "'notes' must be an object of key: note");
        for (const auto& [key, v] : notes->as_object()) {
            if (!v.is_string()) return make_error(ErrorCode::ParseError, std::format("notes.{}: a note must be a string", key));
            if (key.empty() || key.size() > 256) return make_error(ErrorCode::ParseError, "notes: a key must be 1 to 256 characters");
            t.notes_[key] = v.as_string();
        }
    }
    return t;
}


const std::string* StringTable::find(std::string_view key) const {
    const auto it = strings_.find(std::string(key));
    return it == strings_.end() ? nullptr : &it->second;
}

namespace {

// "one", "few", "=0" ... : the suffixes find_plural_in tries after "key.".
bool is_plural_suffix(std::string_view s) {
    if (s == "zero" || s == "one" || s == "two" || s == "few" || s == "many" || s == "other") return true;
    if (s.size() < 2 || s[0] != '=') return false;
    std::size_t i = 1;
    if (s[i] == '-') ++i;
    if (i >= s.size()) return false;
    for (; i < s.size(); ++i)
        if (s[i] < '0' || s[i] > '9') return false;
    return true;
}

} // namespace

const std::string* StringTable::note(std::string_view key) const {
    if (const auto it = notes_.find(std::string(key)); it != notes_.end()) return &it->second;
    // A plural form ("coins.one") uses the note on its message ("coins").
    const std::size_t dot = key.rfind('.');
    if (dot == std::string_view::npos || dot == 0 || !is_plural_suffix(key.substr(dot + 1))) return nullptr;
    const auto it = notes_.find(std::string(key.substr(0, dot)));
    return it == notes_.end() ? nullptr : &it->second;
}

std::vector<std::string> StringTable::message_keys() const {
    std::vector<std::string> out;
    out.reserve(strings_.size());
    for (const auto& [key, value] : strings_) {
        const std::size_t dot = key.rfind('.');
        // A plural form only when the table also has the ".other" form, so "menu.one" in a
        // table without "menu.other" stays a key of its own.
        if (dot != std::string::npos && dot > 0 && is_plural_suffix(std::string_view(key).substr(dot + 1)) &&
            strings_.contains(key.substr(0, dot) + ".other"))
            out.push_back(key.substr(0, dot));
        else
            out.push_back(key);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::vector<std::string> StringTable::keys() const {
    std::vector<std::string> out;
    out.reserve(strings_.size());
    for (const auto& [key, value] : strings_) out.push_back(key);
    std::sort(out.begin(), out.end());
    return out;
}

bool StringTable::has_message(std::string_view key) const {
    if (find(key)) return true;
    return find(std::string(key) + ".other") != nullptr;
}

std::string format_text(std::string_view pattern, const std::function<std::optional<std::string>(std::string_view)>& param) {
    std::string out;
    out.reserve(pattern.size());
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        const char c = pattern[i];
        if ((c == '{' || c == '}') && i + 1 < pattern.size() && pattern[i + 1] == c) {
            out.push_back(c);
            ++i;
            continue;
        }
        if (c == '{') {
            const std::size_t close = pattern.find('}', i + 1);
            if (close != std::string_view::npos) {
                const std::string_view name = pattern.substr(i + 1, close - i - 1);
                std::optional<std::string> value = param ? param(name) : std::nullopt;
                if (value) {
                    out += *value;
                    i = close;
                    continue;
                }
            }
        }
        out.push_back(c);
    }
    return out;
}

namespace {

// Accented look-alikes of 'a'..'z' and 'A'..'Z' (UTF-8, Latin-1 and Latin Extended-A only);
// letters without a well-supported look-alike stay as they are.
constexpr const char* kPseudoLower[26] = {"\xc3\xa5", "b", "\xc3\xa7", "\xc4\x8f", "\xc3\xa9", "f", "\xc4\x9d", "\xc4\xa5", "\xc3\xae", "\xc4\xb5", "\xc4\xb7", "\xc4\xbc", "m", "\xc3\xb1", "\xc3\xb6", "p", "q", "\xc5\x95", "\xc5\xa1", "\xc5\xa3", "\xc3\xbc", "v", "\xc5\xb5", "x", "\xc3\xbd", "\xc5\xbe"};
constexpr const char* kPseudoUpper[26] = {"\xc3\x85", "B", "\xc3\x87", "\xc4\x8e", "\xc3\x89", "F", "\xc4\x9c", "\xc4\xa4", "\xc3\x8e", "\xc4\xb4", "\xc4\xb6", "\xc4\xbb", "M", "\xc3\x91", "\xc3\x96", "P", "Q", "\xc5\x94", "\xc5\xa0", "\xc5\xa2", "\xc3\x9c", "V", "\xc5\xb4", "X", "\xc3\x9d", "\xc5\xbd"};

} // namespace

std::string pseudo_localize(std::string_view text) {
    if (text.empty()) return {};
    std::string out;
    out.reserve(text.size() * 2 + 8);
    out.push_back('[');
    std::size_t visible = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if ((c == '{' || c == '}') && i + 1 < text.size() && text[i + 1] == c) {
            out.append(text.substr(i, 2));
            ++i;
            ++visible;
            continue;
        }
        if (c == '{') {
            const std::size_t close = text.find('}', i + 1);
            if (close != std::string_view::npos) {
                out.append(text.substr(i, close - i + 1));
                i = close;
                visible += 3; // a filled placeholder is usually a short word or number
                continue;
            }
        }
        if (c >= 'a' && c <= 'z') out += kPseudoLower[c - 'a'];
        else if (c >= 'A' && c <= 'Z') out += kPseudoUpper[c - 'A'];
        else out.push_back(c);
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) ++visible; // count code points, not bytes
    }
    // About 30% longer, like German or Finnish compared with English.
    out.append(std::max<std::size_t>(1, (visible * 3 + 9) / 10), '~');
    out.push_back(']');
    return out;
}

StringTable StringTable::pseudo_localized() const {
    StringTable t;
    t.name_ = name_.empty() ? std::string("Pseudo") : "Pseudo (" + name_ + ")";
    for (const auto& [key, value] : strings_) t.strings_.emplace(key, pseudo_localize(value));
    return t;
}

namespace {

json::Object::iterator member(json::Object& o, std::string_view name) {
    return std::find_if(o.begin(), o.end(), [&](const auto& m) { return m.first == name; });
}

// Finds the string member holding `key` below `node` (nested or dotted); null when absent.
// `path` receives the chain of objects from `node` down to the one holding it.
json::Value* find_table_key(json::Value& node, std::string_view key, std::vector<std::pair<json::Value*, std::string>>& path) {
    json::Object& o = node.as_object();
    for (auto& [name, value] : o) {
        if (name == key && value.is_string()) {
            path.emplace_back(&node, name);
            return &value;
        }
        if (value.is_object() && key.size() > name.size() + 1 && key.starts_with(name) && key[name.size()] == '.') {
            path.emplace_back(&node, name);
            if (json::Value* v = find_table_key(value, key.substr(name.size() + 1), path)) return v;
            path.pop_back();
        }
    }
    return nullptr;
}

// Inserts `key` = `text` below `node`: into the existing objects along the path, then nested.
void insert_table_key(json::Value& node, std::string_view key, std::string text) {
    json::Object& o = node.as_object();
    // The longest existing object member that is a prefix of the key.
    json::Value* into = nullptr;
    std::size_t used = 0;
    for (auto& [name, value] : o)
        if (value.is_object() && key.size() > name.size() + 1 && key.starts_with(name) && key[name.size()] == '.' &&
            name.size() > used) {
            into = &value;
            used = name.size();
        }
    if (into) return insert_table_key(*into, key.substr(used + 1), std::move(text));
    const std::size_t dot = key.find('.');
    if (dot == std::string_view::npos) {
        o.emplace_back(std::string(key), json::Value(std::move(text)));
        return;
    }
    const std::string_view head = key.substr(0, dot);
    if (member(o, head) != o.end()) { // a string of that name already: keep the rest dotted here
        o.emplace_back(std::string(key), json::Value(std::move(text)));
        return;
    }
    o.emplace_back(std::string(head), json::Value::object());
    insert_table_key(o.back().second, key.substr(dot + 1), std::move(text));
}

} // namespace

Result<std::string> set_table_string(std::string_view table_json, std::string_view key, const std::optional<std::string>& text) {
    const std::pair<std::string, std::optional<std::string>> edit{std::string(key), text};
    return set_table_strings(table_json, std::span(&edit, 1));
}

Result<std::string> set_table_strings(std::string_view table_json,
                                      std::span<const std::pair<std::string, std::optional<std::string>>> edits) {
    for (const auto& [key, text] : edits)
        if (key.empty() || key.back() == '.' || key.front() == '.')
            return make_error(ErrorCode::InvalidArgument, std::format("'{}' is not a valid key", key));
    json::Value root = json::Value::object();
    if (table_json.find_first_not_of(" \t\r\n") != std::string_view::npos) {
        auto parsed = json::parse(table_json);
        if (!parsed) return std::move(parsed).error();
        if (!parsed->is_object()) return make_error(ErrorCode::ParseError, "a string table must be a JSON object");
        root = std::move(*parsed);
    }
    if (const json::Value* st = root.find("strings"); st && !st->is_object())
        return make_error(ErrorCode::ParseError, "a string table needs a 'strings' object");
    if (!root.find("strings")) root.set("strings", json::Value::object());
    json::Value& strings = member(root.as_object(), "strings")->second;
    for (const auto& [key, text] : edits) {
        std::vector<std::pair<json::Value*, std::string>> path;
        json::Value* existing = find_table_key(strings, key, path);
        if (text) {
            if (existing) *existing = json::Value(*text);
            else insert_table_key(strings, key, *text);
        } else if (existing) {
            // Remove the member, then any objects that became empty, innermost first.
            for (auto it = path.rbegin(); it != path.rend(); ++it) {
                json::Object& o = it->first->as_object();
                const auto m = member(o, it->second);
                if (m == o.end()) break;
                if (it != path.rbegin() && !(m->second.is_object() && m->second.as_object().empty())) break;
                o.erase(m);
            }
        }
    }
    return json::stringify(root) + "\n";
}

Result<std::string> set_table_note(std::string_view table_json, std::string_view key, const std::optional<std::string>& note) {
    if (key.empty() || key.size() > 256) return make_error(ErrorCode::InvalidArgument, std::format("'{}' is not a valid key", key));
    json::Value root = json::Value::object();
    if (table_json.find_first_not_of(" \t\r\n") != std::string_view::npos) {
        auto parsed = json::parse(table_json);
        if (!parsed) return std::move(parsed).error();
        if (!parsed->is_object()) return make_error(ErrorCode::ParseError, "a string table must be a JSON object");
        root = std::move(*parsed);
    }
    if (!root.find("strings")) root.set("strings", json::Value::object());
    if (const json::Value* n = root.find("notes"); n && !n->is_object())
        return make_error(ErrorCode::ParseError, "'notes' must be an object of key: note");
    const bool set = note && !note->empty();
    if (set && !root.find("notes")) root.set("notes", json::Value::object());
    if (root.find("notes")) {
        json::Object& notes = member(root.as_object(), "notes")->second.as_object();
        const auto m = member(notes, std::string(key));
        if (set) {
            if (m != notes.end()) m->second = json::Value(*note);
            else notes.emplace_back(std::string(key), json::Value(*note));
        } else if (m != notes.end()) {
            notes.erase(m);
        }
        if (notes.empty()) root.as_object().erase(member(root.as_object(), "notes"));
    }
    return json::stringify(root) + "\n";
}

std::vector<std::string> text_placeholders(std::string_view pattern) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        const char c = pattern[i];
        if ((c == '{' || c == '}') && i + 1 < pattern.size() && pattern[i + 1] == c) {
            ++i;
            continue;
        }
        if (c != '{') continue;
        const std::size_t close = pattern.find('}', i + 1);
        if (close == std::string_view::npos) break;
        out.emplace_back(pattern.substr(i + 1, close - i - 1));
        i = close;
    }
    std::ranges::sort(out);
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

namespace {

// The placeholders of every form of `message` in `t`: the key itself and its plural forms.
std::vector<std::string> message_placeholders(const StringTable& t, const std::vector<std::string>& keys, std::string_view message) {
    std::vector<std::string> out;
    auto add = [&](const std::string& k) {
        for (std::string& p : text_placeholders(*t.find(k))) out.push_back(std::move(p));
    };
    const auto first = std::ranges::lower_bound(keys, message);
    for (auto it = first; it != keys.end() && it->starts_with(message); ++it) {
        if (it->size() == message.size()) add(*it);
        else if ((*it)[message.size()] == '.' && is_plural_suffix(std::string_view(*it).substr(message.size() + 1))) add(*it);
    }
    std::ranges::sort(out);
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

} // namespace

std::vector<PlaceholderMismatch> placeholder_mismatches(const StringTable& source, const StringTable& translation) {
    std::vector<PlaceholderMismatch> out;
    const std::vector<std::string> skeys = source.keys(), tkeys = translation.keys();
    for (const std::string& m : source.message_keys()) {
        if (!translation.has_message(m)) continue;
        const std::vector<std::string> a = message_placeholders(source, skeys, m);
        const std::vector<std::string> b = message_placeholders(translation, tkeys, m);
        if (a == b) continue;
        PlaceholderMismatch mm{m, {}, {}};
        std::ranges::set_difference(a, b, std::back_inserter(mm.missing));
        std::ranges::set_difference(b, a, std::back_inserter(mm.extra));
        out.push_back(std::move(mm));
    }
    return out;
}

Result<std::string> rename_table_key(std::string_view table_json, std::string_view from, std::string_view to) {
    if (to.empty() || to.size() > 256 || to.back() == '.' || to.front() == '.')
        return make_error(ErrorCode::InvalidArgument, std::format("'{}' is not a valid key", to));
    if (from == to) return make_error(ErrorCode::InvalidArgument, std::format("'{}' already has that name", from));
    const bool blank = table_json.find_first_not_of(" \t\r\n") == std::string_view::npos;
    auto table = blank ? StringTable::parse("{\"strings\": {}}") : StringTable::parse(table_json);
    if (!table) return std::move(table).error();
    const std::string f(from);
    std::vector<std::pair<std::string, std::string>> forms; // old key suffix ("" or ".one"), value
    for (const std::string& k : table->keys()) {
        if (k == f) forms.emplace_back(std::string(), *table->find(k));
        else if (k.size() > f.size() + 1 && k.starts_with(f) && k[f.size()] == '.' &&
                 is_plural_suffix(std::string_view(k).substr(f.size() + 1)))
            forms.emplace_back(k.substr(f.size()), *table->find(k));
    }
    // Only a note on `from` itself moves, not the one a plural form borrows from its message.
    const std::string* note = table->note(from);
    if (note) {
        const std::size_t dot = from.rfind('.');
        if (dot != std::string_view::npos && dot > 0 && is_plural_suffix(from.substr(dot + 1)) &&
            note == table->note(from.substr(0, dot)))
            note = nullptr;
    }
    if (forms.empty() && !note) return std::string(table_json);
    if (!forms.empty() && (table->find(to) || table->has_message(to)))
        return make_error(ErrorCode::AlreadyExists, std::format("'{}' is already a key", to));
    std::vector<std::pair<std::string, std::optional<std::string>>> edits;
    for (const auto& [suffix, v] : forms) edits.emplace_back(f + suffix, std::nullopt);
    for (const auto& [suffix, v] : forms) edits.emplace_back(std::string(to) + suffix, v);
    std::string doc(table_json);
    if (!edits.empty()) {
        auto next = set_table_strings(doc, edits);
        if (!next) return std::move(next).error();
        doc = std::move(*next);
    }
    if (note) {
        const std::string text = *note;
        auto cleared = set_table_note(doc, from, std::nullopt);
        if (!cleared) return std::move(cleared).error();
        auto moved = set_table_note(*cleared, to, text);
        if (!moved) return std::move(moved).error();
        doc = std::move(*moved);
    }
    return doc;
}

std::string new_table_document(std::string_view name) {
    json::Value root = json::Value::object();
    if (!name.empty()) root.set("name", json::Value(std::string(name)));
    root.set("strings", json::Value::object());
    return json::stringify(root) + "\n";
}

Localization::Localization(std::string fallback_locale) : fallback_(std::move(fallback_locale)), current_(fallback_) {}

std::shared_ptr<Localization> Localization::load(const fs::Path& assets_dir, std::string fallback_locale) {
    auto loc = std::make_shared<Localization>(std::move(fallback_locale));
    const fs::Path dir = assets_dir / std::string(kLocalizationFolder);
    for (const std::string& rel : fs::list_files(dir)) {
        const fs::Path p = dir / rel;
        if (p.extension().string() != kStringTableExtension || rel.find('/') != std::string::npos) continue;
        const std::string code = p.stem().string();
        auto text = fs::read_text(p, kMaxTableBytes);
        if (!text) {
            loc->errors_.push_back(std::format("localization/{}: {}", rel, text.error().message));
            continue;
        }
        auto table = StringTable::parse(*text);
        if (!table) {
            loc->errors_.push_back(std::format("localization/{}: {}", rel, table.error().message));
            continue;
        }
        loc->add(code, std::move(*table));
    }
    if (!loc->tables_.empty() && !loc->tables_.contains(loc->fallback_)) loc->current_ = loc->tables_.begin()->first;
    return loc;
}

void Localization::add(std::string locale, StringTable table) {
    tables_.insert_or_assign(std::move(locale), std::move(table));
    ++revision_;
}

bool Localization::add_pseudo_locale() {
    const StringTable* source = table(fallback_);
    if (!source)
        for (const auto& [code, t] : tables_)
            if (code != kPseudoLocale) {
                source = &t;
                break;
            }
    if (!source) return false;
    add(std::string(kPseudoLocale), source->pseudo_localized());
    return true;
}

bool Localization::set_locale(std::string_view locale) {
    if (!tables_.contains(locale)) return false;
    if (current_ != locale) {
        current_ = std::string(locale);
        ++revision_;
    }
    return true;
}

std::vector<std::string> Localization::locales() const {
    std::vector<std::string> out;
    out.reserve(tables_.size());
    for (const auto& [code, table] : tables_) out.push_back(code);
    return out;
}

const StringTable* Localization::table(std::string_view locale) const {
    const auto it = tables_.find(locale);
    return it == tables_.end() ? nullptr : &it->second;
}

const std::string* Localization::find(std::string_view key) const {
    if (const StringTable* t = table(current_))
        if (const std::string* s = t->find(key)) return s;
    if (current_ != fallback_)
        if (const StringTable* t = table(fallback_))
            if (const std::string* s = t->find(key)) return s;
    return nullptr;
}

namespace {

const std::string* find_plural_in(const StringTable& t, std::string_view locale, std::string_view key, double count, PluralType type) {
    std::string probe;
    probe.reserve(key.size() + 24);
    const auto form = [&](std::string_view suffix) -> const std::string* {
        probe.assign(key);
        probe += '.';
        probe += suffix;
        return t.find(probe);
    };
    if (std::isfinite(count) && count == std::trunc(count) && std::fabs(count) < 1e15) {
        const std::string exact = std::format("={}", static_cast<long long>(count));
        if (const std::string* s = form(exact)) return s;
    }
    if (const std::string* s = form(plural_category_name(plural_category(locale, count, type)))) return s;
    if (const std::string* s = form("other")) return s;
    return t.find(key);
}

// A range has no exact forms ("=N"): its CLDR range category, then "other", then the key (ADR-1194).
const std::string* find_range_in(const StringTable& t, std::string_view locale, std::string_view key, double start, double end) {
    std::string probe(key);
    probe += '.';
    const std::size_t base = probe.size();
    for (const std::string_view suffix : {plural_category_name(plural_range_category(locale, start, end)), std::string_view("other")}) {
        probe.resize(base);
        probe += suffix;
        if (const std::string* s = t.find(probe)) return s;
    }
    return t.find(key);
}

} // namespace

const std::string* Localization::find_select(std::string_view key, std::string_view choice) const {
    // Each table on its own, as find_plural: the current locale's choice, other or plain key, then
    // the fallback's.
    const auto in = [&](const StringTable& t) -> const std::string* {
        std::string probe;
        for (const std::string_view suffix : {choice, std::string_view("other")}) {
            if (suffix.empty()) continue;
            probe.assign(key);
            probe += '.';
            probe += suffix;
            if (const std::string* s = t.find(probe)) return s;
        }
        return t.find(key);
    };
    if (const StringTable* t = table(current_))
        if (const std::string* s = in(*t)) return s;
    if (current_ != fallback_)
        if (const StringTable* t = table(fallback_))
            if (const std::string* s = in(*t)) return s;
    return nullptr;
}

const std::string* Localization::find_plural_range(std::string_view key, double start, double end) const {
    const std::string_view rules = current_ == kPseudoLocale ? std::string_view(fallback_) : std::string_view(current_);
    if (const StringTable* t = table(current_))
        if (const std::string* s = find_range_in(*t, rules, key, start, end)) return s;
    if (current_ != fallback_)
        if (const StringTable* t = table(fallback_))
            if (const std::string* s = find_range_in(*t, fallback_, key, start, end)) return s;
    return nullptr;
}

const std::string* Localization::find_plural(std::string_view key, double count) const {
    return find_plural(key, count, PluralType::Cardinal);
}

const std::string* Localization::find_plural(std::string_view key, double count, PluralType type) const {
    // The pseudo locale is a disguised copy of the fallback, so it counts like the fallback.
    const std::string_view rules = current_ == kPseudoLocale ? std::string_view(fallback_) : std::string_view(current_);
    if (const StringTable* t = table(current_))
        if (const std::string* s = find_plural_in(*t, rules, key, count, type)) return s;
    if (current_ != fallback_)
        if (const StringTable* t = table(fallback_))
            if (const std::string* s = find_plural_in(*t, fallback_, key, count, type)) return s;
    return nullptr;
}

bool Localization::has(std::string_view key) const {
    if (find(key)) return true;
    const std::string other = std::string(key) + ".other";
    return find(other) != nullptr;
}

void bind_localization(scene::Scene& scene, std::shared_ptr<Localization> loc) {
    auto* b = scene.world().resource<LocalizationBinding>();
    if (!b) b = &scene.world().set_resource<LocalizationBinding>();
    b->loc = std::move(loc);
}

Localization* localization_of(scene::Scene& scene) {
    auto* b = scene.world().resource<LocalizationBinding>();
    return b ? b->loc.get() : nullptr;
}

std::vector<std::string> unused_message_keys(std::span<const std::string> keys, std::span<const std::string_view> sources,
                                             std::span<const std::string> used) {
    // Every quoted literal in the sources (Luau and JSON escapes are rare in keys, so a backslash
    // simply ends nothing), plus `#id=` line ids.
    std::unordered_set<std::string_view> literals;
    std::vector<std::string_view> prefixes;
    for (const std::string_view src : sources) {
        for (std::size_t i = 0; i < src.size(); ++i) {
            const char q = src[i];
            if (q == '#' && src.compare(i, 4, "#id=") == 0) {
                std::size_t j = i + 4;
                while (j < src.size() && !std::isspace(static_cast<unsigned char>(src[j]))) ++j;
                if (j > i + 4) literals.insert(src.substr(i + 4, j - i - 4));
                i = j - 1;
                continue;
            }
            if (q != '"' && q != '\'') continue;
            std::size_t j = i + 1;
            while (j < src.size() && src[j] != q && src[j] != '\n') j += src[j] == '\\' ? 2 : 1;
            if (j >= src.size() || src[j] != q) continue; // unterminated: not a string
            const std::string_view lit = src.substr(i + 1, j - i - 1);
            if (!lit.empty() && lit.size() <= 256) {
                literals.insert(lit);
                if (lit.back() == '.' || lit.back() == '_') prefixes.push_back(lit);
            }
            i = j;
        }
    }
    const std::unordered_set<std::string_view> named(used.begin(), used.end());
    std::vector<std::string> out;
    for (const std::string& k : keys) {
        if (named.contains(k) || literals.contains(k)) continue;
        const bool by_prefix = std::any_of(prefixes.begin(), prefixes.end(), [&](std::string_view p) { return k.size() > p.size() && k.starts_with(p); });
        if (!by_prefix) out.push_back(k);
    }
    return out;
}

} // namespace gamut::gameui
