// SPDX-License-Identifier: Apache-2.0
// Gamut MIMIC Groom component (ADR-0370): head masks, procedural head, component grooms,
// projected-size LOD and the parallel deform.
#include "gamut/core/jobs.hpp"
#include "gamut/groom/behaviour.hpp"
#include "gamut/groom/component.hpp"
#include "gamut/scene/reflect.hpp"

#include <doctest.h>

#include <cmath>

using namespace gamut;
using namespace gamut::groom;
using math::Vec3;

namespace {
// Mean of the mask over vertices whose direction from the centre is within `cos_angle` of `dir`.
float mask_near(const Surface& s, const std::vector<float>& m, Vec3 dir, float cos_angle = 0.966f) {
    dir = math::normalize(dir);
    float sum = 0;
    int n = 0;
    for (std::size_t i = 0; i < s.positions.size(); ++i)
        if (math::dot(math::normalize(s.positions[i]), dir) > cos_angle) {
            sum += m[i];
            ++n;
        }
    return n ? sum / static_cast<float>(n) : -1.0f;
}
} // namespace

TEST_CASE("groom component: head surface is closed, outward and head sized") {
    const Surface s = make_head_surface(0.1f, 24);
    REQUIRE(s.positions.size() == s.normals.size());
    REQUIRE(s.indices.size() % 3 == 0);
    CHECK(s.indices.size() > 1000);
    for (std::size_t i = 0; i < s.positions.size(); ++i) {
        CHECK(math::dot(s.positions[i], s.normals[i]) > 0);
        CHECK(math::length(s.positions[i]) < 0.1f * 1.1f);
        CHECK(math::length(s.positions[i]) > 0.1f * 0.85f);
    }
    // Triangles wind outward (counter-clockwise seen from outside), as grow_layer expects.
    int outward = 0, total = 0;
    for (std::size_t t = 0; t < s.indices.size(); t += 3) {
        const Vec3 a = s.positions[s.indices[t]], b = s.positions[s.indices[t + 1]], c = s.positions[s.indices[t + 2]];
        const Vec3 n = math::cross(b - a, c - a);
        if (math::length(n) < 1e-12f) continue;
        outward += math::dot(n, a + b + c) > 0;
        ++total;
    }
    CHECK(outward == total);
}

TEST_CASE("groom component: region masks put each region where it belongs on the head") {
    const Surface s = make_head_surface(0.1f, 48);
    const Sphere head{{0, 0, 0}, 0.1f};
    const auto scalp = region_mask(s, Region::Scalp, head);
    CHECK(mask_near(s, scalp, {0, 1, 0}) > 0.95f);      // crown
    CHECK(mask_near(s, scalp, {0, 0.2f, -1}) > 0.9f);   // back of the head
    CHECK(mask_near(s, scalp, {0, 0, 1}) < 0.05f);      // face
    CHECK(mask_near(s, scalp, {0, -1, 0}) < 0.05f);     // under the chin
    const auto brows = region_mask(s, Region::Eyebrows, head);
    CHECK(mask_near(s, brows, {0.3f, 0.23f, 0.92f}, 0.998f) > 0.5f);
    CHECK(mask_near(s, brows, {0, 1, 0}) == doctest::Approx(0.0f));
    const auto beard = region_mask(s, Region::Beard, head);
    CHECK(mask_near(s, beard, {0, -0.75f, 0.65f}) > 0.5f); // chin
    CHECK(mask_near(s, beard, {0, 1, 0}) == doctest::Approx(0.0f));
    const auto moustache = region_mask(s, Region::Moustache, head);
    CHECK(mask_near(s, moustache, {0, -0.31f, 0.95f}, 0.998f) > 0.5f);
    const auto side = region_mask(s, Region::Sideburns, head);
    CHECK(mask_near(s, side, {1, -0.05f, 0.15f}) > 0.5f);
    CHECK(mask_near(s, side, {0, 0, 1}) == doctest::Approx(0.0f));
    const auto body = region_mask(s, Region::Body, head);
    CHECK(mask_near(s, body, {0, 0, 1}) == doctest::Approx(1.0f));
    // A head turned to face +X moves the face regions with it.
    const auto turned = region_mask(s, Region::Moustache, head, {1, 0, 0});
    CHECK(mask_near(s, turned, {0.95f, -0.31f, 0}, 0.998f) > 0.5f);
    CHECK(mask_near(s, turned, {0, -0.31f, 0.95f}) < 0.05f);
}

