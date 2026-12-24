// SPDX-License-Identifier: Apache-2.0
// Extra viewports and Quad View (audit E7, ADR-1065).
#include "../render/gpu_fixture.hpp"
#include "gamut/core/fs.hpp"
#include "gamut/editor/editor.hpp"
#include "gamut/gameplay/gameplay.hpp"
#include "gamut/ui/ui.hpp"

#include <imgui.h>

#include <cstdlib>
#include <filesystem>

using namespace gamut;
using namespace gamut::scene;
using gamut::test::gpu;
namespace sfs = std::filesystem;

namespace {

struct Harness {
    std::unique_ptr<ui::UiContext> ui;
    std::unique_ptr<editor::Editor> ed;
    sfs::path dir;

    bool init() {
        auto& ctx = *gpu().ctx;
        dir = sfs::temp_directory_path() / ("gamut_views_" + Uuid::generate().to_string().substr(0, 8));
        sfs::create_directories(dir);
        auto u = ui::UiContext::create(ctx, rhi::Format::RGBA8_UNORM, nullptr, nullptr);
        if (!u) return false;
        ui = std::move(u).value();
        editor::EditorOptions o;
        o.recent_file = dir / "recent.json";
        o.default_project_dir = dir;
        o.diagnostics_dir = dir / "diagnostics";
        auto e = editor::Editor::create(ctx, *ui, nullptr, nullptr, o);
        if (!e) return false;
        ed = std::move(e).value();
        ed->set_viewport_size_override(320, 180);
        return true;
    }
    void frames(int n) {
        auto& dev = gpu().ctx->device();
        for (int i = 0; i < n; ++i) {
            ui->new_frame(1.0f / 60.0f, {1280.0f, 720.0f});
            ed->frame(1.0f / 60.0f);
            auto cmd = dev.begin_commands();
            REQUIRE(ed->render(cmd).ok());
            REQUIRE(ui->prepare(cmd).ok());
            cmd.submit_and_wait();
        }
    }
    std::vector<std::uint8_t> read(rhi::TextureHandle t) {
        auto px = gpu().ctx->device().read_texture(t);
        REQUIRE(px.ok());
        return std::move(px).value();
    }
    ~Harness() {
        ed.reset();
        ui.reset();
        std::error_code ec;
        sfs::remove_all(dir, ec);
    }
};

constexpr std::uint32_t kW = 160, kH = 90;

// Largest channel difference between the centres of two RGBA8 frames.
int centre_diff(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    const std::size_t i = (static_cast<std::size_t>(kH / 2) * kW + kW / 2) * 4;
    int m = 0;
    for (int c = 0; c < 3; ++c) m = std::max(m, std::abs(int(a[i + c]) - int(b[i + c])));
    return m;
}

} // namespace

