// SPDX-License-Identifier: Apache-2.0
// Splines and spline followers (ADR-0596, audit T5).
#include "gamut/gameplay/gameplay.hpp"
#include "gamut/gameplay/spline.hpp"
#include "gamut/scene/reflect.hpp"

#include <doctest.h>

#include <cmath>

using namespace gamut;
using namespace gamut::gameplay;

namespace {
constexpr float kPi = 3.14159265358979f;

SplineComponent circle(int n, float r) {
    SplineComponent s;
    s.points.clear();
    for (int i = 0; i < n; ++i) {
        const float a = 2 * kPi * static_cast<float>(i) / static_cast<float>(n);
        s.points.push_back({r * std::cos(a), 0, r * std::sin(a)});
    }
    s.closed = true;
    return s;
}
} // namespace

TEST_CASE("spline: Catmull-Rom passes through every point and joins segments smoothly") {
    SplineComponent s;
    s.points = {{0, 0, 0}, {4, 0, 0}, {5, 0, -6}, {12, 1, -6}};
    REQUIRE(spline_segments(s) == 3);
    for (std::size_t i = 0; i < s.points.size(); ++i) {
        const math::Vec3 p = spline_point(s, static_cast<float>(i));
        CHECK(math::length(p - s.points[i]) < 1e-4f);
    }
    // C1 at the inner joints: the direction just before and after a point agrees.
    for (const float u : {1.0f, 2.0f}) {
        const math::Vec3 before = math::normalize(spline_point(s, u) - spline_point(s, u - 1e-3f));
        const math::Vec3 after = math::normalize(spline_point(s, u + 1e-3f) - spline_point(s, u));
        CHECK(math::dot(before, after) > 0.995f);
    }
    // Duplicate and non-finite points are ignored rather than breaking the curve.
    SplineComponent d = s;
    d.points.insert(d.points.begin() + 1, d.points[1]);
    d.points.push_back({NAN, 0, 0});
    CHECK(spline_segments(d) == 3);
    CHECK(math::length(spline_point(d, 1.5f) - spline_point(s, 1.5f)) < 1e-4f);
    // Linear joins with straight lines.
    s.type = SplineType::Linear;
    CHECK(math::length(spline_point(s, 0.5f) - math::Vec3{2, 0, 0}) < 1e-5f);
}

TEST_CASE("spline: path length, sampling by distance and closest point") {
    // A closed 32-point circle of radius 10 is very close to a true circle.
    const SplineComponent c = circle(32, 10.0f);
    REQUIRE(spline_segments(c) == 32);
    const SplinePath path = build_spline_path(c, math::Mat4::identity());
    REQUIRE_FALSE(path.empty());
    CHECK(path.closed);
    CHECK(path.length() == doctest::Approx(2 * kPi * 10).epsilon(0.002));
    // Every sample lies on the circle with a tangent perpendicular to the radius.
    for (float d = 0; d < path.length(); d += 3.7f) {
        const SplineSample sm = sample_spline(path, d);
        CHECK(math::length(sm.position) == doctest::Approx(10.0f).epsilon(0.003));
        CHECK(std::abs(math::dot(math::normalize(sm.position), sm.tangent)) < 0.02f);
        CHECK(math::length(sm.tangent) == doctest::Approx(1.0f));
        CHECK(std::abs(math::dot(sm.right, sm.tangent)) < 1e-4f);
        CHECK(sm.up.y > 0.99f);
    }
    // Closed paths wrap; distances beyond either end come back round.
    CHECK(math::length(sample_spline(path, path.length() + 1.0f).position - sample_spline(path, 1.0f).position) < 1e-3f);
    CHECK(math::length(sample_spline(path, -1.0f).position - sample_spline(path, path.length() - 1.0f).position) < 1e-3f);
    // Closest point: from outside the circle, along the same radius.
    const SplineSample near = closest_on_spline(path, {0, 3, 25});
    CHECK(near.position.z == doctest::Approx(10.0f).epsilon(0.003));
    CHECK(std::abs(near.position.x) < 0.05f);
    CHECK(near.distance == doctest::Approx(path.length() / 4).epsilon(0.003));

    // Open paths clamp, and the world matrix moves, turns and scales them.
    SplineComponent line;
    line.points = {{0, 0, 0}, {0, 0, -10}};
    line.type = SplineType::Linear;
    const math::Mat4 m = math::Mat4::trs({5, 0, 0}, math::Quat::axis_angle({0, 1, 0}, kPi / 2), {2, 2, 2});
    const SplinePath lp = build_spline_path(line, m);
    CHECK(lp.length() == doctest::Approx(20.0f));
    CHECK(math::length(sample_spline(lp, 50).position - m.transform_point({0, 0, -10})) < 1e-4f);
    CHECK(math::length(sample_spline(lp, -5).position - math::Vec3{5, 0, 0}) < 1e-4f);
    CHECK(sample_spline(lp, 5).tangent.x == doctest::Approx(-1.0f)); // -Z turned 90 degrees about Y
}

