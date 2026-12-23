// SPDX-License-Identifier: Apache-2.0
// Shared mesh-building helpers for MIMIC parts made on a body (accessories ADR-0673, relic
// outfits ADR-0674): a hash grid over the skin, a triangle builder, profile sweeps and
// appending a mesh as a skinned part.
#pragma once

#include "gamut/anatomy/anatomy.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gamut::anatomy::mimic::build {

using math::Vec3;
inline constexpr float kPi = 3.14159265f;

inline Vec3 unit_or(Vec3 v, Vec3 fallback) {
    const float l = math::length(v);
    return l > 1e-9f ? v / l : fallback;
}
inline float smooth(float e0, float e1, float x) {
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
inline const BodyPart* find(const Body& b, std::string_view n) {
    for (const BodyPart& p : b.parts)
        if (p.name == n) return &p;
    return nullptr;
}
inline bool has_prefix(const Body& b, std::string_view n) {
    for (const BodyPart& p : b.parts)
        if (p.name.starts_with(n)) return true;
    return false;
}
inline int joint_index(const Body& b, std::string_view n) {
    for (std::size_t i = 0; i < b.joints.size(); ++i)
        if (b.joints[i].name == n) return int(i);
    return -1;
}

// Skin vertices on a hash grid: nearest vertex and the signed distance along its normal.
struct SkinIndex {
    const Body* body{nullptr};
    float cell{0.008f};
    std::unordered_map<std::int64_t, std::vector<std::uint32_t>> grid;
    std::int64_t key(int x, int y, int z) const { return (std::int64_t(x) * 73856093) ^ (std::int64_t(y) * 19349663) ^ (std::int64_t(z) * 83492791); }
    explicit SkinIndex(const Body& b) : body(&b) {
        const BodyPart* s = find(b, "skin");
        if (!s) return;
        std::vector<char> seen(b.positions.size(), 0);
        for (std::uint32_t i = 0; i < s->index_count; ++i) {
            const std::uint32_t v = b.indices[s->first_index + i];
            if (seen[v]) continue;
            seen[v] = 1;
            const Vec3 p = b.positions[v];
            grid[key(int(std::floor(p.x / cell)), int(std::floor(p.y / cell)), int(std::floor(p.z / cell)))].push_back(v);
        }
    }
    // Nearest skin vertex within ~2 cells (-1 if none).
    int nearest(Vec3 p) const {
        const int cx = int(std::floor(p.x / cell)), cy = int(std::floor(p.y / cell)), cz = int(std::floor(p.z / cell));
        int best = -1;
        float bd = 1e9f;
        for (int dx = -2; dx <= 2; ++dx)
            for (int dy = -2; dy <= 2; ++dy)
                for (int dz = -2; dz <= 2; ++dz) {
                    const auto it = grid.find(key(cx + dx, cy + dy, cz + dz));
                    if (it == grid.end()) continue;
                    for (const std::uint32_t v : it->second) {
                        const float d = math::length(body->positions[v] - p);
                        if (d < bd) bd = d, best = int(v);
                    }
                }
        return best;
    }
    // Signed distance to the skin's tangent plane at the nearest vertex (+ outside); 1 if far.
    float signed_distance(Vec3 p, Vec3* normal = nullptr) const {
        const int v = nearest(p);
        if (v < 0) return 1.0f;
        const Vec3 n = body->normals[std::size_t(v)];
        if (normal) *normal = n;
        return math::dot(p - body->positions[std::size_t(v)], n);
    }
    // Moves p out to at least `gap` above the skin (a few relaxation steps).
    Vec3 clear(Vec3 p, float gap) const {
        for (int it = 0; it < 6; ++it) {
            Vec3 n;
            const float d = signed_distance(p, &n);
            if (d >= gap || d > 0.5f) break;
            p = p + n * (gap - d);
        }
        return p;
    }
};

// Triangle mesh being built for one part.
struct Mesh {
    std::vector<Vec3> p, n;
    std::vector<std::array<float, 2>> uv;
    std::vector<std::uint32_t> idx;
    std::uint32_t add(Vec3 pos, Vec3 nrm, float u = 0, float v = 0) {
        p.push_back(pos), n.push_back(nrm), uv.push_back({u, v});
        return std::uint32_t(p.size() - 1);
    }
    // Quad strip between rings a and b of `count` vertices (closed around the ring), wound so the
    // face normal follows the vertex normals when the rings advance along +t and the ring runs
    // counter-clockwise seen from +t.
    void strip(std::uint32_t a, std::uint32_t b, std::uint32_t count) {
        for (std::uint32_t k = 0; k < count; ++k) {
            const std::uint32_t k1 = (k + 1) % count;
            idx.insert(idx.end(), {a + k, a + k1, b + k, a + k1, b + k1, b + k});
        }
    }
};

// A 2D profile point and its outward normal, in the sweep's (side, up) frame.
struct ProfilePoint {
    float x, y, nx, ny;
};
inline std::vector<ProfilePoint> circle_profile(float r, int sides) {
    std::vector<ProfilePoint> out;
    for (int k = 0; k < sides; ++k) {
        const float a = 2 * kPi * float(k) / float(sides);
        out.push_back({r * std::cos(a), r * std::sin(a), std::cos(a), std::sin(a)});
    }
    return out;
}
// Rounded rectangle (x half-extent hx, y half-extent hy, corner radius r).
inline std::vector<ProfilePoint> rounded_rect_profile(float hx, float hy, float r, int per_corner = 4) {
    r = std::min({r, hx, hy});
    std::vector<ProfilePoint> out;
    const float cx[4] = {hx - r, -(hx - r), -(hx - r), hx - r}, cy[4] = {hy - r, hy - r, -(hy - r), -(hy - r)};
    for (int c = 0; c < 4; ++c)
        for (int k = 0; k <= per_corner; ++k) {
            const float a = (float(c) + float(k) / float(per_corner)) * 0.5f * kPi;
            out.push_back({cx[c] + r * std::cos(a), cy[c] + r * std::sin(a), std::cos(a), std::sin(a)});
        }
    return out;
}

// Sweeps `profile` along `path`. `up` gives the profile's +y direction per path point (it is
// made perpendicular to the path); profile +x is up x tangent. Closed paths wrap; open ones get
// flat caps.
inline void sweep(Mesh& m, std::span<const Vec3> path, std::span<const Vec3> up, std::span<const ProfilePoint> prof, bool closed,
           float scale_end = 1.0f) {
    const std::size_t n = path.size();
    if (n < 2) return;
    const auto count = std::uint32_t(prof.size());
    std::uint32_t first = 0, prev = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const Vec3 a = path[closed ? (i + n - 1) % n : (i == 0 ? 0 : i - 1)];
        const Vec3 b = path[closed ? (i + 1) % n : std::min(i + 1, n - 1)];
        const Vec3 t = unit_or(b - a, Vec3{0, 0, 1});
        Vec3 u = unit_or(up[i] - t * math::dot(up[i], t), unit_or(math::cross(t, Vec3{1, 0, 0}), Vec3{0, 1, 0}));
        const Vec3 s = math::cross(u, t);
        const float sc = closed ? 1.0f : 1.0f + (scale_end - 1.0f) * float(i) / float(n - 1);
        const std::uint32_t ring = std::uint32_t(m.p.size());
        for (const ProfilePoint& q : prof)
            m.add(path[i] + (s * q.x + u * q.y) * sc, unit_or(s * q.nx + u * q.ny, u), float(i) / float(n - 1), 0);
        if (i == 0) first = ring;
        else m.strip(prev, ring, count);
        prev = ring;
    }
    if (closed) {
        m.strip(prev, first, count);
        return;
    }
    for (int e = 0; e < 2; ++e) { // flat caps
        const std::uint32_t ring = e == 0 ? first : prev;
        const Vec3 t = unit_or(path[e == 0 ? 1 : n - 1] - path[e == 0 ? 0 : n - 2], Vec3{0, 0, 1}) * (e == 0 ? -1.0f : 1.0f);
        Vec3 c{0, 0, 0};
        for (std::uint32_t k = 0; k < count; ++k) c = c + m.p[ring + k];
        const std::uint32_t base = std::uint32_t(m.p.size());
        const std::uint32_t mid = m.add(c / float(count), t);
        for (std::uint32_t k = 0; k < count; ++k) m.add(m.p[ring + k], t);
        for (std::uint32_t k = 0; k < count; ++k) {
            const std::uint32_t k1 = (k + 1) % count;
            if (e == 0) m.idx.insert(m.idx.end(), {mid, base + 1 + k1, base + 1 + k});
            else m.idx.insert(m.idx.end(), {mid, base + 1 + k, base + 1 + k1});
        }
    }
}
inline void tube(Mesh& m, std::span<const Vec3> path, Vec3 up, float radius, int sides, bool closed) {
    const std::vector<Vec3> ups(path.size(), up);
    const auto prof = circle_profile(radius, sides);
    sweep(m, path, ups, prof, closed);
}

