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

// ---- push, branches, history and line diffs (ADR-1050) -----------------------------------------

struct VcsPushResult {
    std::string remote;      // the remote that was pushed to
    std::string branch;      // the local branch
    bool set_upstream{false}; // true when this push created the remote branch and started tracking it
    std::string output;      // git's last line, for people
};
// `git push` of the current branch. Never forces. A branch without an upstream is pushed with
// `-u <remote> <branch>` when the repository has exactly one remote (or one named `origin`);
// otherwise InvalidArgument names the remotes. A rejected push (the remote has commits you do
// not) is Unsupported with advice to pull first. Credentials stay with git
// (`credential.interactive=never`).
[[nodiscard]] Result<VcsPushResult> vcs_push(const fs::Path& root, int timeout_ms = 120000);

struct VcsBranch {
    std::string name;     // short name, e.g. main or feature/hud
    std::string upstream; // e.g. origin/main; empty without one
    bool current{false};
};
// Local branches, current first, then by name. Empty in a repository with no commits.
[[nodiscard]] Result<std::vector<VcsBranch>> vcs_branches(const fs::Path& root);
// True when `name` is a valid new branch name (`git check-ref-format --branch`, and no leading '-').
[[nodiscard]] bool vcs_valid_branch_name(const fs::Path& root, std::string_view name);
// Creates `name` at HEAD and switches to it. Refuses existing names and invalid ones.
[[nodiscard]] Status vcs_create_branch(const fs::Path& root, std::string_view name);
// Switches to the existing local branch `name`. Refuses while tracked files have uncommitted
// changes (commit or discard first) so nothing is carried over or lost; untracked files are kept.
[[nodiscard]] Status vcs_switch_branch(const fs::Path& root, std::string_view name);

// ---- merge and delete branches (ADR-1100) -------------------------------------------------------

// Deletes the local branch `name` (never the current one). Without `force` a branch whose
// commits are not in the current branch is refused (Unsupported) so no work is lost; with it
// the branch goes anyway (`git branch -D`). The remote branch is left alone.
[[nodiscard]] Status vcs_delete_branch(const fs::Path& root, std::string_view name, bool force = false);

// ---- rename branches and stash (ADR-1182) ------------------------------------------------------

// Renames the local branch `from` to `to` (`git branch -m`), the current one included; its
// upstream setting moves with it, the remote branch is left alone. Refuses an existing `to`.
[[nodiscard]] Status vcs_rename_branch(const fs::Path& root, std::string_view from, std::string_view to);

// Remote-tracking branches with no local branch of the same name ("origin/feature/hud"), by name;
// the remotes' HEAD aliases are left out. Run `git fetch` (Pull) to see new ones (ADR-1184).
[[nodiscard]] Result<std::vector<std::string>> vcs_remote_only_branches(const fs::Path& root);
// Creates a local branch tracking `remote_branch` ("origin/feature/hud" -> "feature/hud") and
// switches to it. Refused like vcs_switch_branch while tracked files have uncommitted changes.
// Returns the local branch name.
[[nodiscard]] Result<std::string> vcs_checkout_remote_branch(const fs::Path& root, std::string_view remote_branch);

struct VcsStash {
    std::size_t index{0}; // stash@{index}; 0 is the newest
    std::string message;  // "On main: tuning jump" or git's "WIP on main: ..."
    std::string branch;   // the branch it was made on, when git recorded it
    std::string when;     // relative date, "5 minutes ago"
};
// Stashes, newest first.
[[nodiscard]] Result<std::vector<VcsStash>> vcs_stashes(const fs::Path& root);
// Puts the uncommitted changes (and untracked files when `include_untracked`) aside and returns
// the work tree to the last commit. Refused when there is nothing to stash or a merge is in
// progress. An empty `message` lets git name it.
[[nodiscard]] Status vcs_stash(const fs::Path& root, std::string_view message, bool include_untracked = true);
struct VcsStashApply {
    std::vector<std::string> conflicts; // repository-relative files with conflicts; the stash is kept
    std::string output;
};
// Applies stash@{index} to the work tree; `pop` also drops it when it applied cleanly. Refused
// while tracked files have uncommitted changes, so a conflict never mixes with unsaved work.
[[nodiscard]] Result<VcsStashApply> vcs_stash_apply(const fs::Path& root, std::size_t index, bool pop);
// New (untracked) files stash@{index} holds (ADR-1185); its tracked changes preview with
// vcs_commit_files / vcs_commit_diff on "stash@{index}".
[[nodiscard]] Result<std::vector<std::string>> vcs_stash_untracked_files(const fs::Path& root, std::size_t index);
// Throws stash@{index} away.
[[nodiscard]] Status vcs_stash_drop(const fs::Path& root, std::size_t index);