TEST_CASE("groom component: region lists, schema and the component groom") {
    CHECK(parse_regions("scalp, beard ,lashes, nonsense, scalp") ==
          std::vector<Region>{Region::Scalp, Region::Beard, Region::Eyelashes});
    CHECK(parse_regions("").empty());
    register_components();
    register_components();
    const auto* schema = scene::find_schema("Groom");
    REQUIRE(schema);
    CHECK(schema->field("regions"));
    CHECK(schema->field("quality"));
    CHECK(schema->field("scene_wind")); // ADR-0999

    GroomComponent c;
    c.regions = "scalp, eyebrows, eyelashes, moustache, beard, sideburns";
    c.density_scale = 0.25f;
    const Groom g = build_component_groom(c);
    REQUIRE(g.layers.size() == 6);
    for (const Layer& l : g.layers) {
        INFO(l.name);
        CHECK(!l.strands.empty());
        CHECK(!l.guides.empty());
    }
    CHECK(validate(g));
    // Deterministic, and the seed changes the growth.
    const Groom again = build_component_groom(c);
    CHECK(again.layers[0].guides[3].root.x == g.layers[0].guides[3].root.x);
    c.seed = 2;
    const Groom other = build_component_groom(c);
    CHECK(other.layers[0].guides[3].root.x != g.layers[0].guides[3].root.x);
    // Density scales the strand count; colour overrides apply only with alpha.
    GroomComponent dense = c;
    dense.regions = "scalp";
    GroomComponent sparse = dense;
    sparse.density_scale = 0.1f;
    sparse.root_color = {0.5f, 0.2f, 0.1f, 1.0f};
    const Groom d = build_component_groom(dense), sp = build_component_groom(sparse);
    CHECK(sp.layers[0].strands.size() < d.layers[0].strands.size());
    CHECK(sp.layers[0].style.root_color.x == doctest::Approx(0.5f));
    CHECK(d.layers[0].style.root_color.x == doctest::Approx(region_style(Region::Scalp).root_color.x));
}

TEST_CASE("groom component: LOD follows the projected head size") {
    const Lod near = select_lod(1200, 1, 16), mid = select_lod(300, 1, 16), far = select_lod(30, 1, 16);
    CHECK(near.strands == doctest::Approx(1.0f));
    CHECK(near.max_segments == 16);
    CHECK(mid.strands == doctest::Approx(0.25f));
    CHECK(mid.max_segments < 16);
    CHECK(far.strands < mid.strands);
    CHECK(far.strands >= 0.02f);
    CHECK(far.max_segments >= 3);
    // Quality is a distance bias.
    CHECK(select_lod(300, 2, 16).strands == doctest::Approx(1.0f));
    CHECK(select_lod(std::nanf(""), 1, 16).strands >= 0.02f);
}

TEST_CASE("groom component: render strands outresolve guides and keep visible curls (ADR-1120)") {
    Style st = region_style(Region::Scalp);
    st.length = 0.06f;
    st.segments = 16;
    apply_curl(st, CurlType::VI);
    CHECK(st.segments == 16);
    CHECK(st.render_segments > 64);
    CHECK(strand_segments(st) <= kMaxRenderSegments);
    const float turns = st.curl_frequency * st.length;
    // Close up, the curl gets its full render resolution; the plain size rule would cut it.
    const Lod plain = select_lod(300, 1, strand_segments(st)), curl = select_lod(300, 1, st);
    CHECK(curl.max_segments > plain.max_segments);
    CHECK(static_cast<float>(curl.max_segments) >= 6.0f * turns - 1.0f);
    // Far away the helix is sub-pixel and the size rule wins again.
    CHECK(select_lod(10, 1, st).max_segments == select_lod(10, 1, strand_segments(st)).max_segments);
    // Straight hair is unchanged.
    Style flat = region_style(Region::Scalp);
    flat.curl_radius = 0;
    CHECK(select_lod(300, 1, flat).max_segments == select_lod(300, 1, flat.segments).max_segments);
    // Round trip through the groom document.
    Groom g;
    g.layers.push_back({});
    g.layers[0].name = "curly";
    g.layers[0].style = st;
    auto back = from_json(to_json(g));
    REQUIRE(back);
    CHECK(back->layers[0].style.render_segments == st.render_segments);
    g.layers[0].style.render_segments = 300;
    CHECK_FALSE(validate(g));
}

