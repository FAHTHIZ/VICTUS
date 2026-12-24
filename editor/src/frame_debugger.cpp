// SPDX-License-Identifier: Apache-2.0
// Frame Debugger panel (ADR-0581): the viewport's last render graph as a list of passes in
// execution order with the textures each one reads and writes, GPU times where the device has
// timestamps, and a copy of any pass's colour target taken right after that pass ran.
#include "gamut/editor/editor.hpp"
#include "widgets.hpp"

#include "gamut/runtime/scene_view.hpp"
#include "gamut/ui/ui.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <format>
#include <string>

namespace gamut::editor {

namespace tk = ui::tokens;

namespace {
const char* format_label(rhi::Format f) {
    switch (f) {
    case rhi::Format::RGBA8_UNORM: return "RGBA8";
    case rhi::Format::RGBA8_SRGB: return "RGBA8 sRGB";
    case rhi::Format::BGRA8_UNORM: return "BGRA8";
    case rhi::Format::BGRA8_SRGB: return "BGRA8 sRGB";
    case rhi::Format::R8_UNORM: return "R8";
    case rhi::Format::RG8_UNORM: return "RG8";
    case rhi::Format::RGBA16_FLOAT: return "RGBA16F";
    case rhi::Format::R16_FLOAT: return "R16F";
    case rhi::Format::R32_FLOAT: return "R32F";
    case rhi::Format::RG16_FLOAT: return "RG16F";
    case rhi::Format::RGB10A2_UNORM: return "RGB10A2";
    case rhi::Format::R11G11B10_FLOAT: return "R11G11B10F";
    case rhi::Format::D16_UNORM: return "D16";
    case rhi::Format::D24_UNORM_S8: return "D24S8";
    case rhi::Format::D32_FLOAT: return "D32F";
    default: return "compressed";
    }
}
const char* use_label(render::GraphResourceUse::Kind k) {
    switch (k) {
    case render::GraphResourceUse::Kind::Read: return "reads";
    case render::GraphResourceUse::Kind::Color: return "colour";
    case render::GraphResourceUse::Kind::Depth: return "depth";
    case render::GraphResourceUse::Kind::Resolve: return "resolve";
    }
    return "";
}
bool capturable(const render::GraphPassInfo& p, const render::GraphResourceUse& u) {
    return p.raster && !p.culled && !u.imported &&
           (u.kind == render::GraphResourceUse::Kind::Resolve || u.kind == render::GraphResourceUse::Kind::Color);
}
} // namespace

const render::CompiledGraphInfo& Editor::frame_graph() const {
    static const render::CompiledGraphInfo empty;
    if (frame_debug_frozen_) return *frame_debug_frozen_;
    return view_ ? view_->renderer().graph_info() : empty;
}

void Editor::frame_debug_select(std::string pass, std::string resource) {
    frame_debug_pass_ = std::move(pass);
    frame_debug_resource_ = std::move(resource);
    if (view_) view_->renderer().set_frame_capture(frame_debug_pass_, frame_debug_resource_);
}

void Editor::set_frame_debug_frozen(bool frozen) {
    if (frozen && view_) frame_debug_frozen_ = view_->renderer().graph_info();
    else frame_debug_frozen_.reset();
}

bool Editor::frame_debug_captured() const {
    if (!view_ || frame_debug_pass_.empty()) return false;
    const render::CompiledGraphInfo& g = view_->renderer().graph_info();
    return g.captured && g.captured_pass == frame_debug_pass_;
}

rhi::TextureHandle Editor::frame_debug_texture() const {
    return frame_debug_captured() ? view_->renderer().frame_capture_texture() : rhi::TextureHandle{};
}

void Editor::draw_frame_debugger() {
    if (!show_frame_debugger_) {
        if (!frame_debug_pass_.empty()) frame_debug_select({}); // no capture cost while closed
        frame_debug_frozen_.reset();
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(560, 640), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title(Panel::FrameDebugger), &show_frame_debugger_)) {
        ImGui::End();
        return;
    }
    draw_gpu_capture_bar(); // RenderDoc, for per-draw detail (ADR-0979)
    ImGui::Separator();
    const render::CompiledGraphInfo& g = frame_graph();
    ImGui::PushTextWrapPos(0);
    if (g.passes.empty()) {
        ImGui::TextColored(tk::kTextMuted, "No frame yet. The viewport's render passes appear here once it draws.");
        ImGui::PopTextWrapPos();
        ImGui::End();
        return;
    }
    std::uint32_t culled = 0;
    for (const auto& p : g.passes) culled += p.culled ? 1u : 0u;
    ImGui::Text("%zu passes ran, %u skipped. %u temporary textures share %u GPU textures.", g.executed_passes.size(), culled,
                g.transient_textures, g.physical_textures);
    bool frozen = frame_debug_frozen_.has_value();
    if (ImGui::Checkbox("Freeze list", &frozen)) set_frame_debug_frozen(frozen);
    kit::tooltip("Keep this frame's pass list while the scene keeps rendering. The captured image still updates.");
    ImGui::SameLine();
    ImGui::Checkbox("Show skipped passes", &frame_debug_show_culled_);
    kit::tooltip("Passes whose results nothing on screen uses; the renderer does not run them.");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##fdfilter", "Filter passes", &frame_debug_filter_);
    ImGui::PopTextWrapPos();

