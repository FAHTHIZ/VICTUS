// SPDX-License-Identifier: Apache-2.0
// Gamut Anatomy (ADR-0600): the template-deformation body generator.
#include "gamut/anatomy/anatomy.hpp"
#include "gamut/core/json.hpp"

#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

using namespace gamut;
using namespace gamut::anatomy;
using math::Vec3;

namespace {

float ymax(const Body& b) {
    float m = -1e9f;
    for (const Vec3& p : b.positions) m = std::max(m, p.y);
    return m;
}
float ymin(const Body& b) {
    float m = 1e9f;
    for (const Vec3& p : b.positions) m = std::min(m, p.y);
    return m;
}
bool torso_vertex(const Body& b, std::size_t v) {
    const std::string& n = b.joints[b.skin_joints[v][0]].name;
    return n == "Hips" || n == "Spine" || n == "Chest" || n.starts_with("UpperLeg") || n.starts_with("Shoulder");
}
// Widest |x| among torso and thigh vertices in a height band (fractions of the body height).
float half_width(const Body& b, float lo, float hi) {
    float w = 0;
    for (std::size_t v = 0; v < b.positions.size(); ++v) {
        const Vec3& p = b.positions[v];
        const float t = p.y / b.height_m;
        if (t >= lo && t <= hi && torso_vertex(b, v)) w = std::max(w, std::fabs(p.x));
    }
    return w;
}
float depth(const Body& b, float lo, float hi) {
    float z0 = 1e9f, z1 = -1e9f;
    for (const Vec3& p : b.positions) {
        const float t = p.y / b.height_m;
        if (t >= lo && t <= hi && std::fabs(p.x) < 0.12f * b.height_m) {
            z0 = std::min(z0, p.z);
            z1 = std::max(z1, p.z);
        }
    }
    return z1 - z0;
}
int joint(const Body& b, std::string_view name) {
    for (std::size_t i = 0; i < b.joints.size(); ++i)
        if (b.joints[i].name == name) return int(i);
    return -1;
}

} // namespace

TEST_CASE("Anatomy: the default body is valid, sized and skinned") {
    const Body b = generate(BodyParams{});
    CHECK(b.positions.size() == template_vertex_count());
    CHECK(b.positions.size() > 10000);
    CHECK(b.indices.size() % 3 == 0);
    CHECK(b.uvs.size() == b.positions.size());
    CHECK(b.joints.size() == 60);
    CHECK(b.sockets.size() == 8);
    for (const Socket& k : b.sockets) CHECK((k.name == "Socket.Root" ? k.parent < 0 : k.parent >= 0));
    CHECK(validate(b).empty());
    CHECK(std::fabs(ymin(b)) < 1e-5f);
    CHECK(ymax(b) == doctest::Approx(1.75f).epsilon(1e-4));
    CHECK(b.height_m == doctest::Approx(1.75f));
    for (const auto& w : b.skin_weights) CHECK(w[0] + w[1] + w[2] + w[3] == doctest::Approx(1.0f).epsilon(1e-4));
    for (const auto& n : b.normals) CHECK(std::sqrt(math::dot(n, n)) == doctest::Approx(1.0f).epsilon(1e-3));
    // The skeleton stands inside the body: Hips around the pelvis, Head near the top.
    const int hips = joint(b, "Hips"), head = joint(b, "Head");
    REQUIRE(hips >= 0);
    REQUIRE(head >= 0);
    CHECK(b.joints[std::size_t(hips)].world_position.y > 0.45f * b.height_m);
    CHECK(b.joints[std::size_t(hips)].world_position.y < 0.62f * b.height_m);
    CHECK(b.joints[std::size_t(head)].world_position.y > 0.82f * b.height_m);
}

TEST_CASE("Anatomy: generation is deterministic and shares one topology") {
    BodyParams p;
    p.muscle = 0.6f;
    p.waist = -0.4f;
    const Body a = generate(p), b = generate(p);
    REQUIRE(a.positions.size() == b.positions.size());
    CHECK(std::memcmp(a.positions.data(), b.positions.data(), a.positions.size() * sizeof(Vec3)) == 0);
    const Body c = generate(find_preset("heavy")->params);
    CHECK(c.indices == a.indices);
    CHECK(c.skin_joints == a.skin_joints);
}

TEST_CASE("Anatomy: height is exact for every preset and the presets are valid") {
    for (const Preset& pr : presets()) {
        INFO(std::string(pr.id));
        const Body b = generate(pr.params);
        CHECK(validate(b).empty());
        CHECK(ymax(b) - ymin(b) == doctest::Approx(pr.params.height_cm * 0.01f).epsilon(1e-4));
    }
}

