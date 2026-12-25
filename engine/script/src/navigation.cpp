// SPDX-License-Identifier: Apache-2.0
// Symbol navigation for the Script Editor (ADR-1149): go to definition, find references and
// rename within one Luau script, from the Luau parser's AST. Locals resolve exactly (the parser
// binds every use to its AstLocal, so shadowing is respected); globals by name; members
// (`x.name`, `x:name`) by member name, since without types the table behind `x` is unknown.
#include "gamut/script/analysis.hpp"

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

namespace gamut::script {

namespace {

SourceRange to_range(const Luau::Location& l) {
    return {static_cast<int>(l.begin.line) + 1, static_cast<int>(l.begin.column) + 1, static_cast<int>(l.end.column) + 1};
}

struct Occurrence {
    SymbolScope scope{SymbolScope::None};
    const Luau::AstLocal* local{nullptr}; // Local
    std::string name;                     // Global, Member
    Luau::Location location;
    bool definition{false};
};

class Collector : public Luau::AstVisitor {
public:
    std::vector<Occurrence> occurrences;
    struct Require {
        Luau::Location location;
        std::string path;
    };
    std::vector<Require> requires_;

    void declare(const Luau::AstLocal* l) {
        if (l && l->name.value) occurrences.push_back({SymbolScope::Local, l, l->name.value, l->location, true});
    }
    void define_global(const Luau::AstExprGlobal* g) {
        if (g) occurrences.push_back({SymbolScope::Global, nullptr, g->name.value, g->location, true});
    }
    void define_member(const Luau::AstExprIndexName* i) {
        if (i) occurrences.push_back({SymbolScope::Member, nullptr, i->index.value, i->indexLocation, true});
    }

