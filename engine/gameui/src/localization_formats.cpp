// SPDX-License-Identifier: Apache-2.0
// gettext PO and XLIFF exchange for string tables (ADR-1002). See localization_exchange.hpp.
#include "gamut/gameui/localization_exchange.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <format>
#include <memory>
#include <unordered_set>

namespace gamut::gameui {

namespace {

std::string lower(std::string_view s) {
    std::string r(s);
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

std::size_t column_of(const StringsSheet& sheet, std::string_view locale) {
    const auto it = std::find(sheet.locales.begin(), sheet.locales.end(), locale);
    return it == sheet.locales.end() ? sheet.locales.size() : static_cast<std::size_t>(it - sheet.locales.begin());
}

const std::optional<std::string>* cell(const StringsSheet& sheet, std::size_t row, std::size_t col) {
    if (row >= sheet.cells.size() || col >= sheet.cells[row].size()) return nullptr;
    return &sheet.cells[row][col];
}

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

bool valid_key(std::string_view k) { return !k.empty() && k.front() != '.' && k.back() != '.'; }

// One-column sheet builder shared by the PO and XLIFF readers.
struct SheetBuilder {
    StringsSheet sheet;
    std::unordered_set<std::string> seen;

    Status add(std::string key, std::optional<std::string> text, std::size_t line) {
        if (!valid_key(key)) return make_error(ErrorCode::ParseError, std::format("line {}: '{}' is not a valid key", line, key));
        if (!seen.insert(key).second) return make_error(ErrorCode::ParseError, std::format("line {}: key '{}' appears twice", line, key));
        sheet.keys.push_back(std::move(key));
        sheet.cells.push_back({std::move(text)});
        return {};
    }

    Result<StringsSheet> finish(std::string_view locale, std::string_view file_locale) && {
        const std::string code(locale.empty() ? file_locale : locale);
        if (code.empty())
            return make_error(ErrorCode::ParseError, "the file names no target language; give the locale to import it as");
        if (!valid_locale_code(code))
            return make_error(ErrorCode::ParseError, std::format("'{}' is not a locale code (letters, digits, '-' and '_')", code));
        sheet.locales = {code};
        return std::move(sheet);
    }
};

// ---------------------------------------------------------------------------------------------
// gettext PO

void po_quoted(std::string& out, std::string_view s) {
    out += '"';
    for (char c : s) {
        switch (c) {
        case '\\': out += "\\\\"; break;
        case '"': out += "\\\""; break;
        case '\n': out += "\\n"; break;
        case '\t': out += "\\t"; break;
        case '\r': out += "\\r"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) out += std::format("\\{:03o}", static_cast<unsigned char>(c));
            else out += c;
        }
    }
    out += '"';
}

// `keyword "text"`, split after each line break (the layout msgmerge and Poedit use) when the
// text holds more than one line.
void po_field(std::string& out, std::string_view keyword, std::string_view s) {
    out += keyword;
    out += ' ';
    const std::size_t nl = s.find('\n');
    if (nl == std::string_view::npos || nl + 1 == s.size()) {
        po_quoted(out, s);
        out += '\n';
        return;
    }
    out += "\"\"\n";
    while (!s.empty()) {
        const std::size_t at = s.find('\n');
        const std::size_t len = at == std::string_view::npos ? s.size() : at + 1;
        po_quoted(out, s.substr(0, len));
        out += '\n';
        s.remove_prefix(len);
    }
}

Result<std::string> po_unquote(std::string_view s, std::size_t line) {
    s = trim(s);
    if (s.size() < 2 || s.front() != '"' || s.back() != '"')
        return make_error(ErrorCode::ParseError, std::format("line {}: expected a quoted string", line));
    s = s.substr(1, s.size() - 2);
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '"') return make_error(ErrorCode::ParseError, std::format("line {}: unescaped quote in a string", line));
        if (c != '\\') {
            out += c;
            continue;
        }
        if (++i >= s.size()) return make_error(ErrorCode::ParseError, std::format("line {}: string ends with a backslash", line));
        switch (s[i]) {
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'r': out += '\r'; break;
        case 'a': out += '\a'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'v': out += '\v'; break;
        case '\\': out += '\\'; break;
        case '"': out += '"'; break;
        case '\'': out += '\''; break;
        case '?': out += '?'; break;
        case 'x': {
            unsigned v = 0;
            std::size_t n = 0;
            while (i + 1 < s.size() && n < 2 && std::isxdigit(static_cast<unsigned char>(s[i + 1]))) {
                const char h = s[++i];
                v = v * 16 + static_cast<unsigned>(std::isdigit(static_cast<unsigned char>(h)) ? h - '0' : (std::tolower(h) - 'a' + 10));
                ++n;
            }
            if (n == 0) return make_error(ErrorCode::ParseError, std::format("line {}: \\x without hex digits", line));
            out += static_cast<char>(v);
            break;
        }
        default:
            if (s[i] >= '0' && s[i] <= '7') {
                unsigned v = static_cast<unsigned>(s[i] - '0');
                for (int n = 0; n < 2 && i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '7'; ++n) v = v * 8 + static_cast<unsigned>(s[++i] - '0');
                out += static_cast<char>(v & 0xFF);
                break;
            }
            return make_error(ErrorCode::ParseError, std::format("line {}: unknown escape \\{}", line, s[i]));
        }
    }
    return out;
}

