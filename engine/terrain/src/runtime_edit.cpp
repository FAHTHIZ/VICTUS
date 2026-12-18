// SPDX-License-Identifier: Apache-2.0
// Run-time terrain edits (ADR-0406): gameplay sculpting and painting on a private copy of the
// heightfield, so the shared asset data (and the Studio's edit scene) never change.
#include "victus/terrain/terrain.hpp"

#include <algorithm>
#include <cmath>

namespace victus::terrain {

using scene::Entity;
using scene::Scene;

Heightfield* editable_data(Scene& scene, Entity entity) {
    auto& world = scene.world();
    if (!world.has<TerrainComponent>(entity)) return nullptr;
    auto* rt = world.get<TerrainRuntime>(entity);
    if (!rt || !rt->data) return nullptr;
    if (!rt->local) {
        const Heightfield* shared = rt->data.get();
        rt->local = std::make_shared<Heightfield>(*shared);
        // Queries in the same frame (height_at, raycast) see the copy at once. The copy is
        // identical to what was built (same chunk revisions), so chunk meshes, the collider and
        // foliage scatters carry over: the next update rebuilds only what the edit touches.
        const bool built = rt->built_data == shared;
        rt->data = rt->local;
        if (built) rt->built_data = rt->local.get();
        world.each<FoliageComponent, FoliageRuntime>([&](Entity, FoliageComponent&, FoliageRuntime& fr) {
            if (fr.terrain == entity && fr.built_data == shared) fr.built_data = rt->local.get();
        });
    }
    return rt->local.get();
}

SampleRect deform(Scene& scene, Entity entity, const Brush& brush, float x, float z, float amount,
                  std::optional<float> world_target) {
    auto& world = scene.world();
    const auto* wt = world.get<scene::WorldTransform>(entity);
    const auto* rt = world.get<TerrainRuntime>(entity);
    if (!wt || !rt || !rt->data || !std::isfinite(x) || !std::isfinite(z)) return {};
    const math::Vec3 size = rt->built_size;
    const math::Mat4 m = rigid_matrix(wt->matrix);
    const math::Mat4 inv = math::inverse(m);
    // Centre on the surface below the world point (exact for upright terrains).
    const float y = height_at(scene, entity, x, z).value_or(m.transform_point({}).y);
    const math::Vec3 local = inv.transform_point({x, y, z});
    Brush b = brush;
    if (b.mode == BrushMode::Flatten && world_target) {
        const float ly = inv.transform_point({x, *world_target, z}).y;
        b.target = size.y > 1e-6f ? std::clamp(ly / size.y, 0.0f, 1.0f) : 0.0f;
    }
    Heightfield* hf = editable_data(scene, entity);
    if (!hf) return {};
    return apply_brush(*hf, size, b, local.x, local.z, amount);
}

bool reset_edits(Scene& scene, Entity entity) {
    auto* rt = scene.world().get<TerrainRuntime>(entity);
    if (!rt || !rt->local) return false;
    rt->local.reset();
    rt->data.reset(); // re-resolved from the shared data by the next update
    return true;
}

bool has_edits(Scene& scene, Entity entity) {
    const auto* rt = scene.world().get<TerrainRuntime>(entity);
    return rt && rt->local;
}

} // namespace victus::terrain
