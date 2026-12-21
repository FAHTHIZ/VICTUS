// SPDX-License-Identifier: Apache-2.0
// Version-control helpers (ADR-0578 attributes, ADR-0580 status/commit/pull/discard).
#include "doctest.h"
#include "victus/core/fs.hpp"
#include "victus/core/process.hpp"
#include "victus/core/hash.hpp"
#include "victus/project/vcs.hpp"

#include <algorithm>
#include <filesystem>

using namespace victus;
using namespace victus::project;
namespace sfs = std::filesystem;

namespace {
sfs::path fresh(const char* tag) {
    const sfs::path p = sfs::temp_directory_path() / (std::string("victus_vcs_") + tag + "_" + Uuid::generate().to_string().substr(0, 8));
    sfs::create_directories(p);
    return p;
}
const VcsFile* find(const VcsStatus& st, std::string_view path) {
    const auto it = std::find_if(st.files.begin(), st.files.end(), [&](const VcsFile& f) { return f.path == path; });
    return it == st.files.end() ? nullptr : &*it;
}
void git_ok(const sfs::path& dir, const std::vector<std::string>& args) {
    auto r = run_git(dir, args);
    REQUIRE(r);
    INFO(r->output);
    REQUIRE(r->ok());
}
} // namespace

TEST_CASE("vcs: .gitattributes block is added once and keeps other lines") {
    const sfs::path dir = fresh("attr");
    REQUIRE(fs::write_text_atomic(dir / ".gitattributes", "*.png binary\n"));
    auto first = ensure_gitattributes(dir);
    REQUIRE(first);
    CHECK(*first);
    auto again = ensure_gitattributes(dir);
    REQUIRE(again);
    CHECK_FALSE(*again);
    auto text = fs::read_text(dir / ".gitattributes");
    REQUIRE(text);
    CHECK(text->starts_with("*.png binary\n"));
    CHECK(text->find("*.vscene merge=victus") != std::string::npos);
    CHECK(merge_driver_command("/opt/victus/victus").find("merge %O %A %B") != std::string::npos);
    sfs::remove_all(dir);
}

TEST_CASE("vcs: porcelain status parsing (branch header, renames, quoting, conflicts)") {
    const VcsStatus st = parse_git_status("## main...origin/main [ahead 2, behind 1]\n"
                                          " M scenes/main.vscene\n"
                                          "A  scripts/new.luau\n"
                                          "R  old.vmat -> materials/new.vmat\n"
                                          "?? \"assets/caf\\303\\251 \\\"x\\\".png\"\n"
                                          "UU scenes/level.vscene\n"
                                          " D gone.txt\n");
    CHECK(st.repository);
    CHECK(st.branch == "main");
    CHECK(st.upstream == "origin/main");
    CHECK(st.ahead == 2);
    CHECK(st.behind == 1);
    REQUIRE(st.files.size() == 6);
    CHECK(st.files[0].change == VcsChange::Modified);
    CHECK_FALSE(st.files[0].staged());
    CHECK(st.files[1].change == VcsChange::Added);
    CHECK(st.files[1].staged());
    CHECK(st.files[2].change == VcsChange::Renamed);
    CHECK(st.files[2].from == "old.vmat");
    CHECK(st.files[2].path == "materials/new.vmat");
    CHECK(st.files[3].change == VcsChange::Untracked);
    CHECK(st.files[3].path == "assets/caf\xc3\xa9 \"x\".png");
    CHECK(st.files[4].change == VcsChange::Conflicted);
    CHECK(st.files[5].change == VcsChange::Deleted);
    CHECK(std::string(to_string(VcsChange::Untracked)) == "new");

    const VcsStatus fresh_repo = parse_git_status("## No commits yet on main\n?? a.txt\n");
    CHECK(fresh_repo.no_commits);
    CHECK(fresh_repo.branch == "main");
    CHECK(parse_git_status("## HEAD (no branch)\n").branch.empty());
}

