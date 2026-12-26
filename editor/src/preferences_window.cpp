// Edit > Preferences (audit S2, ADR-0510): every per-user Studio setting in one window. Each change
// is saved to studio_preferences.json right away through the same setters the menus use.
#include "gamut/assets/blend_import.hpp"
#include "gamut/editor/editor.hpp"
#include "widgets.hpp"
#include <imgui.h>
#include <imgui_stdlib.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <string>

namespace gamut::editor {
namespace tk = ui::tokens;

void Editor::open_preferences() {
    show_preferences_ = true;
    ImGui::SetWindowFocus("Preferences");
}

void Editor::set_autosave_preference(float seconds) {
    const float s = std::clamp(seconds, 0.0f, 3600.0f);
    if (autosave_preference_set_ && std::abs(s - autosave_seconds_) < 1e-3f) return;
    autosave_seconds_ = s;
    autosave_preference_set_ = true;
    save_preferences();
}

void Editor::set_blender_path(std::string path) {
    blender_path_ = std::move(path);
    assets::set_blender_path(blender_path_);
    blender_status_.clear();
    save_preferences();
}

std::string Editor::check_blender() {
    auto found = assets::find_blender();
    blender_status_ = found ? std::format("Blender {} at {}", found->version, found->path) : found.error().message;
    return blender_status_;
}

void Editor::set_other_engine(OtherEngine e) {
    if (e == other_engine_) return;
    other_engine_ = e;
    save_preferences();
}

void Editor::reset_preferences() {
    set_ui_scale(options_.default_ui_scale);
    set_experience(Experience::Creator);
    set_other_engine(OtherEngine::None);
    set_redraw_mode(RedrawMode::WhenNeeded);
    set_code_editor_command({});
    blender_path_.clear();
    blender_status_.clear();
    assets::set_blender_path({});
    autosave_seconds_ = std::max(options_.autosave_seconds, 0.0f);
    autosave_preference_set_ = false;
    grid_ = GridSettings{};
    gizmo_.snap = false;
    gizmo_.steps = gizmo::Snap{};
    shortcuts_.reset_all();
    shortcut_capture_.reset();
    save_preferences();
    notify("Preferences reset to the defaults");
}

void Editor::draw_preferences() {
    if (!show_preferences_) {
        shortcut_capture_.reset();
        return;
    }
    poll_shortcut_capture();
    ImGui::SetNextWindowSize(ImVec2(460, 400), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Preferences", &show_preferences_)) {
        ImGui::End();
        return;
    }
    const float label_w = ImGui::GetFontSize() * 9.0f;
    const auto row = [&](const char* label, const char* hint) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        if (hint) kit::tooltip(hint);
        ImGui::SameLine(label_w);
        ImGui::SetNextItemWidth(-1);
    };

    kit::heading("Interface");
    row("Interface size", "Ctrl+= and Ctrl+- also change it");
    std::string current = std::format("{:.0f} %", static_cast<double>(ui_scale_) * 100.0);
    for (const UiScaleChoice& c : kUiScales)
        if (std::abs(c.scale - ui_scale_) < 1e-3f) current = std::format("{} ({:.0f} %)", c.name, static_cast<double>(c.scale) * 100.0);
    if (ImGui::BeginCombo("##uiscale", current.c_str())) {
        for (const UiScaleChoice& c : kUiScales) {
            const std::string label = std::format("{} ({:.0f} %)", c.name, static_cast<double>(c.scale) * 100.0);
            if (ImGui::Selectable(label.c_str(), std::abs(c.scale - ui_scale_) < 1e-3f)) set_ui_scale(c.scale);
        }
        ImGui::EndCombo();
    }
    row("Experience", "Guided shows fewer settings with tips; Expert shows every engine setting and statistic");
    if (ImGui::BeginCombo("##experience", experience_name(experience_))) {
        for (int i = 0; i < static_cast<int>(Experience::Count); ++i) {
            const auto e = static_cast<Experience>(i);
            if (ImGui::Selectable(experience_name(e), e == experience_)) set_experience(e);
        }
        ImGui::EndCombo();
    }
    row("Coming from", "Tooltips add what your engine calls each tool. The command search (Ctrl+Shift+P) understands Unity, Unreal and Godot words either way");
    if (ImGui::BeginCombo("##coming_from", other_engine_ == OtherEngine::None ? "No other engine" : other_engine_name(other_engine_))) {
        for (int i = 0; i < static_cast<int>(OtherEngine::Count); ++i) {
            const auto oe = static_cast<OtherEngine>(i);
            if (ImGui::Selectable(oe == OtherEngine::None ? "No other engine" : other_engine_name(oe), oe == other_engine_)) set_other_engine(oe);
        }
        ImGui::EndCombo();
    }
    row("Redraw", "When needed saves power and fans: the Studio redraws on input, animation and Play only");
    static constexpr const char* kRedraw[] = {"When needed", "Always"};
    if (ImGui::BeginCombo("##redraw", kRedraw[static_cast<int>(redraw_mode_) % 2])) {
        for (int i = 0; i < static_cast<int>(RedrawMode::Count); ++i)
            if (ImGui::Selectable(kRedraw[i], i == static_cast<int>(redraw_mode_))) set_redraw_mode(static_cast<RedrawMode>(i));
        ImGui::EndCombo();
    }

