// SPDX-License-Identifier: Apache-2.0
// MIMIC scalp hair (ADR-0622): hair cards grown on the body's own scalp.
//
//  1. Scalp mask: per skin vertex, from the vertex's direction about a head centre placed from the
//     eyes. The hairline elevation is a function of azimuth through measured landmarks of this
//     body (forehead height on the midline, ear top), high at the forehead, with temples, narrow
//     sideburns in front of the ears, over the ears and low at the nape; ears are excluded. Edges
//     are soft (density fades over a few degrees), so the hairline thins out like real hair.
//  2. Distance field: a 5 mm signed-distance grid of the skin around the head, neck and
//     shoulders (exact point-triangle distances in a 2 cm band, the inside found by flood fill).
//  3. Growth: roots are Poisson-disc samples of the masked scalp in three layers (inner, middle,
//     outer). Each strand leaves the skin along the style's comb direction with some lift, bends
//     under gravity, is pushed out to its layer's shell (and, for short styles, held on it) by
//     the distance field, and is cut where the style's cut line says (bob at the chin, long hair
//     below the shoulders). Strands are resampled to equal segments.
//  4. Cards: each strand is a ribbon lying in the hair surface (its width axis is the strand
//     direction crossed with the distance-field normal), tapered toward the tip, textured with a
//     procedural strand atlas (8 card variants: anti-aliased wavy strands with ragged tips, darker
//     roots; alpha is coverage, RGB a brightness variation the part's colour multiplies).
// Cards are skinned rigidly to Head near the scalp and blend to Neck and Chest where long hair
// rests on the back and shoulders.
#include "gamut/anatomy/mimic.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <limits>
#include <unordered_map>

namespace gamut::anatomy::mimic {
namespace {

using math::Vec3;

constexpr float kPi = 3.14159265f;

float frand(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return float(s >> 8) / float(1u << 24);
}
float smooth(float e0, float e1, float x) {
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
Vec3 unit_or(Vec3 v, Vec3 fb) {
    const float l = math::length(v);
    return l > 1e-9f ? v * (1.0f / l) : fb;
}
float closest_dist(Vec3 p, Vec3 a, Vec3 b, Vec3 c, Vec3& q) {
    // Ericson, Real-Time Collision Detection 5.1.5.
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = math::dot(ab, ap), d2 = math::dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return q = a, math::length(p - a);
    const Vec3 bp = p - b;
    const float d3 = math::dot(ab, bp), d4 = math::dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return q = b, math::length(p - b);
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return q = a + ab * (d1 / (d1 - d3)), math::length(p - q);
    const Vec3 cp = p - c;
    const float d5 = math::dot(ab, cp), d6 = math::dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return q = c, math::length(p - c);
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return q = a + ac * (d2 / (d2 - d6)), math::length(p - q);
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return q = b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6))), math::length(p - q);
    const float den = 1.0f / (va + vb + vc);
    q = a + ab * (vb * den) + ac * (vc * den);
    return math::length(p - q);
}

// Head frame of a MIMIC body: eye midpoint, scale (interocular / 63 mm).
struct Frame {
    Vec3 eyes{};
    float mm{0.001f};
    bool ok{false};
};
Frame frame_of(const Body& body) {
    Frame F;
    Vec3 e[2]{};
    int found = 0;
    for (const Joint& j : body.joints) {
        if (j.name == "Eye.L") e[0] = j.world_position, ++found;
        if (j.name == "Eye.R") e[1] = j.world_position, ++found;
    }
    if (found != 2) return F;
    F.eyes = (e[0] + e[1]) * 0.5f;
    F.mm = std::abs(e[0].x - e[1].x) / 63.0f;
    F.ok = F.mm > 1e-5f;
    return F;
}
int joint_index(const Body& body, std::string_view n) {
    for (std::size_t j = 0; j < body.joints.size(); ++j)
        if (body.joints[j].name == n) return int(j);
    return -1;
}

// ---- Scalp mask ----------------------------------------------------------------------------

struct ScalpModel {
    Vec3 centre;       // spherical centre (world)
    float forehead{0}; // hairline elevation on the midline (degrees)
    float ear_top{0};  // elevation of the top of the ear (degrees)
    float ear_x{0};    // |x| beyond which a vertex near the ear band is ear (metres from the centre)
    float ear_top_mm{0}; // top of the ear above the eye line (head mm)
    float ear_cy{0}, ear_cz{0}, ear_maxx{0}; // ear centre (head mm) and lateral extreme
};

