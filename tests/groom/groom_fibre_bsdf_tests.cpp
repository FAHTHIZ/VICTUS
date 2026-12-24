// SPDX-License-Identifier: Apache-2.0
// Gamut reference fibre BSDF (Chiang et al. 2016 / d'Eon et al. 2011, ADR-1040).
#include "gamut/groom/fibre_bsdf.hpp"

#include <doctest.h>

#include <cmath>
#include <random>

using namespace gamut::groom::fibre;
using gamut::math::Vec3;

namespace {

// Monte Carlo integral of f |cos theta_i| over the sphere of incident directions (and over h).
float albedo(const Lobes& L, Vec3 wo, unsigned seed, int n = 200000) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    const Vec3 t{1, 0, 0};
    double s = 0;
    for (int i = 0; i < n; ++i) {
        const float z = 2 * u(rng) - 1, ph = 2 * kPi * u(rng), q = std::sqrt(1 - z * z);
        const Vec3 wi{z, q * std::cos(ph), q * std::sin(ph)};
        s += eval(L, t, wo, wi, 2 * u(rng) - 1).avg();
    }
    return float(s / n * 4 * kPi);
}

} // namespace

TEST_CASE("fibre BSDF: a non-absorbing fibre conserves energy (white furnace)") {
    for (const float bm : {0.1f, 0.3f, 0.7f})
        for (const float th : {0.0f, 0.6f, 1.2f}) {
            Params p;
            p.sigma_a = {0, 0, 0};
            p.beta_m = bm;
            const float e = albedo(prepare(p), Vec3{std::sin(th), std::cos(th), 0}, 7u);
            CAPTURE(bm);
            CAPTURE(th);
            CHECK(e == doctest::Approx(1.0f).epsilon(0.04));
        }
}

TEST_CASE("fibre BSDF: absorption only removes energy and darker fibres reflect less") {
    Params light, dark;
    light.sigma_a = absorption_from_color({0.6f, 0.45f, 0.3f}, light.beta_n);
    dark.sigma_a = absorption_from_color({0.05f, 0.04f, 0.04f}, dark.beta_n);
    const Vec3 wo{0.3f, 0.95f, 0.0f};
    const float el = albedo(prepare(light), wo, 3u, 100000), ed = albedo(prepare(dark), wo, 3u, 100000);
    CHECK(el < 1.0f);
    CHECK(ed < el);
    CHECK(ed > 0.03f); // the R lobe survives any absorption
}

TEST_CASE("fibre BSDF: absorption_from_color is monotonic and melanin is ordered") {
    const Rgb a = absorption_from_color({0.1f, 0.1f, 0.1f}, 0.3f), b = absorption_from_color({0.5f, 0.5f, 0.5f}, 0.3f);
    CHECK(a.r > b.r);
    CHECK(b.r > 0.0f);
    const Rgb m = absorption_from_melanin(1.0f, 0.0f);
    CHECK(m.r < m.g);
    CHECK(m.g < m.b); // eumelanin absorbs blue most: brown hair
}

TEST_CASE("fibre BSDF: eval is finite and non-negative; eval_wide averages h") {
    Params p;
    const Lobes L = prepare(p);
    std::mt19937 rng(11);
    std::uniform_real_distribution<float> u(-1.0f, 1.0f);
    for (int i = 0; i < 2000; ++i) {
        Vec3 wo{u(rng), u(rng), u(rng)}, wi{u(rng), u(rng), u(rng)};
        const float lo = std::sqrt(wo.x * wo.x + wo.y * wo.y + wo.z * wo.z), li = std::sqrt(wi.x * wi.x + wi.y * wi.y + wi.z * wi.z);
        if (lo < 1e-3f || li < 1e-3f) continue;
        wo = wo / lo, wi = wi / li;
        const Rgb f = eval(L, {1, 0, 0}, wo, wi, u(rng)), w = eval_wide(L, {1, 0, 0}, wo, wi);
        CHECK(std::isfinite(f.r));
        CHECK(f.r >= 0.0f);
        CHECK(std::isfinite(w.b));
        CHECK(w.b >= 0.0f);
    }
}
