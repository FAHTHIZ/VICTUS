// SPDX-License-Identifier: Apache-2.0
// VICTUS MIMIC Groom guide simulation (ADR-0368).
#include "victus/core/jobs.hpp"
#include "victus/groom/simulation.hpp"

#include <doctest.h>

#include <chrono>
#include <cmath>

using namespace victus;
using namespace victus::groom;
using math::Quat;
using math::Vec3;

namespace {

constexpr float kPi = 3.14159265358979f;

// Sanitizer builds run this code 10-40x slower (TSan instruments every load and store), so
// the timing budget scales with them instead of being skipped.
#if defined(__SANITIZE_THREAD__) || defined(__SANITIZE_ADDRESS__)
constexpr double kTimeScale = 10.0;
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer) || __has_feature(address_sanitizer)
constexpr double kTimeScale = 10.0;
#else
constexpr double kTimeScale = 1.0;
#endif
#else
constexpr double kTimeScale = 1.0;
#endif

Surface head(float r = 0.1f) {
    Surface s;
    const int rings = 32, sectors = 48;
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
            s.indices.insert(s.indices.end(), {a, b, a + 1, a + 1, b, b + 1});
        }
    return s;
}

Layer scalp_layer(float length = 0.15f) {
    Style st = region_style(Region::Scalp);
    st.length = length;
    auto l = grow_layer(head(), Region::Scalp, st, 7);
    REQUIRE(l.ok());
    return std::move(*l);
}

float dist(Vec3 a, Vec3 b) { return std::sqrt(math::dot(a - b, a - b)); }

float max_from_rest(const GuideSim& sim, const Layer& layer, const Attachment& at) {
    float d = 0;
    const auto p = sim.positions();
    const std::uint32_t per = sim.points_per_guide();
    for (std::size_t g = 0; g < layer.guides.size(); ++g)
        for (std::uint32_t j = 0; j < per; ++j)
            d = std::max(d, dist(p[g * per + j], at.position + at.rotation.rotate(layer.guides[g].points[j] * at.scale)));
    return d;
}

Vec3 mean_tip(const GuideSim& sim) {
    Vec3 m{};
    const auto p = sim.positions();
    const std::uint32_t per = sim.points_per_guide();
    for (std::uint32_t g = 0; g < sim.guide_count(); ++g) m = m + p[g * per + per - 1];
    return m * (1.0f / static_cast<float>(sim.guide_count()));
}

const Sphere kHead{{0, 1.6f, 0}, 0.1f};

} // namespace

TEST_CASE("groom sim: without forces the rest pose is an equilibrium") {
    const Layer layer = scalp_layer();
    const Attachment at{{0, 1.6f, 0}, {}, 1.0f};
    GuideSim sim;
    sim.reset(layer, at);
    SimSettings s;
    s.gravity = {};
    for (int i = 0; i < 120; ++i) sim.step(1.0f / 60.0f, at, s, std::span(&kHead, 1));
    CHECK(max_from_rest(sim, layer, at) < 1e-4f);
    CHECK(sim.stats().max_stretch < 1e-3f);
}

TEST_CASE("groom sim: gravity settles, strands keep their length and stay out of the head") {
    const Layer layer = scalp_layer();
    const Attachment at{{0, 1.6f, 0}, {}, 1.0f};
    GuideSim sim;
    sim.reset(layer, at);
    SimSettings s;
    s.global_stiffness = 0;
    s.local_stiffness = 0.05f;
    const Vec3 before = mean_tip(sim);
    for (int i = 0; i < 240; ++i) sim.step(1.0f / 60.0f, at, s, std::span(&kHead, 1));
    const Vec3 after = mean_tip(sim);
    CHECK(after.y < before.y - 0.01f);
    CHECK(sim.stats().max_stretch < 0.03f);
    CHECK(sim.stats().max_penetration < 0.001f);
    for (Vec3 p : sim.positions()) {
        CHECK(std::isfinite(p.x));
        if (!std::isfinite(p.x)) break;
    }
}

