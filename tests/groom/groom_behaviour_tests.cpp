// SPDX-License-Identifier: Apache-2.0
// Gamut MIMIC Groom hair behaviour (ADR-1109): type presets and wetness.
#include "gamut/groom/behaviour.hpp"

#include <doctest.h>

#include <cmath>

using namespace gamut;
using namespace gamut::groom;
using math::Vec3;

namespace {

Layer layer(float length) {
    Surface s = make_head_surface(0.1f, 32);
    s.mask.assign(s.positions.size(), 0.0f);
    for (std::size_t i = 0; i < s.positions.size(); ++i) s.mask[i] = s.positions[i].y > 0.03f ? 1.0f : 0.0f;
    Style st = region_style(Region::Scalp);
    st.length = length;
    auto l = grow_layer(s, Region::Scalp, st, 9);
    REQUIRE(l.ok());
    return std::move(l).value();
}

// Mean tip height after settling, then the tips' swing after a sharp head turn.
struct Motion {
    float tip_y{0}, swing{0}, rebound{0}; // swing: largest lag; rebound: seconds after the head stops until the tips move under 0.5 mm a frame
};
Motion run(const Layer& l, const SimSettings& s) {
    GuideSim sim;
    Attachment at{{0, 1.6f, 0}, {}, 1.0f};
    sim.reset(l, at);
    Sphere head{{0, 1.6f, 0}, 0.085f}; // inside the 0.09 x 0.1 x 0.108 head, so no root starts in it
    for (int i = 0; i < 240; ++i) sim.step(1.0f / 60.0f, at, s, std::span(&head, 1));
    Motion m;
    const auto tips = [&] {
        Vec3 t{};
        const auto p = sim.positions();
        const auto per = sim.points_per_guide();
        for (std::uint32_t g = 0; g < sim.guide_count(); ++g) t += p[g * per + per - 1];
        return t * (1.0f / static_cast<float>(sim.guide_count()));
    };
    const Vec3 rest = tips();
    m.tip_y = rest.y;
    // Translate the head 10 cm sideways in 0.1 s, then hold: measure the largest tip excursion.
    // Per-tip positions relative to the head, so strands swinging out of phase do not cancel.
    const auto each = [&] {
        std::vector<Vec3> t;
        const auto p = sim.positions();
        const auto per = sim.points_per_guide();
        for (std::uint32_t g = 0; g < sim.guide_count(); ++g) t.push_back(p[g * per + per - 1] - Vec3{at.position.x, 0, 0});
        return t;
    };
    std::vector<Vec3> last = each();
    for (int i = 1; i <= 90; ++i) {
        if (i <= 6) at.position.x += 0.1f / 6.0f;
        head.centre = at.position;
        sim.step(1.0f / 60.0f, at, s, std::span(&head, 1));
        const Vec3 t = tips() - Vec3{at.position.x, 0, 0};
        m.swing = std::max(m.swing, rest.x - t.x);
        // Settling: the mean per-tip motion per frame, relative to the head.
        const std::vector<Vec3> now = each();
        float d = 0;
        for (std::size_t g = 0; g < now.size(); ++g) d += math::length(now[g] - last[g]);
        d /= static_cast<float>(now.size());
        if (i > 6 && d > 0.0005f) m.rebound = static_cast<float>(i - 6) / 60.0f; // last frame a tip still moved 0.5 mm
        last = now;
    }
    return m;
}

} // namespace

TEST_CASE("groom behaviour (ADR-1109): type names round-trip and curl classifies the type") {
    for (int i = 0; i <= static_cast<int>(HairType::Lashes); ++i) {
        HairType t{};
        REQUIRE(parse_hair_type(hair_type_name(static_cast<HairType>(i)), t));
        CHECK(t == static_cast<HairType>(i));
    }
    Style s;
    CHECK((classify(s) == HairType::Straight || classify(s) == HairType::FineStraight));
    s.curl_frequency = 40;
    s.curl_radius = 0.015f;
    CHECK(classify(s) == HairType::Wavy);
    s.curl_radius = 0.005f;
    CHECK(classify(s) == HairType::Curly);
    s.curl_radius = 0.0015f;
    CHECK(classify(s) == HairType::Coily);
}