struct PoEntry {
    std::optional<std::string> ctxt;
    std::optional<std::string> id;
    bool plural{false};
    std::string plural_id;
    std::optional<std::string> str;
    bool fuzzy{false};
    std::size_t line{0};
    bool any() const { return ctxt || id || str || plural; }
};

std::string po_header_field(std::string_view header, std::string_view name) {
    while (!header.empty()) {
        const std::size_t nl = header.find('\n');
        std::string_view l = header.substr(0, nl);
        header = nl == std::string_view::npos ? std::string_view{} : header.substr(nl + 1);
        const std::size_t colon = l.find(':');
        if (colon == std::string_view::npos) continue;
        if (lower(trim(l.substr(0, colon))) == lower(name)) return std::string(trim(l.substr(colon + 1)));
    }
    return {};
}

// "pt_BR", "pt-BR", "sr@latin" -> file-name safe locale code ("pt-BR", "sr-latin").
std::string po_language_code(std::string_view lang) {
    std::string out(trim(lang));
    for (char& c : out)
        if (c == '_' || c == '@') c = '-';
    return out;
}

// ---------------------------------------------------------------------------------------------
// XML (the subset XLIFF files use: elements, attributes, text, CDATA, comments, processing
// instructions and character / predefined entity references; no DOCTYPE)

void xml_escape(std::string& out, std::string_view s, bool attribute) {
    for (char c : s) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"':
            if (attribute) out += "&quot;";
            else out += c;
            break;
        case '\r': out += "&#13;"; break;
        case '\t':
            if (attribute) out += "&#9;";
            else out += c;
            break;
        case '\n':
            if (attribute) out += "&#10;";
            else out += c;
            break;
        default:
            // XML 1.0 has no way to write other control characters; leave them out.
            if (static_cast<unsigned char>(c) >= 0x20) out += c;
        }
    }
}

struct XmlNode {
    std::string name; // local name (prefix removed)
    std::vector<std::pair<std::string, std::string>> attrs;
    std::vector<std::unique_ptr<XmlNode>> children;
    // Character data and children in document order:: order[i] < 0 is text chunk -order[i]-1, otherwise child order[i].
    std::vector<std::string> chunks;
    std::vector<long> order;
    std::size_t line{0};

    const std::string* attr(std::string_view n) const {
        for (const auto& [k, v] : attrs)
            if (k == n) return &v;
        return nullptr;
    }
};

std::string_view local_name(std::string_view n) {
    const std::size_t c = n.find(':');
    return c == std::string_view::npos ? n : n.substr(c + 1);
}

class XmlParser {
public:
    explicit XmlParser(std::string_view text) : s_(text) {}