    bool visit(Luau::AstStatLocal* node) override {
        for (Luau::AstLocal* l : node->vars) declare(l);
        return true;
    }
    bool visit(Luau::AstStatLocalFunction* node) override {
        declare(node->name);
        return true;
    }
    bool visit(Luau::AstExprFunction* node) override {
        for (Luau::AstLocal* l : node->args) declare(l);
        return true;
    }
    bool visit(Luau::AstStatFor* node) override {
        declare(node->var);
        return true;
    }
    bool visit(Luau::AstStatForIn* node) override {
        for (Luau::AstLocal* l : node->vars) declare(l);
        return true;
    }
    bool visit(Luau::AstStatFunction* node) override {
        // `function name()` / `function T.name()` / `function T:name()`: the name is the definition.
        if (auto* g = node->name->as<Luau::AstExprGlobal>()) {
            define_global(g);
            node->func->visit(this);
            return false;
        }
        if (auto* i = node->name->as<Luau::AstExprIndexName>()) {
            define_member(i);
            i->expr->visit(this);
            node->func->visit(this);
            return false;
        }
        return true;
    }
    bool visit(Luau::AstStatAssign* node) override {
        for (Luau::AstExpr* v : node->vars) {
            if (auto* g = v->as<Luau::AstExprGlobal>()) define_global(g);
            else if (auto* i = v->as<Luau::AstExprIndexName>()) {
                define_member(i);
                i->expr->visit(this);
            } else {
                v->visit(this);
            }
        }
        for (Luau::AstExpr* v : node->values) v->visit(this);
        return false;
    }
    bool visit(Luau::AstExprLocal* node) override {
        if (node->local) occurrences.push_back({SymbolScope::Local, node->local, node->local->name.value, node->location, false});
        return true;
    }
    bool visit(Luau::AstExprGlobal* node) override {
        occurrences.push_back({SymbolScope::Global, nullptr, node->name.value, node->location, false});
        return true;
    }
    bool visit(Luau::AstExprIndexName* node) override {
        occurrences.push_back({SymbolScope::Member, nullptr, node->index.value, node->indexLocation, false});
        return true;
    }
    bool visit(Luau::AstExprCall* node) override {
        if (auto* g = node->func->as<Luau::AstExprGlobal>(); g && std::string_view(g->name.value) == "require" && node->args.size >= 1)
            if (auto* str = node->args.data[0]->as<Luau::AstExprConstantString>())
                requires_.push_back({str->location, std::string(str->value.data, str->value.size)});
        return true;
    }
};

// 0 = the cursor is inside, 1 = just past the end (a caret after the last character), -1 = miss.
int hit(const Luau::Location& l, int line, int column) {
    if (static_cast<int>(l.begin.line) != line - 1 || l.end.line != l.begin.line) return -1;
    const int c = column - 1;
    if (c >= static_cast<int>(l.begin.column) && c < static_cast<int>(l.end.column)) return 0;
    if (c == static_cast<int>(l.end.column)) return 1;
    return -1;
}

bool same_symbol(const Occurrence& a, const Occurrence& b) {
    if (a.scope != b.scope) return false;
    return a.scope == SymbolScope::Local ? a.local == b.local : a.name == b.name;
}

bool is_identifier(std::string_view s) {
    if (s.empty() || !(std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_')) return false;
    return std::ranges::all_of(s, [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; });
}

struct Parsed {
    Luau::Allocator allocator;
    Luau::AstNameTable names{allocator};
    Collector collector;
};

void parse_into(std::string_view source, Parsed& p) {
    Luau::ParseOptions options;
    options.noErrorLimit = true;
    Luau::ParseResult parsed = Luau::Parser::parse(source.data(), source.size(), p.names, p.allocator, options);
    if (parsed.root) parsed.root->visit(&p.collector);
}

} // namespace

SymbolInfo symbol_at(std::string_view source, int line, int column) {
    SymbolInfo out;
    Parsed p;
    parse_into(source, p);
    for (const auto& r : p.collector.requires_)
        if (hit(r.location, line, column) == 0) {
            out.require_path = r.path;
            out.name = r.path;
            return out;
        }
    const Occurrence* at = nullptr;
    for (const Occurrence& o : p.collector.occurrences) {
        const int h = hit(o.location, line, column);
        if (h == 0) {
            at = &o;
            break;
        }
        if (h == 1 && !at) at = &o;
    }
    if (!at) return out;
    out.name = at->name;
    out.scope = at->scope;
    std::vector<const Occurrence*> same;
    for (const Occurrence& o : p.collector.occurrences)
        if (same_symbol(o, *at)) same.push_back(&o);
    std::ranges::sort(same, [](const Occurrence* a, const Occurrence* b) {
        return std::pair(a->location.begin.line, a->location.begin.column) < std::pair(b->location.begin.line, b->location.begin.column);
    });
    for (const Occurrence* o : same) {
        const SourceRange r = to_range(o->location);
        if (!out.references.empty() && out.references.back() == r) continue; // visited twice
        out.references.push_back(r);
        if (o->definition && !out.definition) out.definition = r;
    }
    if (at->scope == SymbolScope::Local && at->local) out.definition = to_range(at->local->location);
    return out;
}

Result<std::string> rename_symbol(std::string_view source, int line, int column, std::string_view new_name) {
    if (!is_identifier(new_name)) return make_error(ErrorCode::InvalidArgument, std::format("'{}' is not a valid name", new_name));
    for (std::string_view k : luau_keywords())
        if (k == new_name) return make_error(ErrorCode::InvalidArgument, std::format("'{}' is a Luau keyword", new_name));
    const SymbolInfo sym = symbol_at(source, line, column);
    switch (sym.scope) {
    case SymbolScope::None: return make_error(ErrorCode::NotFound, "there is no local or global name here to rename");
    case SymbolScope::Member:
        return make_error(ErrorCode::Unsupported, std::format("'{}' is a member; other scripts may use it, so it is not renamed", sym.name));
    case SymbolScope::Global:
        if (!sym.definition)
            return make_error(ErrorCode::Unsupported, std::format("'{}' is not defined in this script (an engine or another script's global)", sym.name));
        break;
    case SymbolScope::Local: break;
    }
    if (sym.name == new_name) return std::string(source);
    // Byte offset of each line start.
    std::vector<std::size_t> starts{0};
    for (std::size_t i = 0; i < source.size(); ++i)
        if (source[i] == '\n') starts.push_back(i + 1);
    std::string out(source);
    for (auto it = sym.references.rbegin(); it != sym.references.rend(); ++it) {
        if (it->line < 1 || static_cast<std::size_t>(it->line) > starts.size()) continue;
        const std::size_t at = starts[static_cast<std::size_t>(it->line - 1)] + static_cast<std::size_t>(it->column - 1);
        const auto len = static_cast<std::size_t>(it->end_column - it->column);
        if (at + len > out.size() || std::string_view(out).substr(at, len) != sym.name) continue; // stale range
        out.replace(at, len, new_name);
    }
    return out;
}

} // namespace gamut::script
