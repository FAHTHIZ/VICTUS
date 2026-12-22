// SPDX-License-Identifier: Apache-2.0
// Version Control panel (ADR-0580, audit V1): the project's git status in Studio. Changed files
// with their status, a structural summary of what changed in a scene or asset since the last
// commit (entities added, removed and edited, by name; scene::diff_documents), commit of the
// checked files, a fast-forward-only pull in the background, discard with confirmation, and
// one-click set-up of git and of the Gamut scene merge driver (ADR-0578). It runs the `git`
// program; credentials stay with git. File Locks (ADR-0608, audit V4) lists, takes and releases
// Git LFS locks so two people do not edit the same texture or model; the server calls run in the
// background and changed files locked by someone else are marked.
#include "gamut/editor/editor.hpp"
#include "widgets.hpp"

#include "gamut/core/fs.hpp"
#include "gamut/core/json.hpp"
#include "gamut/project/ci.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cstdlib>
#include <format>
#include <functional>
#include <future>
#include <string>
#include <vector>

namespace gamut::editor {

namespace tk = ui::tokens;
namespace sfs = std::filesystem;

namespace {

constexpr auto kRefreshEvery = std::chrono::seconds(5);

std::string cli_executable() {
    if (const char* v = std::getenv("GAMUT_CLI"); v && *v) return v;
#if defined(_WIN32)
    const char* name = "gamut.exe";
#else
    const char* name = "gamut";
#endif
    const fs::Path next = fs::executable_dir() / name;
    std::error_code ec;
    return sfs::exists(next, ec) ? next.string() : std::string(name);
}

// Files whose contents diff_documents understands (engine JSON documents).
bool structured(std::string_view path) {
    static constexpr std::string_view kExt[] = {".vscene", ".vprefab", ".vmat", ".vmatgraph", ".vanim", ".vbt", ".vdlg",
                                                ".vgraph", ".vseq",    ".vsheet", ".vtileset", ".vstrings", ".meta", ".project"};
    return std::any_of(std::begin(kExt), std::end(kExt), [&](std::string_view e) { return path.ends_with(e); });
}

ImVec4 change_color(project::VcsChange c) {
    switch (c) {
    case project::VcsChange::Untracked:
    case project::VcsChange::Added: return tk::kSuccess;
    case project::VcsChange::Deleted: return tk::kDanger;
    case project::VcsChange::Conflicted: return tk::kDanger;
    case project::VcsChange::Renamed:
    case project::VcsChange::Copied: return tk::kWarning;
    default: return tk::kTextMuted;
    }
}

// Git LFS lock state for the panel (one Studio window). Server calls run on a worker thread.
struct LockState {
    fs::Path root;
    bool loaded{false}, lfs{true};
    std::vector<project::VcsLock> locks;
    std::string message;
    bool message_error{false};
    std::string path_input;
    std::future<std::pair<Result<std::vector<project::VcsLock>>, std::string>> job; // list after an action
};

LockState& lock_state(const fs::Path& root) {
    static LockState st;
    if (st.root != root) {
        if (st.job.valid()) st.job.wait();
        st = LockState{};
        st.root = root;
    }
    return st;
}

// Runs `action` (lock / unlock, may be empty) then re-lists the locks, in the background.
void start_lock_job(LockState& ls, std::function<Status()> action) {
    if (ls.job.valid()) return;
    ls.job = std::async(std::launch::async, [root = ls.root, action = std::move(action)] {
        std::string note;
        if (action)
            if (Status s = action(); !s) note = s.error().message;
        return std::make_pair(project::vcs_locks(root), note);
    });
}

void poll_lock_job(LockState& ls) {
    if (!ls.job.valid() || ls.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    auto [list, note] = ls.job.get();
    ls.loaded = true;
    if (list) {
        ls.locks = std::move(*list);
        ls.lfs = true;
    } else {
        ls.lfs = list.error().code != ErrorCode::NotFound;
        if (note.empty()) note = list.error().message;
    }
    if (!note.empty()) {
        ls.message = note;
        ls.message_error = true;
    } else if (ls.message_error) ls.message.clear();
}

} // namespace

std::string Editor::vcs_scene_path() const {
    if (!project_ || scene_path_.empty() || !vcs_ || !vcs_->repository) return {};
    auto abs = project_->resolve(scene_path_);
    if (!abs) return {};
    std::error_code ec;
    const fs::Path rel = sfs::relative(*abs, project_->root(), ec);
    if (ec || rel.empty()) return {};
    return vcs_->prefix + rel.generic_string();
}

Status Editor::vcs_refresh() {
    vcs_refreshed_ = std::chrono::steady_clock::now();
    vcs_diffs_.clear();
    if (!project_) {
        vcs_.reset();
        return make_error(ErrorCode::InvalidArgument, "no project open");
    }
    auto st = project::vcs_status(project_->root());
    if (!st) {
        vcs_message_ = st.error().message;
        vcs_message_is_error_ = true;
        return std::move(st).error();
    }
    vcs_ = std::move(*st);
    return {};
}

Result<scene::DocumentDiff> Editor::vcs_file_diff(std::string_view repo_path) {
    if (!project_ || !vcs_ || !vcs_->repository) return make_error(ErrorCode::InvalidArgument, "no repository");
    if (auto it = vcs_diffs_.find(std::string(repo_path)); it != vcs_diffs_.end()) return it->second;
    if (!structured(repo_path)) return make_error(ErrorCode::Unsupported, "not a Gamut document");
    auto top = project::run_git(project_->root(), {"rev-parse", "--show-toplevel"}, 10000);
    if (!top || !top->ok()) return make_error(ErrorCode::IoError, "git rev-parse failed");
    std::string root = top->output;
    while (!root.empty() && (root.back() == '\n' || root.back() == '\r')) root.pop_back();
    json::Value before, after;
    if (auto head = project::vcs_head_text(project_->root(), repo_path)) {
        auto v = json::parse(*head);
        if (!v) return make_error(ErrorCode::ParseError, "the committed file is not JSON");
        before = std::move(*v);
    } else {
        before = json::Value(json::Object{});
    }
    const fs::Path file = fs::Path(root) / fs::Path(std::string(repo_path));
    std::error_code ec;
    if (sfs::exists(file, ec)) {
        auto text = fs::read_text(file, 64u << 20);
        if (!text) return std::move(text).error();
        auto v = json::parse(*text);
        if (!v) return make_error(ErrorCode::ParseError, "the file is not valid JSON (an unresolved merge?)");
        after = std::move(*v);
    } else {
        after = json::Value(json::Object{});
    }
    scene::DocumentDiff d = scene::diff_documents(before, after);
    vcs_diffs_[std::string(repo_path)] = d;
    return d;
}

Result<std::string> Editor::vcs_commit(std::string_view message, const std::vector<std::string>& repo_paths) {
    if (!project_) return make_error(ErrorCode::InvalidArgument, "no project open");
    if (dirty() && !scene_path_.empty()) GAMUT_TRY_STATUS(save_scene());
    auto r = project::vcs_commit(project_->root(), message, repo_paths);
    if (!r) {
        vcs_message_ = r.error().message;
        vcs_message_is_error_ = true;
        return r;
    }
    vcs_message_ = "Committed " + *r;
    vcs_message_is_error_ = false;
    (void)vcs_refresh();
    return r;
}

Status Editor::begin_vcs_pull() {
    if (!project_) return make_error(ErrorCode::InvalidArgument, "no project open");
    if (vcs_pull_job_.valid()) return make_error(ErrorCode::InvalidArgument, "a pull is already running");
    if (dirty()) return make_error(ErrorCode::InvalidArgument, "save or undo the scene's changes before pulling");
    if (play_state_ != PlayState::Editing) return make_error(ErrorCode::InvalidArgument, "stop Play before pulling");
    vcs_pull_scene_before_.clear();
    if (!scene_path_.empty())
        if (auto p = project_->resolve(scene_path_))
            if (auto t = fs::read_text(*p, 64u << 20)) vcs_pull_scene_before_ = std::move(*t);
    const fs::Path root = project_->root();
    vcs_pull_job_ = std::async(std::launch::async, [root] { return project::vcs_pull(root); });
    vcs_message_ = "Pulling...";
    vcs_message_is_error_ = false;
    return {};
}

bool Editor::vcs_pull_finished(int wait_ms) {
    if (!vcs_pull_job_.valid()) return true;
    if (vcs_pull_job_.wait_for(std::chrono::milliseconds(std::max(0, wait_ms))) != std::future_status::ready) return false;
    Result<std::string> r = vcs_pull_job_.get();
    if (!r) {
        vcs_message_ = r.error().message;
        vcs_message_is_error_ = true;
    } else {
        vcs_message_ = r->empty() ? std::string("Up to date") : r->substr(0, r->find('\n') == std::string::npos ? r->size() : r->find('\n'));
        vcs_message_is_error_ = false;
        // The pull may have changed the open scene's file: reopen it (there were no unsaved edits).
        if (project_ && !scene_path_.empty())
            if (auto p = project_->resolve(scene_path_))
                if (auto t = fs::read_text(*p, 64u << 20); t && *t != vcs_pull_scene_before_) {
                    const std::string rel = scene_path_;
                    if (Status st = open_scene(rel); !st) notify("Could not reopen the scene after the pull: " + st.error().message, true);
                    else notify("Reopened " + rel + " with the pulled changes");
                }
    }
    (void)vcs_refresh();
    return true;
}

Status Editor::vcs_discard(const std::vector<std::string>& repo_paths) {
    if (!project_) return make_error(ErrorCode::InvalidArgument, "no project open");
    const std::string scene_file = vcs_scene_path();
    GAMUT_TRY_STATUS(project::vcs_discard(project_->root(), repo_paths));
    if (!scene_file.empty() && std::find(repo_paths.begin(), repo_paths.end(), scene_file) != repo_paths.end()) {
        const std::string rel = scene_path_;
        if (auto p = project_->resolve(rel); p && sfs::exists(*p)) GAMUT_TRY_STATUS(open_scene(rel));
    }
    vcs_message_ = std::format("Discarded {} file{}", repo_paths.size(), repo_paths.size() == 1 ? "" : "s");
    vcs_message_is_error_ = false;
    for (const std::string& p : repo_paths) vcs_unchecked_.erase(p);
    (void)vcs_refresh();
    return {};
}

Status Editor::vcs_start() {
    if (!project_) return make_error(ErrorCode::InvalidArgument, "no project open");
    GAMUT_TRY_STATUS(project::vcs_init(project_->root(), cli_executable()));
    vcs_message_ = "Version control started. Commit to save the first version.";
    vcs_message_is_error_ = false;
    return vcs_refresh();
}

Status Editor::vcs_install_merge_driver() {
    if (!project_) return make_error(ErrorCode::InvalidArgument, "no project open");
    auto r = project::install_merge_driver(project_->root(), cli_executable());
    if (!r) return std::move(r).error();
    vcs_message_ = r->message;
    vcs_message_is_error_ = !r->git_configured;
    return vcs_refresh();
}

void Editor::draw_version_control_panel() {
    if (!show_version_control_) {
        vcs_.reset(); // re-read when the panel opens again
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(460, 620), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title(Panel::VersionControl), &show_version_control_)) {
        ImGui::End();
        return;
    }
    if (vcs_pull_job_.valid()) (void)vcs_pull_finished(0);
    if (!project_) {
        ImGui::TextColored(tk::kTextMuted, "Open a project to see its version control.");
        ImGui::End();
        return;
    }
    if (!vcs_ || (!vcs_pull_job_.valid() && std::chrono::steady_clock::now() - vcs_refreshed_ > kRefreshEvery)) (void)vcs_refresh();
    ImGui::PushTextWrapPos(0);
    const auto message = [&] {
        if (vcs_message_.empty()) return;
        ImGui::TextColored(vcs_message_is_error_ ? tk::kDanger : tk::kSuccess, "%s", vcs_message_.c_str());
    };
    if (!vcs_ || !vcs_->git_found) {
        ImGui::TextColored(tk::kTextMuted, "git was not found. Install git (git-scm.com) to keep versions of your project, share it "
                                           "and merge scenes with others, then reopen this panel.");
        message();
        ImGui::PopTextWrapPos();
        ImGui::End();
        return;
    }
    if (!vcs_->repository) {
        ImGui::TextColored(tk::kTextMuted, "This project is not under version control yet. Starting it keeps every committed version "
                                           "of your scenes and assets, lets you undo past a crash and share the project. Scenes merge "
                                           "object by object when two people edit them.");
        if (kit::icon_text_button("Start Version Control", kit::Icon::Plus, true, true, ImVec2(-1, 0))) {
            if (Status st = vcs_start(); !st) {
                vcs_message_ = st.error().message;
                vcs_message_is_error_ = true;
            }
        }
        message();
        ImGui::PopTextWrapPos();
        ImGui::End();
        return;
    }
    const project::VcsStatus& st = *vcs_;