    Result<std::unique_ptr<XmlNode>> parse() {
        if (s_.starts_with("\xEF\xBB\xBF")) i_ = 3;
        std::unique_ptr<XmlNode> root;
        while (true) {
            skip_space();
            if (i_ >= s_.size()) break;
            if (!starts("<")) return err("text outside the root element");
            if (starts("<?")) {
                if (auto st = skip_until("?>"); !st) return std::move(st).error();
            } else if (starts("<!--")) {
                if (auto st = skip_until("-->"); !st) return std::move(st).error();
            } else if (starts("<!")) {
                return err("DOCTYPE declarations are not accepted");
            } else {
                if (root) return err("more than one root element");
                auto el = element(0);
                if (!el) return std::move(el).error();
                root = std::move(*el);
            }
        }
        if (!root) return err("no root element");
        return root;
    }

private:
    std::string_view s_;
    std::size_t i_{0};
    std::size_t line_{1};

    bool starts(std::string_view p) const { return s_.substr(i_).starts_with(p); }
    void advance(std::size_t n) {
        for (std::size_t k = 0; k < n && i_ < s_.size(); ++k, ++i_)
            if (s_[i_] == '\n') ++line_;
    }
    void skip_space() {
        while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\r' || s_[i_] == '\n')) advance(1);
    }
    Error err(std::string_view what) const { return make_error(ErrorCode::ParseError, std::format("line {}: {}", line_, what)); }
    Status skip_until(std::string_view end) {
        const std::size_t at = s_.find(end, i_);
        if (at == std::string_view::npos) return err(std::format("'{}' is not closed", end));
        advance(at + end.size() - i_);
        return {};
    }
    std::string_view name() {
        const std::size_t b = i_;
        while (i_ < s_.size()) {
            const char c = s_[i_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '/' || c == '>' || c == '=' || c == '<') break;
            ++i_;
        }
        return s_.substr(b, i_ - b);
    }
    Result<std::string> decode(std::string_view raw) const {
        std::string out;
        for (std::size_t k = 0; k < raw.size(); ++k) {
            if (raw[k] != '&') {
                out += raw[k];
                continue;
            }
            const std::size_t semi = raw.find(';', k);
            if (semi == std::string_view::npos || semi - k > 12) return err("'&' does not start an entity reference");
            const std::string_view ent = raw.substr(k + 1, semi - k - 1);
            if (ent == "amp") out += '&';
            else if (ent == "lt") out += '<';
            else if (ent == "gt") out += '>';
            else if (ent == "quot") out += '"';
            else if (ent == "apos") out += '\'';
            else if (ent.size() > 1 && ent[0] == '#') {
                const bool hex = ent[1] == 'x' || ent[1] == 'X';
                const std::string_view digits = ent.substr(hex ? 2 : 1);
                if (digits.empty()) return err(std::format("bad character reference &{};", ent));
                std::uint32_t cp = 0;
                for (char d : digits) {
                    const int v = std::isdigit(static_cast<unsigned char>(d)) ? d - '0'
                                  : hex && std::isxdigit(static_cast<unsigned char>(d)) ? std::tolower(d) - 'a' + 10
                                                                                       : -1;
                    if (v < 0 || cp > 0x10FFFF) return err(std::format("bad character reference &{};", ent));
                    cp = cp * (hex ? 16u : 10u) + static_cast<std::uint32_t>(v);
                }
                if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
                    return err(std::format("bad character reference &{};", ent));
                append_utf8(out, cp);
            } else {
                return err(std::format("unknown entity &{};", ent));
            }
            k = semi;
        }
        return out;
    }
    Result<std::unique_ptr<XmlNode>> element(int depth) {
        if (depth > 64) return err("elements nested too deeply");
        auto node = std::make_unique<XmlNode>();
        node->line = line_;
        advance(1); // '<'
        const std::string_view qname = name();
        if (qname.empty()) return err("an element has no name");
        node->name = std::string(local_name(qname));
        while (true) {
            skip_space();
            if (i_ >= s_.size()) return err(std::format("<{}> is not closed", qname));
            if (starts("/>")) {
                advance(2);
                return node;
            }
            if (s_[i_] == '>') {
                advance(1);
                break;
            }
            const std::string_view an = name();
            if (an.empty()) return err(std::format("bad attribute in <{}>", qname));
            skip_space();
            if (i_ >= s_.size() || s_[i_] != '=') return err(std::format("attribute '{}' has no value", an));
            advance(1);
            skip_space();
            if (i_ >= s_.size() || (s_[i_] != '"' && s_[i_] != '\'')) return err(std::format("attribute '{}' is not quoted", an));
            const char q = s_[i_];
            advance(1);
            const std::size_t end = s_.find(q, i_);
            if (end == std::string_view::npos) return err(std::format("attribute '{}' is not closed", an));
            auto value = decode(s_.substr(i_, end - i_));
            if (!value) return std::move(value).error();
            advance(end + 1 - i_);
            // Attribute values normalise whitespace characters written literally to spaces.
            for (char& c : *value)
                if (c == '\n' || c == '\t') c = ' ';
            node->attrs.emplace_back(std::string(an), std::move(*value));
        }
        std::string text;
        auto flush = [&] {
            if (text.empty()) return;
            node->order.push_back(-static_cast<long>(node->chunks.size()) - 1);
            node->chunks.push_back(std::move(text));
            text.clear();
        };
        while (true) {
            if (i_ >= s_.size()) return err(std::format("<{}> is not closed", qname));
            if (starts("</")) {
                advance(2);
                const std::string_view close = name();
                if (close != qname) return err(std::format("</{}> closes <{}>", close, qname));
                skip_space();
                if (i_ >= s_.size() || s_[i_] != '>') return err(std::format("</{}> is not closed", close));
                advance(1);
                flush();
                return node;
            }
            if (starts("<![CDATA[")) {
                advance(9);
                const std::size_t end = s_.find("]]>", i_);
                if (end == std::string_view::npos) return err("CDATA section is not closed");
                text += s_.substr(i_, end - i_);
                advance(end + 3 - i_);
            } else if (starts("<!--")) {
                if (auto st = skip_until("-->"); !st) return std::move(st).error();
            } else if (starts("<?")) {
                if (auto st = skip_until("?>"); !st) return std::move(st).error();
            } else if (starts("<!")) {
                return err("DOCTYPE declarations are not accepted");
            } else if (s_[i_] == '<') {
                flush();
                auto child = element(depth + 1);
                if (!child) return std::move(child).error();
                node->order.push_back(static_cast<long>(node->children.size()));
                node->children.push_back(std::move(*child));
            } else {
                const std::size_t end = std::min(s_.find('<', i_), s_.size());
                auto decoded = decode(s_.substr(i_, end - i_));
                if (!decoded) return std::move(decoded).error();
                text += *decoded;
                advance(end - i_);
            }
        }
    }
};

