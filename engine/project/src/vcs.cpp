// SPDX-License-Identifier: Apache-2.0
#include "gamut/project/vcs.hpp"

#include "gamut/core/json.hpp"
#include "gamut/core/process.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <optional>
#include <sstream>

namespace gamut::project {
namespace {

constexpr std::string_view kBegin = "# >>> Gamut merge (gamut merge install) >>>";
constexpr std::string_view kEnd = "# <<< Gamut merge <<<";

constexpr std::string_view kPatterns =
    "*.vscene\n*.vprefab\n*.vmat\n*.vmatgraph\n*.vanim\n*.vbt\n*.vdlg\n*.vgraph\n*.vseq\n*.vsheet\n"
    "*.vtileset\n*.vstrings\n*.meta\ngamut.project\n";

// Exit code and first output line, or nullopt without git (install_merge_driver).
std::optional<std::pair<int, std::string>> git_first_line(const fs::Path& cwd, const std::vector<std::string>& args) {
    auto r = run_git(cwd, args, 10000);
    if (!r) return std::nullopt;
    std::string first = r->output.substr(0, r->output.find('\n'));
    if (!first.empty() && first.back() == '\r') first.pop_back();
    return std::make_pair(r->exit_code, first);
}

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    std::size_t b = 0;
    while (b < s.size() && (s[b] == '\n' || s[b] == ' ')) ++b;
    return s.substr(b);
}

// git's C-style quoting of unusual paths ("a\"b", octal escapes for non-ASCII bytes).
std::string unquote(std::string_view p) {
    if (p.size() < 2 || p.front() != '"' || p.back() != '"') return std::string(p);
    std::string out;
    for (std::size_t i = 1; i + 1 < p.size(); ++i) {
        const char c = p[i];
        if (c != '\\' || i + 2 >= p.size()) {
            out += c;
            continue;
        }
        const char e = p[++i];
        switch (e) {
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'r': out += '\r'; break;
        case 'a': out += '\a'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'v': out += '\v'; break;
        default:
            if (e >= '0' && e <= '7') {
                int v = 0;
                std::size_t n = 0;
                const std::size_t end = p.size() - 1; // the closing quote
                while (n < 3 && i < end && p[i] >= '0' && p[i] <= '7') {
                    v = v * 8 + (p[i] - '0');
                    ++i;
                    ++n;
                }
                --i; // the loop's ++i moves past the last digit
                out += static_cast<char>(v);
            } else {
                out += e;
            }
        }
    }
    return out;
}

VcsChange classify(char x, char y) {
    if (x == '?' && y == '?') return VcsChange::Untracked;
    if (x == 'U' || y == 'U' || (x == 'A' && y == 'A') || (x == 'D' && y == 'D')) return VcsChange::Conflicted;
    for (const char c : {x, y}) {
        if (c == 'R') return VcsChange::Renamed;
        if (c == 'C') return VcsChange::Copied;
    }
    for (const char c : {x, y}) {
        if (c == 'D') return VcsChange::Deleted;
        if (c == 'A') return VcsChange::Added;
        if (c == 'T') return VcsChange::TypeChanged;
    }
    return VcsChange::Modified;
}

int number_after(std::string_view s, std::string_view word) {
    const auto p = s.find(word);
    if (p == std::string_view::npos) return 0;
    int v = 0;
    for (std::size_t i = p + word.size(); i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) v = v * 10 + (s[i] - '0');
    return v;
}

} // namespace

std::string_view merge_attribute_patterns_text() noexcept { return kPatterns; }

std::string gitattributes_block() {
    std::string s(kBegin);
    s += "\n# Scenes, prefabs and other Gamut JSON assets merge object by object, not line by line.\n"
         "# Takes effect after `gamut merge install` registers the driver in this clone.\n";
    std::istringstream lines{std::string(kPatterns)};
    for (std::string line; std::getline(lines, line);) s += line + " merge=gamut\n";
    s += kEnd;
    s += "\n";
    return s;
}

Result<bool> ensure_gitattributes(const fs::Path& root) {
    const fs::Path path = root / ".gitattributes";
    std::string text;
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) {
        auto existing = fs::read_text(path);
        if (!existing) return std::move(existing).error();
        text = std::move(*existing);
        if (text.find(kBegin) != std::string::npos) return false;
        if (!text.empty() && text.back() != '\n') text += '\n';
        if (!text.empty()) text += '\n';
    }
    text += gitattributes_block();
    GAMUT_TRY_STATUS(fs::write_text_atomic(path, text));
    return true;
}

std::string merge_driver_command(const fs::Path& executable) {
    return "\"" + executable.generic_string() + "\" merge %O %A %B --output %A --name %P";
}

Result<MergeDriverInstall> install_merge_driver(const fs::Path& root, const fs::Path& executable) {
    MergeDriverInstall r;
    auto changed = ensure_gitattributes(root);
    if (!changed) return std::move(changed).error();
    r.attributes_changed = *changed;
    const auto inside = git_first_line(root, {"rev-parse", "--is-inside-work-tree"});
    if (!inside) {
        r.message = "git was not found on PATH; .gitattributes is ready, run `gamut merge install` again once git is installed";
        return r;
    }
    if (inside->first != 0 || inside->second != "true") {
        r.message = "not inside a git repository; .gitattributes is ready, run `gamut merge install` again after `git init`";
        return r;
    }
    const auto name = git_first_line(root, {"config", "merge.gamut.name", "Gamut scene and asset merge"});
    const auto driver = git_first_line(root, {"config", "merge.gamut.driver", merge_driver_command(executable)});
    if (!name || !driver || name->first != 0 || driver->first != 0)
        return make_error(ErrorCode::IoError, "git config failed in " + root.string());
    r.git_configured = true;
    r.message = "registered the Gamut merge driver in this clone's git config";
    return r;
}

Result<GitRun> run_git(const fs::Path& cwd, const std::vector<std::string>& args, int timeout_ms) {
    auto git = process::find_executable("git");
    if (!git) return make_error(ErrorCode::NotFound, "git was not found on PATH");
    process::LaunchOptions o;
    o.args.push_back(*git);
    o.args.insert(o.args.end(), args.begin(), args.end());
    o.working_directory = cwd.string();
    o.stderr_to_stdout = true;
    auto child = process::ChildProcess::spawn(o);
    if (!child) return std::move(child).error();
    (*child)->close_stdin(); // never wait for input
    auto out = (*child)->read_to_end(timeout_ms);
    if (!out) return std::move(out).error();
    if (!*out) {
        (*child)->kill();
        return make_error(ErrorCode::Cancelled, std::format("git {} took longer than {} s", args.empty() ? std::string() : args.front(), timeout_ms / 1000));
    }
    const auto code = (*child)->wait(timeout_ms);
    if (!code) return make_error(ErrorCode::Cancelled, "git did not exit");
    return GitRun{*code, std::move(**out)};
}