ScalpModel scalp_model(const Body& body, const Frame& F) {
    ScalpModel S;
    const float mm = F.mm;
    S.centre = F.eyes + Vec3{0, 22.0f * mm, -78.0f * mm};
    const std::uint32_t nr = info().vertices;
    const auto elev = [&](Vec3 p) {
        const Vec3 d = p - S.centre;
        return std::atan2(d.y, std::hypot(d.x, d.z)) * 180.0f / kPi;
    };
    // Forehead hairline: 66 mm above the eye line on the midline (an average adult hairline).
    float best = 1e9f;
    S.forehead = 30.0f;
    for (std::uint32_t v = 0; v < nr; ++v) {
        const Vec3 q = (body.positions[v] - F.eyes) / mm;
        if (std::abs(q.x) > 4.0f || q.z < 0.0f) continue;
        const float err = std::abs(q.y - 66.0f);
        if (err < best) best = err, S.forehead = elev(body.positions[v]);
    }
    // Ears: the most lateral skin in the ear band; the ear top is the highest vertex within 12 mm
    // of that extreme.
    float maxx = 0;
    for (std::uint32_t v = 0; v < nr; ++v) {
        const Vec3 q = (body.positions[v] - F.eyes) / mm;
        if (q.y < -45.0f || q.y > 30.0f || q.z < -75.0f || q.z > 5.0f) continue;
        maxx = std::max(maxx, std::abs(q.x));
    }
    float top = -1e9f;
    for (std::uint32_t v = 0; v < nr; ++v) {
        const Vec3 q = (body.positions[v] - F.eyes) / mm;
        if (q.y < -45.0f || q.y > 30.0f || q.z < -75.0f || q.z > 5.0f || std::abs(q.x) < maxx - 12.0f) continue;
        top = std::max(top, q.y);
    }
    S.ear_top = elev(F.eyes + Vec3{maxx * mm, top * mm, -40.0f * mm});
    S.ear_x = (maxx - 9.0f) * mm;
    S.ear_top_mm = top;
    S.ear_maxx = maxx;
    double sy = 0, sz = 0;
    int cnt = 0;
    for (std::uint32_t v = 0; v < nr; ++v) {
        const Vec3 q = (body.positions[v] - F.eyes) / mm;
        if (q.y < -45.0f || q.y > 30.0f || q.z < -75.0f || q.z > 5.0f || std::abs(q.x) < maxx - 6.0f) continue;
        sy += q.y, sz += q.z, ++cnt;
    }
    if (cnt) S.ear_cy = float(sy / cnt), S.ear_cz = float(sz / cnt);
    // The ear top (~30 mm above its centre) sets the hairline over the ear; the temples can be as
    // wide as the ear, so the band maximum alone is not the ear.
    S.ear_top_mm = std::min(top, S.ear_cy + 30.0f);
    S.ear_top = elev(F.eyes + Vec3{maxx * mm, S.ear_top_mm * mm, S.ear_cz * mm});
    return S;
}

// Hairline elevation (degrees) at azimuth a (degrees, 0 = front, 90 = side, 180 = back).
float hairline(const ScalpModel& S, float a) {
    a = std::abs(a);
    struct K {
        float a, e;
    };
    // Frontal hairline runs level to the outer eye corner (~30 deg), recedes slightly at the temples,
    // turns down in front of the ear into the sideburn, wraps over the ear and descends to the nape.
    const K k[] = {{0, S.forehead},       {24, S.forehead - 1},  {38, S.forehead - 5},  {50, S.forehead - 14},
                   {58, S.ear_top + 6},    {66, S.ear_top - 22},  {74, S.ear_top - 32},  {82, S.ear_top - 28},
                   {88, S.ear_top + 2},    {112, S.ear_top + 4},  {128, S.ear_top - 10}, {150, S.ear_top - 34},
                   {180, S.ear_top - 44}};
    for (std::size_t i = 1; i < std::size(k); ++i)
        if (a <= k[i].a) {
            const float t = (a - k[i - 1].a) / (k[i].a - k[i - 1].a);
            return k[i - 1].e + (k[i].e - k[i - 1].e) * smooth(0, 1, t);
        }
    return k[std::size(k) - 1].e;
}

float mask_at(const ScalpModel& S, const Frame& F, Vec3 p) {
    const Vec3 d = p - S.centre;
    const float az = std::atan2(d.x, d.z) * 180.0f / kPi, el = std::atan2(d.y, std::hypot(d.x, d.z)) * 180.0f / kPi;
    float m = smooth(hairline(S, az) - 1.0f, hairline(S, az) + 5.0f, el);
    // Ears and the face in front of the sideburns never grow scalp hair.
    const Vec3 q = (p - F.eyes) / F.mm;
    if (std::abs(q.x) > S.ear_maxx - 16.0f) { // the ear: an ellipse around its measured centre
        const float ey = (q.y - S.ear_cy) / 34.0f, ez = (q.z - S.ear_cz) / 22.0f;
        m *= smooth(0.85f, 1.15f, std::sqrt(ey * ey + ez * ez));
    }
    if (q.z > 10.0f && q.y < 40.0f) m = 0;
    return m;
}

// ---- Distance field ------------------------------------------------------------------------

struct Sdf {
    Vec3 origin;
    float cell{0.005f};
    int nx{0}, ny{0}, nz{0};
    std::vector<float> d;
    float band{0.02f};
    [[nodiscard]] float at(int x, int y, int z) const {
        x = std::clamp(x, 0, nx - 1), y = std::clamp(y, 0, ny - 1), z = std::clamp(z, 0, nz - 1);
        return d[(std::size_t(z) * std::size_t(ny) + std::size_t(y)) * std::size_t(nx) + std::size_t(x)];
    }
    [[nodiscard]] float sample(Vec3 p) const {
        const Vec3 g = (p - origin) / cell;
        const int x = int(std::floor(g.x)), y = int(std::floor(g.y)), z = int(std::floor(g.z));
        const float fx = g.x - float(x), fy = g.y - float(y), fz = g.z - float(z);
        float r = 0;
        for (int k = 0; k < 8; ++k) {
            const int dx = k & 1, dy = (k >> 1) & 1, dz = (k >> 2) & 1;
            r += at(x + dx, y + dy, z + dz) * (dx ? fx : 1 - fx) * (dy ? fy : 1 - fy) * (dz ? fz : 1 - fz);
        }
        return r;
    }
    [[nodiscard]] Vec3 grad(Vec3 p) const {
        const float h = cell * 0.75f;
        return unit_or(Vec3{sample(p + Vec3{h, 0, 0}) - sample(p - Vec3{h, 0, 0}), sample(p + Vec3{0, h, 0}) - sample(p - Vec3{0, h, 0}),
                            sample(p + Vec3{0, 0, h}) - sample(p - Vec3{0, 0, h})},
                       Vec3{0, 1, 0});
    }
};

