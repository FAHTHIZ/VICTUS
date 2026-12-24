// SPDX-License-Identifier: Apache-2.0
// Procedural trees (ADR-0243).
#include "gamut/procgen/tree.hpp"

#include "gamut/core/hash.hpp"
#include "gamut/core/log.hpp"
#include "gamut/core/profiler.hpp"
#include "gamut/scene/reflect.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <numbers>
#include <utility>
#include <vector>

namespace gamut::procgen {

using math::Vec3;
using scene::Entity;

namespace {

constexpr float kPi = std::numbers::pi_v<float>;

std::uint32_t hash32(std::uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}
// Uniform in [0, 1) for stream `i` of `seed`.
float rnd(std::uint32_t seed, std::uint32_t i) { return static_cast<float>(hash32(seed * 0x9E3779B1u + hash32(i + 0x632BE5ABu)) >> 8) / 16777216.0f; }

// sRGB colour scaled by `f` (and a warm/cool shift `w`), packed RGBA8 for ProceduralMesh::colors.
std::uint32_t pack(math::Color c, float f, float w = 0.0f) {
    const float k[3] = {c.r * f * (1.0f + 0.06f * w), c.g * f, c.b * f * (1.0f - 0.06f * w)};
    std::uint32_t out = 0xffu << 24;
    for (int i = 0; i < 3; ++i)
        out |= static_cast<std::uint32_t>(std::clamp(k[i] * 255.0f + 0.5f, 0.0f, 255.0f)) << (i * 8);
    return out;
}

// Unit icosphere subdivided `levels` times (level 2: 162 vertices, 320 triangles).
struct Icosphere {
    std::vector<Vec3> verts;
    std::vector<std::uint32_t> tris;
};
const Icosphere& icosphere() {
    static const Icosphere sphere = [] {
        Icosphere s;
        const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
        for (const Vec3 v : {Vec3{-1, t, 0}, Vec3{1, t, 0}, Vec3{-1, -t, 0}, Vec3{1, -t, 0}, Vec3{0, -1, t}, Vec3{0, 1, t},
                             Vec3{0, -1, -t}, Vec3{0, 1, -t}, Vec3{t, 0, -1}, Vec3{t, 0, 1}, Vec3{-t, 0, -1}, Vec3{-t, 0, 1}})
            s.verts.push_back(math::normalize(v));
        s.tris = {0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6, 7, 1, 8,
                  3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1};
        for (int level = 0; level < 2; ++level) {
            std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> mid;
            const auto midpoint = [&](std::uint32_t a, std::uint32_t b) {
                const auto key = std::minmax(a, b);
                if (auto it = mid.find(key); it != mid.end()) return it->second;
                const auto id = static_cast<std::uint32_t>(s.verts.size());
                s.verts.push_back(math::normalize((s.verts[a] + s.verts[b]) * 0.5f));
                mid.emplace(key, id);
                return id;
            };
            std::vector<std::uint32_t> next;
            next.reserve(s.tris.size() * 4);
            for (std::size_t i = 0; i < s.tris.size(); i += 3) {
                const std::uint32_t a = s.tris[i], b = s.tris[i + 1], c = s.tris[i + 2];
                const std::uint32_t ab = midpoint(a, b), bc = midpoint(b, c), ca = midpoint(c, a);
                next.insert(next.end(), {a, ab, ca, b, bc, ab, c, ca, bc, ab, bc, ca});
            }
            s.tris = std::move(next);
        }
        return s;
    }();
    return sphere;
}

// Smooth value noise on a lattice, for lumpy leaf masses that stay seamless across vertices.
float lattice(std::uint32_t seed, int x, int y, int z) {
    return rnd(seed, static_cast<std::uint32_t>(x) * 73856093u ^ static_cast<std::uint32_t>(y) * 19349663u ^ static_cast<std::uint32_t>(z) * 83492791u);
}
float noise3(std::uint32_t seed, Vec3 p) {
    const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
    const int x = static_cast<int>(fx), y = static_cast<int>(fy), z = static_cast<int>(fz);
    const auto s = [](float t) { return t * t * (3.0f - 2.0f * t); };
    const float u = s(p.x - fx), v = s(p.y - fy), w = s(p.z - fz);
    const auto l = [&](float a, float b, float t) { return a + (b - a) * t; };
    return l(l(l(lattice(seed, x, y, z), lattice(seed, x + 1, y, z), u), l(lattice(seed, x, y + 1, z), lattice(seed, x + 1, y + 1, z), u), v),
             l(l(lattice(seed, x, y, z + 1), lattice(seed, x + 1, y, z + 1), u), l(lattice(seed, x, y + 1, z + 1), lattice(seed, x + 1, y + 1, z + 1), u), v), w);
}

struct Mesh {
    scene::ProceduralMesh& m;
    std::uint32_t vertex(Vec3 p, Vec3 n, std::uint32_t color) {
        m.positions.push_back(p);
        m.normals.push_back(n);
        m.colors.push_back(color);
        return static_cast<std::uint32_t>(m.positions.size() - 1);
    }
    void tri(std::uint32_t a, std::uint32_t b, std::uint32_t c) { m.indices.insert(m.indices.end(), {a, b, c}); }

