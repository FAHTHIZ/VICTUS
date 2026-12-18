// SPDX-License-Identifier: Apache-2.0
#include "victus/render/white_balance.hpp"

#include <algorithm>
#include <cmath>

namespace victus::render {
namespace {

using M3 = std::array<double, 9>;
using V3 = std::array<double, 3>;

M3 mul(const M3& a, const M3& b) {
    M3 r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            r[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
    return r;
}
V3 mul(const M3& a, const V3& v) {
    return {a[0] * v[0] + a[1] * v[1] + a[2] * v[2], a[3] * v[0] + a[4] * v[1] + a[5] * v[2],
            a[6] * v[0] + a[7] * v[1] + a[8] * v[2]};
}

// Bradford cone response and its inverse (Lam 1985; as used by ICC and Lindbloom).
constexpr M3 kBradford{0.8951, 0.2664, -0.1614, -0.7502, 1.7135, 0.0367, 0.0389, -0.0685, 1.0296};
constexpr M3 kBradfordInv{0.9869929, -0.1470543, 0.1599627, 0.4323053, 0.5183603,
                          0.0492912, -0.0085287, 0.0400428, 0.9684867};
// Linear sRGB (D65) <-> CIE XYZ (IEC 61966-2-1).
constexpr M3 kRgbToXyz{0.4124564, 0.3575761, 0.1804375, 0.2126729, 0.7151522,
                       0.0721750, 0.0193339, 0.1191920, 0.9503041};
constexpr M3 kXyzToRgb{3.2404542, -1.5371385, -0.4985314, -0.9692660, 1.8760108,
                       0.0415560, 0.0556434, -0.2040259, 1.0572252};
constexpr double kD65x = 0.31271, kD65y = 0.32902;

double clamp_k(float kelvin) {
    const double k = std::isfinite(kelvin) ? static_cast<double>(kelvin) : 6500.0;
    return std::clamp(k, 1667.0, 25000.0);
}

std::array<double, 2> locus_xy(double t) {
    const double t2 = t * t, t3 = t2 * t;
    const double x = t <= 4000.0 ? -0.2661239e9 / t3 - 0.2343589e6 / t2 + 0.8776956e3 / t + 0.179910
                                 : -3.0258469e9 / t3 + 2.1070379e6 / t2 + 0.2226347e3 / t + 0.240390;
    const double x2 = x * x, x3 = x2 * x;
    double y;
    if (t <= 2222.0) y = -1.1063814 * x3 - 1.34811020 * x2 + 2.18555832 * x - 0.20219683;
    else if (t <= 4000.0) y = -0.9549476 * x3 - 1.37418593 * x2 + 2.09137015 * x - 0.16748867;
    else y = 3.0817580 * x3 - 5.87338670 * x2 + 3.75112997 * x - 0.37001483;
    return {x, y};
}
// CIE 1931 xy <-> CIE 1960 uv.
std::array<double, 2> xy_to_uv(std::array<double, 2> p) {
    const double d = -2.0 * p[0] + 12.0 * p[1] + 3.0;
    return {4.0 * p[0] / d, 6.0 * p[1] / d};
}
std::array<double, 2> uv_to_xy(std::array<double, 2> p) {
    const double d = 2.0 * p[0] - 8.0 * p[1] + 4.0;
    return {3.0 * p[0] / d, 2.0 * p[1] / d};
}

// The white to balance away: the Planckian point at `t`, then moved by the tint along the locus
// normal towards green. The Planckian 6500 K point sits about 0.003 uv below D65 (daylight is
// slightly green of a blackbody), so an offset that makes 6500 K exactly D65 fades in from 3000 K
// (incandescent light is Planckian; balancing 2700 K to the locus makes a bulb exactly neutral)
// up to 6500 K and stays constant above it, tracking the daylight locus.
std::array<double, 2> source_white_xy(double t, double tint) {
    const auto at = xy_to_uv(locus_xy(t));
    const auto ref = xy_to_uv(locus_xy(6500.0));
    const auto d65 = xy_to_uv({kD65x, kD65y});
    double w = std::clamp((t - 3000.0) / (6500.0 - 3000.0), 0.0, 1.0);
    w = w * w * (3.0 - 2.0 * w);
    std::array<double, 2> uv{at[0] + (d65[0] - ref[0]) * w, at[1] + (d65[1] - ref[1]) * w};
    if (tint != 0.0) {
        const double h = std::max(1.0, t * 0.01);
        const auto a = xy_to_uv(locus_xy(std::max(1667.0, t - h)));
        const auto b = xy_to_uv(locus_xy(std::min(25000.0, t + h)));
        double nu = -(b[1] - a[1]), nv = b[0] - a[0];
        if (nv < 0.0) { nu = -nu; nv = -nv; } // towards green (larger v)
        const double len = std::sqrt(nu * nu + nv * nv);
        if (len > 0.0) {
            uv[0] += nu / len * 0.02 * tint;
            uv[1] += nv / len * 0.02 * tint;
        }
    }
    return uv_to_xy(uv);
}

V3 xyz_of(std::array<double, 2> xy) { return {xy[0] / xy[1], 1.0, (1.0 - xy[0] - xy[1]) / xy[1]}; }

} // namespace

std::array<float, 2> planckian_xy(float kelvin) noexcept {
    const auto p = locus_xy(clamp_k(kelvin));
    return {static_cast<float>(p[0]), static_cast<float>(p[1])};
}

bool white_balance_is_identity(float kelvin, float tint) noexcept {
    const double t = clamp_k(kelvin);
    const double g = std::isfinite(tint) ? std::clamp(static_cast<double>(tint), -1.0, 1.0) : 0.0;
    return std::abs(t - 6500.0) < 0.5 && std::abs(g) < 1e-4;
}

WhiteBalanceMatrix white_balance_matrix(float kelvin, float tint) noexcept {
    if (white_balance_is_identity(kelvin, tint)) return {1, 0, 0, 0, 1, 0, 0, 0, 1};
    const double t = clamp_k(kelvin);
    const double g = std::isfinite(tint) ? std::clamp(static_cast<double>(tint), -1.0, 1.0) : 0.0;
    const V3 src = mul(kBradford, xyz_of(source_white_xy(t, g)));
    const V3 dst = mul(kBradford, xyz_of({kD65x, kD65y}));
    const M3 scale{dst[0] / src[0], 0, 0, 0, dst[1] / src[1], 0, 0, 0, dst[2] / src[2]};
    const M3 m = mul(kXyzToRgb, mul(kBradfordInv, mul(scale, mul(kBradford, kRgbToXyz))));
    WhiteBalanceMatrix out{};
    for (int i = 0; i < 9; ++i) out[i] = static_cast<float>(m[i]);
    return out;
}

} // namespace victus::render
