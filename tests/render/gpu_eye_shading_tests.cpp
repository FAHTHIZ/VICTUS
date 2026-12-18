// SPDX-License-Identifier: Apache-2.0
// Eye shading (ADR-0412): eyeballs are found on skinned meshes from their eye joints, and the
// built-in eye shader changes the image only on the eyes.
#include "gpu_fixture.hpp"
#include "victus/animation/animation.hpp"
#include "victus/assets/importers.hpp"
#include "victus/assets/instantiate.hpp"
#include "victus/project/characters.hpp"
#include "victus/runtime/eye_shading.hpp"
#include "victus/runtime/scene_rendering.hpp"

#include <algorithm>
#include <cmath>
#include <string>

using namespace victus;
using victus::test::gpu;

namespace {

constexpr std::uint32_t W = 256, H = 192;

// A sphere of radius r around c whose front cap (towards +Z) bulges out like a cornea, bound to
// joint `j`.
void add_ball(render::MeshData& d, math::Vec3 c, float r, std::uint16_t j, bool bulge) {
    for (int a = 0; a <= 16; ++a)
        for (int b = 0; b < 24; ++b) {
            const float th = 3.14159265f * float(a) / 16.0f, ph = 6.2831853f * float(b) / 24.0f;
            const math::Vec3 n{std::sin(th) * std::cos(ph), std::sin(th) * std::sin(ph), std::cos(th)};
            const float k = bulge && n.z > 0.85f ? 1.0f + 0.4f * (n.z - 0.85f) / 0.15f * 0.2f : 1.0f;
            render::Vertex3D v;
            v.position = c + n * (r * k);
            v.normal = n;
            d.vertices.push_back(v);
            render::SkinVertex sv;
            sv.joints[0] = j;
            d.skin.push_back(sv);
        }
}

assets::CookedModel synthetic(bool bulge) {
    assets::CookedModel m;
    m.materials.emplace_back();
    assets::ModelMesh mesh;
    const math::Vec3 l{0.032f, 1.6f, 0.08f}, r{-0.032f, 1.6f, 0.08f};
    add_ball(mesh.data, l, 0.012f, 1, bulge);
    add_ball(mesh.data, r, 0.012f, 2, bulge);
    // Teeth on the jaw share the material (as on the MakeHuman proxies).
    for (int k = 0; k < 40; ++k) {
        render::Vertex3D v;
        v.position = {0.002f * float(k) - 0.04f, 1.52f, 0.09f};
        mesh.data.vertices.push_back(v);
        render::SkinVertex sv;
        sv.joints[0] = 3;
        mesh.data.skin.push_back(sv);
    }
    m.meshes.push_back(std::move(mesh));
    const char* names[] = {"Head", "Eye.L", "Eye.R", "Jaw", "EyeLid.L"};
    assets::ModelSkin skin;
    for (std::uint32_t i = 0; i < 5; ++i) {
        assets::ModelNode n;
        n.name = names[i];
        m.nodes.push_back(n);
        skin.joints.push_back(i);
        const math::Vec3 at = i == 1 ? l : i == 2 ? r : math::Vec3{0, 1.55f, 0.05f};
        skin.inverse_bind.push_back(math::Mat4::translation(at * -1.0f));
    }
    assets::ModelNode body;
    body.name = "Body";
    body.meshes = {0};
    body.skin = 0;
    m.nodes.push_back(body);
    m.skins.push_back(skin);
    return m;
}

const assets::CookedModel& nova() {
    static const assets::CookedModel model = [] {
        const project::StarterCharacter* c = project::find_starter_character("nova");
        REQUIRE(c);
        assets::ModelImportSettings s;
        s.lods = 0;
        auto m = assets::import_gltf_memory(project::starter_character_glb(*c), c->model_path, s);
        REQUIRE(m.ok());
        return std::move(m).value();
    }();
    return model;
}

std::vector<std::uint8_t> draw(scene::Scene& s, runtime::GpuAssetCache& cache, const render::Camera3D& cam, const char* save) {
    auto& dev = gpu().ctx->device();
    auto sr = render::SceneRenderer::create(*gpu().ctx);
    REQUIRE(sr.ok());
    runtime::SceneViewSettings sv;
    sv.environment.draw_sky = false;
    sv.environment.clear_color = {0, 0, 0, 1};
    s.update_transforms();
    (void)runtime::extract_scene(s, cache, **sr, sv, &cam);
    auto target = test::make_target(W, H);
    auto cmd = dev.begin_commands();
    REQUIRE((*sr)->render(cmd, target, W, H, rhi::Format::RGBA8_UNORM).ok());
    cmd.submit_and_wait();
    auto px = dev.read_texture(target).value();
    dev.destroy(target);
    if (save) test::save_output(save, W, H, px);
    return px;
}

std::pair<int, int> to_pixel(const render::Camera3D& cam, math::Vec3 p) {
    const math::Vec4 c = cam.projection(float(W) / float(H)) * (cam.view * math::Vec4(p, 1.0f));
    if (c.w <= 0) return {-1, -1};
    return {int((c.x / c.w * 0.5f + 0.5f) * float(W)), int((0.5f - c.y / c.w * 0.5f) * float(H))};
}

} // namespace