    // Tapered tube along a polyline: `rings` centres and radii, `sides` around, smooth normals,
    // colour from `col(t)` along its length. Open at both ends (the base sits in the ground,
    // the tip inside the crown).
    void tube(const std::vector<Vec3>& centres, const std::vector<float>& radii, int sides, math::Color bark, float base_shade) {
        const auto first = static_cast<std::uint32_t>(m.positions.size());
        const std::size_t n = centres.size();
        for (std::size_t j = 0; j < n; ++j) {
            const Vec3 axis = math::normalize(centres[std::min(j + 1, n - 1)] - centres[j > 0 ? j - 1 : 0]);
            const Vec3 ref = std::abs(axis.y) < 0.9f ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
            const Vec3 u = math::normalize(math::cross(ref, axis)), v = math::cross(axis, u);
            const float t = static_cast<float>(j) / static_cast<float>(n - 1);
            const std::uint32_t color = pack(bark, base_shade + (1.0f - base_shade) * std::min(1.0f, t * 2.0f));
            for (int i = 0; i < sides; ++i) {
                const float a = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(sides);
                const Vec3 d = u * std::cos(a) + v * std::sin(a);
                vertex(centres[j] + d * radii[j], d, color);
            }
        }
        for (std::size_t j = 0; j + 1 < n; ++j)
            for (int i = 0; i < sides; ++i) {
                const auto at = [&](std::size_t r, int k) { return first + static_cast<std::uint32_t>(r * static_cast<std::size_t>(sides) + static_cast<std::size_t>(k % sides)); };
                tri(at(j, i), at(j + 1, i + 1), at(j + 1, i));
                tri(at(j, i), at(j, i + 1), at(j + 1, i + 1));
            }
    }
};

// One leaf mass of a broadleaf crown: a noise-displaced icosphere. Normals lean towards the
// direction from the crown centre, so the whole crown shades as one soft volume rather than as
// separate balls; the underside and the inner faces are darker (cheap ambient occlusion).
void leaf_mass(Mesh& out, Vec3 c, float r, Vec3 crown_centre, float crown_r, float crown_lo, float crown_hi, math::Color leaf,
               float hue, std::uint32_t seed) {
    const Icosphere& s = icosphere();
    const auto first = static_cast<std::uint32_t>(out.m.positions.size());
    for (const Vec3 d : s.verts) {
        const float lump = 0.82f + 0.3f * noise3(seed, d * 2.2f + Vec3{c.x, c.y, c.z}) + 0.1f * noise3(seed + 7u, d * 6.0f);
        const Vec3 p = c + d * (r * lump);
        const Vec3 radial = math::normalize(p - crown_centre + Vec3{0, 0.25f * crown_r, 0});
        const Vec3 n = math::normalize(radial * 0.65f + d * 0.35f);
        const float up = std::clamp((p.y - crown_lo) / std::max(crown_hi - crown_lo, 0.01f), 0.0f, 1.0f);
        const float outer = std::clamp(math::length(p - crown_centre) / std::max(crown_r, 0.01f), 0.0f, 1.0f);
        const float shade = (0.42f + 0.5f * up) * (0.7f + 0.3f * outer) * (0.9f + 0.2f * std::max(0.0f, d.y));
        out.vertex(p, n, pack(leaf, shade * (0.92f + 0.16f * hue), hue * 2.0f - 1.0f));
    }
    for (std::size_t i = 0; i < s.tris.size(); i += 3) out.tri(first + s.tris[i], first + s.tris[i + 1], first + s.tris[i + 2]);
}

void broadleaf(const TreeSettings& st, TreeMeshes& out) {
    const std::uint32_t seed = st.seed;
    const float H = std::max(st.height, 0.5f), R = std::max(st.crown_radius, 0.2f);
    const float trunk_r = std::clamp(0.045f * H, 0.05f, 0.6f);
    const float lean_a = rnd(seed, 1) * 2.0f * kPi, lean = (0.04f + 0.06f * rnd(seed, 2)) * H;
    const Vec3 lean_dir{std::cos(lean_a), 0, std::sin(lean_a)};
    const float crown_lo = 0.42f * H, crown_hi = H;
    const Vec3 crown_centre = Vec3{0, (crown_lo + crown_hi) * 0.5f + 0.05f * H, 0} + lean_dir * lean;
    const auto trunk_at = [&](float t) { return Vec3{0, t * 0.78f * H, 0} + lean_dir * (lean * t * t); };

    Mesh trunk{out.trunk};
    {
        std::vector<Vec3> c;
        std::vector<float> r;
        for (int j = 0; j <= 6; ++j) {
            const float t = static_cast<float>(j) / 6.0f;
            c.push_back(trunk_at(t) + Vec3{0, j == 0 ? -0.2f : 0.0f, 0});
            r.push_back(trunk_r * (1.0f - 0.55f * t) * (1.0f + 0.5f * std::max(0.0f, 1.0f - t * 6.0f))); // flared root
        }
        trunk.tube(c, r, 9, st.bark_color, 0.6f);
    }

    // Leaf masses: one on top, a ring of 5-7 around and below it, each with a branch from the
    // upper trunk so the crown reads as held up rather than floating.
    Mesh crown{out.crown};
    const int ring = 5 + static_cast<int>(rnd(seed, 3) * 3.0f);
    leaf_mass(crown, crown_centre + Vec3{0, 0.18f * (crown_hi - crown_lo), 0}, 0.62f * R, crown_centre, R, crown_lo, crown_hi, st.leaf_color,
              rnd(seed, 4), seed * 31u + 1u);
    for (int k = 0; k < ring; ++k) {
        const float a = lean_a + 2.0f * kPi * (static_cast<float>(k) + 0.35f * rnd(seed, 10u + static_cast<std::uint32_t>(k))) / static_cast<float>(ring);
        const float dist = R * (0.5f + 0.2f * rnd(seed, 20u + static_cast<std::uint32_t>(k)));
        const float y = crown_lo + (crown_hi - crown_lo) * (0.25f + 0.35f * rnd(seed, 30u + static_cast<std::uint32_t>(k)));
        const Vec3 c = Vec3{std::cos(a) * dist, y, std::sin(a) * dist} + lean_dir * lean;
        const float r = R * (0.46f + 0.16f * rnd(seed, 40u + static_cast<std::uint32_t>(k)));
        leaf_mass(crown, c, r, crown_centre, R, crown_lo, crown_hi, st.leaf_color, rnd(seed, 50u + static_cast<std::uint32_t>(k)),
                  seed * 31u + 2u + static_cast<std::uint32_t>(k));
        if (k % 2 == 0 || ring <= 5) {
            const Vec3 from = trunk_at(0.55f + 0.2f * rnd(seed, 60u + static_cast<std::uint32_t>(k)));
            const Vec3 to = c * 0.8f + from * 0.2f;
            const Vec3 midp = (from + to) * 0.5f + Vec3{0, 0.12f * math::length(to - from), 0};
            trunk.tube({from, midp, to}, {trunk_r * 0.4f, trunk_r * 0.3f, trunk_r * 0.16f}, 6, st.bark_color, 1.0f);
        }
    }
}

void conifer(const TreeSettings& st, TreeMeshes& out) {
    const std::uint32_t seed = st.seed;
    const float H = std::max(st.height, 0.5f), R = std::max(st.crown_radius, 0.2f);
    const float trunk_r = std::clamp(0.03f * H, 0.04f, 0.5f);
    Mesh trunk{out.trunk};
    trunk.tube({{0, -0.2f, 0}, {0, 0.3f * H, 0}, {0, 0.95f * H, 0}}, {trunk_r * 1.3f, trunk_r, trunk_r * 0.3f}, 8, st.bark_color, 0.6f);

    // Overlapping drooping skirts, widest at the bottom. Each skirt is a cone whose rim zig-zags
    // between long and short boughs and droops at the tips, closed underneath by a shallow cone.
    Mesh crown{out.crown};
    const int tiers = 5 + static_cast<int>(rnd(seed, 1) * 2.0f);
    const float lo = 0.16f * H;
    constexpr int kTips = 11;
    for (int t = 0; t < tiers; ++t) {
        const float f = static_cast<float>(t) / static_cast<float>(tiers - 1); // 0 bottom, 1 top
        const float base_y = lo + (H * 0.86f - lo) * f;
        const float top_y = std::min(base_y + H * (0.34f - 0.12f * f), H);
        const float r = R * (1.0f - 0.78f * f) * (0.92f + 0.16f * rnd(seed, 10u + static_cast<std::uint32_t>(t)));
        const float droop = 0.22f * r;
        const float spin = rnd(seed, 20u + static_cast<std::uint32_t>(t)) * 2.0f * kPi;
        const float hue = rnd(seed, 30u + static_cast<std::uint32_t>(t));
        const std::uint32_t apex_c = pack(st.leaf_color, 0.95f + 0.1f * hue, hue * 2.0f - 1.0f);
        const std::uint32_t apex = crown.vertex({0, top_y, 0}, {0, 1, 0}, apex_c);
        const std::uint32_t under = crown.vertex({0, base_y + 0.08f * r, 0}, {0, -1, 0}, pack(st.leaf_color, 0.3f));
        std::array<std::uint32_t, 2 * kTips> rim{};
        std::array<std::uint32_t, 2 * kTips> rim_under{};
        for (int i = 0; i < 2 * kTips; ++i) {
            const float a = spin + kPi * static_cast<float>(i) / kTips;
            const bool tip = (i & 1) == 0;
            const float rr = r * (tip ? 1.0f : 0.72f) * (0.9f + 0.2f * rnd(seed, 100u + static_cast<std::uint32_t>(t * 64 + i)));
            const Vec3 p{std::cos(a) * rr, base_y - (tip ? droop : droop * 0.3f), std::sin(a) * rr};
            const Vec3 n = math::normalize(Vec3{std::cos(a), 0.9f, std::sin(a)});
            const float shade = (0.45f + 0.35f * f) * (tip ? 1.0f : 0.8f);
            rim[static_cast<std::size_t>(i)] = crown.vertex(p, n, pack(st.leaf_color, shade * (0.92f + 0.16f * hue), hue * 2.0f - 1.0f));
            rim_under[static_cast<std::size_t>(i)] = crown.vertex(p, math::normalize(Vec3{std::cos(a) * 0.4f, -1, std::sin(a) * 0.4f}), pack(st.leaf_color, 0.3f));
        }
        for (int i = 0; i < 2 * kTips; ++i) {
            const auto a = static_cast<std::size_t>(i), b = static_cast<std::size_t>((i + 1) % (2 * kTips));
            crown.tri(apex, rim[b], rim[a]);
            crown.tri(under, rim_under[a], rim_under[b]);
        }
    }
}


// Branched broadleaf (ADR-0959): a recursive branch hierarchy (trunk, limbs, branches, twigs)
// in the spirit of Weber-Penn and ez-tree (MIT, read as a reference; this code is our own),
// with small double-sided leaf polygons clustered on the outer twigs. Still untextured and
// without alpha testing: every leaf is real geometry. Leaf normals lean outward from the crown
// centre so the canopy shades as one volume, and inner leaves are darker.
Vec3 rotate_about(Vec3 v, Vec3 axis, float angle) {
    const float c = std::cos(angle), s = std::sin(angle);
    return v * c + math::cross(axis, v) * s + axis * (math::dot(axis, v) * (1.0f - c));
}
Vec3 any_perpendicular(Vec3 d) {
    const Vec3 ref = std::abs(d.y) < 0.9f ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
    return math::normalize(math::cross(ref, d));
}

// Per-shape growth parameters for the branched kind (ADR-0977), after ez-tree's per-level
// controls (angle, children, gnarliness, length, sections, start, taper, twist, force) with
// presets for common species. Level 0 is the trunk, 1 limbs, 2 branches, 3 twigs.
struct BranchShape {
    float trunk_fraction{0.55f};  // trunk length / height (where the crown starts)
    float trunk_top{0.0f};        // > 0: the trunk runs on to this fraction of the height, carrying limbs all along
    float trunk_radius{0.045f};   // trunk radius / height
    int children[3]{7, 5, 4};     // children per trunk, limb, branch
    float angle[4]{0.0f, 1.05f, 0.8f, 0.75f};  // radians from the parent
    float gnarl[4]{0.05f, 0.18f, 0.28f, 0.35f}; // random bend per section
    float start[3]{0.55f, 0.25f, 0.25f};        // children grow from this fraction of the parent on
    float length[2]{0.6f, 0.5f};                // branch, twig length / parent length
    float up[4]{0.0f, 0.07f, 0.07f, 0.07f};     // pull toward the light per section (negative droops)
    float out{0.06f};                           // pull away from the trunk axis
    int profile{0};               // limb length up the trunk: 0 rounded, 1 conical (pine), 2 even
    bool leader{true};            // the trunk continues to the crown top as a limb
    float limb_length{1.0f};      // limb length / crown radius scale
    float leaf_size{0.19f};       // leaf length / crown radius
    float leaf_width{0.28f};      // leaf half-width / length (needles are narrow)
    int twig_leaves{10};          // leaves along each twig
    int branch_leaves{4};         // leaves on the outer part of each branch
    float branch_leaf_start{0.6f};
    float branch_leaf_span{0.4f};  // 1 - start, kept separately so the default stays bit-identical
    float twist{0.0f};            // radians the child spiral turns per child, added to the golden angle
};

BranchShape branch_shape(const TreeSettings& st) {
    BranchShape b;
    switch (st.shape) {
    case TreeShape::Oak: // short trunk, wide gnarled limbs reaching out more than up
        b.trunk_fraction = 0.38f;
        b.trunk_top = 0.62f;
        b.trunk_radius = 0.06f;
        b.children[0] = 8;
        b.angle[1] = 1.2f;
        b.angle[2] = 0.95f;
        b.gnarl[1] = 0.34f, b.gnarl[2] = 0.42f, b.gnarl[3] = 0.45f;
        b.start[0] = 0.0f;
        b.up[1] = 0.02f, b.up[2] = 0.04f, b.up[3] = 0.05f;
        b.out = 0.07f;
        b.limb_length = 0.85f;
        b.leaf_size = 0.17f;
        break;
    case TreeShape::Birch: // slender white-barked leader, narrow upright crown, small leaves
        b.trunk_fraction = 0.35f;
        b.trunk_top = 0.82f;
        b.trunk_radius = 0.028f;
        b.children[0] = 10, b.children[1] = 4, b.children[2] = 3;
        b.angle[1] = 0.62f, b.angle[2] = 0.7f, b.angle[3] = 0.7f;
        b.gnarl[0] = 0.025f, b.gnarl[1] = 0.12f, b.gnarl[2] = 0.2f, b.gnarl[3] = 0.3f;
        b.start[0] = 0.0f;
        b.up[1] = 0.1f, b.up[2] = 0.02f, b.up[3] = -0.04f; // twigs hang a little
        b.out = 0.03f;
        b.profile = 2;
        b.limb_length = 0.75f;
        b.leaf_size = 0.13f;
        b.leaf_width = 0.36f;
        b.twig_leaves = 12;
        break;
    case TreeShape::Pine: // straight leader to the top, whorls of near-flat limbs, needle clusters
        b.trunk_fraction = 0.22f;
        b.trunk_radius = 0.035f;
        b.children[0] = 22, b.children[1] = 7, b.children[2] = 2;
        b.angle[1] = 1.45f, b.angle[2] = 0.85f, b.angle[3] = 0.7f;
        b.gnarl[0] = 0.015f, b.gnarl[1] = 0.06f, b.gnarl[2] = 0.14f, b.gnarl[3] = 0.2f;
        b.start[0] = 0.0f, b.start[1] = 0.05f, b.start[2] = 0.1f;
        b.length[0] = 0.45f, b.length[1] = 0.5f;
        b.up[1] = -0.035f, b.up[2] = -0.02f, b.up[3] = 0.0f;
        b.out = 0.02f;
        b.profile = 1;
        b.leader = false; // the trunk itself runs to the top
        b.limb_length = 1.0f;
        b.leaf_size = 0.11f;
        b.leaf_width = 0.14f;
        b.twig_leaves = 12;
        b.branch_leaves = 10;
        b.branch_leaf_start = 0.1f;
        b.branch_leaf_span = 0.9f;
        b.twist = 0.35f;
        break;
    case TreeShape::Willow: // arching limbs with long branches that hang toward the ground
        b.trunk_fraction = 0.42f;
        b.trunk_top = 0.6f;
        b.trunk_radius = 0.05f;
        b.children[0] = 7, b.children[1] = 7, b.children[2] = 4;
        b.angle[1] = 0.95f, b.angle[2] = 0.6f, b.angle[3] = 0.35f;
        b.gnarl[1] = 0.2f, b.gnarl[2] = 0.08f, b.gnarl[3] = 0.08f;
        b.start[0] = 0.0f, b.start[1] = 0.3f, b.start[2] = 0.15f;
        b.length[0] = 1.6f, b.length[1] = 0.5f;
        b.up[1] = 0.12f, b.up[2] = -1.1f, b.up[3] = -0.9f; // limbs arch up, branches hang
        b.out = 0.05f;
        b.limb_length = 0.75f;
        b.leaf_size = 0.13f;
        b.leaf_width = 0.12f;
        b.twig_leaves = 14;
        b.branch_leaves = 10;
        b.branch_leaf_start = 0.25f;
        b.branch_leaf_span = 0.75f;
        break;
    case TreeShape::Bush: // stems from the ground, no trunk, dense rounded mass
        b.trunk_fraction = 0.06f;
        b.trunk_radius = 0.02f;
        b.children[0] = 9, b.children[1] = 4, b.children[2] = 3;
        b.angle[1] = 0.6f, b.angle[2] = 0.85f, b.angle[3] = 0.8f;
        b.start[0] = 0.0f;
        b.up[1] = 0.09f;
        b.out = 0.09f;
        b.profile = 2;
        b.leader = false;
        b.limb_length = 1.05f;
        b.leaf_size = 0.16f;
        b.twig_leaves = 12;
        break;
    case TreeShape::Default: break;
    }
    // User adjustments on top of the shape (ADR-0977); 1 and 0 leave it unchanged.
    const auto fin = [](float v, float lo, float hi, float fallback) { return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback; };
    const float density = fin(st.branch_density, 0.25f, 3.0f, 1.0f);
    for (int& c : b.children) c = std::max(1, static_cast<int>(std::lround(static_cast<float>(c) * density)));
    const float gnarl = fin(st.gnarliness, 0.0f, 4.0f, 1.0f);
    for (float& g : b.gnarl) g *= gnarl;
    const float droop = fin(st.droop, -1.0f, 1.0f, 0.0f);
    for (int l = 1; l < 4; ++l) b.up[l] -= 0.3f * droop * static_cast<float>(l) / 3.0f;
    b.leaf_size *= fin(st.leaf_size, 0.25f, 4.0f, 1.0f);
    const float leaves = fin(st.leaf_density, 0.0f, 4.0f, 1.0f);
    b.twig_leaves = static_cast<int>(std::lround(static_cast<float>(b.twig_leaves) * leaves));
    b.branch_leaves = static_cast<int>(std::lround(static_cast<float>(b.branch_leaves) * leaves));
    b.twist += fin(st.twist, -3.2f, 3.2f, 0.0f);
    return b;
}

void branched(const TreeSettings& st, TreeMeshes& out) {
    const std::uint32_t seed = st.seed;
    const BranchShape shape = branch_shape(st);
    const float H = std::max(st.height, 0.5f), R = std::max(st.crown_radius, 0.2f);
    Mesh bark{out.trunk};
    Mesh crown{out.crown};
    std::uint32_t stream = 1000;
    const auto r01 = [&] { return rnd(seed, stream++); };
    // Pine and bush trunks run (nearly) to the top: limbs grow along all of it.
    const float trunk_len = !shape.leader ? 0.97f * H : shape.trunk_top > 0.0f ? shape.trunk_top * H : shape.trunk_fraction * H;
    const float crown_base = shape.trunk_fraction * H;
    const bool legacy = st.shape == TreeShape::Default; // ADR-0959 limits, so old scenes keep their trees
    const float trunk_r = std::clamp(shape.trunk_radius * H, legacy ? 0.05f : 0.02f, 0.7f);
    const Vec3 crown_centre{0, crown_base + 0.5f * (H - crown_base), 0};
    const float leaf_size = std::clamp(shape.leaf_size * R, legacy ? 0.08f : 0.03f, 1.0f);
    constexpr int kLevels = 4; // 0 trunk, 1 limbs, 2 branches, 3 twigs
    constexpr int kSides[kLevels] = {10, 7, 5, 4};
    const int kSections[kLevels] = {shape.leader && shape.trunk_top <= 0.0f ? 8 : 12, 6, 4, 3};

    struct Branch {
        Vec3 origin, dir;
        float length, radius;
        int level;
    };
    std::vector<Branch> todo{{{0, -0.2f, 0}, {0, 1, 0}, trunk_len + 0.2f, trunk_r, 0}};
    const auto leaf = [&](Vec3 at, Vec3 stem_dir) {
        // A five-point leaf: stem, two shoulders, tip, folded slightly along its midrib.
        const Vec3 side = any_perpendicular(stem_dir);
        const float spin = r01() * 2.0f * kPi;
        const Vec3 fwd = math::normalize(rotate_about(stem_dir, side, 0.6f + 0.6f * r01()));
        const Vec3 across = rotate_about(math::cross(fwd, side), fwd, spin);
        const float sz = leaf_size * (0.75f + 0.5f * r01());
        const float wd = shape.leaf_width;
        const Vec3 face = math::normalize(math::cross(across, fwd));
        const Vec3 p0 = at, p1 = at + fwd * (0.45f * sz) + across * (wd * sz) + face * (0.06f * sz),
                   p2 = at + fwd * sz, p3 = at + fwd * (0.45f * sz) - across * (wd * sz) + face * (0.06f * sz);
        const Vec3 radial = math::normalize(at - crown_centre + Vec3{0, 0.3f * R, 0});
        const float outer = std::clamp(math::length(at - crown_centre) / (1.1f * R), 0.0f, 1.0f);
        const float up = std::clamp((at.y - crown_base * 0.8f) / std::max(H - crown_base * 0.8f, 0.01f), 0.0f, 1.0f);
        const float hue = r01();
        const std::uint32_t c = pack(st.leaf_color, (0.38f + 0.45f * outer + 0.2f * up) * (0.9f + 0.2f * hue), hue * 2.0f - 1.0f);
        for (const float sgn : {1.0f, -1.0f}) {
            const Vec3 n = math::normalize(radial * 0.7f + face * (0.3f * sgn));
            const std::uint32_t a = crown.vertex(p0, n, c), b = crown.vertex(p1, n, c), t = crown.vertex(p2, n, c),
                                d = crown.vertex(p3, n, c);
            if (sgn > 0) {
                crown.tri(a, b, t);
                crown.tri(a, t, d);
            } else {
                crown.tri(a, t, b);
                crown.tri(a, d, t);
            }
        }
    };
    while (!todo.empty()) {
        const Branch br = todo.back();
        todo.pop_back();
        const int sections = kSections[br.level];
        std::vector<Vec3> centres{br.origin};
        std::vector<float> radii{br.radius};
        Vec3 p = br.origin, d = br.dir;
        const float seg = br.length / static_cast<float>(sections);
        for (int i = 1; i <= sections; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(sections);
            // Random bend, then a pull toward the light (up and away from the trunk axis) that
            // grows along the branch, so limbs arc out and up like a broadleaf canopy (or down,
            // for drooping shapes).
            const Vec3 axis = rotate_about(any_perpendicular(d), d, r01() * 2.0f * kPi);
            d = math::normalize(rotate_about(d, axis, shape.gnarl[br.level] * (r01() - 0.3f)));
            if (br.level > 0) {
                const Vec3 out_dir = math::normalize(Vec3{p.x, 0, p.z} + Vec3{1e-4f, 0, 0});
                d = math::normalize(d + (Vec3{0, shape.up[br.level], 0} + out_dir * shape.out) * t);
            }
            p = p + d * seg;
            centres.push_back(p);
            radii.push_back(br.radius * std::max(1.0f - 0.85f * t, 0.12f) *
                            (br.level == 0 ? 1.0f + 0.6f * std::max(0.0f, 1.0f - static_cast<float>(i) * 1.5f) : 1.0f));
        }
        if (br.level == 0) radii[0] *= 1.5f; // root flare
        bark.tube(centres, radii, kSides[br.level], st.bark_color, br.level == 0 ? 0.6f : 0.85f);

        if (br.level >= 2) { // leaves along the outer part of branches and all over twigs
            const int count = br.level == 3 ? shape.twig_leaves : shape.branch_leaves;
            for (int k = 0; k < count; ++k) {
                const float t = br.level == 3 ? 0.2f + 0.8f * (static_cast<float>(k) + r01()) / static_cast<float>(count)
                                              : shape.branch_leaf_start + shape.branch_leaf_span * r01();
                const float ft = t * static_cast<float>(sections);
                const auto j = std::min(static_cast<std::size_t>(ft), static_cast<std::size_t>(sections - 1));
                const Vec3 at = centres[j] + (centres[j + 1] - centres[j]) * (ft - static_cast<float>(j));
                leaf(at, math::normalize(centres[j + 1] - centres[j]));
            }
            if (br.level == 3 && shape.twig_leaves > 0) leaf(centres.back(), d);
        }
        if (br.level + 1 >= kLevels) continue;
        const int level = br.level + 1;
        const int n = shape.children[br.level] + (r01() < 0.5f ? 1 : 0);
        // Trunks without a leader carry limbs from the crown base to the top.
        const float start = br.level == 0 ? (shape.leader && shape.trunk_top <= 0.0f ? shape.start[0] : std::max(shape.start[0], crown_base / std::max(trunk_len, 0.01f)))
                                          : shape.start[br.level];
        const float golden = 2.39996f + shape.twist;
        const float phase = r01() * 2.0f * kPi;
        for (int k = 0; k < n; ++k) {
            const float t = start + (1.0f - start) * (static_cast<float>(k) + 0.5f * r01()) / static_cast<float>(n);
            const float ft = t * static_cast<float>(sections);
            const auto j = std::min(static_cast<std::size_t>(ft), static_cast<std::size_t>(sections - 1));
            const Vec3 at = centres[j] + (centres[j + 1] - centres[j]) * (ft - static_cast<float>(j));
            const Vec3 pd = math::normalize(centres[j + 1] - centres[j]);
            const Vec3 axis = rotate_about(any_perpendicular(pd), pd, phase + golden * static_cast<float>(k));
            const Vec3 cd = math::normalize(rotate_about(pd, axis, shape.angle[level] * (0.8f + 0.4f * r01())));
            const float parent_r = radii[j] + (radii[j + 1] - radii[j]) * (ft - static_cast<float>(j));
            float len;
            if (level == 1) {
                const float u = (t - start) / std::max(1.0f - start, 1e-3f); // 0 at the lowest limb, 1 at the top
                if (shape.profile == 0) len = R * shape.limb_length * (1.3f - 0.5f * (t - start) / (1.0f - start)) * (0.85f + 0.3f * r01());
                else len = R * shape.limb_length * (shape.profile == 1 ? 1.15f * (1.0f - u) + 0.12f : 1.0f - 0.25f * u) * (0.85f + 0.3f * r01());
            } else {
                len = br.length * shape.length[level - 2] * (1.0f - 0.4f * t) * (0.8f + 0.4f * r01());
            }
            todo.push_back({at, cd, len, parent_r * (level == 1 ? 0.55f : 0.6f), level});
        }
        if (br.level == 0 && shape.leader) // the leader continues to the crown top
            todo.push_back({centres.back(), d, std::max(H - centres.back().y, 0.1f) * (shape.trunk_top > 0.0f ? 0.75f : 0.9f), radii.back() * 0.9f, 1});
    }
}

// A grass tuft (ADR-0969): blades rooted in a small disc, each a ribbon that tapers to a point and
// arcs outward as it rises. Both sides are separate triangles, so it needs no two-sided material.
// Normals bend toward up, so a tuft shades like a soft clump instead of flickering per blade, and
// roots are darker than tips (cheap ambient occlusion).
void grass(const TreeSettings& st, TreeMeshes& out) {
    const float H = std::max(st.height, 0.05f), R = std::max(st.crown_radius, 0.02f);
    Mesh tuft{out.crown};
    constexpr int kBlades = 14, kSegments = 4;
    const Vec3 up{0, 1, 0};
    for (int b = 0; b < kBlades; ++b) {
        const auto k = static_cast<std::uint32_t>(b) * 8u;
        const float ang = 2.0f * kPi * rnd(st.seed, k), rad = 0.35f * R * std::sqrt(rnd(st.seed, k + 1));
        const Vec3 root{std::cos(ang) * rad, 0, std::sin(ang) * rad};
        // Lean away from the tuft centre (with some spread), more for the shorter outer blades.
        const float yaw = ang + (rnd(st.seed, k + 2) - 0.5f) * 1.6f;
        const Vec3 outward{std::cos(yaw), 0, std::sin(yaw)};
        const float h = H * (0.55f + 0.45f * rnd(st.seed, k + 3));
        const float lean = R * (0.35f + 0.65f * rnd(st.seed, k + 4)) * (1.25f - 0.5f * h / H);
        const float width = std::clamp(0.07f * H, 0.004f, 0.08f) * (0.8f + 0.4f * rnd(st.seed, k + 5));
        const float twist = (rnd(st.seed, k + 6) - 0.5f) * 0.9f;
        const float hue = rnd(st.seed, k + 7);
        const auto at = [&](float t) { return root + outward * (lean * t * t) + up * (h * t * (1.0f - 0.18f * t * t) / 0.82f); };
        std::uint32_t front[kSegments + 1][2], back[kSegments + 1][2];
        for (int i = 0; i <= kSegments; ++i) {
            const float t = static_cast<float>(i) / kSegments;
            const Vec3 p = at(t);
            const Vec3 tangent = math::normalize(at(std::min(t + 0.05f, 1.0f)) - at(std::max(t - 0.05f, 0.0f)));
            const Vec3 side0 = math::normalize(math::cross(up, outward));
            const Vec3 side = rotate_about(side0, tangent, twist * t);
            const Vec3 face = math::normalize(math::cross(side, tangent));
            const float w = width * std::pow(1.0f - t, 0.7f) * 0.5f;
            const std::uint32_t color = pack(st.leaf_color, (0.45f + 0.6f * t) * (0.9f + 0.2f * hue), hue * 2.0f - 1.0f);
            for (int s = 0; s < 2; ++s) {
                const Vec3 v = p + side * (s == 0 ? -w : w);
                front[i][s] = tuft.vertex(v, math::normalize(face * 0.5f + up * 0.8f), color);
                back[i][s] = tuft.vertex(v, math::normalize(face * -0.5f + up * 0.8f), color);
            }
        }
        for (int i = 0; i < kSegments; ++i) {
            tuft.tri(front[i][0], front[i][1], front[i + 1][1]);
            tuft.tri(back[i][0], back[i + 1][1], back[i][1]);
            if (i + 1 == kSegments) continue; // the tip is a point: one triangle per side
            tuft.tri(front[i][0], front[i + 1][1], front[i + 1][0]);
            tuft.tri(back[i][0], back[i + 1][0], back[i + 1][1]);
        }
    }
}

std::uint64_t settings_hash(const TreeComponent& c) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    const auto mix = [&](const void* p, std::size_t n) {
        const auto* b = static_cast<const unsigned char*>(p);
        for (std::size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
    };
    const auto kind = static_cast<std::uint8_t>(c.kind);
    const std::uint8_t shadows = static_cast<std::uint8_t>((c.cast_shadows ? 1 : 0) | (c.single_mesh ? 2 : 0));
    mix(&c.seed, sizeof(c.seed));
    mix(&kind, 1);
    mix(&c.height, sizeof(float));
    mix(&c.crown_radius, sizeof(float));
    for (const float f : {c.leaf_color.r, c.leaf_color.g, c.leaf_color.b, c.bark_color.r, c.bark_color.g, c.bark_color.b}) mix(&f, sizeof(f));
    for (const std::uint64_t u : {c.leaf_material.hi, c.leaf_material.lo, c.bark_material.hi, c.bark_material.lo}) mix(&u, sizeof(u));
    mix(&shadows, 1);
    const auto shape = static_cast<std::uint8_t>(c.shape);
    mix(&shape, 1);
    for (const float f : {c.branch_density, c.gnarliness, c.droop, c.twist, c.leaf_size, c.leaf_density}) mix(&f, sizeof(f));
    return h | 1u; // never 0 (0 = not built)
}

void register_schema() {
    static std::once_flag once;
    std::call_once(once, [] {
        using C = TreeComponent;
        scene::Schema<C>("Tree", "World")
            .field(&C::seed, "seed", {.tooltip = "Same seed, same tree"})
            .enumeration(&C::kind, "kind", {"broadleaf", "conifer", "branched", "grass"})
            .field(&C::height, "height", {.min = 0.05f, .max = 60, .tooltip = "m"})
            .field(&C::crown_radius, "crown_radius", {.min = 0.02f, .max = 30, .tooltip = "m"})
            .enumeration(&C::shape, "shape", {"default", "oak", "birch", "pine", "willow", "bush"},
                         {.tooltip = "Branched trees: growth preset (branch angles, counts, droop, leaf shape)"})
            .field(&C::branch_density, "branch_density", {.min = 0.25f, .max = 3, .speed = 0.01f, .tooltip = "Branched trees: scales the number of limbs, branches and twigs"})
            .field(&C::gnarliness, "gnarliness", {.min = 0, .max = 4, .speed = 0.01f, .tooltip = "Branched trees: scales the random bends (0 = straight)"})
            .field(&C::droop, "droop", {.min = -1, .max = 1, .speed = 0.01f, .tooltip = "Branched trees: positive bends branches down, negative lifts them"})
            .field(&C::twist, "twist", {.min = -3.2f, .max = 3.2f, .speed = 0.01f, .tooltip = "Branched trees: extra turn (radians) between neighbouring branches"})
            .field(&C::leaf_size, "leaf_size", {.min = 0.25f, .max = 4, .speed = 0.01f, .tooltip = "Branched trees: scales leaf size"})
            .field(&C::leaf_density, "leaf_density", {.min = 0, .max = 4, .speed = 0.01f, .tooltip = "Branched trees: scales leaves per twig (0 = bare)"})
            .field(&C::leaf_color, "leaf_color")
            .field(&C::bark_color, "bark_color")
            .field(&C::leaf_material, "leaf_material", {.tooltip = "Crown material; the starter leaves material sways in the wind", .hint = "material"})
            .field(&C::bark_material, "bark_material", {.tooltip = "Trunk and branch material", .hint = "material"})
            .field(&C::cast_shadows, "cast_shadows")
            .field(&C::single_mesh, "single_mesh",
                   {.tooltip = "One mesh on this entity instead of trunk and crown children; needed to use the tree as a Foliage species"})
            .commit();
    });
}

} // namespace

TreeSettings TreeComponent::settings() const {
    TreeSettings s;
    s.seed = seed;
    s.kind = kind;
    s.height = height;
    s.crown_radius = crown_radius;
    s.leaf_color = leaf_color;
    s.bark_color = bark_color;
    s.shape = shape;
    s.branch_density = branch_density;
    s.gnarliness = gnarliness;
    s.droop = droop;
    s.twist = twist;
    s.leaf_size = leaf_size;
    s.leaf_density = leaf_density;
    return s;
}

namespace {
// Appends `b`'s triangles to `a` (both carry positions, normals and colours).
void merge_into(scene::ProceduralMesh& a, const scene::ProceduralMesh& b) {
    const auto base = static_cast<std::uint32_t>(a.positions.size());
    a.positions.insert(a.positions.end(), b.positions.begin(), b.positions.end());
    a.normals.insert(a.normals.end(), b.normals.begin(), b.normals.end());
    a.colors.insert(a.colors.end(), b.colors.begin(), b.colors.end());
    a.uvs.clear(); // neither part has UVs
    a.lods.clear();
    a.indices.reserve(a.indices.size() + b.indices.size());
    for (const std::uint32_t i : b.indices) a.indices.push_back(base + i);
}
} // namespace

TreeMeshes build_tree_meshes(const TreeSettings& settings) {
    TreeMeshes out;
    if (settings.kind == TreeKind::Conifer) conifer(settings, out);
    else if (settings.kind == TreeKind::Branched) branched(settings, out);
    else if (settings.kind == TreeKind::Grass) grass(settings, out);
    else broadleaf(settings, out);
    return out;
}

std::uint32_t build_trees(scene::Scene& scene) {
    register_schema();
    auto& w = scene.world();
    if (w.count<TreeComponent>() == 0) return 0;
    std::vector<Entity> stale;
    w.each<TreeComponent>([&](Entity e, TreeComponent& c) {
        if (c.built != settings_hash(c)) stale.push_back(e);
    });
    if (stale.empty()) return 0;
    GAMUT_PROFILE_SCOPE("procgen.build_trees");
    std::uint32_t built = 0;
    for (const Entity owner : stale) {
        for (const Entity child : scene.children(owner))
            if (w.get<scene::TransientComponent>(child)) scene.destroy(child);
        auto* c = w.get<TreeComponent>(owner);
        if (!c) continue;
        c->built = settings_hash(*c);
        TreeMeshes meshes = build_tree_meshes(c->settings());
        if (c->single_mesh) {
            // One mesh on the owner (ADR-0962): the crown appended to the trunk.
            scene::ProceduralMesh merged = std::move(meshes.trunk);
            merge_into(merged, meshes.crown);
            auto mesh = scene::publish_mesh(std::move(merged));
            if (!mesh) {
                GAMUT_LOG_WARN("procgen", "tree mesh: {}", mesh.error().message);
                continue;
            }
            auto* mr = w.get<scene::MeshRendererComponent>(owner);
            if (!mr) mr = &w.add<scene::MeshRendererComponent>(owner);
            mr->mesh_asset = {};
            mr->primitive.clear();
            mr->material_asset = c->leaf_material.is_nil() ? c->bark_material : c->leaf_material;
            mr->base_color = {1, 1, 1, 1};
            mr->roughness = 0.8f;
            mr->cast_shadows = c->cast_shadows;
            if (auto* pm = w.get<scene::ProceduralMeshComponent>(owner)) pm->mesh = std::move(*mesh);
            else w.add<scene::ProceduralMeshComponent>(owner).mesh = std::move(*mesh);
            ++built;
            continue;
        }
        // Switching single_mesh off drops the merged mesh (the renderer then draws nothing there).
        if (w.has<scene::ProceduralMeshComponent>(owner)) w.remove<scene::ProceduralMeshComponent>(owner);
        const struct {
            scene::ProceduralMesh* mesh;
            const char* name;
            Uuid material;
            float roughness;
        } parts[] = {{&meshes.trunk, "Tree Trunk", c->bark_material, 0.9f}, {&meshes.crown, "Tree Crown", c->leaf_material, 0.75f}};
        const bool shadows = c->cast_shadows;
        for (const auto& part : parts) {
            if (part.mesh->indices.empty()) continue; // grass has no trunk
            auto mesh = scene::publish_mesh(std::move(*part.mesh));
            if (!mesh) {
                GAMUT_LOG_WARN("procgen", "tree mesh: {}", mesh.error().message);
                continue;
            }
            const Entity e = scene.create(part.name, owner);
            w.add<scene::TransientComponent>(e);
            auto& mr = w.add<scene::MeshRendererComponent>(e);
            mr.material_asset = part.material;
            mr.roughness = part.roughness;
            mr.cast_shadows = shadows;
            w.add<scene::ProceduralMeshComponent>(e).mesh = std::move(*mesh);
        }
        ++built;
    }
    return built;
}

void register_tree_components() { register_schema(); }

} // namespace gamut::procgen
