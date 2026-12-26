// SPDX-License-Identifier: Apache-2.0
// Copy, paste and reset component values in the Inspector. Values travel
// as the component's scene JSON, so every serialized component works, including plugin and
// schema-driven ones, and an edit is one undo step.
#include "gamut/editor/editor.hpp"
#include "gamut/scene/prefab.hpp"
#include <imgui.h>
#include <algorithm>
#include <format>
#include <memory>
#include <new>

namespace gamut::editor {
using scene::Entity;
using scene::Scene;

namespace {
const scene::ComponentSerializer* serializer(std::string_view type) {
    return scene::SerializerRegistry::instance().by_name(type);
}

// Builds a freshly constructed component, loads `data` into it and move-assigns it over `dst`.
// Serializers omit fields at their default and loading keeps the current value of a missing
// field, so loading straight into `dst` would keep stale values. Empty `data` resets.
Status assign_fresh(const scene::ComponentSerializer& ser, void* dst, const json::Value& data) {
    const ecs::ComponentInfo& info = ecs::ComponentRegistry::instance().info(ser.id);
    if (!info.construct || !info.destroy || !info.move_assign || info.size == 0)
        return make_error(ErrorCode::Unsupported, ser.name + " cannot be copied or reset");
    const std::size_t align = std::max<std::size_t>(info.align, alignof(std::max_align_t));
    struct Buffer {
        void* p;
        std::size_t a;
        ~Buffer() { ::operator delete(p, std::align_val_t(a)); }
    } buf{::operator new(info.size, std::align_val_t(align)), align};
    info.construct(buf.p);
    Status st = data.is_object() ? ser.load(buf.p, data) : Status{};
    if (st.ok()) info.move_assign(dst, buf.p);
    info.destroy(buf.p);
    return st;
}

std::vector<Uuid> edit_ids(const Scene& s, Entity e) {
    std::vector<Uuid> ids{s.uuid(e)};
    if (const Entity root = scene::instance_root(s, e); !root.is_null() && root != e) ids.push_back(s.uuid(root));
    return ids;
}
} // namespace

bool Editor::copy_component(Entity e, std::string_view type) {
    const Scene& s = active_scene();
    const auto* ser = serializer(type);
    if (!ser) return false;
    const void* comp = s.world().get_raw(e, ser->id);
    if (!comp) return false;
    component_clipboard_type_ = ser->name;
    component_clipboard_ = ser->save(comp);
    if (ImGui::GetCurrentContext()) {
        // Also as text, so values can be pasted into a bug report or another Studio. Compact, so
        // it stays one line in chat and issue trackers.
        json::Value doc = json::Value::object();
        doc.set("gamut_component", json::Value(ser->name));
        doc.set("data", component_clipboard_);
        ImGui::SetClipboardText(json::stringify(doc, false).c_str());
    }
    return true;
}

bool Editor::can_paste_component(Entity e, std::string_view type) {
    if (component_clipboard_type_.empty()) return false;
    if (!type.empty() && type != component_clipboard_type_) return false;
    const auto* ser = serializer(component_clipboard_type_);
    return ser && active_scene().world().alive(e);
}

Status Editor::paste_component(Entity e) {
    if (component_clipboard_type_.empty()) return make_error(ErrorCode::InvalidArgument, "no component has been copied");
    const auto* ser = serializer(component_clipboard_type_);
    if (!ser) return make_error(ErrorCode::NotFound, "component type " + component_clipboard_type_ + " is not available");
    Scene& s = active_scene();
    if (!s.world().alive(e)) return make_error(ErrorCode::InvalidArgument, "no entity to paste onto");
    auto before = capture(s, edit_ids(s, e));
    const bool existed = s.world().get_raw(e, ser->id) != nullptr;
    void* comp = s.world().add_raw(e, ser->id);
    if (auto st = assign_fresh(*ser, comp, component_clipboard_); !st.ok()) {
        (void)apply_states(s, before); // put the entity back as it was
        return st;
    }
    mark_prefab_overrides(e, before);
    record_edit(existed ? "Paste " + component_clipboard_type_ + " Values" : "Paste " + component_clipboard_type_, std::move(before));
    return {};
}

Status Editor::paste_component_to_selection() {
    if (component_clipboard_type_.empty()) return make_error(ErrorCode::InvalidArgument, "no component has been copied");
    const auto* ser = serializer(component_clipboard_type_);
    if (!ser) return make_error(ErrorCode::NotFound, "component type " + component_clipboard_type_ + " is not available");
    prune_selection();
    Scene& s = active_scene();
    std::vector<Entity> targets;
    std::vector<Uuid> ids;
    for (const Uuid& u : selection_)
        if (const Entity e = s.find(u); !e.is_null()) {
            targets.push_back(e);
            for (const Uuid& id : edit_ids(s, e))
                if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
        }
    if (targets.empty()) return make_error(ErrorCode::InvalidArgument, "nothing is selected");
    auto before = capture(s, ids);
    for (const Entity e : targets) {
        if (auto st = assign_fresh(*ser, s.world().add_raw(e, ser->id), component_clipboard_); !st.ok()) {
            (void)apply_states(s, before); // all or nothing
            return st;
        }
    }
    for (const Entity e : targets) mark_prefab_overrides(e, before);
    record_edit(std::format("Paste {} Values ({} objects)", component_clipboard_type_, targets.size()), std::move(before));
    return {};
}

Status Editor::reset_component(Entity e, std::string_view type) {
    const auto* ser = serializer(type);
    if (!ser) return make_error(ErrorCode::NotFound, "unknown component type " + std::string(type));
    Scene& s = active_scene();
    void* comp = s.world().get_raw(e, ser->id);
    if (!comp) return make_error(ErrorCode::NotFound, std::string(type) + " is not on this entity");
    auto before = capture(s, edit_ids(s, e));
    if (auto st = assign_fresh(*ser, comp, json::Value::object()); !st.ok()) {
        (void)apply_states(s, before);
        return st;
    }
    mark_prefab_overrides(e, before);
    record_edit("Reset " + ser->name, std::move(before));
    return {};
}

void Editor::component_card_menu(Entity e, std::string_view type) {
    if (!ImGui::BeginPopupContextItem("##component_menu")) return;
    const std::string t(type);
    if (ImGui::MenuItem("Copy Component")) pending_component_ops_.push_back([this, e, t] { (void)copy_component(e, t); });
    const bool same = can_paste_component(e, type);
    std::string paste = "Paste Component Values";
    if (!component_clipboard_type_.empty() && !same) paste += " (" + component_clipboard_type_ + " copied)";
    if (ImGui::MenuItem(paste.c_str(), nullptr, false, same))
        pending_component_ops_.push_back([this, e] {
            if (auto st = paste_component(e); !st.ok()) notify(st.error().message, true);
        });
    // Several objects selected: paste onto all of them at once (ADR-1254).
    if (selection_.size() > 1 && is_selected(e) &&
        ImGui::MenuItem(std::format("Paste Values to All {} Selected", selection_.size()).c_str(), nullptr, false,
                        !component_clipboard_type_.empty()))
        pending_component_ops_.push_back([this] {
            if (auto st = paste_component_to_selection(); !st.ok()) notify(st.error().message, true);
        });
    if (ImGui::MenuItem("Reset to Defaults"))
        pending_component_ops_.push_back([this, e, t] {
            if (auto st = reset_component(e, t); !st.ok()) notify(st.error().message, true);
        });
    ImGui::EndPopup();
}

void Editor::run_pending_component_ops() {
    // Run after the Inspector has finished drawing: adding a component can move the entity's
    // other components, which the Inspector holds pointers to while it draws.
    auto ops = std::move(pending_component_ops_);
    pending_component_ops_.clear();
    for (auto& op : ops) op();
}
} // namespace gamut::editor
