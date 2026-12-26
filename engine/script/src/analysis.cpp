// SPDX-License-Identifier: Apache-2.0
// Script analysis for the Studio Script Editor (ADR-0978): the Luau parser's full error list,
// Gamut-specific warnings from an AST walk, the outline, and completions.
#include "gamut/script/analysis.hpp"
#include "gamut/script/api.hpp"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include "Luau/Ast.h"
#include "Luau/Parser.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <cctype>
#include <format>
#include <map>
#include <span>
#include <unordered_map>
#include <unordered_set>

namespace gamut::script {

namespace {

constexpr std::string_view kStdMath[] = {"abs",   "acos",  "asin",  "atan",   "atan2", "ceil",  "clamp", "cos",   "cosh",
                                         "deg",   "exp",   "floor", "fmod",   "frexp", "huge",  "isfinite", "isinf", "isnan",
                                         "ldexp", "lerp",  "log",   "log10",  "map",   "max",   "min",   "modf",  "noise",
                                         "pi",    "pow",   "rad",   "random", "randomseed", "round", "sign", "sin", "sinh",
                                         "sqrt",  "tan",   "tanh"};
constexpr std::string_view kStdString[] = {"byte", "char", "find", "format", "gmatch", "gsub", "len", "lower", "match",
                                           "pack", "packsize", "rep", "reverse", "split", "sub", "unpack", "upper"};
constexpr std::string_view kStdTable[] = {"clear", "clone", "concat", "create", "find", "foreach", "foreachi", "freeze",
                                          "getn", "insert", "isfrozen", "maxn", "move", "pack", "remove", "sort", "unpack"};
constexpr std::string_view kStdCoroutine[] = {"close", "create", "isyieldable", "resume", "running", "status", "wrap", "yield"};
constexpr std::string_view kStdBit32[] = {"arshift", "band", "bnot", "bor", "btest", "bxor", "byteswap", "countlz",
                                          "countrz", "extract", "lrotate", "lshift", "replace", "rrotate", "rshift"};
constexpr std::string_view kStdUtf8[] = {"char", "charpattern", "codepoint", "codes", "len", "offset"};
constexpr std::string_view kStdOs[] = {"clock", "date", "difftime", "time"};
constexpr std::string_view kStdDebug[] = {"info", "traceback"};
constexpr std::string_view kStdBuffer[] = {"copy", "create", "fill", "fromstring", "len", "readf32", "readf64", "readi16",
                                           "readi32", "readi8", "readstring", "readu16", "readu32", "readu8", "tostring",
                                           "writef32", "writef64", "writei16", "writei32", "writei8", "writestring",
                                           "writeu16", "writeu32", "writeu8"};
constexpr std::string_view kStdVector[] = {"abs", "angle", "ceil", "clamp", "create", "cross", "dot", "floor", "lerp",
                                           "magnitude", "max", "min", "normalize", "one", "sign", "zero"};

struct StdLib {
    std::string_view name;
    std::span<const std::string_view> members;
};
constexpr StdLib kStdLibs[] = {{"math", kStdMath},     {"string", kStdString}, {"table", kStdTable},
                               {"coroutine", kStdCoroutine}, {"bit32", kStdBit32}, {"utf8", kStdUtf8},
                               {"os", kStdOs},         {"debug", kStdDebug},   {"buffer", kStdBuffer},
                               {"vector", kStdVector}};

const StdLib* find_std_lib(std::string_view name) {
    for (const StdLib& l : kStdLibs)
        if (l.name == name) return &l;
    return nullptr;
}

// The API split by shape.
struct ApiIndex {
    std::set<std::string> globals;                              // print, require, ...
    std::map<std::string, std::set<std::string>> libraries;     // scene -> {find, spawn, ...}
    std::set<std::string> entity_methods, entity_properties, bridge_methods, callbacks;
};

ApiIndex index_api(const std::set<std::string>& api) {
    ApiIndex x;
    for (const std::string& s : api) {
        if (s.starts_with("callback:")) {
            x.callbacks.insert(s.substr(9));
        } else if (s.starts_with("Entity:")) {
            x.entity_methods.insert(s.substr(7));
        } else if (s.starts_with("Entity.")) {
            if (!s.ends_with("=")) x.entity_properties.insert(s.substr(7));
        } else if (s.starts_with("Bridge:")) {
            x.bridge_methods.insert(s.substr(7));
        } else if (const auto dot = s.find('.'); dot != std::string::npos) {
            x.libraries[s.substr(0, dot)].insert(s.substr(dot + 1));
        } else {
            x.globals.insert(s);
        }
    }
    return x;
}

template <class Range>
std::string closest(std::string_view word, const Range& candidates, std::size_t max_distance) {
    std::string best;
    std::size_t best_d = max_distance + 1;
    for (const auto& c : candidates) {
        const std::string_view cv(c);
        if (cv == word) return {};
        const std::size_t d = edit_distance(word, cv, max_distance);
        if (d < best_d) {
            best_d = d;
            best = std::string(cv);
        }
    }
    return best;
}

std::size_t typo_budget(std::string_view word) { return word.size() <= 3 ? 1 : word.size() <= 6 ? 2 : 3; }

std::string expr_name(Luau::AstExpr* e) {
    if (auto* g = e->as<Luau::AstExprGlobal>()) return g->name.value;
    if (auto* l = e->as<Luau::AstExprLocal>()) return l->local->name.value;
    if (auto* i = e->as<Luau::AstExprIndexName>()) {
        std::string base = expr_name(i->expr);
        if (base.empty()) return {};
        return base + i->op + i->index.value;
    }
    return {};
}

class Checker : public Luau::AstVisitor {
public:
    Checker(const ApiIndex& api, bool has_api, ScriptAnalysis& out) : api_(api), has_api_(has_api), out_(out) {}

