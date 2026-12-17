// SPDX-License-Identifier: Apache-2.0
#include "victus/gameui/localization.hpp"

#include "victus/core/json.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace victus::gameui {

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
            VICTUS_TRY_STATUS(flatten(value, full, depth + 1, out));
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
    VICTUS_TRY_STATUS(flatten(*strings, {}, 0, t));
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

} // namespace

const std::string* Localization::find_plural(std::string_view key, double count) const {
    return find_plural(key, count, PluralType::Cardinal);
}

const std::string* Localization::find_plural(std::string_view key, double count, PluralType type) const {
    if (const StringTable* t = table(current_))
        if (const std::string* s = find_plural_in(*t, current_, key, count, type)) return s;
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

} // namespace victus::gameui
