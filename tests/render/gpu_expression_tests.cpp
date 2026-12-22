// SPDX-License-Identifier: Apache-2.0
// Facial expressions and equipment in the runtime renderer. Mannequin M's face-display shapes, drawn
// through extract_scene, must change the image only inside the visor and morph only the visor's
// primitive; a prop attached to the right-hand socket of a running, GPU-skinned Mannequin M must be
// drawn where the hand socket projects, following it from pose to pose.
#include "gpu_fixture.hpp"
#include "gamut/animation/animation.hpp"
#include "gamut/assets/importers.hpp"
#include "gamut/assets/instantiate.hpp"
#include "gamut/project/characters.hpp"
#include "gamut/runtime/scene_rendering.hpp"

#include <algorithm>
#include <chrono>

using namespace gamut;
using gamut::test::gpu;

namespace {

constexpr std::uint32_t W = 256, H = 192;

const assets::CookedModel& mannequin_m() {
    static const assets::CookedModel model = [] {
        const project::StarterCharacter* c = project::find_starter_character("mannequin_m");
        REQUIRE(c);
        assets::ModelImportSettings s;
        s.lods = 0; // textures stay: the face glyphs and lit piping come from the emissive maps
        auto m = assets::import_gltf_memory(project::starter_character_glb(*c), c->model_path, s);
        REQUIRE(m.ok());
        return std::move(m).value();
    }();
    return model;
}

struct View {
    scene::Scene s;
    scene::Entity root;
    render::Camera3D cam;
};

void light(scene::Scene& s) {
    const scene::Entity sun = s.create("Sun");
    s.world().add<scene::LightComponent>(sun).intensity = 3.0f;
    s.world().get<scene::Transform>(sun)->rotation = math::Quat::axis_angle({1, 0, 0}, -0.6f);
}

struct Frame {
    std::vector<std::uint8_t> px;
    runtime::ExtractStats stats;
    double extract_ms{0};
};

Frame draw(scene::Scene& s, runtime::GpuAssetCache& cache, const render::Camera3D& cam, const char* save) {
    auto& dev = gpu().ctx->device();
    auto sr = render::SceneRenderer::create(*gpu().ctx);
    REQUIRE(sr.ok());
    runtime::SceneViewSettings sv;
    sv.environment.draw_sky = false;
    sv.environment.clear_color = {0, 0, 0, 1};
    s.update_transforms();
    Frame f;
    const auto t0 = std::chrono::steady_clock::now();
    f.stats = runtime::extract_scene(s, cache, **sr, sv, &cam);
    f.extract_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    auto target = test::make_target(W, H);
    auto cmd = dev.begin_commands();
    REQUIRE((*sr)->render(cmd, target, W, H, rhi::Format::RGBA8_UNORM).ok());
    cmd.submit_and_wait();
    f.px = dev.read_texture(target).value();
    dev.destroy(target);
    if (save) test::save_output(save, W, H, f.px);
    return f;
}

// Pixel of a world point (x right, y down from the top row as read back), or {-1, -1} behind.
std::pair<int, int> to_pixel(const render::Camera3D& cam, math::Vec3 p) {
    const math::Vec4 c = cam.projection(float(W) / float(H)) * (cam.view * math::Vec4(p, 1.0f));
    if (c.w <= 0) return {-1, -1};
    const float x = (c.x / c.w * 0.5f + 0.5f) * float(W), y = (0.5f - c.y / c.w * 0.5f) * float(H);
    return {int(x), int(y)};
}

struct Diff {
    std::size_t changed{0}, outside{0};
    int x0{W}, y0{H}, x1{-1}, y1{-1};
};

// Pixels differing by more than 24/255, and how many fall outside [rx0, rx1] x [ry0, ry1].
Diff diff(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b, int rx0, int ry0, int rx1, int ry1) {
    Diff d;
    for (int y = 0; y < int(H); ++y)
        for (int x = 0; x < int(W); ++x) {
            const std::size_t i = (std::size_t(y) * W + std::size_t(x)) * 4;
            int m = 0;
            for (int k = 0; k < 3; ++k) m = std::max(m, std::abs(int(a[i + k]) - int(b[i + k])));
            if (m <= 24) continue;
            ++d.changed;
            d.outside += x < rx0 || x > rx1 || y < ry0 || y > ry1;
            d.x0 = std::min(d.x0, x);
            d.y0 = std::min(d.y0, y);
            d.x1 = std::max(d.x1, x);
            d.y1 = std::max(d.y1, y);
        }
    return d;
}

} // namespace

