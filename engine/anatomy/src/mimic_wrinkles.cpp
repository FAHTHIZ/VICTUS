// SPDX-License-Identifier: Apache-2.0
// MIMIC animated wrinkle maps (ADR-0696). Expression wrinkles (forehead lines when the brows rise,
// frown lines, crow's feet, bunny lines, lip lines, chin dimpling) are baked into three alternative
// skin normal maps (WM1..WM3) and three blood-flow colour maps (CM1..CM3), with sixteen region
// masks packed four to an RGBA texture. A renderer blends them in per frame from region weights
// that wrinkle_weights() computes from the ARKit expression weights, as MetaHuman's head material
// does with its animated maps (see the ADR for the references; no MetaHuman data or code is used).
//
// Where wrinkles form and which way they run is measured on this body, not painted: each driving
// expression's sparse offsets deform the rest skin, the principal compression of every skin
// triangle gives a per-vertex compression amount and a direction (as a sign-free tensor), and
// wrinkle lines are laid across the compression direction. The masks are those compression fields,
// smoothed and normalised per region, so they follow any identity, face shape or seed.
#include "gamut/anatomy/mimic.hpp"
#include "lashes_internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string_view>
#include <vector>

namespace gamut::anatomy::mimic {
namespace {

using math::Vec3;

enum class Pattern : std::uint8_t {
    Parallel, // grooves across the compression direction (forehead, frown, bunny, cheek lines)
    Radial,   // grooves radiating from an anchor (crow's feet from the lateral canthus, lip lines)
    Dimple,   // irregular pits (mentalis "peau d'orange")
};
enum class Anchor : std::uint8_t { Centroid, CanthusL, CanthusR, Mouth };

struct RegionSpec {
    WrinkleRegionInfo info;
    Pattern pattern;
    Anchor anchor;
    float spacing_mm; // groove spacing (Radial: at 12 mm from the anchor; Dimple: pit size)
    float width_mm;   // groove half-width
    float depth_mm;   // groove depth at full mask
};

// Region order is the mask packing order: region r is in mask texture r / 4, channel r % 4.
// clang-format off
constexpr std::array<RegionSpec, kWrinkleRegions> kRegions{{
    // WM1: the brows raised (horizontal forehead lines) and the closed lids.
    {{"brow_raise_inner", 0, 0, 0, {{{"browInnerUp", 1.0f}, {"browOuterUpLeft", 0.25f}, {"browOuterUpRight", 0.25f}}}}, Pattern::Parallel, Anchor::Centroid, 10.0f, 0.9f, 0.42f},
    {{"brow_raise_outer_L", 0, 0, 1, {{{"browOuterUpLeft", 1.0f}, {"browInnerUp", 0.3f}, {}}}}, Pattern::Parallel, Anchor::Centroid, 9.0f, 0.85f, 0.38f},
    {{"brow_raise_outer_R", 0, 0, 2, {{{"browOuterUpRight", 1.0f}, {"browInnerUp", 0.3f}, {}}}}, Pattern::Parallel, Anchor::Centroid, 9.0f, 0.85f, 0.38f},
    {{"lids_closed_L", 0, 0, 3, {{{"eyeBlinkLeft", 1.0f}, {"eyeSquintLeft", 0.4f}, {}}}}, Pattern::Parallel, Anchor::Centroid, 2.4f, 0.35f, 0.16f},
    {{"lids_closed_R", 0, 1, 0, {{{"eyeBlinkRight", 1.0f}, {"eyeSquintRight", 0.4f}, {}}}}, Pattern::Parallel, Anchor::Centroid, 2.4f, 0.35f, 0.16f},
    // WM2: compression of the frown, sneer, purse and chin.
    {{"brow_lower_L", 1, 1, 1, {{{"browDownLeft", 1.0f}, {"noseSneerLeft", 0.3f}, {}}}}, Pattern::Parallel, Anchor::Centroid, 5.0f, 0.95f, 0.62f},
    {{"brow_lower_R", 1, 1, 2, {{{"browDownRight", 1.0f}, {"noseSneerRight", 0.3f}, {}}}}, Pattern::Parallel, Anchor::Centroid, 5.0f, 0.95f, 0.62f},
    {{"nose_wrinkle_L", 1, 1, 3, {{{"noseSneerLeft", 1.0f}, {"mouthUpperUpLeft", 0.3f}, {}}}}, Pattern::Parallel, Anchor::Centroid, 3.0f, 0.55f, 0.28f},
    {{"nose_wrinkle_R", 1, 2, 0, {{{"noseSneerRight", 1.0f}, {"mouthUpperUpRight", 0.3f}, {}}}}, Pattern::Parallel, Anchor::Centroid, 3.0f, 0.55f, 0.28f},
    {{"lips_purse", 1, 2, 1, {{{"mouthPucker", 1.0f}, {"mouthFunnel", 0.7f}, {"mouthRollLower", 0.3f}}}}, Pattern::Radial, Anchor::Mouth, 2.6f, 0.4f, 0.22f},
    {{"chin", 1, 2, 2, {{{"mouthShrugLower", 1.0f}, {"mouthRollLower", 0.4f}, {"mouthPucker", 0.3f}}}}, Pattern::Dimple, Anchor::Centroid, 3.6f, 0.0f, 0.12f},
    // WM3: the smile and squint.
    {{"crows_feet_L", 2, 2, 3, {{{"eyeSquintLeft", 1.0f}, {"cheekSquintLeft", 0.7f}, {"mouthSmileLeft", 0.35f}}}}, Pattern::Radial, Anchor::CanthusL, 4.0f, 0.6f, 0.55f},
    {{"crows_feet_R", 2, 3, 0, {{{"eyeSquintRight", 1.0f}, {"cheekSquintRight", 0.7f}, {"mouthSmileRight", 0.35f}}}}, Pattern::Radial, Anchor::CanthusR, 4.0f, 0.6f, 0.55f},
    {{"smile_L", 2, 3, 1, {{{"mouthSmileLeft", 1.0f}, {"cheekSquintLeft", 0.3f}, {"mouthDimpleLeft", 0.4f}}}}, Pattern::Parallel, Anchor::Centroid, 6.0f, 0.9f, 0.16f},
    {{"smile_R", 2, 3, 2, {{{"mouthSmileRight", 1.0f}, {"cheekSquintRight", 0.3f}, {"mouthDimpleRight", 0.4f}}}}, Pattern::Parallel, Anchor::Centroid, 6.0f, 0.9f, 0.16f},
    {{"jaw_open", 2, 3, 3, {{{"jawOpen", 1.0f}, {"mouthStretchLeft", 0.3f}, {"mouthStretchRight", 0.3f}}}}, Pattern::Parallel, Anchor::Centroid, 6.0f, 1.0f, 0.30f},
}};
// clang-format on

float clamp01(float x) noexcept { return std::clamp(x, 0.0f, 1.0f); }
float smooth(float a, float b, float x) noexcept {
    const float t = clamp01((x - a) / (b - a));
    return t * t * (3 - 2 * t);
}
float srgb_to_linear(float c) noexcept { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
std::uint8_t to_srgb8(float c) noexcept {
    c = clamp01(c);
    const float s = c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1 / 2.4f) - 0.055f;
    return std::uint8_t(std::lround(s * 255.0f));
}
std::uint8_t to_unorm8(float c) noexcept { return std::uint8_t(std::lround(clamp01(c) * 255.0f)); }

std::uint32_t hash32(std::uint32_t x) noexcept {
    x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu, x ^= x >> 16;
    return x;
}
float hash01(std::uint32_t x) noexcept { return float(hash32(x) & 0xffffffu) / float(0xffffff); }
// Smooth value noise in [-1, 1], one unit per lattice cell.
float vnoise(Vec3 p, std::uint32_t seed) noexcept {
    const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
    const int X = int(fx), Y = int(fy), Z = int(fz);
    const float u = p.x - fx, v = p.y - fy, w = p.z - fz;
    const float su = u * u * (3 - 2 * u), sv = v * v * (3 - 2 * v), sw = w * w * (3 - 2 * w);
    const auto at = [&](int dx, int dy, int dz) {
        const std::uint32_t h = hash32(std::uint32_t(X + dx) * 73856093u ^ std::uint32_t(Y + dy) * 19349663u ^
                                       std::uint32_t(Z + dz) * 83492791u ^ seed);
        return float(h & 0xffffu) / 32767.5f - 1.0f;
    };
    const auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
    return lerp(lerp(lerp(at(0, 0, 0), at(1, 0, 0), su), lerp(at(0, 1, 0), at(1, 1, 0), su), sv),
                lerp(lerp(at(0, 0, 1), at(1, 0, 1), su), lerp(at(0, 1, 1), at(1, 1, 1), su), sv), sw);
}

// Symmetric 3x3 tensor (xx, yy, zz, xy, xz, yz) for sign-free direction fields.
using Sym = std::array<float, 6>;
void add_outer(Sym& s, Vec3 d, float w) noexcept {
    s[0] += w * d.x * d.x, s[1] += w * d.y * d.y, s[2] += w * d.z * d.z;
    s[3] += w * d.x * d.y, s[4] += w * d.x * d.z, s[5] += w * d.y * d.z;
}
Vec3 apply(const Sym& s, Vec3 v) noexcept {
    return {s[0] * v.x + s[3] * v.y + s[4] * v.z, s[3] * v.x + s[1] * v.y + s[5] * v.z, s[4] * v.x + s[5] * v.y + s[2] * v.z};
}
// Principal direction by power iteration from `seed` (which also fixes the sign).
Vec3 principal(const Sym& s, Vec3 seed) noexcept {
    Vec3 v = seed;
    for (int i = 0; i < 12; ++i) {
        const Vec3 n = apply(s, v);
        const float l = math::length(n);
        if (l < 1e-20f) return seed;
        v = n / l;
    }
    if (math::dot(v, seed) < 0) v = v * -1.0f;
    return v;
}

int joint_index(const Body& b, std::string_view name) {
    for (std::size_t j = 0; j < b.joints.size(); ++j)
        if (b.joints[j].name == name) return int(j);
    return -1;
}

const BodyPart* find_part(const Body& b, std::string_view name) {
    for (const BodyPart& p : b.parts)
        if (p.name == name) return &p;
    return nullptr;
}

float seg_dist(Vec3 p, Vec3 a, Vec3 c) noexcept {
    const Vec3 ab = c - a;
    const float t = std::clamp(math::dot(p - a, ab) / std::max(math::dot(ab, ab), 1e-14f), 0.0f, 1.0f);
    return math::length(p - (a + ab * t));
}

// Face landmarks in head millimetres: the eyes' midpoint, the mouth and the lateral canthi.
struct Landmarks {
    Vec3 eyes{}, mouth{};
    std::array<Vec3, 2> centre{}, lateral{}; // [0] = the character's left (+x)
    float mm{0.001f};
};

// Where each region's wrinkles may form (0..1), as soft anatomical zones about the landmarks:
// the measured compression of an expression spreads well past the skin that actually folds
// (raising the brows also squeezes the upper cheek), so it is gated to the region's territory.
float zone(std::size_t r, Vec3 p, const Landmarks& L) noexcept {
    const float mm = L.mm;
    const float x = (p.x - L.eyes.x) / mm, v = (p.y - L.eyes.y) / mm, vm = (p.y - L.mouth.y) / mm;
    const float em = (L.eyes.y - L.mouth.y) / mm; // eye line to mouth, ~65-75 mm
    const auto band = [](float t, float a, float b, float soft) { return smooth(a - soft, a + soft, t) * (1.0f - smooth(b - soft, b + soft, t)); };
    const auto eye_d = [&](std::size_t k) { return math::length(p - L.centre[k]) / mm; };
    const float away_eyes = smooth(12.0f, 17.0f, std::min(eye_d(0), eye_d(1)));
    switch (r) {
    case 0: return band(v, 13.0f, 90.0f, 4.0f) * (1.0f - smooth(36.0f, 50.0f, std::abs(x)));          // brow_raise_inner
    case 1: return band(v, 11.0f, 90.0f, 4.0f) * band(x, 8.0f, 70.0f, 6.0f);                          // brow_raise_outer_L
    case 2: return band(v, 11.0f, 90.0f, 4.0f) * band(-x, 8.0f, 70.0f, 6.0f);                         // brow_raise_outer_R
    case 3: return 1.0f - smooth(18.0f, 25.0f, eye_d(0));                                             // lids_closed_L
    case 4: return 1.0f - smooth(18.0f, 25.0f, eye_d(1));                                             // lids_closed_R
    case 5: return band(v, -3.0f, 24.0f, 4.0f) * band(x, -5.0f, 28.0f, 4.0f) * away_eyes;             // brow_lower_L
    case 6: return band(v, -3.0f, 24.0f, 4.0f) * band(-x, -5.0f, 28.0f, 4.0f) * away_eyes;            // brow_lower_R
    case 7: return band(v, -30.0f, 2.0f, 4.0f) * band(x, -2.0f, 19.0f, 3.0f) * away_eyes;             // nose_wrinkle_L
    case 8: return band(v, -30.0f, 2.0f, 4.0f) * band(-x, -2.0f, 19.0f, 3.0f) * away_eyes;            // nose_wrinkle_R
    case 9: return 1.0f - smooth(16.0f, 23.0f, math::length(p - L.mouth) / mm);                       // lips_purse
    case 10: return band(vm, -44.0f, -9.0f, 4.0f) * (1.0f - smooth(17.0f, 26.0f, std::abs(x)));       // chin
    case 11:
    case 12: { // crows_feet: beside and below the lateral canthus, never over the lids
        const std::size_t k = r == 11 ? 0 : 1;
        const float out = (r == 11 ? 1.0f : -1.0f) * (p.x - L.lateral[k].x) / mm;
        return (1.0f - smooth(26.0f, 36.0f, math::length(p - L.lateral[k]) / mm)) * smooth(-5.0f, 0.0f, out) *
               band((p.y - L.lateral[k].y) / mm, -22.0f, 16.0f, 4.0f);
    }
    case 13: return band(x, 13.0f, 50.0f, 5.0f) * band(v, -em - 14.0f, -14.0f, 5.0f) * away_eyes;    // smile_L
    case 14: return band(-x, 13.0f, 50.0f, 5.0f) * band(v, -em - 14.0f, -14.0f, 5.0f) * away_eyes;   // smile_R
    default: return 1.0f - smooth(-36.0f, -24.0f, vm);                                                // jaw_open
    }
}

// Per-region vertex fields measured from the expressions.
struct Fields {
    std::vector<std::array<float, kWrinkleRegions>> mask; // per skin vertex, 0..1
    std::vector<std::array<Sym, kWrinkleRegions>> dir;    // compression direction tensors
    std::array<Vec3, kWrinkleRegions> anchor{}, axis{}, ref{};
    float mm{0.001f};
};

bool measure(const Body& b, std::span<const Expression> shapes, Fields& F) {
    if (b.parts.empty()) return false;
    const BodyPart& skin = b.parts[0];
    const std::size_t nv = b.positions.size();
    // Skin vertices of the head: Head and Jaw carry most of their weight.
    const int head = joint_index(b, "Head"), jaw = joint_index(b, "Jaw");
    if (head < 0 || b.skin_joints.size() < nv || b.skin_weights.size() < nv) return false;
    std::vector<float> on_head(nv, 0.0f);
    std::vector<std::uint8_t> is_skin(nv, 0);
    for (std::uint32_t i = 0; i < skin.index_count; ++i) is_skin[b.indices[skin.first_index + i]] = 1;
    for (std::size_t v = 0; v < nv; ++v) {
        if (!is_skin[v]) continue;
        float w = 0;
        for (int k = 0; k < kSkinInfluences; ++k) {
            const int j = b.skin_joints[v][std::size_t(k)];
            if (j == head || j == jaw) w += b.skin_weights[v][std::size_t(k)];
        }
        on_head[v] = smooth(0.25f, 0.6f, w);
    }
    // Landmarks: eye centres (head millimetre from their spacing), lid rims and the lip line.
    const detail::LashRig rig = detail::mimic_lash_rig(b);
    if (rig.rim[0].size() < 8 || rig.rim[1].size() < 8) return false;
    F.mm = std::abs(rig.centre[0].x - rig.centre[1].x) / 63.0f;
    const float mm = F.mm;
    std::array<Vec3, 2> lateral{};
    for (std::size_t k = 0; k < 2; ++k) {
        const float side = rig.centre[k].x >= 0 ? 1.0f : -1.0f;
        float best = -1e9f;
        for (const std::uint32_t v : rig.rim[k])
            if (b.positions[v].x * side > best) best = b.positions[v].x * side, lateral[k] = b.positions[v];
    }
    std::vector<Vec3> lip;
    if (const BodyPart* bag = find_part(b, "mouth_bag"))
        for (std::uint32_t i = 0; i < bag->index_count; ++i) {
            const std::uint32_t v = b.indices[bag->first_index + i];
            if (is_skin[v]) lip.push_back(b.positions[v]);
        }
    if (lip.size() < 8) return false;
    Vec3 mouth{};
    for (const Vec3& p : lip) mouth = mouth + p;
    mouth = mouth / float(lip.size());
    Landmarks L;
    L.mm = mm;
    L.mouth = mouth;
    for (std::size_t k = 0; k < 2; ++k) {
        const std::size_t e = (rig.centre[0].x >= 0) == (k == 0) ? 0 : 1; // [0] = +x
        L.centre[k] = rig.centre[e];
        L.lateral[k] = lateral[e];
    }
    L.eyes = (L.centre[0] + L.centre[1]) * 0.5f;
    // Keep wrinkles off the lid margins and the lip line (their folds belong to the geometry).
    std::vector<float> keep(nv, 0.0f);
    for (std::size_t v = 0; v < nv; ++v) {
        if (on_head[v] <= 0) continue;
        const Vec3 p = b.positions[v];
        float d = 1e9f;
        for (std::size_t k = 0; k < 2; ++k) {
            if (math::length(p - rig.centre[k]) > 40 * mm) continue;
            const auto& rim = rig.rim[k];
            for (std::size_t i = 0; i < rim.size(); ++i)
                d = std::min(d, seg_dist(p, b.positions[rim[i]], b.positions[rim[(i + 1) % rim.size()]]));
        }
        float dl = 1e9f;
        if (math::length(p - mouth) < 60 * mm)
            for (const Vec3& q : lip) dl = std::min(dl, math::length(p - q));
        keep[v] = on_head[v] * smooth(1.5f * mm, 4.0f * mm, d) * smooth(2.0f * mm, 5.0f * mm, dl);
    }
    // Compression of every driving expression, per vertex (area-weighted from its triangles).
    const auto names = expression_names();
    std::vector<std::vector<float>> comp(names.size());
    std::vector<std::vector<Sym>> cdir(names.size());
    std::vector<std::uint8_t> needed(names.size(), 0);
    for (const RegionSpec& r : kRegions)
        for (const WrinkleDriver& d : r.info.drivers)
            for (std::size_t c = 0; c < names.size(); ++c)
                if (!d.expression.empty() && names[c] == d.expression) needed[c] = 1;
    std::vector<Vec3> P;
    std::vector<float> area(nv, 0.0f);
    for (std::size_t c = 0; c < names.size(); ++c) {
        if (!needed[c]) continue;
        const Expression* e = nullptr;
        for (const Expression& x : shapes)
            if (x.name == names[c]) e = &x;
        if (!e || e->indices.empty()) continue;
        P = b.positions;
        for (std::size_t i = 0; i < e->indices.size() && i < e->position_deltas.size(); ++i)
            if (e->indices[i] < nv) P[e->indices[i]] = P[e->indices[i]] + e->position_deltas[i];
        comp[c].assign(nv, 0.0f);
        cdir[c].assign(nv, Sym{});
        std::fill(area.begin(), area.end(), 0.0f);
        for (std::uint32_t t = 0; t + 2 < skin.index_count; t += 3) {
            const std::uint32_t i0 = b.indices[skin.first_index + t], i1 = b.indices[skin.first_index + t + 1],
                                i2 = b.indices[skin.first_index + t + 2];
            if (keep[i0] <= 0 && keep[i1] <= 0 && keep[i2] <= 0) continue;
            const Vec3 a = b.positions[i1] - b.positions[i0], bb = b.positions[i2] - b.positions[i0];
            const Vec3 A = P[i1] - P[i0], B = P[i2] - P[i0];
            const Vec3 rn = math::cross(a, bb), dn = math::cross(A, B);
            const float ra = math::length(rn);
            if (ra < 1e-12f || math::length(dn) < 1e-12f || math::length(a) < 1e-9f) continue;
            // 2D frames in the rest and deformed triangle planes; F = D R^-1.
            const Vec3 ex = math::normalize(a), ey = math::normalize(math::cross(rn, a));
            const float r00 = math::dot(a, ex), r01 = math::dot(bb, ex), r11 = math::dot(bb, ey);
            const Vec3 fx = math::normalize(A), fy = math::normalize(math::cross(dn, A));
            const float d00 = math::dot(A, fx), d01 = math::dot(B, fx), d11 = math::dot(B, fy);
            if (std::abs(r00) < 1e-12f || std::abs(r11) < 1e-12f) continue;
            const float i00 = 1 / r00, i01 = -r01 / (r00 * r11), i11 = 1 / r11;
            const float f00 = d00 * i00, f01 = d00 * i01 + d01 * i11, f11 = d11 * i11;
            // C = F^T F (f10 = 0): its smaller eigenvalue is the squared principal compression.
            const float c00 = f00 * f00, c01 = f00 * f01, c11 = f01 * f01 + f11 * f11;
            const float tr = c00 + c11, det = c00 * c11 - c01 * c01;
            const float disc = std::sqrt(std::max(0.0f, 0.25f * tr * tr - det));
            const float lmin = std::sqrt(std::max(0.0f, 0.5f * tr - disc));
            const float compression = std::clamp(1.0f - lmin, 0.0f, 0.6f);
            if (compression < 0.01f) continue;
            // Eigenvector of the smaller eigenvalue, in the rest triangle's plane.
            const float lam = 0.5f * tr - disc;
            float ux = c01, uy = lam - c00;
            if (std::abs(ux) + std::abs(uy) < 1e-9f) ux = c11 - lam, uy = c01;
            if (std::abs(ux) + std::abs(uy) < 1e-9f) ux = 1, uy = 0;
            const Vec3 d = math::normalize(ex * ux + ey * uy);
            const float w = 0.5f * ra;
            for (const std::uint32_t v : {i0, i1, i2}) {
                comp[c][v] += w * compression;
                add_outer(cdir[c][v], d, w * compression);
                area[v] += w;
            }
        }
        for (std::size_t v = 0; v < nv; ++v)
            if (area[v] > 0) comp[c][v] /= area[v];
    }
    // Vertex adjacency over the skin for smoothing.
    std::vector<std::vector<std::uint32_t>> adj(nv);
    for (std::uint32_t t = 0; t + 2 < skin.index_count; t += 3)
        for (int e = 0; e < 3; ++e) {
            const std::uint32_t a = b.indices[skin.first_index + t + std::uint32_t(e)];
            const std::uint32_t c = b.indices[skin.first_index + t + std::uint32_t((e + 1) % 3)];
            if (keep[a] <= 0 && keep[c] <= 0) continue;
            adj[a].push_back(c), adj[c].push_back(a);
        }
    F.mask.assign(nv, {});
    F.dir.assign(nv, {});
    std::vector<float> m(nv), tmp(nv), zw(nv);
    for (std::size_t r = 0; r < kRegions.size(); ++r) {
        const RegionSpec& R = kRegions[r];
        std::fill(m.begin(), m.end(), 0.0f);
        for (std::size_t v = 0; v < nv; ++v) zw[v] = keep[v] > 0 ? zone(r, b.positions[v], L) : 0.0f;
        for (const WrinkleDriver& d : R.info.drivers) {
            if (d.expression.empty()) continue;
            for (std::size_t c = 0; c < names.size(); ++c) {
                if (names[c] != d.expression || comp[c].empty()) continue;
                for (std::size_t v = 0; v < nv; ++v) {
                    if (keep[v] <= 0) continue;
                    m[v] = std::max(m[v], d.weight * comp[c][v] * keep[v] * zw[v]);
                    const Sym& s = cdir[c][v];
                    for (std::size_t q = 0; q < 6; ++q) F.dir[v][r][q] += d.weight * s[q];
                }
            }
        }
        // Three smoothing passes (the compression is per triangle and noisy at 1-2 mm edges). The
        // squint's compression peaks at the lid corner; crow's feet fan out well past it, so
        // those regions spread further (still inside their zone).
        const bool fan = R.anchor == Anchor::CanthusL || R.anchor == Anchor::CanthusR;
        for (int pass = 0; pass < (fan ? 22 : 3); ++pass) {
            for (std::size_t v = 0; v < nv; ++v) {
                if (adj[v].empty()) {
                    tmp[v] = m[v];
                    continue;
                }
                float s = 0;
                for (const std::uint32_t u : adj[v]) s += m[u];
                tmp[v] = 0.5f * m[v] + 0.5f * s / float(adj[v].size());
            }
            m.swap(tmp);
            if (fan)
                for (std::size_t v = 0; v < nv; ++v) m[v] = std::max(m[v] * zw[v], 0.0f);
        }
        for (std::size_t v = 0; v < nv; ++v) m[v] *= zw[v];
        // Normalise by a high percentile so every region reaches full strength at its core.
        std::vector<float> vals;
        for (std::size_t v = 0; v < nv; ++v)
            if (m[v] > 0.01f) vals.push_back(m[v]);
        if (vals.size() < 16) continue;
        const std::size_t k = std::min(vals.size() - 1, vals.size() * 97 / 100);
        std::nth_element(vals.begin(), vals.begin() + std::ptrdiff_t(k), vals.end());
        const float top = std::max(vals[k], 0.02f);
        Vec3 centroid{}, axis{};
        Sym total{};
        float wsum = 0;
        for (std::size_t v = 0; v < nv; ++v) {
            const float x = fan ? smooth(0.04f * top, 0.45f * top, m[v]) : smooth(0.12f * top, 0.7f * top, m[v]);
            F.mask[v][r] = x;
            if (x <= 0) continue;
            centroid = centroid + b.positions[v] * x;
            axis = axis + b.normals[v] * x;
            for (std::size_t q = 0; q < 6; ++q) total[q] += F.dir[v][r][q];
            wsum += x;
        }
        if (wsum <= 0) continue;
        F.anchor[r] = centroid / wsum;
        F.axis[r] = math::length(axis) > 1e-9f ? math::normalize(axis) : Vec3{0, 0, 1};
        F.ref[r] = principal(total, Vec3{0.3f, 0.9f, 0.1f});
        if (R.anchor == Anchor::CanthusL || R.anchor == Anchor::CanthusR) {
            const std::size_t e = (R.anchor == Anchor::CanthusL) == (rig.centre[0].x >= 0) ? 0 : 1;
            F.anchor[r] = lateral[e];
            // The reference points away from the eye, so the angle's seam lies inside the eye.
            F.ref[r] = math::normalize(lateral[e] - rig.centre[e]);
        } else if (R.anchor == Anchor::Mouth) {
            F.anchor[r] = mouth;
            F.ref[r] = Vec3{1, 0, 0};
        }
    }
    return true;
}

// Groove height (mm, <= 0 in a groove) of region r at a rest point p with normal n.
float region_height(const RegionSpec& R, const Fields& F, std::size_t r, const Sym& dir, Vec3 p, Vec3 n,
                    std::uint32_t seed) {
    const float mm = F.mm;
    const Vec3 q = (p - F.anchor[r]) / mm; // head millimetres
    const std::uint32_t rs = seed * 0x9E3779B1u + std::uint32_t(r) * 7919u;
    if (R.pattern == Pattern::Dimple) {
        const Vec3 c = q / R.spacing_mm;
        const float pits = 0.6f * vnoise(c, rs) + 0.4f * vnoise(c * 2.1f, rs + 1);
        return R.depth_mm * std::min(0.0f, pits - 0.1f) * 1.6f;
    }
    float phase = 0, groove_mm = 0;
    if (R.pattern == Pattern::Parallel) {
        Vec3 d = principal(dir, F.ref[r]);
        d = d - n * math::dot(n, d);
        if (math::length(d) < 1e-6f) return 0;
        // Half towards the region's mean direction keeps the lines from curling where the
        // local direction turns.
        d = math::normalize(math::normalize(d) + F.ref[r]);
        const float warp = 0.22f * vnoise(q / 22.0f, rs + 2) + 0.04f * vnoise(q / 7.0f, rs + 3);
        phase = math::dot(q, d) / R.spacing_mm + warp;
        groove_mm = R.spacing_mm;
    } else { // Radial about the anchor in the plane of the region's mean normal.
        const Vec3 ax = F.axis[r];
        Vec3 e1 = F.ref[r] - ax * math::dot(ax, F.ref[r]);
        if (math::length(e1) < 1e-6f) return 0;
        e1 = math::normalize(e1);
        const Vec3 e2 = math::cross(ax, e1);
        const float x = math::dot(q, e1), y = math::dot(q, e2);
        const float rad = std::sqrt(x * x + y * y);
        if (rad < 1.0f) return 0;
        // Integer line count so the pattern is continuous across the angle's seam.
        const float count = std::round(2.0f * std::numbers::pi_v<float> * 12.0f / R.spacing_mm);
        const float theta = std::atan2(y, x);
        const float warp = 0.25f * vnoise(q / 10.0f, rs + 2);
        phase = theta * count / (2.0f * std::numbers::pi_v<float>) + warp;
        groove_mm = 2.0f * std::numbers::pi_v<float> * rad / count;
    }
    const float line = std::round(phase);
    const float s = (phase - line) * groove_mm; // mm from the groove's centre line
    const float g = std::exp(-(s * s) / (R.width_mm * R.width_mm));
    // Each line has its own depth, and lines break into segments along their length.
    const float id_depth = 0.55f + 0.45f * hash01(std::uint32_t(int(line) + 4096) * 2654435761u ^ rs);
    const float along = vnoise(q / 7.0f + Vec3{line * 3.1f, 0, 0}, rs + 5);
    const float seg = smooth(-0.55f, 0.15f, along);
    return -R.depth_mm * g * id_depth * seg;
}

} // namespace

std::span<const WrinkleRegionInfo> wrinkle_regions() noexcept {
    static const std::array<WrinkleRegionInfo, kWrinkleRegions> infos = [] {
        std::array<WrinkleRegionInfo, kWrinkleRegions> a{};
        for (std::size_t i = 0; i < kRegions.size(); ++i) a[i] = kRegions[i].info;
        return a;
    }();
    return infos;
}

std::array<float, kWrinkleRegions> wrinkle_weights(std::span<const float> expression_weights) noexcept {
    std::array<float, kWrinkleRegions> out{};
    const auto names = expression_names();
    for (std::size_t r = 0; r < kRegions.size(); ++r) {
        float w = 0;
        for (const WrinkleDriver& d : kRegions[r].info.drivers) {
            if (d.expression.empty()) continue;
            for (std::size_t c = 0; c < names.size() && c < expression_weights.size(); ++c)
                if (names[c] == d.expression) w += d.weight * std::max(0.0f, expression_weights[c]);
        }
        out[r] = clamp01(w);
    }
    return out;
}

bool bake_wrinkles(Body& body, const WrinkleOptions& options) {
    if (body.model != Model::Mimic) return false;
    const std::vector<Expression> shapes = expressions(body);
    return bake_wrinkles(body, shapes, options);
}

bool bake_wrinkles(Body& body, std::span<const Expression> shapes, const WrinkleOptions& options) {
    if (body.model != Model::Mimic || body.parts.empty() || body.uvs.size() != body.positions.size() ||
        body.normals.size() != body.positions.size())
        return false;
    BodyPart& skin = body.parts[0];
    const auto valid = [&](int t) { return t >= 0 && std::size_t(t) < body.textures.size(); };
    if (!valid(skin.normal_texture) || !valid(skin.base_color_texture)) return false;
    const Texture& base_n = body.textures[std::size_t(skin.normal_texture)];
    const Texture& base_c = body.textures[std::size_t(skin.base_color_texture)];
    if (base_n.width != base_n.height || base_c.width != base_n.width || base_c.height != base_n.height) return false;
    Fields F;
    if (!measure(body, shapes, F)) return false;
    const std::uint32_t S = base_n.width;
    const std::size_t texels = std::size_t(S) * S;
    // Height per wrinkle map (mm), texel footprint (mm) and mask coverage.
    std::array<std::vector<float>, 3> H;
    for (auto& h : H) h.assign(texels, 0.0f);
    std::vector<float> foot(texels, 0.0f);
    std::vector<std::array<float, kWrinkleRegions>> mask(texels);
    std::vector<std::uint8_t> filled(texels, 0);
    const float depth = std::clamp(options.depth, 0.0f, 3.0f);
    const float fS = float(S);
    for (std::uint32_t t = 0; t + 2 < skin.index_count; t += 3) {
        const std::uint32_t id[3] = {body.indices[skin.first_index + t], body.indices[skin.first_index + t + 1],
                                     body.indices[skin.first_index + t + 2]};
        float mx = 0;
        for (const std::uint32_t v : id)
            for (const float x : F.mask[v]) mx = std::max(mx, x);
        if (mx <= 0) continue;
        const Vec3 P[3] = {body.positions[id[0]], body.positions[id[1]], body.positions[id[2]]};
        const float ax = body.uvs[id[0]][0] * fS, ay = body.uvs[id[0]][1] * fS, bx = body.uvs[id[1]][0] * fS,
                    by = body.uvs[id[1]][1] * fS, cx = body.uvs[id[2]][0] * fS, cy = body.uvs[id[2]][1] * fS;
        const float area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay);
        if (std::abs(area) < 1e-9f) continue;
        const float fp = std::sqrt(math::length(math::cross(P[1] - P[0], P[2] - P[0])) / std::abs(area)) / F.mm;
        const int x0 = std::max(0, int(std::floor(std::min({ax, bx, cx})))), x1 = std::min(int(S) - 1, int(std::ceil(std::max({ax, bx, cx}))));
        const int y0 = std::max(0, int(std::floor(std::min({ay, by, cy})))), y1 = std::min(int(S) - 1, int(std::ceil(std::max({ay, by, cy}))));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const float px = float(x) + 0.5f, py = float(y) + 0.5f;
                const float w0 = ((bx - px) * (cy - py) - (cx - px) * (by - py)) / area;
                const float w1 = ((cx - px) * (ay - py) - (ax - px) * (cy - py)) / area;
                const float w2 = 1 - w0 - w1;
                if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) continue;
                const std::size_t i = std::size_t(y) * S + std::size_t(x);
                const Vec3 p = P[0] * w0 + P[1] * w1 + P[2] * w2;
                const Vec3 n = math::normalize(body.normals[id[0]] * w0 + body.normals[id[1]] * w1 + body.normals[id[2]] * w2);
                filled[i] = 1;
                foot[i] = fp;
                for (std::size_t r = 0; r < kRegions.size(); ++r) {
                    const float m = F.mask[id[0]][r] * w0 + F.mask[id[1]][r] * w1 + F.mask[id[2]][r] * w2;
                    mask[i][r] = m;
                    if (m <= 0.001f) continue;
                    Sym dir{};
                    for (std::size_t q = 0; q < 6; ++q)
                        dir[q] = F.dir[id[0]][r][q] * w0 + F.dir[id[1]][r][q] * w1 + F.dir[id[2]][r][q] * w2;
                    const float h = region_height(kRegions[r], F, r, dir, p, n, std::uint32_t(options.seed));
                    // Grooves taper in from the mask's edge (sqrt: the blend weight tapers them again).
                    H[std::size_t(kRegions[r].info.map)][i] += depth * std::sqrt(m) * h;
                }
            }
    }
    // Wrinkle normal maps: the base map with the grooves' slopes added (UDN blend), in the same
    // tangent frame (T along +u, B along -v). Colour maps: grooves darker, compressed skin flushed.
    std::array<std::vector<std::uint8_t>, 3> WN, WC;
    for (std::size_t k = 0; k < 3; ++k) {
        WN[k] = base_n.rgba;
        WC[k] = base_c.rgba;
        const std::vector<float>& h = H[k];
        for (std::uint32_t y = 0; y < S; ++y)
            for (std::uint32_t x = 0; x < S; ++x) {
                const std::size_t i = std::size_t(y) * S + x;
                if (!filled[i]) continue;
                const auto at = [&](int dx, int dy) {
                    const int xx = std::clamp(int(x) + dx, 0, int(S) - 1), yy = std::clamp(int(y) + dy, 0, int(S) - 1);
                    const std::size_t j = std::size_t(yy) * S + std::size_t(xx);
                    return filled[j] ? h[j] : h[i];
                };
                const float fp = std::max(foot[i], 1e-3f);
                const float sT = (at(1, 0) - at(-1, 0)) / (2 * fp), sB = (at(0, -1) - at(0, 1)) / (2 * fp);
                float compressed = 0;
                for (std::size_t r = 0; r < kRegions.size(); ++r)
                    if (std::size_t(kRegions[r].info.map) == k) compressed = std::max(compressed, mask[i][r]);
                if (sT == 0 && sB == 0 && compressed <= 0) continue;
                const float bnx = float(base_n.rgba[i * 4]) / 127.5f - 1, bny = float(base_n.rgba[i * 4 + 1]) / 127.5f - 1,
                            bnz = float(base_n.rgba[i * 4 + 2]) / 127.5f - 1;
                const Vec3 nn = math::normalize(Vec3{bnx - sT, bny - sB, std::max(bnz, 0.05f)});
                WN[k][i * 4 + 0] = to_unorm8(0.5f + 0.5f * nn.x);
                WN[k][i * 4 + 1] = to_unorm8(0.5f + 0.5f * nn.y);
                WN[k][i * 4 + 2] = to_unorm8(0.5f + 0.5f * nn.z);
                const float groove = clamp01(-h[i] / 0.35f);
                const float dark = 1.0f - 0.22f * groove;
                const float flush = 0.35f * compressed * depth;
                const std::array<float, 3> tint{1.0f + 0.04f * flush, 1.0f - 0.16f * flush, 1.0f - 0.18f * flush};
                for (std::size_t c = 0; c < 3; ++c)
                    WC[k][i * 4 + c] = to_srgb8(srgb_to_linear(float(base_c.rgba[i * 4 + c]) / 255.0f) * dark * tint[c]);
            }
    }
    // Masks, packed four regions to an RGBA texture, grown a few texels past the island edges.
    std::array<std::vector<std::uint8_t>, kWrinkleMaskTextures> M;
    for (auto& mt : M) mt.assign(texels * 4, 0);
    for (std::size_t i = 0; i < texels; ++i) {
        if (!filled[i]) continue;
        for (std::size_t r = 0; r < kRegions.size(); ++r)
            M[std::size_t(kRegions[r].info.mask_texture)][i * 4 + std::size_t(kRegions[r].info.mask_channel)] = to_unorm8(mask[i][r]);
    }
    for (int pass = 0; pass < 4; ++pass) {
        std::vector<std::uint8_t> next = filled;
        for (std::uint32_t y = 0; y < S; ++y)
            for (std::uint32_t x = 0; x < S; ++x) {
                const std::size_t i = std::size_t(y) * S + x;
                if (filled[i]) continue;
                for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                    const int xx = int(x) + dx, yy = int(y) + dy;
                    if (xx < 0 || yy < 0 || xx >= int(S) || yy >= int(S)) continue;
                    const std::size_t j = std::size_t(yy) * S + std::size_t(xx);
                    if (!filled[j]) continue;
                    for (auto& mt : M)
                        for (std::size_t c = 0; c < 4; ++c) mt[i * 4 + c] = mt[j * 4 + c];
                    next[i] = 1;
                    break;
                }
            }
        filled.swap(next);
    }
    // Replace any earlier wrinkle textures in place, or append.
    const auto put = [&](int& slot, std::string name, std::vector<std::uint8_t> rgba) {
        if (valid(slot) && body.textures[std::size_t(slot)].name == name) {
            body.textures[std::size_t(slot)] = {std::move(name), S, S, std::move(rgba)};
            return;
        }
        body.textures.push_back({std::move(name), S, S, std::move(rgba)});
        slot = int(body.textures.size() - 1);
    };
    WrinkleTextures& W = body.wrinkles;
    for (std::size_t k = 0; k < 3; ++k) {
        put(W.normal[k], "SkinNormalWM" + std::to_string(k + 1), std::move(WN[k]));
        put(W.color[k], "SkinColorCM" + std::to_string(k + 1), std::move(WC[k]));
    }
    for (std::size_t k = 0; k < kWrinkleMaskTextures; ++k) put(W.mask[k], "WrinkleMask" + std::to_string(k), std::move(M[k]));
    return true;
}

