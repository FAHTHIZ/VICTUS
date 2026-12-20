// SPDX-License-Identifier: Apache-2.0
// GPU pass timings from SDL 3.6 timestamp queries (ADR-0500). With the stable SDL pin (3.4) or
// on OpenGL ES, timing is unsupported and every call is a harmless no-op; with
// VICTUS_SDL_PREVIEW=ON on a device with a timestamp period, each labelled pass reports a time.
#include "gpu_fixture.hpp"
#include "victus/runtime/scene_rendering.hpp"

#include <algorithm>
#include <set>
#include <cstdlib>
#include <string>

using namespace victus;

namespace {
std::unique_ptr<rhi::Device> timing_device() {
    rhi::DeviceDesc dd;
    dd.headless = true;
    auto d = rhi::Device::create(dd);
    REQUIRE(d.ok());
    return std::move(d).value();
}

// One labelled clear pass on `target` per call, plus an empty compute pass when available.
void record_frame(rhi::Device& dev, rhi::TextureHandle target, bool compute, bool wait) {
    auto cmd = dev.begin_commands();
    cmd.set_timing_label("clear");
    rhi::RenderPassDesc rp;
    rhi::ColorAttachment c;
    c.texture = target;
    c.clear = {0.2f, 0.4f, 0.6f, 1.0f};
    rp.colors.push_back(c);
    auto pass = cmd.begin_render_pass(rp);
    REQUIRE(pass.active());
    pass.end();
    if (compute) {
        cmd.set_timing_label("compute");
        auto cp = cmd.begin_compute_pass({});
        REQUIRE(cp.active());
        cp.end();
    }
    if (wait) cmd.submit_and_wait();
    else cmd.submit();
}
} // namespace

TEST_CASE("rhi gpu timing: labelled passes report GPU times when timestamps are available (ADR-0500)") {
    VICTUS_REQUIRE_GPU_OR_SKIP();
    auto dev = timing_device();
    const bool gles = dev->capabilities().driver_name.starts_with("gles");
    rhi::TextureDesc td;
    td.width = td.height = 256;
    td.format = rhi::Format::RGBA8_UNORM;
    td.usage = rhi::TextureUsageColorTarget | rhi::TextureUsageSampled;
    auto tex = dev->create_texture(td);
    REQUIRE(tex.ok());

    if (!dev->gpu_timing_supported()) {
        MESSAGE("GPU timing unsupported here (" << dev->capabilities().driver_name << "; needs VICTUS_SDL_PREVIEW=ON)");
        CHECK_FALSE(dev->set_gpu_timing(true));
        CHECK_FALSE(dev->gpu_timing());
        record_frame(*dev, tex.value(), false, true);
        CHECK(dev->take_gpu_timings().empty());
        CHECK(dev->stats().gpu_timed_passes == 0);
        // The SDL 3.6 lane sets this so a build or driver regression cannot silently skip.
        if (std::getenv("VICTUS_REQUIRE_GPU_TIMING")) FAIL("VICTUS_REQUIRE_GPU_TIMING set but timing is unsupported");
        dev->destroy(tex.value());
        return;
    }
    CHECK_FALSE(gles);
    // Off by default: no results, no fences on a timed path.
    CHECK_FALSE(dev->gpu_timing());
    record_frame(*dev, tex.value(), true, true);
    CHECK(dev->take_gpu_timings().empty());

    REQUIRE(dev->set_gpu_timing(true));
    const std::uint64_t frame0 = dev->stats().frames_submitted;
    record_frame(*dev, tex.value(), true, true); // synchronous: resolved at once
    auto t = dev->take_gpu_timings();
    REQUIRE(t.size() == 2);
    CHECK(t[0].label == "clear");
    CHECK(t[1].label == "compute");
    for (const auto& p : t) {
        CHECK(p.ms >= 0.0);
        CHECK(p.ms < 1000.0);
        CHECK(p.frame == frame0);
    }
    MESSAGE("clear 256x256: " << t[0].ms << " ms, empty compute: " << t[1].ms << " ms");

    // Asynchronous submits resolve once their fences signal; wait_idle resolves the rest.
    for (int i = 0; i < 10; ++i) record_frame(*dev, tex.value(), false, false);
    CHECK(dev->stats().submits_in_flight <= rhi::kMaxSubmitsInFlight);
    dev->wait_idle();
    t = dev->take_gpu_timings();
    CHECK(t.size() == 10);
    CHECK(std::all_of(t.begin(), t.end(), [](const rhi::GpuPassTiming& p) { return p.label == "clear"; }));
    for (std::size_t i = 1; i < t.size(); ++i) CHECK(t[i].frame == t[i - 1].frame + 1); // in submit order
    CHECK(dev->stats().gpu_timed_passes == 12);

    // Unlabelled passes are "pass"; passes past the per-buffer capacity are counted, not timed.
    {
        auto cmd = dev->begin_commands();
        for (std::uint32_t i = 0; i < rhi::kMaxTimedPassesPerCommandBuffer + 3; ++i) {
            rhi::RenderPassDesc rp;
            rhi::ColorAttachment c;
            c.texture = tex.value();
            c.load = rhi::LoadOp::Load;
            rp.colors.push_back(c);
            auto pass = cmd.begin_render_pass(rp);
            pass.end();
        }
        cmd.submit_and_wait();
    }
    t = dev->take_gpu_timings();
    CHECK(t.size() == rhi::kMaxTimedPassesPerCommandBuffer);
    CHECK(t.front().label == "pass");
    CHECK(dev->stats().gpu_untimed_passes == 3);

    // Turning it off stops collection; the pooled blocks are reused, not leaked.
    dev->set_gpu_timing(false);
    record_frame(*dev, tex.value(), true, true);
    CHECK(dev->take_gpu_timings().empty());
    dev->destroy(tex.value());
}

