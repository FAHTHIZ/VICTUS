// SPDX-License-Identifier: Apache-2.0
// 2D grid navigation (ADR-0440): walkability from static 2D colliders and tilemap shapes, A*
// with line-of-sight smoothing, rebuilds on change and NavAgent2D movement.
#include "victus/navigation/navigation.hpp"
#include "victus/physics/physics.hpp"

#include <doctest.h>

#include <cmath>

using namespace victus;
using namespace victus::navigation;
using physics::Collider2DComponent;
using scene::Scene;
using scene::Transform;

namespace {

Entity wall(Scene& s, math::Vec2 centre, math::Vec2 size) {
    const Entity e = s.create("Wall");
    s.world().get<Transform>(e)->position = {centre.x, centre.y, 0};
    Collider2DComponent c;
    c.size = size;
    s.world().add<Collider2DComponent>(e, c);
    return e;
}

float length(const std::vector<math::Vec2>& p) {
    float l = 0;
    for (std::size_t i = 1; i < p.size(); ++i) l += std::hypot(p[i].x - p[i - 1].x, p[i].y - p[i - 1].y);
    return l;
}

bool clear_path(const Grid2D& g, const std::vector<math::Vec2>& p) {
    for (std::size_t i = 1; i < p.size(); ++i)
        if (!g.line_of_sight(p[i - 1], p[i])) return false;
    return true;
}

} // namespace

TEST_CASE("nav2d: open space gives a straight path") {
    Scene s;
    Navigator2D nav;
    REQUIRE(nav.build(s).ok());
    std::vector<math::Vec2> path;
    REQUIRE(nav.find_path({-3, 0}, {3, 1}, path));
    CHECK(path.size() == 2);
    CHECK(path.back().x == doctest::Approx(3));
}

TEST_CASE("nav2d: paths go around a wall, stay clear and are near the shortest") {
    Scene s;
    wall(s, {0, 1}, {1, 10}); // x in [-0.5, 0.5], y in [-4, 6]
    Navigator2D nav;
    REQUIRE(nav.build(s).ok());
    REQUIRE(nav.grid());
    CHECK(nav.grid()->blocked_cells() > 0);
    CHECK(nav.grid()->blocked_at({0, 0}));
    CHECK(nav.grid()->blocked_at({0.6f, 0})); // inside agent_radius (0.3) of the wall
    CHECK_FALSE(nav.grid()->blocked_at({1.0f, 0}));
    std::vector<math::Vec2> path;
    bool partial = true;
    REQUIRE(nav.find_path({-3, 0}, {3, 0}, path, &partial));
    CHECK_FALSE(partial);
    CHECK(path.size() >= 3);
    CHECK(clear_path(*nav.grid(), path));
    // Around the inflated bottom corners (+-0.8, -4.3): 2 * hypot(2.2, 4.3) + 1.6 = 11.26.
    CHECK(length(path) == doctest::Approx(2 * std::hypot(2.2f, 4.3f) + 1.6f).epsilon(0.05));
    CHECK(path.front().x == doctest::Approx(-3));
    CHECK(path.back().x == doctest::Approx(3));
}

TEST_CASE("nav2d: an enclosed goal gives a partial path to the closest point") {
    Scene s;
    // A closed 4 x 4 room around (10, 0) made of four walls.
    wall(s, {10, 2}, {4.5f, 0.5f});
    wall(s, {10, -2}, {4.5f, 0.5f});
    wall(s, {8, 0}, {0.5f, 4.5f});
    wall(s, {12, 0}, {0.5f, 4.5f});
    Navigator2D nav;
    REQUIRE(nav.build(s).ok());
    std::vector<math::Vec2> path;
    bool partial = false;
    REQUIRE(nav.find_path({0, 0}, {10, 0}, path, &partial));
    CHECK(partial);
    // Ends just outside the room (beside a wall), as close to the goal as the walls allow.
    const math::Vec2 end = path.back();
    CHECK((end.x < 7.5f || end.x > 12.5f || std::fabs(end.y) > 2.5f));
    CHECK(std::hypot(end.x - 10, end.y) < 3.0f);
    CHECK(clear_path(*nav.grid(), path));
}

TEST_CASE("nav2d: tilemap shapes (boxes, loops with holes) block; one-way boxes do not") {
    Scene s;
    const Entity tm = s.create("Tilemap");
    physics::StaticShapes2DComponent shapes;
    shapes.boxes.push_back({{-1, -1}, {1, 1}, false});
    shapes.boxes.push_back({{4, -1}, {6, 1}, true});
    // A ring: outer square 20..30 counter-clockwise, hole 22..28 clockwise.
    shapes.loops.push_back({{20, -5}, {30, -5}, {30, 5}, {20, 5}});
    shapes.loops.push_back({{22, -3}, {22, 3}, {28, 3}, {28, -3}});
    s.world().add<physics::StaticShapes2DComponent>(tm, shapes);
    Navigator2D nav;
    REQUIRE(nav.build(s).ok());
    const Grid2D& g = *nav.grid();
    CHECK(g.blocked_at({0, 0}));
    CHECK_FALSE(g.blocked_at({5, 0}));
    CHECK(g.blocked_at({21, 0}));
    CHECK_FALSE(g.blocked_at({25, 0})); // the hole is walkable
    std::vector<math::Vec2> path;
    bool partial = false;
    REQUIRE(nav.find_path({15, 0}, {25, 0}, path, &partial));
    CHECK(partial); // the hole has no way in
}

