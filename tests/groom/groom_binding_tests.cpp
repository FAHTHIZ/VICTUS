// SPDX-License-Identifier: Apache-2.0
// Gamut MIMIC Groom skin binding (ADR-0974).
#include "gamut/groom/binding.hpp"
#include "gamut/groom/simulation.hpp"

#include <doctest.h>

#include <cmath>

using namespace gamut;
using namespace gamut::groom;
using math::Quat;
using math::Vec3;

namespace {

constexpr float kPi = 3.14159265358979f;

// A unit-ish sphere "head" with a scalp mask on the upper half.
Surface sphere_head(float r = 0.1f) {
    Surface s;
    const int rings = 24, sectors = 36;
    for (int i = 0; i <= rings; ++i) {
        const float th = kPi * static_cast<float>(i) / static_cast<float>(rings);
        for (int j = 0; j <= sectors; ++j) {
            const float ph = 2 * kPi * static_cast<float>(j) / static_cast<float>(sectors);
            const Vec3 n{std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph)};
            s.positions.push_back(n * r);
            s.normals.push_back(n);
            s.mask.push_back(n.y > 0.2f ? 1.0f : 0.0f);
        }
    }
    for (int i = 0; i < rings; ++i)
        for (int j = 0; j < sectors; ++j) {
            const auto a = static_cast<std::uint32_t>(i * (sectors + 1) + j), b = a + static_cast<std::uint32_t>(sectors + 1);
            if (i != 0) s.indices.insert(s.indices.end(), {a, b, a + 1});
            if (i + 1 != rings) s.indices.insert(s.indices.end(), {a + 1, b, b + 1});
        }
    return s;
}

Layer grow(const Surface& s, float length = 0.08f) {
    Style st = region_style(Region::Scalp);
    st.length = length;
    st.max_strands = 2000;
    auto l = grow_layer(s, Region::Scalp, st, 11);
    REQUIRE(l.ok());
    return std::move(*l);
}

float max_diff(const std::vector<Vec3>& a, const std::vector<Vec3>& b) {
    REQUIRE(a.size() == b.size());
    float m = 0;
    for (std::size_t i = 0; i < a.size(); ++i) m = std::max(m, math::length(a[i] - b[i]));
    return m;
}

} // namespace

