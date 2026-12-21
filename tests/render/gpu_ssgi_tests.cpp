// SPDX-License-Identifier: Apache-2.0
// Screen-space diffuse global illumination (ADR-0564): unlightmapped surfaces gather last frame's
// TAA-resolved colour along cosine-weighted rays, so a white floor beside a glowing red wall turns
// red near it, which probe and sky ambient alone cannot do.
#include "gpu_fixture.hpp"
#include "victus/render/scene_renderer.hpp"

#include <optional>

using namespace victus;
using namespace victus::render;
using victus::test::channel;
using victus::test::gpu;

namespace {

constexpr std::uint32_t W = 160, H = 96;

Environment grey_env() {
    Environment env;
    env.sky_zenith = env.sky_horizon = env.ground = {0.08f, 0.08f, 0.08f, 1};
    env.ambient_intensity = 1.0f;
    env.vignette = 0;
    env.tonemap = false;
    env.draw_sky = false;
    env.clear_color = {0, 0, 0, 1};
    return env;
}

std::optional<PathState> feature_state(const SceneRenderer& r, std::string_view name) {
    for (const auto& f : r.path_report().features)
        if (f.name == name) return f.state;
    return std::nullopt;
}

} // namespace

TEST_CASE("gpu ssgi: a glowing red wall bleeds onto a white floor only with screen-space GI (ADR-0564)") {
    VICTUS_REQUIRE_GPU_OR_SKIP();
    auto& ctx = *gpu().ctx;
    auto& dev = ctx.device();
    auto sr = SceneRenderer::create(ctx);
    REQUIRE(sr.ok());
    SceneRenderer& r = *sr.value();
    auto cube = ctx.create_mesh(make_cube(), "ssgi_cube").value();
    Material floor;
    floor.base_color = {0.9f, 0.9f, 0.9f, 1};
    floor.roughness = 1.0f;
    floor.metallic = 0.0f;
    Material red;
    red.base_color = {0, 0, 0, 1};
    red.emissive = {1.0f, 0.05f, 0.05f, 1};
    red.emissive_strength = 4.0f;
    red.roughness = 1.0f;
    const math::Mat4 floor_m = math::Mat4::trs({0, -0.5f, -3}, {}, {12, 1, 12});
    // A wall on the right, running away from the camera, seen at an angle so the floor beside it
    // and its own glowing face are both on screen.
    const math::Mat4 wall = math::Mat4::trs({1.2f, 0.8f, -4}, {}, {0.3f, 2.6f, 6});
    const Camera3D cam = Camera3D::look_at({-1.5f, 1.6f, 2.5f}, {0.6f, 0.0f, -3.0f});

    const auto render = [&](RenderSettings s, int frames, const char* save) {
        r.set_settings(s);
        r.reset_history();
        auto target = test::make_target(W, H);
        for (int i = 0; i < frames; ++i) {
            DirectionalLight sun;
            sun.direction = {0.2f, -1, -0.3f};
            sun.intensity = 0.15f;
            sun.shadows = false;
            r.begin(cam, sun, grey_env());
            r.submit(cube, floor, floor_m);
            r.submit(cube, red, wall);
            auto cmd = dev.begin_commands();
            REQUIRE(r.render(cmd, target, W, H, rhi::Format::RGBA8_UNORM).ok());
            cmd.submit_and_wait();
        }
        std::vector<std::uint8_t> px = dev.read_texture(target).value();
        test::save_output(save, W, H, px);
        dev.destroy(target);
        return px;
    };
    RenderSettings on = RenderSettings::preset(QualityTier::High);
    on.bloom = false;
    on.ssao = false;
    on.taa = true;
    on.screen_space_reflections = false; // isolate the diffuse bounce
    on.ssr_max_roughness = 0.0f;
    REQUIRE(on.screen_space_gi);
    RenderSettings off = on;
    off.screen_space_gi = false;

    if (dev.capabilities().backend == rhi::Backend::GLES) {
        (void)render(on, 3, "ssgi_gles");
        CHECK_FALSE(r.stats().ssgi);
        CHECK(feature_state(r, "ssgi") == PathState::Off);
        ctx.destroy(cube);
        return;
    }
    (void)render(on, 1, "ssgi_first");
    CHECK_FALSE(r.stats().ssgi); // no history on the first frame
    const auto with = render(on, 16, "ssgi_on");
    CHECK(r.stats().ssgi);
    CHECK(feature_state(r, "ssgi") == PathState::Reduced); // High: 2 rays, Ultra has 4
    const auto without = render(off, 16, "ssgi_off");
    CHECK_FALSE(r.stats().ssgi);
    CHECK(feature_state(r, "ssgi") == PathState::Off);

    // Floor pixels: greyish without GI (red minus green small). Count pixels that are clearly
    // floor in the off image and measure how much redder they are with GI.
    int floor_px = 0, redder = 0;
    double red_shift = 0.0;
    for (std::uint32_t y = H / 2; y < H; ++y)
        for (std::uint32_t x = 0; x < W; ++x) {
            const std::uint32_t a = test::pixel(without, W, x, y), b = test::pixel(with, W, x, y);
            const int ra = channel(a, 0), ga = channel(a, 1), rb = channel(b, 0), gb = channel(b, 1);
            if (ga < 8 || ra - ga > 12) continue; // not floor (the wall or empty background)
            ++floor_px;
            const int shift = (rb - gb) - (ra - ga);
            red_shift += shift;
            if (shift > 6) ++redder;
        }
    REQUIRE(floor_px > 400);
    MESSAGE("floor pixels " << floor_px << ", redder with SSGI " << redder << ", mean red-green shift " << red_shift / floor_px);
    CHECK(redder > floor_px / 8);
    CHECK(red_shift / floor_px > 2.0);

    // Intensity 0 is the probe ambient: the same as off, within TAA noise.
    RenderSettings zero = on;
    zero.ssgi_intensity = 0.0f;
    const auto flat = render(zero, 16, "ssgi_zero");
    CHECK_FALSE(r.stats().ssgi);
    int differ = 0;
    for (std::size_t i = 0; i < flat.size(); i += 4)
        if (std::abs(int(flat[i]) - int(without[i])) > 6) ++differ;
    CHECK(differ < int(W * H / 100));
    ctx.destroy(cube);
}