Sdf build_sdf(const Body& body, const Frame& F) {
    Sdf S;
    const float s = F.mm; // metres per head millimetre
    S.cell = 5.0f * s;
    S.band = 4.0f * S.cell;
    const Vec3 lo = F.eyes + Vec3{-240.0f, -560.0f, -230.0f} * s, hi = F.eyes + Vec3{240.0f, 170.0f, 200.0f} * s;
    S.origin = lo;
    S.nx = int((hi.x - lo.x) / S.cell) + 1;
    S.ny = int((hi.y - lo.y) / S.cell) + 1;
    S.nz = int((hi.z - lo.z) / S.cell) + 1;
    const std::size_t n = std::size_t(S.nx) * std::size_t(S.ny) * std::size_t(S.nz);
    std::vector<float> ud(n, std::numeric_limits<float>::infinity());
    std::vector<float> sgn(n, 0.0f);
    const BodyPart& skin = body.parts[0];
    for (std::uint32_t t = 0; t + 2 < skin.index_count; t += 3) {
        const Vec3 a = body.positions[body.indices[skin.first_index + t]], b = body.positions[body.indices[skin.first_index + t + 1]],
                   c = body.positions[body.indices[skin.first_index + t + 2]];
        const Vec3 tl = math::min(math::min(a, b), c) - Vec3{S.band, S.band, S.band}, th = math::max(math::max(a, b), c) + Vec3{S.band, S.band, S.band};
        if (th.x < lo.x || th.y < lo.y || th.z < lo.z || tl.x > hi.x || tl.y > hi.y || tl.z > hi.z) continue;
        const Vec3 fn = math::cross(b - a, c - a);
        const int x0 = std::max(0, int(std::ceil((tl.x - lo.x) / S.cell))), x1 = std::min(S.nx - 1, int(std::floor((th.x - lo.x) / S.cell)));
        const int y0 = std::max(0, int(std::ceil((tl.y - lo.y) / S.cell))), y1 = std::min(S.ny - 1, int(std::floor((th.y - lo.y) / S.cell)));
        const int z0 = std::max(0, int(std::ceil((tl.z - lo.z) / S.cell))), z1 = std::min(S.nz - 1, int(std::floor((th.z - lo.z) / S.cell)));
        for (int z = z0; z <= z1; ++z)
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) {
                    const Vec3 p = lo + Vec3{float(x), float(y), float(z)} * S.cell;
                    Vec3 q;
                    const float dist = closest_dist(p, a, b, c, q);
                    const std::size_t i = (std::size_t(z) * std::size_t(S.ny) + std::size_t(y)) * std::size_t(S.nx) + std::size_t(x);
                    if (dist < ud[i]) {
                        ud[i] = dist;
                        sgn[i] = math::dot(p - q, fn) >= 0 ? 1.0f : -1.0f;
                    }
                }
    }
    // Far cells: flood fill from the boundary through cells that are not known to be inside.
    S.d.assign(n, -S.band);
    std::vector<char> outside(n, 0);
    std::deque<std::size_t> queue;
    const auto idx = [&](int x, int y, int z) { return (std::size_t(z) * std::size_t(S.ny) + std::size_t(y)) * std::size_t(S.nx) + std::size_t(x); };
    const auto push = [&](int x, int y, int z) {
        if (x < 0 || y < 0 || z < 0 || x >= S.nx || y >= S.ny || z >= S.nz) return;
        const std::size_t i = idx(x, y, z);
        if (outside[i] || (std::isfinite(ud[i]) && sgn[i] < 0)) return;
        outside[i] = 1;
        queue.push_back(i);
    };
    for (int z = 0; z < S.nz; ++z)
        for (int y = 0; y < S.ny; ++y)
            for (int x = 0; x < S.nx; ++x)
                if (x == 0 || y == 0 || z == 0 || x == S.nx - 1 || y == S.ny - 1 || z == S.nz - 1) push(x, y, z);
    while (!queue.empty()) {
        const std::size_t i = queue.front();
        queue.pop_front();
        if (std::isfinite(ud[i])) continue; // band cells are walls; they keep their own sign
        const int x = int(i % std::size_t(S.nx)), y = int(i / std::size_t(S.nx) % std::size_t(S.ny)), z = int(i / (std::size_t(S.nx) * std::size_t(S.ny)));
        push(x + 1, y, z), push(x - 1, y, z), push(x, y + 1, z), push(x, y - 1, z), push(x, y, z + 1), push(x, y, z - 1);
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (std::isfinite(ud[i])) S.d[i] = std::min(ud[i], S.band) * sgn[i];
        else S.d[i] = outside[i] ? S.band : -S.band;
    }
    return S;
}

