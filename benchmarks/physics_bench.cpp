// SPDX-License-Identifier: Apache-2.0
// Physics benchmarks: one fixed 1/60 s step (sync + simulate + transform write-back) for piles of
// dynamic bodies resting on a static ground, in 3D (Jolt) and 2D (Box2D). The piles are settled
// before measuring. "_sleeping" measures a settled pile (bodies asleep: sync + broad phase only);
// "_awake" applies a tiny vertical impulse to every body before each step so the full solver runs
// on every contact (the impulse calls are included in the time).
#include "bench_harness.hpp"

#include "gamut/core/jobs.hpp"
#include "gamut/physics/physics.hpp"

#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace gamut;

namespace {

void build_3d(scene::Scene& s, int side) {
    const auto ground = s.create("ground");
    s.world().add<physics::RigidBodyComponent>(ground).type = physics::BodyType::Static;
    s.world().add<physics::ColliderComponent>(ground).size = {400, 1, 400};
    s.world().get<scene::Transform>(ground)->position = {0, -0.5f, 0};
    for (int y = 0; y < 4; ++y)
        for (int z = 0; z < side; ++z)
            for (int x = 0; x < side; ++x) {
                const auto e = s.create("box");
                s.world().get<scene::Transform>(e)->position = {static_cast<float>(x) * 1.1f, 0.5f + static_cast<float>(y) * 1.05f,
                                                                static_cast<float>(z) * 1.1f};
                s.world().add<physics::RigidBodyComponent>(e);
                s.world().add<physics::ColliderComponent>(e);
            }
}

void build_2d(scene::Scene& s, int columns) {
    const auto ground = s.create("ground");
    s.world().add<physics::RigidBody2DComponent>(ground).type = physics::BodyType::Static;
    s.world().add<physics::Collider2DComponent>(ground).size = {4000, 1};
    s.world().get<scene::Transform>(ground)->position = {0, -0.5f, 0};
    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < columns; ++x) {
            const auto e = s.create("box");
            s.world().get<scene::Transform>(e)->position = {static_cast<float>(x) * 1.1f, 0.5f + static_cast<float>(y) * 1.02f, 0};
            s.world().add<physics::RigidBody2DComponent>(e);
            s.world().add<physics::Collider2DComponent>(e);
        }
}

template <class C>
std::vector<scene::Entity> entities_with(scene::Scene& s) {
    std::vector<scene::Entity> out;
    s.world().each<C>([&](scene::Entity e, C& rb) {
        if (rb.type == physics::BodyType::Dynamic) out.push_back(e);
    });
    return out;
}

} // namespace