TEST_CASE("Anatomy: sliders move the regions they name") {
    BodyParams base;
    const Body b0 = generate(base);
    auto with = [&](float BodyParams::* f, float v) {
        BodyParams p = base;
        p.*f = v;
        return generate(p);
    };
    // Hips widen the pelvis band; waist narrows the waist band; belly deepens the abdomen.
    CHECK(half_width(with(&BodyParams::hips, 1.0f), 0.47f, 0.53f) > half_width(b0, 0.47f, 0.53f) + 0.004f);
    CHECK(half_width(with(&BodyParams::waist, -1.0f), 0.60f, 0.63f) < half_width(b0, 0.60f, 0.63f) - 0.002f);
    CHECK(depth(with(&BodyParams::belly, 1.0f), 0.55f, 0.60f) > depth(b0, 0.55f, 0.60f) + 0.005f);
    // Fullness grows the thighs; leg length raises the hips (same total height).
    CHECK(half_width(with(&BodyParams::fullness, 1.0f), 0.35f, 0.42f) > half_width(b0, 0.35f, 0.42f) + 0.004f);
    const Body legs = with(&BodyParams::leg_length, 1.0f);
    CHECK(legs.joints[std::size_t(joint(legs, "Hips"))].world_position.y >
          b0.joints[std::size_t(joint(b0, "Hips"))].world_position.y + 0.01f);
    // Sex 0 vs 1: narrower shoulders relative to hips.
    BodyParams f = base;
    f.sex = 0;
    const Body bf = generate(f);
    CHECK(half_width(bf, 0.78f, 0.82f) / half_width(bf, 0.48f, 0.52f) <
          half_width(b0, 0.78f, 0.82f) / half_width(b0, 0.48f, 0.52f));
}

TEST_CASE("Anatomy: parameters round-trip as text") {
    BodyParams p = find_preset("athletic_female")->params;
    p.jaw = 0.25f;
    const ParseResult r = parse_params(write_params(p));
    CHECK(r.warnings.empty());
    for (const ParamInfo& i : parameters()) CHECK(r.params.*(i.field) == doctest::Approx(p.*(i.field)).epsilon(1e-3));
    const ParseResult q = parse_params("preset heroic\nwaist 0.5\nnot_a_slider 1\nheight_cm 400\n");
    CHECK(q.params.waist == doctest::Approx(0.5f));
    CHECK(q.params.muscle == doctest::Approx(find_preset("heroic")->params.muscle));
    CHECK(q.params.height_cm == doctest::Approx(220.0f));
    CHECK(q.warnings.size() == 2);
}

TEST_CASE("Anatomy: the GLB carries the skinned mesh, UVs and the joint names") {
    const Body b = generate(find_preset("average_female")->params);
    const std::vector<std::uint8_t> glb = write_glb(b, "Test", {}, {0.8f, 0.7f, 0.6f});
    REQUIRE(glb.size() > 20);
    CHECK(std::memcmp(glb.data(), "glTF", 4) == 0);
    std::uint32_t jl = 0;
    std::memcpy(&jl, glb.data() + 12, 4);
    const auto doc = json::parse(std::string_view(reinterpret_cast<const char*>(glb.data() + 20), jl));
    REQUIRE(doc);
    const json::Value& j = *doc;
    const json::Value* meshes = j.find("meshes");
    REQUIRE(meshes);
    const json::Value* attrs = (*meshes)[0].find("primitives") ? (*(*meshes)[0].find("primitives"))[0].find("attributes") : nullptr;
    REQUIRE(attrs);
    CHECK(attrs->find("TEXCOORD_0"));
    CHECK(attrs->find("JOINTS_0"));
    CHECK(attrs->find("WEIGHTS_0"));
    bool hips = false, body = false;
    for (const auto& n : j.find("nodes")->as_array()) {
        const json::Value* name = n.find("name");
        if (!name) continue;
        hips |= name->as_string() == "Hips";
        body |= name->as_string() == "Test_Body";
    }
    CHECK(hips);
    CHECK(body);
}

TEST_CASE("Anatomy: a body generates within the performance budget") {
    (void)generate(BodyParams{}); // template load
    const auto t0 = std::chrono::steady_clock::now();
    constexpr int kBodies = 20;
    for (int i = 0; i < kBodies; ++i) {
        BodyParams p;
        p.muscle = float(i) / kBodies;
        (void)generate(p);
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / kBodies;
    MESSAGE("anatomy: " << ms << " ms per body");
    // Debug and sanitizer builds are far slower; the budget guards against regressions in kind.
    CHECK(ms < 250.0);
}

TEST_CASE("Anatomy: tape measurements are plausible and follow the sliders") {
    const Measurements m = measure(generate(find_preset("average_male")->params));
    CHECK(m.height_cm == doctest::Approx(176.0f).epsilon(1e-3));
    // Adult ranges, wide enough to survive template tweaks but not a broken slicer.
    CHECK(m.chest_cm > 80.0f);
    CHECK(m.chest_cm < 120.0f);
    CHECK(m.waist_cm > 60.0f);
    CHECK(m.waist_cm < m.chest_cm);
    CHECK(m.hips_cm > 75.0f);
    CHECK(m.neck_cm > 20.0f);
    CHECK(m.neck_cm < 50.0f);
    CHECK(m.thigh_cm > 35.0f);
    CHECK(m.thigh_cm < m.hips_cm);
    CHECK(m.calf_cm < m.thigh_cm);
    CHECK(m.ankle_cm < m.calf_cm);
    CHECK(m.wrist_cm < m.upper_arm_cm);
    CHECK(m.inside_leg_cm > 70.0f);
    CHECK(m.inside_leg_cm < m.height_cm * 0.6f);

    BodyParams slim = find_preset("average_male")->params, wide = slim;
    slim.waist = -1.0f;
    wide.waist = 1.0f;
    CHECK(measure(generate(slim)).waist_cm + 5.0f < measure(generate(wide)).waist_cm);

    const std::string csv = measurements_csv(m);
    CHECK(csv.starts_with("measurement,cm\n"));
    CHECK(csv.find("\nwaist,") != std::string::npos);
    CHECK(std::count(csv.begin(), csv.end(), '\n') == int(m.rows().size()) + 1);
}