// ---- Styles --------------------------------------------------------------------------------

struct StyleSpec {
    float length;      // head millimetres
    int segments;
    float lift;        // radians off the scalp at the root
    float gravity;     // bend per segment toward -Y
    float hug;         // 1 = held on the shell over the head, 0 = free
    float cut;         // cut height in head mm relative to the eye line (very low = none)
    float card_width;  // head mm at the root
    float spacing;     // root spacing per layer (head mm)
    float part_x;      // parting (head mm, + = character's left)
};

StyleSpec spec(HairStyle s) {
    switch (s) {
    case HairStyle::Crop: return {48, 6, 0.40f, 0.02f, 1.0f, -1e9f, 11, 8.0f, 0};
    case HairStyle::SidePart: return {115, 10, 0.28f, 0.10f, 0.85f, -1e9f, 13, 8.5f, 28};
    case HairStyle::Bob: return {240, 14, 0.22f, 0.20f, 0.70f, -112, 14, 8.5f, 0};
    case HairStyle::Long: return {430, 18, 0.22f, 0.22f, 0.65f, -380, 14, 8.5f, -8};
    case HairStyle::None: break;
    }
    return {};
}

// Comb direction at a root (head-local q in head mm, normal n), before projection onto the scalp.
Vec3 comb(HairStyle s, const StyleSpec& st, Vec3 q, Vec3 n) {
    const float top = std::clamp(n.y * 1.4f, 0.0f, 1.0f);
    const float back = smooth(-40.0f, -100.0f, q.z);
    switch (s) {
    case HairStyle::Crop: return unit_or(Vec3{0, 0.25f, -1} * top + Vec3{0.15f * std::clamp(q.x / 40.0f, -1.0f, 1.0f), -1, -0.45f} * (1 - top), Vec3{0, 0, -1});
    case HairStyle::SidePart: {
        const float side = q.x > st.part_x ? 1.0f : -1.0f;
        const Vec3 over = side > 0 ? Vec3{1, -0.2f, -0.25f} : Vec3{-1, 0.05f, -0.12f};
        const Vec3 fringe = Vec3{-1, -0.05f, 0.35f};
        const float front = smooth(10.0f, 45.0f, q.z) * (side < 0 ? 1.0f : 0.0f);
        const float soft = std::clamp((q.x - st.part_x) / 45.0f, -1.0f, 1.0f);
        const Vec3 v = (over * (1 - front) + fringe * front) * (1 - back) + Vec3{0.1f * soft, -1, -0.3f} * back;
        return unit_or(v * (0.4f + 0.6f * top) + Vec3{0.2f * side, -1, -0.2f} * (0.6f - 0.6f * top), Vec3{side, 0, 0});
    }
    case HairStyle::Bob:
    case HairStyle::Long: {
        // The parting ends at the crown; behind it the hair falls without a split.
        const float soft = std::clamp(q.x / 45.0f, -1.0f, 1.0f);
        const float crown = smooth(-20.0f, -75.0f, q.z);
        const float side = (q.x > st.part_x ? 1.0f : -1.0f) * (1 - crown) + soft * crown;
        const Vec3 v = Vec3{side, -0.15f, -0.1f} * (1 - back) + Vec3{0.08f * soft, -1, -0.25f} * back;
        return unit_or(v * (0.5f + 0.5f * top) + Vec3{0.25f * side, -1, -0.1f} * (0.5f - 0.5f * top), Vec3{0, -1, 0});
    }
    case HairStyle::None: break;
    }
    return {0, -1, 0};
}

// Closest point on triangle abc to p (Ericson, Real-Time Collision Detection 5.1.5).
Vec3 closest_on_triangle(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = math::dot(ab, ap), d2 = math::dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return a;
    const Vec3 bp = p - b;
    const float d3 = math::dot(ab, bp), d4 = math::dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return b;
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
    const Vec3 cp = p - c;
    const float d5 = math::dot(ab, cp), d6 = math::dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return c;
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const float den = 1.0f / (va + vb + vc);
    return a + ab * (vb * den) + ac * (vc * den);
}