TEST_CASE("groom sim: roots follow the attachment exactly") {
    const Layer layer = scalp_layer();
    GuideSim sim;
    Attachment at{{0, 1.6f, 0}, {}, 1.0f};
    sim.reset(layer, at);
    SimSettings s;
    for (int i = 0; i < 60; ++i) {
        at.position = {0.2f * std::sin(i * 0.1f), 1.6f, 0};
        at.rotation = Quat::axis_angle({0, 1, 0}, 0.8f * std::sin(i * 0.07f));
        sim.step(1.0f / 60.0f, at, s);
    }
    const auto p = sim.positions();
    float worst = 0;
    for (std::size_t g = 0; g < layer.guides.size(); ++g)
        worst = std::max(worst, dist(p[g * sim.points_per_guide()], at.position + at.rotation.rotate(layer.guides[g].root)));
    CHECK(worst < 1e-5f);
}

TEST_CASE("groom sim: a head turn makes the hair lag, then it recovers") {
    const Layer layer = scalp_layer();
    GuideSim sim;
    Attachment at{{0, 1.6f, 0}, {}, 1.0f};
    sim.reset(layer, at);
    SimSettings s;
    s.gravity = {};
    float peak = 0;
    for (int i = 0; i < 15; ++i) {
        at.rotation = Quat::axis_angle({0, 1, 0}, 1.2f * static_cast<float>(i + 1) / 15.0f);
        sim.step(1.0f / 60.0f, at, s);
        peak = std::max(peak, max_from_rest(sim, layer, at));
    }
    CHECK(peak > 0.005f); // inertia: tips trail the turn
    for (int i = 0; i < 300; ++i) sim.step(1.0f / 60.0f, at, s);
    CHECK(max_from_rest(sim, layer, at) < peak * 0.2f);
}

TEST_CASE("groom sim: wind blows the tips downwind") {
    const Layer layer = scalp_layer();
    const Attachment at{{0, 1.6f, 0}, {}, 1.0f};
    GuideSim calm, windy;
    calm.reset(layer, at);
    windy.reset(layer, at);
    SimSettings s;
    SimSettings w = s;
    w.wind = {6.0f, 0, 0};
    for (int i = 0; i < 180; ++i) {
        calm.step(1.0f / 60.0f, at, s, std::span(&kHead, 1));
        windy.step(1.0f / 60.0f, at, w, std::span(&kHead, 1));
    }
    CHECK(mean_tip(windy).x > mean_tip(calm).x + 0.01f);
}

TEST_CASE("groom sim: long hair rests on a shoulder capsule") {
    const Layer layer = scalp_layer(0.35f);
    const Attachment at{{0, 1.6f, 0}, {}, 1.0f};
    const Capsule shoulders{{-0.25f, 1.42f, 0}, {0.25f, 1.42f, 0}, 0.06f};
    GuideSim sim;
    sim.reset(layer, at);
    SimSettings s;
    s.global_stiffness = 0;
    s.local_stiffness = 0.05f;
    for (int i = 0; i < 300; ++i) sim.step(1.0f / 60.0f, at, s, std::span(&kHead, 1), std::span(&shoulders, 1));
    MESSAGE("shoulder drape: penetration " << sim.stats().max_penetration << " stretch " << sim.stats().max_stretch);
    CHECK(sim.stats().max_penetration < 0.002f);
    // Contact and length are alternated until both hold, so a drape stretches well under 1 %.
    CHECK(sim.stats().max_stretch < 0.02f);
}

TEST_CASE("groom sim: teleport and kinematic snap to rest") {
    const Layer layer = scalp_layer();
    GuideSim sim;
    Attachment at{{0, 1.6f, 0}, {}, 1.0f};
    sim.reset(layer, at);
    SimSettings s;
    for (int i = 0; i < 30; ++i) sim.step(1.0f / 60.0f, at, s);
    at.position = {10, 1.6f, 0};
    sim.step(1.0f / 60.0f, at, s);
    CHECK(sim.stats().reset);
    CHECK(max_from_rest(sim, layer, at) < 1e-5f);
    s.kinematic = true;
    at.rotation = Quat::axis_angle({0, 1, 0}, 0.4f);
    at.position = {10.1f, 1.6f, 0};
    sim.step(1.0f / 60.0f, at, s);
    CHECK(max_from_rest(sim, layer, at) < 1e-5f);
}

