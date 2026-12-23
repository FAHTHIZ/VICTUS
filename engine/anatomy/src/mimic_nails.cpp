// SPDX-License-Identifier: Apache-2.0
// MIMIC nails (ADR-0643). MHR's surface has no nails. At asset load each finger's distal segment
// (the positions its distal joint dominates) and each sculpted toe (ADR-0642) is measured for a
// frame: the digit's axis, the nail side, the tip reach, and the width and thickness at the
// plate's middle. The fingertips are refined once inside the plate zone; this file then raises
// each plate a little, cuts a shallow nail fold round its proximal and lateral borders, and
// stores per-position plate coordinates (t along, x across) that the skin painter turns into
// the nail bed, lunula, free edge and a glossy plate with a crisp fold in the normal map.
// Proportions are anatomical averages (plate about 80 % of the digit's width, from about 38 % of
// the distal segment to 2 mm short of the tip). Nothing here comes from a third-party mesh.
#include "nails_internal.hpp"

#include <algorithm>
#include <cmath>

namespace gamut::anatomy::detail {
namespace {

using math::Vec3;

constexpr float kMm = 0.001f;

float smoothstep(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
Vec3 unit(Vec3 v) {
    const float n = math::length(v);
    return n > 1e-12f ? v * (1.0f / n) : Vec3{0, 0, 0};
}
Vec3 orth(Vec3 v, Vec3 a) { return unit(v - a * math::dot(v, a)); }

// Measures a frame's plate on the positions `in` selects: reach along a, then the section at the
// plate's middle. s0f/s1 place the plate relative to the reach.
template <class Sel>
bool measure(NailFrame& F, std::span<const Vec3> pos, Sel in, float s0_back, float s1_back, float mid_back,
             float width_k) {
    float reach = -1e9f;
    for (std::size_t i = 0; i < pos.size(); ++i)
        if (in(i)) reach = std::max(reach, math::dot(pos[i] - F.o, F.a));
    if (reach < 0.006f) return false;
    const float sm = reach - mid_back;
    float top = -1e9f, bot = 1e9f, hw = 0;
    for (std::size_t i = 0; i < pos.size(); ++i) {
        if (!in(i)) continue;
        const Vec3 q = pos[i] - F.o;
        if (std::abs(math::dot(q, F.a) - sm) > 1.5f * kMm) continue;
        const float h = math::dot(q, F.d);
        top = std::max(top, h), bot = std::min(bot, h);
        hw = std::max(hw, std::abs(math::dot(q, F.l)));
    }
    if (hw <= 0.002f || top <= bot) return false;
    F.s0 = reach - s0_back, F.s1 = reach - s1_back;
    F.half_w = width_k * hw;
    F.top = top, F.depth = top - bot;
    F.ok = F.s1 > F.s0 + 0.003f;
    return F.ok;
}

// Plate-relative coordinates of p in F, and whether p is on the nail side near the plate.
bool local(const NailFrame& F, Vec3 p, float& t, float& x, float margin_t, float margin_x) {
    if (!F.ok) return false;
    const Vec3 q = p - F.o;
    const float s = math::dot(q, F.a);
    t = (s - F.s0) / (F.s1 - F.s0);
    x = math::dot(q, F.l) / F.half_w;
    if (t < -margin_t || t > 1.0f + margin_t || std::abs(x) > 1.0f + margin_x) return false;
    return math::dot(q, F.d) > F.top - 0.45f * F.depth;
}

std::vector<Vec3> vertex_normals(std::span<const Vec3> pos, std::span<const std::uint32_t> tri) {
    std::vector<Vec3> n(pos.size(), Vec3{0, 0, 0});
    for (std::size_t t = 0; t + 2 < tri.size(); t += 3) {
        const Vec3 f = math::cross(pos[tri[t + 1]] - pos[tri[t]], pos[tri[t + 2]] - pos[tri[t]]);
        for (int k = 0; k < 3; ++k)
            n[tri[t + std::size_t(k)]] = n[tri[t + std::size_t(k)]] + f;
    }
    for (Vec3& v : n)
        v = unit(v);
    return n;
}

} // namespace

void finger_nail_frames(std::span<const Vec3> pos, std::span<const int> owner, const NailJoints& j,
                        std::span<NailFrame> out5) {
    // The back of the hand: across the knuckles (pinky to index) crossed with the middle
    // finger's direction, on the outer side of the body (MHR's rest pose hangs the palms inward).
    const Vec3 across = unit(j.finger[1][0] - j.finger[4][0]);
    const Vec3 along = unit(j.finger[2][2] - j.finger[2][0]);
    Vec3 back = unit(math::cross(along, across));
    if (back.x * j.side < 0) back = back * -1.0f;
    for (int f = 0; f < 5 && f < int(out5.size()); ++f) {
        NailFrame F;
        F.o = j.finger[std::size_t(f)][2];
        F.a = unit(j.finger[std::size_t(f)][2] - j.finger[std::size_t(f)][1]);
        // The thumb's nail faces about 60 degrees round from the fingers' towards the index side.
        const Vec3 up = f == 0 ? back * 0.5f + across * 0.866f : back;
        F.d = orth(up, F.a);
        F.l = math::cross(F.a, F.d);
        F.thumb_or_hallux = f == 0;
        const int jd = j.distal[std::size_t(f)];
        const auto in = [&](std::size_t i) { return owner[i] == jd; };
        // Reach R of the distal segment: the plate runs from about 0.38 R to 2 mm short of the tip.
        float reach = 0;
        for (std::size_t i = 0; i < pos.size(); ++i)
            if (in(i)) reach = std::max(reach, math::dot(pos[i] - F.o, F.a));
        const float s0_back = (f == 0 ? 0.62f : 0.68f) * reach;
        measure(F, pos, in, s0_back, 2.0f * kMm, 0.40f * reach, f == 0 ? 0.68f : 0.72f);
        out5[std::size_t(f)] = F;
    }
}

NailFrame toe_nail_frame(std::span<const Vec3> pos, Vec3 origin, Vec3 forward, Vec3 outward, float half_band,
                         bool hallux) {
    NailFrame F;
    F.o = origin;
    F.a = unit(forward);
    F.d = orth(Vec3{0, 1, 0}, F.a);
    F.l = orth(outward, F.a);
    F.thumb_or_hallux = hallux;
    const auto in = [&](std::size_t i) {
        const Vec3 q = pos[i] - F.o;
        return math::dot(q, F.a) > 0 && std::abs(math::dot(q, F.l)) < half_band && std::abs(math::dot(q, F.d)) < 0.04f;
    };
    const float len = (hallux ? 14.0f : 8.0f) * kMm;
    measure(F, pos, in, len + 1.5f * kMm, 1.5f * kMm, 0.5f * len + 1.5f * kMm, hallux ? 0.80f : 0.74f);
    return F;
}

bool nail_refine(std::span<const NailFrame> frames, Vec3 p) {
    for (const NailFrame& F : frames) {
        float t = 0, x = 0;
        if (F.ok && local(F, p, t, x, 4.0f * kMm / (F.s1 - F.s0), 3.0f * kMm / F.half_w)) return true;
    }
    return false;
}

NailLook nail_look(float t, float x, float aspect, bool big) {
    NailLook o;
    const float tp = 0.12f * x * x;        // proximal fold: convex towards the knuckle
    const float td = 1.0f - 0.08f * x * x; // free edge: convex towards the tip
    const float dp = (t - tp) * aspect, dd = (td - t) * aspect, ds = 1.0f - std::abs(x);
    o.edge_dist = std::min({dp, dd, ds});
    o.plate = smoothstep(-0.03f, 0.06f, o.edge_dist);
    const float lr = big ? 0.55f : 0.32f;
    const float q = (dp / lr) * (dp / lr) + (x / 0.62f) * (x / 0.62f);
    o.lunula = o.plate * (1.0f - smoothstep(0.65f, 1.0f, q)) * (big ? 1.0f : 0.5f);
    o.free_edge = o.plate * (1.0f - smoothstep(0.04f, 0.14f, dd));
    return o;
}

float nail_relief(float t, float x, float aspect, bool big, float groove_w) {
    const NailLook L = nail_look(t, x, aspect, big);
    const float tp = 0.12f * x * x, td = 1.0f - 0.08f * x * x;
    const float dist = std::min((t - tp) * aspect, 1.0f - std::abs(x)); // proximal/lateral border
    const bool distal = (td - t) * aspect < dist;
    const float groove = distal ? 0.0f : std::exp(-(dist / groove_w) * (dist / groove_w));
    return L.plate - groove;
}

void sculpt_nails(std::span<const NailFrame> frames, std::vector<Vec3>& pos, std::span<const std::uint32_t> tri) {
    const std::vector<Vec3> n = vertex_normals(pos, tri);
    std::vector<Vec3> disp(pos.size(), Vec3{0, 0, 0});
    std::vector<char> touched(pos.size(), 0);
    for (std::size_t i = 0; i < pos.size(); ++i) {
        for (const NailFrame& F : frames) {
            float t = 0, x = 0;
            if (!local(F, pos[i], t, x, 0.5f, 0.6f) || math::dot(n[i], F.d) < 0.1f) continue;
            const float aspect = (F.s1 - F.s0) / F.half_w;
            // Plate about 0.15 mm proud, fold groove about 0.25 mm deep and 1 mm wide.
            const float r = nail_relief(t, x, aspect, F.thumb_or_hallux, 1.0f * kMm / F.half_w);
            const float h = r > 0 ? 0.15f * kMm * r : 0.25f * kMm * r;
            disp[i] = n[i] * h;
            touched[i] = 1;
            break;
        }
    }
    // Two Jacobi passes over the touched vertices and their rings keep the groove smooth on the
    // refined (about 1.4 mm) fingertip edges.
    std::vector<std::vector<std::uint32_t>> ring(pos.size());
    for (std::size_t t = 0; t + 2 < tri.size(); t += 3)
        for (int k = 0; k < 3; ++k) {
            const std::uint32_t a = tri[t + std::size_t(k)], b = tri[t + std::size_t((k + 1) % 3)];
            if (touched[a] || touched[b]) ring[a].push_back(b), ring[b].push_back(a);
        }
    for (int pass = 0; pass < 2; ++pass) {
        std::vector<Vec3> next = disp;
        for (std::size_t i = 0; i < pos.size(); ++i) {
            if (ring[i].empty()) continue;
            Vec3 m{0, 0, 0};
            for (const std::uint32_t b : ring[i])
                m = m + disp[b];
            next[i] = disp[i] * 0.5f + m * (0.5f / float(ring[i].size()));
        }
        disp.swap(next);
    }
    for (std::size_t i = 0; i < pos.size(); ++i)
        pos[i] = pos[i] + disp[i];
}

std::vector<NailCoord> nail_coords(std::span<const NailFrame> frames, std::span<const Vec3> pos,
                                   std::span<const std::uint32_t> tri) {
    const std::vector<Vec3> n = vertex_normals(pos, tri);
    std::vector<NailCoord> out(pos.size());
    for (std::size_t i = 0; i < pos.size(); ++i)
        for (std::size_t k = 0; k < frames.size(); ++k) {
            float t = 0, x = 0;
            if (!local(frames[k], pos[i], t, x, 0.4f, 0.8f) || math::dot(n[i], frames[k].d) < -0.1f) continue;
            out[i] = {t, x, std::uint8_t(k + 1)};
            break;
        }
    return out;
}

} // namespace gamut::anatomy::detail