    // GPU times per pass, when the device has timestamps (ADR-0500).
    const profiler::FrameReport report = profiler_report();
    const auto gpu_ms = [&](const std::string& name) -> double {
        for (const auto& s : report.gpu_passes)
            if (s.name == name) return s.mean_ms;
        return -1.0;
    };

    const float list_h = ImGui::GetContentRegionAvail().y * 0.55f;
    if (ImGui::BeginTable("##passes", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV,
                          ImVec2(0, list_h))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 28);
        ImGui::TableSetupColumn("Pass", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("GPU ms", ImGuiTableColumnFlags_WidthFixed, 60);
        ImGui::TableSetupColumn("Textures", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableHeadersRow();
        int index = 0;
        for (const render::GraphPassInfo& p : g.passes) {
            if (!p.culled) ++index;
            if (p.culled && !frame_debug_show_culled_) continue;
            if (!frame_debug_filter_.empty() && p.name.find(frame_debug_filter_) == std::string::npos) continue;
            ImGui::TableNextRow();
            ImGui::PushID(&p);
            ImGui::TableNextColumn();
            if (p.culled) ImGui::TextColored(tk::kTextMuted, "-");
            else ImGui::Text("%d", index);
            ImGui::TableNextColumn();
            const bool selected = frame_debug_pass_ == p.name;
            const std::string label = std::format("{}{}", p.name, p.raster ? "" : " (compute)");
            if (p.culled) ImGui::PushStyleColor(ImGuiCol_Text, tk::kTextMuted);
            if (ImGui::Selectable(label.c_str(), selected, ImGuiSelectableFlags_None)) {
                if (selected) frame_debug_select({});
                else frame_debug_select(p.name);
            }
            if (p.culled) ImGui::PopStyleColor();
            ImGui::TableNextColumn();
            if (const double ms = gpu_ms(p.name); ms >= 0) ImGui::Text("%.3f", ms);
            else ImGui::TextColored(tk::kTextMuted, "-");
            ImGui::TableNextColumn();
            for (const render::GraphResourceUse& u : p.uses) {
                const std::string text = std::format("{} {} ({}, {}x{}{})", use_label(u.kind), u.name, format_label(u.format), u.width,
                                                     u.height, u.cleared ? ", cleared" : "");
                if (capturable(p, u)) {
                    const bool on = selected && (frame_debug_resource_ == u.name ||
                                                 (frame_debug_resource_.empty() && g.captured_resource == u.name));
                    if (ImGui::Selectable(text.c_str(), on)) frame_debug_select(p.name, u.name);
                } else {
                    ImGui::TextColored(u.kind == render::GraphResourceUse::Kind::Read ? tk::kTextMuted : ImGui::GetStyleColorVec4(ImGuiCol_Text),
                                       "%s", text.c_str());
                }
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    ImGui::Separator();
    ImGui::PushTextWrapPos(0);
    if (frame_debug_pass_.empty()) {
        ImGui::TextColored(tk::kTextMuted, "Select a pass to see its colour target as it was right after the pass ran.");
    } else if (const rhi::TextureHandle tex = frame_debug_texture()) {
        ImGui::Text("%s after %s", g.captured_resource.c_str(), frame_debug_pass_.c_str());
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float aspect = viewport_h_ > 0 ? static_cast<float>(viewport_w_) / static_cast<float>(viewport_h_) : 1.0f;
        float iw = avail.x, ih = iw / aspect;
        if (ih > avail.y - 4) {
            ih = std::max(16.0f, avail.y - 4);
            iw = ih * aspect;
        }
        ImGui::Image(ImTextureRef(ui::UiContext::texture_id(tex)), ImVec2(iw, ih));
    } else {
        ImGui::TextColored(tk::kTextMuted,
                           "Nothing to show for %s: it is a compute pass, was skipped, writes only depth or writes straight to the "
                           "viewport (select a later pass or the viewport itself).",
                           frame_debug_pass_.c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::End();
}

} // namespace gamut::editor
