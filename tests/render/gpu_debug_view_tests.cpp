// SPDX-License-Identifier: Apache-2.0
// Viewport debug views (ADR-0567): a cube with known material values shows exactly those values
// in the base colour, normals, roughness and metallic views (exposure, tone mapping and bloom are
// bypassed), and lighting only lights a red surface as grey.
#include "gpu_fixture.hpp"
#include "victus/render/scene_renderer.hpp"

#include <cmath>
#include <string>

using namespace victus;
using namespace victus::render;
using victus::test::channel;
using victus::test::gpu;

namespace {
constexpr std::uint32_t W = 96, H = 64;

int srgb8(float linear) {
    const float c = linear <= 0.0031308f ? linear * 12.92f : 1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f;
    return static_cast<int>(std::lround(c * 255.0f));
}
} // namespace

TEST_CASE("gpu debug views: base colour, normals, roughness, metallic and lighting only (ADR-0567)") {
    VICTUS_REQUIRE_GPU_OR_SKIP();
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