TEST_CASE("gpu ssgi: Medium has no TAA, so screen-space GI stays off and says why (ADR-0564)") {
    VICTUS_REQUIRE_GPU_OR_SKIP();
    auto& ctx = *gpu().ctx;
    auto sr = SceneRenderer::create(ctx);
    REQUIRE(sr.ok());
    SceneRenderer& r = *sr.value();
    auto cube = ctx.create_mesh(make_cube(), "ssgi_cube").value();
    Material m;
    auto target = test::make_target(W, H);
    RenderSettings med = RenderSettings::preset(QualityTier::Medium);
    med.screen_space_gi = true; // asked for, but Medium has no TAA
    r.set_settings(med);
    for (int i = 0; i < 3; ++i) {
        r.begin(Camera3D::look_at({0, 2, 4}, {0, 0, 0}), DirectionalLight{}, grey_env());
        r.submit(cube, m, math::Mat4::identity());
        auto cmd = ctx.device().begin_commands();
        REQUIRE(r.render(cmd, target, W, H, rhi::Format::RGBA8_UNORM).ok());
        cmd.submit_and_wait();
    }
    CHECK_FALSE(r.stats().ssgi);
    const PathFeature* f = r.path_report().find("ssgi");
    REQUIRE(f != nullptr);
    CHECK(f->state == PathState::Off);
    if (ctx.device().capabilities().backend == rhi::Backend::GLES) CHECK(f->reason == PathReason::Unsupported);
    else CHECK(f->reason == PathReason::Requires);
    ctx.device().destroy(target);
    ctx.destroy(cube);
}
