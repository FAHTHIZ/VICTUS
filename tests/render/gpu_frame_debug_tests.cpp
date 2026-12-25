// SPDX-License-Identifier: Apache-2.0
// Frame debugger capture (ADR-0581): a pass's colour target is copied right after the pass, so
// a texture that later passes overwrite can still be inspected.
#include "gpu_fixture.hpp"
#include "gamut/render/render_graph.hpp"
#include "gamut/render/scene_renderer.hpp"

#include <algorithm>
#include <map>

using namespace gamut;
using namespace gamut::render;

namespace {
rhi::TextureDesc rgba8(std::uint32_t w, std::uint32_t h) {
    rhi::TextureDesc d;
    d.format = rhi::Format::RGBA8_UNORM;
    d.width = w;
    d.height = h;
    d.usage = rhi::TextureUsageColorTarget | rhi::TextureUsageSampled;
    return d;
}
} // namespace

TEST_CASE("render graph debug capture copies a pass's colour target (ADR-0581)") {
    GAMUT_REQUIRE_GPU_OR_SKIP();
    rhi::DeviceDesc dd;
    dd.headless = true;
    auto made = rhi::Device::create(dd);
    REQUIRE(made.ok());
    auto dev = std::move(made).value();
    auto out_tex = dev->create_texture(rgba8(16, 16));
    auto cap_tex = dev->create_texture(rgba8(16, 16));
    REQUIRE(out_tex.ok());
    REQUIRE(cap_tex.ok());
    TransientTexturePool pool(*dev);

    const auto run = [&](const std::string& pass, const std::string& resource) {
        RenderGraph g;
        auto out = g.import_texture("out", out_tex.value(), rgba8(16, 16));
        auto a = g.create_texture("a", rgba8(16, 16));
        // "fill" clears `a` red, "compose" reads it and clears the output blue.
        g.add_pass("fill", [&](PassBuilder& b) { b.write_color(a, rhi::LoadOp::Clear, {1, 0, 0, 1}); },
                   [](PassContext&) {});
        g.add_pass("compose", [&](PassBuilder& b) {
            b.read(a);
            b.write_color(out, rhi::LoadOp::Clear, {0, 0, 1, 1});
        }, [](PassContext&) {});
        g.mark_output(out);
        REQUIRE(g.compile().ok());
        g.set_debug_capture({pass, resource, cap_tex.value()});
        auto cmd = dev->begin_commands();
        REQUIRE(g.execute(*dev, cmd, pool).ok());
        cmd.submit_and_wait();
        return g.info();
    };

    auto info = run("fill", "");
    CHECK(info.captured);
    CHECK(info.captured_pass == "fill");
    CHECK(info.captured_resource == "a");
    auto px = dev->read_texture(cap_tex.value());
    REQUIRE(px.ok());
    REQUIRE(px.value().size() >= 4);
    CHECK(px.value()[0] == 255);
    CHECK(px.value()[1] == 0);
    CHECK(px.value()[2] == 0);

    info = run("compose", "out");
    CHECK(info.captured);
    CHECK(info.captured_resource == "out");
    px = dev->read_texture(cap_tex.value());
    REQUIRE(px.ok());
    CHECK(px.value()[0] == 0);
    CHECK(px.value()[2] == 255);

    // A name that matches nothing captures nothing.
    info = run("fill", "missing");
    CHECK_FALSE(info.captured);
    info = run("nope", "");
    CHECK_FALSE(info.captured);

    dev->destroy(out_tex.value());
    dev->destroy(cap_tex.value());
}

// Per-draw capture (ADR-1156): every draw of a scene is recorded with its pass and pipeline, and
// stopping after a pass's first draw skips the rest of that pass.

TEST_CASE("draw capture records each draw and can stop a pass after one draw (ADR-1156)") {
    GAMUT_REQUIRE_GPU_OR_SKIP();
    auto& ctx = *gamut::test::gpu().ctx;
    auto& dev = ctx.device();
    auto sr = SceneRenderer::create(ctx);
    REQUIRE(sr.ok());
    auto cube = ctx.create_mesh(make_cube(), "fd_cube").value();
    RenderSettings s = RenderSettings::preset(QualityTier::Low);
    s.taa = false;
    s.fxaa = false;
    s.render_scale = 1.0f;
    sr.value()->set_settings(s);
    constexpr std::uint32_t W = 96, H = 64;
    Camera3D cam = Camera3D::look_at({0, 0, 10}, {0, 0, 0}, {0, 1, 0});
    Material red;
    red.base_color = {1, 0, 0, 1};
    const auto frame = [&](rhi::DrawCaptureDesc desc) {
        auto target = gamut::test::make_target(W, H);
        sr.value()->begin(cam, DirectionalLight{}, {});
        for (float x : {-3.0f, 0.0f, 3.0f}) sr.value()->submit(cube, red, math::Mat4::translation({x, 0, 0}));
        CHECK_FALSE(dev.draw_capture_active());
        dev.begin_draw_capture(std::move(desc));
        CHECK(dev.draw_capture_active());
        auto cmd = dev.begin_commands();
        REQUIRE(sr.value()->render(cmd, target, W, H, rhi::Format::RGBA8_UNORM).ok());
        cmd.submit_and_wait();
        auto cap = dev.end_draw_capture();
        CHECK_FALSE(dev.draw_capture_active());
        dev.destroy(target);
        return cap;
    };

    const rhi::DrawCapture all = frame({});
    REQUIRE_FALSE(all.draws.empty());
    CHECK(all.skipped == 0);
    CHECK(all.dropped == 0);
    // The pass with the most draws holds the cubes (instanced or not, at least one draw).
    std::map<std::string, std::uint32_t> per_pass;
    for (const auto& d : all.draws) {
        ++per_pass[d.pass];
        CHECK_FALSE(d.skipped);
        CHECK_FALSE(d.pass.empty());
    }
    bool named = false;
    for (const auto& d : all.draws) named = named || !d.pipeline.empty();
    CHECK(named);
    // Indices within a pass run 0, 1, 2, ...
    std::map<std::string, std::uint32_t> next;
    for (const auto& d : all.draws) CHECK(d.index == next[d.pass]++);

    const auto busiest = std::max_element(per_pass.begin(), per_pass.end(),
                                          [](const auto& a, const auto& b) { return a.second < b.second; });
    if (busiest->second < 2) {
        MESSAGE("every pass has one draw; step-through not exercised");
        return;
    }
    rhi::DrawCaptureDesc stop;
    stop.stop_pass = busiest->first;
    stop.stop_after = 0;
    const rhi::DrawCapture first = frame(stop);
    CHECK(first.skipped == busiest->second - 1);
    std::uint32_t ran = 0;
    for (const auto& d : first.draws)
        if (d.pass == busiest->first && !d.skipped) ++ran;
    CHECK(ran == 1);

    rhi::DrawCaptureDesc cap;
    cap.max_records = 1;
    const rhi::DrawCapture capped = frame(cap);
    CHECK(capped.draws.size() == 1);
    CHECK(capped.dropped == all.draws.size() - 1);
    CHECK(std::string(rhi::to_string(rhi::DrawKind::Indexed)) == "indexed");
}
