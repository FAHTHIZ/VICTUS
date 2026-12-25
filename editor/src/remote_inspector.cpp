// SPDX-License-Identifier: Apache-2.0
// Remote inspector (ADR-1069): with the Profiler targeting a Player started with --profile-port,
// the "Remote Scene" section lists the running game's entity tree and shows the selected entity's
// components exactly as the scene serializer saves them. Read-only: values are snapshots that
// refresh on demand or every second, never edits pushed back to the game.
#include "gamut/editor/editor.hpp"
#include "gamut/net/profile_link.hpp"
#include "gamut/platform/platform.hpp"

#include <imgui.h>

#include <string>
#include <vector>

namespace gamut::editor {

bool Editor::request_remote_scene() {
    if (!remote_profiler_ || !remote_profiler_->connected()) return false;
    return remote_profiler_->request_scene();
}

bool Editor::request_remote_entity(const Uuid& id) {
    if (!remote_profiler_ || !remote_profiler_->connected()) return false;
    remote_inspect_selected_ = id;
    return remote_profiler_->request_entity(id);
}

namespace {

void draw_value(const char* label, const json::Value& v) {
    if (v.is_object() || v.is_array()) {
        const bool small_array = v.is_array() && v.size() <= 4 && [&] {
            for (const json::Value& x : v.as_array())
                if (!x.is_number()) return false;
            return true;
        }();
        if (small_array) {
            std::string text;
            for (const json::Value& x : v.as_array()) {
                if (!text.empty()) text += ", ";
                text += json::stringify(x, false);
            }
            ImGui::BulletText("%s: (%s)", label, text.c_str());
            return;
        }
        if (ImGui::TreeNode(label, "%s", label)) {
            if (v.is_object()) {
                for (const auto& [k, x] : v.as_object()) draw_value(k.c_str(), x);
            } else {
                for (std::size_t i = 0; i < v.size(); ++i) draw_value(std::to_string(i).c_str(), v[i]);
            }
            ImGui::TreePop();
        }
        return;
    }
    std::string text = json::stringify(v, false);
    if (text.size() > 200) text = text.substr(0, 200) + "...";
    ImGui::BulletText("%s: %s", label, text.c_str());
}

} // namespace

void Editor::draw_remote_inspector() {
    net::ProfileClient* rc = remote_profiler_.get();
    if (!rc || !rc->connected()) return;
    if (!ImGui::CollapsingHeader("Remote Scene", ImGuiTreeNodeFlags_DefaultOpen)) return;
    const double now = platform::Platform::seconds();
    if (ImGui::Button("Refresh")) {
        request_remote_scene();
        if (!remote_inspect_selected_.is_nil()) request_remote_entity(remote_inspect_selected_);
        remote_inspect_last_ = now;
    }
    ImGui::SameLine();
    ImGui::Checkbox("Auto (1 s)", &remote_inspect_auto_);
    if (remote_inspect_auto_ && now - remote_inspect_last_ >= 1.0) {
        request_remote_scene();
        if (!remote_inspect_selected_.is_nil()) request_remote_entity(remote_inspect_selected_);
        remote_inspect_last_ = now;
    }
    const auto& scene = rc->scene();
    if (!scene) {
        ImGui::TextDisabled("Press Refresh to fetch the running game's scene.");
        return;
    }
    const json::Value& list = (*scene)["entities"];
    ImGui::TextDisabled("%zu of %lld entities%s", list.size(), static_cast<long long>((*scene)["total"].as_int()),
                        (*scene)["truncated"].as_bool() ? " (list trimmed to fit the link)" : "");
    // Children lists from parent indices (parents always come before their children).
    std::vector<std::vector<std::size_t>> children(list.size());
    std::vector<std::size_t> roots;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const std::int64_t p = list[i]["parent"].as_int(-1);
        if (p >= 0 && static_cast<std::size_t>(p) < i) children[static_cast<std::size_t>(p)].push_back(i);
        else roots.push_back(i);
    }
    const std::string selected = remote_inspect_selected_.is_nil() ? std::string() : remote_inspect_selected_.to_string();
    ImGui::BeginChild("##remotetree", ImVec2(0, 180), ImGuiChildFlags_Borders);
    const auto node = [&](auto&& self, std::size_t i) -> void {
        const json::Value& e = list[i];
        const std::string& id = e["id"].as_string();
        std::string label = e["name"].as_string_or("");
        if (label.empty()) label = "Entity " + id.substr(0, 8);
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
        if (children[i].empty()) flags |= ImGuiTreeNodeFlags_Leaf;
        if (id == selected) flags |= ImGuiTreeNodeFlags_Selected;
        const bool open = ImGui::TreeNodeEx(id.c_str(), flags, "%s", label.c_str());
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
            Uuid u{};
            if (Uuid::parse(id, u)) request_remote_entity(u);
        }
        if (ImGui::IsItemHovered()) {
            std::string comps;
            for (const json::Value& c : e["components"].as_array()) comps += (comps.empty() ? "" : ", ") + c.as_string();
            ImGui::SetTooltip("%s", comps.empty() ? "(no components)" : comps.c_str());
        }
        if (open) {
            for (const std::size_t c : children[i]) self(self, c);
            ImGui::TreePop();
        }
    };
    for (const std::size_t r : roots) node(node, r);
    ImGui::EndChild();
    const auto& ent = rc->entity();
    if (!ent || remote_inspect_selected_.is_nil()) {
        ImGui::TextDisabled("Select an entity to see its components.");
        return;
    }
    if (const json::Value* err = ent->find("error")) {
        ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.35f, 1.0f), "%s", err->as_string_or("").c_str());
        return;
    }
    if (!(*ent)["found"].as_bool()) {
        ImGui::TextDisabled("The entity no longer exists in the running game.");
        return;
    }
    ImGui::Text("%s", (*ent)["name"].as_string_or("(unnamed)").c_str());
    for (const auto& [name, data] : (*ent)["components"].as_object()) {
        if (!ImGui::TreeNodeEx(name.c_str(), ImGuiTreeNodeFlags_DefaultOpen, "%s", name.c_str())) continue;
        if (data.is_object()) {
            for (const auto& [k, v] : data.as_object()) draw_value(k.c_str(), v);
        } else {
            draw_value("value", data);
        }
        ImGui::TreePop();
    }
}

} // namespace gamut::editor