bool compose_wrinkles(const Body& body, std::span<const float> region_weights, Texture& normal_out, Texture* color_out) {
    if (body.parts.empty()) return false;
    const BodyPart& skin = body.parts[0];
    const WrinkleTextures& W = body.wrinkles;
    const auto valid = [&](int t) { return t >= 0 && std::size_t(t) < body.textures.size(); };
    if (!valid(skin.normal_texture) || !valid(skin.base_color_texture)) return false;
    for (std::size_t k = 0; k < 3; ++k)
        if (!valid(W.normal[k]) || !valid(W.color[k])) return false;
    for (const int m : W.mask)
        if (!valid(m)) return false;
    const Texture& bn = body.textures[std::size_t(skin.normal_texture)];
    const Texture& bc = body.textures[std::size_t(skin.base_color_texture)];
    const std::size_t texels = std::size_t(bn.width) * bn.height;
    const auto same = [&](int t) {
        const Texture& x = body.textures[std::size_t(t)];
        return x.width == bn.width && x.height == bn.height && x.rgba.size() == texels * 4;
    };
    for (std::size_t k = 0; k < 3; ++k)
        if (!same(W.normal[k]) || !same(W.color[k])) return false;
    for (const int m : W.mask)
        if (!same(m)) return false;
    if (bc.rgba.size() != texels * 4) return false;
    std::array<float, kWrinkleRegions> w{};
    for (std::size_t r = 0; r < kWrinkleRegions && r < region_weights.size(); ++r) w[r] = clamp01(region_weights[r]);
    normal_out = {bn.name, bn.width, bn.height, bn.rgba};
    if (color_out) *color_out = {bc.name, bc.width, bc.height, bc.rgba};
    for (std::size_t i = 0; i < texels; ++i) {
        std::array<float, 3> f{};
        for (std::size_t r = 0; r < kWrinkleRegions; ++r) {
            if (w[r] <= 0) continue;
            const WrinkleRegionInfo& R = kRegions[r].info;
            const float m = float(body.textures[std::size_t(W.mask[std::size_t(R.mask_texture)])].rgba[i * 4 + std::size_t(R.mask_channel)]) / 255.0f;
            f[std::size_t(R.map)] += w[r] * m;
        }
        if (f[0] <= 0 && f[1] <= 0 && f[2] <= 0) continue;
        // Sequential lerps, WM1 then WM2 then WM3 (each blend weight clamped to 1); normals are
        // renormalised after the blend, colours blended in linear light.
        float n[3], c[3];
        for (std::size_t q = 0; q < 3; ++q) {
            n[q] = float(bn.rgba[i * 4 + q]) / 127.5f - 1;
            c[q] = srgb_to_linear(float(bc.rgba[i * 4 + q]) / 255.0f);
        }
        for (std::size_t k = 0; k < 3; ++k) {
            const float a = clamp01(f[k]);
            if (a <= 0) continue;
            const Texture& tn = body.textures[std::size_t(W.normal[k])];
            const Texture& tc = body.textures[std::size_t(W.color[k])];
            for (std::size_t q = 0; q < 3; ++q) {
                n[q] += a * ((float(tn.rgba[i * 4 + q]) / 127.5f - 1) - n[q]);
                c[q] += a * (srgb_to_linear(float(tc.rgba[i * 4 + q]) / 255.0f) - c[q]);
            }
        }
        const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        for (std::size_t q = 0; q < 3; ++q) {
            normal_out.rgba[i * 4 + q] = to_unorm8(0.5f + 0.5f * (l > 1e-6f ? n[q] / l : (q == 2 ? 1.0f : 0.0f)));
            if (color_out) color_out->rgba[i * 4 + q] = to_srgb8(c[q]);
        }
    }
    return true;
}

} // namespace gamut::anatomy::mimic
