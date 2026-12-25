// SPDX-License-Identifier: Apache-2.0
// Clip Keys section of the Animation window (ADR-1070): a dopesheet for one bone of one imported
// skeletal clip, showing the clip's own keys, and bone key layers (assets::ClipBoneLayer) that add
// keyed translation and rotation offsets to that bone. Layers live in the model's .meta clip list
// and are baked on re-import, so the cooked clip, the runtime and every build agree.
#include "gamut/editor/editor.hpp"
#include "gamut/ui/style.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>

namespace gamut::editor {

using namespace scene;

namespace {

bool contains_folded(std::string_view text, std::string_view needle) {
    if (needle.empty()) return true;
    return std::ranges::search(text, needle, [](char a, char b) {
               return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
           }).begin() != text.end();
}

// The clip list entry that produces imported clip `clip`, or null.
assets::ClipImportSettings* entry_for(assets::ModelImportSettings& s, std::string_view clip) {
    for (assets::ClipImportSettings& c : s.clips)
        if (!c.skip && (c.name.empty() ? c.source : c.name) == clip) return &c;
    return nullptr;
}

} // namespace

Editor::ClipKeysView Editor::clip_keys_view(Entity e) {
    Scene& s = active_scene();
    const auto* a = e.is_null() || !s.world().alive(e) ? nullptr : s.world().get<animation::AnimatorComponent>(e);
    ClipKeysView none;
    if (!a) {
        none.problem = "Select an entity with an Animator.";
        return none;
    }
    if (!db_) {
        none.problem = "No project is open.";
        return none;
    }
    const Uuid model = a->clip_source.is_nil() ? a->model : a->clip_source;
    if (model.is_nil()) {
        none.problem = "The Animator has no model.";
        return none;
    }
    const assets::AssetRecord* rec = db_->find(model);
    if (!rec || rec->kind != assets::AssetKind::Model) {
        none.problem = "The clip model is not a model in this project.";
        return none;
    }
    if (db_->packaged()) {
        none.problem = "Packaged projects cannot be re-imported.";
        return none;
    }
    const std::string key = model.to_string() + "|" + json::stringify(rec->settings, false) + (model_settings_pending(model) ? "|p" : "");
    if (key == clip_keys_key_) return clip_keys_cache_;
    ClipKeysView v;
    v.model = model;
    v.model_path = rec->path;
    clip_keys_set_ = assets::animation_provider(*db_)(model);
    if (!clip_keys_set_ || clip_keys_set_->clips.empty()) {
        v.problem = "The model has no animation clips.";
    } else {
        for (const animation::Clip& c : clip_keys_set_->clips) {
            v.clips.push_back(c.name);
            v.durations.push_back(c.duration);
        }
        for (const animation::AnimationSet::Node& n : clip_keys_set_->nodes)
            if (!n.is_morph()) v.bones.push_back(n.name);
    }
    clip_keys_key_ = key;
    clip_keys_cache_ = v;
    return v;
}

std::vector<float> Editor::clip_bone_key_times(Entity e, std::string_view clip, std::string_view bone) {
    std::vector<float> out;
    if (!clip_keys_view(e).problem.empty() || !clip_keys_set_) return out;
    const animation::AnimationSet& set = *clip_keys_set_;
    const std::int32_t ci = set.find_clip(clip);
    if (ci < 0) return out;
    std::uint32_t node = 0;
    while (node < set.nodes.size() && set.nodes[node].name != bone) ++node;
    for (const animation::Channel& ch : set.clips[static_cast<std::size_t>(ci)].channels)
        if (ch.node == node && (ch.path == animation::Path::Translation || ch.path == animation::Path::Rotation))
            out.insert(out.end(), ch.times.begin(), ch.times.end());
    std::ranges::sort(out);
    out.erase(std::unique(out.begin(), out.end(), [](float x, float y) { return std::abs(x - y) < 1e-5f; }), out.end());
    return out;
}

const assets::ClipBoneLayer* Editor::clip_layer(Entity e, std::string_view clip, std::string_view bone) {
    const ClipKeysView v = clip_keys_view(e);
    if (!v.problem.empty()) return nullptr;
    static thread_local assets::ModelImportSettings saved;
    assets::ModelImportSettings* settings = nullptr;
    if (clip_keys_edit_ && clip_keys_model_ == v.model) {
        settings = &*clip_keys_edit_;
    } else {
        const assets::AssetRecord* rec = db_->find(v.model);
        saved = assets::ModelImportSettings::from_json(rec->settings);
        settings = &saved;
    }
    const assets::ClipImportSettings* entry = entry_for(*settings, clip);
    if (!entry) return nullptr;
    for (const assets::ClipBoneLayer& l : entry->layers)
        if (l.bone == bone) return &l;
    return nullptr;
}

Status Editor::set_clip_key(Entity e, std::string_view clip, std::string_view bone, const assets::ClipLayerKey& key) {
    if (play_scene_) return make_error(ErrorCode::InvalidArgument, "stop the game to edit clip keys");
    const ClipKeysView v = clip_keys_view(e);
    if (!v.problem.empty()) return make_error(ErrorCode::NotFound, v.problem);
    const auto ci = std::ranges::find(v.clips, clip);
    if (ci == v.clips.end()) return make_error(ErrorCode::NotFound, std::format("the model has no clip \"{}\"", clip));
    if (std::ranges::find(v.bones, bone) == v.bones.end()) return make_error(ErrorCode::NotFound, std::format("the model has no bone \"{}\"", bone));
    const float duration = v.durations[static_cast<std::size_t>(ci - v.clips.begin())];
    if (!std::isfinite(key.time) || key.time < 0.0f || key.time > duration + 1e-4f)
        return make_error(ErrorCode::InvalidArgument, std::format("key time must be between 0 and {:.3f} s", duration));
    for (const float x : {key.translation.x, key.translation.y, key.translation.z, key.rotation.x, key.rotation.y, key.rotation.z})
        if (!std::isfinite(x)) return make_error(ErrorCode::InvalidArgument, "key values must be finite");
    if (!clip_keys_edit_ || clip_keys_model_ != v.model) {
        clip_keys_edit_ = assets::ModelImportSettings::from_json(db_->find(v.model)->settings);
        clip_keys_model_ = v.model;
    }
    assets::ModelImportSettings& s = *clip_keys_edit_;
    assets::ClipImportSettings* entry = entry_for(s, clip);
    if (!entry) {
        // A clip imported as it is in the file: list it whole so it can carry layers. Its source
        // must keep its other clips, so the list names every file clip it did not name before.
        if (s.clips.empty())
            for (const std::string& c : v.clips) s.clips.push_back({c, c, 0.0f, -1.0f, false});
        else
            s.clips.push_back({std::string(clip), std::string(clip), 0.0f, -1.0f, false});
        entry = entry_for(s, clip);
    }
    auto layer = std::ranges::find(entry->layers, bone, &assets::ClipBoneLayer::bone);
    if (layer == entry->layers.end()) {
        entry->layers.push_back({std::string(bone), {}});
        layer = entry->layers.end() - 1;
    }
    assets::ClipLayerKey k = key;
    k.time = std::min(k.time, duration);
    assets::set_layer_key(*layer, k);
    return {};
}

Status Editor::remove_clip_key(Entity e, std::string_view clip, std::string_view bone, float time) {
    if (play_scene_) return make_error(ErrorCode::InvalidArgument, "stop the game to edit clip keys");
    const ClipKeysView v = clip_keys_view(e);
    if (!v.problem.empty()) return make_error(ErrorCode::NotFound, v.problem);
    if (!clip_keys_edit_ || clip_keys_model_ != v.model) {
        clip_keys_edit_ = assets::ModelImportSettings::from_json(db_->find(v.model)->settings);
        clip_keys_model_ = v.model;
    }
    assets::ClipImportSettings* entry = entry_for(*clip_keys_edit_, clip);
    auto layer = entry ? std::ranges::find(entry->layers, bone, &assets::ClipBoneLayer::bone) : std::vector<assets::ClipBoneLayer>::iterator{};
    if (!entry || layer == entry->layers.end()) return make_error(ErrorCode::NotFound, "the bone has no keys on this clip");
    const auto n = std::erase_if(layer->keys, [&](const assets::ClipLayerKey& k) { return std::abs(k.time - time) < 0.001f; });
    if (n == 0) return make_error(ErrorCode::NotFound, std::format("no key at {:.3f} s", time));
    if (layer->keys.empty()) entry->layers.erase(layer);
    return {};
}

Status Editor::apply_clip_keys() {
    if (!clip_keys_edit_) return {};
    if (!db_ || !db_->find(clip_keys_model_)) {
        clip_keys_edit_.reset();
        return make_error(ErrorCode::NotFound, "the model is gone");
    }
    Status st = queue_model_import_settings(clip_keys_model_, *clip_keys_edit_);
    if (st.ok()) clip_keys_edit_.reset();
    return st;
}

void Editor::draw_clip_keys_section(Entity e) {
    if (!ImGui::CollapsingHeader("Clip Keys")) return;
    const ClipKeysView v = clip_keys_view(e);
    if (!v.problem.empty()) {
        ImGui::TextDisabled("%s", v.problem.c_str());
        return;
    }
    ImGui::TextDisabled("Bone key layers on %s, baked into its clips on re-import.", v.model_path.c_str());
    if (std::ranges::find(v.clips, clip_keys_clip_) == v.clips.end()) clip_keys_clip_ = v.clips.front();
    const std::size_t ci = static_cast<std::size_t>(std::ranges::find(v.clips, clip_keys_clip_) - v.clips.begin());
    const float duration = v.durations[ci];
    ImGui::SetNextItemWidth(200);
    if (ImGui::BeginCombo("Clip##clipkeys", clip_keys_clip_.c_str())) {
        for (const std::string& c : v.clips)
            if (ImGui::Selectable(c.c_str(), c == clip_keys_clip_)) clip_keys_clip_ = c;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%.3f s", static_cast<double>(duration));
    if (std::ranges::find(v.bones, clip_keys_bone_) == v.bones.end()) clip_keys_bone_ = v.bones.empty() ? "" : v.bones.front();
    ImGui::SetNextItemWidth(200);
    if (ImGui::BeginCombo("Bone##clipkeys", clip_keys_bone_.c_str(), ImGuiComboFlags_HeightLarge)) {
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##bonefilter", "filter", &clip_keys_filter_);
        for (const std::string& b : v.bones) {
            if (!contains_folded(b, clip_keys_filter_)) continue;
            const bool keyed = clip_layer(e, clip_keys_clip_, b) != nullptr;
            if (ImGui::Selectable(std::format("{}{}", b, keyed ? "  (layer)" : "").c_str(), b == clip_keys_bone_)) clip_keys_bone_ = b;
        }
        ImGui::EndCombo();
    }
    // Dopesheet strip: the clip's own keys of this bone (grey) and the layer's keys (accent).
    const std::vector<float> base = clip_bone_key_times(e, clip_keys_clip_, clip_keys_bone_);
    const assets::ClipBoneLayer* layer = clip_layer(e, clip_keys_clip_, clip_keys_bone_);
    const float width = std::max(120.0f, ImGui::GetContentRegionAvail().x);
    const float height = 44.0f;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##dopesheet", ImVec2(width, height));
    const auto x_of = [&](float t) { return p0.x + 6.0f + (duration > 0.0f ? t / duration : 0.0f) * (width - 12.0f); };
    if (ImGui::IsItemActive() && duration > 0.0f) {
        const float t = (ImGui::GetIO().MousePos.x - p0.x - 6.0f) / (width - 12.0f) * duration;
        clip_keys_time_ = std::clamp(t, 0.0f, duration);
        if (layer) // snap to a layer key near the pointer and load its values
            for (const assets::ClipLayerKey& k : layer->keys)
                if (std::abs(x_of(k.time) - ImGui::GetIO().MousePos.x) < 5.0f) {
                    clip_keys_time_ = k.time;
                    clip_keys_value_ = k;
                }
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, ImVec2(p0.x + width, p0.y + height), ImGui::GetColorU32(ImGuiCol_FrameBg), 3.0f);
    const float mid_base = p0.y + height * 0.3f, mid_layer = p0.y + height * 0.72f;
    for (const float t : base) dl->AddLine(ImVec2(x_of(t), mid_base - 6.0f), ImVec2(x_of(t), mid_base + 6.0f), ImGui::GetColorU32(ImGuiCol_TextDisabled));
    if (layer)
        for (const assets::ClipLayerKey& k : layer->keys) {
            const float x = x_of(k.time);
            const ImVec2 d[4] = {{x, mid_layer - 6.0f}, {x + 6.0f, mid_layer}, {x, mid_layer + 6.0f}, {x - 6.0f, mid_layer}};
            dl->AddConvexPolyFilled(d, 4, ImGui::GetColorU32(ImGuiCol_CheckMark));
        }
    dl->AddLine(ImVec2(x_of(clip_keys_time_), p0.y), ImVec2(x_of(clip_keys_time_), p0.y + height), ImGui::GetColorU32(ImGuiCol_PlotLinesHovered), 2.0f);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Top row: the clip's own keys of %s (%zu). Bottom row: layer keys. Click or drag to set the time.",
                          clip_keys_bone_.c_str(), base.size());
    ImGui::SetNextItemWidth(200);
    ImGui::SliderFloat("Time (s)##clipkeys", &clip_keys_time_, 0.0f, std::max(duration, 0.001f), "%.3f");
    ImGui::SetNextItemWidth(260);
    ImGui::DragFloat3("Move (m)##clipkeys", &clip_keys_value_.translation.x, 0.001f, -100.0f, 100.0f, "%.3f");
    ImGui::SetNextItemWidth(260);
    ImGui::DragFloat3("Turn (deg)##clipkeys", &clip_keys_value_.rotation.x, 0.25f, -360.0f, 360.0f, "%.2f");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pitch, yaw, roll added after the clip's own rotation of the bone");
    const bool editable = !play_scene_;
    ImGui::BeginDisabled(!editable);
    if (ImGui::Button("Set Key")) {
        assets::ClipLayerKey k = clip_keys_value_;
        k.time = clip_keys_time_;
        if (Status st = set_clip_key(e, clip_keys_clip_, clip_keys_bone_, k); !st.ok()) notify(st.error().message, true);
    }
    ImGui::SameLine();
    const bool on_key = layer && std::ranges::any_of(layer->keys, [&](const auto& k) { return std::abs(k.time - clip_keys_time_) < 0.001f; });
    ImGui::BeginDisabled(!on_key);
    if (ImGui::Button("Delete Key"))
        if (Status st = remove_clip_key(e, clip_keys_clip_, clip_keys_bone_, clip_keys_time_); !st.ok()) notify(st.error().message, true);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Zero")) clip_keys_value_ = {};
    ImGui::EndDisabled();
    const bool mine = clip_keys_edit_ && clip_keys_model_ == v.model;
    if (mine) {
        ImGui::TextColored(ui::tokens::kInfo, "Unapplied key changes.");
        ImGui::SameLine();
        if (ImGui::Button("Apply (re-import)"))
            if (Status st = apply_clip_keys(); !st.ok()) notify(st.error().message, true);
        ImGui::SameLine();
        if (ImGui::Button("Discard")) discard_clip_keys();
    } else if (model_settings_pending(v.model)) {
        ImGui::TextColored(ui::tokens::kInfo, "Re-importing...");
    }
}

} // namespace gamut::editor