const char* to_string(VcsChange change) noexcept {
    switch (change) {
    case VcsChange::Modified: return "modified";
    case VcsChange::Added: return "added";
    case VcsChange::Deleted: return "deleted";
    case VcsChange::Renamed: return "renamed";
    case VcsChange::Copied: return "copied";
    case VcsChange::TypeChanged: return "type changed";
    case VcsChange::Untracked: return "new";
    case VcsChange::Conflicted: return "conflict";
    }
    return "modified";
}

VcsStatus parse_git_status(std::string_view text) {
    VcsStatus st;
    st.git_found = true;
    st.repository = true;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) nl = text.size();
        std::string_view line = text.substr(pos, nl - pos);
        pos = nl + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.starts_with("## ")) {
            std::string_view h = line.substr(3);
            std::string_view counts;
            if (const auto b = h.find(" ["); b != std::string_view::npos) {
                counts = h.substr(b);
                h = h.substr(0, b);
            }
            if (h.starts_with("No commits yet on ")) {
                st.no_commits = true;
                st.branch = std::string(h.substr(18));
            } else if (h.starts_with("Initial commit on ")) {
                st.no_commits = true;
                st.branch = std::string(h.substr(18));
            } else if (h.starts_with("HEAD (no branch)")) {
                st.branch.clear();
            } else if (const auto d = h.find("..."); d != std::string_view::npos) {
                st.branch = std::string(h.substr(0, d));
                st.upstream = std::string(h.substr(d + 3));
            } else {
                st.branch = std::string(h);
            }
            st.ahead = number_after(counts, "ahead ");
            st.behind = number_after(counts, "behind ");
            continue;
        }
        if (line.size() < 4 || line[2] != ' ') continue;
        VcsFile f;
        f.index = line[0];
        f.worktree = line[1];
        f.change = classify(f.index, f.worktree);
        std::string_view p = line.substr(3);
        if (f.change == VcsChange::Renamed || f.change == VcsChange::Copied) {
            // "from -> to"; a quoted name never contains an unescaped " -> " outside its quotes
            if (const auto arrow = p.find(" -> "); arrow != std::string_view::npos) {
                f.from = unquote(p.substr(0, arrow));
                p = p.substr(arrow + 4);
            }
        }
        f.path = unquote(p);
        st.files.push_back(std::move(f));
    }
    return st;
}

Result<VcsStatus> vcs_status(const fs::Path& root) {
    auto inside = run_git(root, {"rev-parse", "--is-inside-work-tree"}, 10000);
    if (!inside) {
        if (inside.error().code == ErrorCode::NotFound) return VcsStatus{};
        return std::move(inside).error();
    }
    if (!inside->ok() || trim(inside->output) != "true") {
        VcsStatus st;
        st.git_found = true;
        return st;
    }
    auto r = run_git(root, {"-c", "core.quotePath=false", "status", "--porcelain=v1", "-b", "--untracked-files=all"});
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "git status failed: " + trim(r->output));
    VcsStatus st = parse_git_status(r->output);
    if (auto prefix = run_git(root, {"rev-parse", "--show-prefix"}, 10000); prefix && prefix->ok()) st.prefix = trim(prefix->output);
    return st;
}

Result<std::string> vcs_head_text(const fs::Path& root, std::string_view path, std::size_t max_bytes) {
    if (path.empty() || path.find('\n') != std::string_view::npos) return make_error(ErrorCode::InvalidArgument, "bad path");
    auto r = run_git(root, {"cat-file", "blob", "HEAD:" + std::string(path)});
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::NotFound, std::string(path) + " is not in the last commit");
    if (r->output.size() > max_bytes) return make_error(ErrorCode::LimitExceeded, std::string(path) + " is too large to compare");
    return std::move(r->output);
}

Status vcs_init(const fs::Path& root, const fs::Path& executable) {
    auto r = run_git(root, {"init"});
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "git init failed: " + trim(r->output));
    auto m = install_merge_driver(root, executable);
    if (!m) return std::move(m).error();
    return {};
}

Result<std::string> vcs_commit(const fs::Path& root, std::string_view message, const std::vector<std::string>& paths) {
    const std::string msg = trim(std::string(message));
    if (msg.empty()) return make_error(ErrorCode::InvalidArgument, "write a commit message first");
    auto top = run_git(root, {"rev-parse", "--show-toplevel"}, 10000);
    if (!top) return std::move(top).error();
    if (!top->ok()) return make_error(ErrorCode::InvalidArgument, "not inside a git repository");
    const fs::Path repo = fs::Path(trim(top->output));
    std::vector<std::string> add{"add", "-A", "--"};
    if (paths.empty()) add.emplace_back(".");
    for (const std::string& p : paths) {
        if (p.empty() || p.starts_with("-") || p.find("..") != std::string::npos) return make_error(ErrorCode::InvalidArgument, "bad path: " + p);
        add.push_back(p);
    }
    auto staged = run_git(repo, add);
    if (!staged) return std::move(staged).error();
    if (!staged->ok()) return make_error(ErrorCode::IoError, "git add failed: " + trim(staged->output));
    std::vector<std::string> commit{"commit", "-m", msg};
    if (!paths.empty()) {
        commit.emplace_back("--");
        commit.insert(commit.end(), paths.begin(), paths.end());
    }
    auto c = run_git(repo, commit);
    if (!c) return std::move(c).error();
    if (!c->ok()) return make_error(ErrorCode::IoError, trim(c->output));
    auto head = run_git(repo, {"rev-parse", "--short", "HEAD"}, 10000);
    if (!head || !head->ok()) return std::string();
    return trim(head->output);
}

Result<std::string> vcs_pull(const fs::Path& root, int timeout_ms) {
    auto r = run_git(root, {"-c", "credential.interactive=never", "pull", "--ff-only"}, timeout_ms);
    if (!r) return std::move(r).error();
    std::string out = trim(r->output);
    if (!r->ok()) {
        if (out.find("Not possible to fast-forward") != std::string::npos || out.find("diverg") != std::string::npos)
            return make_error(ErrorCode::Unsupported, "your branch and the remote both have new commits; merge them with `git pull --no-rebase` "
                                                      "(scenes merge through the Gamut driver) and review any conflicts");
        return make_error(ErrorCode::IoError, out.empty() ? std::string("git pull failed") : out);
    }
    return out;
}

