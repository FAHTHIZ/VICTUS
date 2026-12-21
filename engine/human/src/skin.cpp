// SPDX-License-Identifier: Apache-2.0
// Spectral skin complexion (ADR-0584). Adapted from Humanoit's src/skin/spectrum.js
// (https://github.com/azakhary/humanoit, commit 7c9c8984, MIT License, Copyright (c) 2026 Avetis
// Zakharyan and Humanoit contributors; notice in third_party/humanoit/LICENSE).
//
// Hemoglobin molar extinction (cm^-1/M), 400..700 nm in 10 nm steps: Scott Prahl, Oregon Medical
// Laser Center, https://omlc.org/spectra/hemoglobin/summary.html (Gratzer and Kollias data).
// CIE 1931 colour matching: the multi-lobe analytic fit of Wyman, Sloan and Shirley (JCGT 2013).
// Melanin absorption: the eumelanin and pheomelanin power laws of Donner and Jensen (2006).
#include "victus/human/human.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace victus::human {
namespace {

constexpr std::size_t kBands = 31;
constexpr std::array<double, kBands> kOxy{266232, 466840, 480360, 246072, 102580, 62816, 44480, 33209.2, 26629.2, 23684.4, 20932.8,
                                          20035.2, 24202.4, 39956.8, 53236, 43016, 32613.2, 44496, 50104, 14400.8, 3200, 1506,
                                          942, 610, 442, 368, 319.6, 294, 277.6, 276, 290};
constexpr std::array<double, kBands> kDeoxy{223296, 303956, 407560, 528600, 413280, 103292, 23388.8, 16156.4, 14550, 16684, 20862,
                                            25773.6, 31589.6, 39036.4, 46592, 53412, 53788, 45072, 37020, 28324.4, 14677.2,
                                            9443.6, 6509.6, 5148.8, 4345.2, 3750.12, 3226.56, 2795.12, 2407.92, 2051.96, 1794.28};

struct Band {
    double x, y, z;    // CIE colour matching at this wavelength
    double eu, ph;     // eumelanin and pheomelanin absorption (per mm at full concentration)
    double oxy, deoxy; // hemoglobin extinction
};

struct Bands {
    std::array<Band, kBands> b{};
    double y_sum{0}; // equal-energy white's Y, so a perfect reflector gives Y = 1
};

const Bands& bands() {
    static const Bands table = [] {
        Bands t;
        for (std::size_t i = 0; i < kBands; ++i) {
            const double w = 400.0 + 10.0 * static_cast<double>(i);
            const auto bell = [w](double m, double a, double b) {
                const double d = (w - m) * (w < m ? a : b);
                return std::exp(-0.5 * d * d);
            };
            Band& band = t.b[i];
            band.x = 1.056 * bell(599.8, 0.0264, 0.0323) + 0.362 * bell(442.0, 0.0624, 0.0374) - 0.065 * bell(501.1, 0.049, 0.0382);
            band.y = 0.821 * bell(568.8, 0.0213, 0.0247) + 0.286 * bell(530.9, 0.0613, 0.0322);
            band.z = 1.217 * bell(437.0, 0.0845, 0.0278) + 0.681 * bell(459.0, 0.0385, 0.0725);
            band.eu = 6.6e10 * std::pow(w, -3.33);
            band.ph = 2.9e14 * std::pow(w, -4.75);
            band.oxy = kOxy[i];
            band.deoxy = kDeoxy[i];
            t.y_sum += band.y;
        }
        return t;
    }();
    return table;
}

std::array<double, 3> integrate(double melanin, double pheo, double depth_mm, double blood, double oxygen) {
    const Bands& t = bands();
    // 150 g/L whole-blood hemoglobin over its 64,500 g/mol molar mass, with ln(10) turning
    // decadic extinction into natural absorption (Humanoit's constant).
    constexpr double kHemoglobin = 2.302585092994046 * 150.0 / 645000.0;
    double X = 0, Y = 0, Z = 0;
    for (const Band& b : t.b) {
        const double epidermis = 2.0 * depth_mm * melanin * (b.eu + (b.ph - b.eu) * pheo);
        const double dermis = blood * (b.deoxy + (b.oxy - b.deoxy) * oxygen) * kHemoglobin;
        // Short and long optical paths through the dermis limit saturation in the blue band.
        const double r = std::exp(-epidermis) * (0.37 * std::exp(-0.42 * dermis) + 0.63 * std::exp(-2.4 * dermis));
        X += b.x * r, Y += b.y * r, Z += b.z * r;
    }
    X /= t.y_sum, Y /= t.y_sum, Z /= t.y_sum;
    return {3.2406 * X - 1.5372 * Y - 0.4986 * Z, -0.9689 * X + 1.8758 * Y + 0.0415 * Z, 0.0557 * X - 0.204 * Y + 1.057 * Z};
}

float fin(float v, float fallback, float lo, float hi) noexcept { return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback; }

float to_srgb(float c) noexcept {
    c = std::clamp(c, 0.0f, 1.0f);
    return c <= 0.0031308f ? 12.92f * c : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}

// Melanin of the reference skin for a base tone: lighter tones (high sRGB red) carry less.
double base_melanin(float base_red_srgb) noexcept {
    const double k = 1.0 - std::clamp(static_cast<double>(base_red_srgb), 0.0, 1.0);
    return 0.036 + 0.145 * k * k * k;
}

constexpr double kBloodVolume = 0.012; // dermal blood volume fraction at blood = 0.35
} // namespace