TEST_CASE("nav2d: blocked start or goal snaps to the nearest free cell; too large areas fail") {
    Scene s;
    wall(s, {0, 0}, {2, 2});
    Navigator2D nav;
    REQUIRE(nav.build(s).ok());
    std::vector<math::Vec2> path;
    REQUIRE(nav.find_path({0, 0}, {5, 0}, path));
    CHECK(path.size() >= 2);
    CHECK_FALSE(nav.grid()->blocked_at(path[1]));

    Scene big;
    const Entity g = big.create("Grid");
    NavGrid2DComponent settings;
    settings.cell_size = 0.01f;
    settings.bounds_min = {-500, -500};
    settings.bounds_max = {500, 500};
    big.world().add<NavGrid2DComponent>(g, settings);
    Navigator2D huge;
    const Status st = huge.build(big);
    CHECK_FALSE(st.ok());
    CHECK_FALSE(huge.valid());
}

TEST_CASE("nav2d: agents walk around walls; the grid rebuilds when a wall appears") {
    Scene s;
    wall(s, {0, 1}, {1, 10});
    const Entity npc = s.create("Npc");
    s.world().get<Transform>(npc)->position = {-3, 0, 0};
    NavAgent2DComponent a;
    a.speed = 4;
    s.world().add<NavAgent2DComponent>(npc, a);
    NavigationSystem nav;
    gameplay::Simulation sim;
    add_navigation_systems(sim, nav);
    sim.tick(s, 1.0f / 60.0f);
    CHECK(nav.nav2d().stats().builds == 1);
    REQUIRE(nav.nav2d().set_destination(s, npc, {3, 0}));
    float closest_to_wall = 1e9f;
    int frames = 0;
    for (; frames < 60 * 10 && !nav.nav2d().agent_state(npc).reached; ++frames) {
        sim.tick(s, 1.0f / 60.0f);
        const math::Vec3 p = s.world().get<Transform>(npc)->position;
        if (p.y > -4 && p.y < 6) closest_to_wall = std::min(closest_to_wall, std::fabs(p.x) - 0.5f);
    }
    CHECK(nav.nav2d().agent_state(npc).reached);
    const math::Vec3 p = s.world().get<Transform>(npc)->position;
    CHECK(std::hypot(p.x - 3, p.y) < 0.1f);
    CHECK(closest_to_wall > 0.15f); // never walked through the wall
    // Arrived: no further movement.
    for (int i = 0; i < 10; ++i) sim.tick(s, 1.0f / 60.0f);
    CHECK(std::hypot(s.world().get<Transform>(npc)->position.x - p.x, s.world().get<Transform>(npc)->position.y - p.y) < 1e-4f);

    // A new wall: the change check rebuilds the grid and paths bend around it.
    wall(s, {6, 0}, {1, 6});
    for (int i = 0; i < 30; ++i) sim.tick(s, 1.0f / 60.0f);
    CHECK(nav.nav2d().stats().builds == 2);
    std::vector<math::Vec2> path;
    REQUIRE(nav.nav2d().find_path({3, 0}, {9, 0}, path));
    CHECK(path.size() >= 3);
    for (int i = 0; i < 30; ++i) sim.tick(s, 1.0f / 60.0f);
    CHECK(nav.nav2d().stats().builds == 2); // no change, no rebuild
}

TEST_CASE("nav2d: top-down CharacterController2D agents walk through the character mover") {
    auto world = physics::PhysicsWorld::create({});
    REQUIRE(world.ok());
    Scene s;
    wall(s, {0, 1}, {1, 10});
    const Entity npc = s.create("Npc");
    s.world().get<Transform>(npc)->position = {-3, 0, 0};
    physics::CharacterController2DComponent cc;
    cc.top_down = true;
    cc.size = {0.4f, 0.4f};
    s.world().add<physics::CharacterController2DComponent>(npc, cc);
    s.world().add<NavAgent2DComponent>(npc, NavAgent2DComponent{});
    NavigationSystem nav;
    gameplay::Simulation sim;
    physics::add_physics_systems(sim, *world.value());
    add_navigation_systems(sim, nav);
    sim.tick(s, 1.0f / 60.0f);
    REQUIRE(nav.nav2d().set_destination(s, npc, {3, 0}));
    for (int f = 0; f < 60 * 15 && !nav.nav2d().agent_state(npc).reached; ++f) sim.tick(s, 1.0f / 60.0f);
    CHECK(nav.nav2d().agent_state(npc).reached);
    const math::Vec3 p = s.world().get<Transform>(npc)->position;
    CHECK(std::hypot(p.x - 3, p.y) < 0.2f);
}