// Text of an XLIFF <source>/<target>: character data plus the text of inline elements (<g>,
// <mrk>, <pc>, <ph> native code is skipped: it is markup, not translatable text).
void inline_text(const XmlNode& n, std::string& out) {
    for (long o : n.order) {
        if (o < 0) {
            out += n.chunks[static_cast<std::size_t>(-o - 1)];
            continue;
        }
        const XmlNode& c = *n.children[static_cast<std::size_t>(o)];
        if (c.name == "ph" || c.name == "x" || c.name == "bx" || c.name == "ex" || c.name == "bpt" || c.name == "ept" ||
            c.name == "it" || c.name == "sc" || c.name == "ec" || c.name == "sub")
            continue;
        inline_text(c, out);
    }
}

const XmlNode* child(const XmlNode& n, std::string_view name) {
    for (const auto& c : n.children)
        if (c->name == name) return c.get();
    return nullptr;
}

} // namespace

std::string write_strings_po(const StringsSheet& sheet, std::string_view source_locale, std::string_view target_locale) {
    const std::size_t src = column_of(sheet, source_locale);
    const std::size_t dst = target_locale.empty() ? sheet.locales.size() : column_of(sheet, target_locale);
    std::string out;
    out += "# Gamut string tables";
    if (!target_locale.empty()) out += std::format(" ({} -> {})", source_locale, target_locale);
    out += "\n# msgctxt is the string key; keep it unchanged.\nmsgid \"\"\nmsgstr \"\"\n";
    std::string header = "Project-Id-Version: Gamut string tables\nMIME-Version: 1.0\nContent-Type: text/plain; charset=UTF-8\n"
                         "Content-Transfer-Encoding: 8bit\n";
    header += std::format("Language: {}\nX-Source-Language: {}\nX-Generator: Gamut\n", target_locale, source_locale);
    for (std::size_t at = 0; at < header.size();) {
        const std::size_t nl = header.find('\n', at);
        po_quoted(out, std::string_view(header).substr(at, nl + 1 - at));
        out += '\n';
        at = nl + 1;
    }
    for (std::size_t r = 0; r < sheet.keys.size(); ++r) {
        const std::optional<std::string>* s = cell(sheet, r, src);
        const std::optional<std::string>* t = cell(sheet, r, dst);
        out += '\n';
        const bool has_source = s && *s && !(*s)->empty();
        if (!has_source) out += std::format("#. No {} text; the key is shown as the source.\n", source_locale);
        po_field(out, "msgctxt", sheet.keys[r]);
        po_field(out, "msgid", has_source ? std::string_view(**s) : std::string_view(sheet.keys[r]));
        po_field(out, "msgstr", t && *t ? std::string_view(**t) : std::string_view{});
    }
    return out;
}