Status vcs_discard(const fs::Path& root, const std::vector<std::string>& paths) {
    if (paths.empty()) return {};
    auto top = run_git(root, {"rev-parse", "--show-toplevel"}, 10000);
    if (!top) return std::move(top).error();
    if (!top->ok()) return make_error(ErrorCode::InvalidArgument, "not inside a git repository");
    const fs::Path repo = fs::Path(trim(top->output));
    auto st = vcs_status(root);
    if (!st) return std::move(st).error();
    std::vector<std::string> tracked{"restore", "--staged", "--worktree", "--source=HEAD", "--"};
    std::vector<fs::Path> untracked;
    for (const std::string& p : paths) {
        if (p.empty() || p.starts_with("-") || p.find("..") != std::string::npos) return make_error(ErrorCode::InvalidArgument, "bad path: " + p);
        const auto it = std::find_if(st->files.begin(), st->files.end(), [&](const VcsFile& f) { return f.path == p; });
        if (it == st->files.end()) continue;
        if (it->change == VcsChange::Untracked) untracked.push_back(repo / p);
        else if (it->change == VcsChange::Added && it->worktree != 'D') {
            // staged new file: unstage, then delete it like an untracked one
            auto rm = run_git(repo, {"rm", "--cached", "-q", "--", p});
            if (!rm || !rm->ok()) return make_error(ErrorCode::IoError, "could not unstage " + p);
            untracked.push_back(repo / p);
        } else tracked.push_back(p);
    }
    if (tracked.size() > 5) {
        auto r = run_git(repo, tracked);
        if (!r) return std::move(r).error();
        if (!r->ok()) return make_error(ErrorCode::IoError, "git restore failed: " + trim(r->output));
    }
    for (const fs::Path& f : untracked) {
        std::error_code ec;
        std::filesystem::remove(f, ec);
        if (ec) return make_error(ErrorCode::IoError, "could not delete " + f.string() + ": " + ec.message());
    }
    return {};
}

// ---- Git LFS locks (ADR-0608) ----------------------------------------------------------------

namespace {

void read_locks(const json::Value& arr, bool ours, std::vector<VcsLock>& out) {
    if (!arr.is_array()) return;
    for (std::size_t i = 0; i < arr.size(); ++i) {
        const json::Value& l = arr[i];
        if (!l.is_object()) continue;
        VcsLock k;
        k.id = l["id"].is_number() ? std::to_string(l["id"].as_int()) : l["id"].as_string_or("");
        k.path = l["path"].as_string_or("");
        if (k.path.empty()) continue;
        k.owner = l["owner"]["name"].as_string_or("");
        k.locked_at = l["locked_at"].as_string_or("");
        k.ours = ours;
        out.push_back(std::move(k));
    }
}

Status check_lock_path(std::string_view p) {
    if (p.empty() || p.starts_with("-") || p.starts_with("/") || p.find("..") != std::string_view::npos ||
        p.find('\n') != std::string_view::npos || p.find('\\') != std::string_view::npos)
        return make_error(ErrorCode::InvalidArgument, std::format("bad lock path: {}", p));
    return {};
}

// git-lfs prints its own messages; the last non-empty line is the useful one.
std::string last_line(const std::string& text) {
    std::string t = trim(text);
    const std::size_t nl = t.rfind('\n');
    return nl == std::string::npos ? t : t.substr(nl + 1);
}

Result<fs::Path> repo_top(const fs::Path& root) {
    auto top = run_git(root, {"rev-parse", "--show-toplevel"}, 10000);
    if (!top) return std::move(top).error();
    if (!top->ok()) return make_error(ErrorCode::InvalidArgument, "not inside a git repository");
    return fs::Path(trim(top->output));
}

} // namespace

std::vector<VcsLock> parse_lfs_locks(std::string_view json_text) {
    std::vector<VcsLock> out;
    auto v = json::parse(json_text);
    if (!v) return out;
    if (v->is_array()) read_locks(*v, false, out);
    else if (v->is_object()) {
        read_locks((*v)["ours"], true, out);
        read_locks((*v)["theirs"], false, out);
    }
    std::sort(out.begin(), out.end(), [](const VcsLock& a, const VcsLock& b) { return a.path < b.path; });
    return out;
}

bool lfs_available(const fs::Path& root) {
    auto r = run_git(root, {"lfs", "version"}, 10000);
    return r && r->ok();
}

Result<std::vector<VcsLock>> vcs_locks(const fs::Path& root, int timeout_ms) {
    auto top = repo_top(root);
    if (!top) return std::move(top).error();
    if (!lfs_available(*top)) return make_error(ErrorCode::NotFound, "Git LFS is not installed (https://git-lfs.com)");
    // --verify splits ours/theirs but needs push access; fall back to the plain list.
    if (auto r = run_git(*top, {"lfs", "locks", "--verify", "--json"}, timeout_ms); r && r->ok()) {
        const std::size_t b = r->output.find('{');
        if (b != std::string::npos) return parse_lfs_locks(std::string_view(r->output).substr(b));
    }
    auto r = run_git(*top, {"lfs", "locks", "--json"}, timeout_ms);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "could not list locks: " + last_line(r->output));
    const std::size_t b = r->output.find('[');
    return parse_lfs_locks(b == std::string::npos ? std::string_view{} : std::string_view(r->output).substr(b));
}

Result<VcsLock> vcs_lock(const fs::Path& root, std::string_view path, int timeout_ms) {
    if (auto ok = check_lock_path(path); !ok) return std::move(ok).error();
    auto top = repo_top(root);
    if (!top) return std::move(top).error();
    if (!lfs_available(*top)) return make_error(ErrorCode::NotFound, "Git LFS is not installed (https://git-lfs.com)");
    auto r = run_git(*top, {"lfs", "lock", "--json", "--", std::string(path)}, timeout_ms);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, std::format("could not lock {}: {}", path, last_line(r->output)));
    // git-lfs prints a one-element array (older versions an object).
    const std::size_t b = r->output.find_first_of("[{");
    std::vector<VcsLock> one;
    if (b != std::string::npos) {
        const std::string_view text = std::string_view(r->output).substr(b);
        if (text.front() == '[') one = parse_lfs_locks(text);
        else if (auto v = json::parse(text); v && v->is_object()) {
            json::Value arr = json::Value::array();
            arr.push(*v);
            read_locks(arr, true, one);
        }
    }
    for (VcsLock& l : one) l.ours = true;
    if (one.empty()) return VcsLock{.path = std::string(path), .ours = true};
    return one.front();
}