TEST_CASE("rhi gpu timing: a scene frame reports a GPU time per executed render-graph pass (ADR-0500)") {
    VICTUS_REQUIRE_GPU_OR_SKIP();
    auto& ctx = *test::gpu().ctx;
    auto& dev = ctx.device();
    if (!dev.gpu_timing_supported()) {
        MESSAGE("GPU timing unsupported here; scene timing not exercised");
        if (std::getenv("VICTUS_REQUIRE_GPU_TIMING")) FAIL("VICTUS_REQUIRE_GPU_TIMING set but timing is unsupported");
        return;
    }
    struct Off {
        rhi::Device& d;
        ~Off() {
            d.set_gpu_timing(false);
            (void)d.take_gpu_timings();
        }
    } off{dev};
    (void)dev.take_gpu_timings();

    scene::Scene sc;
    const scene::Entity cube = sc.create("Cube");
    sc.world().add<scene::MeshRendererComponent>(cube).primitive = "cube";
    const scene::Entity sun = sc.create("Sun");
    sc.world().get<scene::Transform>(sun)->rotation = math::Quat::axis_angle({1, 0, 0}, math::radians(-60));
    sc.world().add<scene::LightComponent>(sun).intensity = 3.0f;
    const scene::Entity cam = sc.create("Camera");
    sc.world().get<scene::Transform>(cam)->position = {0, 1, 5};
    sc.world().add<scene::CameraComponent>(cam);
    sc.update_transforms();

    runtime::GpuAssetCache cache(ctx, nullptr);
    auto sr = render::SceneRenderer::create(ctx);
    REQUIRE(sr.ok());
    const std::uint32_t W = 160, H = 96;
    auto target = test::make_target(W, H);
    runtime::SceneViewSettings view;
    (void)runtime::extract_scene(sc, cache, **sr, view);

    REQUIRE(dev.set_gpu_timing(true));
    auto cmd = dev.begin_commands();
    auto st = (*sr)->render(cmd, target, W, H, rhi::Format::RGBA8_UNORM);
    REQUIRE_MESSAGE(st.ok(), (st.ok() ? "" : st.error().message));
    cmd.submit_and_wait();
    const auto timings = dev.take_gpu_timings();
    const auto& executed = (*sr)->graph_info().executed_passes;
    REQUIRE_FALSE(executed.empty());
    std::set<std::string> timed;
    double total = 0;
    for (const auto& t : timings) {
        timed.insert(t.label);
        total += t.ms;
        CHECK(t.ms >= 0.0);
    }
    // Every raster pass of the graph has a time under its own name; compute-only passes
    // (occlusion culling, fog) appear when they begin a compute pass. Nothing is unlabelled.
    CHECK(timed.count("pass") == 0);
    std::size_t matched = 0;
    for (const auto& name : executed) matched += timed.count(name);
    CHECK(matched >= 2);
    for (const auto& name : timed) CHECK_MESSAGE(std::find(executed.begin(), executed.end(), name) != executed.end(), name);
    std::string summary;
    for (const auto& t : timings) summary += t.label + "=" + std::to_string(t.ms) + " ";
    MESSAGE(executed.size() << " graph passes, " << timings.size() << " timed, total " << total << " ms: " << summary);
    cache.clear();
    dev.destroy(target);
}