Result<StringsSheet> parse_strings_po(std::string_view text, std::string_view locale) {
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    SheetBuilder b;
    std::string file_locale;
    PoEntry e;
    bool fuzzy_pending = false;
    std::string* target = nullptr; // the field continuation strings append to
    std::size_t line = 0;
    auto finish = [&]() -> Status {
        if (!e.any()) return {};
        if (!e.id) return make_error(ErrorCode::ParseError, std::format("line {}: an entry has no msgid", e.line));
        if (e.plural)
            return make_error(ErrorCode::ParseError,
                              std::format("line {}: plural entries (msgid_plural) are not supported; each plural form is its own key", e.line));
        if (!e.ctxt) {
            if (e.id->empty()) { // the header entry
                file_locale = po_language_code(po_header_field(e.str.value_or(""), "Language"));
                e = {};
                return {};
            }
            return make_error(ErrorCode::ParseError, std::format("line {}: an entry has no msgctxt (the string key)", e.line));
        }
        std::optional<std::string> value;
        if (e.str && !e.str->empty() && !e.fuzzy) value = std::move(*e.str);
        else ++b.sheet.skipped;
        auto st = b.add(std::move(*e.ctxt), std::move(value), e.line);
        e = {};
        return st;
    };
    std::size_t at = 0;
    while (at <= text.size()) {
        const std::size_t nl = text.find('\n', at);
        const std::string_view raw = text.substr(at, nl == std::string_view::npos ? std::string_view::npos : nl - at);
        at = nl == std::string_view::npos ? text.size() + 1 : nl + 1;
        ++line;
        const std::string_view l = trim(raw);
        if (l.empty()) {
            target = nullptr;
            continue;
        }
        if (l.front() == '#') {
            if (l.starts_with("#~")) { // obsolete entry: ignored
                target = nullptr;
                continue;
            }
            if (e.any() && target == nullptr) { // a comment after an entry starts the next one
                if (auto st = finish(); !st) return std::move(st).error();
            }
            if (l.starts_with("#,") && l.find("fuzzy") != std::string_view::npos) fuzzy_pending = true;
            continue;
        }
        if (l.front() == '"') {
            if (!target) return make_error(ErrorCode::ParseError, std::format("line {}: a string outside an entry", line));
            auto s = po_unquote(l, line);
            if (!s) return std::move(s).error();
            *target += *s;
            continue;
        }
        const std::size_t sp = l.find_first_of(" \t");
        const std::string_view kw = l.substr(0, sp);
        const std::string_view rest = sp == std::string_view::npos ? std::string_view{} : l.substr(sp);
        // A msgctxt or msgid after a msgstr starts the next entry.
        if ((kw == "msgctxt" || kw == "msgid") && e.str) {
            if (auto st = finish(); !st) return std::move(st).error();
        }
        if (!e.any()) {
            e.line = line;
            e.fuzzy = fuzzy_pending;
            fuzzy_pending = false;
        }
        auto s = po_unquote(rest, line);
        if (!s) return std::move(s).error();
        if (kw == "msgctxt") {
            if (e.ctxt || e.id) return make_error(ErrorCode::ParseError, std::format("line {}: misplaced msgctxt", line));
            e.ctxt = std::move(*s);
            target = &*e.ctxt;
        } else if (kw == "msgid") {
            if (e.id) return make_error(ErrorCode::ParseError, std::format("line {}: msgid twice in one entry", line));
            e.id = std::move(*s);
            target = &*e.id;
        } else if (kw == "msgid_plural") {
            e.plural = true;
            e.plural_id = std::move(*s);
            target = &e.plural_id;
        } else if (kw == "msgstr" || kw.starts_with("msgstr[")) {
            if (!e.id) return make_error(ErrorCode::ParseError, std::format("line {}: msgstr before msgid", line));
            e.str = std::move(*s);
            target = &*e.str;
        } else {
            return make_error(ErrorCode::ParseError, std::format("line {}: unknown keyword '{}'", line, kw));
        }
    }
    if (auto st = finish(); !st) return std::move(st).error();
    return std::move(b).finish(locale, file_locale);
}