Status vcs_unlock(const fs::Path& root, std::string_view path, bool force, int timeout_ms) {
    if (auto ok = check_lock_path(path); !ok) return ok;
    auto top = repo_top(root);
    if (!top) return std::move(top).error();
    if (!lfs_available(*top)) return make_error(ErrorCode::NotFound, "Git LFS is not installed (https://git-lfs.com)");
    std::vector<std::string> args{"lfs", "unlock"};
    if (force) args.emplace_back("--force");
    args.emplace_back("--");
    args.emplace_back(path);
    auto r = run_git(*top, args, timeout_ms);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, std::format("could not unlock {}: {}", path, last_line(r->output)));
    return {};
}

const VcsLock* find_lock(const std::vector<VcsLock>& locks, std::string_view path) noexcept {
    for (const VcsLock& l : locks)
        if (l.path == path) return &l;
    return nullptr;
}

// ---- push, branches, history and line diffs (ADR-1050) ---------------------------------------

namespace {

std::vector<std::string> split_lines(std::string_view text) {
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) nl = text.size();
        std::string_view line = text.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        out.emplace_back(line);
        pos = nl + 1;
    }
    return out;
}

Result<std::string> current_branch(const fs::Path& root) {
    auto r = run_git(root, {"symbolic-ref", "--quiet", "--short", "HEAD"}, 10000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::InvalidArgument, "no branch is checked out (detached HEAD); switch to a branch first");
    return trim(r->output);
}

bool has_head(const fs::Path& root) {
    auto r = run_git(root, {"rev-parse", "--verify", "--quiet", "HEAD"}, 10000);
    return r && r->ok();
}

bool is_hash(std::string_view s) {
    if (s.size() < 4 || s.size() > 64) return false;
    return std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); });
}

} // namespace

Result<VcsPushResult> vcs_push(const fs::Path& root, int timeout_ms) {
    auto branch = current_branch(root);
    if (!branch) return std::move(branch).error();
    if (!has_head(root)) return make_error(ErrorCode::InvalidArgument, "commit something before pushing");
    VcsPushResult out;
    out.branch = *branch;
    std::vector<std::string> args{"-c", "credential.interactive=never", "push"};
    auto up = run_git(root, {"rev-parse", "--abbrev-ref", "--symbolic-full-name", "@{u}"}, 10000);
    if (up && up->ok()) {
        const std::string u = trim(up->output);
        out.remote = u.substr(0, u.find('/'));
    } else {
        auto remotes = run_git(root, {"remote"}, 10000);
        if (!remotes) return std::move(remotes).error();
        std::vector<std::string> names;
        for (std::string& n : split_lines(remotes->output))
            if (!trim(n).empty()) names.push_back(trim(n));
        if (names.empty())
            return make_error(ErrorCode::InvalidArgument, "this repository has no remote to push to; add one with `git remote add origin <url>`");
        if (names.size() == 1) out.remote = names.front();
        else if (std::find(names.begin(), names.end(), "origin") != names.end()) out.remote = "origin";
        else {
            std::string list;
            for (const std::string& n : names) list += (list.empty() ? "" : ", ") + n;
            return make_error(ErrorCode::InvalidArgument,
                              std::format("several remotes ({}) and none named origin; push once with `git push -u <remote> {}`", list, out.branch));
        }
        out.set_upstream = true;
        args.insert(args.end(), {"-u", out.remote, out.branch});
    }
    auto r = run_git(root, args, timeout_ms);
    if (!r) return std::move(r).error();
    const std::string text = trim(r->output);
    if (!r->ok()) {
        if (text.find("[rejected]") != std::string::npos || text.find("non-fast-forward") != std::string::npos ||
            text.find("fetch first") != std::string::npos)
            return make_error(ErrorCode::Unsupported, "the remote has commits you do not have yet; Pull first, then push again");
        const auto lines = split_lines(text);
        std::string msg;
        for (const std::string& l : lines)
            if (l.starts_with("fatal:") || l.starts_with("error:") || l.starts_with("remote:")) msg = l;
        if (msg.empty()) msg = lines.empty() ? std::string("git push failed") : lines.back();
        return make_error(ErrorCode::IoError, msg);
    }
    const auto lines = split_lines(text);
    out.output = lines.empty() ? std::string("Everything up-to-date") : trim(lines.back());
    return out;
}

Result<std::vector<VcsBranch>> vcs_branches(const fs::Path& root) {
    auto r = run_git(root, {"for-each-ref", "--format=%(refname:short)%1f%(HEAD)%1f%(upstream:short)", "refs/heads"}, 10000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "git for-each-ref failed: " + trim(r->output));
    std::vector<VcsBranch> out;
    for (const std::string& line : split_lines(r->output)) {
        const auto a = line.find('\x1f');
        if (a == std::string::npos) continue;
        const auto b = line.find('\x1f', a + 1);
        VcsBranch br;
        br.name = line.substr(0, a);
        br.current = line.substr(a + 1, b == std::string::npos ? std::string::npos : b - a - 1) == "*";
        if (b != std::string::npos) br.upstream = line.substr(b + 1);
        if (!br.name.empty()) out.push_back(std::move(br));
    }
    std::sort(out.begin(), out.end(), [](const VcsBranch& x, const VcsBranch& y) {
        if (x.current != y.current) return x.current;
        return x.name < y.name;
    });
    return out;
}

bool vcs_valid_branch_name(const fs::Path& root, std::string_view name) {
    if (name.empty() || name.starts_with("-") || name.size() > 200 || name.find_first_of(" \t\n\r") != std::string_view::npos) return false;
    auto r = run_git(root, {"check-ref-format", "--branch", std::string(name)}, 10000);
    return r && r->ok();
}

Status vcs_create_branch(const fs::Path& root, std::string_view name) {
    if (!vcs_valid_branch_name(root, name)) return make_error(ErrorCode::InvalidArgument, std::format("'{}' is not a valid branch name", name));
    if (auto exists = run_git(root, {"show-ref", "--verify", "--quiet", "refs/heads/" + std::string(name)}, 10000); exists && exists->ok())
        return make_error(ErrorCode::InvalidArgument, std::format("a branch named {} already exists", name));
    auto r = run_git(root, {"switch", "-c", std::string(name)}, 30000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "could not create the branch: " + trim(r->output));
    return {};
}

Status vcs_switch_branch(const fs::Path& root, std::string_view name) {
    if (name.empty() || name.starts_with("-")) return make_error(ErrorCode::InvalidArgument, "bad branch name");
    auto exists = run_git(root, {"show-ref", "--verify", "--quiet", "refs/heads/" + std::string(name)}, 10000);
    if (!exists) return std::move(exists).error();
    if (!exists->ok()) return make_error(ErrorCode::NotFound, std::format("there is no local branch named {}", name));
    auto st = vcs_status(root);
    if (!st) return std::move(st).error();
    if (st->branch == name) return {};
    const std::size_t changed =
        static_cast<std::size_t>(std::count_if(st->files.begin(), st->files.end(), [](const VcsFile& f) { return f.change != VcsChange::Untracked; }));
    if (changed)
        return make_error(ErrorCode::InvalidArgument, std::format("{} file{} changed since the last commit; commit or discard {} before switching branch",
                                                                  changed, changed == 1 ? " has" : "s have", changed == 1 ? "it" : "them"));
    auto r = run_git(root, {"switch", std::string(name)}, 60000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "could not switch branch: " + trim(r->output));
    return {};
}

