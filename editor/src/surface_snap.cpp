// SPDX-License-Identifier: Apache-2.0
// Surface snapping for the Move gizmo (ADR-0960, Unity's Ctrl+Shift drag): while held, the
// selection slides over the triangles (and terrain) under the pointer and rests against them.

#include "gamut/editor/editor.hpp"

#include "gamut/assets/database.hpp"
#include "gamut/runtime/scene_lightmap.hpp"
#include "gamut/runtime/scene_view.hpp"
#include "gamut/scene/scene.hpp"
#include "gamut/terrain/terrain.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <unordered_set>

namespace gamut::editor {

using namespace scene;

const Editor::SnapTriangles& Editor::snap_triangles(Entity e) {
    static const SnapTriangles kNone;
    auto& w = active_scene().world();
    const auto* mr = w.get<MeshRendererComponent>(e);
    if (!mr) return kNone;
    if (snap_triangles_.size() > 256) snap_triangles_.clear(); // regenerated procedural meshes get new ids
    if (const auto* pm = w.get<ProceduralMeshComponent>(e); pm && pm->mesh) {
        const std::string key = "proc:" + std::to_string(pm->mesh->id);
        if (const auto it = snap_triangles_.find(key); it != snap_triangles_.end()) return it->second;
        SnapTriangles t{pm->mesh->positions, pm->mesh->indices};
        return snap_triangles_.emplace(key, std::move(t)).first->second;
    }
    const std::string key = mr->mesh_asset.is_nil() ? "prim:" + mr->primitive : mr->mesh_asset.to_string() + "#" + std::to_string(mr->mesh_index);
    if (const auto it = snap_triangles_.find(key); it != snap_triangles_.end()) return it->second;
    SnapTriangles t;
    const auto take = [&t](const render::MeshData& m) {
        t.positions.reserve(m.vertices.size());
        for (const render::Vertex3D& v : m.vertices) t.positions.push_back(v.position);
        t.indices = m.indices;
    };
    if (mr->mesh_asset.is_nil()) take(runtime::primitive_mesh_data(mr->primitive));
    else if (db_)
        if (auto m = db_->load_model_geometry(mr->mesh_asset); m && mr->mesh_index < m->meshes.size()) take(m->meshes[mr->mesh_index].data);
    return snap_triangles_.emplace(key, std::move(t)).first->second;
}

std::optional<Editor::SurfaceSnapHit> Editor::surface_snap_target(math::Vec2 pixel, math::Vec2 size) {
    Scene& s = active_scene();
    if (runtime::scene_view_mode(s) == runtime::ViewMode::TwoD) return std::nullopt;
    const gizmo::View::Ray ray = gizmo_view(size).ray(pixel);
    std::unordered_set<std::uint64_t> moving;
    for (const GizmoTarget& t : gizmo_targets_)
        if (const Entity e = s.find(t.id); !e.is_null()) moving.insert(e.bits());
    if (gizmo_targets_.empty())
        for (const Uuid& id : selection())
            if (const Entity e = s.find(id); !e.is_null()) moving.insert(e.bits());
    return raycast_surfaces(ray.origin, ray.direction, 1e5f, [&](Entity e) { return moving.contains(e.bits()); });
}

std::optional<Editor::SurfaceSnapHit> Editor::raycast_surfaces(math::Vec3 origin, math::Vec3 direction, float max_distance,
                                                               const std::function<bool(Entity)>& skip) {
    Scene& s = active_scene();
    const gizmo::View::Ray ray{origin, direction};
    const auto moves = [&](Entity e) {
        if (!skip) return false;
        for (Entity p = e; !p.is_null(); p = s.parent(p))
            if (skip(p)) return true;
        return false;
    };

    std::optional<SurfaceSnapHit> best;
    float best_t = max_distance;
    s.world().each<MeshRendererComponent, WorldTransform>([&](Entity e, const MeshRendererComponent& mr, const WorldTransform& wt) {
        if (!mr.visible || moves(e) || is_editor_unpickable(e) || is_editor_hidden(e)) return;
        bool has_mesh = false;
        const math::Aabb box = entity_bounds(e, &has_mesh);
        if (!has_mesh) return;
        // Ray in the mesh's local space: t stays a world distance because d keeps its length
        // in world units (o + d t maps to world origin + direction t).
        const math::Mat4 inv = math::inverse(wt.matrix);
        const math::Vec3 o = inv.transform_point(ray.origin);
        const math::Vec3 d = inv.transform_point(ray.origin + ray.direction) - o;
        float t0 = 0.0f, t1 = best_t;
        const float ov[3] = {o.x, o.y, o.z}, dv[3] = {d.x, d.y, d.z};
        const float mn[3] = {box.min.x, box.min.y, box.min.z}, mx[3] = {box.max.x, box.max.y, box.max.z};
        for (int a = 0; a < 3; ++a) {
            if (std::abs(dv[a]) < 1e-12f) {
                if (ov[a] < mn[a] || ov[a] > mx[a]) return;
                continue;
            }
            float ta = (mn[a] - ov[a]) / dv[a], tb = (mx[a] - ov[a]) / dv[a];
            if (ta > tb) std::swap(ta, tb);
            t0 = std::max(t0, ta);
            t1 = std::min(t1, tb);
            if (t0 > t1) return;
        }
        const SnapTriangles& tris = snap_triangles(e);
        for (std::size_t i = 0; i + 2 < tris.indices.size(); i += 3) {
            const std::uint32_t ia = tris.indices[i], ib = tris.indices[i + 1], ic = tris.indices[i + 2];
            if (ia >= tris.positions.size() || ib >= tris.positions.size() || ic >= tris.positions.size()) continue;
            const math::Vec3 a = tris.positions[ia], b = tris.positions[ib], c = tris.positions[ic];
            // Moller-Trumbore, both faces (thin props and backfaces still hold things).
            const math::Vec3 e1 = b - a, e2 = c - a, p = math::cross(d, e2);
            const float det = math::dot(e1, p);
            if (std::abs(det) < 1e-12f) continue;
            const float inv_det = 1.0f / det;
            const math::Vec3 tv = o - a;
            const float u = math::dot(tv, p) * inv_det;
            if (u < 0.0f || u > 1.0f) continue;
            const math::Vec3 q = math::cross(tv, e1);
            const float v = math::dot(d, q) * inv_det;
            if (v < 0.0f || u + v > 1.0f) continue;
            const float t = math::dot(e2, q) * inv_det;
            if (t <= 0.0f || t >= best_t) continue;
            math::Vec3 n = math::normalize(math::transpose(inv).transform_vector(math::cross(e1, e2)));
            if (math::dot(n, ray.direction) > 0.0f) n = n * -1.0f; // face the viewer
            best_t = t;
            best = SurfaceSnapHit{ray.origin + ray.direction * t, n, e};
        }
    });
    if (terrains_) terrains_->update(s);
    if (const auto hit = terrain::raycast(s, ray.origin, ray.direction, best_t); hit && !moves(hit->entity))
        best = SurfaceSnapHit{hit->point, hit->normal, hit->entity};
    return best;
}

math::Vec3 Editor::surface_snap_pivot(const SurfaceSnapHit& hit, math::Vec3 pivot) {
    // The moving selection's current world box; the pivot slides along the normal so the box's
    // support point against the surface touches the hit plane.
    Scene& s = active_scene();
    math::Aabb box{{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()},
                   {-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()}};
    bool any = false;
    for (const GizmoTarget& t : gizmo_targets_) {
        const Entity root = s.find(t.id);
        if (root.is_null()) continue;
        std::vector<Entity> stack{root};
        while (!stack.empty()) {
            const Entity e = stack.back();
            stack.pop_back();
            for (const Entity c : s.children(e)) stack.push_back(c);
            bool mesh = false;
            const math::Aabb local = entity_bounds(e, &mesh);
            if (!mesh) continue;
            const math::Mat4 m = s.world_matrix(e);
            for (int i = 0; i < 8; ++i) {
                const math::Vec3 c = m.transform_point({i & 1 ? local.max.x : local.min.x, i & 2 ? local.max.y : local.min.y,
                                                        i & 4 ? local.max.z : local.min.z});
                box.min = math::min(box.min, c);
                box.max = math::max(box.max, c);
                any = true;
            }
        }
    }
    if (!any) return hit.point;
    const math::Vec3 n = hit.normal;
    const math::Vec3 support{n.x > 0 ? box.min.x : box.max.x, n.y > 0 ? box.min.y : box.max.y, n.z > 0 ? box.min.z : box.max.z};
    // Where the pivot is now (the drag has already moved the objects), relative to the support.
    const float lift = math::dot(pivot - support, n);
    // Along the surface the pivot follows the pointer; off it, it keeps the box resting on it.
    return hit.point + n * std::max(lift, 0.0f);
}

} // namespace gamut::editor
