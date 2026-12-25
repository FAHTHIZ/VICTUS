// SPDX-License-Identifier: Apache-2.0
// Conflict blocks and blame for Studio's Version Control panel (ADR-1151): split a file with
// conflict markers into its blocks and resolve one block at a time, and read `git blame
// --porcelain` into who last changed each line.
#include "gamut/project/vcs.hpp"

#include <charconv>
#include <cstdint>
#include <format>
#include <map>
#include <string>
#include <string_view>

namespace gamut::project {
namespace {

std::string_view strip_eol(std::string_view l) noexcept {
    if (!l.empty() && l.back() == '\n') l.remove_suffix(1);
    if (!l.empty() && l.back() == '\r') l.remove_suffix(1);
    return l;
}

// Whether `l` is the 7-character marker `m`; `label` receives the text after it.
bool marker(std::string_view l, std::string_view m, std::string* label = nullptr) {
    l = strip_eol(l);
    if (!l.starts_with(m)) return false;
    if (l.size() != m.size() && l[m.size()] != ' ') return false;
    if (label) *label = l.size() > m.size() ? std::string(l.substr(m.size() + 1)) : std::string();
    return true;
}

std::string trim_copy(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\n' || s.front() == '\r' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\n' || s.back() == '\r' || s.back() == '\t')) s.remove_suffix(1);
    return std::string(s);
}

Status check_repo_path(std::string_view p) {
    if (p.empty() || p.starts_with("-") || p.starts_with("/") || p.find("..") != std::string_view::npos ||
        p.find('\n') != std::string_view::npos || p.find('\\') != std::string_view::npos)
        return make_error(ErrorCode::InvalidArgument, std::format("bad path: {}", p));
    return {};
}

Result<fs::Path> top_of(const fs::Path& root) {
    auto top = run_git(root, {"rev-parse", "--show-toplevel"}, 10000);
    if (!top) return std::move(top).error();
    if (!top->ok()) return make_error(ErrorCode::InvalidArgument, "not inside a git repository");
    return fs::Path(trim_copy(top->output));
}

// Civil date of a day count since 1970-01-01 (Howard Hinnant's days_from_civil inverse).
std::string civil_date(std::int64_t days) {
    days += 719468;
    const std::int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    const auto doe = static_cast<std::int64_t>(days - era * 146097);
    const std::int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    std::int64_t y = yoe + era * 400;
    const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const std::int64_t mp = (5 * doy + 2) / 153;
    const std::int64_t d = doy - (153 * mp + 2) / 5 + 1;
    const std::int64_t m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) ++y;
    return std::format("{:04}-{:02}-{:02}", y, m, d);
}

// "+0600" -> seconds east of UTC.
std::int64_t tz_seconds(std::string_view tz) {
    if (tz.size() != 5 || (tz[0] != '+' && tz[0] != '-')) return 0;
    int hh = 0, mm = 0;
    std::from_chars(tz.data() + 1, tz.data() + 3, hh);
    std::from_chars(tz.data() + 3, tz.data() + 5, mm);
    const std::int64_t s = (hh * 60 + mm) * 60;
    return tz[0] == '-' ? -s : s;
}

} // namespace

std::vector<ConflictBlock> parse_conflict_blocks(std::string_view text) {
    std::vector<ConflictBlock> out;
    enum class In { None, Mine, Base, Theirs } in = In::None;
    ConflictBlock cur;
    std::size_t pos = 0, line = 0;
    while (pos < text.size()) {
        std::size_t nl = text.find('\n', pos);
        const std::size_t next = nl == std::string_view::npos ? text.size() : nl + 1;
        const std::string_view l = text.substr(pos, next - pos);
        ++line;
        std::string label;
        if (marker(l, "<<<<<<<", &label)) {
            cur = {};
            cur.first_line = line;
            cur.begin = pos;
            cur.mine_label = std::move(label);
            in = In::Mine;
        } else if (in == In::Mine && marker(l, "|||||||")) {
            cur.has_base = true;
            in = In::Base;
        } else if ((in == In::Mine || in == In::Base) && marker(l, "=======")) {
            in = In::Theirs;
        } else if (in == In::Theirs && marker(l, ">>>>>>>", &label)) {
            cur.theirs_label = std::move(label);
            cur.last_line = line;
            cur.end = next;
            out.push_back(std::move(cur));
            cur = {};
            in = In::None;
        } else if (in == In::Mine) {
            cur.mine += l;
        } else if (in == In::Base) {
            cur.base += l;
        } else if (in == In::Theirs) {
            cur.theirs += l;
        }
        pos = next;
    }
    return out;
}

const char* to_string(ConflictPick pick) noexcept {
    switch (pick) {
    case ConflictPick::Mine: return "mine";
    case ConflictPick::Theirs: return "theirs";
    case ConflictPick::MineThenTheirs: return "both, mine first";
    case ConflictPick::TheirsThenMine: return "both, theirs first";
    }
    return "?";
}