namespace {

Result<std::size_t> tracked_changes(const fs::Path& root) {
    auto st = vcs_status(root);
    if (!st) return std::move(st).error();
    return static_cast<std::size_t>(
        std::count_if(st->files.begin(), st->files.end(), [](const VcsFile& f) { return f.change != VcsChange::Untracked; }));
}

bool local_branch_exists(const fs::Path& root, std::string_view name) {
    auto r = run_git(root, {"show-ref", "--verify", "--quiet", "refs/heads/" + std::string(name)}, 10000);
    return r && r->ok();
}

} // namespace

Status vcs_delete_branch(const fs::Path& root, std::string_view name, bool force) {
    if (name.empty() || name.starts_with("-")) return make_error(ErrorCode::InvalidArgument, "bad branch name");
    if (!local_branch_exists(root, name)) return make_error(ErrorCode::NotFound, std::format("there is no local branch named {}", name));
    auto st = vcs_status(root);
    if (!st) return std::move(st).error();
    if (st->branch == name) return make_error(ErrorCode::InvalidArgument, "you cannot delete the branch you are on; switch to another one first");
    auto r = run_git(root, {"branch", force ? "-D" : "-d", "--", std::string(name)}, 30000);
    if (!r) return std::move(r).error();
    if (!r->ok()) {
        if (r->output.find("not fully merged") != std::string::npos)
            return make_error(ErrorCode::Unsupported, std::format("{} has commits that are not in {}; merge it first, or force the delete "
                                                                  "to throw those commits away",
                                                                  name, st->branch.empty() ? std::string("this branch") : st->branch));
        return make_error(ErrorCode::IoError, "could not delete the branch: " + trim(r->output));
    }
    return {};
}

Status vcs_rename_branch(const fs::Path& root, std::string_view from, std::string_view to) {
    if (from.empty() || from.starts_with("-")) return make_error(ErrorCode::InvalidArgument, "bad branch name");
    if (!local_branch_exists(root, from)) return make_error(ErrorCode::NotFound, std::format("there is no local branch named {}", from));
    if (from == to) return {};
    if (!vcs_valid_branch_name(root, to)) return make_error(ErrorCode::InvalidArgument, std::format("'{}' is not a valid branch name", to));
    if (local_branch_exists(root, to)) return make_error(ErrorCode::AlreadyExists, std::format("a branch named {} already exists", to));
    auto r = run_git(root, {"branch", "-m", "--", std::string(from), std::string(to)}, 30000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "could not rename the branch: " + trim(r->output));
    return {};
}

Result<std::vector<std::string>> vcs_remote_only_branches(const fs::Path& root) {
    auto r = run_git(root, {"for-each-ref", "--format=%(refname:short)%09%(symref)", "refs/remotes"}, 30000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "could not list remote branches: " + trim(r->output));
    auto remotes = run_git(root, {"remote"}, 10000);
    std::vector<std::string> names;
    if (remotes && remotes->ok()) {
        std::istringstream rin(remotes->output);
        for (std::string n; std::getline(rin, n);)
            if (!trim(n).empty()) names.push_back(trim(n));
    }
    std::vector<std::string> out;
    std::istringstream in(r->output);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::size_t tab = line.find('\t');
        const std::string ref = line.substr(0, tab);
        if (tab != std::string::npos && !trim(line.substr(tab + 1)).empty()) continue; // origin/HEAD -> origin/main
        if (ref.empty() || ref.find('/') == std::string::npos) continue;               // "origin" alone is origin/HEAD
        std::size_t remote_len = 0; // the longest remote name the ref starts with ("team/a" before "team")
        for (const std::string& n : names)
            if (ref.starts_with(n + "/") && n.size() > remote_len) remote_len = n.size();
        const std::string local = ref.substr(remote_len ? remote_len + 1 : ref.find('/') + 1);
        if (local == "HEAD" || local_branch_exists(root, local)) continue;
        out.push_back(ref);
    }
    std::sort(out.begin(), out.end());
    return out;
}

Result<std::string> vcs_checkout_remote_branch(const fs::Path& root, std::string_view remote_branch) {
    auto list = vcs_remote_only_branches(root);
    if (!list) return std::move(list).error();
    if (std::find(list->begin(), list->end(), remote_branch) == list->end())
        return make_error(ErrorCode::NotFound, std::format("{} is not a remote branch without a local one", remote_branch));
    auto changed = tracked_changes(root);
    if (!changed) return std::move(changed).error();
    if (*changed)
        return make_error(ErrorCode::InvalidArgument, std::format("{} file{} changed since the last commit; commit, stash or discard {} before switching branch",
                                                                  *changed, *changed == 1 ? " has" : "s have", *changed == 1 ? "it" : "them"));
    auto r = run_git(root, {"switch", "--track", std::string(remote_branch)}, 60000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "could not check out the branch: " + trim(r->output));
    auto st = vcs_status(root);
    if (!st) return std::move(st).error();
    return st->branch;
}

Result<std::vector<VcsStash>> vcs_stashes(const fs::Path& root) {
    auto r = run_git(root, {"stash", "list", "--format=%gd%x1f%gs%x1f%cr"}, 30000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "could not list stashes: " + trim(r->output));
    std::vector<VcsStash> out;
    std::istringstream in(r->output);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::size_t a = line.find('\x1f');
        const std::size_t b = a == std::string::npos ? std::string::npos : line.find('\x1f', a + 1);
        if (b == std::string::npos || !line.starts_with("stash@{")) continue;
        VcsStash st;
        st.index = static_cast<std::size_t>(std::strtoull(line.c_str() + 7, nullptr, 10));
        st.message = line.substr(a + 1, b - a - 1);
        st.when = line.substr(b + 1);
        // "On <branch>: msg" / "WIP on <branch>: <hash> <subject>"
        std::string_view m = st.message;
        if (m.starts_with("WIP on ")) m.remove_prefix(7);
        else if (m.starts_with("On ")) m.remove_prefix(3);
        else m = {};
        if (const std::size_t colon = m.find(':'); colon != std::string_view::npos) st.branch = std::string(m.substr(0, colon));
        out.push_back(std::move(st));
    }
    return out;
}