TEST_CASE("groom behaviour (ADR-1109): presets order stiffness by type and soften long hair") {
    const float len = 0.2f;
    CHECK(behaviour_preset(HairType::FineStraight, len).local_stiffness < behaviour_preset(HairType::Straight, len).local_stiffness);
    CHECK(behaviour_preset(HairType::Straight, len).local_stiffness < behaviour_preset(HairType::Curly, len).local_stiffness);
    CHECK(behaviour_preset(HairType::Curly, len).local_stiffness < behaviour_preset(HairType::Coily, len).local_stiffness);
    CHECK(behaviour_preset(HairType::Coily, len).hair_friction > behaviour_preset(HairType::Straight, len).hair_friction);
    CHECK(behaviour_preset(HairType::Brows, len).kinematic);
    const SimSettings shorter = behaviour_preset(HairType::Straight, 0.05f), longer = behaviour_preset(HairType::Straight, 0.5f);
    CHECK(longer.local_stiffness < shorter.local_stiffness);
    CHECK(longer.follow < shorter.follow);
    CHECK(longer.iterations > shorter.iterations);
    for (int i = 0; i <= static_cast<int>(HairType::Lashes); ++i)
        for (float l : {0.0f, 0.01f, 0.1f, 0.4f, 2.0f, NAN}) {
            const SimSettings s = behaviour_preset(static_cast<HairType>(i), l);
            CHECK((s.local_stiffness >= 0 && s.local_stiffness <= 1));
            CHECK((s.global_stiffness >= 0 && s.global_stiffness <= 1));
            CHECK((s.follow >= 0 && s.follow <= 1));
        }
}

TEST_CASE("groom behaviour (ADR-1109): wetness is identity at 0 and moves every control the right way") {
    const SimSettings s = behaviour_preset(HairType::Wavy, 0.2f);
    const SimSettings w0 = wet(s, 0.0f);
    CHECK(w0.local_stiffness == s.local_stiffness);
    CHECK(w0.hair_friction == s.hair_friction);
    const SimSettings w1 = wet(s, 1.0f);
    CHECK(w1.drag < s.drag);
    CHECK(w1.global_stiffness < s.global_stiffness);
    CHECK(w1.hair_friction > s.hair_friction);
    CHECK(w1.damping > s.damping);

    Style st = region_style(Region::Scalp);
    st.curl_radius = 0.01f;
    st.curl_frequency = 30.0f;
    CHECK(wet(st, 0.0f) == st);
    const Style ws = wet(st, 1.0f);
    CHECK(ws.clump > st.clump);
    CHECK(ws.clump_shape < st.clump_shape);
    CHECK(ws.frizz < st.frizz);
    CHECK(ws.lift < st.lift);
    CHECK(ws.droop > st.droop);
    CHECK(ws.curl_radius < st.curl_radius);
    CHECK(ws.tip_color.x < st.tip_color.x);

    const fibre::Params p;
    const fibre::Params wp = wet(p, 1.0f);
    CHECK(wp.beta_m < p.beta_m);
    CHECK(wp.alpha < p.alpha);
    CHECK(wp.eta < p.eta);

    // Light hair darkens more than dark hair, and the hue holds (ratios stay close).
    const Vec3 blond{0.55f, 0.4f, 0.22f}, black{0.02f, 0.015f, 0.012f};
    const Vec3 wb = wet_color(blond, 1.0f), wk = wet_color(black, 1.0f);
    CHECK(blond.x - wb.x > black.x - wk.x);
    CHECK(wb.x / wb.y == doctest::Approx(blond.x / blond.y).epsilon(0.25));
    CHECK(wb.x < blond.x * 0.8f);

    CHECK(dry(1.0f, 0.0f) == 1.0f);
    CHECK(dry(1.0f, 600.0f) == doctest::Approx(std::exp(-1.0f)));
    CHECK(dry(0.7f, 1.0f, 0.0f) == 0.0f);
    CHECK(dry(2.0f, 0.0f) == 1.0f);
}

