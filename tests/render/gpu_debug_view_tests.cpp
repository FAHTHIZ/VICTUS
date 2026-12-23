// SPDX-License-Identifier: Apache-2.0
// Viewport debug views (ADR-0567): a cube with known material values shows exactly those values
// in the base colour, normals, roughness and metallic views (exposure, tone mapping and bloom are
// bypassed), and lighting only lights a red surface as grey.
#include "gpu_fixture.hpp"
#include "gamut/render/scene_renderer.hpp"

#include <cmath>
#include <string>

using namespace gamut;
using namespace gamut::render;
using gamut::test::channel;
using gamut::test::gpu;

namespace {
constexpr std::uint32_t W = 96, H = 64;

int srgb8(float linear) {
    const float c = linear <= 0.0031308f ? linear * 12.92f : 1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f;
    return static_cast<int>(std::lround(c * 255.0f));
}
} // namespace

TEST_CASE("gpu debug views: base colour, normals, roughness, metallic and lighting only (ADR-0567)") {
    GAMUT_REQUIRE_GPU_OR_SKIP();
    auto& ctx = *gpu().ctx;
    auto& dev = ctx.device();
    auto sr = SceneRenderer::create(ctx);
    REQUIRE(sr.ok());
    SceneRenderer& r = *sr.value();
    auto cube = ctx.create_mesh(make_cube(), "debug_view_cube").value();
    Material m;
    m.base_color = {0.5f, 0.25f, 0.75f, 1};
    m.roughness = 0.6f;
    m.metallic = 0.3f;
    m.emissive = {0.2f, 0.0f, 0.0f, 1};
    m.emissive_strength = 1.0f;
    const Camera3D cam = Camera3D::look_at({0, 0, 3}, {0, 0, 0});
    Environment env;
    env.exposure = 3.0f; // must not reach the data views
    env.bloom_intensity = 1.0f;
    env.saturation = 0.5f;

    const auto centre = [&](DebugView v) {
        RenderSettings s = RenderSettings::preset(QualityTier::High);
        s.debug_view = v;
        r.set_settings(s);
        r.reset_history();
        auto target = test::make_target(W, H);
        for (int i = 0; i < 4; ++i) {
            DirectionalLight sun;
            sun.direction = {0.0f, -0.3f, -1.0f};
            sun.intensity = 2.0f;
            r.begin(cam, sun, env);
            r.submit(cube, m, math::Mat4::trs({0, 0, 0}, {}, {2, 2, 2}));
            auto cmd = dev.begin_commands();
            REQUIRE(r.render(cmd, target, W, H, rhi::Format::RGBA8_UNORM).ok());
            cmd.submit_and_wait();
        }
        const std::vector<std::uint8_t> px = dev.read_texture(target).value();
        const std::string name = std::string("debug_view_") + std::string(debug_view_name(v));
        test::save_output(name.c_str(), W, H, px);
        dev.destroy(target);
        return test::pixel(px, W, W / 2, H / 2);
    };
    const auto near = [](int a, int b) { return std::abs(a - b) <= 3; };

    const std::uint32_t base = centre(DebugView::BaseColor);
    CHECK(near(channel(base, 0), srgb8(0.5f)));
    CHECK(near(channel(base, 1), srgb8(0.25f)));
    CHECK(near(channel(base, 2), srgb8(0.75f)));
    const std::uint32_t n = centre(DebugView::Normals); // the face towards the camera is +Z
    CHECK(near(channel(n, 0), 128));
    CHECK(near(channel(n, 1), 128));
    CHECK(near(channel(n, 2), 255));
    const std::uint32_t rough = centre(DebugView::Roughness);
    CHECK(near(channel(rough, 0), 153));
    CHECK(channel(rough, 0) == channel(rough, 2));
    const std::uint32_t metal = centre(DebugView::Metallic);
    CHECK(near(channel(metal, 1), 77));
    const std::uint32_t lit_grey = centre(DebugView::LightingOnly);
    CHECK(channel(lit_grey, 0) > 20);
    CHECK(std::abs(channel(lit_grey, 0) - channel(lit_grey, 1)) <= 4); // no albedo tint, no emissive
    CHECK(std::abs(channel(lit_grey, 1) - channel(lit_grey, 2)) <= 4);
    const std::uint32_t lit = centre(DebugView::None);
    CHECK(channel(lit, 1) > channel(base, 1) + 40); // exposure 3 brightens Lit, not the data views
    CHECK(debug_view_name(DebugView::Normals) == "normals");
    CHECK(is_material_debug_view(DebugView::Metallic));
    CHECK_FALSE(is_material_debug_view(DebugView::LightingOnly));
    ctx.destroy(cube);
}