std::string write_strings_xliff(const StringsSheet& sheet, std::string_view source_locale, std::string_view target_locale) {
    const std::size_t src = column_of(sheet, source_locale);
    const std::size_t dst = column_of(sheet, target_locale);
    std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                      "<xliff version=\"1.2\" xmlns=\"urn:oasis:names:tc:xliff:document:1.2\">\n";
    out += "  <file original=\"gamut-string-tables\" datatype=\"plaintext\" source-language=\"";
    xml_escape(out, source_locale, true);
    out += "\" target-language=\"";
    xml_escape(out, target_locale, true);
    out += "\">\n    <body>\n";
    for (std::size_t r = 0; r < sheet.keys.size(); ++r) {
        const std::optional<std::string>* s = cell(sheet, r, src);
        const std::optional<std::string>* t = cell(sheet, r, dst);
        out += "      <trans-unit id=\"";
        xml_escape(out, sheet.keys[r], true);
        out += "\" resname=\"";
        xml_escape(out, sheet.keys[r], true);
        out += "\" xml:space=\"preserve\">\n        <source>";
        xml_escape(out, s && *s ? std::string_view(**s) : std::string_view{}, false);
        out += "</source>\n";
        if (t && *t) {
            out += "        <target state=\"translated\">";
            xml_escape(out, **t, false);
            out += "</target>\n";
        } else {
            out += "        <target state=\"needs-translation\"></target>\n";
        }
        out += "      </trans-unit>\n";
    }
    out += "    </body>\n  </file>\n</xliff>\n";
    return out;
}

