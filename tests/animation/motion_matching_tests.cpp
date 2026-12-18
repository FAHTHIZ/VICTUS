// SPDX-License-Identifier: Apache-2.0
// Motion matching (ADR-0366): pose database, pruned search, trajectory prediction and the
// animator runtime on a synthetic in-place biped.
#include "victus/animation/animation.hpp"
#include "victus/animation/motion_matching.hpp"
#include "victus/scene/scene.hpp"

#include <doctest.h>

#include <cmath>
#include <random>
#include <vector>

using namespace victus;
using namespace victus::animation;
using math::Quat;
using math::Vec3;
using scene::Entity;
using scene::Scene;

namespace {

constexpr float kPi = 3.14159265358979f;

// In-place gait at `speed` m/s with a cycle of `period` s: each foot slides back under the body
// while planted (first half of its cycle) and swings forward lifted (second half).
Clip gait(const char* name, float speed, float period) {
    Clip c;
    c.name = name;
    c.duration = period;
    const float stride = speed * period * 0.5f;
    for (std::uint32_t side = 0; side < 2; ++side) {
        Channel ch;
        ch.node = 1 + side;
        ch.path = Path::Translation;
        constexpr int keys = 24;
        for (int k = 0; k <= keys; ++k) {
            const float t = period * static_cast<float>(k) / keys;
            float ph = static_cast<float>(k) / keys + (side ? 0.5f : 0.0f);
            ph -= std::floor(ph);
            float z = 0, y = -1.0f;
            if (ph < 0.5f) z = stride * (0.5f - ph * 2.0f);
            else {
                const float s = (ph - 0.5f) * 2.0f;
                z = stride * (s - 0.5f);
                y += 0.12f * std::sin(s * kPi);
            }
            ch.times.push_back(t);
            ch.values.insert(ch.values.end(), {side ? -0.1f : 0.1f, y, z});
        }
        c.channels.push_back(std::move(ch));
    }
    return c;
}

Clip idle() {
    Clip c;
    c.name = "Idle";
    c.duration = 2.0f;
    Channel ch;
    ch.node = 0;
    ch.path = Path::Translation;
    for (int k = 0; k <= 8; ++k) {
        ch.times.push_back(0.25f * static_cast<float>(k));
        ch.values.insert(ch.values.end(), {0, 1.0f + 0.005f * std::sin(static_cast<float>(k) * kPi / 4), 0});
    }
    c.channels.push_back(std::move(ch));
    return c;
}

std::shared_ptr<AnimationSet> biped() {
    auto set = std::make_shared<AnimationSet>();
    set->nodes.push_back({.name = "Hips", .parent = -1, .rest = {Vec3{0, 1, 0}, Quat{}, Vec3{1, 1, 1}}});
    set->nodes.push_back({.name = "Foot.L", .parent = 0, .rest = {Vec3{0.1f, -1, 0}, Quat{}, Vec3{1, 1, 1}}});
    set->nodes.push_back({.name = "Foot.R", .parent = 0, .rest = {Vec3{-0.1f, -1, 0}, Quat{}, Vec3{1, 1, 1}}});
    set->clips.push_back(idle());
    set->clips.push_back(gait("Walk", 1.4f, 1.0f));
    set->clips.push_back(gait("Run", 3.6f, 0.6f));
    set->clips.push_back(gait("Wave", 0.0f, 1.0f)); // not locomotion: left out by default
    return set;
}

struct Rig {
    Scene scene;
    Entity character, hips, foot_l, foot_r;
    Uuid model = Uuid::generate();
    AnimationSystem system;
    explicit Rig(std::shared_ptr<AnimationSet> set = biped()) {
        system.add_set(model, std::move(set));
        character = scene.create("Character");
        hips = scene.create("Hips", character);
        foot_l = scene.create("Foot.L", hips);
        foot_r = scene.create("Foot.R", hips);
        auto& a = scene.world().add<AnimatorComponent>(character);
        a.model = model;
        a.clip = "Idle";
        auto& mm = scene.world().add<MotionMatchingComponent>(character);
        mm.follow_movement = false;
    }
    MotionMatchingComponent& mm() { return *scene.world().get<MotionMatchingComponent>(character); }
    void run(float seconds, float dt = 1.0f / 60.0f) {
        for (float t = 0; t < seconds; t += dt) system.update(scene, dt);
    }
};

std::shared_ptr<const MotionDatabase> build_db() {
    auto set = biped();
    auto db = MotionDatabase::build(*set, {});
    REQUIRE(db.ok());
    return *db;
}

} // namespace