// Exact skin clearance: the distance field's 5 mm cells cannot resolve thin ears, so card points
// are finally pushed out along the nearest skin triangle's outward normal (bucketed triangles).
struct SkinTris {
    const Body& b;
    const BodyPart& skin;
    float cell;
    std::unordered_map<std::int64_t, std::vector<std::uint32_t>> grid;
    static std::int64_t key(int x, int y, int z) { return (std::int64_t(x) * 73856093) ^ (std::int64_t(y) * 19349663) ^ (std::int64_t(z) * 83492791); }
    SkinTris(const Body& body, Vec3 lo, Vec3 hi, float c) : b(body), skin(body.parts[0]), cell(c) {
        for (std::uint32_t t = 0; t < skin.index_count; t += 3) {
            const std::uint32_t* ix = &b.indices[skin.first_index + t];
            Vec3 mn = b.positions[ix[0]], mx = mn;
            for (int k = 1; k < 3; ++k) mn = math::min(mn, b.positions[ix[k]]), mx = math::max(mx, b.positions[ix[k]]);
            if (mx.x < lo.x || mx.y < lo.y || mx.z < lo.z || mn.x > hi.x || mn.y > hi.y || mn.z > hi.z) continue;
            for (int x = int(std::floor(mn.x / cell)); x <= int(std::floor(mx.x / cell)); ++x)
                for (int y = int(std::floor(mn.y / cell)); y <= int(std::floor(mx.y / cell)); ++y)
                    for (int z = int(std::floor(mn.z / cell)); z <= int(std::floor(mx.z / cell)); ++z) grid[key(x, y, z)].push_back(t);
        }
    }
    // Pushes p out to at least `clear` metres above the nearest triangle within one cell.
    Vec3 push_out(Vec3 p, float clear) const {
        const int cx = int(std::floor(p.x / cell)), cy = int(std::floor(p.y / cell)), cz = int(std::floor(p.z / cell));
        float bd = 1e9f;
        Vec3 bq{}, bn{};
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
                for (int dz = -1; dz <= 1; ++dz) {
                    const auto it = grid.find(key(cx + dx, cy + dy, cz + dz));
                    if (it == grid.end()) continue;
                    for (const std::uint32_t t : it->second) {
                        const std::uint32_t* ix = &b.indices[skin.first_index + t];
                        const Vec3 q = closest_on_triangle(p, b.positions[ix[0]], b.positions[ix[1]], b.positions[ix[2]]);
                        const float d = math::length(p - q);
                        if (d >= bd) continue;
                        Vec3 fn = math::cross(b.positions[ix[1]] - b.positions[ix[0]], b.positions[ix[2]] - b.positions[ix[0]]);
                        if (math::dot(fn, b.normals[ix[0]] + b.normals[ix[1]] + b.normals[ix[2]]) < 0) fn = fn * -1.0f;
                        bd = d, bq = q, bn = unit_or(fn, Vec3{0, 1, 0});
                    }
                }
        if (bd > cell) return p;
        const float side = math::dot(p - bq, bn);
        return side < clear ? p + bn * (clear - side) : p;
    }
};

// ---- Strand atlas --------------------------------------------------------------------------

constexpr int kVariants = 8;

std::vector<std::uint8_t> bake_atlas(std::uint32_t size, std::uint32_t seed) {
    const int W = int(size), H = int(size), cw = W / kVariants;
    std::vector<float> a(std::size_t(W * H), 0.0f), lum(std::size_t(W * H), 0.0f), wsum(std::size_t(W * H), 0.0f);
    std::uint32_t s = 0x6A1Bu ^ (seed * 2654435761u);
    for (int var = 0; var < kVariants; ++var) {
        const int strands = int(float(cw) * 0.6f);
        for (int k = 0; k < strands; ++k) {
            const float x0 = (0.06f + 0.88f * frand(s)) * float(cw);
            const float amp = (0.5f + 2.5f * frand(s)) * float(cw) / 128.0f, freq = 1.0f + 3.0f * frand(s), ph = 6.28f * frand(s);
            const float drift = (frand(s) - 0.5f) * 0.12f * float(cw);
            const float v0 = 0.12f * frand(s) * frand(s), v1 = 0.45f + 0.55f * std::sqrt(frand(s)); // staggered ends hide card edges
            const float w0 = (0.7f + 0.8f * frand(s)) * float(cw) / 128.0f;
            const float bright = 0.8f + 0.3f * frand(s);
            for (int y = int(v0 * float(H)); y < int(v1 * float(H)); ++y) {
                const float v = float(y) / float(H), t = (v - v0) / (v1 - v0);
                const float xc = float(var * cw) + x0 + amp * std::sin(6.2832f * freq * v + ph) + drift * v;
                const float w = w0 * (1.0f - 0.65f * t * t), half = 0.5f * w;
                for (int x = int(xc - half - 1); x <= int(xc + half + 1); ++x) {
                    if (x < var * cw || x >= (var + 1) * cw) continue;
                    const float cov = std::clamp(half + 0.5f - std::abs(float(x) + 0.5f - xc), 0.0f, 1.0f) * (1.0f - 0.35f * smooth(0.8f, 1.0f, t));
                    if (cov <= 0) continue;
                    const std::size_t i = std::size_t(y * W + x);
                    a[i] = 1.0f - (1.0f - a[i]) * (1.0f - cov);
                    const float root = 0.85f + 0.15f * smooth(0.0f, 0.1f, v);
                    lum[i] += cov * bright * root;
                    wsum[i] += cov;
                }
            }
        }
    }
    std::vector<std::uint8_t> rgba(std::size_t(W * H) * 4);
    for (std::size_t i = 0; i < a.size(); ++i) {
        // Linear brightness in 0.4..1 stored as sRGB; empty texels keep a mid value so filtering
        // at strand edges does not darken.
        const float l = wsum[i] > 0 ? std::clamp(lum[i] / wsum[i], 0.0f, 1.0f) : 0.8f;
        const float srgb = l <= 0.0031308f ? 12.92f * l : 1.055f * std::pow(l, 1.0f / 2.4f) - 0.055f;
        const auto b = std::uint8_t(std::lround(std::clamp(srgb, 0.0f, 1.0f) * 255.0f));
        rgba[4 * i] = rgba[4 * i + 1] = rgba[4 * i + 2] = b;
        rgba[4 * i + 3] = std::uint8_t(std::lround(std::clamp(a[i], 0.0f, 1.0f) * 255.0f));
    }
    return rgba;
}

} // namespace

