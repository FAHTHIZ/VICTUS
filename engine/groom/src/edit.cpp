// SPDX-License-Identifier: Apache-2.0
// Gamut MIMIC Groom editing brushes (ADR-1108).
#include "gamut/groom/edit.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace gamut::groom {
namespace {

using math::Vec3;
constexpr float kPi = 3.14159265358979f;
constexpr float kMinLength = 0.002f;

constexpr std::array<std::string_view, 12> kNames{"comb",  "cut",        "length", "lift",  "smooth", "puff",
                                                  "clump", "curl",       "straighten", "frizz", "relax", "density"};

std::uint32_t hash(std::uint32_t x) noexcept {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}
float unit(std::uint32_t h) noexcept { return static_cast<float>(h >> 8) * (1.0f / 16777216.0f) * 2.0f - 1.0f; }

// Cumulative arc length per point (0 at the root).
std::vector<float> arc(const std::vector<Vec3>& p) {
    std::vector<float> c(p.size(), 0.0f);
    for (std::size_t i = 1; i < p.size(); ++i) c[i] = c[i - 1] + math::length(p[i] - p[i - 1]);
    return c;
}

// Rebuilds the polyline with `n` points evenly spaced over `new_length`, following the old curve and
// extending along its last segment past its end.
void resample(std::vector<Vec3>& p, float new_length) {
    const std::size_t n = p.size();
    if (n < 2) return;
    const std::vector<float> c = arc(p);
    const float old_length = c.back();
    Vec3 last = math::normalize(p[n - 1] - p[n - 2]);
    if (math::length(last) == 0.0f) last = {0, -1, 0};
    std::vector<Vec3> out(n);
    out[0] = p[0];
    std::size_t seg = 1;
    for (std::size_t i = 1; i < n; ++i) {
        const float s = new_length * static_cast<float>(i) / static_cast<float>(n - 1);
        if (s >= old_length) {
            out[i] = p[n - 1] + last * (s - old_length);
            continue;
        }
        while (seg < n - 1 && c[seg] < s) ++seg;
        const float span = c[seg] - c[seg - 1];
        const float t = span > 0 ? (s - c[seg - 1]) / span : 0.0f;
        out[i] = math::lerp(p[seg - 1], p[seg], t);
    }
    p = std::move(out);
}

// Any vector perpendicular to `u` (unit).
Vec3 perpendicular(Vec3 u) noexcept {
    const Vec3 a = std::abs(u.x) < 0.9f ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    return math::normalize(math::cross(u, a));
}

void collide(std::vector<Vec3>& p, const EditCollider& c) {
    for (std::size_t i = 1; i < p.size(); ++i) {
        if (c.field && !c.field->empty()) {
            Vec3 g;
            const float d = c.field->sample(p[i], &g);
            if (d < c.offset) {
                const Vec3 n = math::normalize(g);
                if (math::length(n) > 0) p[i] += n * (c.offset - d);
            }
        } else if (c.sphere.radius > 0) {
            const Vec3 r = p[i] - c.sphere.centre;
            const float d = math::length(r);
            const float want = c.sphere.radius + c.offset;
            if (d < want && d > 0) p[i] = c.sphere.centre + r * (want / d);
        }
    }
}

float guide_distance(const Guide& g, const Brush& b) noexcept {
    if (!b.affect_tips || g.points.empty()) return math::length(g.root - b.centre);
    float best = math::length(g.root - b.centre);
    for (const Vec3& q : g.points) best = std::min(best, math::length(q - b.centre));
    return best;
}

// Rebuilds the points from per-segment directions with the given lengths.
void from_directions(std::vector<Vec3>& p, const std::vector<Vec3>& dir, std::span<const float> len) {
    for (std::size_t i = 1; i < p.size(); ++i) p[i] = p[i - 1] + dir[i - 1] * len[i - 1];
}

std::vector<Vec3> directions(const std::vector<Vec3>& p) {
    std::vector<Vec3> d(p.size() > 1 ? p.size() - 1 : 0);
    for (std::size_t i = 1; i < p.size(); ++i) d[i - 1] = math::normalize(p[i] - p[i - 1]);
    return d;
}

EditStats dab(Layer& layer, const Brush& b, const EditCollider& collider) {
    EditStats stats;
    const std::size_t count = layer.guides.size();
    std::vector<float> w(count, 0.0f);
    bool any = false;
    for (std::size_t g = 0; g < count; ++g) {
        w[g] = brush_weight(b, guide_distance(layer.guides[g], b));
        any = any || w[g] > 0;
    }
    if (!any) return stats;

    // Clump target: the weighted mean of the affected guides' root-relative shapes.
    std::vector<Vec3> mean;
    if (b.op == BrushOp::Clump) {
        float total = 0;
        for (std::size_t g = 0; g < count; ++g) {
            if (w[g] <= 0) continue;
            const auto& p = layer.guides[g].points;
            if (mean.empty()) mean.assign(p.size(), Vec3{});
            if (p.size() != mean.size()) continue;
            for (std::size_t i = 0; i < p.size(); ++i) mean[i] += (p[i] - p[0]) * w[g];
            total += w[g];
        }
        if (total > 0)
            for (Vec3& m : mean) m = m / total;
    }
    // Relax works on a copy so every guide sees its neighbours' positions before the dab.
    std::vector<std::vector<Vec3>> before;
    if (b.op == BrushOp::Relax) {
        before.resize(count);
        for (std::size_t g = 0; g < count; ++g)
            if (w[g] > 0) before[g] = layer.guides[g].points;
    }

    for (std::size_t g = 0; g < count; ++g) {
        const float wg = w[g];
        if (wg <= 0) continue;
        Guide& guide = layer.guides[g];
        auto& p = guide.points;
        const std::size_t n = p.size();
        if (n < 2) continue;
        const std::vector<Vec3> old = p;
        const std::vector<float> len = segment_lengths(guide);
        const std::vector<float> c = arc(p);
        const float total = c.back();
        if (!(total > 0)) continue;
        const Vec3 nrm = math::length(guide.normal) > 0 ? math::normalize(guide.normal) : Vec3{0, 1, 0};
        bool keep_lengths = true;

        switch (b.op) {
        case BrushOp::Comb: {
            Vec3 t = b.direction - nrm * math::dot(b.direction, nrm);
            if (math::length(t) < 1e-6f) break;
            t = math::normalize(t);
            auto d = directions(p);
            for (std::size_t i = 0; i < d.size(); ++i) {
                const float s = c[i + 1] / total;
                const float a = std::clamp(wg * (0.35f + 0.65f * s), 0.0f, 1.0f);
                Vec3 nd = math::normalize(math::lerp(d[i], t, a));
                if (math::length(nd) == 0) nd = d[i];
                d[i] = nd;
            }
            from_directions(p, d, len);
            break;
        }
        case BrushOp::Lift:
        case BrushOp::Puff: {
            auto d = directions(p);
            for (std::size_t i = 0; i < d.size(); ++i) {
                const float s = c[i] / total;
                const float shape = b.op == BrushOp::Lift ? (1.0f - s) : std::sin(kPi * std::min(1.0f, s * 2.0f)) * 0.5f * (1.0f - s);
                const float a = std::clamp(wg * shape, 0.0f, 1.0f);
                // Lift rotates toward the normal; Puff only removes the part of the direction that
                // points into the scalp and adds outward bulk near the root.
                Vec3 target = b.op == BrushOp::Lift ? nrm : math::normalize(d[i] + nrm);
                Vec3 nd = math::normalize(math::lerp(d[i], target, a));
                if (math::length(nd) > 0) d[i] = nd;
            }
            from_directions(p, d, len);
            break;
        }
        case BrushOp::Smooth:
            for (int it = 0; it < 4; ++it) {
                const std::vector<Vec3> q = p;
                for (std::size_t i = 1; i + 1 < n; ++i) p[i] = math::lerp(q[i], (q[i - 1] + q[i + 1]) * 0.5f, 0.5f * wg);
            }
            break;
        case BrushOp::Straighten: {
            const Vec3 axis = math::normalize(p[n - 1] - p[0]);
            if (math::length(axis) == 0) break;
            for (std::size_t i = 1; i < n; ++i) p[i] = math::lerp(p[i], p[0] + axis * c[i], wg);
            break;
        }
        case BrushOp::Clump:
            if (mean.size() == n)
                for (std::size_t i = 1; i < n; ++i) p[i] = math::lerp(p[i], p[0] + mean[i], wg * std::pow(c[i] / total, 0.7f));
            break;
        case BrushOp::Curl: {
            const Vec3 axis = math::normalize(p[n - 1] - p[0]);
            if (math::length(axis) == 0 || !(b.value > 0)) break;
            const Vec3 e1 = perpendicular(axis), e2 = math::cross(axis, e1);
            const float phase = 2.0f * kPi * (static_cast<float>(hash(b.seed ^ static_cast<std::uint32_t>(g) * 0x9e3779b9U) >> 8) / 16777216.0f);
            const float r = b.value;
            for (std::size_t i = 1; i < n; ++i) {
                const float ramp = std::min(1.0f, c[i] / std::max(1e-4f, 0.15f * total));
                const float a = 2.0f * kPi * b.frequency * c[i] + phase;
                const Vec3 off = (e1 * (std::cos(a) - std::cos(phase)) + e2 * (std::sin(a) - std::sin(phase))) * (r * ramp);
                p[i] += off * wg;
            }
            break;
        }
        case BrushOp::Frizz: {
            const float amp = std::max(0.0f, b.value) * total;
            for (std::size_t i = 1; i < n; ++i) {
                const std::uint32_t h = hash(b.seed * 0x632be5abU ^ static_cast<std::uint32_t>(g * 977 + i));
                const Vec3 r{unit(h), unit(hash(h + 1)), unit(hash(h + 2))};
                p[i] += r * (amp * wg * std::pow(c[i] / total, 1.5f));
            }
            break;
        }
        case BrushOp::Relax: {
            const float reach = std::max(1e-4f, b.radius * 0.2f);
            for (std::size_t i = 1; i < n; ++i) {
                Vec3 push{};
                for (std::size_t o = 0; o < count; ++o) {
                    if (o == g || before[o].size() != n) continue;
                    const Vec3 dv = p[i] - before[o][i];
                    const float d = math::length(dv);
                    if (d < reach && d > 1e-7f) push += dv * ((reach - d) / d);
                }
                p[i] += push * (0.5f * wg);
            }
            break;
        }
        case BrushOp::Cut:
            if (b.value > 0 && total > b.value) {
                resample(p, std::max(kMinLength, b.value));
                keep_lengths = false;
            }
            break;
        case BrushOp::Length: {
            // wg already carries |strength|; a full-strength dab at the centre grows by half or
            // shortens by a third.
            const float k = b.strength >= 0 ? 1.0f + 0.5f * wg : 1.0f / (1.0f + 0.5f * wg);
            resample(p, std::max(kMinLength, total * k));
            keep_lengths = false;
            break;
        }
        case BrushOp::Density: break;
        }

        if (keep_lengths) restore_lengths(guide, len);
        collide(p, collider);
        p[0] = old[0];
        float moved = 0;
        for (std::size_t i = 0; i < n; ++i) moved = std::max(moved, math::length(p[i] - old[i]));
        if (moved > 0) {
            ++stats.guides;
            stats.max_move = std::max(stats.max_move, moved);
        }
    }
    return stats;
}

EditStats paint(Surface& s, const Brush& b) {
    EditStats stats;
    if (s.mask.size() != s.positions.size()) s.mask.assign(s.positions.size(), 1.0f);
    for (std::size_t v = 0; v < s.positions.size(); ++v) {
        const float wv = brush_weight(b, math::length(s.positions[v] - b.centre));
        if (wv <= 0) continue;
        const float before = s.mask[v];
        s.mask[v] = std::clamp(before + (b.strength >= 0 ? wv : -wv), 0.0f, 1.0f);
        if (s.mask[v] != before) ++stats.guides;
    }
    return stats;
}

Brush mirrored(Brush b) noexcept {
    b.centre.x = -b.centre.x;
    b.direction.x = -b.direction.x;
    b.seed = hash(b.seed + 1);
    return b;
}

void add(EditStats& a, const EditStats& b) noexcept {
    a.guides += b.guides;
    a.max_move = std::max(a.max_move, b.max_move);
}

} // namespace

