// SPDX-License-Identifier: Apache-2.0
// Gamut MIMIC Groom from authored curves (ADR-1110).
#include "gamut/groom/curves.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace gamut::groom {
namespace {

using math::Vec3;

// Closest point on triangle abc to p (Ericson, Real-Time Collision Detection 5.1.5) and its
// barycentric coordinates.
Vec3 closest(Vec3 p, Vec3 a, Vec3 b, Vec3 c, Vec3& bary) noexcept {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = math::dot(ab, ap), d2 = math::dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return bary = {1, 0, 0}, a;
    const Vec3 bp = p - b;
    const float d3 = math::dot(ab, bp), d4 = math::dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return bary = {0, 1, 0}, b;
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) {
        const float v = d1 / (d1 - d3);
        return bary = {1 - v, v, 0}, a + ab * v;
    }
    const Vec3 cp = p - c;
    const float d5 = math::dot(ab, cp), d6 = math::dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return bary = {0, 0, 1}, c;
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) {
        const float w = d2 / (d2 - d6);
        return bary = {1 - w, 0, w}, a + ac * w;
    }
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) {
        const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return bary = {0, 1 - w, w}, b + (c - b) * w;
    }
    const float den = 1.0f / (va + vb + vc);
    const float v = vb * den, w = vc * den;
    return bary = {1 - v - w, v, w}, a + ab * v + ac * w;
}

Error bad(const std::string& name, const std::string& what) {
    return make_error(ErrorCode::InvalidArgument, std::format("groom layer '{}': {}", name, what));
}

// Re-deals the cooked strands as locks (ADR-1113): as many as build_strands made, each on one
// guide picked with probability proportional to its width, rooted in a disc of that width.
void lock_strands(Layer& layer, const std::vector<float>& width, double total) {
    const std::size_t n = layer.strands.size();
    if (n == 0) return;
    std::vector<double> cdf(width.size());
    double acc = 0;
    for (std::size_t i = 0; i < width.size(); ++i) cdf[i] = (acc += width[i]) / total;
    std::uint64_t state = (static_cast<std::uint64_t>(layer.seed) << 20) ^ 0x10C5ull;
    const auto next = [&]() {
        std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    };
    const auto uniform = [&]() { return static_cast<float>(next() >> 40) * (1.0f / 16777216.0f); };
    const float v = layer.style.color_variation;
    for (std::size_t k = 0; k < n; ++k) {
        // Stratified over the cumulative widths, so each lock's count is within two of its share.
        const double u = (static_cast<double>(k) + static_cast<double>(uniform())) / static_cast<double>(n);
        const auto pick = static_cast<std::size_t>(std::lower_bound(cdf.begin(), cdf.end(), u) - cdf.begin());
        const auto g = static_cast<std::uint32_t>(std::min(pick, width.size() - 1));
        Strand s;
        s.guides = {g, g, g};
        s.weights = {1.0f, 0.0f, 0.0f};
        s.clump = g;
        // Uniform in the disc, across the root frame (offset.y runs along the strand).
        const float r = 0.5f * width[g] * std::sqrt(uniform()), a = 6.2831853f * uniform();
        s.offset = {r * std::cos(a), 0.0f, r * std::sin(a)};
        s.length = 1.0f;
        s.width = 0.8f + 0.4f * uniform();
        s.phase = uniform() * 6.2831853f;
        s.seed = static_cast<std::uint32_t>(next());
        const float lum = 1.0f + v * (uniform() * 2 - 1);
        s.color = Vec3{1.0f + v * (uniform() * 2 - 1), 1.0f + v * (uniform() * 2 - 1), 1.0f + v * (uniform() * 2 - 1)} * lum;
        layer.strands[k] = s;
    }
    for (std::size_t i = n; i > 1; --i) std::swap(layer.strands[i - 1], layer.strands[static_cast<std::size_t>(next() % i)]);
    // Sub-clumps inside each lock (ADR-1125): the strands share their lock's frame, so the disc
    // offsets place them relative to each other.
    if (layer.style.sub_clump > 0) {
        std::vector<Vec3> roots(n);
        for (std::size_t k = 0; k < n; ++k) roots[k] = layer.guides[layer.strands[k].guides[0]].root + layer.strands[k].offset;
        assign_sub_clumps(layer, roots);
    }
}

} // namespace

