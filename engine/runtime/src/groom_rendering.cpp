// SPDX-License-Identifier: Apache-2.0
#include "groom_rendering.hpp"

#include "victus/core/log.hpp"
#include "victus/render/scene_renderer.hpp"
#include "victus/render/strands.hpp"
#include "victus/runtime/scene_rendering.hpp"
#include "victus/scene/scene.hpp"

#include <algorithm>
#include <cmath>

namespace victus::runtime {

using namespace math;

namespace {
// Eyelashes and brows are short and stiff: they follow the head exactly, which also saves their
// simulation cost (ADR-0370).
bool kinematic_region(groom::Region r) noexcept {
    return r == groom::Region::Eyelashes || r == groom::Region::Eyebrows;
}
std::uint64_t mix(std::uint64_t h, std::uint64_t v) noexcept {
    h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    return h;
}
} // namespace

const render::GpuMesh* GroomCache::chunk_mesh(render::GpuContext& ctx, std::uint32_t points) {
    if (auto it = chunk_meshes_.find(points); it != chunk_meshes_.end()) return &it->second;
    auto mesh = ctx.create_mesh(render::make_strand_chunk_mesh(points), "groom_strand_chunk");
    if (!mesh) {
        VICTUS_LOG_ERROR("runtime", "groom strand chunk mesh: {}", mesh.error().message);
        return nullptr;
    }
    return &chunk_meshes_.emplace(points, std::move(*mesh)).first->second;
}

void GroomCache::clear(render::GpuContext& ctx) {
    for (auto& [points, mesh] : chunk_meshes_) ctx.destroy(mesh);
    chunk_meshes_.clear();
    instances_.clear();
}

void GroomCache::extract(scene::Scene& scene, render::GpuContext& ctx, render::SceneRenderer& renderer,
                         const render::Camera3D& camera, std::uint32_t render_height, jobs::JobSystem* jobs,
                         ExtractStats& stats) {
    ++calls_;
    const render::SurfaceVertexStage* stage = nullptr;
    bool stage_checked = false;
    const float height = static_cast<float>(render_height ? render_height : 720u);
    const float pixel = 2.0f * std::tan(std::max(camera.fov_y, 1e-3f) * 0.5f) / height;
    // Quality tiers (ADR-0371): hair_detail scales the size LOD is picked from; without TAA the
    // coverage dither would show as noise, so strands draw solid at their widened width.
    const render::RenderSettings& rs = renderer.settings();
    const float detail = std::isfinite(rs.hair_detail) ? std::clamp(rs.hair_detail, 0.1f, 4.0f) : 1.0f;
    const float coverage_floor = rs.taa || renderer.stats().taa ? 0.0f : 1.0f;
    const auto now = std::chrono::steady_clock::now();
    scene.world().each<groom::GroomComponent, scene::WorldTransform>(
        [&](scene::Entity e, const groom::GroomComponent& c, const scene::WorldTransform& wt) {
            if (!c.enabled) return;
            if (!stage_checked) {
                stage = renderer.strand_vertex_stage();
                stage_checked = true;
            }
            if (!stage) return; // no strand shaders on this device
            const Uuid id = scene.uuid(e);
            Instance& inst = instances_[id];
            Vec3 pos, scale;
            Quat rot;
            decompose(wt.matrix, pos, rot, scale);
            const float s = std::max({std::abs(scale.x), std::abs(scale.y), std::abs(scale.z), 1e-4f});
            const groom::Attachment at{pos, rot, s};
            if (inst.layers.empty() || !(inst.key == c)) {
                inst.key = c;
                inst.groom = groom::build_component_groom(c);
                inst.layers.clear();
                inst.layers.resize(inst.groom.layers.size());
                for (std::size_t i = 0; i < inst.groom.layers.size(); ++i) {
                    LayerState& ls = inst.layers[i];
                    ls.sim.reset(inst.groom.layers[i], at);
                    ls.settings.kinematic = !c.simulate || kinematic_region(inst.groom.layers[i].region);
                }
                inst.stepped = false;
            }
            inst.seen = calls_;
            if (inst.groom.layers.empty()) return;
            ++stats.grooms;
            // Projected head height drives the LOD.
            const float radius = c.head_radius * s;
            const float dist = std::max(length(pos - camera.position), camera.z_near);
            const float px = 2.0f * radius / (dist * pixel);
            float dt = 0.0f;
            if (inst.stepped) dt = std::chrono::duration<float>(now - inst.last_step).count();
            const bool step = !inst.stepped || dt >= 0.001f; // several views in one frame share one step
            if (step) {
                inst.last_step = now;
                inst.stepped = true;
            }
            dt = std::clamp(dt, 0.0f, 1.0f / 20.0f);
            const groom::Sphere head{pos, radius * 0.97f};
            const float stiff = std::isfinite(c.stiffness) ? std::max(c.stiffness, 0.0f) : 1.0f;
            const float grav = std::isfinite(c.gravity) ? std::max(c.gravity, 0.0f) : 1.0f;
            for (std::size_t li = 0; li < inst.layers.size(); ++li) {
                const groom::Layer& layer = inst.groom.layers[li];
                LayerState& ls = inst.layers[li];
                if (step) {
                    groom::SimSettings ss = ls.settings;
                    ss.gravity = {0, -9.81f * grav, 0};
                    ss.wind = c.wind;
                    ss.global_stiffness = std::clamp(ss.global_stiffness * stiff, 0.0f, 1.0f);
                    ss.local_stiffness = std::clamp(ss.local_stiffness * stiff, 0.0f, 1.0f);
                    if (dt <= 0.0f || ss.kinematic)
                        ls.sim.snap(at);
                    else
                        ls.sim.step(dt, at, ss, std::span(&head, 1), {}, jobs);
                    stats.groom_guides += ls.sim.guide_count();
                }
                const groom::Lod lod = groom::select_lod(px * detail, c.quality, layer.style.segments);
                groom::deform_strands(layer, ls.sim.positions(), lod, ls.strands, jobs);
                if (ls.strands.strands == 0) continue;
                const std::uint32_t points = ls.strands.points_per_strand;
                const std::uint32_t chunks = render::pack_strand_chunks(ls.strands.points, ls.strands.colors, points, ls.palette);
                const render::GpuMesh* mesh = chunk_mesh(ctx, points);
                if (!mesh || chunks == 0) continue;
                const std::uint32_t per = render::strand_chunk_matrices(points);
                render::Material m;
                m.base_color = {1, 1, 1, 1};
                m.roughness = std::clamp(c.roughness, 0.05f, 1.0f);
                m.hair = true;
                m.hair_tilt = c.shift;
                m.hair_scatter = std::clamp(c.scatter, 0.0f, 1.0f) / 0.6f;
                m.vertex_stage = stage;
                m.shader_params[0] = {1.0f, pixel, 0.0015f, coverage_floor};
                const std::uint32_t strands_per = render::kStrandChunkStrands;
                for (std::uint32_t k = 0; k < chunks; ++k) {
                    Aabb b;
                    const std::uint32_t first = k * strands_per;
                    const std::uint32_t last = std::min(first + strands_per, ls.strands.strands);
                    float wmax = 0;
                    for (std::uint32_t si = first; si < last; ++si)
                        for (std::uint32_t j = 0; j < points; ++j) {
                            const Vec4 p = ls.strands.points[static_cast<std::size_t>(si) * points + j];
                            b.expand({p.x, p.y, p.z});
                            wmax = std::max(wmax, p.w);
                        }
                    if (!b.valid()) continue;
                    const Vec3 pad{wmax + 0.002f, wmax + 0.002f, wmax + 0.002f};
                    b.min = b.min - pad;
                    b.max = b.max + pad;
                    const std::uint64_t motion = mix(mix(mix(0x67726f6f6dull, id.hi ^ (id.lo * 31u)), li), k);
                    renderer.submit_skinned(*mesh, m, Mat4::identity(),
                                            std::span<const Mat4>(ls.palette).subspan(static_cast<std::size_t>(k) * per, per), b,
                                            motion);
                    ++stats.groom_chunks;
                }
                stats.groom_strands += ls.strands.strands;
            }
        });
    // Forget grooms whose entity is gone (or disabled) for a while.
    std::erase_if(instances_, [&](const auto& kv) { return calls_ - kv.second.seen > 600; });
}

} // namespace victus::runtime