std::string_view brush_name(BrushOp op) noexcept {
    const auto i = static_cast<std::size_t>(op);
    return i < kNames.size() ? kNames[i] : std::string_view{"?"};
}

bool parse_brush(std::string_view name, BrushOp& op) noexcept {
    for (std::size_t i = 0; i < kNames.size(); ++i)
        if (kNames[i] == name) {
            op = static_cast<BrushOp>(i);
            return true;
        }
    return false;
}

float brush_weight(const Brush& brush, float d) noexcept {
    if (!(brush.radius > 0) || !(d < brush.radius)) return 0.0f;
    const float s = std::clamp(std::abs(brush.strength), 0.0f, 1.0f);
    const float x = d / brush.radius;
    switch (brush.falloff) {
    case Falloff::Constant: return s;
    case Falloff::Linear: return s * (1.0f - x);
    case Falloff::Sphere: return s * std::sqrt(std::max(0.0f, 1.0f - x * x));
    case Falloff::Smooth:
    default: {
        const float t = 1.0f - x * x;
        return s * t * t;
    }
    }
}

std::vector<float> segment_lengths(const Guide& guide) {
    std::vector<float> l(guide.points.size() > 1 ? guide.points.size() - 1 : 0);
    for (std::size_t i = 1; i < guide.points.size(); ++i) l[i - 1] = math::length(guide.points[i] - guide.points[i - 1]);
    return l;
}

