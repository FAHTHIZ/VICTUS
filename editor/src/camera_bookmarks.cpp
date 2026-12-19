// SPDX-License-Identifier: Apache-2.0
// Viewport camera bookmarks (ADR-0420): Ctrl+Shift+1..9 stores the editor camera, Ctrl+1..9 brings
// it back, like Unreal's viewport bookmarks. Kept per scene in the project's .victus folder (local
// to this computer, not part of the game).
#include "victus/editor/editor.hpp"
#include "victus/core/fs.hpp"
#include "victus/core/json.hpp"

#include <imgui.h>

#include <filesystem>
#include <string>

namespace victus::editor {
namespace {

fs::Path bookmarks_file(const project::Project& p) { return p.root() / ".victus" / "camera_bookmarks.json"; }

json::Value vec3(math::Vec3 v) {
    json::Value a = json::Value::array();
    a.push(v.x);
    a.push(v.y);
    a.push(v.z);
    return a;
}
math::Vec3 vec3(const json::Value& v, math::Vec3 fallback) {
    if (!v.is_array() || v.size() != 3) return fallback;
    return {v[0].as_float(fallback.x), v[1].as_float(fallback.y), v[2].as_float(fallback.z)};
}

json::Value read_root(const project::Project& p) {
    if (auto text = fs::read_text(bookmarks_file(p)))
        if (auto doc = json::parse(*text); doc && doc->is_object()) return std::move(doc).value();
    json::Value root = json::Value::object();
    root.set("format", "victus.camera_bookmarks");
    root.set("version", 1);
    return root;
}

} // namespace

std::string Editor::camera_bookmark_scene_key() const { return scene_path_.empty() ? std::string("(unsaved)") : scene_path_; }

bool Editor::store_camera_bookmark(int slot) {
    if (slot < 1 || slot > 9 || !project_) return false;
    json::Value root = read_root(*project_);
    json::Value scenes = root["scenes"].is_object() ? root["scenes"] : json::Value::object();
    const std::string key = camera_bookmark_scene_key();
    json::Value slots = scenes[key].is_object() ? scenes[key] : json::Value::object();
    json::Value b = json::Value::object();
    b.set("target", vec3(camera_.target));
    b.set("distance", camera_.distance);
    b.set("yaw", camera_.yaw);
    b.set("pitch", camera_.pitch);
    b.set("position_2d", vec3({camera_.cam2d.position.x, camera_.cam2d.position.y, 0}));
    b.set("zoom_2d", camera_.cam2d.zoom);
    b.set("rotation_2d", camera_.cam2d.rotation);
    b.set("view_height", camera_.view_height);
    slots.set(std::to_string(slot), std::move(b));
    scenes.set(key, std::move(slots));
    root.set("scenes", std::move(scenes));
    std::error_code ec;
    std::filesystem::create_directories(bookmarks_file(*project_).parent_path(), ec);
    if (!fs::write_text_atomic(bookmarks_file(*project_), json::stringify(root, true) + "\n").ok()) {
        notify("Could not save camera bookmark", true);
        return false;
    }
    notify("Camera bookmark " + std::to_string(slot) + " stored (Ctrl+" + std::to_string(slot) + " to return)");
    return true;
}

bool Editor::recall_camera_bookmark(int slot) {
    if (slot < 1 || slot > 9 || !project_) return false;
    const json::Value root = read_root(*project_);
    const json::Value& b = root["scenes"][camera_bookmark_scene_key()][std::to_string(slot)];
    if (!b.is_object()) {
        notify("No camera bookmark " + std::to_string(slot) + " (Ctrl+Shift+" + std::to_string(slot) + " stores one)");
        return false;
    }
    camera_.target = vec3(b["target"], camera_.target);
    camera_.distance = b["distance"].as_float(camera_.distance);
    camera_.yaw = b["yaw"].as_float(camera_.yaw);
    camera_.pitch = b["pitch"].as_float(camera_.pitch);
    const math::Vec3 p2 = vec3(b["position_2d"], {camera_.cam2d.position.x, camera_.cam2d.position.y, 0});
    camera_.cam2d.position = {p2.x, p2.y};
    camera_.cam2d.zoom = b["zoom_2d"].as_float(camera_.cam2d.zoom);
    camera_.cam2d.rotation = b["rotation_2d"].as_float(camera_.cam2d.rotation);
    camera_.view_height = b["view_height"].as_float(camera_.view_height);
    return true;
}

std::vector<int> Editor::camera_bookmark_slots() const {
    std::vector<int> out;
    if (!project_) return out;
    const json::Value root = read_root(*project_);
    const json::Value& slots = root["scenes"][camera_bookmark_scene_key()];
    for (int i = 1; i <= 9; ++i)
        if (slots[std::to_string(i)].is_object()) out.push_back(i);
    return out;
}

void Editor::camera_bookmark_shortcuts() {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || !io.KeyCtrl || io.KeyAlt) return;
    for (int i = 1; i <= 9; ++i) {
        const auto key = static_cast<ImGuiKey>(ImGuiKey_0 + i);
        if (!ImGui::IsKeyPressed(key, false)) continue;
        if (io.KeyShift) (void)store_camera_bookmark(i);
        else (void)recall_camera_bookmark(i);
    }
}

} // namespace victus::editor