Status vcs_stash(const fs::Path& root, std::string_view message, bool include_untracked) {
    if (vcs_merge_in_progress(root)) return make_error(ErrorCode::InvalidArgument, "finish or abort the merge before stashing");
    auto st = vcs_status(root);
    if (!st) return std::move(st).error();
    const bool any = std::any_of(st->files.begin(), st->files.end(),
                                 [&](const VcsFile& f) { return include_untracked || f.change != VcsChange::Untracked; });
    if (!any) return make_error(ErrorCode::InvalidArgument, "there are no changes to stash");
    std::vector<std::string> args = {"stash", "push"};
    if (include_untracked) args.push_back("--include-untracked");
    if (!message.empty()) {
        args.push_back("-m");
        args.emplace_back(message);
    }
    auto r = run_git(root, args, 120000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "could not stash: " + trim(r->output));
    return {};
}

namespace {
Status check_stash_index(const fs::Path& root, std::size_t index) {
    auto list = vcs_stashes(root);
    if (!list) return std::move(list).error();
    if (std::none_of(list->begin(), list->end(), [&](const VcsStash& s) { return s.index == index; }))
        return make_error(ErrorCode::NotFound, std::format("there is no stash {}", index));
    return {};
}
} // namespace

Result<VcsStashApply> vcs_stash_apply(const fs::Path& root, std::size_t index, bool pop) {
    if (auto ok = check_stash_index(root, index); !ok) return std::move(ok).error();
    if (vcs_merge_in_progress(root)) return make_error(ErrorCode::InvalidArgument, "finish or abort the merge before applying a stash");
    auto changed = tracked_changes(root);
    if (!changed) return std::move(changed).error();
    if (*changed)
        return make_error(ErrorCode::InvalidArgument,
                          std::format("{} file{} changed since the last commit; commit, stash or discard {} before applying a stash", *changed,
                                      *changed == 1 ? " has" : "s have", *changed == 1 ? "it" : "them"));
    const std::string ref = std::format("stash@{{{}}}", index);
    auto r = run_git(root, {"stash", pop ? "pop" : "apply", ref}, 120000);
    if (!r) return std::move(r).error();
    VcsStashApply out;
    out.output = trim(r->output);
    if (const std::size_t nl = out.output.rfind('\n'); nl != std::string::npos) out.output = out.output.substr(nl + 1);
    auto conflicts = vcs_conflicted_files(root);
    if (conflicts) out.conflicts = std::move(*conflicts);
    if (!r->ok() && out.conflicts.empty()) return make_error(ErrorCode::IoError, "could not apply the stash: " + trim(r->output));
    return out;
}

Result<std::vector<std::string>> vcs_stash_untracked_files(const fs::Path& root, std::size_t index) {
    if (auto ok = check_stash_index(root, index); !ok) return std::move(ok).error();
    const std::string third = std::format("stash@{{{}}}^3", index);
    std::vector<std::string> out;
    if (auto has = run_git(root, {"rev-parse", "--verify", "--quiet", third}, 10000); !has || !has->ok()) return out; // none stashed
    auto r = run_git(root, {"-c", "core.quotePath=false", "ls-tree", "-r", "-z", "--name-only", "--full-tree", third}, 30000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "could not list the stash's new files: " + trim(r->output));
    for (std::size_t at = 0; at < r->output.size();) {
        const std::size_t z = r->output.find('\0', at);
        std::string name = r->output.substr(at, z == std::string::npos ? std::string::npos : z - at);
        if (!name.empty()) out.push_back(std::move(name));
        at = z == std::string::npos ? r->output.size() : z + 1;
    }
    return out;
}

Status vcs_stash_drop(const fs::Path& root, std::size_t index) {
    if (auto ok = check_stash_index(root, index); !ok) return ok;
    auto r = run_git(root, {"stash", "drop", std::format("stash@{{{}}}", index)}, 30000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "could not drop the stash: " + trim(r->output));
    return {};
}

bool vcs_merge_in_progress(const fs::Path& root) {
    auto r = run_git(root, {"rev-parse", "-q", "--verify", "MERGE_HEAD"}, 10000);
    return r && r->ok() && !trim(r->output).empty();
}

Status vcs_merge_abort(const fs::Path& root) {
    if (!vcs_merge_in_progress(root)) return make_error(ErrorCode::InvalidArgument, "no merge is in progress");
    auto r = run_git(root, {"merge", "--abort"}, 60000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "could not abort the merge: " + trim(r->output));
    return {};
}

Result<std::vector<std::string>> vcs_conflicted_files(const fs::Path& root) {
    auto u = run_git(root, {"diff", "--name-only", "--diff-filter=U"}, 30000);
    if (!u) return std::move(u).error();
    if (!u->ok()) return make_error(ErrorCode::IoError, "git diff failed: " + trim(u->output));
    std::vector<std::string> out;
    std::string_view rest = u->output;
    while (!rest.empty()) {
        const std::size_t nl = rest.find('\n');
        std::string line = trim(std::string(rest.substr(0, nl)));
        if (!line.empty() && std::find(out.begin(), out.end(), line) == out.end()) out.push_back(std::move(line));
        if (nl == std::string_view::npos) break;
        rest.remove_prefix(nl + 1);
    }
    return out;
}

std::size_t vcs_conflict_marker_line(std::string_view text) {
    std::size_t line = 0;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) nl = text.size();
        std::string_view l = text.substr(pos, nl - pos);
        ++line;
        if (!l.empty() && l.back() == '\r') l.remove_suffix(1);
        const auto marker = [&](std::string_view m) { return l.starts_with(m) && (l.size() == m.size() || l[m.size()] == ' '); };
        // The first marker wins; "=======" alone is a Markdown or reStructuredText underline.
        if (marker("<<<<<<<") || marker(">>>>>>>")) return line;
        pos = nl + 1;
    }
    return 0;
}