TEST_CASE("gpu equipment: a prop on the right-hand socket is drawn where the GPU-skinned hand puts it, pose after pose") {
    GAMUT_REQUIRE_GPU_OR_SKIP();
    animation::register_components();
    const assets::CookedModel& m = mannequin_m();
    runtime::GpuAssetCache cache(*gpu().ctx, nullptr);
    const Uuid id = Uuid::generate();
    REQUIRE(cache.add_model(id, m).ok());
    scene::Scene s;
    const scene::Entity root = assets::instantiate_model(s, id, m, "Mannequin M");
    {
        auto* a = s.world().get<animation::AnimatorComponent>(root);
        REQUIRE(a);
        a->clip = "Run";
        a->controller.clear();
        a->playing = false;
    }
    light(s);
    animation::AnimationSystem sys;
    sys.add_set(id, std::make_shared<animation::AnimationSet>(assets::make_animation_set(m)));
    // A bright green cube, 10 cm, held in the right hand.
    const scene::Entity prop = s.create("Prop");
    auto& mr = s.world().add<scene::MeshRendererComponent>(prop);
    mr.primitive = "cube";
    mr.base_color = {0.05f, 1.0f, 0.05f, 1.0f};
    s.world().get<scene::Transform>(prop)->scale = {0.1f, 0.1f, 0.1f};
    const scene::Entity sock = s.attach_to_socket(prop, root, "Socket.Hand.R");
    REQUIRE_FALSE(sock.is_null());
    const render::Camera3D cam = render::Camera3D::look_at({-1.3f, 1.2f, 1.7f}, {-0.2f, 0.95f, 0});

    std::pair<int, int> last{-1, -1};
    float moved = 0;
    for (const float t : {0.0f, 0.14f, 0.28f, 0.41f}) {
        s.world().get<animation::AnimatorComponent>(root)->time = t; // re-read: creating entities moves components
        sys.update(s, 0.0f);
        s.update_transforms();
        const math::Vec3 p = s.world_matrix(sock).transform_point({0, 0, 0});
        const auto [x, y] = to_pixel(cam, p);
        const Frame f = draw(s, cache, cam, t == 0.0f ? "equipment_hand_run_0" : nullptr);
        // Green-dominant pixels near the projected socket, and anywhere else.
        int near = 0, far = 0;
        for (int py = 0; py < int(H); ++py)
            for (int px = 0; px < int(W); ++px) {
                const std::size_t i = (std::size_t(py) * W + std::size_t(px)) * 4;
                const int r = f.px[i], g = f.px[i + 1], b = f.px[i + 2];
                if (g < 60 || g < 2 * r || g < 2 * b) continue;
                (std::abs(px - x) <= 12 && std::abs(py - y) <= 12 ? near : far) += 1;
            }
        MESSAGE("Run at " << t << " s: socket projects to (" << x << ", " << y << "); green prop pixels within 12 px " << near << ", elsewhere " << far
                          << "; skinned meshes " << f.stats.skinned);
        CHECK(near >= 4);
        CHECK(far <= near / 2);
        if (last.first >= 0) moved = std::max(moved, std::hypot(float(x - last.first), float(y - last.second)));
        last = std::pair{x, y};
    }
    MESSAGE("largest move of the hand socket between poses " << moved << " px");
    CHECK(moved > 8.0f);
}
