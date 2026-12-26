// SPDX-License-Identifier: Apache-2.0
// Selection sets (ADR-1243): Alt+Shift+1..9 stores the current selection, Alt+1..9 selects it again
// (Maya's quick select sets, Unreal's Ctrl+Alt+N actor groups). Entities are kept by UUID per scene
// in the project's .gamut folder, local to this computer like camera bookmarks.
#include "gamut/editor/editor.hpp"
#include "gamut/core/fs.hpp"
#include "gamut/core/json.hpp"

#include <imgui.h>

#include <filesystem>
#include <string>

namespace gamut::editor {
namespace {

fs::Path sets_file(const project::Project& p) { return p.root() / ".gamut" / "selection_sets.json"; }

json::Value read_root(const project::Project& p) {
    if (auto text = fs::read_text(sets_file(p)))
        if (auto doc = json::parse(*text); doc && doc->is_object()) return std::move(doc).value();
    json::Value root = json::Value::object();
    root.set("format", "gamut.selection_sets");
    root.set("version", 1);
    return root;
}

} // namespace

bool Editor::store_selection_set(int slot) {
    if (slot < 1 || slot > 9 || !project_) return false;
    json::Value root = read_root(*project_);
    json::Value scenes = root["scenes"].is_object() ? root["scenes"] : json::Value::object();
    const std::string key = camera_bookmark_scene_key();
    json::Value slots = scenes[key].is_object() ? scenes[key] : json::Value::object();
    if (selection_.empty()) {
        auto& o = slots.as_object();
        std::erase_if(o, [&](const auto& kv) { return kv.first == std::to_string(slot); });
    } else {
        json::Value ids = json::Value::array();
        for (const Uuid& u : selection_) ids.push(u.to_string()); // keeps the primary first
        slots.set(std::to_string(slot), std::move(ids));
    }
    scenes.set(key, std::move(slots));
    root.set("scenes", std::move(scenes));
    std::error_code ec;
    std::filesystem::create_directories(sets_file(*project_).parent_path(), ec);
    if (!fs::write_text_atomic(sets_file(*project_), json::stringify(root, true) + "\n").ok()) {
        notify("Could not save selection set", true);
        return false;
    }
    const std::string n = std::to_string(slot);
    notify(selection_.empty() ? "Selection set " + n + " cleared"
                              : "Selection set " + n + " stored: " + std::to_string(selection_.size()) +
                                    " objects (Alt+" + n + " selects them)");
    return true;
}

std::size_t Editor::recall_selection_set(int slot, bool additive) {
    if (slot < 1 || slot > 9 || !project_) return 0;
    const json::Value root = read_root(*project_);
    const json::Value& ids = root["scenes"][camera_bookmark_scene_key()][std::to_string(slot)];
    if (!ids.is_array() || ids.size() == 0) {
        notify("No selection set " + std::to_string(slot) + " (Alt+Shift+" + std::to_string(slot) + " stores one)");
        return 0;
    }
    scene::Scene& s = active_scene();
    if (!additive) selection_.clear();
    std::size_t found = 0;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        Uuid u;
        if (!Uuid::parse(ids[i].as_string_or(""), u) || u.is_nil() || s.find(u).is_null()) continue;
        if (std::find(selection_.begin(), selection_.end(), u) == selection_.end()) selection_.push_back(u);
        ++found;
    }
    if (found < ids.size())
        notify("Selection set " + std::to_string(slot) + ": " + std::to_string(ids.size() - found) +
               " objects no longer exist");
    return found;
}

std::vector<int> Editor::selection_set_slots() const {
    std::vector<int> out;
    if (!project_) return out;
    const json::Value root = read_root(*project_);
    const json::Value& slots = root["scenes"][camera_bookmark_scene_key()];
    for (int i = 1; i <= 9; ++i)
        if (slots[std::to_string(i)].is_array() && slots[std::to_string(i)].size() > 0) out.push_back(i);
    return out;
}

void Editor::selection_set_shortcuts() {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || !io.KeyAlt || io.KeyCtrl) return;
    for (int i = 1; i <= 9; ++i) {
        if (!ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_0 + i), false)) continue;
        if (io.KeyShift) (void)store_selection_set(i);
        else (void)recall_selection_set(i);
    }
}

} // namespace gamut::editor