    std::unordered_set<std::string> assigned_globals; // filled by the first pass
    bool collecting{true};

    bool visit(Luau::AstStatAssign* node) override {
        if (collecting)
            for (Luau::AstExpr* v : node->vars)
                if (auto* g = v->as<Luau::AstExprGlobal>()) assigned_globals.insert(g->name.value);
        if (!collecting)
            for (Luau::AstExpr* v : node->vars)
                if (auto* i = v->as<Luau::AstExprIndexName>(); i && i->op == '.')
                    if (std::string base = expr_name(i->expr); !base.empty() && base.find_first_of(".:") == std::string::npos &&
                                                               top_level_table(i->expr))
                        out_.symbols.push_back({base + "." + i->index.value, static_cast<int>(node->location.begin.line) + 1, false});
        return true;
    }

    bool visit(Luau::AstStatFunction* node) override {
        if (collecting) {
            if (auto* g = node->name->as<Luau::AstExprGlobal>()) assigned_globals.insert(g->name.value);
            return true;
        }
        const std::string name = expr_name(node->name);
        if (!name.empty()) out_.symbols.push_back({name, static_cast<int>(node->location.begin.line) + 1, true});
        // function T:updtae(dt) — almost a callback, so the engine would never call it.
        if (auto* i = node->name->as<Luau::AstExprIndexName>(); i && i->op == ':' && has_api_ && !api_.callbacks.empty()) {
            const std::string_view method = i->index.value;
            if (!api_.callbacks.contains(std::string(method)) && method.size() >= 4) {
                const std::string guess = closest(method, api_.callbacks, method.size() <= 6 ? 1 : 2);
                if (!guess.empty())
                    warn(i->indexLocation, std::format("'{}' is not an engine callback, so it is never called; did you mean '{}'?",
                                                       method, guess));
            }
        }
        return true;
    }

    bool visit(Luau::AstStatLocalFunction* node) override {
        if (collecting) return true;
        out_.symbols.push_back({node->name->name.value, static_cast<int>(node->location.begin.line) + 1, true});
        declare(node->name);
        return true;
    }

