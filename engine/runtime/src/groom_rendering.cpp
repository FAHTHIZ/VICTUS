// SPDX-License-Identifier: Apache-2.0
#include "groom_rendering.hpp"

#include "gamut/animation/animation.hpp"
#include "gamut/assets/database.hpp"
#include "gamut/core/log.hpp"
#include "gamut/render/scene_renderer.hpp"
#include "gamut/render/strands.hpp"
#include "gamut/runtime/scene_rendering.hpp"
#include "gamut/scene/scene.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>

namespace gamut::runtime {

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
std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// The node named `joint` (case-insensitive; else the first whose name contains it), or -1.
std::int32_t find_node(const assets::CookedModel& model, std::string_view joint) {
    const std::string want = lower(joint);
    if (want.empty()) return -1;
    for (std::size_t i = 0; i < model.nodes.size(); ++i)
        if (lower(model.nodes[i].name) == want) return static_cast<std::int32_t>(i);
    for (std::size_t i = 0; i < model.nodes.size(); ++i)
        if (lower(model.nodes[i].name).find(want) != std::string::npos) return static_cast<std::int32_t>(i);
    return -1;
}

bool descends_from(const assets::CookedModel& model, std::uint32_t node, std::int32_t ancestor) {
    for (std::int32_t n = static_cast<std::int32_t>(node); n >= 0 && static_cast<std::size_t>(n) < model.nodes.size();
         n = model.nodes[static_cast<std::size_t>(n)].parent)
        if (n == ancestor) return true;
    return false;
}
} // namespace

const render::GpuMesh* GroomCache::chunk_mesh(render::GpuContext& ctx, std::uint32_t points) {
    if (auto it = chunk_meshes_.find(points); it != chunk_meshes_.end()) return &it->second;
    auto mesh = ctx.create_mesh(render::make_strand_chunk_mesh(points), "groom_strand_chunk");
    if (!mesh) {
        GAMUT_LOG_ERROR("runtime", "groom strand chunk mesh: {}", mesh.error().message);
        return nullptr;
    }
    return &chunk_meshes_.emplace(points, *mesh).first->second;
}

void GroomCache::clear(render::GpuContext& ctx) {
    for (auto& [points, mesh] : chunk_meshes_) ctx.destroy(mesh);
    chunk_meshes_.clear();
    instances_.clear();
}