TEST_CASE("motion matching: the database samples locomotion clips and recovers in-place speed") {
    auto set = biped();
    CHECK(default_motion_clips(*set) == std::vector<std::string>{"Idle", "Walk", "Run"});
    const auto db = build_db();
    REQUIRE(db->ranges().size() == 3);
    CHECK(db->frames() == 60u + 30u + 18u); // loops at 30 Hz: the closing key is the first frame
    float speeds[3]{};
    for (const auto& r : db->ranges()) speeds[r.clip] = r.speed;
    CHECK(speeds[0] < 0.05f);
    CHECK(speeds[1] == doctest::Approx(1.4f).epsilon(0.12));
    CHECK(speeds[2] == doctest::Approx(3.6f).epsilon(0.12));
    // A walking frame predicts ~1.4 m ahead after one second, straight forward, facing forward.
    const std::int32_t f = db->frame_at(1, 0.3f);
    REQUIRE(f >= 0);
    const auto x = db->raw_features(static_cast<std::size_t>(f));
    CHECK(x[20] == doctest::Approx(1.4f).epsilon(0.15)); // +1 s position z
    CHECK(std::abs(x[19]) < 0.05f);                      // +1 s position x
    CHECK(x[26] == doctest::Approx(1.0f).epsilon(0.01)); // +1 s facing z
    for (std::size_t i = 0; i < db->frames(); ++i)
        for (const float v : db->features(i)) REQUIRE(std::isfinite(v));
}

TEST_CASE("motion matching: missing joints and empty clip lists are errors") {
    AnimationSet empty;
    empty.nodes.push_back({.name = "Root"});
    CHECK_FALSE(MotionDatabase::build(empty, {}).ok());
    auto set = biped();
    MotionDatabaseSettings s;
    s.clips = {"Nope"};
    CHECK_FALSE(MotionDatabase::build(*set, s).ok());
    s.clips = {"Run", "Wave"};
    auto db = MotionDatabase::build(*set, s);
    REQUIRE(db.ok());
    CHECK((*db)->ranges().size() == 2);
}

TEST_CASE("motion matching: pruned search returns the brute-force best") {
    const auto db = build_db();
    std::mt19937 rng(7);
    std::normal_distribution<float> n(0.0f, 1.5f);
    for (int i = 0; i < 300; ++i) {
        std::array<float, kMotionFeatureCount> q{};
        if (i % 3 == 0) { // near a real frame
            const auto f = static_cast<std::size_t>(rng() % db->frames());
            const auto x = db->features(f);
            for (std::size_t d = 0; d < q.size(); ++d) q[d] = x[d] + 0.1f * n(rng);
        } else {
            for (float& v : q) v = n(rng);
        }
        const std::int32_t ex = i % 2 ? static_cast<std::int32_t>(rng() % db->frames()) : -1;
        const auto a = db->search(q, ex, ex + 5);
        const auto b = db->search_brute(q, ex, ex + 5);
        REQUIRE(a.frame >= 0);
        CHECK(a.cost == doctest::Approx(b.cost));
        CHECK((a.frame < ex || a.frame >= ex + 5));
    }
}

TEST_CASE("motion matching: predicted trajectory eases toward the desired velocity and facing") {
    std::array<Vec3, 3> p{}, d{};
    predict_trajectory({}, {0, 0, 2}, 0.2f, true, p, d);
    CHECK(p[0].z > 0.1f);
    CHECK(p[0].z < p[1].z);
    CHECK(p[1].z < p[2].z);
    CHECK(p[2].z < 2.0f);
    CHECK(p[2].z > 1.3f);
    CHECK(d[2].z == doctest::Approx(1.0f));
    predict_trajectory({}, {2, 0, 0}, 0.2f, true, p, d);
    CHECK(p[2].x > 1.3f);
    CHECK(d[2].x > 0.9f); // turned to face right
    CHECK(d[0].x < d[2].x);
    predict_trajectory({}, {2, 0, 0}, 0.2f, false, p, d);
    CHECK(d[2].z == doctest::Approx(1.0f)); // strafing keeps facing forward
}

TEST_CASE("motion matching: the animator picks idle, walk and run from the desired speed") {
    Rig rig;
    rig.run(0.5f);
    auto st = rig.system.motion_matching_status(rig.scene, rig.character);
    REQUIRE(st.active);
    CHECK(st.clip == "Idle");
    CHECK(st.database_frames == 108u);
    CHECK(rig.system.stats().motion_matching.characters == 1u);

    rig.mm().desired_velocity = {0, 0, 1.4f};
    rig.run(1.5f);
    st = rig.system.motion_matching_status(rig.scene, rig.character);
    CHECK(st.clip == "Walk");
    CHECK(st.speed == doctest::Approx(1.4f));
    CHECK(st.rate == doctest::Approx(1.0f).epsilon(0.15));

    rig.mm().desired_velocity = {0, 0, 3.6f};
    rig.run(1.5f);
    st = rig.system.motion_matching_status(rig.scene, rig.character);
    CHECK(st.clip == "Run");
    CHECK(st.switches >= 2u);

    rig.mm().desired_velocity = {};
    rig.run(2.0f);
    CHECK(rig.system.motion_matching_status(rig.scene, rig.character).clip == "Idle");
}