    // --- Branch, sync and set-up ---------------------------------------------------------------
    ImGui::Text("Branch: %s", st.branch.empty() ? "(detached)" : st.branch.c_str());
    if (!st.upstream.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(tk::kTextMuted, "%s", std::format("tracks {}  {} ahead, {} behind", st.upstream, st.ahead, st.behind).c_str());
    } else if (!st.no_commits) {
        ImGui::SameLine();
        ImGui::TextColored(tk::kTextMuted, "(no remote branch)");
    }
    const bool pulling = vcs_pull_job_.valid();
    const bool can_pull = !st.upstream.empty() && !pulling && !dirty() && play_state_ == PlayState::Editing;
    if (kit::icon_text_button(pulling ? "Pulling..." : "Pull", kit::Icon::Network, false, can_pull)) {
        if (Status s = begin_vcs_pull(); !s) {
            vcs_message_ = s.error().message;
            vcs_message_is_error_ = true;
        }
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", st.upstream.empty() ? "No remote branch to pull from"
                                : dirty()          ? "Save the scene first"
                                                   : "Fast-forward to the remote branch (never rewrites your commits)");
    ImGui::SameLine();
    if (ImGui::Button("Refresh")) (void)vcs_refresh();
    ImGui::SameLine();
    if (ImGui::Button("Set Up Scene Merging")) {
        if (Status s = vcs_install_merge_driver(); !s) {
            vcs_message_ = s.error().message;
            vcs_message_is_error_ = true;
        }
    }
    kit::tooltip("Registers `gamut merge` for this clone so two people's edits to one scene merge object by object (ADR-0578). "
                 "Each clone runs this once.");
    ImGui::SameLine();
    if (ImGui::Button("Add CI Workflow")) {
        // ADR-0604: the same file as `gamut ci`; an existing workflow is kept.
        project::CiOptions o;
        o.artifact = project::ci_artifact_name(project_->settings().name);
        auto w = project::write_ci_recipe(project_->root(), o);
        vcs_message_is_error_ = !w;
        vcs_message_ = !w           ? w.error().message
                       : w->written ? std::format("Wrote {}: every push checks, simulates, replays tests/*.vcapture and exports the game. "
                                                  "Commit it to turn it on.",
                                                  w->file.string())
                                    : std::format("{} already exists; `gamut ci --force` replaces it.", w->file.string());
        (void)vcs_refresh();
    }
    kit::tooltip("Writes .github/workflows/gamut.yml: GitHub Actions builds Gamut, then imports, checks, simulates, replays recorded "
                 "sessions and exports the game on every push (ADR-0604). For GitLab, run `gamut ci <project> --provider gitlab`.");
    message();
    ImGui::Separator();

