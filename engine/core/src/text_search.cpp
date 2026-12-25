// SPDX-License-Identifier: Apache-2.0
#include "gamut/core/text_search.hpp"

#include <algorithm>
#include <filesystem>
#include <format>
#include <functional>
#include <optional>
#include <regex>
#include <system_error>

namespace gamut::text_search {

namespace {

constexpr std::size_t kContext = 400; // bytes of a long line kept around a match
constexpr std::size_t kSniff = 8192;  // bytes checked for NUL to tell binary files

bool word_char(char c) noexcept {
    const auto u = static_cast<unsigned char>(c);
    return (u >= '0' && u <= '9') || (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || u == '_' || u >= 0x80;
}

char lower(char c) noexcept { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool at_word_edges(std::string_view line, std::size_t pos, std::size_t len) noexcept {
    if (pos > 0 && word_char(line[pos - 1]) && word_char(line[pos])) return false;
    const std::size_t end = pos + len;
    return !(end < line.size() && len > 0 && word_char(line[end - 1]) && word_char(line[end]));
}

// A compiled query: a regular expression or a (possibly lowercased) needle.
struct Matcher {
    std::optional<std::regex> re;
    std::string needle;
    bool match_case{false};
    bool whole_word{false};

    // Calls fn(pos, len, regex match or nullptr) for each match in `line`, left to right, not
    // overlapping. Stops when fn returns false.
    template <typename Fn> bool each(std::string_view line, Fn&& fn) const {
        if (re) {
            std::cregex_iterator it(line.data(), line.data() + line.size(), *re), end;
            for (; it != end; ++it) {
                const auto& m = *it;
                const auto pos = static_cast<std::size_t>(m.position(0));
                const auto len = static_cast<std::size_t>(m.length(0));
                if (len == 0) continue; // empty matches ("x*") would flood the results
                if (whole_word && !at_word_edges(line, pos, len)) continue;
                if (!fn(pos, len, &m)) return false;
            }
            return true;
        }
        const std::size_t n = needle.size();
        for (std::size_t pos = 0; pos + n <= line.size();) {
            bool hit = true;
            for (std::size_t i = 0; i < n && hit; ++i) hit = (match_case ? line[pos + i] : lower(line[pos + i])) == needle[i];
            if (hit && (!whole_word || at_word_edges(line, pos, n))) {
                if (!fn(pos, n, nullptr)) return false;
                pos += n;
            } else {
                ++pos;
            }
        }
        return true;
    }
};

Result<Matcher> compile(const Options& o) {
    if (o.query.empty()) return make_error(ErrorCode::InvalidArgument, "the search text is empty");
    if (o.query.find('\n') != std::string::npos) return make_error(ErrorCode::InvalidArgument, "the search text spans lines; search one line at a time");
    Matcher m;
    m.match_case = o.match_case;
    m.whole_word = o.whole_word;
    if (o.regex) {
        auto flags = std::regex::ECMAScript;
        if (!o.match_case) flags |= std::regex::icase;
        try {
            m.re.emplace(o.query, flags);
        } catch (const std::regex_error& e) {
            return make_error(ErrorCode::InvalidArgument, std::format("invalid regular expression: {}", e.what()));
        }
    } else {
        m.needle = o.query;
        if (!o.match_case)
            for (char& c : m.needle) c = lower(c);
    }
    return m;
}

// Calls fn(line_number, line_offset, line) for each line, without its '\n' or "\r\n".
template <typename Fn> void each_line(std::string_view text, Fn&& fn) {
    std::uint32_t number = 1;
    for (std::size_t start = 0; start <= text.size(); ++number) {
        std::size_t end = text.find('\n', start);
        const bool last = end == std::string_view::npos;
        if (last) end = text.size();
        std::string_view line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (last && line.empty() && start == text.size() && number > 1) return; // trailing newline
        if (!fn(number, start, line)) return;
        if (last) return;
        start = end + 1;
    }
}

std::size_t utf8_back(std::string_view s, std::size_t i) noexcept {
    while (i > 0 && i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) --i;
    return i;
}

Match make_match(std::string_view file, std::uint32_t line_no, std::string_view line, std::size_t pos, std::size_t len) {
    Match m;
    m.file = std::string(file);
    m.line = line_no;
    m.column = static_cast<std::uint32_t>(pos + 1);
    m.length = static_cast<std::uint32_t>(len);
    if (line.size() <= kContext) {
        m.text = std::string(line);
        m.text_offset = static_cast<std::uint32_t>(pos);
    } else {
        const std::size_t from = utf8_back(line, pos > kContext / 4 ? pos - kContext / 4 : 0);
        const std::size_t to = utf8_back(line, std::min(line.size(), from + kContext));
        m.text = std::string(line.substr(from, std::max(to, std::min(line.size(), pos + len)) - from));
        m.text_offset = static_cast<std::uint32_t>(pos - from);
    }
    return m;
}

bool matches_include(const std::filesystem::path& p, const std::vector<std::string>& include) {
    if (include.empty()) return true;
    const std::string name = p.filename().string();
    std::string lname = name;
    for (char& c : lname) c = lower(c);
    for (std::string pat : include) {
        for (char& c : pat) c = lower(c);
        if (pat.starts_with("*")) pat.erase(0, 1);
        if (!pat.empty() && pat.front() != '.') pat.insert(pat.begin(), '.');
        if (pat.empty() || lname.ends_with(pat)) return true;
    }
    return false;
}

bool skipped_dir(const std::filesystem::path& rel) {
    const std::string name = rel.filename().string();
    if (name.starts_with(".")) return true;              // .gamut (derived data), .git, .vscode...
    return rel.has_parent_path() ? false : name == "build"; // the project's own build output
}

// The searchable files under root, sorted by relative path.
Result<std::vector<std::pair<std::string, std::filesystem::path>>> list_text_candidates(const fs::Path& root, const Options& o,
                                                                                         const std::atomic<bool>* cancel) {
    std::error_code ec;
    if (!std::filesystem::is_directory(root, ec)) return make_error(ErrorCode::NotFound, std::format("{} is not a folder", root.string()));
    std::vector<std::pair<std::string, std::filesystem::path>> files;
    std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec);
    if (ec) return make_error(ErrorCode::IoError, std::format("cannot list {}: {}", root.string(), ec.message()));
    for (const std::filesystem::recursive_directory_iterator end; it != end; it.increment(ec)) {
        if (ec) break;
        if (cancel && cancel->load(std::memory_order_relaxed)) return make_error(ErrorCode::Cancelled, "search cancelled");
        const std::filesystem::path rel = it->path().lexically_relative(root);
        std::error_code tec;
        if (it->is_directory(tec)) {
            if (skipped_dir(rel) || it->is_symlink(tec)) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(tec)) continue;
        if (rel.filename().string().starts_with(".")) continue; // backups (.x.vbak1), temporaries, dotfiles
        if (!matches_include(rel, o.include)) continue;
        files.emplace_back(rel.generic_string(), it->path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

// The file's text, or nullopt when it is binary or too large.
Result<std::optional<std::string>> read_searchable(const std::filesystem::path& path, std::uint64_t max_bytes) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) return make_error(ErrorCode::IoError, std::format("cannot read {}: {}", path.string(), ec.message()));
    if (size > max_bytes) return std::optional<std::string>{};
    auto text = fs::read_text(path, max_bytes);
    if (!text) return std::move(text).error();
    if (std::string_view(*text).substr(0, kSniff).find('\0') != std::string_view::npos) return std::optional<std::string>{};
    return std::optional<std::string>(std::move(*text));
}

} // namespace

Status validate(const Options& options) {
    auto m = compile(options);
    if (!m) return std::move(m).error();
    return {};
}

Result<std::vector<Match>> find_in_text(std::string_view text, const Options& options, std::string_view file) {
    auto matcher = compile(options);
    if (!matcher) return std::move(matcher).error();
    std::vector<Match> out;
    each_line(text, [&](std::uint32_t n, std::size_t, std::string_view line) {
        return matcher->each(line, [&](std::size_t pos, std::size_t len, const std::cmatch*) {
            out.push_back(make_match(file, n, line, pos, len));
            return out.size() < options.max_matches;
        });
    });
    return out;
}

Result<Report> find_in_files(const fs::Path& root, const Options& options, const std::atomic<bool>* cancel) {
    auto matcher = compile(options);
    if (!matcher) return std::move(matcher).error();
    auto files = list_text_candidates(root, options, cancel);
    if (!files) return std::move(files).error();
    Report report;
    for (const auto& [rel, path] : *files) {
        if (cancel && cancel->load(std::memory_order_relaxed)) return make_error(ErrorCode::Cancelled, "search cancelled");
        auto text = read_searchable(path, options.max_file_bytes);
        if (!text || !*text) {
            ++report.files_skipped;
            continue;
        }
        ++report.files_searched;
        const std::size_t before = report.matches.size();
        each_line(**text, [&](std::uint32_t n, std::size_t, std::string_view line) {
            return matcher->each(line, [&](std::size_t pos, std::size_t len, const std::cmatch*) {
                if (report.matches.size() >= options.max_matches) {
                    report.truncated = true;
                    return false;
                }
                report.matches.push_back(make_match(rel, n, line, pos, len));
                return true;
            });
        });
        if (report.matches.size() > before) ++report.files_matched;
        if (report.truncated) break;
    }
    return report;
}

Result<std::string> replace_in_text(std::string_view text, const Options& options, std::string_view replacement, std::size_t* count) {
    auto matcher = compile(options);
    if (!matcher) return std::move(matcher).error();
    std::string out;
    out.reserve(text.size());
    std::size_t copied = 0, n = 0;
    each_line(text, [&](std::uint32_t, std::size_t offset, std::string_view line) {
        return matcher->each(line, [&](std::size_t pos, std::size_t len, const std::cmatch* m) {
            out.append(text.substr(copied, offset + pos - copied));
            if (m) out += m->format(std::string(replacement));
            else out.append(replacement);
            copied = offset + pos + len;
            ++n;
            return true;
        });
    });
    out.append(text.substr(copied));
    if (count) *count = n;
    return out;
}

Result<ReplaceReport> replace_in_files(const fs::Path& root, const Options& options, std::string_view replacement,
                                       const std::vector<std::string>& only) {
    if (auto st = validate(options); !st) return std::move(st).error();
    auto files = list_text_candidates(root, options, nullptr);
    if (!files) return std::move(files).error();
    ReplaceReport report;
    for (const auto& [rel, path] : *files) {
        if (!only.empty() && std::find(only.begin(), only.end(), rel) == only.end()) continue;
        auto text = read_searchable(path, options.max_file_bytes);
        if (!text || !*text) continue;
        std::size_t n = 0;
        auto replaced = replace_in_text(**text, options, replacement, &n);
        if (!replaced) return std::move(replaced).error();
        if (n == 0 || *replaced == **text) continue;
        if (auto st = fs::write_text_atomic(path, *replaced); !st) {
            report.errors.push_back(std::format("{}: {}", rel, st.error().message));
            continue;
        }
        report.files.push_back(rel);
        report.replacements += n;
    }
    return report;
}

} // namespace gamut::text_search