TEST_CASE("groom behaviour (ADR-1109): in the simulation wet hair hangs lower, trails and rebounds less, coily hair holds") {
    const Layer l = layer(0.2f);
    const Motion dry_m = run(l, behaviour_preset(HairType::Straight, 0.2f));
    const Motion wet_m = run(l, wet(behaviour_preset(HairType::Straight, 0.2f), 1.0f));
    MESSAGE("dry tip y " << dry_m.tip_y << " lag " << dry_m.swing << " rebound " << dry_m.rebound << "; wet tip y " << wet_m.tip_y
                         << " lag " << wet_m.swing << " rebound " << wet_m.rebound);
    // Heavy, damped wet hair trails the head further but comes to rest sooner.
    CHECK(wet_m.tip_y < dry_m.tip_y);
    CHECK(wet_m.swing > dry_m.swing);
    CHECK(wet_m.rebound < dry_m.rebound);
    const Motion coily = run(l, behaviour_preset(HairType::Coily, 0.2f));
    MESSAGE("coily tip y " << coily.tip_y << " lag " << coily.swing << " rebound " << coily.rebound);
    CHECK(coily.tip_y > dry_m.tip_y);
    CHECK(coily.swing < dry_m.swing);
}


// ADR-1111: follow-the-leader gains energy faster the shorter the substep, and the DFTL reaction
// that removes it was taken from the last iteration's length fix only (nearly zero with two or
// more). Soft hair at rest then flailed at several metres a second from four substeps up. The
// reaction now sums the substep's length and bend fixes: hair at rest stays still at any substep
// count, and a head move swings and settles alike.
TEST_CASE("groom behaviour: hair at rest stays still and swings alike at every substep count (ADR-1111)") {
    const Layer l = layer(0.2f);
    for (const float loc : {0.0f, 0.1f, 0.38f}) {
        float lo = 1e30f, hi = 0;
        for (const std::uint32_t sub : {1u, 2u, 4u, 6u, 8u}) {
            SimSettings s;
            s.local_stiffness = loc, s.hair_friction = 0, s.substeps = sub;
            GuideSim sim;
            Attachment at{{0, 1.6f, 0}, {}, 1.0f};
            sim.reset(l, at);
            for (int i = 0; i < 300; ++i) sim.step(1.0f / 60.0f, at, s);
            std::vector<Vec3> rest(sim.positions().begin(), sim.positions().end()), last = rest;
            float still = 0;
            for (int i = 0; i < 60; ++i) {
                sim.step(1.0f / 60.0f, at, s);
                const auto p = sim.positions();
                for (std::size_t q = 0; q < p.size(); ++q) still += math::length(p[q] - last[q]);
                last.assign(p.begin(), p.end());
            }
            still = still / static_cast<float>(rest.size()); // metres a point travels in 1 s
            rest = last;
            float peak = 0, settle = 0;
            for (int i = 1; i <= 240; ++i) {
                if (i <= 6) at.position.x += 0.1f / 6.0f;
                sim.step(1.0f / 60.0f, at, s);
                const auto p = sim.positions();
                float d = 0;
                for (std::size_t q = 0; q < p.size(); ++q) d += math::length(p[q] - (rest[q] + Vec3{0.1f, 0, 0}));
                d /= static_cast<float>(p.size());
                if (i > 6) peak = std::max(peak, d);
                if (d > 0.002f) settle = static_cast<float>(i) / 60.0f;
            }
            MESSAGE("local " << loc << ", substeps " << sub << ": at rest " << still * 1000.0f << " mm/s, swing " << peak * 1000.0f
                             << " mm, settled (mean under 2 mm) at " << settle << " s");
            CHECK(still < 0.5e-3f);
            CHECK(settle < 1.2f);
            lo = std::min(lo, peak), hi = std::max(hi, peak);
        }
        CHECK(hi < lo * 1.7f);
    }
}