TEST_CASE("eye shading: eye joint names") {
    for (const char* n : {"Eye.L", "Eye.R", "Eye", "LeftEye", "eye_r", "mixamorig:RightEye", "DEF-eye.L", "CC_Base_R_Eye"})
        CHECK_MESSAGE(runtime::is_eye_joint_name(n), n);
    for (const char* n : {"EyeLid.L", "eyelid_upper_l", "Eyebrow.R", "eye_lash", "Head", "Jaw", "LeftEyeTarget", "Neck"})
        CHECK_MESSAGE(!runtime::is_eye_joint_name(n), n);
}

TEST_CASE("eye shading: eyeballs are found from their joints") {
    const assets::CookedModel m = synthetic(true);
    const auto eyes = runtime::find_eyes(m, 0);
    REQUIRE(eyes);
    REQUIRE(eyes->count == 2);
    for (std::size_t k = 0; k < 2; ++k) {
        CHECK(eyes->radius[k] == doctest::Approx(0.012f).epsilon(0.05));
        CHECK(std::abs(eyes->centre[k].y - 1.6f) < 1e-4f);
        CHECK(std::abs(eyes->centre[k].z - 0.08f) < 1e-4f);
    }
    CHECK(eyes->centre[0].x * eyes->centre[1].x < 0.0f);
    CHECK(eyes->forward.z > 0.99f);

    // Parameters follow the draw's scale; one eye fills both rows.
    const auto p = runtime::eye_shader_params(*eyes, {2, 2, 2});
    CHECK(p[0].w == doctest::Approx(eyes->radius[0] * 2.0f));
    CHECK(p[0].y == doctest::Approx(eyes->centre[0].y * 2.0f));
    CHECK(p[2].w == doctest::Approx(std::cos(runtime::kEyeIrisAngleDeg * 3.14159265f / 180.0f)));
    CHECK(p[3].y == doctest::Approx(runtime::kEyeCorneaIor));
    CHECK(p[3].w == 1.0f);
    runtime::EyeSetup one = *eyes;
    one.count = 1;
    const auto q = runtime::eye_shader_params(one, {1, 1, 1});
    CHECK(q[1].x == q[0].x);

    // Without a cornea bulge too.
    const auto flat = runtime::find_eyes(synthetic(false), 0);
    REQUIRE(flat);
    CHECK(flat->count == 2);

    // A mesh with no eye joint, or unskinned, has no eyes.
    assets::CookedModel no = synthetic(true);
    no.nodes[1].name = "Ear.L";
    no.nodes[2].name = "Ear.R";
    CHECK_FALSE(runtime::find_eyes(no, 0));
    assets::CookedModel rigid = synthetic(true);
    rigid.meshes[0].data.skin.clear();
    CHECK_FALSE(runtime::find_eyes(rigid, 0));
}

TEST_CASE("eye shading: lids and faces bound to eye joints are not eyeballs") {
    assets::CookedModel m = synthetic(true);
    // Flatten the left ball into a lid-shaped sheet: not a sphere any more.
    for (std::size_t v = 0; v < m.meshes[0].data.vertices.size(); ++v)
        if (m.meshes[0].data.skin[v].joints[0] == 1) m.meshes[0].data.vertices[v].position.z = 0.09f;
    const auto eyes = runtime::find_eyes(m, 0);
    REQUIRE(eyes);
    CHECK(eyes->count == 1);
    CHECK(eyes->centre[0].x < 0.0f);
}

TEST_CASE("eye shading: Nova's eyeballs are found and only her Eye primitive is shaded as eyes") {
    const assets::CookedModel& m = nova();
    REQUIRE(m.meshes.size() == project::kCharacterMeshCount);
    for (std::size_t i = 0; i < m.meshes.size(); ++i) {
        const auto eyes = runtime::find_eyes(m, i);
        if (i != project::kCharacterEyeMesh) {
            CHECK_MESSAGE(!eyes, "mesh ", i);
            continue;
        }
        REQUIRE(eyes);
        CHECK(eyes->count == 2);
        for (std::size_t k = 0; k < 2; ++k) CHECK((eyes->radius[k] > 0.009f && eyes->radius[k] < 0.016f));
        CHECK(eyes->centre[0].x * eyes->centre[1].x < 0.0f);
        CHECK(eyes->forward.z == 1.0f); // the character faces +Z
    }
}

