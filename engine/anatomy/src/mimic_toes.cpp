// SPDX-License-Identifier: Apache-2.0
// MIMIC toes (ADR-0642). MHR's LOD 1 forefoot is a mitten: about 7 mm edges and no separation
// between the toes. At asset load mimic.cpp refines the toe zone twice (clefts and tips) or once
// (the rest of the zone), interpolating every per-position attribute, and this file sculpts the
// refined rest surface into five toes:
//   - each toe's cross-section is rounded (a superellipse in the lateral coordinate), pinching
//     the dorsal and plantar surfaces towards the local mid-height at the clefts, which leaves a
//     thin web between neighbouring toes as on a real foot standing at rest;
//   - the pinch starts at a web line behind the front contour (hallux 30 mm, lesser toes 24 to
//     16 mm, scaled with foot length) and ramps in over 8 mm;
//   - in plan view each tip is rounded by pulling the front surface back towards the clefts.
// All of this is a rest-surface change: identity, proportion and expression deltas still apply
// on top, so every body keeps vertex correspondence. Nothing here comes from a third-party mesh.
#include "toes_internal.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace gamut::anatomy::detail {
namespace {

using math::Vec3;

constexpr float kMm = 0.001f;
// Toe boundaries as fractions of the forefoot width at the web line, medial (hallux) to lateral.
constexpr std::array<float, kToes + 1> kEdge = {0.0f, 0.34f, 0.53f, 0.70f, 0.855f, 1.0f};
// Visible toe length beyond the web, at a 255 mm foot.
constexpr std::array<float, kToes> kLength = {30.0f, 24.0f, 22.0f, 19.0f, 16.0f};
constexpr float kPinchMin = 0.12f; // thickness left at a cleft (fraction of the local section)

float smoothstep(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

} // namespace

bool ToeField::near(Vec3 p) const {
    if (!ok) return false;
    if (p.x * side < 0.03f) return false;
    if (p.y > mtp.y + 0.05f * scale) return false;
    const float s = s_of(p), u = u_of(p);
    return s > -0.035f * scale && u > u0 - 0.02f && u < u1 + 0.02f;
}

float ToeField::tip_at(float u) const {
    const float t = std::clamp((u - u0) / std::max(1e-4f, u1 - u0), 0.0f, 1.0f) * float(kToeBins - 1);
    const int i = std::min(int(t), kToeBins - 2);
    const float a = t - float(i);
    return tip[std::size_t(i)] * (1 - a) + tip[std::size_t(i + 1)] * a;
}

float ToeField::web_at(float u) const {
    // Piecewise linear toe length between toe centres.
    std::array<float, kToes> c{};
    for (int k = 0; k < kToes; ++k)
        c[std::size_t(k)] = 0.5f * (edge[std::size_t(k)] + edge[std::size_t(k + 1)]);
    float len = kLength[0];
    if (u >= c[kToes - 1]) {
        len = kLength[kToes - 1];
    } else if (u > c[0]) {
        for (int k = 0; k + 1 < kToes; ++k) {
            if (u <= c[std::size_t(k + 1)]) {
                const float a = (u - c[std::size_t(k)]) / std::max(1e-5f, c[std::size_t(k + 1)] - c[std::size_t(k)]);
                len = kLength[std::size_t(k)] * (1 - a) + kLength[std::size_t(k + 1)] * a;
                break;
            }
        }
    }
    return tip_at(u) - len * kMm * scale;
}

int ToeField::toe_at(float u, float& xhat) const {
    int k = 0;
    while (k < kToes - 1 && u > edge[std::size_t(k + 1)])
        ++k;
    const float a = edge[std::size_t(k)], b = edge[std::size_t(k + 1)];
    xhat = std::clamp((u - 0.5f * (a + b)) / std::max(1e-5f, 0.5f * (b - a)), -1.5f, 1.5f);
    return k;
}

ToeField toe_field(std::span<const Vec3> pos, Vec3 toe_joint, Vec3 foot_joint, float side) {
    ToeField F;
    F.side = side;
    F.mtp = toe_joint;
    Vec3 f = toe_joint - foot_joint;
    f.y = 0;
    const float fl = std::sqrt(math::dot(f, f));
    if (fl < 1e-4f) return F;
    F.f = f * (1.0f / fl);
    F.l = Vec3{F.f.z, 0, -F.f.x} * side;
    // Foot length (heel to tip) for scaling, from the foot's own vertices.
    float smin = 1e9f, smax = -1e9f;
    std::vector<std::uint32_t> fore;
    for (std::uint32_t i = 0; i < pos.size(); ++i) {
        const Vec3 p = pos[i];
        if (p.x * side < 0.03f || p.y > toe_joint.y + 0.06f) continue;
        const float u = math::dot(p - toe_joint, F.l);
        if (std::abs(u) > 0.08f) continue;
        const float s = math::dot(p - toe_joint, F.f);
        if (s < -0.25f) continue;
        smin = std::min(smin, s);
        smax = std::max(smax, s);
        if (s > -0.01f) fore.push_back(i);
    }
    if (fore.size() < 20 || smax - smin < 0.1f) return F;
    F.scale = (smax - smin) / 0.255f;
    // Forefoot width a little behind the front (where the toes sit side by side).
    const float s_w = smax - 0.032f * F.scale;
    F.u0 = 1e9f;
    F.u1 = -1e9f;
    for (const std::uint32_t i : fore) {
        const float s = math::dot(pos[i] - toe_joint, F.f);
        if (std::abs(s - s_w) > 0.004f * F.scale) continue;
        const float u = math::dot(pos[i] - toe_joint, F.l);
        F.u0 = std::min(F.u0, u);
        F.u1 = std::max(F.u1, u);
    }
    if (!(F.u1 - F.u0 > 0.04f)) return F;
    for (int k = 0; k <= kToes; ++k)
        F.edge[std::size_t(k)] = F.u0 + kEdge[std::size_t(k)] * (F.u1 - F.u0);
    // Front contour per lateral bin, smoothed; empty bins borrow from neighbours.
    std::array<float, kToeBins> tip{};
    tip.fill(-1e9f);
    for (const std::uint32_t i : fore) {
        const float u = math::dot(pos[i] - toe_joint, F.l);
        const float t = (u - F.u0) / (F.u1 - F.u0) * float(kToeBins - 1);
        const int b = int(std::lround(t));
        if (b < 0 || b >= kToeBins) continue;
        tip[std::size_t(b)] = std::max(tip[std::size_t(b)], math::dot(pos[i] - toe_joint, F.f));
    }
    for (int pass = 0; pass < kToeBins; ++pass) {
        bool missing = false;
        for (int b = 0; b < kToeBins; ++b) {
            if (tip[std::size_t(b)] > -1e8f) continue;
            missing = true;
            const float l = b > 0 ? tip[std::size_t(b - 1)] : -1e9f,
                        r = b + 1 < kToeBins ? tip[std::size_t(b + 1)] : -1e9f;
            if (l > -1e8f || r > -1e8f) tip[std::size_t(b)] = std::max(l, r);
        }
        if (!missing) break;
    }
    for (int pass = 0; pass < 3; ++pass) {
        std::array<float, kToeBins> t2 = tip;
        for (int b = 1; b + 1 < kToeBins; ++b)
            t2[std::size_t(b)] =
                0.25f * tip[std::size_t(b - 1)] + 0.5f * tip[std::size_t(b)] + 0.25f * tip[std::size_t(b + 1)];
        tip = t2;
    }
    F.tip = tip;
    F.ok = true;
    return F;
}

int toe_refine_level(const ToeField& F, Vec3 p) {
    if (!F.near(p)) return 0;
    const float s = F.s_of(p), u = F.u_of(p);
    const float web = F.web_at(u);
    if (s < web - 0.007f * F.scale) return 0;
    float xhat = 0;
    const int k = F.toe_at(u, xhat);
    const bool outer = (k == 0 && xhat < 0) || (k == kToes - 1 && xhat > 0);
    const bool cleft = !outer && std::abs(xhat) > 0.45f && s > web - 0.005f * F.scale;
    const bool front = s > F.tip_at(u) - 0.008f * F.scale;
    return cleft || front ? 2 : 1;
}

void sculpt_toes(const ToeField& F, std::vector<Vec3>& pos, std::span<const std::uint32_t> tri) {
    if (!F.ok) return;
    const float sc = F.scale;
    std::vector<std::uint32_t> V;
    for (std::uint32_t i = 0; i < pos.size(); ++i)
        if (F.near(pos[i]) && F.s_of(pos[i]) > F.web_at(F.u_of(pos[i])) - 0.012f * sc) V.push_back(i);
    // Mid-height of the local section on a 2.5 mm (s, u) grid, smoothed over neighbours.
    const float cell = 0.0025f * sc;
    const auto key = [&](int a, int b) { return (std::int64_t(a) << 32) ^ std::int64_t(std::uint32_t(b)); };
    struct Cell {
        float lo{1e9f}, hi{-1e9f};
    };
    std::unordered_map<std::int64_t, Cell> grid;
    for (const std::uint32_t i : V) {
        const int a = int(std::floor(F.s_of(pos[i]) / cell)), b = int(std::floor(F.u_of(pos[i]) / cell));
        Cell& c = grid[key(a, b)];
        c.lo = std::min(c.lo, pos[i].y);
        c.hi = std::max(c.hi, pos[i].y);
    }
    // Cell mid-heights (only cells that hold both surfaces), smoothed, sampled bilinearly
    // between cell centres so the pinch has no steps at cell borders.
    std::unordered_map<std::int64_t, float> mids;
    for (const auto& [k, c] : grid) {
        const int a = int(k >> 32), b = int(std::int32_t(std::uint32_t(k & 0xffffffffu)));
        float acc = 0, w = 0;
        for (int da = -1; da <= 1; ++da)
            for (int db = -1; db <= 1; ++db) {
                const auto it = grid.find(key(a + da, b + db));
                if (it == grid.end() || it->second.hi - it->second.lo < 0.002f * sc) continue;
                const float kw = (da == 0 && db == 0) ? 2.0f : 1.0f;
                acc += 0.5f * (it->second.lo + it->second.hi) * kw;
                w += kw;
            }
        if (w > 0) mids.emplace(k, acc / w);
    }
    const auto mid = [&](Vec3 p) {
        const float fs = F.s_of(p) / cell - 0.5f, fu = F.u_of(p) / cell - 0.5f;
        const int a = int(std::floor(fs)), b = int(std::floor(fu));
        const float ta = fs - float(a), tb = fu - float(b);
        float acc = 0, w = 0;
        for (int da = 0; da <= 1; ++da)
            for (int db = 0; db <= 1; ++db) {
                const auto it = mids.find(key(a + da, b + db));
                if (it == mids.end()) continue;
                const float kw = (da ? ta : 1 - ta) * (db ? tb : 1 - tb) + 1e-4f;
                acc += it->second * kw;
                w += kw;
            }
        return w > 0 ? acc / w : p.y;
    };
    std::vector<Vec3> disp(V.size());
    for (std::size_t n = 0; n < V.size(); ++n) {
        Vec3 p = pos[V[n]];
        const float s = F.s_of(p), u = F.u_of(p);
        float xhat = 0;
        const int k = F.toe_at(u, xhat);
        const bool outer = (k == 0 && xhat < 0) || (k == kToes - 1 && xhat > 0);
        const float ax = std::min(1.0f, std::abs(xhat));
        const float web = F.web_at(u);
        const float ym = mid(p);
        const bool plantar = p.y < ym;
        // Rounded section, pinched at the clefts (C1 at the cleft: the section closes like a
        // circle, then the pinch is softened by the displacement smoothing below).
        if (!outer) {
            const float c = 1.0f - ax * ax;
            const float tau = kPinchMin + (1.0f - kPinchMin) * std::sqrt(std::max(0.0f, c * (2.0f - c)));
            // The plantar web sits further forward than the dorsal one.
            const float w0 = web + (plantar ? 0.004f : 0.0f) * sc;
            const float r = smoothstep(w0 - 0.004f * sc, w0 + 0.006f * sc, s);
            p.y = ym + (p.y - ym) * (1.0f - r * (1.0f - tau));
            // Open the cleft into a valley: the side walls draw towards their own toe's axis
            // while the web floor (|xhat| = 1) stays, so the floor is not a slit.
            const float m = smoothstep(0.5f, 0.8f, ax) * (1.0f - smoothstep(0.86f, 1.0f, ax));
            p = p - F.l * (std::copysign(0.0011f * sc, xhat) * m * r);
        }
        // Plantar crease between the ball and the toe pads.
        if (plantar) {
            const float d = (s - (web - 0.001f * sc)) / (0.003f * sc);
            p.y += 0.0012f * sc * std::exp(-d * d) * smoothstep(0.0f, 0.004f * sc, ym - pos[V[n]].y);
        }
        // Lesser toes: a dorsal bump over the interphalangeal joint, and the tip curls down.
        if (k > 0 && !plantar) {
            const float len = F.tip_at(u) - web;
            const float d = (s - (web + 0.35f * len)) / (0.25f * len);
            p.y += 0.0010f * sc * std::exp(-d * d) * std::max(0.0f, 1.0f - ax);
        }
        // Rounded tip in plan view.
        const float half = 0.5f * (F.edge[std::size_t(k + 1)] - F.edge[std::size_t(k)]);
        const float R = std::min(0.0075f * sc, 0.9f * half) * (outer ? 0.5f : 1.0f);
        const float g = 1.0f - std::sqrt(std::max(0.0f, 1.0f - ax * ax));
        const float tip = F.tip_at(u);
        const float w = smoothstep(tip - 0.018f * sc, tip - 0.001f * sc, s);
        p = p - F.f * (R * g * w);
        disp[n] = p - pos[V[n]];
    }
    // Smooth the displacement over the surface (Jacobi passes, the region's border held), so
    // the cleft floors are rounded and the section grid leaves no facets.
    if (!tri.empty()) {
        std::vector<std::int32_t> slot(pos.size(), -1);
        for (std::size_t n = 0; n < V.size(); ++n)
            slot[V[n]] = std::int32_t(n);
        std::vector<std::vector<std::uint32_t>> nb(V.size());
        for (std::size_t t = 0; t + 2 < tri.size(); t += 3)
            for (int e = 0; e < 3; ++e) {
                const std::int32_t a = slot[tri[t + std::size_t(e)]], b = slot[tri[t + std::size_t((e + 1) % 3)]];
                if (a < 0 || b < 0) continue;
                nb[std::size_t(a)].push_back(std::uint32_t(b));
                nb[std::size_t(b)].push_back(std::uint32_t(a));
            }
        std::vector<Vec3> d2(V.size());
        for (int pass = 0; pass < 3; ++pass) {
            for (std::size_t n = 0; n < V.size(); ++n) {
                if (nb[n].empty()) {
                    d2[n] = disp[n];
                    continue;
                }
                Vec3 m{0, 0, 0};
                for (const std::uint32_t b : nb[n])
                    m = m + disp[b];
                d2[n] = disp[n] * 0.5f + m * (0.5f / float(nb[n].size()));
            }
            disp.swap(d2);
        }
    }
    for (std::size_t n = 0; n < V.size(); ++n)
        pos[V[n]] = pos[V[n]] + disp[n];
}

float toe_nail_mask(const ToeField& F, Vec3 p, Vec3 n, int* toe) {
    if (!F.near(p) || n.y < 0.15f) return 0;
    const float u = F.u_of(p), s = F.s_of(p);
    float xhat = 0;
    const int k = F.toe_at(u, xhat);
    if (toe) *toe = k;
    const float half = 0.5f * (F.edge[std::size_t(k + 1)] - F.edge[std::size_t(k)]);
    const float nail_len = (k == 0 ? 0.013f : 0.0075f) * F.scale;
    const float tip = F.tip_at(0.5f * (F.edge[std::size_t(k)] + F.edge[std::size_t(k + 1)]));
    const float sc = tip - 0.002f * F.scale - 0.5f * nail_len;
    const float a = (s - sc) / (0.5f * nail_len), b = xhat * half / (0.6f * half);
    const float r2 = a * a + b * b;
    return std::clamp((1.0f - r2) * 4.0f, 0.0f, 1.0f) * smoothstep(0.15f, 0.45f, n.y);
}

} // namespace gamut::anatomy::detail
