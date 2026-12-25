// SPDX-License-Identifier: Apache-2.0
// Studio colour themes (ADR-1066): the Gamut dark theme and a high-contrast theme for low
// vision and bright rooms. Applied by apply_ui_scale() on top of the captured base style.
#include "gamut/editor/editor.hpp"

#include <imgui.h>

namespace gamut::editor {

void Editor::apply_theme_colors(ImGuiStyle& style, Theme theme) {
    if (theme != Theme::HighContrast) return; // the base style already is the dark theme
    const ImVec4 black{0.0f, 0.0f, 0.0f, 1.0f};
    const ImVec4 white{1.0f, 1.0f, 1.0f, 1.0f};
    const ImVec4 surface{0.06f, 0.06f, 0.06f, 1.0f}; // inputs, buttons, title bars
    const ImVec4 hover{0.20f, 0.20f, 0.20f, 1.0f};
    const ImVec4 active{0.26f, 0.26f, 0.26f, 1.0f};
    const ImVec4 outline{0.85f, 0.85f, 0.85f, 1.0f};
    const ImVec4 yellow{1.0f, 0.86f, 0.0f, 1.0f};       // focus, check marks, slider grabs
    const ImVec4 selection{0.0f, 0.22f, 0.55f, 1.0f};   // selected rows and tabs (white text on it 9:1)
    const ImVec4 cyan{0.40f, 0.90f, 1.0f, 1.0f};        // links and plots

    style.FrameBorderSize = 1.0f;
    style.TabBorderSize = 1.0f;
    style.WindowBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = white;
    c[ImGuiCol_TextDisabled] = ImVec4(0.75f, 0.75f, 0.75f, 1.0f);
    c[ImGuiCol_WindowBg] = black;
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = black;
    c[ImGuiCol_Border] = outline;
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = surface;
    c[ImGuiCol_FrameBgHovered] = hover;
    c[ImGuiCol_FrameBgActive] = active;
    c[ImGuiCol_TitleBg] = surface;
    c[ImGuiCol_TitleBgActive] = selection;
    c[ImGuiCol_TitleBgCollapsed] = surface;
    c[ImGuiCol_MenuBarBg] = surface;
    c[ImGuiCol_ScrollbarBg] = black;
    c[ImGuiCol_ScrollbarGrab] = ImVec4(0.60f, 0.60f, 0.60f, 1.0f);
    c[ImGuiCol_ScrollbarGrabHovered] = outline;
    c[ImGuiCol_ScrollbarGrabActive] = white;
    c[ImGuiCol_CheckMark] = yellow;
    c[ImGuiCol_SliderGrab] = yellow;
    c[ImGuiCol_SliderGrabActive] = white;
    c[ImGuiCol_Button] = surface;
    c[ImGuiCol_ButtonHovered] = hover;
    c[ImGuiCol_ButtonActive] = active;
    c[ImGuiCol_Header] = surface;
    c[ImGuiCol_HeaderHovered] = hover;
    c[ImGuiCol_HeaderActive] = selection;
    c[ImGuiCol_Separator] = outline;
    c[ImGuiCol_SeparatorHovered] = yellow;
    c[ImGuiCol_SeparatorActive] = yellow;
    c[ImGuiCol_ResizeGrip] = outline;
    c[ImGuiCol_ResizeGripHovered] = yellow;
    c[ImGuiCol_ResizeGripActive] = yellow;
    c[ImGuiCol_InputTextCursor] = yellow;
    c[ImGuiCol_Tab] = surface;
    c[ImGuiCol_TabHovered] = hover;
    c[ImGuiCol_TabSelected] = selection;
    c[ImGuiCol_TabSelectedOverline] = yellow;
    c[ImGuiCol_TabDimmed] = surface;
    c[ImGuiCol_TabDimmedSelected] = selection;
    c[ImGuiCol_TabDimmedSelectedOverline] = outline;
    c[ImGuiCol_DockingPreview] = ImVec4(1.0f, 0.86f, 0.0f, 0.45f);
    c[ImGuiCol_DockingEmptyBg] = black;
    c[ImGuiCol_PlotLines] = cyan;
    c[ImGuiCol_PlotLinesHovered] = yellow;
    c[ImGuiCol_PlotHistogram] = yellow;
    c[ImGuiCol_PlotHistogramHovered] = white;
    c[ImGuiCol_TableHeaderBg] = surface;
    c[ImGuiCol_TableBorderStrong] = outline;
    c[ImGuiCol_TableBorderLight] = ImVec4(0.55f, 0.55f, 0.55f, 1.0f);
    c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.06f);
    c[ImGuiCol_TextLink] = cyan;
    c[ImGuiCol_TextSelectedBg] = selection;
    c[ImGuiCol_DragDropTarget] = yellow;
    c[ImGuiCol_NavCursor] = yellow;
    c[ImGuiCol_NavWindowingHighlight] = yellow;
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.75f);
}

} // namespace gamut::editor