std::vector<Vec3> resample_curve(std::span<const Vec3> curve, std::uint32_t count) {
    count = std::max<std::uint32_t>(count, 2);
    std::vector<Vec3> out;
    if (curve.empty()) return out;
    std::vector<float> acc(curve.size(), 0.0f);
    for (std::size_t i = 1; i < curve.size(); ++i) acc[i] = acc[i - 1] + math::length(curve[i] - curve[i - 1]);
    const float total = acc.back();
    out.reserve(count);
    std::size_t seg = 1;
    for (std::uint32_t k = 0; k < count; ++k) {
        const float s = total * static_cast<float>(k) / static_cast<float>(count - 1);
        if (curve.size() == 1 || total <= 0) {
            out.push_back(curve[0]);
            continue;
        }
        while (seg + 1 < curve.size() && acc[seg] < s) ++seg;
        const float span = acc[seg] - acc[seg - 1];
        const float t = span > 0 ? std::clamp((s - acc[seg - 1]) / span, 0.0f, 1.0f) : 0.0f;
        out.push_back(math::lerp(curve[seg - 1], curve[seg], t));
    }
    out.back() = curve.back();
    return out;
}

Result<Layer> layer_from_curves(const Surface& surface, const CurveSet& curves, const Style& style, std::uint32_t seed,
                                std::string name) {
    if (surface.indices.size() < 3 || surface.indices.size() % 3 != 0) return bad(name, "the surface has no triangles");
    for (const std::uint32_t i : surface.indices)
        if (i >= surface.positions.size()) return bad(name, "surface index out of range");
    if (curves.first.size() < 2) return bad(name, "no curves");
    for (std::size_t c = 0; c + 1 < curves.first.size(); ++c)
        if (curves.first[c] > curves.first[c + 1] || curves.first[c + 1] > curves.points.size())
            return bad(name, std::format("curve {} index range is malformed", c));
    if (!curves.normals.empty() && curves.normals.size() + 1 != curves.first.size())
        return bad(name, "curve normals must be one per curve");
    if (!curves.widths.empty() && curves.widths.size() + 1 != curves.first.size())
        return bad(name, "curve widths must be one per curve");
    if (!curves.ties.empty() && curves.ties.size() + 1 != curves.first.size())
        return bad(name, "curve ties must be one per curve");
    if (!curves.leaders.empty()) {
        if (curves.leaders.size() + 1 != curves.first.size()) return bad(name, "curve leaders must be one per curve");
        for (std::size_t c = 0; c < curves.leaders.size(); ++c) {
            const std::uint32_t l = curves.leaders[c];
            if (l == kNoLeader) continue;
            if (l >= curves.leaders.size() || l == c || curves.leaders[l] != kNoLeader)
                return bad(name, std::format("curve {} follows curve {}, which is not a leader", c, l));
        }
    }
    std::vector<std::uint32_t> guide_of(curves.first.size() - 1, kNoLeader); // curve -> guide

    // Per triangle: centroid and bounding radius, so most triangles are rejected with one length.
    const std::size_t tris = surface.indices.size() / 3;
    std::vector<Vec3> centre(tris);
    std::vector<float> reach(tris);
    for (std::size_t t = 0; t < tris; ++t) {
        const Vec3 a = surface.positions[surface.indices[3 * t]], b = surface.positions[surface.indices[3 * t + 1]],
                   c = surface.positions[surface.indices[3 * t + 2]];
        centre[t] = (a + b + c) * (1.0f / 3.0f);
        reach[t] = std::max({math::length(a - centre[t]), math::length(b - centre[t]), math::length(c - centre[t])});
    }

    Layer layer;
    layer.name = std::move(name);
    layer.region = Region::Custom;
    layer.style = style;
    layer.seed = seed;
    const std::uint32_t points = std::max<std::uint32_t>(style.segments, 2) + 1;
    float longest = 0;
    std::vector<float> kept_width; // per guide, when the curves carry widths
    for (std::size_t c = 0; c + 1 < curves.first.size(); ++c) {
        const std::span<const Vec3> curve = curves.points.subspan(curves.first[c], curves.first[c + 1] - curves.first[c]);
        if (curve.size() < 2) continue;
        float len = 0;
        for (std::size_t i = 1; i < curve.size(); ++i) len += math::length(curve[i] - curve[i - 1]);
        if (!(len >= 0.001f) || !std::isfinite(len)) continue;
        const Vec3 r = curve[0];
        float best = std::numeric_limits<float>::max();
        std::size_t bt = 0;
        Vec3 bb{1, 0, 0}, bq = r;
        for (std::size_t t = 0; t < tris; ++t) {
            const float lower = math::length(r - centre[t]) - reach[t];
            if (lower * std::abs(lower) >= best) continue;
            Vec3 bary;
            const Vec3 q = closest(r, surface.positions[surface.indices[3 * t]], surface.positions[surface.indices[3 * t + 1]],
                                   surface.positions[surface.indices[3 * t + 2]], bary);
            const Vec3 d = r - q;
            const float d2 = math::dot(d, d);
            if (d2 < best) best = d2, bt = t, bb = bary, bq = q;
        }
        Guide g;
        g.triangle = static_cast<std::uint32_t>(bt);
        g.bary = bb;
        g.root = bq;
        if (!curves.normals.empty() && math::length(curves.normals[c]) > 0) {
            g.normal = math::normalize(curves.normals[c]);
        } else {
            const std::uint32_t i0 = surface.indices[3 * bt], i1 = surface.indices[3 * bt + 1], i2 = surface.indices[3 * bt + 2];
            Vec3 n{};
            if (surface.normals.size() == surface.positions.size())
                n = surface.normals[i0] * bb.x + surface.normals[i1] * bb.y + surface.normals[i2] * bb.z;
            else
                n = math::cross(surface.positions[i1] - surface.positions[i0], surface.positions[i2] - surface.positions[i0]);
            g.normal = math::length(n) > 0 ? math::normalize(n) : Vec3{0, 1, 0};
        }
        g.points = resample_curve(curve, points);
        // The root sits on the surface; the rest of the curve keeps its authored shape.
        const Vec3 shift = bq - g.points[0];
        g.points[0] = bq;
        if (math::length(shift) > 0)
            for (std::size_t i = 1; i < g.points.size(); ++i) {
                const float fade = 1.0f - static_cast<float>(i) / static_cast<float>(g.points.size() - 1);
                g.points[i] += shift * fade;
            }
        if (!curves.ties.empty() && std::isfinite(curves.ties[c]))
            g.tie = static_cast<std::uint32_t>(std::lround(std::clamp(curves.ties[c], 0.0f, 1.0f) * static_cast<float>(points - 1)));
        longest = std::max(longest, len);
        if (!curves.widths.empty()) kept_width.push_back(std::isfinite(curves.widths[c]) ? std::max(curves.widths[c], 0.0f) : 0.0f);
        guide_of[c] = static_cast<std::uint32_t>(layer.guides.size());
        layer.guides.push_back(std::move(g));
    }
    if (!curves.leaders.empty())
        for (std::size_t c = 0; c < guide_of.size(); ++c)
            if (guide_of[c] != kNoLeader && curves.leaders[c] != kNoLeader)
                layer.guides[guide_of[c]].leader = guide_of[curves.leaders[c]]; // kNoLeader when the leader was skipped
    if (layer.guides.empty()) return bad(layer.name, "no usable curve (each needs 2 points and 1 mm)");
    layer.style.length = longest;
    layer.style.length_variation = 0.0f; // the curves carry their own lengths
    if (auto st = build_strands(layer, surface); !st) return st.error();
    if (!kept_width.empty()) {
        double total = 0;
        for (const float w : kept_width) total += w;
        if (total > 0) lock_strands(layer, kept_width, total);
    }
    return layer;
}

} // namespace gamut::groom