struct VcsMergeResult {
    bool up_to_date{false};   // nothing to merge
    bool fast_forward{false}; // the current branch just moved ahead
    std::string commit;       // short hash of the new HEAD (the merge commit, or the fast-forward target)
    std::vector<std::string> conflicts; // repository-relative files left with conflicts; the merge stays in progress
    std::string output;       // git's last line
};
// Merges the local branch `name` into the current one (`git merge --no-edit`; scenes go through
// the Gamut merge driver when installed). Refuses while tracked files have uncommitted changes.
// On conflicts the merge stays in progress: fix and commit, or vcs_merge_abort.
[[nodiscard]] Result<VcsMergeResult> vcs_merge(const fs::Path& root, std::string_view name);
// True while a merge waits for its conflicts to be resolved and committed.
[[nodiscard]] bool vcs_merge_in_progress(const fs::Path& root);
// `git merge --abort`: back to the state before the merge.
[[nodiscard]] Status vcs_merge_abort(const fs::Path& root);

// ---- resolve merge conflicts (ADR-1064) ---------------------------------------------------------

enum class VcsResolve : std::uint8_t {
    Mine,   // keep the current branch's version (`git checkout --ours`; deleted there: delete it)
    Theirs, // take the merged branch's version (`git checkout --theirs`; deleted there: delete it)
    AsIs,   // the file as it is now, edited by hand (refused while it still has conflict markers)
};
// Repository-relative files that still have conflicts (`git diff --diff-filter=U`).
[[nodiscard]] Result<std::vector<std::string>> vcs_conflicted_files(const fs::Path& root);
// The 1-based line of the first `<<<<<<<`, `=======` or `>>>>>>>` conflict marker line in
// `text`, or 0 when there is none. `=======` counts only between the other two.
[[nodiscard]] std::size_t vcs_conflict_marker_line(std::string_view text);
// Resolves one conflicted file of the merge in progress and stages it; the merge finishes with
// a commit once every file is resolved. Refuses files that are not conflicted.
[[nodiscard]] Status vcs_resolve_conflict(const fs::Path& root, std::string_view repo_path, VcsResolve how);

// ---- conflict blocks and blame (ADR-1151) -------------------------------------------------------

// One `<<<<<<< ... >>>>>>>` region of a file with conflict markers. Sections keep their line
// endings, so `mine + theirs` is valid text.
struct ConflictBlock {
    std::size_t first_line{0}, last_line{0}; // 1-based lines of the `<<<<<<<` and `>>>>>>>` markers
    std::size_t begin{0}, end{0};            // byte range of the whole region, markers included
    std::string mine_label, theirs_label;    // the text after the markers ("HEAD", "feature")
    std::string mine, base, theirs;          // base only with merge.conflictStyle=diff3/zdiff3
    bool has_base{false};
};
// Every complete block in `text`, in order; unterminated ones are ignored.
[[nodiscard]] std::vector<ConflictBlock> parse_conflict_blocks(std::string_view text);
enum class ConflictPick : std::uint8_t { Mine, Theirs, MineThenTheirs, TheirsThenMine };
[[nodiscard]] const char* to_string(ConflictPick pick) noexcept;
// `text` with block `index` replaced by the chosen side(s). InvalidArgument past the last block.
[[nodiscard]] Result<std::string> resolve_conflict_block(std::string_view text, std::size_t index, ConflictPick pick);
// Reads a repository-relative file of the merge in progress, picks a side of one block and
// writes it back (atomically). Mark it resolved with vcs_resolve_conflict(..., AsIs) afterwards.
[[nodiscard]] Result<std::vector<ConflictBlock>> vcs_conflict_blocks(const fs::Path& root, std::string_view repo_path);
[[nodiscard]] Result<std::size_t> vcs_pick_conflict(const fs::Path& root, std::string_view repo_path, std::size_t index, ConflictPick pick);