SkinComplexion clamp_complexion(const SkinComplexion& c) noexcept {
    const SkinComplexion d;
    SkinComplexion o;
    o.melanin = fin(c.melanin, d.melanin, -1.0f, 1.0f);
    o.pheomelanin = fin(c.pheomelanin, d.pheomelanin, 0.0f, 1.0f);
    o.epidermis_mm = fin(c.epidermis_mm, d.epidermis_mm, 0.035f, 0.16f);
    o.blood = fin(c.blood, d.blood, 0.0f, 1.0f);
    o.oxygenation = fin(c.oxygenation, d.oxygenation, 0.0f, 1.0f);
    o.warmth = fin(c.warmth, d.warmth, -1.0f, 1.0f);
    o.olive = fin(c.olive, d.olive, -1.0f, 1.0f);
    return o;
}

math::Vec3 skin_reflectance(float melanin_fraction, float pheomelanin, float epidermis_mm, float blood_fraction,
                            float oxygenation) noexcept {
    const auto pos = [](float v) { return std::isfinite(v) ? std::max(v, 0.0f) : 0.0f; };
    const auto rgb = integrate(pos(melanin_fraction), std::clamp(pos(pheomelanin), 0.0f, 1.0f), pos(epidermis_mm), pos(blood_fraction),
                               std::clamp(pos(oxygenation), 0.0f, 1.0f));
    const auto c = [](double v) { return static_cast<float>(std::clamp(v, 0.0, 1.0)); };
    return {c(rgb[0]), c(rgb[1]), c(rgb[2])};
}

math::Vec3 complexion_gain(const SkinComplexion& in, float base_red_srgb) noexcept {
    const SkinComplexion s = clamp_complexion(in);
    const SkinComplexion d;
    const double m = base_melanin(std::isfinite(base_red_srgb) ? base_red_srgb : 0.5f);
    const double blood = kBloodVolume / static_cast<double>(d.blood);
    const auto ref = integrate(m, d.pheomelanin, d.epidermis_mm, kBloodVolume, d.oxygenation);
    const double mel = s.melanin;
    // Lightening removes up to 98 % of the reference melanin; deepening adds up to 0.32.
    const auto rgb = integrate(m + (mel < 0 ? m * 0.98 : 0.32) * mel, s.pheomelanin, s.epidermis_mm, s.blood * blood, s.oxygenation);
    const double warmth = s.warmth * 0.3, olive = s.olive * 0.2;
    const std::array<double, 3> tint{warmth - 0.45 * olive, olive, -warmth - 0.55 * olive};
    // The base tone already includes the reference absorption. Extra chroma is compressed in log
    // space as optical depth grows, which avoids orange clipping and a blue cast at the light end.
    std::array<double, 3> ratio{};
    for (std::size_t i = 0; i < 3; ++i) ratio[i] = std::log(std::max(0.006, rgb[i] / std::max(ref[i], 1e-9)));
    const double mean = 0.27 * ratio[0] + 0.63 * ratio[1] + 0.10 * ratio[2];
    const double chroma = 0.56 / (1.0 + 0.64 * std::abs(mean));
    const auto g = [&](std::size_t i) { return static_cast<float>(std::exp(mean + chroma * (ratio[i] - mean) + tint[i])); };
    return {g(0), g(1), g(2)};
}

math::Vec3 apply_complexion(math::Vec3 base, const SkinComplexion& c) noexcept {
    const auto ok = [](float v) { return std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.0f; };
    base = {ok(base.x), ok(base.y), ok(base.z)};
    if (clamp_complexion(c) == SkinComplexion{}) return base;
    const math::Vec3 g = complexion_gain(c, to_srgb(base.x));
    return {ok(base.x * g.x), ok(base.y * g.y), ok(base.z * g.z)};
}

} // namespace victus::human
