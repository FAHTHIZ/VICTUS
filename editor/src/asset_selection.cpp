// SPDX-License-Identifier: Apache-2.0
// Multi-selection in the Assets panel (ADR-0589): Ctrl/Cmd+click toggles, Shift+click selects a
// range of the rows shown, Ctrl+A selects every row shown. Bulk actions: move by dropping on a
// folder, delete with one confirmation, and Model Import Settings for every selected model.
#include "victus/editor/editor.hpp"
#include "victus/ui/style.hpp"
#include "widgets.hpp"

#include <imgui.h>

#include <algorithm>
#include <format>
#include <set>

namespace victus::editor {

namespace tok = ui::tokens;

namespace {
constexpr const char* kDeleteManyPopup = "Delete Assets";

bool contains(const std::vector<Uuid>& v, const Uuid& u) { return std::find(v.begin(), v.end(), u) != v.end(); }
} // namespace

std::vector<Uuid> Editor::selected_assets() const {
    std::vector<Uuid> out;
    if (!db_ || asset_focus_.is_nil()) return out;
    if (!contains(asset_selection_, asset_focus_)) {
        if (db_->find(asset_focus_)) out.push_back(asset_focus_);
        return out;
    }
    for (const Uuid& u : asset_selection_)
        if (db_->find(u)) out.push_back(u);
    return out;
}

bool Editor::asset_selected(const Uuid& asset) const {
    if (asset.is_nil()) return false;
    if (asset == asset_focus_) return true;
    return contains(asset_selection_, asset_focus_) && contains(asset_selection_, asset);
}

void Editor::select_asset(const Uuid& asset, AssetSelect mode, std::span<const Uuid> visible) {
    // The selection as it is now (a bare focus counts as a one-asset selection).
    std::vector<Uuid> cur = contains(asset_selection_, asset_focus_) ? asset_selection_ : std::vector<Uuid>{};
    if (cur.empty() && !asset_focus_.is_nil()) cur.push_back(asset_focus_);
    switch (mode) {
    case AssetSelect::Replace:
        asset_selection_ = {asset};
        asset_focus_ = asset;
        asset_anchor_ = asset;
        asset_range_.clear();
        return;
    case AssetSelect::Toggle:
        if (contains(cur, asset)) {
            std::erase(cur, asset);
            asset_focus_ = cur.empty() ? Uuid{} : cur.back();
        } else {
            cur.push_back(asset);
            asset_focus_ = asset;
        }
        asset_selection_ = std::move(cur);
        asset_anchor_ = asset;
        return;
    case AssetSelect::Range: {
        const auto a = std::find(visible.begin(), visible.end(), asset_anchor_);
        const auto b = std::find(visible.begin(), visible.end(), asset);
        if (asset_anchor_.is_nil() || a == visible.end() || b == visible.end()) {
            select_asset(asset, AssetSelect::Replace); // no usable anchor: behave like a click
            return;
        }
        // The range replaces what an earlier Shift+click added, keeping Ctrl+clicked picks (as
        // file managers do): rebuild from the selection before the range plus the new range.
        const auto lo = std::min(a, b), hi = std::max(a, b);
        std::vector<Uuid> out;
        for (const Uuid& u : cur)
            if (!contains(asset_range_, u)) out.push_back(u);
        asset_range_.assign(lo, hi + 1);
        for (const Uuid& u : asset_range_)
            if (!contains(out, u)) out.push_back(u);
        asset_selection_ = std::move(out);
        asset_focus_ = asset;
        return;
    }
    }
}

void Editor::select_all_assets(std::span<const Uuid> visible) {
    if (visible.empty()) return;
    asset_selection_.assign(visible.begin(), visible.end());
    if (!contains(asset_selection_, asset_focus_)) asset_focus_ = asset_selection_.front();
    asset_anchor_ = asset_focus_;
    asset_range_.clear();
}

void Editor::click_asset(const assets::AssetRecord& r, bool right) {
    const ImGuiIO& io = ImGui::GetIO();
    if (right) {
        // Right-clicking inside the selection keeps it, so the menu acts on all of it.
        if (asset_selected(r.uuid)) asset_focus_ = r.uuid;
        else select_asset(r.uuid, AssetSelect::Replace);
        return;
    }
    if (io.KeyShift) select_asset(r.uuid, AssetSelect::Range, asset_visible_);
    else if (io.KeyCtrl || io.KeySuper) select_asset(r.uuid, AssetSelect::Toggle);
    else select_asset(r.uuid, AssetSelect::Replace);
}

std::size_t Editor::move_assets_to_folder(std::span<const Uuid> list, std::string_view folder, std::vector<std::string>* errors) {
    const std::vector<Uuid> ids(list.begin(), list.end()); // moving changes records, not uuids
    std::size_t moved = 0;
    for (const Uuid& id : ids) {
        if (auto st = move_asset_to_folder(id, folder); st.ok()) ++moved;
        else if (errors) errors->push_back(st.error().message);
    }
    // move_asset_to_folder focuses each asset it moves; keep the whole group selected.
    if (ids.size() > 1) {
        asset_selection_ = ids;
        if (!contains(asset_selection_, asset_focus_)) asset_focus_ = ids.front();
    }
    return moved;
}

std::size_t Editor::delete_assets(std::span<const Uuid> list, std::vector<std::string>* errors) {
    const std::vector<Uuid> ids(list.begin(), list.end());
    std::size_t deleted = 0;
    for (const Uuid& id : ids) {
        if (auto st = delete_asset(id); st.ok()) ++deleted;
        else if (errors) errors->push_back(st.error().message);
    }
    std::erase_if(asset_selection_, [&](const Uuid& u) { return !db_ || !db_->find(u); });
    if (!asset_focus_.is_nil() && (!db_ || !db_->find(asset_focus_)))
        asset_focus_ = asset_selection_.empty() ? Uuid{} : asset_selection_.back();
    return deleted;
}

void Editor::begin_delete_assets(std::span<const Uuid> list) {
    if (!db_) return;
    std::vector<Uuid> ids;
    for (const Uuid& u : list)
        if (db_->find(u) && !contains(ids, u)) ids.push_back(u);
    if (ids.size() == 1) {
        begin_delete_asset(ids.front());
        return;
    }
    delete_many_ = std::move(ids);
    // Files that use any of them and are not being deleted with them.
    std::set<std::string> deleted_paths;
    for (const Uuid& u : delete_many_) deleted_paths.insert(db_->find(u)->path);
    rename_users_.clear();
    std::set<std::string> seen;
    for (const Uuid& u : delete_many_)
        for (auto& user : asset_users(u))
            if (!deleted_paths.contains(user.file) && seen.insert(user.file).second) rename_users_.push_back(std::move(user));
}

bool Editor::open_model_import_settings_for_selection() {
    if (!db_) return false;
    std::vector<Uuid> models;
    for (const Uuid& u : selected_assets())
        if (const auto* r = db_->find(u); r && r->kind == assets::AssetKind::Model) models.push_back(u);
    if (models.empty()) return false;
    // The focused model opens the dialog; the rest are ticked under "Also apply to other models".
    const Uuid main = contains(models, asset_focus_) ? asset_focus_ : models.front();
    if (!open_model_import_settings(main)) return false;
    for (const Uuid& u : models)
        if (u != main) import_model_also_.push_back(u);
    return true;
}

void Editor::draw_asset_selection_items(const assets::AssetRecord& r) {
    const std::vector<Uuid> sel = selected_assets();
    if (sel.size() < 2 || !contains(sel, r.uuid)) return;
    std::size_t models = 0;
    for (const Uuid& u : sel)
        if (const auto* a = db_->find(u); a && a->kind == assets::AssetKind::Model) ++models;
    ImGui::TextDisabled("%zu assets selected", sel.size());
    ImGui::Separator();
    if (models > 0 && !db_->packaged()) {
        const std::string label = std::format("Import Settings for {} Model{}...", models, models == 1 ? "" : "s");
        if (ImGui::MenuItem(label.c_str())) (void)open_model_import_settings_for_selection();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Edit one model's settings and apply the changed fields to every selected model");
    }
    if (!db_->packaged()) {
        const std::string lbl = std::format("Labels for {} Assets...", sel.size());
        if (ImGui::MenuItem(lbl.c_str())) begin_edit_asset_labels(sel);
    }
    const std::string del = std::format("Delete {} Assets...", sel.size());
    if (ImGui::MenuItem(del.c_str(), "Delete")) begin_delete_assets(sel);
    if (ImGui::MenuItem("Copy Paths")) {
        std::string text;
        for (const Uuid& u : sel) {
            if (!text.empty()) text += '\n';
            text += db_->find(u)->path;
        }
        ImGui::SetClipboardText(text.c_str());
    }
    ImGui::TextDisabled("Drag onto a folder to move all of them");
    ImGui::Separator();
}

void Editor::draw_delete_assets_dialog() {
    if (delete_many_.empty()) return;
    if (!ImGui::IsPopupOpen(kDeleteManyPopup)) ImGui::OpenPopup(kDeleteManyPopup);
    if (!ImGui::BeginPopupModal(kDeleteManyPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    std::erase_if(delete_many_, [&](const Uuid& u) { return !db_ || !db_->find(u); });
    if (delete_many_.empty()) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    ImGui::Text("Delete %zu assets?", delete_many_.size());
    for (std::size_t i = 0; i < delete_many_.size() && i < 8; ++i) ImGui::BulletText("assets/%s", db_->find(delete_many_[i])->path.c_str());
    if (delete_many_.size() > 8) ImGui::TextColored(tok::kTextMuted, "and %zu more", delete_many_.size() - 8);
    if (rename_users_.empty()) {
        ImGui::TextColored(tok::kTextMuted, "Nothing else in this project uses them.");
    } else {
        kit::icon(kit::Icon::Warning, tok::kWarning);
        ImGui::SameLine();
        ImGui::TextColored(tok::kWarning, "%zu other file%s still use%s them and will show them as missing:", rename_users_.size(),
                           rename_users_.size() == 1 ? "" : "s", rename_users_.size() == 1 ? "s" : "");
        for (std::size_t i = 0; i < rename_users_.size() && i < 8; ++i) ImGui::BulletText("%s", rename_users_[i].file.c_str());
        if (rename_users_.size() > 8) ImGui::TextColored(tok::kTextMuted, "and %zu more", rename_users_.size() - 8);
    }
    ImGui::TextColored(tok::kTextMuted, "They go to the Trash (Assets > Trash...), where you can restore them.");
    ImGui::PushStyleColor(ImGuiCol_Button, tok::kDanger);
    ImGui::PushStyleColor(ImGuiCol_Text, tok::kSurfaceBase);
    const bool del = ImGui::Button("Move to Trash", ImVec2(140, 0)) || ImGui::IsKeyPressed(ImGuiKey_Enter, false);
    ImGui::PopStyleColor(2);
    if (del) {
        std::vector<std::string> errors;
        const std::vector<Uuid> ids = std::move(delete_many_);
        delete_many_.clear();
        (void)delete_assets(ids, &errors);
        if (!errors.empty())
            notify(std::format("{} of {} assets were not deleted: {}", errors.size(), ids.size(), errors.front()), true);
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        delete_many_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace victus::editor
