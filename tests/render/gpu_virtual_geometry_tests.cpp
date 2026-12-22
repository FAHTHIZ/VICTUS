// SPDX-License-Identifier: Apache-2.0
// Virtual geometry in the scene renderer (ADR-0701): a mesh carrying a cluster hierarchy draws a
// per-frame cluster cut in every pass, matching the full mesh's image within the pixel budget.
#include "gpu_fixture.hpp"
#include "gamut/render/scene_renderer.hpp"
#include "gamut/render/virtual_geometry.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>

using namespace gamut;
using namespace gamut::render;
using gamut::test::gpu;

namespace {

struct Shot {
    std::vector<std::uint8_t> px;
    SceneStats stats;
};

template <typename F>
Shot shoot(SceneRenderer& r, RenderSettings s, math::Vec3 eye, F&& content, const char* save = nullptr) {
    auto& dev = gpu().ctx->device();
    constexpr std::uint32_t W = 160, H = 96;
    auto target = test::make_target(W, H);
    s.taa = false;
    r.set_settings(s);
    Camera3D cam = Camera3D::look_at(eye, {0, 0, 0});
    DirectionalLight sun;
    sun.shadow_distance = 40;
    r.begin(cam, sun, {});
    content(r);
    auto cmd = dev.begin_commands();
    REQUIRE(r.render(cmd, target, W, H, rhi::Format::RGBA8_UNORM).ok());
    cmd.submit_and_wait();
    Shot out{dev.read_texture(target).value(), r.stats()};
    if (save) test::save_output(save, W, H, out.px);
    dev.destroy(target);
    return out;
}

double mean_diff(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    REQUIRE(a.size() == b.size());
    double sum = 0;
    for (std::size_t i = 0; i < a.size(); ++i) sum += std::abs(int(a[i]) - int(b[i]));
    return sum / static_cast<double>(a.size());
}

} // namespace

TEST_CASE("gpu virtual geometry: cluster cut per view, full-mesh image, every pass") {
    GAMUT_REQUIRE_GPU_OR_SKIP();
    auto& ctx = *gpu().ctx;
    auto sr = SceneRenderer::create(ctx);
    REQUIRE(sr.ok());
    MeshData plain = make_uv_sphere(0.5f, 128, 64);
    const std::size_t full = plain.triangle_count();
    MeshData data = plain;
    auto built = build_virtual_geometry(data);
    REQUIRE(built.ok());
    const auto vg = std::make_shared<const VirtualGeometry>(std::move(built).value());
    data.virtual_geometry = vg;
    auto mesh = ctx.create_mesh(data, "vg_sphere").value();
    auto reference = ctx.create_mesh(plain, "vg_reference").value();
    REQUIRE(mesh.virtual_geometry == vg);
    CHECK(mesh.cluster_index_base == full * 3);
    CHECK(mesh.lod_count == 1);
    CHECK(mesh.index_capacity == full * 3 + vg->indices.size());
    CHECK(reference.virtual_geometry == nullptr);

    Material mat;
    mat.base_color = {0.2f, 0.6f, 0.9f, 1};
    auto one = [&](const GpuMesh& m) { return [&](SceneRenderer& r) { r.submit(m, mat, math::Mat4::identity()); }; };
    const RenderSettings high = RenderSettings::preset(QualityTier::High);
    RenderSettings off = high;
    off.lods = false;

    // LODs off (or a zero budget) draws the original triangles: the same image as the plain mesh.
    const math::Vec3 near_eye{0, 0.3f, 1.2f};
    const Shot near_off = shoot(*sr.value(), off, near_eye, one(mesh), "vg_near_full");
    CHECK(near_off.stats.virtual_geometry_draws == 1);
    CHECK(near_off.stats.triangles == full);
    const Shot near_ref = shoot(*sr.value(), off, near_eye, one(reference));
    CHECK(near_ref.stats.virtual_geometry_draws == 0);
    CHECK(near_ref.stats.triangles == full);
    CHECK(mean_diff(near_off.px, near_ref.px) < 0.05);

    // Within the default budget up close: fewer triangles, visually the same.
    const Shot near_cut = shoot(*sr.value(), high, near_eye, one(mesh), "vg_near_cut");
    CHECK(near_cut.stats.triangles < full);
    CHECK(near_cut.stats.virtual_geometry_runs >= 1);
    CHECK(mean_diff(near_cut.px, near_ref.px) < 0.5);

    // Far away: a tiny cut, the image still matches, and the shadow passes draw the same cut.
    const math::Vec3 far_eye{0, 4, 40};
    const Shot far_cut = shoot(*sr.value(), high, far_eye, one(mesh), "vg_far_cut");
    const Shot far_ref = shoot(*sr.value(), off, far_eye, one(reference));
    CHECK(far_cut.stats.triangles * 20 < full);
    CHECK(mean_diff(far_cut.px, far_ref.px) < 0.5);
    CHECK(far_cut.stats.shadow_triangles > 0);
    CHECK(far_cut.stats.shadow_triangles < far_ref.stats.shadow_triangles);
    CHECK(far_cut.stats.shadow_triangles % far_cut.stats.triangles == 0);
    std::printf("gpu virtual geometry: %zu triangles full, %llu near (%u ranges), %llu far (%u ranges)\n", full,
                static_cast<unsigned long long>(near_cut.stats.triangles), near_cut.stats.virtual_geometry_runs, static_cast<unsigned long long>(far_cut.stats.triangles),
                far_cut.stats.virtual_geometry_runs);

    // force_lod: 0 the original triangles, > 0 the roots.
    RenderSettings forced = high;
    forced.force_lod = 0;
    CHECK(shoot(*sr.value(), forced, near_eye, one(mesh)).stats.triangles == full);
    forced.force_lod = 3;
    CHECK(shoot(*sr.value(), forced, near_eye, one(mesh)).stats.triangles == vg->root_triangle_count());

    // Two copies never instance together (each has its own cut), even with instancing on, and
    // the GPU occlusion path draws them directly.
    RenderSettings inst = high;
    inst.instancing = true;
    inst.occlusion_culling = true;
    inst.depth_prepass = true;
    const Shot pair = shoot(*sr.value(), inst, {0, 0.3f, 3}, [&](SceneRenderer& r) {
        r.submit(mesh, mat, math::Mat4::translation({-0.6f, 0, 0}));
        r.submit(mesh, mat, math::Mat4::translation({0.6f, 0, -6}));
    }, "vg_pair");
    CHECK(pair.stats.visible == 2);
    CHECK(pair.stats.virtual_geometry_draws == 2);
    const Shot pair_ref = shoot(*sr.value(), [&] {
        RenderSettings s = inst;
        s.lods = false;
        return s;
    }(), {0, 0.3f, 3}, [&](SceneRenderer& r) {
        r.submit(reference, mat, math::Mat4::translation({-0.6f, 0, 0}));
        r.submit(reference, mat, math::Mat4::translation({0.6f, 0, -6}));
    });
    CHECK(pair.stats.triangles < pair_ref.stats.triangles);
    CHECK(mean_diff(pair.px, pair_ref.px) < 0.5);

    // Rewriting the geometry drops the hierarchy (it no longer describes the mesh).
    REQUIRE(ctx.update_mesh(mesh, plain, "vg_sphere").ok());
    CHECK(mesh.virtual_geometry == nullptr);
    CHECK(shoot(*sr.value(), high, far_eye, one(mesh)).stats.virtual_geometry_draws == 0);

    ctx.destroy(mesh);
    ctx.destroy(reference);
}
