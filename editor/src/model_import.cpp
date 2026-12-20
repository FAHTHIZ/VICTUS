// Model import settings in Studio (ADR-0499): the .meta fields a developer changes for nearly every
// imported model (unit scale, LODs, texture compression, lights and cameras), applied with a
// re-import that swaps the result into the open scene like a change on disk.
#include "victus/editor/editor.hpp"

#include "victus/assets/skeleton.hpp"
#include "victus/ui/style.hpp"

#include <imgui.h>

#include <algorithm>

#include <filesystem>
#include <format>

namespace victus::editor {

namespace {

// The same refresh a file change triggers, for one re-imported asset.
runtime::HotReloadReport reimported(const Uuid& uuid, const std::string& path) {
    runtime::HotReloadReport r;
    r.changed.push_back(path + ".meta");
    r.reimported.push_back(uuid);
    r.reimported_paths.push_back(path);
    return r;
}

} // namespace

Status Editor::set_model_import_settings(const Uuid& model, const assets::ModelImportSettings& settings) {
    if (!db_) return make_error(ErrorCode::InvalidArgument, "no project open");
    const assets::AssetRecord* rec = db_->find(model);
    if (!rec || rec->kind != assets::AssetKind::Model)
        return make_error(ErrorCode::NotFound, "model asset " + model.to_string() + " not found");
    if (db_->packaged()) return make_error(ErrorCode::InvalidArgument, "packaged projects cannot be re-imported");
    const std::string path = rec->path; // records move when the database changes
    const json::Value previous = rec->settings;
    // Round trip through from_json so out-of-range values are clamped exactly as the importer
    // would read them, and what the .meta holds is what was imported.
    const json::Value next = assets::ModelImportSettings::from_json(settings.to_json()).to_json();
    if (next == previous) return {};
    VICTUS_TRY_STATUS(db_->set_settings(model, next));
    if (cache_) cache_->wait_loads(); // no background decode may read the cooked file meanwhile
    std::vector<std::string> messages;
    auto imported = db_->import(model, &messages);
    for (const auto& m : messages) notify(m, !imported);
    if (!imported) {
        // Keep the project consistent: the .meta goes back to what the cooked model was built with.
        if (auto st = db_->set_settings(model, previous); !st) notify(st.error().message, true);
        return std::move(imported).error();
    }
    (void)apply_asset_changes(reimported(model, path));
    notify("Updated import settings of " + path);
    return {};
}

Result<Editor::ModelImportSummary> Editor::model_import_summary(const Uuid& model) {
    if (!db_) return make_error(ErrorCode::InvalidArgument, "no project open");
    const assets::AssetRecord* rec = db_->find(model);
    if (!rec || rec->kind != assets::AssetKind::Model)
        return make_error(ErrorCode::NotFound, "model asset " + model.to_string() + " not found");
    auto m = db_->load_model(model, {});
    if (!m) return std::move(m).error();
    ModelImportSummary s;
    s.meshes = m->meshes.size();
    s.nodes = m->nodes.size();
    s.skins = m->skins.size();
    s.animations = m->animations.size();
    s.textures = m->textures.size();
    s.lights = m->lights.size();
    s.cameras = m->cameras.size();
    for (const auto& mesh : m->meshes) {
        s.triangles += mesh.data.triangle_count();
        s.lod_levels = std::max(s.lod_levels, mesh.data.lods.size());
    }
    // Rest-pose bounds of the meshes where their nodes place them (unit scale lives on the nodes
    // for many FBX files, so vertex positions alone would hide a wrong scale).
    const auto world = assets::pose_world(*m, nullptr, 0.0f);
    math::Aabb box;
    std::vector<bool> placed(m->meshes.size(), false);
    for (std::size_t n = 0; n < m->nodes.size() && n < world.size(); ++n)
        for (const std::uint32_t mi : m->nodes[n].meshes) {
            if (mi >= m->meshes.size()) continue;
            placed[mi] = true;
            const bool skinned = m->meshes[mi].data.skinned(); // skinned vertices are already in model space
            for (const auto& v : m->meshes[mi].data.vertices) box.expand(skinned ? v.position : world[n].transform_point(v.position));
        }
    for (std::size_t mi = 0; mi < m->meshes.size(); ++mi)
        if (!placed[mi])
            for (const auto& v : m->meshes[mi].data.vertices) box.expand(v.position);
    if (box.min.x <= box.max.x) s.size = box.max - box.min;
    std::error_code ec;
    const auto bytes = std::filesystem::file_size(db_->cooked_path(model), ec);
    s.cooked_bytes = ec ? 0 : bytes;
    return s;
}

bool Editor::open_model_import_settings(const Uuid& model) {
    const assets::AssetRecord* rec = db_ ? db_->find(model) : nullptr;
    if (!rec || rec->kind != assets::AssetKind::Model || db_->packaged()) return false;
    import_model_ = model;
    import_model_edit_ = assets::ModelImportSettings::from_json(rec->settings);
    import_model_summary_.reset();
    return true;
}

void Editor::draw_model_import_settings() {
    if (import_model_.is_nil()) return;
    const char* title = "Model Import Settings";
    if (!ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const auto* rec = db_ ? db_->find(import_model_) : nullptr;
    if (!rec) { // deleted or project closed while the dialog was open
        import_model_ = {};
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    ImGui::TextUnformatted(rec->path.c_str());
    if (!import_model_summary_) {
        if (auto s = model_import_summary(import_model_); s) import_model_summary_ = *s;
        else import_model_summary_ = ModelImportSummary{};
    }
    {
        const ModelImportSummary& s = *import_model_summary_;
        ImGui::TextDisabled("Imported: %zu meshes, %zu triangles, %zu LODs, %zu textures, %zu clips", s.meshes, s.triangles,
                            s.lod_levels, s.textures, s.animations);
        ImGui::TextDisabled("Size: %.2f x %.2f x %.2f m   Cooked: %.1f MB", s.size.x, s.size.y, s.size.z,
                            static_cast<double>(s.cooked_bytes) / (1024.0 * 1024.0));
        const float largest = std::max({s.size.x, s.size.y, s.size.z});
        if (s.meshes > 0 && (largest > 500.0f || (largest > 0.0f && largest < 0.01f)))
            ImGui::TextColored(ui::tokens::kWarning, "This looks %s; check Scale (FBX files in centimetres want 0.01).",
                               largest > 500.0f ? "very large" : "very small");
    }
    ImGui::Separator();
    auto& e = import_model_edit_;
    ImGui::SeparatorText("Geometry");
    ImGui::InputFloat("Scale", &e.scale, 0.0f, 0.0f, "%.4g");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Multiplies the whole model. 0.01 turns centimetres into metres");
    ImGui::SameLine();
    if (ImGui::SmallButton("cm->m")) e.scale = 0.01f;
    ImGui::SameLine();
    if (ImGui::SmallButton("1")) e.scale = 1.0f;
    ImGui::Checkbox("Generate tangents", &e.generate_tangents);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("For normal maps, when the file has no tangents");
    ImGui::Checkbox("Optimise meshes", &e.optimize_meshes);
    ImGui::BeginDisabled(!e.optimize_meshes);
    int lods = static_cast<int>(e.lods);
    if (ImGui::SliderInt("LOD levels", &lods, 0, static_cast<int>(render::kMaxMeshLods) - 1)) e.lods = static_cast<std::uint32_t>(lods);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Coarser copies drawn at a distance; 0 = none");
    ImGui::SliderFloat("LOD error", &e.lod_error, 0.005f, 0.5f, "%.3f", ImGuiSliderFlags_Logarithmic);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Largest simplification error, relative to the mesh size");
    ImGui::EndDisabled();
    ImGui::SeparatorText("Textures");
    ImGui::Checkbox("Import textures", &e.import_textures);
    ImGui::BeginDisabled(!e.import_textures);
    int max_size = static_cast<int>(e.max_texture_size);
    if (ImGui::InputInt("Max texture size", &max_size, 256))
        e.max_texture_size = static_cast<std::uint32_t>(std::clamp(max_size, 1, 16384));
    {
        const char* presets[] = {"none", "auto", "small", "bc7", "astc4x4", "astc6x6"};
        const char* labels[] = {"None (RGBA8)", "Auto (BC7 + ASTC 4x4)", "Small (BC1 + ASTC 6x6)", "Desktop only (BC7)",
                                "Mobile only (ASTC 4x4)", "Mobile small (ASTC 6x6)"};
        int current = -1;
        for (int i = 0; i < 6; ++i)
            if (e.texture_compression == presets[i]) current = i;
        if (ImGui::BeginCombo("GPU compression", current >= 0 ? labels[current] : e.texture_compression.c_str())) {
            for (int i = 0; i < 6; ++i)
                if (ImGui::Selectable(labels[i], i == current)) e.texture_compression = presets[i];
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Block-compressed copies of the model's textures; each device loads the first it supports");
    }
    ImGui::EndDisabled();
    ImGui::SeparatorText("Scene");
    ImGui::Checkbox("Import lights", &e.import_lights);
    ImGui::SameLine();
    ImGui::Checkbox("Import cameras", &e.import_cameras);
    ImGui::BeginDisabled(!e.import_lights);
    ImGui::InputFloat("Light intensity scale", &e.light_intensity_scale, 0.0f, 0.0f, "%.6g");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("glTF lights are photometric: 1/683 (default) matches Blender's watts; 1 for unitless files");
    ImGui::EndDisabled();
    ImGui::SeparatorText("Animation");
    ImGui::Checkbox("Keyframe reduction", &e.keyframe_reduction);
    ImGui::BeginDisabled(!e.keyframe_reduction);
    ImGui::InputFloat("Rotation error (deg)", &e.keyframe_rotation_error, 0.0f, 0.0f, "%.3f");
    ImGui::EndDisabled();
    if (!e.skeleton_migrations.empty() || !e.correctives.empty())
        ImGui::TextDisabled("Kept: %zu skeleton migrations, %zu corrective shapes", e.skeleton_migrations.size(), e.correctives.size());
    ImGui::Separator();
    const auto close = [&] {
        import_model_ = {};
        import_model_summary_.reset();
        ImGui::CloseCurrentPopup();
    };
    if (ImGui::Button("Apply")) {
        if (auto st = set_model_import_settings(import_model_, e); !st) {
            notify(st.error().message, true);
            import_model_summary_.reset(); // the dialog stays open on failure, with the settings kept
        } else {
            close();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Defaults")) {
        assets::ModelImportSettings d;
        d.skeleton_migrations = e.skeleton_migrations; // edits made in Studio's skeleton tools stay
        d.correctives = e.correctives;
        e = d;
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) close();
    ImGui::EndPopup();
}

} // namespace victus::editor
