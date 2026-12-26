// SPDX-License-Identifier: Apache-2.0
// File > Previous Versions (ADR-0430, ADR-0461): the verified earlier saves of the open scene,
// prefabs and gamut.project that
// fs::write_safely keeps beside it (".<name>.vbak<g>"), with Restore. Restoring goes through
// fs::restore_generation, so the replaced save becomes version 1 and the restore can be undone the
// same way.
#include "gamut/core/hash.hpp"
#include "gamut/core/json.hpp"
#include "gamut/project/project.hpp"
#include "gamut/scene/prefab.hpp"
#include "gamut/editor/editor.hpp"
#include "gamut/ui/style.hpp"
#include "widgets.hpp"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>

namespace gamut::editor {

namespace tok = ui::tokens;
namespace sfs = std::filesystem;

namespace {

std::int64_t modified_unix(const fs::Path& p) {
    std::error_code ec;
    const auto t = sfs::last_write_time(p, ec);
    if (ec) return 0;
    // file_clock -> system_clock by the offset between their current times (std::chrono::clock_cast
    // is missing from some standard libraries the Studio builds with).
    const auto age = sfs::file_time_type::clock::now() - t;
    const auto sys = std::chrono::system_clock::now() - std::chrono::duration_cast<std::chrono::system_clock::duration>(age);
    return std::chrono::duration_cast<std::chrono::seconds>(sys.time_since_epoch()).count();
}

std::string ago_text(std::int64_t then) {
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const std::int64_t ago = std::max<std::int64_t>(now - then, 0);
    return ago < 60      ? std::string("just now")
           : ago < 3600  ? std::format("{} min ago", ago / 60)
           : ago < 86400 ? std::format("{} h ago", ago / 3600)
                         : std::format("{} days ago", ago / 86400);
}

} // namespace

namespace {

enum class VersionKind { Scene, Prefab, Project };

struct VersionTarget {
    VersionKind kind;
    fs::Path path;
};

const char* doc_format(VersionKind k) {
    return k == VersionKind::Scene ? "gamut.scene" : k == VersionKind::Prefab ? "gamut.prefab" : "gamut.project";
}

Result<VersionTarget> version_target(const project::Project& project, std::string_view file) {
    if (file == project::kProjectFileName) return VersionTarget{VersionKind::Project, project.file()};
    const auto kind = assets::kind_for_extension(fs::Path(std::string(file)).extension().string());
    if (kind != assets::AssetKind::Scene && kind != assets::AssetKind::Prefab)
        return make_error(ErrorCode::InvalidArgument, std::format("{} is not a scene, prefab or gamut.project", file));
    if (kind == assets::AssetKind::Prefab) {
        // Prefabs are named like asset records: relative to assets/.
        auto clean = fs::sanitize_relative(file);
        if (!clean) return std::move(clean).error();
        return VersionTarget{VersionKind::Prefab, project.assets_dir() / *clean};
    }
    // Scenes are named like scene_path(): relative to the project root.
    auto path = project.resolve(file);
    if (!path) return std::move(path).error();
    return VersionTarget{VersionKind::Scene, *path};
}

} // namespace

std::vector<SceneVersion> Editor::file_versions(std::string_view file) const {
    std::vector<SceneVersion> out;
    if (!project_ || file.empty()) return out;
    auto target = version_target(*project_, file);
    if (!target) return out;
    std::error_code ec;
    for (std::uint32_t g : fs::generations(target->path)) {
        const fs::Path p = fs::history_path(target->path, g);
        SceneVersion v;
        v.generation = g;
        v.modified_unix = modified_unix(p);
        v.bytes = static_cast<std::uint64_t>(sfs::file_size(p, ec));
        if (ec) v.bytes = 0;
        if (auto text = fs::read_text(p, 1ull << 30))
            if (auto doc = json::parse(*text); doc && doc->is_object()) {
                const json::Value& ents = (*doc)["entities"];
                v.entities = ents.is_array() ? ents.size() : 0;
                v.valid = true;
            }
        out.push_back(v);
    }
    std::sort(out.begin(), out.end(), [](const SceneVersion& a, const SceneVersion& b) { return a.generation < b.generation; });
    return out;
}

Result<text_diff::Diff> Editor::file_version_diff(std::string_view file, std::uint32_t generation) const {
    if (!project_) return make_error(ErrorCode::InvalidArgument, "no project is open");
    auto target = version_target(*project_, file);
    if (!target) return std::move(target).error();
    auto old_text = fs::read_text(fs::history_path(target->path, generation), 1ull << 28);
    if (!old_text) return std::move(old_text).error();
    auto now = fs::read_text(target->path, 1ull << 28);
    if (!now) return std::move(now).error();
    return text_diff::diff_lines(*old_text, *now);
}

std::vector<SceneVersion> Editor::scene_versions() const { return file_versions(scene_path_); }

std::vector<VersionedFile> Editor::versioned_files() const {
    std::vector<VersionedFile> out;
    if (!project_) return out;
    const auto add = [&](std::string path, std::string label) {
        const std::size_t n = file_versions(path).size();
        if (n > 0) out.push_back({std::move(path), std::move(label), n});
    };
    if (!scene_path_.empty()) add(scene_path_, "Scene: " + scene_path_);
    add(std::string(project::kProjectFileName), "Project settings (gamut.project)");
    if (db_) {
        std::vector<std::string> prefabs;
        for (const assets::AssetRecord& r : db_->records())
            if (r.kind == assets::AssetKind::Prefab) prefabs.push_back(r.path);
        std::sort(prefabs.begin(), prefabs.end());
        for (std::string& p : prefabs) add(p, "Prefab: " + p);
    }
    return out;
}

Status Editor::restore_file_version(std::string_view file, std::uint32_t generation) {
    if (!project_) return make_error(ErrorCode::InvalidArgument, "no project open");
    if (file.empty()) return make_error(ErrorCode::InvalidArgument, "this scene has never been saved");
    if (play_state_ != PlayState::Editing) return make_error(ErrorCode::InvalidArgument, "stop playing before restoring a version");
    auto target = version_target(*project_, file);
    if (!target) return std::move(target).error();
    const bool open_scene_file = target->kind == VersionKind::Scene && file == scene_path_;
    // Prefab restores update instances in the open scene, so they need a clean scene too.
    if ((open_scene_file || target->kind == VersionKind::Prefab) && dirty())
        return make_error(ErrorCode::InvalidArgument, "save or undo your changes before restoring a version");
    // Check the version loads before it replaces anything.
    auto text = fs::read_text(fs::history_path(target->path, generation), 1ull << 30);
    if (!text) return make_error(ErrorCode::NotFound, std::format("{} has no version {}", file, generation));
    {
        auto doc = json::parse(*text);
        Status st = doc ? Status{} : Status(doc.error()); // copy: `doc` is read below when valid
        if (st.ok() && target->kind == VersionKind::Scene) {
            scene::Scene probe;
            st = probe.load(*doc);
        } else if (st.ok() && target->kind == VersionKind::Prefab) {
            if (auto pf = scene::parse_prefab(*doc); !pf) st = std::move(pf).error();
        } else if (st.ok()) {
            // Project settings: open a copy in a scratch folder.
            const fs::Path tmp = project_->root() / ".gamut" / "version_probe";
            std::error_code ec;
            sfs::create_directories(tmp, ec);
            st = fs::write_text_atomic(tmp / project::kProjectFileName, *text);
            if (st.ok())
                if (auto pr = project::Project::open(tmp); !pr) st = std::move(pr).error();
            sfs::remove_all(tmp, ec);
        }
        if (!st.ok())
            return make_error(ErrorCode::ParseError,
                              std::format("version {} of {} cannot be opened: {}", generation, file, st.error().message));
    }
    GAMUT_TRY_STATUS(fs::restore_generation(target->path, generation, {.validate = json::document_validator(doc_format(target->kind))}));
    const std::string rel(file);
    switch (target->kind) {
    case VersionKind::Scene:
        if (open_scene_file) GAMUT_TRY_STATUS(open_scene(rel));
        break;
    case VersionKind::Prefab: {
        written_prefabs_[rel] = fnv1a64(*text); // our own write: the hot reloader skips it
        prefab_levels_cache_.time = -1.0;
        if (const assets::AssetRecord* rec = db_ ? db_->find_path(rel) : nullptr) {
            if (thumbnails_) thumbnails_->invalidate(rec->uuid);
            if (auto n = update_prefab_instances(rec->uuid); !n) notify("Prefab " + rel + ": " + n.error().message, true);
        }
        break;
    }
    case VersionKind::Project: {
        auto reopened = project::Project::open(project_->root());
        if (!reopened) return std::move(reopened).error();
        project_->settings() = reopened->settings();
        break;
    }
    }
    notify(std::format("Restored an earlier version of {}. The version you replaced is now version 1.", rel));
    return {};
}

Status Editor::restore_scene_version(std::uint32_t generation) {
    if (!project_) return make_error(ErrorCode::InvalidArgument, "no project open");
    if (scene_path_.empty()) return make_error(ErrorCode::InvalidArgument, "this scene has never been saved");
    return restore_file_version(scene_path_, generation);
}

void Editor::draw_scene_versions() {
    if (!show_scene_versions_) return;
    ImGui::SetNextWindowSize(ImVec2(560, 320), ImGuiCond_FirstUseEver);
    const ImVec2 c = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(c, ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("Previous Versions###scene_versions", &show_scene_versions_)) {
        ImGui::End();
        return;
    }
    const auto files = versioned_files();
    if (versions_file_.empty() || std::none_of(files.begin(), files.end(), [&](const VersionedFile& f) { return f.path == versions_file_; }))
        versions_file_ = files.empty() ? std::string() : files.front().path;
    if (files.empty()) {
        (void)kit::empty_state(kit::Icon::Folder, "No earlier versions yet",
                         "Each time you save a scene, a prefab or the project settings, the Studio keeps the previous "
                         "saves beside it, checked and ready to bring back. Save twice and they appear here.");
        ImGui::End();
        return;
    }
    const auto current = std::find_if(files.begin(), files.end(), [&](const VersionedFile& f) { return f.path == versions_file_; });
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##file", current->label.c_str())) {
        for (const VersionedFile& f : files)
            if (ImGui::Selectable(std::format("{} ({})", f.label, f.versions).c_str(), f.path == versions_file_)) versions_file_ = f.path;
        ImGui::EndCombo();
    }
    const std::string file = versions_file_;
    const auto versions = file_versions(file);
    const bool is_project = file == project::kProjectFileName;
    const bool is_prefab = assets::kind_for_extension(fs::Path(file).extension().string()) == assets::AssetKind::Prefab;
    const bool needs_clean = file == scene_path_ || is_prefab;
    ImGui::TextColored(tok::kTextMuted, "Earlier saves of %s. Restore makes one current; the save it replaces becomes "
                                        "version 1, so you can go back.%s",
                       file.c_str(), is_prefab ? " Its instances in the open scene update." : "");
    const bool can_restore = play_state_ == PlayState::Editing && (!needs_clean || !dirty());
    if (!can_restore)
        ImGui::TextColored(tok::kWarning, "%s", play_state_ != PlayState::Editing ? "Stop playing to restore a version."
                                                                                 : "Save or undo your changes first.");
    std::uint32_t restore = 0;
    const bool comparing = versions_compare_ != 0 && versions_compare_file_ == file &&
                           std::any_of(versions.begin(), versions.end(), [&](const SceneVersion& v) { return v.generation == versions_compare_; });
    const float table_h = comparing ? std::min(ImGui::GetContentRegionAvail().y * 0.35f,
                                               ImGui::GetFrameHeightWithSpacing() * (static_cast<float>(versions.size()) + 1.5f))
                                    : 0.0f;
    if (ImGui::BeginTable("##versions", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, table_h))) {
        ImGui::TableSetupColumn("Version", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Saved", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Objects", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("##actions", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableHeadersRow();
        for (const SceneVersion& v : versions) {
            ImGui::PushID(static_cast<int>(v.generation));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%s", v.generation == 1 ? "Version 1 (previous save)" : std::format("Version {}", v.generation).c_str());
            ImGui::TableNextColumn();
            ImGui::TextColored(tok::kTextMuted, "%s", v.modified_unix ? ago_text(v.modified_unix).c_str() : "-");
            ImGui::TableNextColumn();
            if (v.valid) ImGui::TextColored(tok::kTextMuted, "%s", is_project ? "-" : std::to_string(v.entities).c_str());
            else ImGui::TextColored(tok::kWarning, "damaged");
            ImGui::TableNextColumn();
            ImGui::BeginDisabled(!can_restore || !v.valid);
            if (ImGui::SmallButton("Restore")) restore = v.generation;
            ImGui::EndDisabled();
            ImGui::SameLine();
            const bool shown = comparing && versions_compare_ == v.generation;
            if (ImGui::SmallButton(shown ? "Hide" : "Compare")) {
                versions_compare_ = shown ? 0 : v.generation;
                versions_compare_file_ = file;
                versions_diff_.reset();
            }
            kit::tooltip("Show what changed between this version and the file as saved now");
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (versions_compare_ != 0 && versions_compare_file_ == file) {
        if (!versions_diff_) versions_diff_ = file_version_diff(file, versions_compare_);
        const Result<text_diff::Diff>& diff = *versions_diff_;
        ImGui::Separator();
        if (!diff) {
            ImGui::TextColored(tok::kWarning, "%s", diff.error().message.c_str());
        } else if (diff->lines.empty()) {
            ImGui::TextColored(tok::kTextMuted, "Version %u is the same as the file as saved now.", versions_compare_);
        } else {
            ImGui::Text("Version %u -> saved now: %d line(s) added, %d removed%s%s", versions_compare_, diff->added, diff->removed,
                        diff->approximate ? " (too large to align; the changed part is shown whole)" : "",
                        diff->truncated ? " (first lines only)" : "");
            if (file == scene_path_ && dirty()) ImGui::TextColored(tok::kTextMuted, "Unsaved changes in the open scene are not included.");
            if (ImGui::BeginChild("##versiondiff", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
                ImGuiListClipper clip;
                clip.Begin(static_cast<int>(diff->lines.size()));
                while (clip.Step())
                    for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                        const text_diff::Line& l = diff->lines[static_cast<std::size_t>(i)];
                        switch (l.kind) {
                        case text_diff::Kind::Hunk: ImGui::TextColored(tok::kTextMuted, "%s", l.text.c_str()); break;
                        case text_diff::Kind::Added: ImGui::TextColored(tok::kSuccess, "+ %s", l.text.c_str()); break;
                        case text_diff::Kind::Removed: ImGui::TextColored(tok::kDanger, "- %s", l.text.c_str()); break;
                        case text_diff::Kind::Context: ImGui::Text("  %s", l.text.c_str()); break;
                        }
                    }
            }
            ImGui::EndChild();
        }
    }
    if (restore != 0) {
        if (auto st = restore_file_version(file, restore); !st.ok()) notify(st.error().message, true);
        versions_diff_.reset(); // the current file and the generations moved
    }
    ImGui::End();
}

} // namespace gamut::editor
