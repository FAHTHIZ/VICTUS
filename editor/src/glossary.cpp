// SPDX-License-Identifier: Apache-2.0
#include "gamut/editor/glossary.hpp"

#include <algorithm>
#include <cctype>
#include <iterator>

namespace gamut::editor {

namespace {

// Terms come from each engine's own documentation of its editor. Keep the Gamut column equal to
// panel_title() or the command name so the command search can open the tool.
constexpr GlossaryEntry kGlossary[] = {
    {"Hierarchy", "Window: Show Hierarchy", "Hierarchy", "Outliner", "Scene dock"},
    {"Inspector", "Window: Show Inspector", "Inspector", "Details", "Inspector"},
    {"Assets", "Window: Show Assets", "Project window", "Content Browser", "FileSystem"},
    {"Viewport", "Window: Show Viewport", "Scene view", "Level Viewport", "Viewport"},
    {"Console", "Window: Show Console", "Console", "Output Log", "Output"},
    {"Problems", "Window: Show Problems", "Console errors", "Message Log", "Debugger errors"},
    {"Place", "Window: Show Place", "GameObject menu", "Place Actors", "Add Child Node"},
    {"Graph Editor", "Window: Show Graph Editor", "Visual Scripting", "Blueprint Editor", "VisualShader"},
    {"Material Editor", "Window: Show Material Editor", "Shader Graph", "Material Editor", "Shader editor"},
    {"Animation", "Window: Show Animation", "Animator window", "Animation Blueprint", "AnimationTree"},
    {"Sequencer", "Window: Show Sequencer", "Timeline", "Sequencer", "Animation player"},
    {"Behaviour Tree Editor", "Window: Show Behaviour Tree Editor", nullptr, "Behavior Tree", nullptr},
    {"UI Editor", "Window: Show UI Editor", "UI Builder", "UMG Widget Designer", "Control nodes"},
    {"Audio Mixer", "Window: Show Audio Mixer", "Audio Mixer", "Submix", "Audio bus layout"},
    {"Environment", "Window: Show Environment", "Lighting window", "Sky Atmosphere", "WorldEnvironment"},
    {"Terrain Tools", "Window: Show Terrain Tools", "Terrain Tools", "Landscape mode", "Terrain3D"},
    {"Tile Palette", "Window: Show Tile Palette", "Tile Palette", "Paper2D Tile Map", "TileMap editor"},
    {"Profiler", "Window: Show Profiler", "Profiler", "Unreal Insights", "Profiler"},
    {"Project Settings", "Window: Show Project Settings", "Project Settings", "Project Settings", "Project Settings"},
    {"Input Actions", "Window: Show Input Actions", "Input Actions", "Enhanced Input", "Input Map"},
    {"Asset Store", "Window: Show Asset Store", "Asset Store", "Fab", "Asset Library"},
    {"Undo History", "Window: Show Undo History", nullptr, "Undo History", "History dock"},
    {"Script Debugger", "Window: Show Script Debugger", "Debugger", "Blueprint Debugger", "Debugger"},
    {"Command search", nullptr, "Search", "Command console", "Command Palette"},
    // Concepts (no window): shown in tooltips and found by search.
    {"Entity", nullptr, "GameObject", "Actor", "Node"},
    {"Component", nullptr, "Component", "Component", "Child node"},
    {"Scene", nullptr, "Scene", "Level", "Scene"},
    {"Prefab", nullptr, "Prefab", "Blueprint Class", "PackedScene"},
    {"Behaviour", nullptr, "MonoBehaviour", "Actor Component", "Script"},
    {"Luau script", nullptr, "C# script", "C++ / Blueprint", "GDScript"},
};

bool iequals(std::string_view a, std::string_view b) noexcept {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

} // namespace

const char* other_engine_name(OtherEngine e) noexcept {
    switch (e) {
    case OtherEngine::Unity:
        return "Unity";
    case OtherEngine::Unreal:
        return "Unreal";
    case OtherEngine::Godot:
        return "Godot";
    case OtherEngine::None:
    case OtherEngine::Count:
        break;
    }
    return "None";
}

bool parse_other_engine(std::string_view s, OtherEngine& out) noexcept {
    for (int i = 0; i < static_cast<int>(OtherEngine::Count); ++i)
        // Full name ("Unreal Engine") or its first word ("unreal"), any case.
        if (const std::string_view name = other_engine_name(static_cast<OtherEngine>(i));
            iequals(s, name) || (!s.empty() && iequals(s, name.substr(0, name.find(' '))))) {
            out = static_cast<OtherEngine>(i);
            return true;
        }
    return false;
}

std::span<const GlossaryEntry> glossary() noexcept { return kGlossary; }

const char* glossary_term(const GlossaryEntry& entry, OtherEngine engine) noexcept {
    switch (engine) {
    case OtherEngine::Unity:
        return entry.unity;
    case OtherEngine::Unreal:
        return entry.unreal;
    case OtherEngine::Godot:
        return entry.godot;
    case OtherEngine::None:
    case OtherEngine::Count:
        break;
    }
    return nullptr;
}

const char* glossary_term(std::string_view gamut, OtherEngine engine) noexcept {
    for (const GlossaryEntry& e : kGlossary)
        if (iequals(gamut, e.gamut)) return glossary_term(e, engine);
    return nullptr;
}

} // namespace gamut::editor