    ImGui::Dummy(ImVec2(0, tk::kSpace3));
    kit::heading("Saving");
    row("Autosave every", "Unsaved scene edits are copied to .gamut/autosave this often; 0 turns it off");
    int seconds = static_cast<int>(std::lround(autosave_seconds_));
    if (ImGui::SliderInt("##autosave", &seconds, 0, 600, seconds == 0 ? "off" : "%d s")) set_autosave_preference(static_cast<float>(seconds));

    ImGui::Dummy(ImVec2(0, tk::kSpace3));
    kit::heading("Scripts");
    row("Open scripts in", "Studio's Script Editor (errors while typing, engine autocomplete, breakpoints), or the external code editor below");
    {
        int mode = studio_script_editor_ ? 0 : 1;
        static constexpr const char* kModes[] = {"Script Editor (in Studio)", "External code editor"};
        if (ImGui::Combo("##scriptmode", &mode, kModes, 2)) set_studio_script_editor(mode == 0);
    }
    row("Code editor", "Command that opens a file, e.g. kate {file} or code -g {file}:{line}:{column}. Empty: VS Code, VSCodium, Zed or the system default");
    std::string cmd = code_editor_command_;
    ImGui::InputTextWithHint("##codeeditor", "automatic", &cmd);
    if (ImGui::IsItemDeactivatedAfterEdit()) set_code_editor_command(cmd);

    ImGui::Dummy(ImVec2(0, tk::kSpace3));
    kit::heading("External Tools");
    row("Blender", "Blender 3.0 or newer, used to import .blend files (it exports them to glTF in the background). Empty: "
                   "GAMUT_BLENDER, PATH, then the usual install folders (ADR-1157)");
    {
        std::string b = blender_path_;
        ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 4.5f);
        ImGui::InputTextWithHint("##blender", "automatic", &b);
        if (ImGui::IsItemDeactivatedAfterEdit()) set_blender_path(b);
        ImGui::SameLine();
        if (ImGui::Button("Check##blender")) (void)check_blender();
        if (!blender_status_.empty()) {
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(tk::kTextMuted, "%s", blender_status_.c_str());
            ImGui::PopTextWrapPos();
        }
    }

    ImGui::Dummy(ImVec2(0, tk::kSpace3));
    kit::heading("Debugging");
    row("GPU capture", "Load RenderDoc (installed separately from renderdoc.org) when Studio starts, so Window > Capture GPU Frame "
                       "records every draw call of a frame. Takes effect after a restart (ADR-0979)");
    {
        bool rd = load_renderdoc_;
        if (ImGui::Checkbox("Load RenderDoc when Studio starts", &rd)) set_load_renderdoc_at_startup(rd);
        ImGui::SameLine();
        ImGui::TextColored(tk::kTextMuted, "%s", gpu_capture_available() ? "connected" : "not loaded");
        kit::tooltip(gpu_capture_status().c_str());
    }
    row("Android adb", "adb used by File > Run on Android Device. Empty: ANDROID_HOME/platform-tools, then PATH (ADR-0980)");
    {
        std::string adb = android_adb_override_;
        ImGui::InputTextWithHint("##adb", "automatic", &adb);
        if (ImGui::IsItemDeactivatedAfterEdit()) set_android_tool_overrides(adb, android_gradle_override_);
    }
    row("Gradle", "Gradle used to build the APK. Empty: gradlew in platforms/android, then gradle on PATH");
    {
        std::string gradle = android_gradle_override_;
        ImGui::InputTextWithHint("##gradle", "automatic", &gradle);
        if (ImGui::IsItemDeactivatedAfterEdit()) set_android_tool_overrides(android_adb_override_, gradle);
    }

    ImGui::Dummy(ImVec2(0, tk::kSpace3));
    draw_shortcut_preferences();

    ImGui::Dummy(ImVec2(0, tk::kSpace3));
    if (kit::icon_text_button("Reset to defaults", kit::Icon::Undo)) reset_preferences();
    ImGui::TextColored(tk::kTextMuted, "Saved for this computer in %s", preferences_file().filename().string().c_str());
    ImGui::End();
}

} // namespace gamut::editor