Status vcs_resolve_conflict(const fs::Path& root, std::string_view repo_path, VcsResolve how) {
    const std::string p(repo_path);
    if (p.empty() || p.starts_with("-") || p.find("..") != std::string::npos) return make_error(ErrorCode::InvalidArgument, "bad path: " + p);
    if (!vcs_merge_in_progress(root)) return make_error(ErrorCode::InvalidArgument, "no merge is in progress");
    auto conflicted = vcs_conflicted_files(root);
    if (!conflicted) return std::move(conflicted).error();
    if (std::find(conflicted->begin(), conflicted->end(), p) == conflicted->end())
        return make_error(ErrorCode::NotFound, std::format("{} has no conflict to resolve", p));
    auto top = run_git(root, {"rev-parse", "--show-toplevel"}, 10000);
    if (!top) return std::move(top).error();
    if (!top->ok()) return make_error(ErrorCode::InvalidArgument, "not inside a git repository");
    const fs::Path repo = fs::Path(trim(top->output));
    if (how == VcsResolve::AsIs) {
        std::error_code ec;
        if (std::filesystem::exists(repo / p, ec)) {
            auto text = fs::read_text(repo / p);
            if (!text) return std::move(text).error();
            if (const std::size_t line = vcs_conflict_marker_line(*text))
                return make_error(ErrorCode::InvalidArgument, std::format("{} still has a conflict marker on line {}; edit it out first", p, line));
            auto add = run_git(repo, {"add", "--", p}, 30000);
            if (!add) return std::move(add).error();
            if (!add->ok()) return make_error(ErrorCode::IoError, "git add failed: " + trim(add->output));
        } else {
            auto rm = run_git(repo, {"rm", "--quiet", "--cached", "--", p}, 30000);
            if (!rm) return std::move(rm).error();
            if (!rm->ok()) return make_error(ErrorCode::IoError, "git rm failed: " + trim(rm->output));
        }
        return {};
    }
    const char* side = how == VcsResolve::Mine ? "--ours" : "--theirs";
    auto co = run_git(repo, {"checkout", side, "--", p}, 30000);
    if (!co) return std::move(co).error();
    if (!co->ok()) {
        // That side deleted the file: resolving to it deletes the file.
        if (co->output.find("does not have") == std::string::npos)
            return make_error(ErrorCode::IoError, "git checkout failed: " + trim(co->output));
        auto rm = run_git(repo, {"rm", "--quiet", "-f", "--", p}, 30000);
        if (!rm) return std::move(rm).error();
        if (!rm->ok()) return make_error(ErrorCode::IoError, "git rm failed: " + trim(rm->output));
        return {};
    }
    auto add = run_git(repo, {"add", "--", p}, 30000);
    if (!add) return std::move(add).error();
    if (!add->ok()) return make_error(ErrorCode::IoError, "git add failed: " + trim(add->output));
    return {};
}

Result<VcsMergeResult> vcs_merge(const fs::Path& root, std::string_view name) {
    if (name.empty() || name.starts_with("-")) return make_error(ErrorCode::InvalidArgument, "bad branch name");
    if (!local_branch_exists(root, name)) return make_error(ErrorCode::NotFound, std::format("there is no local branch named {}", name));
    if (vcs_merge_in_progress(root)) return make_error(ErrorCode::InvalidArgument, "a merge is already in progress; resolve and commit it, or abort it");
    auto st = vcs_status(root);
    if (!st) return std::move(st).error();
    if (st->branch == name) return make_error(ErrorCode::InvalidArgument, "a branch cannot be merged into itself");
    auto changed = tracked_changes(root);
    if (!changed) return std::move(changed).error();
    if (*changed)
        return make_error(ErrorCode::InvalidArgument, std::format("{} file{} changed since the last commit; commit or discard {} before merging",
                                                                  *changed, *changed == 1 ? " has" : "s have", *changed == 1 ? "it" : "them"));
    auto before = run_git(root, {"rev-parse", "HEAD"}, 10000);
    if (!before) return std::move(before).error();
    auto r = run_git(root, {"-c", "core.editor=true", "merge", "--no-edit", "--", std::string(name)}, 120000);
    if (!r) return std::move(r).error();
    VcsMergeResult out;
    out.output = last_line(r->output);
    if (!r->ok()) {
        auto u = run_git(root, {"diff", "--name-only", "--diff-filter=U"}, 30000);
        if (u && u->ok()) {
            std::string_view rest = u->output;
            while (!rest.empty()) {
                const std::size_t nl = rest.find('\n');
                std::string line = trim(std::string(rest.substr(0, nl)));
                if (!line.empty()) out.conflicts.push_back(std::move(line));
                if (nl == std::string_view::npos) break;
                rest.remove_prefix(nl + 1);
            }
        }
        if (out.conflicts.empty())
            return make_error(ErrorCode::IoError, "git merge failed: " + (out.output.empty() ? std::string("no output") : out.output));
        return out;
    }
    out.up_to_date = r->output.find("Already up to date") != std::string::npos;
    out.fast_forward = r->output.find("Fast-forward") != std::string::npos;
    if (auto h = run_git(root, {"rev-parse", "--short", "HEAD"}, 10000); h && h->ok()) out.commit = trim(h->output);
    return out;
}

std::vector<VcsCommit> parse_git_log(std::string_view text) {
    std::vector<VcsCommit> out;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find('\x1e', pos);
        if (end == std::string_view::npos) end = text.size();
        std::string_view rec = text.substr(pos, end - pos);
        pos = end + 1;
        while (!rec.empty() && (rec.front() == '\n' || rec.front() == '\r')) rec.remove_prefix(1);
        if (rec.empty()) continue;
        std::string_view f[5];
        std::size_t n = 0;
        while (n < 4) {
            const std::size_t sep = rec.find('\x1f');
            if (sep == std::string_view::npos) break;
            f[n++] = rec.substr(0, sep);
            rec.remove_prefix(sep + 1);
        }
        if (n < 4) continue;
        f[4] = rec;
        if (!is_hash(f[0])) continue;
        out.push_back(VcsCommit{std::string(f[0]), std::string(f[1]), std::string(f[2]), std::string(f[3]), std::string(f[4])});
    }
    return out;
}

Result<std::vector<VcsCommit>> vcs_log(const fs::Path& root, std::size_t max_count, std::string_view path) {
    if (!has_head(root)) return std::vector<VcsCommit>{};
    if (max_count == 0) max_count = 1;
    std::vector<std::string> args{"-c", "core.quotePath=false", "log", "-n", std::to_string(std::min<std::size_t>(max_count, 100000)),
                                  "--no-color", "--format=%H%x1f%h%x1f%an%x1f%aI%x1f%s%x1e"};
    if (!path.empty()) {
        if (Status ok = check_lock_path(path); !ok) return std::move(ok).error();
        auto top = repo_top(root);
        if (!top) return std::move(top).error();
        args.insert(args.end(), {"--follow", "--", std::string(path)});
        auto r = run_git(*top, args);
        if (!r) return std::move(r).error();
        if (!r->ok()) return make_error(ErrorCode::IoError, "git log failed: " + trim(r->output));
        return parse_git_log(r->output);
    }
    auto r = run_git(root, args);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "git log failed: " + trim(r->output));
    return parse_git_log(r->output);
}

Status vcs_restore_file(const fs::Path& root, std::string_view commit, std::string_view path) {
    if (!is_hash(commit)) return make_error(ErrorCode::InvalidArgument, "not a commit hash");
    if (Status ok = check_lock_path(path); !ok) return ok;
    auto top = repo_top(root);
    if (!top) return std::move(top).error();
    auto r = run_git(*top, {"restore", "--source=" + std::string(commit), "--staged", "--worktree", "--", std::string(path)});
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, std::format("could not restore {}: {}", path, last_line(r->output)));
    return {};
}