    bool visit(Luau::AstStatLocal* node) override {
        if (collecting) return true;
        for (Luau::AstLocal* l : node->vars) declare(l);
        return true;
    }

    bool visit(Luau::AstExprLocal* node) override {
        if (!collecting) used_.insert(node->local);
        return true;
    }

    bool visit(Luau::AstExprGlobal* node) override {
        if (collecting || !has_api_) return true;
        const std::string name = node->name.value;
        if (known_global(name)) return true;
        if (!reported_globals_.insert(name).second) return true;
        std::vector<std::string> pool;
        for (auto k : luau_builtin_globals()) pool.emplace_back(k);
        pool.insert(pool.end(), api_.globals.begin(), api_.globals.end());
        for (const auto& [lib, _] : api_.libraries) pool.push_back(lib);
        pool.insert(pool.end(), assigned_globals.begin(), assigned_globals.end());
        const std::string guess = closest(name, pool, typo_budget(name));
        warn(node->location, guess.empty() ? std::format("unknown global '{}' (it is nil when the script runs)", name)
                                           : std::format("unknown global '{}'; did you mean '{}'?", name, guess));
        return true;
    }

    bool visit(Luau::AstExprIndexName* node) override {
        if (collecting || !has_api_) return true;
        // x:old_method(...) — the receiver's type is unknown, so any method call of a deprecated
        // Entity method's name warns (scripts rarely reuse engine method names on their tables).
        if (node->op == ':')
            if (const ApiDeprecation* d = deprecated(std::string("Entity:") + node->index.value)) warn(node->indexLocation, deprecation_message(*d), true);
        auto* g = node->expr->as<Luau::AstExprGlobal>();
        // x.old_property, read or assigned (ADR-1195): as for methods the receiver's type is
        // unknown, so any field of that name warns unless it is a library member.
        if (node->op == '.' && !(g && (api_.libraries.contains(g->name.value) || find_std_lib(g->name.value))))
            if (const ApiDeprecation* d = deprecated(std::string("Entity.") + node->index.value)) warn(node->indexLocation, deprecation_message(*d), true);
        if (!g) return true;
        const std::string lib = g->name.value;
        if (assigned_globals.contains(lib)) return true; // the script replaced or extended it
        const std::string member = node->index.value;
        if (const ApiDeprecation* d = deprecated(lib + "." + member)) warn(node->indexLocation, deprecation_message(*d), true);
        if (auto it = api_.libraries.find(lib); it != api_.libraries.end()) {
            if (!it->second.contains(member)) {
                const std::string guess = closest(member, it->second, typo_budget(member));
                warn(node->indexLocation, guess.empty()
                                              ? std::format("{}.{} is not part of the Gamut script API", lib, member)
                                              : std::format("{}.{} is not part of the Gamut script API; did you mean {}.{}?",
                                                            lib, member, lib, guess));
            }
        } else if (const StdLib* s = find_std_lib(lib)) {
            if (std::ranges::find(s->members, member) == s->members.end()) {
                const std::string guess = closest(member, s->members, typo_budget(member));
                warn(node->indexLocation, guess.empty() ? std::format("{}.{} does not exist in Luau", lib, member)
                                                        : std::format("{}.{} does not exist in Luau; did you mean {}.{}?", lib,
                                                                      member, lib, guess));
            }
        }
        return true;
    }

    void finish() {
        for (Luau::AstLocal* l : declared_) {
            const std::string_view n = l->name.value;
            if (n.empty() || n[0] == '_' || used_.contains(l)) continue;
            warn(l->location, std::format("local '{}' is never used (prefix it with _ to keep it)", n));
        }
    }

private:
    const ApiDeprecation* deprecated(const std::string& symbol) const {
        for (const ApiDeprecation& d : api_deprecations())
            if (d.symbol == symbol) return &d;
        return nullptr;
    }