Result<StringsSheet> parse_strings_xliff(std::string_view text, std::string_view locale) {
    auto root = XmlParser(text).parse();
    if (!root) return std::move(root).error();
    const XmlNode& x = **root;
    if (x.name != "xliff") return make_error(ErrorCode::ParseError, std::format("the root element is <{}>, not <xliff>", x.name));
    const std::string* ver = x.attr("version");
    const bool v2 = ver && ver->starts_with("2");
    SheetBuilder b;
    std::string file_locale;
    if (v2)
        if (const std::string* t = x.attr("trgLang")) file_locale = *t;
    auto take = [&](const XmlNode& unit, const XmlNode* tgt, bool skip_state) -> Status {
        const std::string* id = unit.attr("resname");
        if (!id || id->empty()) id = unit.attr("id");
        if (!id || id->empty()) return make_error(ErrorCode::ParseError, std::format("line {}: a unit has no id", unit.line));
        std::optional<std::string> value;
        if (tgt && !skip_state) {
            std::string s;
            inline_text(*tgt, s);
            if (!s.empty()) value = std::move(s);
        }
        if (!value) ++b.sheet.skipped;
        return b.add(*id, std::move(value), unit.line);
    };
    // Units may sit in <group> elements at any depth; collected in document order.
    std::vector<const XmlNode*> units;
    const std::string_view unit_name = v2 ? "unit" : "trans-unit";
    auto collect = [&](auto&& self, const XmlNode& n) -> void {
        for (const auto& c : n.children) {
            if (c->name == unit_name) units.push_back(c.get());
            else if (c->name == "body" || c->name == "group") self(self, *c);
        }
    };
    for (const auto& f : x.children) {
        if (f->name != "file") continue;
        if (!v2 && file_locale.empty())
            if (const std::string* t = f->attr("target-language")) file_locale = *t;
        collect(collect, *f);
    }
    for (const XmlNode* u : units) {
        if (v2) {
            // A unit may have several segments; their targets are joined in order.
            std::string joined;
            bool any = false, skip = false;
            for (const auto& seg : u->children) {
                if (seg->name != "segment" && seg->name != "ignorable") continue;
                const XmlNode* tgt = child(*seg, "target");
                const std::string* state = seg->attr("state");
                if (seg->name == "segment" && state && *state == "initial") skip = true;
                if (tgt) {
                    inline_text(*tgt, joined);
                    any = true;
                } else if (seg->name == "segment") {
                    skip = true;
                }
            }
            if (!any || skip || joined.empty()) {
                ++b.sheet.skipped;
                const std::string* id = u->attr("name");
                if (!id || id->empty()) id = u->attr("id");
                if (!id || id->empty()) return make_error(ErrorCode::ParseError, std::format("line {}: a unit has no id", u->line));
                if (auto st = b.add(*id, std::nullopt, u->line); !st) return std::move(st).error();
                continue;
            }
            const std::string* id = u->attr("name");
            if (!id || id->empty()) id = u->attr("id");
            if (!id || id->empty()) return make_error(ErrorCode::ParseError, std::format("line {}: a unit has no id", u->line));
            if (auto st = b.add(*id, std::move(joined), u->line); !st) return std::move(st).error();
        } else {
            const XmlNode* tgt = child(*u, "target");
            const std::string* state = tgt ? tgt->attr("state") : nullptr;
            const bool skip = state && (*state == "new" || *state == "needs-translation");
            if (auto st = take(*u, tgt, skip); !st) return std::move(st).error();
        }
    }
    return std::move(b).finish(locale, file_locale);
}

std::optional<ExchangeFormat> exchange_format_for(std::string_view file_name) {
    const std::size_t dot = file_name.rfind('.');
    if (dot == std::string_view::npos) return std::nullopt;
    const std::string ext = lower(file_name.substr(dot + 1));
    if (ext == "csv" || ext == "tsv" || ext == "txt") return ExchangeFormat::Csv;
    if (ext == "po" || ext == "pot") return ExchangeFormat::Po;
    if (ext == "xlf" || ext == "xliff") return ExchangeFormat::Xliff;
    return std::nullopt;
}

Result<StringsSheet> parse_strings_exchange(ExchangeFormat format, std::string_view text, std::string_view locale) {
    switch (format) {
    case ExchangeFormat::Csv: return parse_strings_csv(text);
    case ExchangeFormat::Po: return parse_strings_po(text, locale);
    case ExchangeFormat::Xliff: return parse_strings_xliff(text, locale);
    }
    return make_error(ErrorCode::InvalidArgument, "unknown exchange format");
}

} // namespace gamut::gameui