TEST_CASE("select_surface keeps the triangles above the weight threshold and maps vertices back") {
    // Two quads side by side (four triangles); weight the right-hand one.
    const std::vector<Vec3> pos{{0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {0, 1, 0}, {1, 1, 0}, {2, 1, 0}};
    const std::vector<std::uint32_t> idx{0, 1, 4, 0, 4, 3, 1, 2, 5, 1, 5, 4};
    const std::vector<float> w{0, 1, 1, 0, 1, 1};
    auto sel = select_surface(pos, {}, idx, w, 0.5f);
    REQUIRE(sel.ok());
    CHECK(sel->surface.indices.size() == 6);
    CHECK(sel->surface.positions.size() == 4);
    for (std::size_t i = 0; i < sel->surface.positions.size(); ++i)
        CHECK(math::length(sel->surface.positions[i] - pos[sel->source_vertices[i]]) == 0.0f);
    // No weights keeps everything; an impossible threshold is an error, as is a bad index.
    CHECK(select_surface(pos, {}, idx, {}, 0.5f)->surface.indices.size() == idx.size());
    CHECK_FALSE(select_surface(pos, {}, idx, w, 2.0f).ok());
    const std::vector<std::uint32_t> bad{0, 1, 9};
    CHECK_FALSE(select_surface(pos, {}, bad, {}, 0.0f).ok());
}

TEST_CASE("a bound groom on an unmoved surface reproduces its rest guides") {
    const Surface s = sphere_head();
    const Layer layer = grow(s);
    auto b = bind_layer(layer, s);
    REQUIRE(b.ok());
    CHECK(b->size() == layer.guides.size());
    CHECK_FALSE(b->vertices.empty());
    std::vector<Attachment> roots;
    bound_roots(*b, s.positions, 1.0f, roots);
    std::vector<Vec3> placed;
    place_guides(layer, roots, placed);
    CHECK(max_diff(placed, guide_points(layer)) < 1e-5f);
}

TEST_CASE("bound guides follow a rigid motion of the surface exactly") {
    const Surface s = sphere_head();
    const Layer layer = grow(s);
    auto b = bind_layer(layer, s);
    REQUIRE(b.ok());
    const Quat q = Quat::axis_angle({0.3f, 1, 0.2f}, 1.1f);
    const Vec3 t{0.4f, 1.6f, -0.2f};
    const float scale = 1.5f;
    std::vector<Vec3> moved;
    for (const Vec3 p : s.positions) moved.push_back(t + q.rotate(p * scale));
    std::vector<Attachment> roots;
    bound_roots(*b, moved, scale, roots);
    std::vector<Vec3> placed, expected;
    place_guides(layer, roots, placed);
    for (const Vec3 p : guide_points(layer)) expected.push_back(t + q.rotate(p * scale));
    CHECK(max_diff(placed, expected) < 1e-4f);
}

TEST_CASE("bound guides follow local skin deformation, not one head transform") {
    const Surface s = sphere_head();
    const Layer layer = grow(s);
    auto b = bind_layer(layer, s);
    REQUIRE(b.ok());
    // Push the right half of the scalp out by 2 cm (smoothly, so no triangle tears).
    std::vector<Vec3> moved = s.positions;
    for (Vec3& p : moved) {
        const float w = std::clamp((p.x - 0.01f) / 0.02f, 0.0f, 1.0f);
        p = p + Vec3{0.02f * w, 0, 0};
    }
    std::vector<Attachment> roots;
    bound_roots(*b, moved, 1.0f, roots);
    int left = 0, right = 0;
    for (std::size_t g = 0; g < layer.guides.size(); ++g) {
        const Vec3 rest = layer.guides[g].points[0];
        const Vec3 now = roots[g].position + roots[g].rotation.rotate(rest);
        if (rest.x < -0.03f) {
            CHECK(math::length(now - rest) < 1e-5f);
            ++left;
        } else if (rest.x > 0.05f) {
            CHECK(std::abs((now.x - rest.x) - 0.02f) < 1e-4f);
            ++right;
        }
    }
    CHECK(left > 10);
    CHECK(right > 10);
}

TEST_CASE("guides whose triangle is stale are rebound to the nearest triangle") {
    const Surface s = sphere_head();
    Layer layer = grow(s);
    for (Guide& g : layer.guides) g.triangle = 1u << 30; // out of range
    auto b = bind_layer(layer, s);
    REQUIRE(b.ok());
    std::vector<Attachment> roots;
    bound_roots(*b, s.positions, 1.0f, roots);
    std::vector<Vec3> placed;
    place_guides(layer, roots, placed);
    CHECK(max_diff(placed, guide_points(layer)) < 1e-5f);
    Surface empty;
    CHECK_FALSE(bind_layer(layer, empty).ok());
}

TEST_CASE("the guide simulation follows per-guide root attachments") {
    const Surface s = sphere_head();
    const Layer layer = grow(s, 0.12f);
    auto b = bind_layer(layer, s);
    REQUIRE(b.ok());
    std::vector<Attachment> roots;
    bound_roots(*b, s.positions, 1.0f, roots);
    GuideSim sim;
    sim.reset(layer, roots);
    // Kinematic: positions are exactly the placed rest guides under a deformation.
    std::vector<Vec3> moved = s.positions;
    for (Vec3& p : moved) p = p + Vec3{0, 0.01f * std::max(p.x, 0.0f) / 0.1f, 0};
    bound_roots(*b, moved, 1.0f, roots);
    SimSettings kin;
    kin.kinematic = true;
    sim.step(1.0f / 60.0f, roots, kin);
    std::vector<Vec3> placed;
    place_guides(layer, roots, placed);
    const std::vector<Vec3> got(sim.positions().begin(), sim.positions().end());
    CHECK(max_diff(got, placed) < 1e-6f);
    // Dynamic: roots stay pinned to the skin and segment lengths hold while the head turns.
    SimSettings dyn;
    const Sphere collider{{0, 0, 0}, 0.097f};
    for (int f = 0; f < 90; ++f) {
        const Quat q = Quat::axis_angle({0, 1, 0}, 0.8f * std::sin(static_cast<float>(f) * 0.1f));
        std::vector<Vec3> turned;
        for (const Vec3 p : moved) turned.push_back(q.rotate(p));
        bound_roots(*b, turned, 1.0f, roots);
        const Sphere c{q.rotate(collider.centre), collider.radius};
        sim.step(1.0f / 60.0f, roots, dyn, std::span(&c, 1));
    }
    CHECK_FALSE(sim.stats().reset);
    CHECK(sim.stats().max_stretch < 0.02f);
    const auto pos = sim.positions();
    for (std::size_t g = 0; g < layer.guides.size(); ++g) {
        const Vec3 rest = layer.guides[g].points[0];
        const Vec3 want = roots[g].position + roots[g].rotation.rotate(rest);
        CHECK(math::length(pos[g * sim.points_per_guide()] - want) < 1e-5f);
    }
    // A mismatched attachment count is ignored rather than read out of bounds.
    std::vector<Attachment> two(2);
    if (layer.guides.size() != 2) sim.step(1.0f / 60.0f, two, dyn);
}