    bool known_global(const std::string& name) const {
        if (assigned_globals.contains(name) || api_.globals.contains(name) || api_.libraries.contains(name)) return true;
        const auto& b = luau_builtin_globals();
        return std::ranges::find(b, std::string_view(name)) != b.end();
    }
    bool top_level_table(Luau::AstExpr* e) const {
        if (auto* l = e->as<Luau::AstExprLocal>()) return l->local->functionDepth == 0;
        return e->is<Luau::AstExprGlobal>();
    }
    void declare(Luau::AstLocal* l) { declared_.push_back(l); }
    void warn(const Luau::Location& loc, std::string message, bool deprecated = false) {
        ScriptDiagnostic d;
        d.deprecated = deprecated;
        d.severity = DiagnosticSeverity::Warning;
        d.line = static_cast<int>(loc.begin.line) + 1;
        d.column = static_cast<int>(loc.begin.column) + 1;
        d.end_column = loc.end.line == loc.begin.line ? static_cast<int>(loc.end.column) + 1 : 0;
        d.message = std::move(message);
        out_.diagnostics.push_back(std::move(d));
    }

    const ApiIndex& api_;
    bool has_api_;
    ScriptAnalysis& out_;
    std::vector<Luau::AstLocal*> declared_;
    std::unordered_set<Luau::AstLocal*> used_;
    std::unordered_set<std::string> reported_globals_;
};

bool is_ident_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

// True when the end of `line` is inside a comment or a string (single-line view; long
// brackets are treated as running to the end of the line).
bool inside_comment_or_string(std::string_view line) {
    char quote = 0;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (quote) {
            if (c == '\\') ++i;
            else if (c == quote) quote = 0;
            continue;
        }
        if (c == '"' || c == '\'' || c == '`') quote = c;
        else if (c == '-' && i + 1 < line.size() && line[i + 1] == '-') return true;
        else if (c == '[' && i + 1 < line.size() && (line[i + 1] == '[' || line[i + 1] == '=')) return true;
    }
    return quote != 0;
}

char lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }
bool istarts_with(std::string_view s, std::string_view prefix) {
    if (prefix.size() > s.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i)
        if (lower(s[i]) != lower(prefix[i])) return false;
    return true;
}

} // namespace

std::size_t ScriptAnalysis::error_count() const noexcept {
    return static_cast<std::size_t>(std::ranges::count_if(diagnostics, [](const ScriptDiagnostic& d) { return d.severity == DiagnosticSeverity::Error; }));
}
std::size_t ScriptAnalysis::warning_count() const noexcept { return diagnostics.size() - error_count(); }

std::size_t edit_distance(std::string_view a, std::string_view b, std::size_t cap) noexcept {
    // Optimal string alignment: insertions, deletions, substitutions and swaps of neighbours.
    const std::size_t n = a.size(), m = b.size();
    if ((n > m ? n - m : m - n) > cap) return cap + 1;
    if (n > 64 || m > 64) return cap + 1;
    std::size_t prev2[65] = {}, prev[65], cur[65];
    for (std::size_t j = 0; j <= m; ++j) prev[j] = j;
    for (std::size_t i = 1; i <= n; ++i) {
        cur[0] = i;
        std::size_t row_min = cur[0];
        for (std::size_t j = 1; j <= m; ++j) {
            const std::size_t sub = prev[j - 1] + (lower(a[i - 1]) == lower(b[j - 1]) ? 0 : 1);
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, sub});
            if (i > 1 && j > 1 && lower(a[i - 1]) == lower(b[j - 2]) && lower(a[i - 2]) == lower(b[j - 1]))
                cur[j] = std::min(cur[j], prev2[j - 2] + 1);
            row_min = std::min(row_min, cur[j]);
        }
        if (row_min > cap) return cap + 1;
        std::copy(prev, prev + m + 1, prev2);
        std::copy(cur, cur + m + 1, prev);
    }
    return std::min(prev[m], cap + 1);
}

