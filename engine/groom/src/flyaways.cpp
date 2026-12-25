// SPDX-License-Identifier: Apache-2.0
// Gamut MIMIC Groom flyaways (ADR-1112).
#include "gamut/groom/flyaways.hpp"

#include "gamut/groom/curves.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <vector>

namespace gamut::groom {
namespace {

using math::Vec3;

float len(Vec3 v) noexcept { return std::sqrt(math::dot(v, v)); }
Vec3 unit(Vec3 v, Vec3 fallback = {0, 1, 0}) noexcept {
    const float l = len(v);
    return l > 1e-12f ? v * (1.0f / l) : fallback;
}

// splitmix64: small, seedable, the same on every platform.
struct Rng {
    std::uint64_t s;
    std::uint64_t next() noexcept {
        std::uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    float uniform() noexcept { return static_cast<float>(next() >> 40) * (1.0f / 16777216.0f); }
    float signed_unit() noexcept { return uniform() * 2.0f - 1.0f; }
    Vec3 in_ball() noexcept {
        for (;;) {
            const Vec3 v{signed_unit(), signed_unit(), signed_unit()};
            if (math::dot(v, v) <= 1.0f) return v;
        }
    }
};

float polyline_length(const std::vector<Vec3>& p) noexcept {
    float l = 0;
    for (std::size_t i = 1; i < p.size(); ++i) l += len(p[i] - p[i - 1]);
    return l;
}

// Point and unit tangent at arc length `s` along `p`.
void at_arc(const std::vector<Vec3>& p, float s, Vec3& out, Vec3& tangent) noexcept {
    for (std::size_t i = 1; i < p.size(); ++i) {
        const float l = len(p[i] - p[i - 1]);
        if (s <= l || i + 1 == p.size()) {
            const float t = l > 0 ? std::clamp(s / l, 0.0f, 1.0f) : 0.0f;
            out = p[i - 1] + (p[i] - p[i - 1]) * t;
            tangent = unit(p[i] - p[i - 1]);
            return;
        }
        s -= l;
    }
    out = p.front(), tangent = {0, 1, 0};
}

} // namespace

Result<Layer> make_flyaways(const Layer& base, const Surface& surface, const FlyawayOptions& o) {
    if (base.guides.empty()) return make_error(ErrorCode::InvalidArgument, "flyaways: the base layer has no guides");
    const float fraction = std::clamp(o.fraction, 0.0f, 1.0f);
    // The head the hair grows on, fitted to the base roots: "outward" is away from its centre.
    std::vector<Vec3> roots;
    roots.reserve(base.guides.size());
    for (const Guide& g : base.guides) roots.push_back(g.root);
    const Sphere head = fit_sphere(roots);

    Rng rng{(static_cast<std::uint64_t>(o.seed) << 32) ^ (base.seed * 0x9E3779B1u) ^ 0xF1A9A5ull};
    std::vector<Vec3> points, normals;
    std::vector<std::uint32_t> first;
    std::vector<std::uint32_t> source; // base guide of each flyaway
    for (std::size_t gi = 0; gi < base.guides.size(); ++gi) {
        const Guide& g = base.guides[gi];
        if (rng.uniform() >= fraction || g.points.size() < 2) continue;
        const float L = polyline_length(g.points);
        if (L < 0.004f) continue; // stubble and lashes do not fly away
        const float length = L * std::max(o.length, 0.05f) * (0.75f + 0.5f * rng.uniform());
        const float brk = std::min(length * 0.9f, L * std::clamp(o.break_away * (0.6f + 0.8f * rng.uniform()), 0.05f, 0.95f));
        // Steps of about a twentieth of the length, enough for layer_from_curves to resample.
        constexpr int kSteps = 40;
        const float ds = length / static_cast<float>(kSteps);
        // A small offset off the base guide so the flyaway does not sit inside its strands.
        const Vec3 side0 = rng.in_ball() * 0.0015f;
        first.push_back(static_cast<std::uint32_t>(points.size()));
        Vec3 p = g.points.front(), d = unit(g.points[1] - g.points[0], g.normal);
        points.push_back(p);
        const Vec3 wander = unit(rng.in_ball(), {1, 0, 0});
        const float freq = 2.0f + 3.0f * rng.uniform(), phase = rng.uniform() * 6.2831853f;
        float s = 0;
        for (int k = 1; k <= kSteps; ++k) {
            s += ds;
            if (s <= brk) {
                // Along the base guide, the offset growing in from nothing at the root.
                Vec3 q, t;
                at_arc(g.points, s, q, t);
                p = q + side0 * std::min(1.0f, s / std::max(brk, 1e-4f));
                d = t;
            } else {
                // Free: turn toward "out" (away from the head, plus a sideways wander) at a rate
                // set by lift, with a fine wave on top.
                const Vec3 out = unit(unit(p - head.centre, g.normal) * (0.35f + o.lift) + wander * std::clamp(o.curve, 0.0f, 1.0f));
                const float u = (s - brk) / std::max(length - brk, 1e-4f);
                const float turn = std::clamp(o.lift, 0.0f, 1.0f) * 0.35f * (1.0f - 0.5f * u);
                d = unit(d + (out - d) * turn);
                const Vec3 bin = unit(math::cross(d, out), wander);
                const float wave = std::max(o.frizz, 0.0f) * std::sin(freq * 6.2831853f * u + phase);
                d = unit(d + bin * (wave * 0.6f) + rng.in_ball() * (std::max(o.frizz, 0.0f) * 0.5f));
                // Never back into the head (or the hair mass right on it).
                const Vec3 r = p + d * ds - head.centre;
                if (len(r) < head.radius * 1.02f) d = unit(d + unit(r) * 0.6f);
                p = p + d * ds;
            }
            points.push_back(p);
        }
        normals.push_back(g.normal);
        source.push_back(static_cast<std::uint32_t>(gi));
    }
    if (source.empty()) return make_error(ErrorCode::InvalidArgument, std::format("flyaways: fraction {} selects no guide of '{}'", fraction, base.name));
    first.push_back(static_cast<std::uint32_t>(points.size()));

    Style st = base.style;
    st.clump = 0.0f;
    st.frizz = std::max(o.frizz, 0.0f) * 0.3f; // the curve carries most of it; this adds strand-level noise
    st.root_width = base.style.root_width * std::max(o.width, 0.05f);
    st.tip_width = base.style.tip_width * std::max(o.width, 0.05f) * 0.8f;
    st.tip_color = base.style.tip_color * (1.0f + std::max(o.lighten, 0.0f)); // fine ends read lighter
    st.root_color = base.style.root_color + (st.tip_color - base.style.root_color) * 0.3f;
    st.max_strands = static_cast<std::uint32_t>(source.size() * std::max(o.strands_per_guide, 1u));

    CurveSet set{points, first, normals};
    auto layer = layer_from_curves(surface, set, st, base.seed ^ o.seed, base.name.empty() ? "flyaways" : base.name + " flyaways");
    if (!layer) return layer.error();
    if (layer->guides.size() != source.size())
        return make_error(ErrorCode::InvalidArgument, std::format("flyaways: {} of {} curves could not be bound", source.size() - layer->guides.size(), source.size()));

    // One guide drives its own strands, rather than three blended neighbours a few centimetres
    // apart that would pull a flyaway back into the mass.
    Layer& out = *layer;
    out.strands.clear();
    const std::uint32_t per = std::max(o.strands_per_guide, 1u);
    for (std::uint32_t g = 0; g < out.guides.size(); ++g)
        for (std::uint32_t k = 0; k < per; ++k) {
            Strand s;
            s.guides = {g, g, g};
            s.weights = {1.0f, 0.0f, 0.0f};
            s.clump = g;
            const Vec3 b = rng.in_ball();
            s.offset = k == 0 ? Vec3{} : Vec3{b.x, 0.0f, b.z} * 0.0012f; // across the root frame, not along it
            s.length = 0.7f + 0.3f * rng.uniform();
            s.width = 0.7f + 0.5f * rng.uniform();
            s.phase = rng.uniform() * 6.2831853f;
            s.seed = static_cast<std::uint32_t>(rng.next());
            const float v = st.color_variation, lum = 1.0f + v * rng.signed_unit();
            s.color = Vec3{1.0f + v * rng.signed_unit(), 1.0f + v * rng.signed_unit(), 1.0f + v * rng.signed_unit()} * lum;
            out.strands.push_back(s);
        }
    for (std::size_t i = out.strands.size(); i > 1; --i) // any prefix an even thinning, as build_strands
        std::swap(out.strands[i - 1], out.strands[static_cast<std::size_t>(rng.next() % i)]);
    return layer;
}

SimSettings flyaway_sim(const SimSettings& base) noexcept {
    SimSettings s = base;
    s.global_stiffness = base.global_stiffness * 0.4f;
    s.local_stiffness = base.local_stiffness * 0.75f;
    s.drag = base.drag * 1.8f;            // fine hair follows the air
    s.wind_turbulence = std::min(1.0f, base.wind_turbulence * 1.5f);
    s.hair_friction = 0.0f;               // a stray hair is not in the mass
    return s;
}

} // namespace gamut::groom