Result<std::string> resolve_conflict_block(std::string_view text, std::size_t index, ConflictPick pick) {
    const auto blocks = parse_conflict_blocks(text);
    if (index >= blocks.size())
        return make_error(ErrorCode::InvalidArgument, std::format("there is no conflict {} (the file has {})", index + 1, blocks.size()));
    const ConflictBlock& b = blocks[index];
    // A side without a final newline (the file's last line) still needs one before the other.
    const auto joined = [](const std::string& first, const std::string& second) {
        std::string s = first;
        if (!s.empty() && !second.empty() && s.back() != '\n') s += '\n';
        return s + second;
    };
    std::string chosen;
    switch (pick) {
    case ConflictPick::Mine: chosen = b.mine; break;
    case ConflictPick::Theirs: chosen = b.theirs; break;
    case ConflictPick::MineThenTheirs: chosen = joined(b.mine, b.theirs); break;
    case ConflictPick::TheirsThenMine: chosen = joined(b.theirs, b.mine); break;
    }
    std::string out(text.substr(0, b.begin));
    out += chosen;
    out += text.substr(b.end);
    return out;
}

Result<std::vector<ConflictBlock>> vcs_conflict_blocks(const fs::Path& root, std::string_view repo_path) {
    GAMUT_TRY_STATUS(check_repo_path(repo_path));
    auto top = top_of(root);
    if (!top) return std::move(top).error();
    auto text = fs::read_text(*top / fs::Path(std::string(repo_path)), 16u << 20);
    if (!text) return std::move(text).error();
    if (text->find('\0') != std::string::npos)
        return make_error(ErrorCode::Unsupported, std::format("{} is binary; keep one side of it", repo_path));
    return parse_conflict_blocks(*text);
}

Result<std::size_t> vcs_pick_conflict(const fs::Path& root, std::string_view repo_path, std::size_t index, ConflictPick pick) {
    GAMUT_TRY_STATUS(check_repo_path(repo_path));
    auto top = top_of(root);
    if (!top) return std::move(top).error();
    const fs::Path file = *top / fs::Path(std::string(repo_path));
    auto text = fs::read_text(file, 16u << 20);
    if (!text) return std::move(text).error();
    auto resolved = resolve_conflict_block(*text, index, pick);
    if (!resolved) return std::move(resolved).error();
    GAMUT_TRY_STATUS(fs::write_text_atomic(file, *resolved));
    return parse_conflict_blocks(*resolved).size();
}

std::vector<BlameLine> parse_git_blame_porcelain(std::string_view text) {
    struct Info {
        std::string author, date, summary;
    };
    std::map<std::string, Info, std::less<>> commits;
    std::vector<BlameLine> out;
    BlameLine cur;
    std::string time, tz;
    bool in_entry = false;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) nl = text.size();
        std::string_view l = text.substr(pos, nl - pos);
        pos = nl + 1;
        if (!l.empty() && l.back() == '\r') l.remove_suffix(1);
        if (!in_entry) {
            // "<hash> <orig line> <final line> [<group size>]"
            const std::size_t sp = l.find(' ');
            if (sp != 40 && sp != 64) continue; // SHA-1 or SHA-256
            cur = {};
            cur.hash = std::string(l.substr(0, sp));
            const std::size_t sp2 = l.find(' ', sp + 1);
            if (sp2 == std::string_view::npos) continue;
            const std::string_view final_line = l.substr(sp2 + 1, l.find(' ', sp2 + 1) - sp2 - 1);
            std::from_chars(final_line.data(), final_line.data() + final_line.size(), cur.line);
            time.clear();
            tz.clear();
            in_entry = true;
            continue;
        }
        if (l.starts_with('\t')) {
            cur.text = std::string(l.substr(1));
            Info& info = commits[cur.hash];
            if (!time.empty()) {
                std::int64_t t = 0;
                std::from_chars(time.data(), time.data() + time.size(), t);
                t += tz_seconds(tz);
                const std::int64_t days = t >= 0 ? t / 86400 : (t - 86399) / 86400;
                info.date = civil_date(days);
            }
            cur.author = info.author;
            cur.date = info.date;
            cur.summary = info.summary;
            cur.short_hash = cur.hash.substr(0, 8);
            cur.uncommitted = cur.hash.find_first_not_of('0') == std::string::npos;
            out.push_back(std::move(cur));
            cur = {};
            in_entry = false;
            continue;
        }
        const std::size_t sp = l.find(' ');
        const std::string_view key = l.substr(0, sp);
        const std::string_view value = sp == std::string_view::npos ? std::string_view{} : l.substr(sp + 1);
        if (key == "author") commits[cur.hash].author = std::string(value);
        else if (key == "summary") commits[cur.hash].summary = std::string(value);
        else if (key == "author-time") time = std::string(value);
        else if (key == "author-tz") tz = std::string(value);
    }
    return out;
}

Result<std::vector<BlameLine>> vcs_blame(const fs::Path& root, std::string_view repo_path, int timeout_ms) {
    GAMUT_TRY_STATUS(check_repo_path(repo_path));
    auto top = top_of(root);
    if (!top) return std::move(top).error();
    auto r = run_git(*top, {"-c", "core.quotePath=false", "blame", "--porcelain", "--", std::string(repo_path)}, timeout_ms);
    if (!r) return std::move(r).error();
    if (!r->ok()) {
        std::string msg = trim_copy(r->output);
        if (const std::size_t nl = msg.rfind('\n'); nl != std::string::npos) msg = msg.substr(nl + 1);
        return make_error(ErrorCode::InvalidArgument, std::format("cannot blame {}: {}", repo_path, msg));
    }
    return parse_git_blame_porcelain(r->output);
}

} // namespace gamut::project