const std::vector<std::string_view>& luau_keywords() noexcept {
    static const std::vector<std::string_view> k = {"and",    "break", "continue", "do",    "else",   "elseif", "end",
                                                    "export", "false", "for",      "function", "if",  "in",     "local",
                                                    "nil",    "not",   "or",       "repeat", "return", "then",  "true",
                                                    "type",   "typeof", "until",   "while"};
    return k;
}

const std::vector<std::string_view>& luau_builtin_globals() noexcept {
    static const std::vector<std::string_view> g = {
        "_G",       "_VERSION", "assert",   "bit32",      "buffer",   "collectgarbage", "coroutine", "debug",
        "error",    "gcinfo",   "getfenv",  "getmetatable", "ipairs", "math",           "newproxy",  "next",
        "os",       "pairs",    "pcall",    "print",      "rawequal", "rawget",         "rawlen",    "rawset",
        "require",  "select",   "setfenv",  "setmetatable", "string", "table",          "tonumber",  "tostring",
        "type",     "typeof",   "unpack",   "utf8",       "vector",   "xpcall"};
    return g;
}

ScriptAnalysis analyze_script(std::string_view source, const std::set<std::string>& api) {
    ScriptAnalysis out;
    Luau::Allocator allocator;
    Luau::AstNameTable names(allocator);
    Luau::ParseOptions options;
    options.noErrorLimit = true;
    Luau::ParseResult parsed = Luau::Parser::parse(source.data(), source.size(), names, allocator, options);
    for (const Luau::ParseError& e : parsed.errors) {
        ScriptDiagnostic d;
        d.severity = DiagnosticSeverity::Error;
        d.line = static_cast<int>(e.getLocation().begin.line) + 1;
        d.column = static_cast<int>(e.getLocation().begin.column) + 1;
        d.end_column = e.getLocation().end.line == e.getLocation().begin.line ? static_cast<int>(e.getLocation().end.column) + 1 : 0;
        d.message = e.getMessage();
        out.diagnostics.push_back(std::move(d));
    }
    if (parsed.root) {
        const ApiIndex index = index_api(api);
        Checker checker(index, !api.empty(), out);
        parsed.root->visit(&checker);
        checker.collecting = false;
        // A broken parse still yields a tree; only warn when it is trustworthy.
        if (parsed.errors.empty()) {
            parsed.root->visit(&checker);
            checker.finish();
        } else {
            // Outline only: rerun without the API so that half-typed code makes no warnings.
            const ApiIndex none;
            Checker outline(none, false, out);
            outline.collecting = false;
            parsed.root->visit(&outline);
        }
    }
    std::ranges::stable_sort(out.diagnostics, [](const ScriptDiagnostic& a, const ScriptDiagnostic& b) {
        return a.line != b.line ? a.line < b.line : a.column < b.column;
    });
    std::ranges::stable_sort(out.symbols, [](const ScriptSymbol& a, const ScriptSymbol& b) { return a.line < b.line; });
    return out;
}