TEST_CASE("gpu debug views: wireframe draws only edges, LOD colouring fills by level (ADR-0806)") {
    GAMUT_REQUIRE_GPU_OR_SKIP();
    auto& ctx = *gpu().ctx;
    auto& dev = ctx.device();
    auto sr = SceneRenderer::create(ctx);
    REQUIRE(sr.ok());
    SceneRenderer& r = *sr.value();
    auto cube = ctx.create_mesh(make_cube(), "wire_cube").value();
    Material m;
    m.base_color = {0.9f, 0.1f, 0.1f, 1};
    // Seen from a corner, so three faces show and each is faceted differently.
    const Camera3D cam = Camera3D::look_at({2.2f, 1.8f, 2.6f}, {0, 0, 0});
    const auto frame = [&](DebugView v) {
        RenderSettings s = RenderSettings::preset(QualityTier::High);
        s.debug_view = v;
        r.set_settings(s);
        auto target = test::make_target(W, H);
        for (int i = 0; i < 2; ++i) {
            r.begin(cam, DirectionalLight{}, Environment{});
            r.submit(cube, m, math::Mat4::trs({0, 0, 0}, {}, {1.5f, 1.5f, 1.5f}));
            auto cmd = dev.begin_commands();
            REQUIRE(r.render(cmd, target, W, H, rhi::Format::RGBA8_UNORM).ok());
            cmd.submit_and_wait();
        }
        std::vector<std::uint8_t> px = dev.read_texture(target).value();
        test::save_output((std::string("debug_view_") + std::string(debug_view_name(v))).c_str(), W, H, px);
        dev.destroy(target);
        return px;
    };

    const std::vector<std::uint8_t> wire = frame(DebugView::Wireframe);
    // The corner is background; some pixels are bright blue edges; most of the cube's area is not
    // filled (only lines are drawn), and no material colour shows.
    const std::uint32_t bg = test::pixel(wire, W, 1, 1);
    CHECK(channel(bg, 2) < 30);
    int edge = 0, red = 0;
    for (std::uint32_t y = 0; y < H; ++y)
        for (std::uint32_t x = 0; x < W; ++x) {
            const std::uint32_t p = test::pixel(wire, W, x, y);
            if (channel(p, 2) > 90 && channel(p, 2) > channel(p, 0)) ++edge;
            if (channel(p, 0) > 150 && channel(p, 1) < 60) ++red;
        }
    CHECK(edge > 60);
    CHECK(edge < static_cast<int>(W * H) / 4);
    CHECK(red == 0);

    const std::vector<std::uint8_t> lod = frame(DebugView::Lod);
    // A one-level mesh draws LOD 0: grey-white fill (no red albedo), faces shaded differently.
    std::uint32_t lo = 255, hi = 0;
    for (const auto& [x, y] : {std::pair{38u, 34u}, std::pair{58u, 36u}, std::pair{48u, 21u}}) {
        const std::uint32_t p = test::pixel(lod, W, x, y);
        CHECK(std::abs(channel(p, 0) - channel(p, 1)) <= 6);
        CHECK(std::abs(channel(p, 1) - channel(p, 2)) <= 6);
        lo = std::min<std::uint32_t>(lo, channel(p, 1));
        hi = std::max<std::uint32_t>(hi, channel(p, 1));
    }
    CHECK(hi > 60);
    CHECK(hi > lo + 8); // faceting tells the faces apart
    const std::uint32_t lod_bg = test::pixel(lod, W, 1, 1);
    CHECK(channel(lod_bg, 1) > 40); // mid-grey backdrop, not black
    CHECK(debug_view_name(DebugView::Wireframe) == "wireframe");
    CHECK(lod_view_color(1).x > lod_view_color(1).y); // level 1 is red
    CHECK(lod_view_color(99).y == lod_view_color(6).y);
    ctx.destroy(cube);
}
