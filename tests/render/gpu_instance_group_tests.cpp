// SPDX-License-Identifier: Apache-2.0
// Retained instance groups (ADR-0162): copies registered once, culled per cluster, drawn from a
// persistent GPU buffer. The image must match the per-frame submit_instances path, nothing is
// re-uploaded per frame, off-screen clusters are culled and ids are generation-checked.
#include "gpu_fixture.hpp"
#include "victus/render/scene_renderer.hpp"

#include <cstdlib>
#include <limits>
#include <vector>

using namespace victus;
using namespace victus::render;
using victus::math::Mat4;
using victus::math::Vec3;
using victus::test::gpu;

namespace {

struct Shot {
    std::vector<std::uint8_t> px;
    SceneStats stats;
};

template <typename F>
Shot shoot(SceneRenderer& r, const Camera3D& cam, bool occlusion, F&& content, const char* save = nullptr) {
    auto& dev = gpu().ctx->device();
    constexpr std::uint32_t W = 160, H = 96;
    auto target = test::make_target(W, H);
    RenderSettings s = RenderSettings::preset(QualityTier::High);
    s.ssao = true;     // depth pre-pass draws the group batches too
    s.taa = false;     // exact frames
    s.occlusion_culling = occlusion;
    r.set_settings(s);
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

int max_diff(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    REQUIRE(a.size() == b.size());
    int m = 0;
    for (std::size_t i = 0; i < a.size(); ++i) m = std::max(m, std::abs(int(a[i]) - int(b[i])));
    return m;
}

std::vector<Mat4> grid(int side, float spacing) {
    std::vector<Mat4> out;
    for (int z = 0; z < side; ++z)
        for (int x = 0; x < side; ++x)
            out.push_back(Mat4::translation({(static_cast<float>(x) - static_cast<float>(side) * 0.5f) * spacing, 0.5f,
                                             (static_cast<float>(z) - static_cast<float>(side) * 0.5f) * spacing}) *
                          Mat4::scale({0.6f, 0.6f + 0.02f * static_cast<float>((x * 7 + z * 3) % 20), 0.6f}));
    return out;
}

} // namespace

TEST_CASE("gpu instance group: same image as per-frame instances, no per-frame upload") {
    VICTUS_REQUIRE_GPU_OR_SKIP();
    auto& ctx = *gpu().ctx;
    auto sr = SceneRenderer::create(ctx);
    REQUIRE(sr.ok());
    auto& r = *sr.value();
    auto cube = ctx.create_mesh(make_cube(), "group_cube").value();
    auto plane = ctx.create_mesh(make_plane({60, 60}), "group_plane").value();
    Material m;
    m.base_color = {0.8f, 0.5f, 0.3f, 1};
    Material ground;
    const std::vector<Mat4> models = grid(20, 1.5f); // 400 copies
    const Camera3D cam = Camera3D::look_at({0, 12, 18}, {0, 0, 0});

    SceneRenderer::InstanceGroupDesc desc;
    desc.mesh = &cube;
    desc.material = m;
    desc.models = models;
    desc.cluster_size = 64;
    auto id = r.create_instance_group(desc);
    REQUIRE(id.ok());
    CHECK(r.instance_group_clusters(id.value()) == 7); // ceil(400 / 64)

    for (bool occlusion : {false, true}) {
        CAPTURE(occlusion);
        const Shot reference = shoot(r, cam, occlusion, [&](SceneRenderer& s) {
            s.submit(plane, ground, Mat4::identity());
            s.submit_instances(cube, m, models);
        });
        const Shot grouped = shoot(r, cam, occlusion, [&](SceneRenderer& s) {
            s.submit(plane, ground, Mat4::identity());
            s.submit_instance_group(id.value());
        }, occlusion ? "instance_group_occlusion" : "instance_group");
        // Second frame: the group buffer was written by the first; nothing new is uploaded.
        const Shot again = shoot(r, cam, occlusion, [&](SceneRenderer& s) {
            s.submit(plane, ground, Mat4::identity());
            s.submit_instance_group(id.value());
        });
        CHECK(max_diff(reference.px, grouped.px) <= 2);
        CHECK(max_diff(grouped.px, again.px) == 0);
        CHECK(reference.stats.submitted == grouped.stats.submitted);
        CHECK(grouped.stats.group_clusters == 7);
        CHECK(grouped.stats.group_clusters_visible > 0);
        CHECK(grouped.stats.group_instances_drawn <= 400);
        // Only the plane goes through the per-frame instance buffer (main + shadow passes).
        CHECK(grouped.stats.instances_uploaded < 8);
        CHECK(reference.stats.instances_uploaded > 400);
        CHECK(grouped.stats.main_batches <= 1 + 7);
        // GPU occlusion needs compute shaders (some CI devices have none; ADR-0162).
        if (occlusion) CHECK(grouped.stats.occlusion == ctx.device().capabilities().compute);
    }
    r.destroy_instance_group(id.value());
    ctx.destroy(cube);
    ctx.destroy(plane);
}

TEST_CASE("gpu instance group: clusters outside the view are culled") {
    VICTUS_REQUIRE_GPU_OR_SKIP();
    auto& ctx = *gpu().ctx;
    auto sr = SceneRenderer::create(ctx);
    REQUIRE(sr.ok());
    auto& r = *sr.value();
    auto cube = ctx.create_mesh(make_cube(), "group_cull_cube").value();
    const std::vector<Mat4> models = grid(64, 3.0f); // 4096 copies over ~190 m
    SceneRenderer::InstanceGroupDesc desc;
    desc.mesh = &cube;
    desc.models = models;
    auto id = r.create_instance_group(desc);
    REQUIRE(id.ok());
    const std::uint32_t clusters = r.instance_group_clusters(id.value());
    CHECK(clusters == 64);
    // A narrow view near one corner sees a few clusters only.
    Camera3D cam = Camera3D::look_at({-90, 3, -90}, {-80, 0, -80});
    cam.z_far = 40;
    const Shot near = shoot(r, cam, false, [&](SceneRenderer& s) { s.submit_instance_group(id.value()); });
    CHECK(near.stats.group_clusters == clusters);
    CHECK(near.stats.group_clusters_visible > 0);
    CHECK(near.stats.group_clusters_visible < clusters / 4);
    CHECK(near.stats.group_instances_drawn < 4096 / 4);
    CHECK(near.stats.instances_uploaded == 0);
    r.destroy_instance_group(id.value());
    ctx.destroy(cube);
}

TEST_CASE("gpu instance group: ids, validation and destruction") {
    VICTUS_REQUIRE_GPU_OR_SKIP();
    auto& ctx = *gpu().ctx;
    auto sr = SceneRenderer::create(ctx);
    REQUIRE(sr.ok());
    auto& r = *sr.value();
    auto cube = ctx.create_mesh(make_cube(), "group_id_cube").value();
    const std::vector<Mat4> models = grid(4, 2.0f);

    SceneRenderer::InstanceGroupDesc bad;
    CHECK(!r.create_instance_group(bad).ok()); // no mesh
    bad.mesh = &cube;
    CHECK(!r.create_instance_group(bad).ok()); // no instances
    bad.models = models;
    const std::vector<math::Vec2> offsets(3);
    bad.lightmap_offsets = offsets;
    CHECK(!r.create_instance_group(bad).ok()); // offsets count mismatch
    std::vector<Mat4> nan_models = models;
    nan_models[2].c[3][0] = std::numeric_limits<float>::quiet_NaN();
    SceneRenderer::InstanceGroupDesc nan_desc;
    nan_desc.mesh = &cube;
    nan_desc.models = nan_models;
    CHECK(!r.create_instance_group(nan_desc).ok());

    SceneRenderer::InstanceGroupDesc desc;
    desc.mesh = &cube;
    desc.models = models;
    desc.cluster_size = 5;
    const std::uint32_t a = r.create_instance_group(desc).value();
    CHECK(r.instance_group_clusters(a) == 4); // ceil(16 / 5)
    r.destroy_instance_group(a);
    CHECK(r.instance_group_clusters(a) == 0);
    const std::uint32_t b = r.create_instance_group(desc).value();
    CHECK(b != a); // same slot, new generation: the stale id stays dead
    CHECK(r.instance_group_clusters(a) == 0);
    CHECK(r.instance_group_clusters(b) == 4);
    const Camera3D cam = Camera3D::look_at({0, 6, 8}, {0, 0, 0});
    const Shot stale = shoot(r, cam, false, [&](SceneRenderer& s) {
        s.submit_instance_group(a); // ignored
        s.submit_instance_group(0); // ignored
        s.submit_instance_group(0xFFFFFFFFu); // ignored
    });
    CHECK(stale.stats.group_clusters == 0);
    CHECK(stale.stats.submitted == 0);
    r.destroy_instance_group(b);
    r.destroy_instance_group(b); // twice: no effect
    ctx.destroy(cube);
}

TEST_CASE("gpu instance groups: retained static draws promote, leave on change and match per-frame submits") {
    // ADR-0230: an opaque keyed submit_static unchanged for static_promote_frames joins a
    // retained group of its mesh, material and cell; a changed or missing object leaves it.
    VICTUS_REQUIRE_GPU_OR_SKIP();
    auto& ctx = *gpu().ctx;
    auto& dev = ctx.device();
    auto cube = ctx.create_mesh(make_cube({0.4f, 0.4f, 0.4f}), "retained_static_cube").value();
    Material red, blue, glass;
    red.base_color = {0.8f, 0.2f, 0.2f, 1};
    blue.base_color = {0.2f, 0.3f, 0.8f, 1};
    glass.base_color = {0.5f, 0.8f, 0.5f, 0.5f};
    glass.blend = MaterialBlend::Alpha;
    constexpr int kSide = 12;
    constexpr std::uint32_t W = 160, H = 96;
    const Camera3D cam = Camera3D::look_at({9, 14, 31}, {9, 0, 9});
    const auto model = [](int i, float lift) {
        return Mat4::translation({static_cast<float>(i % kSide) * 1.5f + 1.0f, 0.4f + lift, static_cast<float>(i / kSide) * 1.5f + 1.0f});
    };
    // `moved` lifts one object, `skip` leaves one out; frame-exact settings (no TAA).
    const auto frame = [&](SceneRenderer& r, bool retain, int moved, int skip) {
        RenderSettings s = RenderSettings::preset(QualityTier::High);
        s.taa = false;
        s.retain_static_draws = retain;
        s.static_promote_frames = 3;
        r.set_settings(s);
        DirectionalLight sun;
        sun.shadow_distance = 40;
        r.begin(cam, sun, {});
        for (int i = 0; i < kSide * kSide; ++i) {
            if (i == skip) continue;
            const Material& m = i % 13 == 0 ? glass : i % 2 ? red : blue;
            r.submit_static(static_cast<std::uint64_t>(i + 1), cube, m, model(i, i == moved ? 1.0f : 0.0f));
        }
        auto target = test::make_target(W, H);
        auto cmd = dev.begin_commands();
        REQUIRE(r.render(cmd, target, W, H, rhi::Format::RGBA8_UNORM).ok());
        cmd.submit_and_wait();
        Shot shot{dev.read_texture(target).value(), r.stats()};
        dev.destroy(target);
        return shot;
    };
    auto plain_r = SceneRenderer::create(ctx);
    auto kept_r = SceneRenderer::create(ctx);
    REQUIRE(plain_r.ok());
    REQUIRE(kept_r.ok());
    SceneRenderer& plain = *plain_r.value();
    SceneRenderer& kept = *kept_r.value();
    const int opaque = kSide * kSide - (kSide * kSide + 12) / 13; // i % 13 == 0 are blended
    // First seen, then unchanged for fewer than static_promote_frames frames: nothing retained.
    for (int f = 0; f < 3; ++f) {
        const Shot k = frame(kept, true, -1, -1);
        CHECK(k.stats.static_retained == 0);
    }
    Shot k = frame(kept, true, -1, -1);
    Shot p = frame(plain, false, -1, -1);
    CHECK(k.stats.static_retained == static_cast<std::uint32_t>(opaque));
    CHECK(k.stats.static_groups == 2); // two opaque materials, one 256 m cell
    CHECK(k.stats.static_rebuilds == 2);
    CHECK(p.stats.static_retained == 0);
    CHECK(k.stats.submitted == p.stats.submitted);
    CHECK(max_diff(p.px, k.px) <= 2);
    // Steady: nothing rebuilt.
    k = frame(kept, true, -1, -1);
    CHECK(k.stats.static_rebuilds == 0);
    CHECK(k.stats.static_retained == static_cast<std::uint32_t>(opaque));
    // A moved object leaves its group (one rebuild) and draws individually where it now is.
    k = frame(kept, true, 1, -1);
    p = frame(plain, false, 1, -1);
    CHECK(k.stats.static_rebuilds == 1);
    CHECK(k.stats.static_retained == static_cast<std::uint32_t>(opaque - 1));
    CHECK(max_diff(p.px, k.px) <= 2);
    // An object no longer submitted leaves too: it must not be drawn from the retained buffer.
    k = frame(kept, true, 1, 2);
    p = frame(plain, false, 1, 2);
    CHECK(k.stats.static_rebuilds == 1);
    CHECK(k.stats.static_retained == static_cast<std::uint32_t>(opaque - 2));
    CHECK(max_diff(p.px, k.px) <= 2);
    ctx.destroy(cube);
}

TEST_CASE("gpu instance groups: retained static keys sharing low bits stay distinct objects") {
    // The record lookup has a direct-mapped hint indexed by the key's low bits; keys that share
    // them (here: differing only above bit 40) must still resolve to their own records.
    VICTUS_REQUIRE_GPU_OR_SKIP();
    auto& ctx = *gpu().ctx;
    auto& dev = ctx.device();
    auto cube = ctx.create_mesh(make_cube({0.4f, 0.4f, 0.4f}), "retained_hint_cube").value();
    Material red;
    red.base_color = {0.8f, 0.2f, 0.2f, 1};
    auto made = SceneRenderer::create(ctx);
    REQUIRE(made.ok());
    SceneRenderer& r = *made.value();
    constexpr int kCount = 64;
    const auto frame = [&](float lift_high) {
        RenderSettings s = RenderSettings::preset(QualityTier::Low);
        s.retain_static_draws = true;
        s.static_promote_frames = 2;
        r.set_settings(s);
        r.begin(Camera3D::look_at({0, 12, 30}, {0, 0, 0}), DirectionalLight{}, {});
        for (int i = 0; i < kCount; ++i) {
            const auto low = static_cast<std::uint64_t>(i + 1);
            const Mat4 a = Mat4::translation({static_cast<float>(i % 8) * 1.5f - 6.0f, 0.0f, static_cast<float>(i / 8) * 1.5f - 6.0f});
            const Mat4 b = Mat4::translation({static_cast<float>(i % 8) * 1.5f - 6.0f, 3.0f + lift_high, static_cast<float>(i / 8) * 1.5f - 6.0f});
            r.submit_static(low, cube, red, a);
            r.submit_static(low | (1ull << 40), cube, red, b);
        }
        auto target = test::make_target(64, 64);
        auto cmd = dev.begin_commands();
        REQUIRE(r.render(cmd, target, 64, 64, rhi::Format::RGBA8_UNORM).ok());
        cmd.submit_and_wait();
        dev.destroy(target);
        return r.stats();
    };
    for (int f = 0; f < 3; ++f) (void)frame(0.0f);
    SceneStats st = frame(0.0f);
    CHECK(st.static_retained == 2 * kCount);
    CHECK(st.submitted == 2 * kCount);
    st = frame(0.0f);
    CHECK(st.static_rebuilds == 0); // neither key's record was confused with the other
    CHECK(st.static_retained == 2 * kCount);
    // Moving only the high-bit set leaves exactly those records.
    st = frame(1.0f);
    CHECK(st.static_retained == kCount);
    ctx.destroy(cube);
}

TEST_CASE("gpu instance group: clusters dissolve over the fade distance instead of popping (ADR-0407)") {
    VICTUS_REQUIRE_GPU_OR_SKIP();
    auto& ctx = *gpu().ctx;
    auto sr = SceneRenderer::create(ctx);
    REQUIRE(sr.ok());
    auto& r = *sr.value();
    auto cube = ctx.create_mesh(make_cube(), "group_fade_cube").value();
    Material m;
    m.base_color = {0.9f, 0.9f, 0.9f, 1};
    m.unlit = true;
    const std::vector<Mat4> models = grid(32, 2.0f); // 1024 copies over 64 m
    SceneRenderer::InstanceGroupDesc desc;
    desc.mesh = &cube;
    desc.material = m;
    desc.models = models;
    desc.cluster_size = 16;
    auto id = r.create_instance_group(desc);
    REQUIRE(id.ok());
    const Camera3D cam = Camera3D::look_at({0, 30, 40}, {0, 0, 0});
    // Covered pixels: those that differ from the empty frame (the sky is bright too).
    const Shot empty = shoot(r, cam, false, [](SceneRenderer&) {});
    const auto lit = [&](const Shot& s) {
        std::size_t n = 0;
        for (std::size_t i = 0; i + 3 < s.px.size(); i += 4) {
            int d = 0;
            for (std::size_t k = 0; k < 3; ++k) d = std::max(d, std::abs(int(s.px[i + k]) - int(empty.px[i + k])));
            if (d > 24) ++n;
        }
        return n;
    };
    SceneRenderer::InstanceGroupDraw hard;
    hard.max_distance = 55;
    const Shot cut = shoot(r, cam, false, [&](SceneRenderer& s) { s.submit_instance_group(id.value(), hard); });
    SceneRenderer::InstanceGroupDraw soft = hard;
    soft.fade_distance = 20;
    const Shot faded = shoot(r, cam, false, [&](SceneRenderer& s) { s.submit_instance_group(id.value(), soft); },
                             "instance_group_distance_fade");
    SceneRenderer::InstanceGroupDraw none = hard;
    none.fade_distance = 0;
    const Shot zero = shoot(r, cam, false, [&](SceneRenderer& s) { s.submit_instance_group(id.value(), none); });
    MESSAGE("lit pixels: hard " << lit(cut) << ", faded " << lit(faded) << "; faded clusters " << faded.stats.distance_faded);
    // A zero band is the old hard cut, pixel for pixel.
    CHECK(max_diff(cut.px, zero.px) == 0);
    CHECK(cut.stats.distance_faded == 0);
    // The band dithers some clusters out partly: fewer covered pixels, but the near ones stay solid.
    CHECK(faded.stats.distance_faded > 0);
    CHECK(lit(faded) < lit(cut));
    CHECK(lit(faded) > lit(cut) / 3);
    // Same clusters are submitted (none dropped before the far edge).
    CHECK(faded.stats.group_clusters <= cut.stats.group_clusters);
    r.destroy_instance_group(id.value());
    ctx.destroy(cube);
}