TEST_CASE("gpu eye shading: the eye shader compiles and changes Nova's image only on her eyes") {
    VICTUS_REQUIRE_GPU_OR_SKIP();
    animation::register_components();
    const assets::CookedModel& m = nova();
    runtime::GpuAssetCache cache(*gpu().ctx, nullptr);
    REQUIRE(cache.eye_shader().ok());
    const Uuid id = Uuid::generate();
    REQUIRE(cache.add_model(id, m).ok());
    auto gm = cache.model(id);
    REQUIRE(gm.ok());
    const std::uint32_t eye = project::kCharacterEyeMesh;
    REQUIRE((*gm)->eyes.size() == m.meshes.size());
    REQUIRE((*gm)->eyes[eye]);
    CHECK((*gm)->mesh_materials[eye].surface_shader.valid());
    for (std::size_t i = 0; i < m.meshes.size(); ++i)
        if (i != eye) CHECK_FALSE((*gm)->eyes[i]);

    scene::Scene s;
    const scene::Entity root = assets::instantiate_model(s, id, m, "Nova");
    s.world().remove<animation::AnimatorComponent>(root);
    (void)project::set_character_helmet(s, root, false);
    const scene::Entity sun = s.create("Sun");
    s.world().add<scene::LightComponent>(sun).intensity = 3.0f;
    s.world().get<scene::Transform>(sun)->rotation = math::Quat::axis_angle({1, 0, 0}, -0.4f);
    s.update_transforms();

    const runtime::EyeSetup& e = *(*gm)->eyes[eye];
    const math::Vec3 mid = (e.centre[0] + e.centre[1]) * 0.5f;
    struct Shot {
        const char* name;
        math::Vec3 from;
    };
    const Shot shots[] = {{"eye_shading_front", mid + math::Vec3{0.0f, 0.01f, 0.45f}},
                          {"eye_shading_side", mid + math::Vec3{0.26f, 0.02f, 0.37f}}};
    for (const Shot& shot : shots) {
        // A long lens framing the eyes (the mouth parts sharing the material stay out of view).
        render::Camera3D cam = render::Camera3D::look_at(shot.from, mid);
        cam.fov_y = math::radians(11.0f);
        const auto shaded = draw(s, cache, cam, shot.name);
        // The same frame with the plain material on the eyes.
        auto* g = const_cast<runtime::GpuModel*>(*gm);
        const render::Material keep = g->mesh_materials[eye];
        const auto setup = g->eyes[eye];
        g->mesh_materials[eye].surface_shader = {};
        g->eyes[eye].reset();
        const auto plain = draw(s, cache, cam, nullptr);
        g->mesh_materials[eye] = keep;
        g->eyes[eye] = setup;

        // Screen rectangle of both eyeballs.
        int rx0 = W, ry0 = H, rx1 = -1, ry1 = -1;
        for (std::size_t k = 0; k < e.count; ++k)
            for (const math::Vec3 d : {math::Vec3{1, 0, 0}, math::Vec3{-1, 0, 0}, math::Vec3{0, 1, 0}, math::Vec3{0, -1, 0},
                                       math::Vec3{0, 0, 1}, math::Vec3{0, 0, -1}}) {
                const auto [x, y] = to_pixel(cam, e.centre[k] + d * (e.radius[k] * 1.3f));
                rx0 = std::min(rx0, x), ry0 = std::min(ry0, y), rx1 = std::max(rx1, x), ry1 = std::max(ry1, y);
            }
        rx0 -= 3, ry0 -= 3, rx1 += 3, ry1 += 3;
        std::size_t changed = 0, outside = 0;
        for (int y = 0; y < int(H); ++y)
            for (int x = 0; x < int(W); ++x) {
                const std::size_t i = (std::size_t(y) * W + std::size_t(x)) * 4;
                int d = 0;
                for (int k = 0; k < 3; ++k) d = std::max(d, std::abs(int(shaded[i + k]) - int(plain[i + k])));
                if (d <= 10) continue;
                ++changed;
                outside += x < rx0 || x > rx1 || y < ry0 || y > ry1;
            }
        INFO(std::string(shot.name), ": ", changed, " changed, ", outside, " outside the eyes");
        CHECK(changed >= 200);
        CHECK(outside <= changed / 50);
    }
}
