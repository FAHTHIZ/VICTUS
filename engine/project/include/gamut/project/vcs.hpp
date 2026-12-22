// SPDX-License-Identifier: Apache-2.0
// Version-control support for projects (ADR-0578): the `.gitattributes` block that routes
// scenes, prefabs and other JSON assets to `gamut merge`, and registering that merge driver in
// a git repository's local config.
#pragma once
#include "gamut/core/fs.hpp"
#include "gamut/core/result.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gamut::project {

// File patterns `gamut merge` understands (JSON documents written by the engine).
[[nodiscard]] std::string_view merge_attribute_patterns_text() noexcept;

// The `.gitattributes` block, starting and ending with marker comments so it can be found again.
[[nodiscard]] std::string gitattributes_block();

// Adds the block to `<root>/.gitattributes` unless the markers are already there. Other lines
// are left untouched. Returns true when the file changed.
[[nodiscard]] Result<bool> ensure_gitattributes(const fs::Path& root);

// The `merge.gamut.driver` command for `executable` (quoted, forward slashes).
[[nodiscard]] std::string merge_driver_command(const fs::Path& executable);

struct MergeDriverInstall {
    bool attributes_changed{false};
    bool git_configured{false};
    std::string message; // what happened, for people
};

// ensure_gitattributes, then `git config merge.gamut.{name,driver}` in the repository holding
// `root` when git is on PATH and `root` is inside a work tree. Without git the attributes are
// still written (they do nothing until the driver is configured) and `message` says so.
[[nodiscard]] Result<MergeDriverInstall> install_merge_driver(const fs::Path& root, const fs::Path& executable);

// ---- git status, diff, commit and pull for Studio's Version Control panel (ADR-0580) ----------
// Everything runs the `git` program found on PATH (no shell, no libgit2), in the project folder,
// with a timeout. Credentials stay with git: pulls use whatever helper or SSH agent git already
// has, and nothing here reads or stores them.

struct GitRun {
    int exit_code{-1};
    std::string output; // stdout and stderr, in order
    [[nodiscard]] bool ok() const noexcept { return exit_code == 0; }
};
// NotFound without git on PATH; Cancelled after `timeout_ms`. GIT_TERMINAL_PROMPT=0 is not set
// (the environment is inherited), so pass `-c credential.interactive=never` style arguments when
// a prompt must not block.
[[nodiscard]] Result<GitRun> run_git(const fs::Path& cwd, const std::vector<std::string>& args, int timeout_ms = 30000);

enum class VcsChange : std::uint8_t { Modified, Added, Deleted, Renamed, Copied, TypeChanged, Untracked, Conflicted };
[[nodiscard]] const char* to_string(VcsChange change) noexcept;

struct VcsFile {
    std::string path;      // relative to the repository root, forward slashes
    std::string from;      // the old path of a rename or copy
    char index{' '};       // porcelain status letters (staged, work tree)
    char worktree{' '};
    VcsChange change{VcsChange::Modified};
    [[nodiscard]] bool staged() const noexcept { return index != ' ' && index != '?'; }
};

struct VcsStatus {
    bool git_found{false};
    bool repository{false};
    std::string branch;   // empty when detached or before the first commit's name is known
    std::string upstream; // e.g. origin/main; empty without one
    int ahead{0}, behind{0};
    bool no_commits{false}; // a fresh repository
    std::string prefix;     // the project folder inside the repository ("" at the root, else "sub/dir/")
    std::vector<VcsFile> files;
};

// Parses `git status --porcelain=v1 -b` (with the `## branch...upstream [ahead N, behind M]`
// header). Quoted paths (C-style escapes) are unquoted.
[[nodiscard]] VcsStatus parse_git_status(std::string_view porcelain);
// Status of the repository holding `root`; `repository` false (not an error) outside one.
[[nodiscard]] Result<VcsStatus> vcs_status(const fs::Path& root);
// The file's text at HEAD (`path` relative to the repository root); NotFound when HEAD has none.
[[nodiscard]] Result<std::string> vcs_head_text(const fs::Path& root, std::string_view path, std::size_t max_bytes = 64u << 20);
// `git init` in `root`, then the merge driver (`executable`) and `.gitattributes`.
[[nodiscard]] Status vcs_init(const fs::Path& root, const fs::Path& executable);
// Stages `paths` (repository-relative; every change when empty), then commits. Returns the new
// commit's short hash. Refuses an empty message. git's own message is returned on failure (for
// example when user.name is not configured).
[[nodiscard]] Result<std::string> vcs_commit(const fs::Path& root, std::string_view message, const std::vector<std::string>& paths = {});
// `git pull --ff-only`: never creates a merge commit or rewrites history; diverged branches are
// reported so people can merge deliberately (scenes then go through the merge driver).
[[nodiscard]] Result<std::string> vcs_pull(const fs::Path& root, int timeout_ms = 120000);
// Restores tracked files to HEAD (`git restore --staged --worktree`) and deletes untracked ones
// among `paths`. Destructive: Studio asks first.
[[nodiscard]] Status vcs_discard(const fs::Path& root, const std::vector<std::string>& paths);

// ---- Git LFS file locks for binary assets (ADR-0608) -----------------------------------------
// `git lfs lock` tells everyone sharing the remote that you are editing a file nobody can merge
// (textures, models, audio). Locks live on the LFS server (GitHub, GitLab, Gitea...), not in git.

struct VcsLock {
    std::string id;
    std::string path;  // repository-relative, forward slashes
    std::string owner; // the server's name for whoever holds it
    std::string locked_at; // RFC 3339 as the server sent it
    bool ours{false};  // held by the current user (from `git lfs locks --verify`)
};

// Parses `git lfs locks --json` (an array) or `--verify --json` ({"ours":[...],"theirs":[...]}).
// Malformed text gives an empty list.
[[nodiscard]] std::vector<VcsLock> parse_lfs_locks(std::string_view json_text);
// True when `git lfs` is installed (`git lfs version` runs).
[[nodiscard]] bool lfs_available(const fs::Path& root);
// Every lock on the remote, `ours` filled in. NotFound without git-lfs; IoError with the server's
// message when the remote has no lock API or cannot be reached.
[[nodiscard]] Result<std::vector<VcsLock>> vcs_locks(const fs::Path& root, int timeout_ms = 30000);
// Locks or unlocks one repository-relative path. `force` unlocks someone else's lock (the server
// decides whether you may). Refuses empty paths, leading '-' and "..".
[[nodiscard]] Result<VcsLock> vcs_lock(const fs::Path& root, std::string_view path, int timeout_ms = 30000);
[[nodiscard]] Status vcs_unlock(const fs::Path& root, std::string_view path, bool force = false, int timeout_ms = 30000);
// The lock on `path` in `locks`, or nullptr.
[[nodiscard]] const VcsLock* find_lock(const std::vector<VcsLock>& locks, std::string_view path) noexcept;

} // namespace gamut::project
