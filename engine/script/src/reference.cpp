// SPDX-License-Identifier: Apache-2.0
// Hover documentation and signature help for the Script Editor (ADR-1150). The entries come from
// docs/SCRIPT_REFERENCE.md, embedded at build time (engine/script/CMakeLists.txt), so the page a
// lint check keeps complete is also what Studio shows; there is no second copy to drift.
#include "gamut/script/analysis.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gamut::script {
namespace {

bool ident_start(char c) noexcept { return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_'; }
bool ident_char(char c) noexcept { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; }

std::string_view trim(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

struct Index {
    std::vector<ApiDoc> docs;
    std::unordered_map<std::string, std::size_t> by_symbol;
};

const Index& index() {
    static const Index idx = [] {
        Index out;
        std::string_view md = script_reference_markdown();
        while (!md.empty()) {
            const std::size_t nl = md.find('\n');
            std::string_view line = md.substr(0, nl);
            md = nl == std::string_view::npos ? std::string_view{} : md.substr(nl + 1);
            if (!line.starts_with("- `")) continue;
            line.remove_prefix(3);
            const std::size_t close = line.find('`');
            if (close == std::string_view::npos) continue;
            const std::string_view code = line.substr(0, close);
            std::size_t i = 0;
            if (code.empty() || !ident_start(code[0])) continue;
            while (i < code.size() && ident_char(code[i])) ++i;
            std::string symbol(code.substr(0, i));
            if (symbol == "T" || symbol == "t") continue; // the project-test harness (ADR-0850)
            if (i + 1 < code.size() && (code[i] == '.' || code[i] == ':') && ident_start(code[i + 1])) {
                std::size_t j = i + 1;
                while (j < code.size() && ident_char(code[j])) ++j;
                symbol += code.substr(i, j - i);
            }
            if (out.by_symbol.contains(symbol)) continue;
            std::string_view rest = line.substr(close + 1);
            if (rest.starts_with(':')) rest.remove_prefix(1);
            out.by_symbol.emplace(symbol, out.docs.size());
            out.docs.push_back({symbol, std::string(code), std::string(trim(rest))});
        }
        return out;
    }();
    return idx;
}

bool has_library(std::string_view head) {
    const std::string prefix = std::string(head) + ".";
    for (const ApiDoc& d : index().docs) {
        if (d.symbol.starts_with(prefix) && !d.symbol.starts_with("entity.")) return true;
    }
    return false;
}

// Where `line[0, end)` is code: false when `end` falls inside a string or after a `--` comment.
bool is_code(std::string_view line, std::size_t end) noexcept {
    char quote = 0;
    for (std::size_t i = 0; i < end && i < line.size(); ++i) {
        const char c = line[i];
        if (quote != 0) {
            if (c == '\\') ++i;
            else if (c == quote) quote = 0;
        } else if (c == '"' || c == '\'' || c == '`') {
            quote = c;
        } else if (c == '-' && i + 1 < line.size() && line[i + 1] == '-') {
            return false;
        }
    }
    return quote == 0;
}

// The argument names of a signature's first parameter list ("a?", "b = 1" -> "a", "b").
std::vector<std::string_view> parameters(std::string_view signature) {
    std::vector<std::string_view> out;
    const std::size_t open = signature.find('(');
    if (open == std::string_view::npos) return out;
    int depth = 0;
    std::size_t start = open + 1;
    for (std::size_t i = open + 1; i < signature.size(); ++i) {
        const char c = signature[i];
        if (c == '(' || c == '{' || c == '[') {
            ++depth;
        } else if ((c == ')' || c == '}' || c == ']') && depth > 0) {
            --depth;
        } else if ((c == ',' && depth == 0) || c == ')') {
            std::string_view p = trim(signature.substr(start, i - start));
            if (const std::size_t eq = p.find('='); eq != std::string_view::npos) p = trim(p.substr(0, eq));
            while (!p.empty() && p.back() == '?') p.remove_suffix(1);
            if (!p.empty()) out.push_back(p);
            start = i + 1;
            if (c == ')') break;
        }
    }
    return out;
}

} // namespace

const std::vector<ApiDoc>& api_docs() { return index().docs; }

const ApiDoc* find_api_doc(std::string_view symbol) {
    const Index& idx = index();
    const auto it = idx.by_symbol.find(std::string(symbol));
    return it == idx.by_symbol.end() ? nullptr : &idx.docs[it->second];
}

const ApiDoc* api_doc_at(std::string_view line, int column) {
    if (column < 1) return nullptr;
    std::size_t at = static_cast<std::size_t>(column - 1);
    if (at > line.size()) return nullptr;
    if (at == line.size() || !ident_char(line[at])) {
        if (at == 0 || !ident_char(line[at - 1])) return nullptr;
        --at; // a caret just past a name still counts
    }
    std::size_t s = at;
    std::size_t e = at;
    while (s > 0 && ident_char(line[s - 1])) --s;
    while (e < line.size() && ident_char(line[e])) ++e;
    if (!ident_start(line[s]) || !is_code(line, s)) return nullptr;
    const std::string_view name = line.substr(s, e - s);
    if (s == 0 || (line[s - 1] != '.' && line[s - 1] != ':')) {
        // `name.` or `name:` with the caret on the library itself has no entry of its own.
        return find_api_doc(name);
    }
    const char sep = line[s - 1];
    std::size_t ps = s - 1;
    while (ps > 0 && ident_char(line[ps - 1])) --ps;
    const std::string_view head = line.substr(ps, s - 1 - ps);
    const bool head_is_member = ps > 0 && (line[ps - 1] == '.' || line[ps - 1] == ':');
    const std::string member(name);
    if (sep == ':') {
        if (trim(line.substr(0, ps)).ends_with("function")) return find_api_doc("M:" + member);
        if (!head.empty() && !head_is_member) {
            if (const ApiDoc* d = find_api_doc(std::string(head) + ":" + member)) return d;
        }
        if (const ApiDoc* d = find_api_doc("entity:" + member)) return d;
        return find_api_doc("bridge:" + member);
    }
    if (!head.empty() && !head_is_member) {
        if (const ApiDoc* d = find_api_doc(std::string(head) + "." + member)) return d;
        if (has_library(head)) return nullptr; // a library member that does not exist
    }
    return find_api_doc("entity." + member);
}

SignatureHelp signature_help_at(std::string_view line, int column) {
    SignatureHelp out;
    if (column < 1) return out;
    const std::size_t end = std::min(static_cast<std::size_t>(column - 1), line.size());
    struct Open {
        char kind;
        std::size_t pos;
        int commas;
    };
    std::vector<Open> stack;
    char quote = 0;
    for (std::size_t i = 0; i < end; ++i) {
        const char c = line[i];
        if (quote != 0) {
            if (c == '\\') ++i;
            else if (c == quote) quote = 0;
            continue;
        }
        if (c == '-' && i + 1 < end && line[i + 1] == '-') return out; // the caret is in a comment
        if (c == '"' || c == '\'' || c == '`') {
            quote = c;
        } else if (c == '(' || c == '{' || c == '[') {
            stack.push_back({c, i, 0});
        } else if (c == ')' || c == '}' || c == ']') {
            if (!stack.empty()) stack.pop_back();
        } else if (c == ',' && !stack.empty()) {
            ++stack.back().commas;
        }
    }
    if (quote != 0 && stack.empty()) return out;
    for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
        if (it->kind != '(') continue;
        std::size_t name_end = it->pos;
        while (name_end > 0 && (line[name_end - 1] == ' ' || line[name_end - 1] == '\t')) --name_end;
        if (name_end == 0 || !ident_char(line[name_end - 1])) return out; // `(expr)` or `f()(...)`
        out.doc = api_doc_at(line, static_cast<int>(name_end));
        if (out.doc == nullptr) return out;
        out.argument = it->commas;
        const auto params = parameters(out.doc->signature);
        if (static_cast<std::size_t>(out.argument) < params.size()) {
            out.parameter = params[static_cast<std::size_t>(out.argument)];
        } else if (!params.empty() && params.back() == "...") {
            out.parameter = params.back();
        }
        return out;
    }
    return out;
}

} // namespace gamut::script
