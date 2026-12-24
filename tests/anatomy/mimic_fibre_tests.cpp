// SPDX-License-Identifier: Apache-2.0
// Gamut MIMIC scalp hair as fibres (ADR-0783).
#include "gamut/anatomy/mimic.hpp"

#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>

using namespace gamut;
using namespace gamut::anatomy;
using math::Vec3;

namespace {
// Distance from p to triangle abc (Ericson, Real-Time Collision Detection 5.1.5).
float point_triangle(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    using math::dot, math::length;
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return length(p - a);
    const Vec3 bp = p - b;
    const float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return length(p - b);
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return length(p - (a + ab * (d1 / (d1 - d3))));
    const Vec3 cp = p - c;
    const float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return length(p - c);
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return length(p - (a + ac * (d2 / (d2 - d6))));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return length(p - (b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)))));
    const float den = 1 / (va + vb + vc);
    return length(p - (a + ab * (vb * den) + ac * (vc * den)));
}
} // namespace

TEST_CASE("MIMIC: hair fibres grow from the scalp, deterministically, without touching add_hair") {
    const Body base = mimic::generate();
    mimic::HairFibres none;
    {
        mimic::HairOptions o;
        o.style = mimic::HairStyle::None;
        CHECK_FALSE(mimic::grow_hair_fibres(base, o, none));
        CHECK_FALSE(mimic::grow_hair_fibres(generate(BodyParams{}), mimic::HairOptions{}, none)); // non-MIMIC
    }
    const std::vector<float> mask = mimic::scalp_mask(base);
    float top = -1e9f;
    for (std::uint32_t v = 0; v < mimic::info().vertices; ++v) top = std::max(top, base.positions[v].y);

    for (const auto style : {mimic::HairStyle::Crop, mimic::HairStyle::Bob, mimic::HairStyle::Long}) {
        CAPTURE(int(style));
        mimic::HairOptions o;
        o.style = style;
        mimic::FibreOptions fo;
        fo.density = 0.1f; // 10 000 fibres keeps the test fast
        mimic::HairFibres f;
        const auto t0 = std::chrono::steady_clock::now();
        REQUIRE(mimic::grow_hair_fibres(base, o, f, fo));
        MESSAGE("fibres " << f.fibres() << " in " << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() << " ms");
        CHECK(f.fibres() > 5000);
        CHECK(f.fibres() < 20000);
        REQUIRE(f.first.back() == f.points.size());
        CHECK(f.radius.size() == f.points.size());
        CHECK(f.skin_joints.size() == f.points.size());
        CHECK(f.skin_weights.size() == f.points.size());
        CHECK(f.color.size() == f.fibres());
        CHECK(f.layer.size() == f.fibres());

        // Roots sit on the scalp: within 2 mm of a triangle the scalp mask covers.
        int far_roots = 0, sampled = 0;
        for (std::size_t i = 0; i < f.fibres(); i += 199, ++sampled) {
            const Vec3 r = f.points[f.first[i]];
            float best = 1e9f;
            for (std::size_t t = 0; t + 2 < base.indices.size(); t += 3) {
                const std::uint32_t A = base.indices[t], B = base.indices[t + 1], C = base.indices[t + 2];
                if (A >= mimic::info().vertices || B >= mimic::info().vertices || C >= mimic::info().vertices) continue;
                if (mask[A] <= 0.0f && mask[B] <= 0.0f && mask[C] <= 0.0f) continue;
                best = std::min(best, point_triangle(r, base.positions[A], base.positions[B], base.positions[C]));
            }
            if (best > 0.002f) ++far_roots;
        }
        CHECK(far_roots * 50 <= sampled); // at most 2 %
        // Fibres taper and never rise far above the crown.
        for (std::size_t i = 0; i < f.fibres(); i += 31) {
            const std::uint32_t a = f.first[i], b = f.first[i + 1];
            REQUIRE(b - a >= 2);
            CHECK(f.radius[b - 1] < f.radius[a]);
            for (std::uint32_t k = a; k < b; ++k) CHECK(f.points[k].y < top + 0.06f);
            for (std::uint32_t k = a; k < b; ++k) {
                float w = 0;
                for (const float x : f.skin_weights[k]) w += x;
                CHECK(w == doctest::Approx(1.0f).epsilon(0.01));
            }
        }
        mimic::HairFibres again;
        REQUIRE(mimic::grow_hair_fibres(base, o, again, fo));
        CHECK(again.points == f.points);
        CHECK(again.first == f.first);
    }
    // More density, more fibres; add_hair output is unaffected by growing fibres.
    mimic::HairOptions o;
    o.style = mimic::HairStyle::Bob;
    mimic::FibreOptions lo, hi;
    lo.density = 0.05f, hi.density = 0.2f;
    mimic::HairFibres a, b;
    REQUIRE(mimic::grow_hair_fibres(base, o, a, lo));
    REQUIRE(mimic::grow_hair_fibres(base, o, b, hi));
    CHECK(b.fibres() > a.fibres() * 3);
    Body c1 = base, c2 = base;
    REQUIRE(mimic::add_hair(c1, o));
    mimic::HairFibres tmp;
    REQUIRE(mimic::grow_hair_fibres(c2, o, tmp, lo));
    REQUIRE(mimic::add_hair(c2, o));
    CHECK(c1.positions == c2.positions);
    CHECK(c1.indices == c2.indices);
}
