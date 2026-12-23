// Vertex snapping for the Move gizmo (Unreal's V): the dragged pivot jumps to the nearest mesh
// vertex of another object under the pointer.

#include "gamut/editor/editor.hpp"

#include "gamut/assets/database.hpp"
#include "gamut/runtime/scene_lightmap.hpp"
#include "gamut/runtime/scene_view.hpp"
#include "gamut/scene/scene.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace gamut::editor {

using namespace scene;

namespace {

// At most this many vertices are kept per mesh; denser meshes keep an even subset (every n-th
// unique position), which still lands on corners and edges well enough to align props.
constexpr std::size_t kMaxSnapVertices = 65536;

std::vector<math::Vec3> unique_positions(const render::MeshData& m) {
    struct Key {
        std::int32_t x, y, z;
        bool operator==(const Key&) const = default;
    };
    struct KeyHash {
        std::size_t operator()(const Key& k) const noexcept {
            return static_cast<std::size_t>(k.x) * 73856093u ^ static_cast<std::size_t>(k.y) * 19349663u ^ static_cast<std::size_t>(k.z) * 83492791u;
        }
    };
    std::unordered_set<Key, KeyHash> seen;
    std::vector<math::Vec3> out;
    seen.reserve(m.vertices.size());
    for (const render::Vertex3D& v : m.vertices) {
        const Key k{static_cast<std::int32_t>(std::lround(v.position.x * 1e4f)), static_cast<std::int32_t>(std::lround(v.position.y * 1e4f)),
                    static_cast<std::int32_t>(std::lround(v.position.z * 1e4f))};
        if (seen.insert(k).second) out.push_back(v.position);
    }
    if (out.size() > kMaxSnapVertices) {
        const std::size_t step = (out.size() + kMaxSnapVertices - 1) / kMaxSnapVertices;
        std::size_t w = 0;
        for (std::size_t i = 0; i < out.size(); i += step) out[w++] = out[i];
        out.resize(w);
    }
    return out;
}

} // namespace

const std::vector<math::Vec3>& Editor::snap_vertices(Entity e) {
    static const std::vector<math::Vec3> kNone;
    const auto* mr = active_scene().world().get<MeshRendererComponent>(e);
    if (!mr) return kNone;
    const std::string key = mr->mesh_asset.is_nil() ? "prim:" + mr->primitive : mr->mesh_asset.to_string() + "#" + std::to_string(mr->mesh_index);
    if (const auto it = snap_vertices_.find(key); it != snap_vertices_.end()) return it->second;
    std::vector<math::Vec3> verts;
    if (mr->mesh_asset.is_nil()) {
        verts = unique_positions(runtime::primitive_mesh_data(mr->primitive));
    } else if (db_) {
        // Geometry only (no textures); the GPU cache drops its CPU copy after upload.
        if (auto m = db_->load_model_geometry(mr->mesh_asset); m && mr->mesh_index < m->meshes.size())
            verts = unique_positions(m->meshes[mr->mesh_index].data);
    }
    return snap_vertices_.emplace(key, std::move(verts)).first->second;
}

std::optional<math::Vec3> Editor::vertex_snap_target(math::Vec2 pixel, math::Vec2 size, float radius) {
    Scene& s = active_scene();
    if (runtime::scene_view_mode(s) == runtime::ViewMode::TwoD) return std::nullopt;
    const gizmo::View view = gizmo_view(size);
    std::unordered_set<std::uint64_t> moving;
    for (const GizmoTarget& t : gizmo_targets_)
        if (const Entity e = s.find(t.id); !e.is_null()) moving.insert(e.bits());
    if (gizmo_targets_.empty())
        for (const Uuid& id : selection())
            if (const Entity e = s.find(id); !e.is_null()) moving.insert(e.bits());
    // Children of a moving object move with it: never snap to them.
    auto moves = [&](Entity e) {
        for (Entity p = e; !p.is_null(); p = s.parent(p))
            if (moving.contains(p.bits())) return true;
        return false;
    };

    std::optional<math::Vec3> best;
    float best_d2 = radius * radius, best_depth = std::numeric_limits<float>::max();
    const render::Camera3D cam = camera_.camera3d();
    s.world().each<MeshRendererComponent, WorldTransform>([&](Entity e, const MeshRendererComponent& mr, const WorldTransform& wt) {
        if (!mr.visible || moves(e) || is_editor_unpickable(e) || is_editor_hidden(e)) return;
        // Cheap reject: the pointer must be near the projected bounds.
        bool has_mesh = false;
        const math::Aabb local = entity_bounds(e, &has_mesh);
        if (!has_mesh) return;
        math::Vec2 lo{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()}, hi{-lo.x, -lo.y};
        bool any_front = false, any_behind = false;
        for (int i = 0; i < 8; ++i) {
            const math::Vec3 c{(i & 1) ? local.max.x : local.min.x, (i & 2) ? local.max.y : local.min.y, (i & 4) ? local.max.z : local.min.z};
            if (const auto p = view.project(wt.matrix.transform_point(c))) {
                any_front = true;
                lo = {std::min(lo.x, p->x), std::min(lo.y, p->y)};
                hi = {std::max(hi.x, p->x), std::max(hi.y, p->y)};
            } else {
                any_behind = true;
            }
        }
        if (!any_front) return;
        if (!any_behind && (pixel.x < lo.x - radius || pixel.x > hi.x + radius || pixel.y < lo.y - radius || pixel.y > hi.y + radius)) return;
        for (const math::Vec3& v : snap_vertices(e)) {
            const math::Vec3 w = wt.matrix.transform_point(v);
            const auto p = view.project(w);
            if (!p) continue;
            const float dx = p->x - pixel.x, dy = p->y - pixel.y, d2 = dx * dx + dy * dy;
            if (d2 > best_d2 + 1.0f) continue;
            const float depth = math::length(w - cam.position);
            // Within a pixel of the best so far, the nearer vertex wins (front corners over back ones).
            if (d2 < best_d2 - 1.0f || depth < best_depth) {
                best = w;
                best_d2 = std::min(d2, best_d2);
                best_depth = depth;
            }
        }
    });
    return best;
}

} // namespace gamut::editor