TEST_CASE("motion matching: switches are inertialized and the pose stays finite") {
    Rig rig;
    Vec3 last = rig.scene.world().get<scene::Transform>(rig.foot_l)->position;
    float worst = 0;
    std::uint32_t searches = 0;
    const float dt = 1.0f / 60.0f;
    for (int i = 0; i < 600; ++i) {
        const float t = static_cast<float>(i) * dt;
        rig.mm().desired_velocity = {0, 0, (i / 120) % 2 ? 3.6f : (i / 60) % 2 ? 1.4f : 0.0f};
        rig.system.update(rig.scene, dt);
        searches += rig.system.stats().motion_matching.searches;
        const Vec3 p = rig.scene.world().get<scene::Transform>(rig.foot_l)->position;
        REQUIRE(std::isfinite(p.x + p.y + p.z));
        if (t > 0.05f) worst = std::max(worst, math::length(p - last));
        last = p;
    }
    // A foot moves at most ~2x the run speed in a frame (swing); no teleporting pops.
    CHECK(worst < 7.2f * dt * 1.5f);
    CHECK(searches >= 50u);  // every 0.1 s
    CHECK(searches <= 110u); // and not every frame
}

TEST_CASE("motion matching: follow_movement reads the entity's own motion") {
    Rig rig;
    rig.mm().follow_movement = true;
    const float dt = 1.0f / 60.0f;
    for (int i = 0; i < 150; ++i) {
        rig.scene.world().get<scene::Transform>(rig.character)->position.z += 3.6f * dt;
        rig.system.update(rig.scene, dt);
    }
    auto st = rig.system.motion_matching_status(rig.scene, rig.character);
    CHECK(st.clip == "Run");
    CHECK(st.speed == doctest::Approx(3.6f).epsilon(0.05));
    // Turning the character 90 degrees: movement along world +X is still "forward".
    rig.scene.world().get<scene::Transform>(rig.character)->rotation = Quat::axis_angle({0, 1, 0}, kPi / 2);
    for (int i = 0; i < 90; ++i) {
        rig.scene.world().get<scene::Transform>(rig.character)->position.x += 1.4f * dt;
        rig.system.update(rig.scene, dt);
    }
    CHECK(rig.system.motion_matching_status(rig.scene, rig.character).clip == "Walk");
}

TEST_CASE("motion matching: disabling hands the character back to its clip") {
    Rig rig;
    rig.mm().desired_velocity = {0, 0, 3.6f};
    rig.run(1.0f);
    CHECK(rig.system.motion_matching_status(rig.scene, rig.character).clip == "Run");
    rig.mm().enabled = false;
    rig.run(0.2f);
    CHECK_FALSE(rig.system.motion_matching_status(rig.scene, rig.character).active);
    CHECK(rig.system.stats().motion_matching.characters == 0u);
    // The Idle clip drives the hips again (feet keep their last pose: Idle does not key them).
    CHECK(rig.scene.world().get<scene::Transform>(rig.hips)->position.y == doctest::Approx(1.0f).epsilon(0.01));
    rig.scene.world().remove<MotionMatchingComponent>(rig.character);
    rig.run(0.1f);
    CHECK_FALSE(rig.system.motion_matching_status(rig.scene, rig.character).active);
}

TEST_CASE("motion matching: characters sharing a model share one database") {
    auto set = biped();
    Rig a(set), b(set);
    a.run(0.2f);
    b.run(0.2f);
    CHECK(a.system.motion_matching_status(a.scene, a.character).database_frames == 108u);
    CHECK(b.system.motion_matching_status(b.scene, b.character).active);
    // A model without feet reports why and falls back to the Animator clip.
    auto bad = std::make_shared<AnimationSet>();
    bad->nodes.push_back({.name = "Hips"});
    bad->clips.push_back(idle());
    Rig r(bad);
    r.run(0.2f);
    const auto st = r.system.motion_matching_status(r.scene, r.character);
    CHECK_FALSE(st.active);
    CHECK(st.error.find("Foot.L") != std::string::npos);
}