TEST_CASE("spline: rotation faces -Z along the tangent and keeps up") {
    for (const math::Vec3 t : {math::Vec3{0, 0, -1}, math::Vec3{1, 0, 0}, math::Vec3{0.3f, 0.2f, 0.9f}, math::Vec3{0, 1, 0}}) {
        const math::Quat q = spline_rotation(t);
        CHECK(math::length(q.rotate({0, 0, -1}) - math::normalize(t)) < 1e-4f);
        if (std::abs(t.y) < 0.9f) CHECK(q.rotate({0, 1, 0}).y > 0);
    }
    const math::Quat id = spline_rotation({0, 0, -1});
    CHECK(std::abs(id.w) == doctest::Approx(1.0f));
}

TEST_CASE("spline follower: moves at its speed, loops, clamps and ping-pongs, and serializes") {
    register_components();
    scene::Scene s;
    const scene::Entity track = s.create("Track");
    auto& sc = s.world().add<SplineComponent>(track);
    sc.points = {{0, 0, 0}, {0, 0, -10}, {10, 0, -10}};
    sc.type = SplineType::Linear;
    s.world().get<scene::Transform>(track)->position = {0, 2, 0};
    const scene::Entity cart = s.create("Cart");
    {
        auto& f0 = s.world().add<SplineFollowerComponent>(cart);
        f0.spline = s.uuid(track);
        f0.speed = 4.0f;
        f0.offset = {0, 0.5f, 0};
    }
    // Looked up each time: components move in memory when the entity gains others.
    const auto follower = [&]() -> SplineFollowerComponent& { return *s.world().get<SplineFollowerComponent>(cart); };

    Simulation sim;
    add_builtin_systems(sim);
    const auto step = [&](int frames) {
        for (int i = 0; i < frames; ++i) sim.tick(s, 0.25f);
    };
    step(1); // 1 m along the first leg
    auto pos = [&] { return s.world().get<scene::Transform>(cart)->position; };
    CHECK(math::length(pos() - math::Vec3{0, 2.5f, -1}) < 1e-4f);
    CHECK(math::length(s.world().get<scene::Transform>(cart)->rotation.rotate({0, 0, -1}) - math::Vec3{0, 0, -1}) < 1e-4f);
    step(12); // 13 m: 3 m into the second leg, facing +X
    CHECK(math::length(pos() - math::Vec3{3, 2.5f, -10}) < 1e-4f);
    CHECK(s.world().get<scene::Transform>(cart)->rotation.rotate({0, 0, -1}).x == doctest::Approx(1.0f));
    step(8); // 21 m on a 20 m open path: loops to 1 m
    CHECK(follower().distance == doctest::Approx(1.0f));

    follower().mode = SplineFollowMode::Clamp;
    follower().distance = 18;
    step(4);
    CHECK(follower().distance == doctest::Approx(20.0f));
    CHECK(follower().finished);
    CHECK(math::length(pos() - math::Vec3{10, 2.5f, -10}) < 1e-4f);

    follower().mode = SplineFollowMode::PingPong;
    follower().finished = false;
    follower().distance = 19;
    step(1); // 19 + 1 = 20, then 0 back
    step(1); // turned round: 19
    CHECK(follower().distance == doctest::Approx(19.0f));
    CHECK(follower().direction == doctest::Approx(-1.0f));
    CHECK(s.world().get<scene::Transform>(cart)->rotation.rotate({0, 0, -1}).x == doctest::Approx(-1.0f)); // faces back

    // Under a moved parent the follower still lands on the world-space curve.
    const scene::Entity rig = s.create("Rig");
    s.world().get<scene::Transform>(rig)->position = {100, 0, 0};
    s.set_parent(cart, rig);
    follower().playing = false;
    follower().distance = 5;
    step(1);
    s.update_transforms();
    const math::Vec3 world = s.world_matrix(cart).transform_point({0, 0, 0});
    CHECK(math::length(world - math::Vec3{0, 2.5f, -5}) < 1e-3f);

    // Round trip through the serializer registry.
    const json::Value saved = s.save();
    scene::Scene t;
    REQUIRE(t.load(saved).ok());
    const scene::Entity cart2 = t.find_by_name("Cart");
    const scene::Entity track2 = t.find_by_name("Track");
    REQUIRE(t.world().has<SplineFollowerComponent>(cart2));
    REQUIRE(t.world().has<SplineComponent>(track2));
    CHECK(t.world().get<SplineFollowerComponent>(cart2)->spline == s.uuid(track));
    CHECK(t.world().get<SplineFollowerComponent>(cart2)->mode == SplineFollowMode::PingPong);
    CHECK(t.world().get<SplineComponent>(track2)->points.size() == 3);
    CHECK(t.world().get<SplineComponent>(track2)->type == SplineType::Linear);
}
