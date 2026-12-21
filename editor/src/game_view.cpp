// SPDX-License-Identifier: Apache-2.0
// Game view sizes (audit E8, ADR-0511): while playing, the viewport can letterbox to an aspect
// ratio or render a fixed resolution scaled to fit, so a phone-portrait or 4K layout can be
// checked without exporting. Edit mode always fills the panel.
#include "victus/editor/editor.hpp"
#include "widgets.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace victus::editor {

GameViewFit fit_game_view(const GameViewSize& size, float avail_w, float avail_h) noexcept {
    GameViewFit f;
    avail_w = std::max(avail_w, 1.0f);
    avail_h = std::max(avail_h, 1.0f);
    if (size.width == 0 || size.height == 0) {
        f.render_w = static_cast<std::uint32_t>(avail_w);
        f.render_h = static_cast<std::uint32_t>(avail_h);
        f.w = avail_w;
        f.h = avail_h;
        return f;
    }
    const float aspect = static_cast<float>(size.width) / static_cast<float>(size.height);
    // The largest rectangle of that shape inside the panel, centred.
    float w = avail_w, h = avail_w / aspect;
    if (h > avail_h) {
        h = avail_h;
        w = avail_h * aspect;
    }
    w = std::max(1.0f, std::floor(w));
    h = std::max(1.0f, std::floor(h));
    f.w = w;
    f.h = h;
    f.x = std::floor((avail_w - w) * 0.5f);
    f.y = std::floor((avail_h - h) * 0.5f);
    if (size.aspect_only) {
        f.render_w = static_cast<std::uint32_t>(w);
        f.render_h = static_cast<std::uint32_t>(h);
    } else {
        f.render_w = size.width;
        f.render_h = size.height;
    }
    return f;
}

void Editor::set_game_view_size(std::size_t index) {
    if (index >= std::size(kGameViewSizes) || index == game_view_size_) return;
    game_view_size_ = index;
    save_preferences();
}

float Editor::game_view_picker_width() const { return ImGui::GetFontSize() * 9.0f + ui::tokens::kSpace3; }

void Editor::draw_game_view_size_picker(float x, float y) {
    // Drawn last in the Viewport window, over the toolbar band. The cursor is not moved back
    // afterwards: putting it below the viewport image with no item after it trips ImGui's
    // "SetCursorPos() to extend boundaries" check when the window ends (debug builds abort).
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
    const GameViewSize& cur = kGameViewSizes[std::min(game_view_size_, std::size(kGameViewSizes) - 1)];
    const char* label = game_view_size_ == 0 ? "Free size" : cur.name;
    if (ImGui::BeginCombo("##game_view_size", label, ImGuiComboFlags_HeightLarge)) {
        for (std::size_t i = 0; i < std::size(kGameViewSizes); ++i) {
            if (i == 1 || i == 8) ImGui::Separator(); // free | aspect ratios | resolutions
            if (ImGui::Selectable(kGameViewSizes[i].name, i == game_view_size_)) set_game_view_size(i);
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
        std::string tip = "Game view size while playing: an aspect ratio letterboxes the view, a resolution renders "
                          "exactly that many pixels and shrinks or enlarges the image to fit.";
        if (game_view_sized())
            tip += std::format("\nNow {} x {} pixels.", viewport_w_, viewport_h_);
        kit::tooltip(tip.c_str());
    }
}

} // namespace victus::editor
