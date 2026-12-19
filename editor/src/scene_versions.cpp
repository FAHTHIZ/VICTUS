// SPDX-License-Identifier: Apache-2.0
// File > Previous Versions (ADR-0430): the verified earlier saves of the open scene that
// fs::write_safely keeps beside it (".<name>.vbak<g>"), with Restore. Restoring goes through
// fs::restore_generation, so the replaced save becomes version 1 and the restore can be undone the
// same way.
#include "victus/core/json.hpp"
#include "victus/editor/editor.hpp"
#include "victus/ui/style.hpp"
#include "widgets.hpp"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>

namespace victus::editor {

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

std::vector<SceneVersion> Editor::scene_versions() const {
    std::vector<SceneVersion> out;
    if (!project_ || scene_path_.empty()) return out;
    auto path = project_->resolve(scene_path_);
    if (!path) return out;
    std::error_code ec;
    for (std::uint32_t g : fs::generations(*path)) {
        const fs::Path file = fs::history_path(*path, g);
        SceneVersion v;
        v.generation = g;
        v.modified_unix = modified_unix(file);
        v.bytes = static_cast<std::uint64_t>(sfs::file_size(file, ec));
        if (ec) v.bytes = 0;
        if (auto text = fs::read_text(file, 1ull << 30))
            if (auto doc = json::parse(*text)) {
                const json::Value& ents = (*doc)["entities"];
                v.entities = ents.is_array() ? ents.size() : 0;
                v.valid = true;
            }
        out.push_back(v);
    }
    std::sort(out.begin(), out.end(), [](const SceneVersion& a, const SceneVersion& b) { return a.generation < b.generation; });
    return out;
}

Status Editor::restore_scene_version(std::uint32_t generation) {
    if (!project_) return make_error(ErrorCode::InvalidArgument, "no project open");
    if (scene_path_.empty()) return make_error(ErrorCode::InvalidArgument, "this scene has never been saved");
    if (play_state_ != PlayState::Editing) return make_error(ErrorCode::InvalidArgument, "stop playing before restoring a version");
    if (dirty()) return make_error(ErrorCode::InvalidArgument, "save or undo your changes before restoring a version");
    auto path = project_->resolve(scene_path_);
    if (!path) return std::move(path).error();
    // Check the version loads before it replaces anything.
    {
        auto text = fs::read_text(fs::history_path(*path, generation), 1ull << 30);
        if (!text) return make_error(ErrorCode::NotFound, std::format("{} has no version {}", scene_path_, generation));
        auto doc = json::parse(*text);
        scene::Scene probe;
        if (auto st = doc ? probe.load(*doc) : Status(std::move(doc).error()); !st.ok())
            return make_error(ErrorCode::ParseError, std::format("version {} of {} cannot be opened: {}", generation, scene_path_,
                                                                 st.error().message));
    }
    VICTUS_TRY_STATUS(fs::restore_generation(*path, generation, {.validate = json::document_validator("victus.scene")}));
    const std::string rel = scene_path_;
    VICTUS_TRY_STATUS(open_scene(rel));
    notify(std::format("Restored an earlier version of {}. The version you replaced is now version 1.", rel));
    return {};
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
    const auto versions = scene_versions();
    if (scene_path_.empty() || versions.empty()) {
        (void)kit::empty_state(kit::Icon::Folder, "No earlier versions yet",
                         "Each time you save a scene the Studio keeps the previous saves beside it, checked and ready to "
                         "bring back. Save this scene twice and they appear here.");
        ImGui::End();
        return;
    }
    ImGui::TextColored(tok::kTextMuted, "Earlier saves of %s. Restore makes one the current scene; the save it replaces "
                                        "becomes version 1, so you can go back.",
                       scene_path_.c_str());
    const bool can_restore = play_state_ == PlayState::Editing && !dirty();
    if (!can_restore)
        ImGui::TextColored(tok::kWarning, "%s", play_state_ != PlayState::Editing ? "Stop playing to restore a version."
                                                                                 : "Save or undo your changes first.");
    std::uint32_t restore = 0;
    if (ImGui::BeginTable("##versions", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY)) {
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
            if (v.valid) ImGui::TextColored(tok::kTextMuted, "%zu", v.entities);
            else ImGui::TextColored(tok::kWarning, "damaged");
            ImGui::TableNextColumn();
            ImGui::BeginDisabled(!can_restore || !v.valid);
            if (ImGui::SmallButton("Restore")) restore = v.generation;
            ImGui::EndDisabled();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (restore != 0)
        if (auto st = restore_scene_version(restore); !st.ok()) notify(st.error().message, true);
    ImGui::End();
}

} // namespace victus::editor