struct BlameLine {
    std::size_t line{0};   // 1-based line in the current file
    std::string hash;      // full; all zeros for lines not committed yet
    std::string short_hash;
    std::string author;
    std::string date;      // YYYY-MM-DD in the author's time zone
    std::string summary;   // the commit's subject
    std::string text;      // the line, without its ending
    bool uncommitted{false};
};
// Parses `git blame --porcelain` output.
[[nodiscard]] std::vector<BlameLine> parse_git_blame_porcelain(std::string_view text);
// Who last changed each line of a repository-relative file (work tree contents, so edits not
// committed yet show as uncommitted). InvalidArgument for untracked files or before the first commit.
[[nodiscard]] Result<std::vector<BlameLine>> vcs_blame(const fs::Path& root, std::string_view repo_path, int timeout_ms = 30000);

struct VcsCommit {
    std::string hash;  // full
    std::string short_hash;
    std::string author;
    std::string date;  // ISO 8601 (author date, strict)
    std::string subject;
};
// Parses `git log --format=%H%x1f%h%x1f%an%x1f%aI%x1f%s%x1e` output.
[[nodiscard]] std::vector<VcsCommit> parse_git_log(std::string_view text);
// The newest `max_count` commits of HEAD, or only those touching `path` (repository-relative,
// following renames) when it is not empty. Empty before the first commit.
[[nodiscard]] Result<std::vector<VcsCommit>> vcs_log(const fs::Path& root, std::size_t max_count = 50, std::string_view path = {});
// Puts `path` back to its contents at `commit` in the work tree (and index); the change shows as
// an ordinary modification to review and commit. Refuses a commit that is not a hash.
[[nodiscard]] Status vcs_restore_file(const fs::Path& root, std::string_view commit, std::string_view path);

enum class DiffLineKind : std::uint8_t { Context, Added, Removed, Hunk };
struct DiffLine {
    DiffLineKind kind{DiffLineKind::Context};
    std::string text; // without the leading '+', '-' or ' '
};
struct LineDiff {
    std::vector<DiffLine> lines;
    int added{0}, removed{0};
    bool binary{false};
    bool truncated{false}; // more than the requested number of lines
};
// Parses unified diff text (`git diff` output). File headers are dropped; hunk headers are kept.
[[nodiscard]] LineDiff parse_unified_diff(std::string_view text, std::size_t max_lines = 2000);
// Line-by-line changes of one repository-relative file since the last commit: a tracked file
// against HEAD, a new untracked file as all added lines. Binary files set `binary`.
[[nodiscard]] Result<LineDiff> vcs_line_diff(const fs::Path& root, std::string_view path, std::size_t max_lines = 2000);

// ---- what a commit changed, and diffs between two commits (ADR-1183) --------------------------

struct VcsCommitFile {
    char status{'M'};     // 'A' added, 'M' modified, 'D' deleted, 'R' renamed, 'C' copied, 'T' type change
    std::string path;     // repository-relative (the new path for renames)
    std::string old_path; // renames and copies only
};
// The files `commit` changed against its first parent (everything, for the first commit), or,
// with `base`, everything that differs between `base` and `commit`. Renames are detected.
// Commits are hashes, branch names or other revisions git accepts; a leading '-' is refused.
[[nodiscard]] Result<std::vector<VcsCommitFile>> vcs_commit_files(const fs::Path& root, std::string_view commit, std::string_view base = {});
// Line changes of one repository-relative file in `commit` (against its first parent) or between
// `base` and `commit`.
[[nodiscard]] Result<LineDiff> vcs_commit_diff(const fs::Path& root, std::string_view commit, std::string_view path,
                                               std::string_view base = {}, std::size_t max_lines = 2000);
// Parses `git diff --name-status -z` output.
[[nodiscard]] std::vector<VcsCommitFile> parse_name_status_z(std::string_view text);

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