TEST_CASE("groom sim: violent motion and hitches stay bounded") {
    const Layer layer = scalp_layer(0.3f);
    GuideSim sim;
    Attachment at{{0, 1.6f, 0}, {}, 1.0f};
    sim.reset(layer, at);
    SimSettings s;
    for (int i = 0; i < 200; ++i) {
        at.rotation = Quat::axis_angle({0.3f, 1, 0.2f}, static_cast<float>(i) * 0.35f);
        at.position = {0.3f * std::sin(i * 0.9f), 1.6f + 0.2f * std::cos(i * 1.3f), 0};
        sim.step(i % 37 == 0 ? 0.5f : 1.0f / 60.0f, at, s);
    }
    bool finite = true;
    float far = 0;
    for (Vec3 p : sim.positions()) {
        finite = finite && std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
        far = std::max(far, dist(p, at.position));
    }
    CHECK(finite);
    CHECK(far < 0.3f + 0.1f + 0.02f); // never longer than strand + head radius
    CHECK(sim.stats().max_stretch < 0.1f);
}

TEST_CASE("groom sim: deterministic, and parallel equals serial") {
    const Layer layer = scalp_layer();
    jobs::JobSystem jobs(2);
    GuideSim a, b;
    Attachment at{{0, 1.6f, 0}, {}, 1.0f};
    a.reset(layer, at);
    b.reset(layer, at);
    SimSettings s;
    s.wind = {2, 0, 1};
    for (int i = 0; i < 90; ++i) {
        at.rotation = Quat::axis_angle({0, 1, 0}, 0.5f * std::sin(i * 0.1f));
        a.step(1.0f / 60.0f, at, s, std::span(&kHead, 1));
        b.step(1.0f / 60.0f, at, s, std::span(&kHead, 1), {}, &jobs);
    }
    REQUIRE(a.positions().size() == b.positions().size());
    float d = 0;
    for (std::size_t i = 0; i < a.positions().size(); ++i) d = std::max(d, dist(a.positions()[i], b.positions()[i]));
    CHECK(d == 0.0f);
}

TEST_CASE("groom sim: simulated guides drive the render strands") {
    const Layer layer = scalp_layer();
    Attachment at{{0, 1.6f, 0}, {}, 1.0f};
    GuideSim sim;
    sim.reset(layer, at);
    SimSettings s;
    for (int i = 0; i < 60; ++i) sim.step(1.0f / 60.0f, at, s, std::span(&kHead, 1));
    StrandBuffer out;
    deform_strands(layer, sim.positions(), {}, out);
    REQUIRE(out.strands == layer.strands.size());
    // Roots stay on the head, everything stays finite.
    float worst = 0;
    for (std::uint32_t i = 0; i < out.strands; ++i) {
        const auto& p = out.points[i * out.points_per_strand];
        worst = std::max(worst, std::abs(dist({p.x, p.y, p.z}, kHead.centre) - kHead.radius));
    }
    CHECK(worst < 0.004f);
}

TEST_CASE("groom sim: a full scalp steps within budget") {
    const Layer layer = scalp_layer();
    Attachment at{{0, 1.6f, 0}, {}, 1.0f};
    GuideSim sim;
    sim.reset(layer, at);
    SimSettings s;
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 60; ++i) {
        at.rotation = Quat::axis_angle({0, 1, 0}, 0.5f * std::sin(i * 0.1f));
        sim.step(1.0f / 60.0f, at, s, std::span(&kHead, 1));
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 60.0;
    MESSAGE("guide sim " << sim.guide_count() << " guides x " << sim.points_per_guide() << " points: " << ms << " ms/frame");
    CHECK(ms < 20.0 * kTimeScale);
}