TEST_CASE("editor: Quad View opens Top, Front and Right views with their own cameras (audit E7, ADR-1065)") {
    GAMUT_REQUIRE_GPU_OR_SKIP();
    Harness h;
    REQUIRE(h.init());
    REQUIRE(h.ed->create_project(h.dir / "Views", "Views", "empty").ok());
    h.frames(2);
    auto& ed = *h.ed;
    CHECK(ed.extra_viewports_open() == 0);
    CHECK_FALSE(ed.quad_view());

    // A cube far from the template's camera and sun, with the main camera on it.
    const Entity cube = ed.create_entity(editor::Primitive::Cube);
    ed.active_scene().world().get<Transform>(cube)->position = {20, 0.5f, 20};
    ed.select(cube);
    ed.frame_selected();
    const editor::EditorCamera main_before = ed.editor_camera();

    ed.set_quad_view(true);
    CHECK(ed.quad_view());
    REQUIRE(ed.extra_viewports_open() == 3);
    CHECK(ed.extra_viewport_view(0) == editor::ViewportView::Top);
    CHECK(ed.extra_viewport_view(1) == editor::ViewportView::Front);
    CHECK(ed.extra_viewport_view(2) == editor::ViewportView::Right);
    for (int i = 0; i < editor::Editor::kExtraViewports; ++i) {
        CHECK(ed.extra_viewport_camera(i)->target == main_before.target); // they start on the main focus
        ed.set_extra_viewport_size(i, kW, kH);
    }
    h.frames(2);
    for (int i = 0; i < editor::Editor::kExtraViewports; ++i) {
        CAPTURE(i);
        CHECK(ed.extra_viewport_renders(i) >= 2);
        CHECK(ed.extra_viewport_texture(i));
    }
    // Opening and rendering the extra views leaves the main camera alone.
    CHECK(ed.editor_camera().target == main_before.target);
    CHECK(ed.editor_camera().view == main_before.view);
    CHECK(ed.editor_camera().distance == main_before.distance);

    // The Top view sees the cube in its centre; moving the cube away changes that pixel.
    const auto with_cube = h.read(ed.extra_viewport_texture(0));
    CHECK(ed.pick_in_extra_viewport(0, {kW / 2.0f, kH / 2.0f}, {float(kW), float(kH)}) == cube);
    CHECK(ed.pick_in_extra_viewport(0, {1.0f, 1.0f}, {float(kW), float(kH)}).is_null()); // empty ground
    ed.active_scene().world().get<Transform>(cube)->position = {500, 0.5f, 500};
    h.frames(1);
    const auto without_cube = h.read(ed.extra_viewport_texture(0));
    CHECK(centre_diff(with_cube, without_cube) > 20);

    // Frame Selected in one view moves only that view's camera.
    ed.frame_selected_in_extra_viewport(1);
    CHECK(ed.extra_viewport_camera(1)->target.x == doctest::Approx(500.0f));
    CHECK(ed.extra_viewport_camera(0)->target.x == doctest::Approx(20.0f));
    CHECK(ed.editor_camera().target.x == doctest::Approx(main_before.target.x));

    // Changing one view's projection; perspective views can follow the main camera.
    ed.set_extra_viewport_view(2, editor::ViewportView::Perspective);
    CHECK(ed.extra_viewport_view(2) == editor::ViewportView::Perspective);
    ed.match_extra_viewport_to_main(2);
    CHECK(ed.extra_viewport_camera(2)->yaw == doctest::Approx(ed.editor_camera().yaw));
    CHECK(ed.extra_viewport_camera(2)->distance == doctest::Approx(ed.editor_camera().distance));

    // Closing one view leaves Quad View but keeps the others.
    ed.set_extra_viewport_open(0, false);
    CHECK_FALSE(ed.quad_view());
    CHECK(ed.extra_viewports_open() == 2);
    const auto renders = ed.extra_viewport_renders(0);
    h.frames(1);
    CHECK(ed.extra_viewport_renders(0) == renders); // closed views cost nothing
}

TEST_CASE("editor: extra viewports are remembered per project (ADR-1065)") {
    GAMUT_REQUIRE_GPU_OR_SKIP();
    Harness h;
    REQUIRE(h.init());
    const sfs::path root = h.dir / "Remember";
    REQUIRE(h.ed->create_project(root, "Remember", "empty").ok());
    h.frames(1);
    auto& ed = *h.ed;
    REQUIRE(ed.save_scene().ok());
    ed.set_extra_viewport_open(1, true);
    ed.set_extra_viewport_view(1, editor::ViewportView::Back);
    editor::EditorCamera c = *ed.extra_viewport_camera(1);
    c.target = {3, 4, 5};
    c.distance = 12.0f;
    ed.set_extra_viewport_camera(1, c);
    const sfs::path file = root / ".gamut" / "viewports.json";
    REQUIRE(sfs::exists(file));

    REQUIRE(ed.open_project(root).ok());
    h.frames(1);
    CHECK(ed.extra_viewports_open() == 1);
    REQUIRE(ed.extra_viewport_open(1));
    CHECK(ed.extra_viewport_view(1) == editor::ViewportView::Back);
    CHECK(ed.extra_viewport_camera(1)->target == math::Vec3{3, 4, 5});
    CHECK(ed.extra_viewport_camera(1)->distance == doctest::Approx(12.0f));

    // A damaged file is ignored, not fatal; closing every view removes the file.
    REQUIRE(fs::write_text_atomic(file, R"({"format": "gamut.viewports", "views": [{"open": true, "view": "Nope", "distance": "x", "target": [1e30, null]}]})").ok());
    REQUIRE(ed.open_project(root).ok());
    h.frames(1);
    REQUIRE(ed.extra_viewport_open(0));
    CHECK(ed.extra_viewport_view(0) == editor::ViewportView::Perspective);
    CHECK(std::isfinite(ed.extra_viewport_camera(0)->distance));
    ed.set_extra_viewport_open(0, false);
    CHECK_FALSE(sfs::exists(file));
}
