// SPDX-License-Identifier: Apache-2.0
// Entity copy, cut and paste (ADR-1247): Ctrl+C / Ctrl+X / Ctrl+V in the viewport and Hierarchy.
// The clipboard is JSON text ("gamut.entities") holding each copied subtree's snapshots and the
// root's world transform; it also goes on the system clipboard, so objects move between scenes
// and between Studio windows. Paste gives every entity a new UUID, remaps references between the
// copied entities, keeps world placement and lands next to the selection.
#include "gamut/editor/editor.hpp"
#include "gamut/core/json.hpp"
#include "gamut/scene/prefab.hpp"

#include <algorithm>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace gamut::editor {
using namespace scene;
namespace {

constexpr std::string_view kFormat = "gamut.entities";

json::Value vec(math::Vec3 v) {
    json::Value a = json::Value::array();
    a.push(v.x);
    a.push(v.y);
    a.push(v.z);
    return a;
}
math::Vec3 vec(const json::Value& v, math::Vec3 fallback) {
    if (!v.is_array() || v.size() != 3) return fallback;
    return {v[0].as_float(fallback.x), v[1].as_float(fallback.y), v[2].as_float(fallback.z)};
}

// Replaces every string equal to an old uuid, anywhere in `v` (references between copied entities).
void remap_strings(json::Value& v, const std::unordered_map<std::string, std::string>& map) {
    if (v.is_string()) {
        if (auto it = map.find(v.as_string()); it != map.end()) v = json::Value(it->second);
    } else if (v.is_array()) {
        for (json::Value& x : v.as_array()) remap_strings(x, map);
    } else if (v.is_object()) {
        for (auto& [k, x] : v.as_object()) remap_strings(x, map);
    }
}

void erase_key(json::Value& obj, std::string_view key) {
    if (!obj.is_object()) return;
    std::erase_if(obj.as_object(), [&](const auto& kv) { return kv.first == key; });
}

} // namespace

std::string Editor::copy_selected_text() {
    prune_selection();
    Scene& s = active_scene();
    json::Value roots = json::Value::array();
    for (const Uuid& u : selection_) {
        const Entity e = s.find(u);
        bool covered = false;
        for (const Uuid& v : selection_)
            if (v != u && s.is_descendant(e, s.find(v))) covered = true;
        if (e.is_null() || covered) continue;
        math::Vec3 t, sc;
        math::Quat r;
        math::decompose(s.world_matrix(e), t, r, sc);
        json::Value root = json::Value::object();
        root.set("position", vec(t));
        json::Value q = json::Value::array();
        q.push(r.x);
        q.push(r.y);
        q.push(r.z);
        q.push(r.w);
        root.set("rotation", std::move(q));
        root.set("scale", vec(sc));
        root.set("entities", s.save_subtree(e));
        roots.push(std::move(root));
    }
    if (roots.size() == 0) return {};
    json::Value doc = json::Value::object();
    doc.set("format", std::string(kFormat));
    doc.set("version", 1);
    doc.set("roots", std::move(roots));
    return json::stringify(doc) + "\n";
}

std::size_t Editor::copy_selected() {
    std::string text = copy_selected_text();
    if (text.empty()) return 0;
    const auto doc = json::parse(text);
    const std::size_t n = doc ? (*doc)["roots"].size() : 0;
    if (platform_) platform_->set_clipboard(text);
    entity_clipboard_ = std::move(text);
    notify(n == 1 ? "Copied 1 object" : "Copied " + std::to_string(n) + " objects");
    return n;
}

std::size_t Editor::cut_selected() {
    const std::size_t n = copy_selected();
    if (n) delete_selected();
    return n;
}

bool Editor::can_paste_entities() const {
    if (!entity_clipboard_.empty()) return true;
    if (!platform_) return false;
    const std::string sys = platform_->clipboard();
    return sys.find(kFormat) != std::string::npos;
}

std::size_t Editor::paste_entities(std::string_view text) {
    if (play_state_ != PlayState::Editing) return 0;
    std::string source(text);
    if (source.empty() && platform_) {
        std::string sys = platform_->clipboard();
        if (sys.find(kFormat) != std::string::npos) source = std::move(sys);
    }
    if (source.empty()) source = entity_clipboard_;
    auto doc = json::parse(source);
    if (!doc || !doc->is_object() || (*doc)["format"].as_string_or("") != kFormat || !(*doc)["roots"].is_array())
        return 0;
    Scene& s = active_scene();
    prune_selection();
    // Next to the primary selection (as its sibling), or at the scene root.
    const Entity parent = selection_.empty() ? kNullEntity : s.parent(s.find(selection_.front()));
    const Uuid parent_id = parent.is_null() ? Uuid{} : s.uuid(parent);
    const math::Mat4 parent_inv = parent.is_null() ? math::Mat4{} : math::inverse(s.world_matrix(parent));
    std::vector<Uuid> created;
    for (const json::Value& root : (*doc)["roots"].as_array()) {
        json::Value entities = root["entities"];
        if (!entities.is_array() || entities.size() == 0) continue;
        std::unordered_map<std::string, std::string> map;
        for (const json::Value& ev : entities.as_array()) map.emplace(ev["uuid"].as_string_or(""), Uuid::generate().to_string());
        map.erase("");
        remap_strings(entities, map);
        // Parts of a prefab instance that was not copied with them become ordinary entities.
        std::unordered_set<std::string> in_instance;
        for (std::size_t i = 0; i < entities.size(); ++i) {
            json::Value& ev = entities.as_array()[i];
            if (!ev.is_object()) continue;
            const std::string id = ev["uuid"].as_string_or("");
            const bool parent_in = i > 0 && in_instance.contains(ev["parent"].as_string_or(""));
            for (auto& [k, c] : ev.as_object())
                if (k == "components") {
                    if (!parent_in) erase_key(c, "PrefabPart");
                    if (parent_in || c.find("PrefabInstance")) in_instance.insert(id);
                }
        }
        json::Value& first = entities.as_array()[0];
        if (parent_id.is_nil()) erase_key(first, "parent");
        else first.set("parent", parent_id.to_string());
        erase_key(first, "next");
        bool ok = true;
        for (const json::Value& ev : entities.as_array())
            if (!s.restore_entity(ev)) {
                ok = false;
                break;
            }
        Uuid rid;
        const Entity r = Uuid::parse(first["uuid"].as_string_or(""), rid) ? s.find(rid) : kNullEntity;
        if (!ok || r.is_null()) {
            if (!r.is_null()) s.destroy(r);
            notify("Could not paste: the clipboard has an object this scene cannot load", true);
            continue;
        }
        const json::Value& q = root["rotation"];
        const math::Quat rot = q.is_array() && q.size() == 4
                                   ? math::Quat{q[0].as_float(0), q[1].as_float(0), q[2].as_float(0), q[3].as_float(1)}
                                   : math::Quat{};
        const math::Mat4 world = math::Mat4::trs(vec(root["position"], {}), rot, vec(root["scale"], {1, 1, 1}));
        if (Transform* t = s.world().get<Transform>(r)) math::decompose(parent_inv * world, t->position, t->rotation, t->scale);
        created.push_back(rid);
    }
    s.update_transforms();
    if (created.empty()) return 0;
    auto after = capture_subtrees(s, created);
    undo_.push({created.size() == 1 ? "Paste" : "Paste " + std::to_string(created.size()) + " objects", absent(after), after});
    update_title();
    selection_ = created;
    return created.size();
}

} // namespace gamut::editor