float guide_length(const Guide& guide) noexcept {
    float l = 0;
    for (std::size_t i = 1; i < guide.points.size(); ++i) l += math::length(guide.points[i] - guide.points[i - 1]);
    return l;
}

void restore_lengths(Guide& guide, std::span<const float> lengths) {
    auto& p = guide.points;
    if (p.size() < 2 || lengths.size() + 1 != p.size()) return;
    // Directions of the edited curve, with a fallback to the previous direction for collapsed segments.
    Vec3 prev = math::normalize(p[1] - p[0]);
    if (math::length(prev) == 0) prev = math::length(guide.normal) > 0 ? math::normalize(guide.normal) : Vec3{0, -1, 0};
    std::vector<Vec3> d(lengths.size());
    for (std::size_t i = 0; i < d.size(); ++i) {
        Vec3 di = math::normalize(p[i + 1] - p[i]);
        if (math::length(di) == 0) di = prev;
        d[i] = prev = di;
    }
    from_directions(p, d, lengths);
}

EditStats apply_brush(Layer& layer, const Brush& brush, const EditCollider& collider, Surface* surface) {
    EditStats stats;
    if (brush.op == BrushOp::Density) {
        if (!surface) return stats;
        add(stats, paint(*surface, brush));
        if (brush.mirror_x) add(stats, paint(*surface, mirrored(brush)));
        return stats;
    }
    add(stats, dab(layer, brush, collider));
    if (brush.mirror_x) add(stats, dab(layer, mirrored(brush), collider));
    return stats;
}

