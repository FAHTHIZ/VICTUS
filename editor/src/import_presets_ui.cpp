// SPDX-License-Identifier: Apache-2.0
#include "import_presets_ui.hpp"

#include "gamut/assets/import_presets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <format>

namespace gamut::editor::import_presets_ui {

bool preset_row(const fs::Path& root, std::string_view importer, json::Value& settings, std::string& message) {
    static std::string new_name;
    bool changed = false;
    ImGui::PushID("##import_presets");
    const auto presets = assets::list_import_presets(root, importer);
    ImGui::SetNextItemWidth(220);
    if (ImGui::BeginCombo("Preset", presets.empty() ? "No presets yet" : "Apply a preset...")) {
        for (const auto& p : presets) {
            if (ImGui::Selectable(p.name.c_str())) {
                settings = assets::merge_settings(settings, p.settings);
                message = std::format("Applied {} (press Apply to import with it)", p.name);
                changed = true;
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", p.settings.size() == 0 ? "Default settings"
                                                                : json::stringify(p.settings, false).c_str());
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Presets are saved in import_presets/ in the project and hold only the settings that differ from the defaults");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(160);
    ImGui::InputTextWithHint("##preset_name", "New preset name", &new_name);
    ImGui::SameLine();
    ImGui::BeginDisabled(new_name.empty());
    if (ImGui::Button("Save as Preset")) {
        if (auto st = assets::save_import_preset(root, {new_name, std::string(importer), settings}); !st)
            message = "!" + st.error().message;
        else {
            message = std::format("Saved preset {}", new_name);
            new_name.clear();
        }
    }
    ImGui::EndDisabled();
    ImGui::PopID();
    if (!message.empty()) {
        const bool err = message.front() == '!';
        ImGui::TextColored(err ? ImVec4(0.95f, 0.45f, 0.4f, 1) : ImVec4(0.6f, 0.65f, 0.7f, 1), "%s", err ? message.c_str() + 1 : message.c_str());
    }
    return changed;
}

std::string folder_defaults_menu(const fs::Path& root, const std::string& folder, std::string& message) {
    std::string changed;
    const json::Value current = assets::folder_import_defaults(root, folder);
    auto submenu = [&](const char* label, const char* importer) {
        if (!ImGui::BeginMenu(label)) return;
        const std::string now = current[importer].as_string_or("");
        if (ImGui::MenuItem("None", nullptr, now.empty())) {
            if (auto st = assets::set_folder_import_default(root, folder, importer, ""); !st) message = "!" + st.error().message;
            else changed = importer;
        }
        const auto presets = assets::list_import_presets(root, importer);
        if (presets.empty()) ImGui::TextDisabled("Save a preset from Import Settings first");
        for (const auto& p : presets) {
            if (ImGui::MenuItem(p.name.c_str(), nullptr, p.name == now)) {
                if (auto st = assets::set_folder_import_default(root, folder, importer, p.name); !st) message = "!" + st.error().message;
                else changed = importer;
            }
        }
        if (!now.empty() && !assets::find_import_preset(root, now)) ImGui::TextDisabled("'%s' is missing", now.c_str());
        ImGui::EndMenu();
    };
    submenu("Default for New Textures", "texture");
    submenu("Default for New Models", "gltf");
    return changed;
}

} // namespace gamut::editor::import_presets_ui