std::span<const std::string_view> hair_style_names() noexcept {
    static constexpr std::string_view kNames[] = {"none", "crop", "side_part", "bob", "long"};
    return kNames;
}

std::vector<float> scalp_mask(const Body& body) {
    std::vector<float> m(body.positions.size(), 0.0f);
    const Frame F = frame_of(body);
    if (body.model != Model::Mimic || !F.ok || body.parts.empty() || body.positions.size() < info().vertices) return m;
    const ScalpModel S = scalp_model(body, F);
    const int head = joint_index(body, "Head");
    for (std::uint32_t v = 0; v < info().vertices; ++v) {
        float hw = 0; // weight on Head and its descendants (jaw, eyes, face joints)
        for (int k = 0; k < 4; ++k) {
            int j = int(body.skin_joints[v][std::size_t(k)]);
            while (j >= 0 && j != head) j = body.joints[std::size_t(j)].parent;
            if (j == head) hw += body.skin_weights[v][std::size_t(k)];
        }
        m[v] = hw > 0.5f ? mask_at(S, F, body.positions[v]) : 0.0f;
    }
    return m;
}

bool add_hair(Body& body, const HairOptions& options) {
    const Frame F = frame_of(body);
    if (body.model != Model::Mimic || !F.ok || body.parts.empty() || options.style == HairStyle::None) return false;
    for (const BodyPart& p : body.parts)
        if (p.name == "hair_scalp") return false;
    const int head = joint_index(body, "Head"), neck = joint_index(body, "Neck"), chest = joint_index(body, "Chest");
    if (head < 0 || neck < 0 || chest < 0) return false;
    const StyleSpec st = spec(options.style);
    const float mm = F.mm;
    const float length = st.length * std::clamp(options.length_scale, 0.3f, 2.0f);
    const std::vector<float> mask = scalp_mask(body);
    const Sdf sdf = build_sdf(body, F);
    std::uint32_t rs = 0x9E37u + options.seed * 7919u;

    // Scalp triangles with their masked areas.
    const BodyPart& skin = body.parts[0];
    std::vector<std::uint32_t> tri;
    std::vector<double> cdf;
    double total = 0;
    for (std::uint32_t t = 0; t + 2 < skin.index_count; t += 3) {
        const std::uint32_t a = body.indices[skin.first_index + t], b = body.indices[skin.first_index + t + 1], c = body.indices[skin.first_index + t + 2];
        const float m = (mask[a] + mask[b] + mask[c]) / 3.0f;
        if (m <= 0.02f) continue;
        total += double(math::length(math::cross(body.positions[b] - body.positions[a], body.positions[c] - body.positions[a])) * 0.5f);
        tri.push_back(t);
        cdf.push_back(total);
    }
    if (tri.empty()) return false;

    struct Card {
        std::vector<Vec3> p;
        std::vector<Vec3> side;
        float width{0};
        int variant{0};
        float vmax{1};
    };
    std::vector<Card> cards;
    const float offsets[3] = {1.2f, 3.5f, 6.0f}; // shell per layer, head mm
    const float density = std::clamp(options.density, 0.25f, 2.0f);
    for (int layer = 0; layer < 3; ++layer) {
        const float spacing = st.spacing * (layer == 2 ? 1.1f : 1.0f) / std::sqrt(density) * mm;
        const auto target = std::size_t(total / double(spacing * spacing) * 0.9);
        std::unordered_map<std::int64_t, std::vector<Vec3>> grid;
        const auto key = [&](Vec3 p) {
            const auto cx = std::int64_t(std::floor(p.x / spacing)), cy = std::int64_t(std::floor(p.y / spacing)), cz = std::int64_t(std::floor(p.z / spacing));
            return (cx * 73856093) ^ (cy * 19349663) ^ (cz * 83492791);
        };
        std::size_t made = 0, tries = 0;
        while (made < target && tries < target * 30) {
            ++tries;
            const double r = double(frand(rs)) * total;
            const std::size_t k = std::size_t(std::lower_bound(cdf.begin(), cdf.end(), r) - cdf.begin());
            const std::uint32_t t = tri[std::min(k, tri.size() - 1)];
            const std::uint32_t ia = body.indices[skin.first_index + t], ib = body.indices[skin.first_index + t + 1], ic = body.indices[skin.first_index + t + 2];
            float u = frand(rs), v = frand(rs);
            if (u + v > 1) u = 1 - u, v = 1 - v;
            const float w = 1 - u - v;
            const float m = mask[ia] * w + mask[ib] * u + mask[ic] * v;
            if (frand(rs) > m) continue;
            Vec3 root = body.positions[ia] * w + body.positions[ib] * u + body.positions[ic] * v;
            Vec3 nrm = unit_or(body.normals[ia] * w + body.normals[ib] * u + body.normals[ic] * v, Vec3{0, 1, 0});
            bool close = false;
            for (int dx = -1; dx <= 1 && !close; ++dx)
                for (int dy = -1; dy <= 1 && !close; ++dy)
                    for (int dz = -1; dz <= 1 && !close; ++dz) {
                        const auto it = grid.find(key(root + Vec3{float(dx), float(dy), float(dz)} * spacing));
                        if (it == grid.end()) continue;
                        for (const Vec3& o : it->second)
                            if (math::length(o - root) < spacing) close = true;
                    }
            if (close) continue;
            grid[key(root)].push_back(root);
            ++made;

            // Grow.
            Vec3 q = (root - F.eyes) / mm;
            Vec3 c = comb(options.style, st, q, nrm);
            c = unit_or(c - nrm * math::dot(c, nrm), Vec3{0, -1, 0});
            float lift = st.lift * (0.7f + 0.6f * frand(rs));
            if (options.style == HairStyle::SidePart || options.style == HairStyle::Bob ||
                options.style == HairStyle::Long) {
                // A parting is a line, not a strip: roots within a spacing of it move back against
                // the comb to start 0.8 mm from the line and leave the scalp flatter there, as real
                // parted hair does (ADR-0637). It fades out toward the crown with the split.
                const float dp = q.x - st.part_x, reach = 1.3f * st.spacing;
                const float on = (1.0f - smooth(-30.0f, -80.0f, q.z)) * smooth(0.25f, 0.55f, nrm.y);
                if (on > 0 && std::abs(dp) < reach && c.x * dp > 0) {
                    const float back = std::min((std::abs(dp) - 0.8f) / std::max(std::abs(c.x), 0.35f), 12.0f) * on;
                    if (back > 0) {
                        Vec3 at = root - c * (back * mm);
                        at = at - sdf.grad(at) * sdf.sample(at);
                        root = at;
                        nrm = sdf.grad(at);
                        q = (root - F.eyes) / mm;
                    }
                    lift *= 1.0f - 0.5f * on * (1.0f - std::abs(dp) / reach);
                }
            }
            const float len = length * (layer == 0 ? 0.88f : 1.0f) * (1.0f - 0.18f * frand(rs)) * (0.55f + 0.45f * m) * mm;
            const float shell = offsets[layer] * mm;
            const int S = st.segments * 2;
            const float ds = len / float(S);
            Vec3 dir = unit_or(c * std::cos(lift) + nrm * std::sin(lift), c);
            std::vector<Vec3> pts{root - nrm * (0.8f * mm)};
            Vec3 p = root;
            pts.push_back(p);
            const float cut_y = F.eyes.y + st.cut * mm;
            bool cut = false;
            for (int i = 0; i < S && !cut; ++i) {
                const Vec3 g = sdf.grad(p);
                // Comb flow fades out and gravity takes over along the strand.
                const float along = float(i) / float(S);
                Vec3 flow = comb(options.style, st, (p - F.eyes) / mm, g);
                flow = unit_or(flow - g * math::dot(flow, g), flow);
                dir = unit_or(dir + flow * (0.35f * (1 - along)) + Vec3{0, -1, 0} * (st.gravity * (0.4f + along)), dir);
                Vec3 n = p + dir * ds;
                const float d = sdf.sample(n);
                if (d < shell) n = n + sdf.grad(n) * (shell - d);
                else if (st.hug > 0 && d < shell + 14.0f * mm) {
                    // Hair hugs the skull but hangs free below the occiput (it does not follow the nape).
                    const float skull = smooth(-75.0f, -35.0f, (n.y - F.eyes.y) / mm);
                    n = n - sdf.grad(n) * ((d - shell) * st.hug * 0.6f * skull);
                }
                n = p + unit_or(n - p, dir) * ds;
                if (n.y < cut_y) {
                    const float f = (p.y - cut_y) / std::max(p.y - n.y, 1e-6f);
                    n = p + (n - p) * std::clamp(f, 0.0f, 1.0f);
                    cut = true;
                }
                dir = unit_or(n - p, dir);
                p = n;
                pts.push_back(p);
            }
            // Resample to st.segments equal segments (plus the buried root point).
            std::vector<float> acc{0};
            for (std::size_t i = 1; i < pts.size(); ++i) acc.push_back(acc.back() + math::length(pts[i] - pts[i - 1]));
            const float L = acc.back();
            if (L < 6.0f * mm) continue;
            Card card;
            const int seg = st.segments;
            for (int i = 0; i <= seg; ++i) {
                const float target_len = L * float(i) / float(seg);
                std::size_t j = 1;
                while (j + 1 < acc.size() && acc[j] < target_len) ++j;
                const float f = (target_len - acc[j - 1]) / std::max(acc[j] - acc[j - 1], 1e-9f);
                card.p.push_back(pts[j - 1] + (pts[j] - pts[j - 1]) * std::clamp(f, 0.0f, 1.0f));
            }
            for (int i = 0; i <= seg; ++i) {
                const Vec3 tng = unit_or(card.p[std::size_t(std::min(i + 1, seg))] - card.p[std::size_t(std::max(i - 1, 0))], dir);
                Vec3 out = sdf.grad(card.p[std::size_t(i)]);
                if (std::abs(math::dot(out, tng)) > 0.95f) out = unit_or(card.p[std::size_t(i)] - (F.eyes + Vec3{0, 20.0f * mm, -70.0f * mm}), Vec3{0, 1, 0});
                card.side.push_back(unit_or(math::cross(tng, out), Vec3{1, 0, 0}));
            }
            card.width = st.card_width * (layer == 2 ? 0.85f : 1.0f) * (0.8f + 0.4f * frand(rs)) * mm * (0.6f + 0.4f * m);
            card.variant = int(frand(rs) * kVariants) % kVariants;
            card.vmax = std::clamp(L / (120.0f * mm), 0.35f, 1.0f); // short cards use the root end of the atlas
            cards.push_back(std::move(card));
        }
    }
    if (cards.empty()) return false;
    {
        Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
        for (const Card& c : cards)
            for (const Vec3& p : c.p) lo = math::min(lo, p), hi = math::max(hi, p);
        const SkinTris tris(body, lo - Vec3{0.02f, 0.02f, 0.02f}, hi + Vec3{0.02f, 0.02f, 0.02f}, 8.0f * mm);
        for (Card& c : cards)
            for (std::size_t i = 1; i < c.p.size(); ++i) c.p[i] = tris.push_out(c.p[i], 0.8f * mm);
    }

    // Append the part.
    BodyPart part;
    part.name = "hair_scalp";
    part.first_index = std::uint32_t(body.indices.size());
    part.base_color = {options.color[0], options.color[1], options.color[2], 1.0f};
    part.roughness = 0.6f; // with the anisotropic highlight (glb.cpp); glossier reads as wet plastic
    part.double_sided = true;
    part.alpha_cutoff = 0.35f;
    const float neck_y = body.joints[std::size_t(neck)].world_position.y, chest_y = body.joints[std::size_t(chest)].world_position.y;
    const float head_y = body.joints[std::size_t(head)].world_position.y;
    for (const Card& c : cards) {
        const auto first = std::uint32_t(body.positions.size());
        const int seg = int(c.p.size()) - 1;
        const float u0 = (float(c.variant) + 0.04f) / float(kVariants), u1 = (float(c.variant) + 0.96f) / float(kVariants);
        for (int i = 0; i <= seg; ++i) {
            const float t = float(i) / float(seg);
            const float w = c.width * (1.0f - 0.45f * t) * 0.5f;
            const Vec3 P = c.p[std::size_t(i)], B = c.side[std::size_t(i)];
            const Vec3 tng = unit_or(c.p[std::size_t(std::min(i + 1, seg))] - c.p[std::size_t(std::max(i - 1, 0))], Vec3{0, -1, 0});
            Vec3 n = unit_or(math::cross(B, tng), Vec3{0, 1, 0});
            if (math::dot(n, sdf.grad(P)) < 0) n = n * -1.0f;
            // Normals bent toward the head's shell normal: the cards shade as one mass of hair
            // instead of as separate shingles (ADR-0637).
            n = unit_or(n * 0.35f + sdf.grad(P) * 0.65f, n);
            // Head near the scalp; long hair resting below the neck blends to Neck and Chest.
            std::array<std::uint8_t, 4> j{std::uint8_t(head), std::uint8_t(neck), std::uint8_t(chest), 0};
            const float below = smooth(neck_y + 0.25f * (head_y - neck_y), neck_y - 0.02f, P.y);
            const float chest_w = smooth(neck_y - 0.02f, chest_y + 0.05f, P.y);
            std::array<float, 4> wt{1.0f - below, below * (1.0f - chest_w), below * chest_w, 0};
            // Unused influences point at joint 0 (glTF: no joint with zero weight).
            for (int q = 0; q < 4; ++q)
                if (wt[std::size_t(q)] <= 0.0f) wt[std::size_t(q)] = 0.0f, j[std::size_t(q)] = 0;
            if (wt[0] <= 0.0f) std::swap(j[0], j[2]), std::swap(wt[0], wt[2]); // keep slot 0 weighted
            for (int k = 0; k < 2; ++k) {
                body.positions.push_back(P + B * (k == 0 ? -w : w));
                body.normals.push_back(n);
                // Short cards use the root end of the atlas, but their last 40 % runs out to the
                // atlas tip so the strands end staggered there instead of cut square (ADR-0637).
                const float v = t < 0.6f ? t * c.vmax : 0.6f * c.vmax + (1.0f - 0.6f * c.vmax) * (t - 0.6f) / 0.4f;
                body.uvs.push_back({k == 0 ? u0 : u1, v});
                body.skin_joints.push_back(j);
                body.skin_weights.push_back(wt);
            }
        }
        for (int i = 0; i < seg; ++i) {
            const std::uint32_t a = first + std::uint32_t(2 * i), b = a + 1, c2 = a + 2, d = a + 3;
            // Wound so the face normal is the outward vertex normal: double-sided shaders flip the
            // normal on back faces, and the reverse winding lit every card from inside the head.
            body.indices.insert(body.indices.end(), {a, b, c2, b, d, c2});
        }
    }
    part.index_count = std::uint32_t(body.indices.size()) - part.first_index;
    const std::uint32_t ts = std::clamp<std::uint32_t>(options.texture_size, 256, 4096);
    body.textures.push_back({"HairCards", ts, ts, bake_atlas(ts, options.seed)});
    part.base_color_texture = int(body.textures.size() - 1);
    body.parts.push_back(std::move(part));
    return true;
}

} // namespace gamut::anatomy::mimic