EditStats apply_stroke(Layer& layer, Brush brush, std::span<const Vec3> path, float spacing, const EditCollider& collider,
                       Surface* surface) {
    EditStats stats;
    if (path.empty()) return stats;
    const float step = std::max(1e-4f, std::max(0.05f, spacing) * brush.radius);
    if (path.size() == 1) {
        brush.centre = path[0];
        return apply_brush(layer, brush, collider, surface);
    }
    float carry = 0;
    for (std::size_t i = 1; i < path.size(); ++i) {
        const Vec3 a = path[i - 1], b = path[i];
        const float len = math::length(b - a);
        if (len <= 0) continue;
        if (brush.op == BrushOp::Comb) brush.direction = (b - a) / len;
        float s = carry;
        for (; s <= len; s += step) {
            brush.centre = math::lerp(a, b, s / len);
            add(stats, apply_brush(layer, brush, collider, surface));
        }
        carry = s - len;
    }
    return stats;
}

GuideSnapshot snapshot(const Layer& layer) {
    GuideSnapshot s;
    s.points.reserve(layer.guides.size());
    for (const auto& g : layer.guides) s.points.push_back(g.points);
    return s;
}

void restore(Layer& layer, const GuideSnapshot& snap) {
    const std::size_t n = std::min(layer.guides.size(), snap.points.size());
    for (std::size_t g = 0; g < n; ++g) layer.guides[g].points = snap.points[g];
}

} // namespace gamut::groom