LineDiff parse_unified_diff(std::string_view text, std::size_t max_lines) {
    LineDiff d;
    bool in_hunk = false;
    for (const std::string& line : split_lines(text)) {
        if (line.starts_with("Binary files ") || line == "GIT binary patch") {
            d.binary = true;
            continue;
        }
        if (line.starts_with("diff --git ")) {
            in_hunk = false;
            continue;
        }
        if (line.starts_with("@@")) {
            in_hunk = true;
            if (d.lines.size() >= max_lines) {
                d.truncated = true;
                continue;
            }
            d.lines.push_back({DiffLineKind::Hunk, line});
            continue;
        }
        if (!in_hunk) continue; // index, ---, +++, mode and rename headers
        if (line.empty()) continue;
        const char c = line[0];
        DiffLineKind kind;
        if (c == '+') kind = DiffLineKind::Added, ++d.added;
        else if (c == '-') kind = DiffLineKind::Removed, ++d.removed;
        else if (c == ' ') kind = DiffLineKind::Context;
        else continue; // "\ No newline at end of file"
        if (d.lines.size() >= max_lines) {
            d.truncated = true;
            continue;
        }
        d.lines.push_back({kind, line.substr(1)});
    }
    return d;
}

Result<LineDiff> vcs_line_diff(const fs::Path& root, std::string_view path, std::size_t max_lines) {
    if (Status ok = check_lock_path(path); !ok) return std::move(ok).error();
    auto top = repo_top(root);
    if (!top) return std::move(top).error();
    const bool head = has_head(*top);
    bool tracked = false;
    if (auto ls = run_git(*top, {"ls-files", "--error-unmatch", "--", std::string(path)}, 10000); ls && ls->ok()) tracked = true;
    if (tracked && head) {
        auto r = run_git(*top, {"-c", "core.quotePath=false", "diff", "HEAD", "--no-color", "--no-ext-diff", "--no-textconv", "--", std::string(path)});
        if (!r) return std::move(r).error();
        if (!r->ok()) return make_error(ErrorCode::IoError, "git diff failed: " + last_line(r->output));
        return parse_unified_diff(r->output, max_lines);
    }
    // New file (untracked, or staged before the first commit): every line is added.
    const fs::Path file = *top / fs::Path(std::string(path));
    auto text = fs::read_text(file, 16u << 20);
    if (!text) return std::move(text).error();
    LineDiff d;
    if (text->find('\0') != std::string::npos) {
        d.binary = true;
        return d;
    }
    const auto lines = split_lines(*text);
    d.lines.push_back({DiffLineKind::Hunk, std::format("@@ -0,0 +1,{} @@ new file", lines.size())});
    for (const std::string& l : lines) {
        ++d.added;
        if (d.lines.size() >= max_lines) {
            d.truncated = true;
            continue;
        }
        d.lines.push_back({DiffLineKind::Added, l});
    }
    return d;
}

std::vector<VcsCommitFile> parse_name_status_z(std::string_view text) {
    std::vector<std::string_view> parts;
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t z = text.find('\0', at);
        parts.push_back(text.substr(at, z == std::string_view::npos ? std::string_view::npos : z - at));
        at = z == std::string_view::npos ? text.size() : z + 1;
    }
    std::vector<VcsCommitFile> out;
    for (std::size_t i = 0; i < parts.size();) {
        std::string_view code = parts[i];
        while (!code.empty() && (code.front() == '\n' || code.front() == '\r')) code.remove_prefix(1);
        if (code.empty() || i + 1 >= parts.size()) {
            ++i;
            continue;
        }
        VcsCommitFile f;
        f.status = code.front();
        if ((f.status == 'R' || f.status == 'C') && i + 2 < parts.size()) {
            f.old_path = std::string(parts[i + 1]);
            f.path = std::string(parts[i + 2]);
            i += 3;
        } else {
            f.path = std::string(parts[i + 1]);
            i += 2;
        }
        out.push_back(std::move(f));
    }
    return out;
}

namespace {
Status check_revision(const fs::Path& root, std::string_view rev) {
    if (rev.empty() || rev.starts_with("-")) return make_error(ErrorCode::InvalidArgument, std::format("'{}' is not a commit", rev));
    auto r = run_git(root, {"rev-parse", "--verify", "--quiet", std::string(rev) + "^{commit}"}, 10000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::NotFound, std::format("there is no commit {}", rev));
    return {};
}
} // namespace

Result<std::vector<VcsCommitFile>> vcs_commit_files(const fs::Path& root, std::string_view commit, std::string_view base) {
    auto top = repo_top(root);
    if (!top) return std::move(top).error();
    GAMUT_TRY_STATUS(check_revision(*top, commit));
    if (!base.empty()) GAMUT_TRY_STATUS(check_revision(*top, base));
    std::vector<std::string> args = {"-c", "core.quotePath=false"};
    if (base.empty()) args.insert(args.end(), {"show", "--format=", "--name-status", "-M", "-z", "--diff-merges=first-parent", std::string(commit)});
    else args.insert(args.end(), {"diff", "--name-status", "-M", "-z", std::string(base), std::string(commit)});
    auto r = run_git(*top, args, 60000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "git could not list the commit's files: " + last_line(r->output));
    return parse_name_status_z(r->output);
}

Result<LineDiff> vcs_commit_diff(const fs::Path& root, std::string_view commit, std::string_view path, std::string_view base,
                                 std::size_t max_lines) {
    if (Status ok = check_lock_path(path); !ok) return std::move(ok).error();
    auto top = repo_top(root);
    if (!top) return std::move(top).error();
    GAMUT_TRY_STATUS(check_revision(*top, commit));
    if (!base.empty()) GAMUT_TRY_STATUS(check_revision(*top, base));
    std::vector<std::string> args = {"-c", "core.quotePath=false"};
    if (base.empty())
        args.insert(args.end(), {"show", "--format=", "--no-color", "--no-ext-diff", "--no-textconv", "--diff-merges=first-parent", std::string(commit)});
    else args.insert(args.end(), {"diff", "--no-color", "--no-ext-diff", "--no-textconv", std::string(base), std::string(commit)});
    args.insert(args.end(), {"--", std::string(path)});
    auto r = run_git(*top, args, 60000);
    if (!r) return std::move(r).error();
    if (!r->ok()) return make_error(ErrorCode::IoError, "git diff failed: " + last_line(r->output));
    return parse_unified_diff(r->output, max_lines);
}

} // namespace gamut::project
