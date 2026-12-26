// SPDX-License-Identifier: Apache-2.0
// Hierarchy search terms: words match the entity's name; "t:Light" (or "type:")
// matches entities that have a component whose name contains "Light". All terms must match,
// in any order and ignoring case: "t:light t:script door" finds scripted lights named *door*.
#include "gamut/editor/editor.hpp"
#include "widgets.hpp"

#include "gamut/gameplay/framework.hpp"
#include "gamut/gameplay/gameplay.hpp"
#include "gamut/scene/reflect.hpp"

#include <string>
#include <string_view>

namespace gamut::editor {

using namespace scene;

namespace {

bool name_like(std::string_view id, std::string_view term) {
    if (kit::contains_icase(id, term)) return true;
    return kit::contains_icase(kit::humanize(id), term); // "mesh renderer" finds MeshRenderer
}

// "t:" or "type:" in any case; returns the length of the prefix, 0 when there is none.
std::size_t type_prefix(std::string_view term) {
    const auto lower = [](char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); };
    for (const std::string_view p : {std::string_view("type:"), std::string_view("t:")}) {
        if (term.size() < p.size()) continue;
        bool same = true;
        for (std::size_t k = 0; k < p.size() && same; ++k) same = lower(term[k]) == p[k];
        if (same) return p.size();
    }
    return 0;
}

} // namespace

bool Editor::entity_has_component_like(Entity e, std::string_view term) const {
    const Scene& s = const_cast<Editor*>(this)->active_scene();
    const ecs::World& w = s.world();
    if (term.empty()) return true;
    struct Builtin {
        std::string_view id;
        bool present;
    };
    const Builtin builtins[] = {{"MeshRenderer", w.has<MeshRendererComponent>(e)},
                                {"Sprite", w.has<SpriteComponent>(e)},
                                {"Light", w.has<LightComponent>(e)},
                                {"Camera", w.has<CameraComponent>(e)},
                                {"Script", w.has<script::ScriptComponent>(e)},
                                {"Rotator", w.has<gameplay::RotatorComponent>(e)},
                                {"Oscillator", w.has<gameplay::OscillatorComponent>(e)},
                                {"Inventory", w.has<gameplay::InventoryComponent>(e)},
                                {"Prefab", w.has<PrefabInstance>(e)}};
    for (const Builtin& b : builtins)
        if (b.present && name_like(b.id, term)) return true;
    for (const auto* schema : scene::schemas())
        if (w.get_raw(e, schema->id) != nullptr && name_like(schema->name, term)) return true;
    return false;
}

bool Editor::hierarchy_entity_matches(Entity e) const {
    const Scene& s = const_cast<Editor*>(this)->active_scene();
    const Name* n = s.world().get<Name>(e);
    const std::string_view name = n ? std::string_view(n->value) : std::string_view("Entity");
    const std::string query = hierarchy_query();
    const std::string_view q = query;
    // A filter without a type term keeps the old whole-phrase name match ("Main Camera").
    bool typed = false;
    for (std::size_t k = 0; k < q.size() && !typed; ++k)
        typed = (k == 0 || q[k - 1] == ' ') && type_prefix(q.substr(k)) > 0;
    if (!typed) return kit::contains_icase(name, q);
    std::size_t i = 0;
    while (i < q.size()) {
        while (i < q.size() && q[i] == ' ') ++i;
        std::size_t j = i;
        while (j < q.size() && q[j] != ' ') ++j;
        const std::string_view term = q.substr(i, j - i);
        i = j;
        if (term.empty()) continue;
        if (const std::size_t p = type_prefix(term); p > 0) {
            if (!entity_has_component_like(e, term.substr(p))) return false;
        } else if (!kit::contains_icase(name, term)) {
            return false;
        }
    }
    return true;
}

std::size_t Editor::select_hierarchy_matches(bool additive) {
    if (hierarchy_query().empty()) return 0;
    prune_selection();
    if (!additive) selection_.clear();
    Scene& s = active_scene();
    std::size_t n = 0;
    for (const Entity e : hierarchy_order()) {
        if (is_editor_locked(e) || !hierarchy_entity_matches(e)) continue;
        ++n;
        if (!is_selected(e)) selection_.push_back(s.uuid(e));
    }
    return n;
}

void Editor::set_hierarchy_scope(std::string term, std::string label) {
    hierarchy_scope_ = std::move(term);
    hierarchy_scope_label_ = std::move(label);
}

std::string Editor::hierarchy_query() const {
    if (hierarchy_scope_.empty()) return hierarchy_filter_;
    if (hierarchy_filter_.empty()) return hierarchy_scope_;
    return hierarchy_scope_ + " " + hierarchy_filter_;
}

} // namespace gamut::editor
