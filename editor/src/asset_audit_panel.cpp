// SPDX-License-Identifier: Apache-2.0
// Asset Audit panel (ADR-1145): packed size per asset and kind, largest first, and the assets no
// scene or project file reaches, built on assets::audit_sizes.
#include "gamut/editor/editor.hpp"
#include "widgets.hpp"

#include "gamut/core/memory_snapshot.hpp"
#include "gamut/ui/style.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <format>
#include <vector>

namespace gamut::editor {

namespace tk = ui::tokens;

namespace {

std::string bytes(std::uint64_t b) { return memory::format_bytes(static_cast<double>(b)); }

bool contains_folded(std::string_view text, std::string_view needle) {
    if (needle.empty()) return true;
    const auto fold = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return std::search(text.begin(), text.end(), needle.begin(), needle.end(),
                       [&](char a, char b) { return fold(a) == fold(b); }) != text.end();
}

} // namespace

void Editor::refresh_asset_audit() {
    if (!db_) {
        audit_.reset();
        return;
    }
    audit_ = assets::audit_sizes(*db_);
}

std::size_t Editor::select_unused_assets() {
    if (!audit_) refresh_asset_audit();
    if (!audit_) return 0;
    std::size_t n = 0;
    for (const assets::AssetSize& a : audit_->assets) {
        if (!a.unused || !db_->find(a.uuid)) continue;
        if (n++ == 0) focus_asset(a.uuid);
        else select_asset(a.uuid, AssetSelect::Toggle);
    }
    return n;
}

void Editor::draw_asset_audit() {
    if (!show_asset_audit_) {
        if (audit_) audit_.reset(); // rebuilt when the panel opens again
        return;
    }
    if (!ImGui::Begin("Asset Audit", &show_asset_audit_)) {
        ImGui::End();
        return;
    }
    if (!db_) {
        ImGui::TextDisabled("Open a project to see what its assets add to the game.");
        ImGui::End();
        return;
    }
    if (!audit_) refresh_asset_audit();
    if (kit::icon_text_button("Refresh", kit::Icon::Rotate)) refresh_asset_audit();
    kit::tooltip("Measure again (after importing, adding or deleting assets)");
    ImGui::SameLine();
    const bool any_unused = audit_ && audit_->unused > 0;
    if (kit::icon_text_button("Select Unused", kit::Icon::Check, false, any_unused)) {
        const std::size_t n = select_unused_assets();
        show_panel(Panel::Assets);
        notify(std::format("Selected {} unused asset{} in the Assets panel", n, n == 1 ? "" : "s"));
    }
    kit::tooltip("Select every unused asset in the Assets panel to review, move or delete them");
    ImGui::SameLine();
    ImGui::Checkbox("Unused only", &audit_unused_only_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##audit_filter", "Filter by path", &audit_filter_);
    if (!audit_) {
        ImGui::End();
        return;
    }
    const assets::SizeAudit& a = *audit_;
    ImGui::Text("%s in %zu assets", bytes(a.packed_bytes).c_str(), a.assets.size());
    kit::tooltip("What an export packs before compression: cooked textures and models (all platforms' variants), "
                 "other assets as their files. The texture profile of the target and zstd make the pack smaller.");
    ImGui::SameLine();
    ImGui::TextDisabled("  %zu unused (%s)", a.unused, bytes(a.unused_bytes).c_str());
    kit::tooltip("No chain of references from a scene, the project file or a file under scenes/ reaches them. "
                 "Assets loaded by a path a script builds at runtime look unused too: check before deleting.");
    if (a.not_imported) {
        ImGui::SameLine();
        ImGui::TextDisabled("  %zu not imported (counted at source size)", a.not_imported);
    }

    // Packed bytes by kind as one stacked bar, largest first.
    std::vector<std::size_t> kinds;
    for (std::size_t k = 0; k < a.kind_bytes.size(); ++k)
        if (a.kind_count[k]) kinds.push_back(k);
    std::ranges::sort(kinds, [&](std::size_t x, std::size_t y) { return a.kind_bytes[x] > a.kind_bytes[y]; });
    if (a.packed_bytes > 0) {
        // Status hues, not the accent (reserved for actions and selection); the rest share muted grey.
        const ImVec4 kColours[] = {tk::kInfo, tk::kSuccess, tk::kWarning, tk::kDanger, tk::kTextMuted, tk::kTextDisabled};
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, h = ImGui::GetTextLineHeight() * 0.8f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        float x = p0.x;
        for (std::size_t i = 0; i < kinds.size(); ++i) {
            const float seg = w * static_cast<float>(static_cast<double>(a.kind_bytes[kinds[i]]) / static_cast<double>(a.packed_bytes));
            dl->AddRectFilled(ImVec2(x, p0.y), ImVec2(x + seg, p0.y + h), ImGui::ColorConvertFloat4ToU32(kColours[std::min<std::size_t>(i, std::size(kColours) - 1)]));
            x += seg;
        }
        ImGui::Dummy(ImVec2(w, h));
        for (std::size_t i = 0; i < kinds.size(); ++i) {
            if (i) ImGui::SameLine();
            ImGui::TextColored(kColours[std::min<std::size_t>(i, std::size(kColours) - 1)], "%s %s",
                               assets::to_string(static_cast<assets::AssetKind>(kinds[i])), bytes(a.kind_bytes[kinds[i]]).c_str());
        }
    }

    constexpr ImGuiTableFlags kFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV |
                                       ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingFixedFit;
    if (ImGui::BeginTable("##audit", 5, kFlags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Size");
        ImGui::TableSetupColumn("Kind");
        ImGui::TableSetupColumn("Asset", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Used by");
        ImGui::TableSetupColumn("Notes");
        ImGui::TableHeadersRow();
        for (std::size_t i = 0; i < a.assets.size(); ++i) {
            const assets::AssetSize& s = a.assets[i];
            if (audit_unused_only_ && !s.unused) continue;
            if (!contains_folded(s.path, audit_filter_)) continue;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const std::string label = std::format("{}###audit{}", bytes(s.packed_bytes), i);
            if (ImGui::Selectable(label.c_str(), asset_selected(s.uuid), ImGuiSelectableFlags_SpanAllColumns) && db_->find(s.uuid)) {
                focus_asset(s.uuid);
                show_panel(Panel::Assets);
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("source %s%s", bytes(s.source_bytes).c_str(),
                                  s.cooked && !s.not_imported ? std::format(", cooked {}", bytes(s.cooked_bytes)).c_str() : "");
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(assets::to_string(s.kind));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(s.path.c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%u", s.users);
            ImGui::TableNextColumn();
            if (s.unused) ImGui::TextDisabled(s.used_only_by_unused ? "unused (only unused assets use it)" : "unused");
            else if (s.not_imported) ImGui::TextDisabled("not imported");
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

} // namespace gamut::editor
