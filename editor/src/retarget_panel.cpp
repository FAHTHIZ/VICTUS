// SPDX-License-Identifier: Apache-2.0
// Retargeting section of the Animation window (ADR-1067): pick the model whose clips an Animator
// borrows (AnimatorComponent::clip_source), see which of the model's bones the source drives, and
// fix wrong or missing matches with an explicit bone map (AnimatorComponent::bone_map) that the
// runtime, the validator and this view all read through animation::parse_bone_map.
#include "gamut/animation/retarget.hpp"
#include "gamut/editor/editor.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <format>

namespace gamut::editor {

using namespace scene;

namespace {

std::vector<std::string> bone_names(const animation::AnimationSet& set, std::vector<std::int32_t>* index_of) {
    std::vector<std::string> out;
    if (index_of) index_of->assign(set.nodes.size(), -1);
    for (std::size_t i = 0; i < set.nodes.size(); ++i) {
        if (set.nodes[i].is_morph()) continue;
        if (index_of) (*index_of)[i] = static_cast<std::int32_t>(out.size());
        out.push_back(set.nodes[i].name);
    }
    return out;
}

bool contains_folded(std::string_view text, std::string_view needle) {
    if (needle.empty()) return true;
    return std::ranges::search(text, needle, [](char a, char b) {
               return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
           }).begin() != text.end();
}

} // namespace

Editor::RetargetView Editor::retarget_view(Entity e) {
    Scene& s = active_scene();
    const auto* a = e.is_null() || !s.world().alive(e) ? nullptr : s.world().get<animation::AnimatorComponent>(e);
    RetargetView none;
    if (!a) {
        none.problem = "Select an entity with an Animator.";
        return none;
    }
    if (a->model.is_nil()) {
        none.problem = "The Animator has no model.";
        return none;
    }
    if (a->clip_source.is_nil()) {
        none.problem = "No clip source: pick a model whose clips this character should play.";
        return none;
    }
    if (!db_) {
        none.problem = "No project is open.";
        return none;
    }
    const std::string key = a->model.to_string() + "|" + a->clip_source.to_string() + "|" + a->bone_map;
    if (key == retarget_key_) return retarget_cache_;
    RetargetView v;
    const assets::AssetRecord* rec = db_->find(a->clip_source);
    v.source_path = rec ? rec->path : a->clip_source.to_string();
    const animation::SetProvider provider = assets::animation_provider(*db_);
    const auto target = provider(a->model);
    const auto source = provider(a->clip_source);
    if (!target) v.problem = "The model has no skeleton or animation data.";
    else if (!rec || rec->kind != assets::AssetKind::Model) v.problem = "The clip source is not a model in this project.";
    else if (!source) v.problem = "The clip source has no animation data.";
    if (v.problem.empty()) {
        std::vector<std::int32_t> tindex, sindex;
        v.target = bone_names(*target, &tindex);
        v.source = bone_names(*source, &sindex);
        const animation::RetargetOptions options{.bone_map = animation::parse_bone_map(a->bone_map)};
        const std::vector<std::int32_t> map = animation::map_bones(*source, *target, options);
        v.map.assign(v.target.size(), -1);
        v.fixed.assign(v.target.size(), 0);
        for (std::size_t t = 0; t < map.size() && t < tindex.size(); ++t) {
            if (tindex[t] < 0) continue;
            const auto ti = static_cast<std::size_t>(tindex[t]);
            if (map[t] >= 0 && static_cast<std::size_t>(map[t]) < sindex.size()) v.map[ti] = sindex[static_cast<std::size_t>(map[t])];
            if (v.map[ti] >= 0) ++v.mapped;
            v.fixed[ti] = std::ranges::any_of(options.bone_map, [&](const auto& p) { return p.first == v.target[ti]; }) ? 1 : 0;
        }
        v.source_clips = static_cast<std::uint32_t>(source->clips.size());
        for (const animation::Clip& c : source->clips)
            if (target->find_clip(c.name) < 0) ++v.new_clips;
        if (v.mapped == 0) v.problem = "No bone of the clip source matches the model; map bones below.";
    }
    retarget_key_ = key;
    retarget_cache_ = v;
    return v;
}

Status Editor::set_clip_source(Entity e, const Uuid& model) {
    if (play_scene_) return make_error(ErrorCode::InvalidArgument, "stop the game to edit the Animator");
    if (anim_backup_) return make_error(ErrorCode::InvalidArgument, "end the animation preview first");
    Scene& s = edit_scene();
    if (e.is_null() || !s.world().alive(e) || !s.world().get<animation::AnimatorComponent>(e))
        return make_error(ErrorCode::NotFound, "no Animator on the entity");
    if (!model.is_nil()) {
        const assets::AssetRecord* r = db_ ? db_->find(model) : nullptr;
        if (!r || r->kind != assets::AssetKind::Model) return make_error(ErrorCode::NotFound, "not a model asset");
    }
    if (s.world().get<animation::AnimatorComponent>(e)->clip_source == model) return {};
    auto before = capture(s, {s.uuid(e)});
    s.world().get<animation::AnimatorComponent>(e)->clip_source = model;
    record_edit(model.is_nil() ? "Clear clip source" : "Set clip source", std::move(before));
    return {};
}

Status Editor::set_retarget_bone(Entity e, std::string_view target_bone, std::string_view source_bone) {
    if (play_scene_) return make_error(ErrorCode::InvalidArgument, "stop the game to edit the Animator");
    if (anim_backup_) return make_error(ErrorCode::InvalidArgument, "end the animation preview first");
    Scene& s = edit_scene();
    auto* a = e.is_null() || !s.world().alive(e) ? nullptr : s.world().get<animation::AnimatorComponent>(e);
    if (!a) return make_error(ErrorCode::NotFound, "no Animator on the entity");
    const auto bad = [](std::string_view n) { return n.find_first_of("=;\n") != std::string_view::npos; };
    if (target_bone.empty() || bad(target_bone) || bad(source_bone))
        return make_error(ErrorCode::InvalidArgument, "bone names cannot be empty or contain '=', ';' or new lines");
    auto map = animation::parse_bone_map(a->bone_map);
    std::erase_if(map, [&](const auto& p) { return p.first == target_bone; });
    if (!source_bone.empty()) map.emplace_back(std::string(target_bone), std::string(source_bone));
    const std::string text = animation::format_bone_map(map);
    if (text == a->bone_map) return {};
    auto before = capture(s, {s.uuid(e)});
    s.world().get<animation::AnimatorComponent>(e)->bone_map = text;
    record_edit(std::format("Map bone {}", target_bone), std::move(before));
    return {};
}

Status Editor::clear_retarget_bone_map(Entity e) {
    if (play_scene_) return make_error(ErrorCode::InvalidArgument, "stop the game to edit the Animator");
    if (anim_backup_) return make_error(ErrorCode::InvalidArgument, "end the animation preview first");
    Scene& s = edit_scene();
    auto* a = e.is_null() || !s.world().alive(e) ? nullptr : s.world().get<animation::AnimatorComponent>(e);
    if (!a) return make_error(ErrorCode::NotFound, "no Animator on the entity");
    if (a->bone_map.empty()) return {};
    auto before = capture(s, {s.uuid(e)});
    s.world().get<animation::AnimatorComponent>(e)->bone_map.clear();
    record_edit("Clear bone map", std::move(before));
    return {};
}

void Editor::draw_retarget_section(Entity e) {
    if (!ImGui::CollapsingHeader("Retargeting")) return;
    Scene& s = active_scene();
    const auto* a = s.world().get<animation::AnimatorComponent>(e);
    if (!a) return;
    const bool editable = !play_scene_ && !anim_backup_;
    ImGui::BeginDisabled(!editable);
    std::string current = "(none)";
    if (!a->clip_source.is_nil()) {
        const assets::AssetRecord* r = db_ ? db_->find(a->clip_source) : nullptr;
        current = r ? r->path : a->clip_source.to_string();
    }
    ImGui::SetNextItemWidth(-90);
    if (ImGui::BeginCombo("Clip source", current.c_str())) {
        if (ImGui::Selectable("(none)", a->clip_source.is_nil())) {
            if (Status st = set_clip_source(e, Uuid{}); !st.ok()) notify(st.error().message, true);
        }
        if (db_)
            for (const assets::AssetRecord& r : db_->records()) {
                if (r.kind != assets::AssetKind::Model || r.uuid == a->model) continue;
                if (ImGui::Selectable(r.path.c_str(), r.uuid == a->clip_source))
                    if (Status st = set_clip_source(e, r.uuid); !st.ok()) notify(st.error().message, true);
            }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Model whose clips play on this character; bones match by name and the map below");
    ImGui::EndDisabled();
    if (!editable) ImGui::TextDisabled(play_scene_ ? "Stop the game to edit retargeting." : "End the preview to edit retargeting.");
    a = s.world().get<animation::AnimatorComponent>(e);
    if (!a) return;
    const RetargetView v = retarget_view(e);
    if (v.target.empty()) {
        ImGui::TextDisabled("%s", v.problem.c_str());
        return;
    }
    ImGui::Text("%u of %zu bones mapped, %u of %u clips added", v.mapped, v.target.size(), v.new_clips, v.source_clips);
    if (!v.problem.empty()) ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "%s", v.problem.c_str());
    ImGui::BeginDisabled(!editable);
    if (ImGui::Button("Clear Bone Map") && editable) {
        if (Status st = clear_retarget_bone_map(e); !st.ok()) notify(st.error().message, true);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##retarget_filter", "Filter bones", &retarget_filter_);
    const float height = std::min(260.0f, ImGui::GetTextLineHeightWithSpacing() * static_cast<float>(v.target.size() + 1) + 8.0f);
    if (!ImGui::BeginTable("##retarget", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY,
                           ImVec2(0, height)))
        return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Model bone");
    ImGui::TableSetupColumn("Source bone");
    ImGui::TableHeadersRow();
    for (std::size_t t = 0; t < v.target.size(); ++t) {
        const std::string& tn = v.target[t];
        const std::string sn = v.map[t] >= 0 ? v.source[static_cast<std::size_t>(v.map[t])] : std::string();
        if (!contains_folded(tn, retarget_filter_) && !contains_folded(sn, retarget_filter_)) continue;
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (v.map[t] < 0) ImGui::TextDisabled("%s", tn.c_str());
        else ImGui::TextUnformatted(tn.c_str());
        ImGui::TableNextColumn();
        ImGui::PushID(static_cast<int>(t));
        const std::string label = (v.map[t] < 0 ? std::string("(unmapped)") : sn) + (v.fixed[t] ? "  [map]" : "");
        ImGui::SetNextItemWidth(-1);
        ImGui::BeginDisabled(!editable);
        if (ImGui::BeginCombo("##src", label.c_str())) {
            Status st;
            if (ImGui::Selectable("Match by name", !v.fixed[t])) st = set_retarget_bone(e, tn, "");
            if (ImGui::Selectable("(unmapped)", v.fixed[t] && v.map[t] < 0)) st = set_retarget_bone(e, tn, "-");
            ImGui::Separator();
            for (std::size_t i = 0; i < v.source.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::Selectable(v.source[i].c_str(), v.fixed[t] && v.map[t] == static_cast<std::int32_t>(i)))
                    st = set_retarget_bone(e, tn, v.source[i]);
                ImGui::PopID();
            }
            if (!st.ok()) notify(st.error().message, true);
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    ImGui::EndTable();
}

} // namespace gamut::editor