TEST_CASE("vcs: init, status, commit, head text, discard and pull against a real git") {
    if (!process::find_executable("git")) {
        MESSAGE("git not on PATH; skipped");
        return;
    }
    const sfs::path remote = fresh("remote");
    const sfs::path dir = fresh("work");
    // Outside a repository: not an error.
    auto none = vcs_status(dir);
    REQUIRE(none);
    CHECK(none->git_found);
    CHECK_FALSE(none->repository);

    REQUIRE(vcs_init(dir, "/usr/bin/victus"));
    git_ok(dir, {"config", "user.name", "VICTUS Test"});
    git_ok(dir, {"config", "user.email", "test@example.invalid"});
    git_ok(dir, {"config", "commit.gpgsign", "false"});
    auto driver = run_git(dir, {"config", "merge.victus.driver"});
    REQUIRE(driver);
    CHECK(driver->output.find("merge %O %A %B") != std::string::npos);

    REQUIRE(fs::write_text_atomic(dir / "main.vscene", "{\"format\":\"victus.scene\",\"entities\":[]}\n"));
    auto st = vcs_status(dir);
    REQUIRE(st);
    CHECK(st->repository);
    CHECK(st->no_commits);
    REQUIRE(find(*st, "main.vscene"));
    CHECK(find(*st, "main.vscene")->change == VcsChange::Untracked);
    CHECK(find(*st, ".gitattributes"));
    CHECK_FALSE(vcs_head_text(dir, "main.vscene"));

    CHECK_FALSE(vcs_commit(dir, "   "));
    CHECK_FALSE(vcs_commit(dir, "x", {"../escape"}));
    auto first = vcs_commit(dir, "First scene");
    REQUIRE(first);
    CHECK_FALSE(first->empty());
    st = vcs_status(dir);
    REQUIRE(st);
    CHECK(st->files.empty());
    CHECK_FALSE(st->no_commits);
    auto head = vcs_head_text(dir, "main.vscene");
    REQUIRE(head);
    CHECK(head->find("victus.scene") != std::string::npos);

    // Commit only the chosen file; the other stays changed.
    REQUIRE(fs::write_text_atomic(dir / "main.vscene", "{\"format\":\"victus.scene\",\"entities\":[{\"uuid\":\"a\",\"name\":\"Hero\"}]}\n"));
    REQUIRE(fs::write_text_atomic(dir / "notes.txt", "todo\n"));
    st = vcs_status(dir);
    REQUIRE(st);
    REQUIRE(find(*st, "main.vscene"));
    CHECK(find(*st, "main.vscene")->change == VcsChange::Modified);
    REQUIRE(vcs_commit(dir, "Add hero", {"main.vscene"}));
    st = vcs_status(dir);
    REQUIRE(st);
    CHECK_FALSE(find(*st, "main.vscene"));
    CHECK(find(*st, "notes.txt"));

    // Discard puts tracked files back and deletes new ones.
    REQUIRE(fs::write_text_atomic(dir / "main.vscene", "broken"));
    REQUIRE(vcs_discard(dir, {"main.vscene", "notes.txt"}));
    CHECK_FALSE(sfs::exists(dir / "notes.txt"));
    auto restored = fs::read_text(dir / "main.vscene");
    REQUIRE(restored);
    CHECK(restored->find("Hero") != std::string::npos);
    CHECK_FALSE(vcs_discard(dir, {"--force"}));

    // Pull: up to date, then fast-forward from a second clone.
    git_ok(remote, {"init", "--bare", "-q"});
    git_ok(dir, {"remote", "add", "origin", remote.string()});
    auto branch = run_git(dir, {"rev-parse", "--abbrev-ref", "HEAD"});
    REQUIRE(branch);
    std::string b = branch->output;
    while (!b.empty() && (b.back() == '\n' || b.back() == '\r')) b.pop_back();
    git_ok(dir, {"push", "-q", "-u", "origin", b});
    st = vcs_status(dir);
    REQUIRE(st);
    CHECK(st->upstream == "origin/" + b);
    CHECK(vcs_pull(dir));

    const sfs::path other = fresh("other");
    git_ok(other, {"clone", "-q", remote.string(), "c"});
    const sfs::path clone = other / "c";
    git_ok(clone, {"config", "user.name", "Other"});
    git_ok(clone, {"config", "user.email", "other@example.invalid"});
    git_ok(clone, {"config", "commit.gpgsign", "false"});
    REQUIRE(fs::write_text_atomic(clone / "level2.vscene", "{}\n"));
    REQUIRE(vcs_commit(clone, "Level 2"));
    git_ok(clone, {"push", "-q"});
    git_ok(dir, {"fetch", "-q"});
    st = vcs_status(dir);
    REQUIRE(st);
    CHECK(st->behind == 1);
    auto pulled = vcs_pull(dir);
    REQUIRE(pulled);
    CHECK(sfs::exists(dir / "level2.vscene"));

    // Diverged: refused with advice, nothing changes.
    REQUIRE(fs::write_text_atomic(clone / "a.txt", "a\n"));
    REQUIRE(vcs_commit(clone, "A"));
    git_ok(clone, {"push", "-q"});
    REQUIRE(fs::write_text_atomic(dir / "b.txt", "b\n"));
    REQUIRE(vcs_commit(dir, "B"));
    auto diverged = vcs_pull(dir);
    REQUIRE_FALSE(diverged);
    CHECK(diverged.error().code == ErrorCode::Unsupported);
    CHECK_FALSE(sfs::exists(dir / "a.txt"));

    std::error_code ec;
    sfs::remove_all(dir, ec);
    sfs::remove_all(remote, ec);
    sfs::remove_all(other, ec);
}
