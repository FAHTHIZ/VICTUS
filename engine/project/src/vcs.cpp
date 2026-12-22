// SPDX-License-Identifier: Apache-2.0
#include "gamut/project/vcs.hpp"

#include "gamut/core/json.hpp"
#include "gamut/core/process.hpp"

#include <algorithm>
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

} // namespace gamut::project