// Appends `m` as a part. `bind(p)` gives the joints and weights of a vertex.
template <class Bind>
inline void append_part(Body& body, std::string name, const Mesh& m, Bind bind, std::array<float, 4> color, float roughness, float metallic,
                 bool double_sided = false) {
    BodyPart part;
    part.name = std::move(name);
    part.first_index = std::uint32_t(body.indices.size());
    const auto base = std::uint32_t(body.positions.size());
    for (std::size_t i = 0; i < m.p.size(); ++i) {
        body.positions.push_back(m.p[i]);
        body.normals.push_back(unit_or(m.n[i], Vec3{0, 0, 1}));
        body.uvs.push_back(m.uv[i]);
        std::array<std::uint8_t, 4> j{};
        std::array<float, 4> w{};
        bind(m.p[i], j, w);
        body.skin_joints.push_back(j);
        body.skin_weights.push_back(w);
    }
    for (const std::uint32_t i : m.idx) body.indices.push_back(base + i);
    part.index_count = std::uint32_t(body.indices.size()) - part.first_index;
    part.base_color = color;
    part.roughness = roughness;
    part.metallic = metallic;
    part.double_sided = double_sided;
    // Coarser levels keep the accessory whole (it is small next to the body).
    for (BodyLod& lod : body.lods) {
        const auto first = std::uint32_t(lod.indices.size());
        for (const std::uint32_t i : m.idx) lod.indices.push_back(base + i);
        lod.parts.push_back({first, std::uint32_t(m.idx.size())});
    }
    body.parts.push_back(std::move(part));
}
inline auto rigid(int joint) {
    return [joint](Vec3, std::array<std::uint8_t, 4>& j, std::array<float, 4>& w) {
        j = {std::uint8_t(std::max(joint, 0)), 0, 0, 0};
        w = {1, 0, 0, 0};
    };
}
inline std::array<float, 4> rgba(std::array<float, 3> c, float a = 1.0f) { return {c[0], c[1], c[2], a}; }


} // namespace gamut::anatomy::mimic::build
