// SPDX-License-Identifier: Apache-2.0
// Frame debugger capture (ADR-0581): a pass's colour target is copied right after the pass, so
// a texture that later passes overwrite can still be inspected.
#include "gpu_fixture.hpp"
#include "victus/render/render_graph.hpp"

using namespace victus;
using namespace victus::render;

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
    VICTUS_REQUIRE_GPU_OR_SKIP();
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