    // --- Changed files -------------------------------------------------------------------------
    std::size_t conflicts = 0;
    for (const auto& f : st.files) conflicts += f.change == project::VcsChange::Conflicted;
    if (st.files.empty()) {
        ImGui::TextColored(tk::kTextMuted, st.no_commits ? "Nothing to commit yet." : "No changes since the last commit.");
    } else {
        ImGui::Text("%zu changed file%s", st.files.size(), st.files.size() == 1 ? "" : "s");
        if (conflicts)
            ImGui::TextColored(tk::kDanger, "%zu file%s with merge conflicts: fix them (scenes: `gamut merge`), then commit.", conflicts,
                               conflicts == 1 ? "" : "s");
        ImGui::SameLine();
        if (ImGui::SmallButton("All")) vcs_unchecked_.clear();
        ImGui::SameLine();
        if (ImGui::SmallButton("None"))
            for (const auto& f : st.files) vcs_unchecked_.insert(f.path);
        const std::string scene_file = vcs_scene_path();
        if (ImGui::BeginChild("##vcsfiles", ImVec2(0, std::min(260.0f, 26.0f * static_cast<float>(st.files.size()) + 8.0f)), ImGuiChildFlags_Borders)) {
            for (const auto& f : st.files) {
                ImGui::PushID(f.path.c_str());
                bool on = !vcs_unchecked_.count(f.path);
                if (ImGui::Checkbox("##on", &on)) {
                    if (on) vcs_unchecked_.erase(f.path);
                    else vcs_unchecked_.insert(f.path);
                }
                ImGui::SameLine();
                ImGui::TextColored(change_color(f.change), "%-9s", project::to_string(f.change));
                ImGui::SameLine();
                std::string label = f.from.empty() ? f.path : f.from + " -> " + f.path;
                if (f.path == scene_file) label += dirty() ? "  (open, unsaved)" : "  (open)";
                const project::VcsLock* held = project::find_lock(lock_state(project_->root()).locks, f.path);
                if (held) label += held->ours ? "  (locked by you)" : std::format("  (locked by {})", held->owner.empty() ? "someone" : held->owner);
                if (held && !held->ours) ImGui::PushStyleColor(ImGuiCol_Text, tk::kWarning);
                if (ImGui::Selectable(label.c_str(), vcs_selected_ == f.path)) vcs_selected_ = f.path;
                if (held && !held->ours) ImGui::PopStyleColor();
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
    }

    // --- What changed in the selected file -----------------------------------------------------
    const auto sel = std::find_if(st.files.begin(), st.files.end(), [&](const project::VcsFile& f) { return f.path == vcs_selected_; });
    if (sel != st.files.end() && ImGui::CollapsingHeader(("Changes: " + sel->path + "###vcsdiff").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
        if (!structured(sel->path)) {
            ImGui::TextColored(tk::kTextMuted, "Not a Gamut document; compare it with your diff tool.");
        } else if (auto d = vcs_file_diff(sel->path); !d) {
            ImGui::TextColored(tk::kWarning, "%s", d.error().message.c_str());
        } else {
            ImGui::Text("%s since the last commit", d->summary().c_str());
            for (const auto& c : d->changes) {
                const ImVec4 col = c.kind == scene::DocumentChangeKind::Added     ? tk::kSuccess
                                   : c.kind == scene::DocumentChangeKind::Removed ? tk::kDanger
                                                                                  : tk::kTextMuted;
                ImGui::TextColored(col, "%s", std::format("{:<8} {}", scene::to_string(c.kind), c.path).c_str());
                if (!c.fields.empty()) {
                    std::string fields;
                    for (const auto& f : c.fields) fields += (fields.empty() ? "" : ", ") + f;
                    ImGui::Indent();
                    ImGui::TextColored(tk::kTextMuted, "%s", fields.c_str());
                    ImGui::Unindent();
                }
            }
            if (d->truncated) ImGui::TextColored(tk::kTextMuted, "... and more");
        }
    }

    // --- Commit and discard --------------------------------------------------------------------
    std::vector<std::string> chosen;
    for (const auto& f : st.files)
        if (!vcs_unchecked_.count(f.path)) {
            chosen.push_back(f.path);
            if (!f.from.empty()) chosen.push_back(f.from);
        }
    if (!st.files.empty()) {
        ImGui::Separator();
        ImGui::InputTextMultiline("##commitmsg", &vcs_commit_message_, ImVec2(-1, 60));
        if (vcs_commit_message_.empty() && !ImGui::IsItemActive()) {
            const ImVec2 r = ImGui::GetItemRectMin();
            ImGui::GetWindowDrawList()->AddText({r.x + 6, r.y + 4}, ImGui::GetColorU32(tk::kTextMuted), "Describe what you changed");
        }
        const bool can_commit = !chosen.empty() && !vcs_commit_message_.empty() && !pulling && conflicts == 0;
        const std::string commit_label = std::format("Commit {} file{}", chosen.size(), chosen.size() == 1 ? "" : "s");
        if (kit::icon_text_button(commit_label.c_str(), kit::Icon::Save, true, can_commit)) {
            const bool all = vcs_unchecked_.empty();
            if (vcs_commit(vcs_commit_message_, all ? std::vector<std::string>{} : chosen)) vcs_commit_message_.clear();
        }
        if (dirty()) kit::tooltip("The open scene is saved first");
        ImGui::SameLine();
        if (ImGui::Button("Discard...") && !chosen.empty()) ImGui::OpenPopup("Discard changes?");
        if (ImGui::BeginPopupModal("Discard changes?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::Text("Put %zu file%s back to the last commit? New files are deleted. This cannot be undone.", chosen.size(),
                        chosen.size() == 1 ? "" : "s");
            if (ImGui::Button("Discard")) {
                if (Status s = vcs_discard(chosen); !s) {
                    vcs_message_ = s.error().message;
                    vcs_message_is_error_ = true;
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }

    // --- File locks (Git LFS) ------------------------------------------------------------------
    LockState& ls = lock_state(project_->root());
    poll_lock_job(ls);
    if (ImGui::CollapsingHeader("File Locks (Git LFS)")) {
        if (!ls.loaded && !ls.job.valid()) start_lock_job(ls, {});
        ImGui::TextColored(tk::kTextMuted, "Lock a texture, model or sound before editing it so nobody else changes it at the same "
                                           "time; binary files cannot be merged. Locks are kept by your remote's LFS server.");
        if (!ls.lfs) {
            ImGui::TextColored(tk::kWarning, "Git LFS is not installed. Get it from git-lfs.com, then run `git lfs install`.");
        } else {
            const bool busy = ls.job.valid();
            ImGui::BeginDisabled(busy);
            if (ImGui::Button(busy ? "Working..." : "Refresh Locks")) start_lock_job(ls, {});
            if (!vcs_selected_.empty()) {
                const project::VcsLock* held = project::find_lock(ls.locks, vcs_selected_);
                ImGui::SameLine();
                if (!held) {
                    if (ImGui::Button("Lock Selected File"))
                        start_lock_job(ls, [root = ls.root, p = vcs_selected_]() -> Status {
                            auto r = project::vcs_lock(root, p);
                            return r ? Status{} : Status(std::move(r).error());
                        });
                } else if (held->ours && ImGui::Button("Unlock Selected File")) {
                    start_lock_job(ls, [root = ls.root, p = vcs_selected_] { return project::vcs_unlock(root, p); });
                }
            }
            ImGui::SetNextItemWidth(-90);
            ImGui::InputTextWithHint("##lockpath", "path in the repository, e.g. assets/hero.png", &ls.path_input);
            ImGui::SameLine();
            if (ImGui::Button("Lock") && !ls.path_input.empty())
                start_lock_job(ls, [root = ls.root, p = ls.path_input]() -> Status {
                    auto r = project::vcs_lock(root, p);
                    return r ? Status{} : Status(std::move(r).error());
                });
            ImGui::EndDisabled();
            if (!ls.message.empty()) ImGui::TextColored(ls.message_error ? tk::kDanger : tk::kSuccess, "%s", ls.message.c_str());
            if (ls.loaded && ls.locks.empty()) ImGui::TextColored(tk::kTextMuted, "No files are locked.");
            for (const project::VcsLock& l : ls.locks) {
                ImGui::PushID(l.path.c_str());
                ImGui::TextColored(l.ours ? tk::kSuccess : tk::kWarning, "%s", l.ours ? "yours" : "theirs");
                ImGui::SameLine();
                ImGui::TextUnformatted(l.path.c_str());
                ImGui::SameLine();
                ImGui::TextColored(tk::kTextMuted, "%s", std::format("{} {}", l.owner, l.locked_at.substr(0, 10)).c_str());
                ImGui::SameLine();
                ImGui::BeginDisabled(busy);
                if (l.ours) {
                    if (ImGui::SmallButton("Unlock")) start_lock_job(ls, [root = ls.root, p = l.path] { return project::vcs_unlock(root, p); });
                } else if (ImGui::SmallButton("Force Unlock")) {
                    ImGui::OpenPopup("Force unlock?");
                }
                ImGui::EndDisabled();
                if (ImGui::BeginPopupModal("Force unlock?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                    ImGui::Text("Take %s's lock on %s away? Their unpushed edits may then conflict.", l.owner.c_str(), l.path.c_str());
                    if (ImGui::Button("Force Unlock")) {
                        start_lock_job(ls, [root = ls.root, p = l.path] { return project::vcs_unlock(root, p, true); });
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
        }
    }
    ImGui::PopTextWrapPos();
    ImGui::End();
}

} // namespace gamut::editor