void GroomCache::extract(scene::Scene& scene, GpuAssetCache& assets, render::SceneRenderer& renderer,
                         const render::Camera3D& camera, std::uint32_t render_height, jobs::JobSystem* jobs,
                         ExtractStats& stats) {
    ++calls_;
    render::GpuContext& ctx = assets.context();
    auto& w = scene.world();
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
    w.each<groom::GroomComponent, scene::WorldTransform>(
        [&](scene::Entity e, const groom::GroomComponent& c, const scene::WorldTransform& wt) {
            if (!c.enabled) return;
            if (!stage_checked) {
                stage = renderer.strand_vertex_stage();
                stage_checked = true;
            }
            if (!stage) return; // no strand shaders on this device
            const Uuid id = scene.uuid(e);
            Instance& inst = instances_[id];
            inst.seen = calls_;
            Vec3 pos, scale;
            Quat rot;
            decompose(wt.matrix, pos, rot, scale);
            const float s = std::max({std::abs(scale.x), std::abs(scale.y), std::abs(scale.z), 1e-4f});
            const groom::Attachment at{pos, rot, s};
            const bool on_mesh = c.surface == groom::GroomSurface::Mesh;
            const auto* mr = on_mesh ? w.get<scene::MeshRendererComponent>(e) : nullptr;
            const auto* sk = on_mesh ? w.get<animation::SkinnedMeshComponent>(e) : nullptr;
            const GpuModel* gm = nullptr;
            if (on_mesh) {
                if (!mr || mr->mesh_asset.is_nil()) {
                    if (!inst.failed || !(inst.key == c))
                        GAMUT_LOG_WARN("groom", "groom on '{}': surface 'mesh' needs a MeshRenderer with a model on the same entity",
                                       id.to_string());
                    inst.key = c;
                    inst.failed = true;
                    inst.layers.clear();
                    return;
                }
                auto model = assets.model(mr->mesh_asset);
                if (!model) return; // pending or missing: the MeshRenderer reports it
                gm = *model;
            }
            const bool mesh_changed = on_mesh && (inst.tried_model != mr->mesh_asset || inst.tried_index != mr->mesh_index);
            if (!(inst.key == c) || mesh_changed || (!on_mesh && inst.mesh)) {
                inst.key = c;
                inst.failed = false;
                inst.layers.clear();
                inst.groom = {};
                inst.mesh.reset();
                inst.stepped = false;
                if (!on_mesh) {
                    inst.groom = groom::build_component_groom(c);
                } else {
                    // Grow on the triangles skinned to bind_joint (ADR-0974). The GPU copy has no
                    // CPU vertices, so the geometry is read once from the asset database.
                    auto fail = [&](std::string_view why) {
                        GAMUT_LOG_WARN("groom", "groom on '{}': {}", id.to_string(), why);
                        inst.failed = true;
                    };
                    inst.tried_model = mr->mesh_asset;
                    inst.tried_index = mr->mesh_index;
                    assets::AssetDatabase* db = assets.database();
                    if (!db) return fail("no asset database to read the mesh from");
                    auto geo = db->load_model_geometry(mr->mesh_asset);
                    if (!geo) return fail(geo.error().message);
                    if (mr->mesh_index >= geo->meshes.size()) return fail("mesh index out of range");
                    const render::MeshData& md = geo->meshes[mr->mesh_index].data;
                    auto ms = std::make_unique<MeshSurface>();
                    ms->model = mr->mesh_asset;
                    ms->mesh_index = mr->mesh_index;
                    std::vector<Vec3> positions(md.vertices.size()), normals(md.vertices.size());
                    for (std::size_t v = 0; v < md.vertices.size(); ++v) {
                        positions[v] = md.vertices[v].position;
                        normals[v] = md.vertices[v].normal;
                    }
                    std::vector<float> weight;
                    const std::int32_t node = find_node(*geo, c.bind_joint);
                    ms->skinned = sk && md.skinned() && sk->skin < geo->skins.size();
                    if (ms->skinned) {
                        if (node < 0) return fail(std::format("no joint named '{}' in the model", c.bind_joint));
                        const assets::ModelSkin& skin = geo->skins[sk->skin];
                        std::vector<char> in_tree(skin.joints.size(), 0);
                        for (std::size_t j = 0; j < skin.joints.size(); ++j) {
                            in_tree[j] = descends_from(*geo, skin.joints[j], node) ? 1 : 0;
                            if (skin.joints[j] == static_cast<std::uint32_t>(node)) ms->head_joint = static_cast<std::int32_t>(j);
                        }
                        weight.assign(md.vertices.size(), 0.0f);
                        for (std::size_t v = 0; v < md.skin.size(); ++v)
                            for (int k = 0; k < 4; ++k) {
                                const std::uint16_t j = md.skin[v].joints[k];
                                if (j < in_tree.size() && in_tree[j]) weight[v] += md.skin[v].weights[k];
                            }
                    }
                    auto sel = groom::select_surface(positions, normals, md.indices, weight, std::clamp(c.bind_weight, 0.0f, 1.0f));
                    if (!sel) return fail(sel.error().message);
                    ms->selection = std::move(*sel);
                    if (ms->skinned) {
                        ms->skin.reserve(ms->selection.source_vertices.size());
                        for (const std::uint32_t v : ms->selection.source_vertices) ms->skin.push_back(md.skin[v]);
                    }
                    inst.groom = groom::build_surface_groom(c, ms->selection.surface, c.face_forward, &ms->rest_head);
                    inst.layers.resize(inst.groom.layers.size());
                    for (std::size_t i = 0; i < inst.groom.layers.size(); ++i) {
                        auto b = groom::bind_layer(inst.groom.layers[i], ms->selection.surface);
                        if (!b) return fail(b.error().message);
                        inst.layers[i].binding = std::move(*b);
                        ms->needed.insert(ms->needed.end(), inst.layers[i].binding.vertices.begin(),
                                          inst.layers[i].binding.vertices.end());
                    }
                    std::sort(ms->needed.begin(), ms->needed.end());
                    ms->needed.erase(std::unique(ms->needed.begin(), ms->needed.end()), ms->needed.end());
                    ms->deformed.assign(ms->selection.surface.positions.size(), Vec3{});
                    GAMUT_LOG_INFO("groom", "groom on '{}': grew {} layers on {} triangles skinned to '{}'", id.to_string(),
                                   inst.groom.layers.size(), ms->selection.surface.indices.size() / 3, c.bind_joint);
                    inst.mesh = std::move(ms);
                }
                inst.layers.resize(inst.groom.layers.size());
                for (std::size_t i = 0; i < inst.groom.layers.size(); ++i)
                    inst.layers[i].settings.kinematic = !c.simulate || kinematic_region(inst.groom.layers[i].region);
            }
            if (inst.failed || inst.groom.layers.empty()) return;
            // Surface Mesh: deform the bound vertices (linear blend skinning on the CPU, only the
            // few hundred the roots read) and derive the head collider from the head joint.
            Vec3 head_centre = pos;
            float head_radius = c.head_radius * s;
            if (MeshSurface* ms = inst.mesh.get()) {
                const bool skinned = ms->skinned && sk && gm &&
                                     groom_skin_matrices(scene, e, mr->mesh_asset, *gm, sk->skin, sk->skeleton, ms->joints);
                const auto& rest = ms->selection.surface.positions;
                for (const std::uint32_t v : ms->needed) {
                    if (!skinned) {
                        ms->deformed[v] = wt.matrix.transform_point(rest[v]);
                        continue;
                    }
                    const render::SkinVertex& sv = ms->skin[v];
                    Vec3 p{};
                    float wsum = 0;
                    for (int k = 0; k < 4; ++k) {
                        if (sv.weights[k] <= 0 || sv.joints[k] >= ms->joints.size()) continue;
                        p = p + ms->joints[sv.joints[k]].transform_point(rest[v]) * sv.weights[k];
                        wsum += sv.weights[k];
                    }
                    ms->deformed[v] = wsum > 0 ? p * (1.0f / wsum) : wt.matrix.transform_point(rest[v]);
                }
                const Mat4& head_m = skinned && ms->head_joint >= 0 && static_cast<std::size_t>(ms->head_joint) < ms->joints.size()
                                         ? ms->joints[static_cast<std::size_t>(ms->head_joint)]
                                         : wt.matrix;
                head_centre = head_m.transform_point(ms->rest_head.centre);
                head_radius = ms->rest_head.radius * s;
                for (LayerState& ls : inst.layers) groom::bound_roots(ls.binding, ms->deformed, s, ls.roots);
                if (!inst.stepped)
                    for (std::size_t i = 0; i < inst.layers.size(); ++i) inst.layers[i].sim.reset(inst.groom.layers[i], inst.layers[i].roots);
            } else if (!inst.stepped) {
                for (std::size_t i = 0; i < inst.layers.size(); ++i) inst.layers[i].sim.reset(inst.groom.layers[i], at);
            }
            ++stats.grooms;
            // Projected head height drives the LOD.
            const float dist = std::max(length(head_centre - camera.position), camera.z_near);
            const float px = 2.0f * head_radius / (dist * pixel);
            float dt = 0.0f;
            if (inst.stepped) dt = std::chrono::duration<float>(now - inst.last_step).count();
            const bool step = !inst.stepped || dt >= 0.001f; // several views in one frame share one step
            if (step) {
                inst.last_step = now;
                inst.stepped = true;
            }
            dt = std::clamp(dt, 0.0f, 1.0f / 20.0f);
            const groom::Sphere head{head_centre, head_radius * 0.97f};
            const float stiff = std::isfinite(c.stiffness) ? std::max(c.stiffness, 0.0f) : 1.0f;
            const float grav = std::isfinite(c.gravity) ? std::max(c.gravity, 0.0f) : 1.0f;
            for (std::size_t li = 0; li < inst.layers.size(); ++li) {
                const groom::Layer& layer = inst.groom.layers[li];
                LayerState& ls = inst.layers[li];
                const std::span<const groom::Attachment> roots =
                    inst.mesh ? std::span<const groom::Attachment>(ls.roots) : std::span<const groom::Attachment>(&at, 1);
                if (step) {
                    groom::SimSettings ss = ls.settings;
                    ss.gravity = {0, -9.81f * grav, 0};
                    ss.wind = c.wind;
                    ss.global_stiffness = std::clamp(ss.global_stiffness * stiff, 0.0f, 1.0f);
                    ss.local_stiffness = std::clamp(ss.local_stiffness * stiff, 0.0f, 1.0f);
                    if (dt <= 0.0f || ss.kinematic)
                        ls.sim.snap(roots);
                    else
                        ls.sim.step(dt, roots, ss, std::span(&head, 1), {}, jobs);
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

} // namespace gamut::runtime