std::vector<Completion> complete_script(std::string_view source, std::string_view line, const std::set<std::string>& api,
                                        std::size_t limit) {
    std::vector<Completion> out;
    if (inside_comment_or_string(line)) return out;
    // The word being typed and what precedes it.
    std::size_t start = line.size();
    while (start > 0 && is_ident_char(line[start - 1])) --start;
    const std::string_view partial = line.substr(start);
    char sep = 0;
    std::string_view qualifier;
    if (start > 0 && (line[start - 1] == '.' || line[start - 1] == ':')) {
        sep = line[start - 1];
        std::size_t q = start - 1;
        while (q > 0 && is_ident_char(line[q - 1])) --q;
        qualifier = line.substr(q, start - 1 - q);
    }
    if (!partial.empty() && std::isdigit(static_cast<unsigned char>(partial[0]))) return out;
    if (sep == 0 && partial.empty()) return out; // nothing typed yet

    const ApiIndex x = index_api(api);
    std::unordered_set<std::string> seen;
    std::vector<Completion> candidates;
    auto add = [&](std::string_view text, CompletionKind kind, std::string detail) {
        if (text.empty() || text == partial) return;
        if (!istarts_with(text, partial)) return;
        if (!seen.insert(std::string(text)).second) return;
        candidates.push_back({std::string(text), kind, std::move(detail)});
    };

    // "function Name:" offers callbacks.
    const bool defining_method = sep == ':' && [&] {
        std::string_view before = line.substr(0, start - 1 - qualifier.size());
        while (!before.empty() && (before.back() == ' ' || before.back() == '\t')) before.remove_suffix(1);
        return before.ends_with("function");
    }();

    if (defining_method) {
        for (const auto& c : x.callbacks) add(c, CompletionKind::Callback, "engine callback");
    } else if (sep == '.') {
        const std::string q(qualifier);
        if (auto it = x.libraries.find(q); it != x.libraries.end()) {
            for (const auto& m : it->second) add(m, CompletionKind::Function, q + "." + m);
        } else if (const StdLib* s = find_std_lib(q)) {
            for (const auto m : s->members) add(m, CompletionKind::Function, q + "." + std::string(m));
        } else {
            if (q == "self") add("entity", CompletionKind::Property, "the entity this script is on");
            for (const auto& p : x.entity_properties) add(p, CompletionKind::Property, "Entity." + p);
        }
        // Fields used with a dot anywhere in the script (my_table.speed).
        for (std::size_t i = source.find('.'); i != std::string_view::npos; i = source.find('.', i + 1)) {
            std::size_t e = i + 1;
            while (e < source.size() && is_ident_char(source[e])) ++e;
            if (e > i + 1 && !std::isdigit(static_cast<unsigned char>(source[i + 1])) && (i == 0 || source[i - 1] != '.'))
                add(source.substr(i + 1, e - i - 1), CompletionKind::Property, "field");
        }
    } else if (sep == ':') {
        for (const auto& m : x.entity_methods) add(m, CompletionKind::Method, "Entity:" + m);
        for (const auto& m : x.bridge_methods) add(m, CompletionKind::Method, "Bridge:" + m);
        for (const auto m : kStdString) add(m, CompletionKind::Method, "string:" + std::string(m));
    } else {
        for (const auto k : luau_keywords()) add(k, CompletionKind::Keyword, "keyword");
        for (const auto& [lib, _] : x.libraries) add(lib, CompletionKind::Library, "Gamut library");
        for (const auto& g : x.globals) add(g, CompletionKind::Function, "Gamut global");
        for (const auto g : luau_builtin_globals())
            add(g, find_std_lib(g) ? CompletionKind::Library : CompletionKind::Function, "Luau");
        // Names used in the script (locals, functions, fields), not after '.' or ':'.
        for (std::size_t i = 0; i < source.size();) {
            if (!is_ident_char(source[i]) || std::isdigit(static_cast<unsigned char>(source[i]))) {
                ++i;
                continue;
            }
            std::size_t e = i;
            while (e < source.size() && is_ident_char(source[e])) ++e;
            const bool member = i > 0 && (source[i - 1] == '.' || source[i - 1] == ':');
            if (!member && e - i >= 2) add(source.substr(i, e - i), CompletionKind::Local, "in this script");
            i = e;
        }
    }

    // Exact-case prefix matches first, then shorter names, then alphabetical.
    std::ranges::stable_sort(candidates, [&](const Completion& a, const Completion& b) {
        const bool ea = a.text.starts_with(partial), eb = b.text.starts_with(partial);
        if (ea != eb) return ea;
        if (a.text.size() != b.text.size()) return a.text.size() < b.text.size();
        return a.text < b.text;
    });
    if (candidates.size() > limit) candidates.resize(limit);
    return candidates;
}

} // namespace gamut::script