TEST_CASE("groom component: simulation LOD tiers with hysteresis") {
    // From full detail down: Full, then Half below 100 px, Rest below sim_pixels.
    CHECK(select_sim_lod(400, 1, 24, SimLod::Full) == SimLod::Full);
    CHECK(select_sim_lod(99, 1, 24, SimLod::Full) == SimLod::Half);
    CHECK(select_sim_lod(23, 1, 24, SimLod::Half) == SimLod::Rest);
    // Leaving a tier needs 25 % more: no flicker at the boundary.
    CHECK(select_sim_lod(110, 1, 24, SimLod::Half) == SimLod::Half);
    CHECK(select_sim_lod(126, 1, 24, SimLod::Half) == SimLod::Full);
    CHECK(select_sim_lod(28, 1, 24, SimLod::Rest) == SimLod::Rest);
    CHECK(select_sim_lod(31, 1, 24, SimLod::Rest) == SimLod::Half);
    // Quality scales the distance; 0 keeps simulating however small; bad input is far away.
    CHECK(select_sim_lod(60, 2, 24, SimLod::Full) == SimLod::Full);
    CHECK(select_sim_lod(1, 1, 0, SimLod::Full) == SimLod::Half);
    CHECK(select_sim_lod(std::nanf(""), 1, 24, SimLod::Full) == SimLod::Rest);

    SimSettings s;
    s.substeps = 4, s.global_stiffness = 0.1f, s.local_stiffness = 0.5f;
    const SimSettings h = sim_lod_settings(s, SimLod::Half);
    CHECK(h.substeps == 2);
    // The pulls stay as authored: GuideSim::step compounds them for the longer substep (ADR-1000).
    CHECK(h.global_stiffness == doctest::Approx(0.1f));
    CHECK(h.local_stiffness == doctest::Approx(0.5f));
    CHECK_FALSE(h.kinematic);
    s.substeps = 3;
    CHECK(sim_lod_settings(s, SimLod::Half).substeps == 2);
    s.substeps = 1;
    CHECK(sim_lod_settings(s, SimLod::Half).substeps == 1);
    CHECK(sim_lod_settings(s, SimLod::Rest).kinematic);
    CHECK(sim_lod_settings(s, SimLod::Full).substeps == 1);
}

TEST_CASE("groom component: half-rate simulation drapes and swings like the full one") {
    GroomComponent c;
    c.regions = "scalp";
    c.density_scale = 0.25f;
    const Groom g = build_component_groom(c);
    REQUIRE(!g.layers.empty());
    const SimSettings full;
    const SimSettings half = sim_lod_settings(full, SimLod::Half);
    REQUIRE(half.substeps == 1);
    GuideSim a, b;
    a.reset(g.layers[0], Attachment{});
    b.reset(g.layers[0], Attachment{});
    const Sphere head{{0, 0, 0}, c.head_radius * 0.97f};
    float worst = 0, mean = 0, travel = 0;
    std::size_t count = 0;
    std::vector<Vec3> start(a.positions().begin(), a.positions().end());
    for (int f = 0; f < 180; ++f) {
        // Settle for a second, then turn the head back and forth for two.
        const float t = static_cast<float>(f) / 60.0f;
        const float yaw = t > 1 ? 0.6f * std::sin((t - 1) * 4.0f) : 0.0f;
        const Attachment at{{}, math::Quat::axis_angle({0, 1, 0}, yaw), 1.0f};
        a.step(1.0f / 60, at, full, std::span(&head, 1));
        b.step(1.0f / 60, at, half, std::span(&head, 1));
    }
    const auto pa = a.positions(), pb = b.positions();
    for (std::size_t i = 0; i < pa.size(); ++i) {
        const float d = math::length(pa[i] - pb[i]);
        worst = std::max(worst, d), mean += d, ++count;
        travel = std::max(travel, math::length(pa[i] - start[i]));
    }
    mean /= static_cast<float>(count);
    MESSAGE("half vs full: mean " << mean * 1000 << " mm, worst " << worst * 1000 << " mm, travel " << travel * 1000 << " mm");
    CHECK(travel > 0.02f);  // the head turn really moved the hair
    CHECK(mean < 0.05f * travel); // 3.5 mm of 102 mm; 7.7 mm without compounding the stiffness
}

TEST_CASE("groom component: parallel deform matches the serial result") {
    GroomComponent c;
    c.regions = "scalp";
    c.density_scale = 0.3f;
    const Groom g = build_component_groom(c);
    REQUIRE(!g.layers.empty());
    const Layer& l = g.layers[0];
    REQUIRE(l.strands.size() > 1000);
    const auto guides = guide_points(l);
    StrandBuffer serial, parallel;
    deform_strands(l, guides, {}, serial);
    jobs::JobSystem jobs(3);
    deform_strands(l, guides, {}, parallel, &jobs);
    REQUIRE(serial.points.size() == parallel.points.size());
    bool same = true;
    for (std::size_t i = 0; i < serial.points.size(); ++i)
        same &= serial.points[i].x == parallel.points[i].x && serial.points[i].y == parallel.points[i].y &&
                serial.points[i].z == parallel.points[i].z && serial.points[i].w == parallel.points[i].w;
    CHECK(same);
}