int main(int argc, char** argv) {
    bench::Harness h(bench::parse_options(argc, argv));
    physics::register_components();
    jobs::JobSystem workers(0);
    constexpr float kDt = 1.0f / 60.0f;
    for (const bool threaded : {false, true}) {
        const std::string suffix = threaded ? "_jobs" : "_1thread";
        for (const int side : {16, 32}) { // 4 layers: 1 024 / 4 096 bodies
            scene::Scene s;
            build_3d(s, side);
            physics::PhysicsSettings settings;
            if (threaded) settings.jobs = &workers;
            auto w = physics::PhysicsWorld::create(settings);
            if (!w) return 1;
            for (int i = 0; i < 120; ++i) (*w)->step(s, kDt);
            const int n = side * side * 4;
            const auto bodies = entities_with<physics::RigidBodyComponent>(s);
            h.run("physics3d/step_" + std::to_string(n) + "_boxes_sleeping" + suffix, static_cast<std::size_t>(n),
                  [&] { (*w)->step(s, kDt); });
            const std::string awake3d = "physics3d/step_" + std::to_string(n) + "_boxes_awake" + suffix;
            h.run(awake3d, static_cast<std::size_t>(n), [&] {
                for (const auto e : bodies) (*w)->add_impulse(e, {0, 1e-3f, 0});
                (*w)->step(s, kDt);
            });
            // The awake case must be awake (checked only when it ran, so --filter can pick one case).
            if (h.selected(awake3d) && (*w)->stats().active_3d < static_cast<std::uint32_t>(n) / 2) return 2;
        }
        for (const int columns : {100, 400}) { // 10 rows: 1 000 / 4 000 bodies
            scene::Scene s;
            build_2d(s, columns);
            physics::PhysicsSettings settings;
            if (threaded) settings.jobs = &workers;
            auto w = physics::PhysicsWorld::create(settings);
            if (!w) return 1;
            for (int i = 0; i < 120; ++i) (*w)->step(s, kDt);
            const int n = columns * 10;
            const auto bodies = entities_with<physics::RigidBody2DComponent>(s);
            h.run("physics2d/step_" + std::to_string(n) + "_boxes_sleeping" + suffix, static_cast<std::size_t>(n),
                  [&] { (*w)->step(s, kDt); });
            const std::string awake2d = "physics2d/step_" + std::to_string(n) + "_boxes_awake" + suffix;
            h.run(awake2d, static_cast<std::size_t>(n), [&] {
                for (const auto e : bodies) (*w)->add_impulse(e, {0, 1e-3f, 0});
                (*w)->step(s, kDt);
            });
            if (h.selected(awake2d) && (*w)->stats().awake_2d < static_cast<std::uint32_t>(n) / 2) return 2;
        }
    }
    {
        scene::Scene s;
        build_3d(s, 32);
        auto w = physics::PhysicsWorld::create();
        if (!w) return 1;
        (*w)->sync(s, kDt);
        float x = 0;
        h.run("physics3d/raycast_down_4096_boxes", 1000, [&] {
            for (int i = 0; i < 1000; ++i) {
                x = static_cast<float>(i % 32) * 1.1f;
                auto hit = (*w)->raycast({x, 20, 5.5f}, {0, -1, 0}, 50);
                bench::do_not_optimize(hit);
            }
        });
    }
    // Characters: N CharacterControllers walking in circles on a ground with a field of static
    // pillars (one fixed step each; includes ground detection, stairs/stick-to-floor sweeps).
    for (const int n : {64, 256}) {
        scene::Scene s;
        const auto ground = s.create("ground");
        s.world().add<physics::ColliderComponent>(ground).size = {400, 1, 400};
        s.world().get<scene::Transform>(ground)->position = {0, -0.5f, 0};
        for (int i = 0; i < 256; ++i) {
            const auto p = s.create("pillar");
            s.world().get<scene::Transform>(p)->position = {static_cast<float>(i % 16) * 4.0f, 1, static_cast<float>(i / 16) * 4.0f};
            s.world().add<physics::ColliderComponent>(p).size = {0.5f, 2, 0.5f};
        }
        std::vector<scene::Entity> chars;
        for (int i = 0; i < n; ++i) {
            const auto c = s.create("character");
            s.world().get<scene::Transform>(c)->position = {2.0f + static_cast<float>(i % 16) * 4.0f, 0,
                                                            2.0f + static_cast<float>(i / 16) * 4.0f};
            s.world().add<physics::CharacterControllerComponent>(c);
            chars.push_back(c);
        }
        auto w = physics::PhysicsWorld::create();
        if (!w) return 1;
        for (int i = 0; i < 30; ++i) (*w)->step(s, kDt);
        int frame = 0;
        h.run("physics3d/step_" + std::to_string(n) + "_characters", static_cast<std::size_t>(n), [&] {
            const float a = static_cast<float>(frame++) * 0.05f;
            for (std::size_t i = 0; i < chars.size(); ++i)
                (*w)->move_character(chars[i], {3.0f * std::cos(a + static_cast<float>(i)), 0, 3.0f * std::sin(a + static_cast<float>(i))});
            (*w)->step(s, kDt);
        });
        int grounded = 0;
        for (const auto c : chars) grounded += (*w)->character_state(c).grounded ? 1 : 0;
        if (grounded < n * 9 / 10) return 3; // the benchmark must measure walking, not falling
    }
    // 2D characters: N CharacterController2Ds running back and forth on a ground under a row of
    // one-way platforms (one fixed step each; includes the mover's plane solve, casts and ground probe).
    for (const int n : {64, 256}) {
        scene::Scene s;
        const auto ground = s.create("ground");
        s.world().add<physics::Collider2DComponent>(ground).size = {2000, 1};
        s.world().get<scene::Transform>(ground)->position = {0, -0.5f, 0};
        for (int i = 0; i < 128; ++i) {
            const auto p = s.create("ledge");
            s.world().get<scene::Transform>(p)->position = {static_cast<float>(i) * 4.0f, 2.0f, 0};
            auto& c = s.world().add<physics::Collider2DComponent>(p);
            c.size = {2.5f, 0.3f};
            c.one_way = true;
        }
        std::vector<scene::Entity> chars;
        for (int i = 0; i < n; ++i) {
            const auto c = s.create("character");
            s.world().get<scene::Transform>(c)->position = {static_cast<float>(i) * 2.0f, 0.55f, 0};
            s.world().add<physics::CharacterController2DComponent>(c);
            chars.push_back(c);
        }
        auto w = physics::PhysicsWorld::create();
        if (!w) return 1;
        for (int i = 0; i < 30; ++i) (*w)->step(s, kDt);
        int frame = 0;
        h.run("physics2d/step_" + std::to_string(n) + "_characters", static_cast<std::size_t>(n), [&] {
            const float a = static_cast<float>(frame++) * 0.05f;
            for (std::size_t i = 0; i < chars.size(); ++i)
                (*w)->move_character(chars[i], {4.0f * std::sin(a + static_cast<float>(i)), 0, 0});
            (*w)->step(s, kDt);
        });
        int grounded = 0;
        for (const auto c : chars) grounded += (*w)->character_state(c).grounded ? 1 : 0;
        if (grounded < n * 9 / 10) return 3;
    }
    // 2D joints: chains of 20 revolute-jointed links hanging from the world and swinging
    // (one fixed step; every link stays awake because the chains start horizontal).
    for (const int chains : {10, 50}) {
        scene::Scene s;
        for (int c = 0; c < chains; ++c) {
            Uuid prev{};  // nil
            for (int i = 0; i < 20; ++i) {
                const auto e = s.create("link");
                s.world().get<scene::Transform>(e)->position = {static_cast<float>(c) * 30.0f + static_cast<float>(i) * 0.5f + 0.25f, 0, 0};
                s.world().add<physics::RigidBody2DComponent>(e);
                auto& col = s.world().add<physics::Collider2DComponent>(e);
                col.size = {0.5f, 0.1f};
                auto& j = s.world().add<physics::Joint2DComponent>(e);
                j.type = physics::Joint2DComponent::Type::Revolute;
                j.anchor = {-0.25f, 0};
                j.connected = prev; // nil: the first link hangs from the world
                prev = s.uuid(e);
            }
        }
        auto w = physics::PhysicsWorld::create();
        if (!w) return 1;
        (*w)->step(s, kDt);
        if ((*w)->stats().joints_2d != static_cast<std::uint32_t>(chains * 20)) return 4;
        const int links = chains * 20;
        h.run("physics2d/step_" + std::to_string(links) + "_chain_links", static_cast<std::size_t>(links), [&] { (*w)->step(s, kDt); });
    }
    return 0;
}
