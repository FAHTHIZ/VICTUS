// SPDX-License-Identifier: Apache-2.0
// Splines and spline followers (ADR-0596).
#include "gamut/gameplay/spline.hpp"

#include "gamut/core/profiler.hpp"
#include "gamut/gameplay/gameplay.hpp"
#include "gamut/gameplay/sim_lod.hpp"
#include "gamut/scene/reflect.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <cmath>
#include <mutex>
#include <unordered_map>

namespace gamut::gameplay {
namespace {

bool finite(math::Vec3 p) noexcept { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }

// Finite control points, without consecutive duplicates (they would make zero-length knots).
void clean_points(const SplineComponent& s, std::vector<math::Vec3>& out) {
    out.clear();
    for (const math::Vec3& p : s.points) {
        if (!finite(p)) continue;
        if (!out.empty() && math::length(p - out.back()) <= 1e-6f) continue;
        out.push_back(p);
    }
    if (s.closed && out.size() > 1 && math::length(out.front() - out.back()) <= 1e-6f) out.pop_back();
}

std::size_t segments_of(std::size_t n, bool closed) noexcept {
    if (n < 2) return 0;
    if (closed && n >= 3) return n;
    return n - 1;
}

// Centripetal Catmull-Rom (Barry-Goldman pyramid) between p1 and p2 at fraction f.
math::Vec3 catmull_rom(math::Vec3 p0, math::Vec3 p1, math::Vec3 p2, math::Vec3 p3, float f) noexcept {
    const auto knot = [](math::Vec3 a, math::Vec3 b) { return std::max(std::sqrt(math::length(b - a)), 1e-4f); };
    const float t0 = 0, t1 = t0 + knot(p0, p1), t2 = t1 + knot(p1, p2), t3 = t2 + knot(p2, p3);
    const float t = t1 + (t2 - t1) * f;
    const math::Vec3 a1 = p0 * ((t1 - t) / (t1 - t0)) + p1 * ((t - t0) / (t1 - t0));
    const math::Vec3 a2 = p1 * ((t2 - t) / (t2 - t1)) + p2 * ((t - t1) / (t2 - t1));
    const math::Vec3 a3 = p2 * ((t3 - t) / (t3 - t2)) + p3 * ((t - t2) / (t3 - t2));
    const math::Vec3 b1 = a1 * ((t2 - t) / (t2 - t0)) + a2 * ((t - t0) / (t2 - t0));
    const math::Vec3 b2 = a2 * ((t3 - t) / (t3 - t1)) + a3 * ((t - t1) / (t3 - t1));
    return b1 * ((t2 - t) / (t2 - t1)) + b2 * ((t - t1) / (t2 - t1));
}

math::Vec3 point_on(const std::vector<math::Vec3>& pts, bool closed, SplineType type, float u) {
    const std::size_t n = pts.size();
    if (n == 0) return {};
    if (n == 1) return pts[0];
    const bool loop = closed && n >= 3;
    const std::size_t segs = segments_of(n, closed);
    if (!std::isfinite(u)) u = 0;
    u = std::clamp(u, 0.0f, static_cast<float>(segs));
    std::size_t i = std::min(static_cast<std::size_t>(u), segs - 1);
    const float f = u - static_cast<float>(i);
    const auto at = [&](std::ptrdiff_t k) -> math::Vec3 {
        const auto sn = static_cast<std::ptrdiff_t>(n);
        if (loop) return pts[static_cast<std::size_t>(((k % sn) + sn) % sn)];
        if (k < 0) return pts[0] * 2.0f - pts[1];                    // reflected start
        if (k >= sn) return pts[n - 1] * 2.0f - pts[n - 2];          // reflected end
        return pts[static_cast<std::size_t>(k)];
    };
    const auto k = static_cast<std::ptrdiff_t>(i);
    const math::Vec3 p1 = at(k), p2 = at(k + 1);
    if (type == SplineType::Linear) return p1 + (p2 - p1) * f;
    return catmull_rom(at(k - 1), p1, p2, at(k + 2), f);
}

math::Vec3 any_perpendicular(math::Vec3 t) noexcept {
    const math::Vec3 a = std::abs(t.y) < 0.9f ? math::Vec3{0, 1, 0} : math::Vec3{1, 0, 0};
    return math::normalize(math::cross(a, t));
}

void frame(SplineSample& s, math::Vec3 up) noexcept {
    math::Vec3 right = math::cross(s.tangent, up);
    if (math::length(right) < 1e-4f) right = any_perpendicular(s.tangent);
    s.right = math::normalize(right);
    s.up = math::normalize(math::cross(s.right, s.tangent));
}

} // namespace

std::size_t spline_segments(const SplineComponent& spline) noexcept {
    std::vector<math::Vec3> pts;
    clean_points(spline, pts);
    return segments_of(pts.size(), spline.closed);
}

math::Vec3 spline_point(const SplineComponent& spline, float u) {
    std::vector<math::Vec3> pts;
    clean_points(spline, pts);
    return point_on(pts, spline.closed, spline.type, u);
}

SplinePath build_spline_path(const SplineComponent& spline, const math::Mat4& world, int samples_per_segment) {
    SplinePath path;
    std::vector<math::Vec3> pts;
    clean_points(spline, pts);
    const std::size_t segs = segments_of(pts.size(), spline.closed);
    path.closed = spline.closed && pts.size() >= 3;
    path.linear = spline.type == SplineType::Linear;
    math::Vec3 up = finite(spline.up) && math::length(spline.up) > 1e-6f ? spline.up : math::Vec3{0, 1, 0};
    up = world.transform_vector(up);
    path.up = finite(up) && math::length(up) > 1e-6f ? math::normalize(up) : math::Vec3{0, 1, 0};
    if (segs == 0) return path;
    const int per = spline.type == SplineType::Linear ? 1 : std::clamp(samples_per_segment, 1, 256);
    const std::size_t count = segs * static_cast<std::size_t>(per) + 1;
    path.points.reserve(count);
    for (std::size_t j = 0; j < count; ++j) {
        const float u = static_cast<float>(j) / static_cast<float>(per);
        const math::Vec3 w = world.transform_point(point_on(pts, spline.closed, spline.type, u));
        if (!finite(w)) continue;
        if (!path.points.empty() && math::length(w - path.points.back()) <= 1e-7f) continue;
        path.points.push_back(w);
    }
    if (path.points.size() < 2) {
        path.points.clear();
        return path;
    }
    path.along.resize(path.points.size(), 0.0f);
    for (std::size_t j = 1; j < path.points.size(); ++j)
        path.along[j] = path.along[j - 1] + math::length(path.points[j] - path.points[j - 1]);
    // Tangents: central differences (wrapping round a closed path), one-sided at open ends.
    const std::size_t m = path.points.size();
    path.tangents.resize(m);
    for (std::size_t j = 0; j < m; ++j) {
        math::Vec3 a = path.points[j], b = path.points[j];
        if (j > 0) a = path.points[j - 1];
        else if (path.closed) a = path.points[m - 2]; // the last point repeats the first
        if (j + 1 < m) b = path.points[j + 1];
        else if (path.closed) b = path.points[1];
        const math::Vec3 d = b - a;
        path.tangents[j] = math::length(d) > 1e-9f ? math::normalize(d) : math::Vec3{0, 0, -1};
    }
    // Linear splines keep their corners: use the segment direction on each side instead.
    if (spline.type == SplineType::Linear)
        for (std::size_t j = 0; j + 1 < m; ++j) path.tangents[j] = math::normalize(path.points[j + 1] - path.points[j]);
    if (spline.type == SplineType::Linear && m >= 2) path.tangents[m - 1] = math::normalize(path.points[m - 1] - path.points[m - 2]);
    return path;
}

SplineSample sample_spline(const SplinePath& path, float distance) {
    SplineSample s;
    if (path.points.empty()) return s;
    if (path.points.size() == 1) {
        s.position = path.points[0];
        frame(s, path.up);
        return s;
    }
    const float len = path.length();
    if (!std::isfinite(distance)) distance = 0;
    if (path.closed && len > 0) {
        distance = std::fmod(distance, len);
        if (distance < 0) distance += len;
    } else {
        distance = std::clamp(distance, 0.0f, len);
    }
    s.distance = distance;
    auto it = std::upper_bound(path.along.begin(), path.along.end(), distance);
    std::size_t hi = static_cast<std::size_t>(it - path.along.begin());
    hi = std::clamp<std::size_t>(hi, 1, path.points.size() - 1);
    const std::size_t lo = hi - 1;
    const float span = path.along[hi] - path.along[lo];
    const float f = span > 0 ? std::clamp((distance - path.along[lo]) / span, 0.0f, 1.0f) : 0.0f;
    s.position = path.points[lo] + (path.points[hi] - path.points[lo]) * f;
    math::Vec3 t = path.linear ? path.points[hi] - path.points[lo] : path.tangents[lo] + (path.tangents[hi] - path.tangents[lo]) * f;
    if (math::length(t) < 1e-6f) t = path.points[hi] - path.points[lo];
    s.tangent = math::length(t) > 1e-9f ? math::normalize(t) : math::Vec3{0, 0, -1};
    frame(s, path.up);
    return s;
}

SplineSample closest_on_spline(const SplinePath& path, math::Vec3 point) {
    if (path.points.size() < 2) return sample_spline(path, 0);
    float best_d2 = INFINITY, best_along = 0;
    for (std::size_t j = 0; j + 1 < path.points.size(); ++j) {
        const math::Vec3 a = path.points[j], ab = path.points[j + 1] - a;
        const float l2 = math::dot(ab, ab);
        const float f = l2 > 0 ? std::clamp(math::dot(point - a, ab) / l2, 0.0f, 1.0f) : 0.0f;
        const math::Vec3 q = a + ab * f;
        const float d2 = math::dot(point - q, point - q);
        if (d2 < best_d2) {
            best_d2 = d2;
            best_along = path.along[j] + (path.along[j + 1] - path.along[j]) * f;
        }
    }
    return sample_spline(path, best_along);
}

math::Quat spline_rotation(math::Vec3 tangent, math::Vec3 up) noexcept {
    if (!finite(tangent) || math::length(tangent) < 1e-9f) return {};
    SplineSample s;
    s.tangent = math::normalize(tangent);
    frame(s, finite(up) && math::length(up) > 1e-9f ? math::normalize(up) : math::Vec3{0, 1, 0});
    // Columns: X = right, Y = up, Z = -tangent (the entity looks down -Z).
    const math::Vec3 x = s.right, y = s.up, z = s.tangent * -1.0f;
    const float tr = x.x + y.y + z.z;
    math::Quat q;
    if (tr > 0) {
        const float k = std::sqrt(tr + 1.0f) * 2.0f;
        q = {(y.z - z.y) / k, (z.x - x.z) / k, (x.y - y.x) / k, 0.25f * k};
    } else if (x.x > y.y && x.x > z.z) {
        const float k = std::sqrt(1.0f + x.x - y.y - z.z) * 2.0f;
        q = {0.25f * k, (y.x + x.y) / k, (z.x + x.z) / k, (y.z - z.y) / k};
    } else if (y.y > z.z) {
        const float k = std::sqrt(1.0f + y.y - x.x - z.z) * 2.0f;
        q = {(y.x + x.y) / k, 0.25f * k, (z.y + y.z) / k, (z.x - x.z) / k};
    } else {
        const float k = std::sqrt(1.0f + z.z - x.x - y.y) * 2.0f;
        q = {(z.x + x.z) / k, (z.y + y.z) / k, 0.25f * k, (x.y - y.x) / k};
    }
    return math::normalize(q);
}


// ---- swept meshes and scatter (ADR-0597) ----
namespace {

// Tags (runtime only): an entity whose ProceduralMesh came from its SplineMesh, and the copies
// a SplineScatter made.
struct SplineMeshOutput {};
struct SplineScatterCopy {};

struct Fnv {
    std::uint64_t h{1469598103934665603ull};
    void bytes(const void* p, std::size_t n) {
        const auto* b = static_cast<const unsigned char*>(p);
        for (std::size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
    }
    template <class T> void add(const T& v) { bytes(&v, sizeof(T)); }
    void str(const std::string& v) { add(v.size()); bytes(v.data(), v.size()); }
};

void hash_spline(Fnv& f, const SplineComponent& s) {
    f.add(s.points.size());
    for (const math::Vec3& p : s.points) f.add(p);
    f.add(s.closed);
    f.add(s.type);
    f.add(s.up);
}

std::uint64_t fingerprint(const SplineComponent& s, const SplineMeshComponent& m) {
    Fnv f;
    hash_spline(f, s);
    f.add(m.profile);
    f.add(m.width);
    f.add(m.height);
    f.add(m.radius);
    f.add(m.sides);
    f.add(m.segment_length);
    f.add(m.uv_length);
    f.add(m.offset_up);
    f.add(m.caps);
    return f.h | 1; // never 0 (0 = not built)
}

std::uint64_t fingerprint(const SplineComponent& s, const SplineScatterComponent& c) {
    Fnv f;
    hash_spline(f, s);
    f.add(c.mesh_asset);
    f.add(c.mesh_index);
    f.str(c.primitive);
    f.add(c.material_asset);
    f.add(c.base_color);
    f.add(c.spacing);
    f.add(c.start);
    f.add(c.offset);
    f.add(c.scale);
    f.add(c.yaw);
    f.add(c.align);
    f.add(c.jitter);
    f.add(c.scale_jitter);
    f.add(c.seed);
    f.add(c.max_count);
    f.add(c.cast_shadows);
    return f.h | 1;
}

struct Ring {
    math::Vec3 pos, tangent, right, up;
    float distance{0};
    float miter{1};
};

// Frames along the curve in entity space: every corner of a Linear spline (mitred), or evenly
// spaced rings no more than `step` apart on smooth curves.
std::vector<Ring> rings_of(const SplineComponent& spline, float step, std::size_t max_rings) {
    std::vector<Ring> rings;
    const SplinePath path = build_spline_path(spline, math::Mat4::identity());
    if (path.empty() || path.length() <= 0) return rings;
    const auto make = [&](math::Vec3 pos, math::Vec3 t, float d, float miter) {
        SplineSample sm;
        sm.tangent = math::normalize(t);
        frame(sm, path.up);
        rings.push_back({pos, sm.tangent, sm.right, sm.up, d, miter});
    };
    if (spline.type == SplineType::Linear) {
        const std::size_t m = path.points.size();
        for (std::size_t j = 0; j < m; ++j) {
            const bool first = j == 0, last = j + 1 == m;
            math::Vec3 in{}, out{};
            if (!first) in = math::normalize(path.points[j] - path.points[j - 1]);
            else if (path.closed) in = math::normalize(path.points[m - 1] - path.points[m - 2]);
            if (!last) out = math::normalize(path.points[j + 1] - path.points[j]);
            else if (path.closed) out = math::normalize(path.points[1] - path.points[0]);
            math::Vec3 t = in + out;
            if (math::length(t) < 1e-4f) t = math::length(out) > 0 ? out : in;
            t = math::normalize(t);
            float miter = 1;
            if (math::length(in) > 0 && math::length(out) > 0) miter = 1.0f / std::max(0.25f, math::dot(t, out));
            make(path.points[j], t, path.along[j], miter);
        }
    } else {
        const float len = path.length();
        const float st = std::isfinite(step) && step > 0.01f ? step : 0.5f;
        std::size_t n = static_cast<std::size_t>(std::ceil(len / st));
        n = std::clamp<std::size_t>(n, 1, std::max<std::size_t>(1, max_rings - 1));
        for (std::size_t i = 0; i <= n; ++i) {
            const float d = len * static_cast<float>(i) / static_cast<float>(n);
            const SplineSample sm = sample_spline(path, i == n && path.closed ? 0.0f : d);
            make(sm.position, sm.tangent, d, 1.0f);
        }
    }
    return rings;
}

struct ProfileVertex {
    math::Vec2 p, n;
    float u{0};
};
using ProfileEdge = std::array<ProfileVertex, 2>;

std::vector<ProfileEdge> profile_of(const SplineMeshComponent& m) {
    std::vector<ProfileEdge> edges;
    const float lift = std::isfinite(m.offset_up) ? m.offset_up : 0.0f;
    const auto poly = [&](std::initializer_list<math::Vec2> pts, std::initializer_list<math::Vec2> normals) {
        std::vector<math::Vec2> p(pts), n(normals);
        float perimeter = 0;
        for (std::size_t i = 0; i < p.size(); ++i) perimeter += math::length(p[(i + 1) % p.size()] - p[i]);
        float u = 0;
        for (std::size_t i = 0; i < p.size(); ++i) {
            const math::Vec2 a = p[i], b = p[(i + 1) % p.size()];
            const float du = math::length(b - a) / std::max(perimeter, 1e-6f);
            edges.push_back({ProfileVertex{{a.x, a.y + lift}, n[i], u}, ProfileVertex{{b.x, b.y + lift}, n[i], u + du}});
            u += du;
        }
    };
    const float w = std::isfinite(m.width) ? std::max(0.0f, m.width) : 0.0f;
    const float h = std::isfinite(m.height) ? std::max(0.0f, m.height) : 0.0f;
    switch (m.profile) {
    case SplineProfile::Flat:
        if (w > 0) edges.push_back({ProfileVertex{{-w / 2, lift}, {0, 1}, 0}, ProfileVertex{{w / 2, lift}, {0, 1}, 1}});
        break;
    case SplineProfile::Box:
        if (w > 0 && h > 0) poly({{-w / 2, 0}, {w / 2, 0}, {w / 2, -h}, {-w / 2, -h}}, {{0, 1}, {1, 0}, {0, -1}, {-1, 0}});
        break;
    case SplineProfile::Wall:
        if (w > 0 && h > 0) poly({{w / 2, 0}, {w / 2, h}, {-w / 2, h}, {-w / 2, 0}}, {{1, 0}, {0, 1}, {-1, 0}, {0, -1}});
        break;
    case SplineProfile::Tube: {
        const float r = std::isfinite(m.radius) ? std::max(0.0f, m.radius) : 0.0f;
        const int sides = std::clamp(m.sides, 3, 64);
        if (r <= 0) break;
        for (int i = 0; i < sides; ++i) {
            const float a0 = 2 * 3.14159265f * static_cast<float>(i) / static_cast<float>(sides);
            const float a1 = 2 * 3.14159265f * static_cast<float>(i + 1) / static_cast<float>(sides);
            const math::Vec2 n0{std::cos(a0), std::sin(a0)}, n1{std::cos(a1), std::sin(a1)};
            edges.push_back({ProfileVertex{{n0.x * r, n0.y * r + lift}, n0, static_cast<float>(i) / static_cast<float>(sides)},
                             ProfileVertex{{n1.x * r, n1.y * r + lift}, n1, static_cast<float>(i + 1) / static_cast<float>(sides)}});
        }
        break;
    }
    }
    return edges;
}

// Appends triangle (a, b, c) wound so its face points along `want`.
void triangle(std::vector<std::uint32_t>& idx, const std::vector<math::Vec3>& pos, std::uint32_t a, std::uint32_t b,
              std::uint32_t c, math::Vec3 want) {
    const math::Vec3 n = math::cross(pos[b] - pos[a], pos[c] - pos[a]);
    if (math::dot(n, want) < 0) std::swap(b, c);
    idx.insert(idx.end(), {a, b, c});
}

float unit_random(std::uint32_t seed, std::uint32_t i, std::uint32_t salt) {
    std::uint32_t x = seed * 0x9E3779B1u ^ (i + 0x7F4A7C15u) * 0x85EBCA77u ^ salt * 0xC2B2AE3Du;
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return static_cast<float>(x >> 8) / static_cast<float>(1u << 24); // [0, 1)
}

} // namespace

Result<scene::ProceduralMesh> build_spline_mesh(const SplineComponent& spline, const SplineMeshComponent& m) {
    const std::vector<ProfileEdge> profile = profile_of(m);
    if (profile.empty()) return Error{ErrorCode::InvalidArgument, "spline mesh: the profile has no size"};
    constexpr std::size_t kMaxVertices = 1u << 20;
    const std::size_t per_ring = profile.size() * 2;
    const std::vector<Ring> rings = rings_of(spline, m.segment_length, std::max<std::size_t>(2, kMaxVertices / per_ring));
    if (rings.size() < 2) return Error{ErrorCode::InvalidArgument, "spline mesh: the spline needs two or more points"};
    scene::ProceduralMesh out;
    const float uv_len = std::isfinite(m.uv_length) && m.uv_length > 0.01f ? m.uv_length : 1.0f;
    out.positions.reserve(rings.size() * per_ring);
    for (const Ring& r : rings)
        for (const ProfileEdge& e : profile)
            for (const ProfileVertex& v : e) {
                out.positions.push_back(r.pos + r.right * (v.p.x * r.miter) + r.up * v.p.y);
                out.normals.push_back(math::normalize(r.right * v.n.x + r.up * v.n.y));
                out.uvs.push_back({v.u, r.distance / uv_len});
            }
    for (std::size_t k = 0; k + 1 < rings.size(); ++k)
        for (std::size_t e = 0; e < profile.size(); ++e) {
            const auto a0 = static_cast<std::uint32_t>(k * per_ring + e * 2), b0 = a0 + 1;
            const auto a1 = static_cast<std::uint32_t>((k + 1) * per_ring + e * 2), b1 = a1 + 1;
            const math::Vec3 want = out.normals[a0] + out.normals[b0] + out.normals[a1] + out.normals[b1];
            triangle(out.indices, out.positions, a0, b0, b1, want);
            triangle(out.indices, out.positions, a0, b1, a1, want);
        }
    const bool open = !(spline.closed && spline_segments(spline) >= 3);
    if (open && m.caps && m.profile != SplineProfile::Flat) {
        for (const bool end : {false, true}) {
            const Ring& r = end ? rings.back() : rings.front();
            const math::Vec3 n = end ? r.tangent : r.tangent * -1.0f;
            math::Vec2 c{0, 0};
            for (const ProfileEdge& e : profile) c = c + e[0].p;
            c = c * (1.0f / static_cast<float>(profile.size()));
            const auto at = [&](math::Vec2 p) { return r.pos + r.right * (p.x * r.miter) + r.up * p.y; };
            const auto centre = static_cast<std::uint32_t>(out.positions.size());
            out.positions.push_back(at(c));
            out.normals.push_back(n);
            out.uvs.push_back({c.x, c.y});
            for (const ProfileEdge& e : profile) {
                const auto i = static_cast<std::uint32_t>(out.positions.size());
                for (const ProfileVertex& v : e) {
                    out.positions.push_back(at(v.p));
                    out.normals.push_back(n);
                    out.uvs.push_back({v.p.x, v.p.y});
                }
                triangle(out.indices, out.positions, centre, i, i + 1, n);
            }
        }
    }
    return out;
}

std::vector<SplineInstance> spline_scatter_points(const SplineComponent& spline, const SplineScatterComponent& c) {
    std::vector<SplineInstance> out;
    const SplinePath path = build_spline_path(spline, math::Mat4::identity());
    if (path.empty() || path.length() <= 0) return out;
    const float len = path.length();
    const float spacing = std::isfinite(c.spacing) ? std::max(c.spacing, 0.05f) : 1.0f;
    const float start = std::isfinite(c.start) ? std::clamp(c.start, 0.0f, len) : 0.0f;
    std::size_t n = static_cast<std::size_t>(std::floor((len - start) / spacing + 1e-4f)) + 1;
    if (path.closed && n > 1 && start + static_cast<float>(n - 1) * spacing >= len - 1e-3f) --n; // no copy on the seam twice
    n = std::min<std::size_t>(n, std::min<std::uint32_t>(c.max_count, 100000));
    const auto fin = [](math::Vec3 v, math::Vec3 d) { return finite(v) ? v : d; };
    const math::Vec3 offset = fin(c.offset, {}), scale = fin(c.scale, {1, 1, 1});
    const float yaw = std::isfinite(c.yaw) ? c.yaw : 0.0f;
    const float jitter = std::isfinite(c.jitter) ? std::max(0.0f, c.jitter) : 0.0f;
    const float sj = std::isfinite(c.scale_jitter) ? std::clamp(c.scale_jitter, 0.0f, 0.95f) : 0.0f;
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto ui = static_cast<std::uint32_t>(i);
        const SplineSample sm = sample_spline(path, start + static_cast<float>(i) * spacing);
        const float jx = jitter > 0 ? (unit_random(c.seed, ui, 1) * 2 - 1) * jitter : 0.0f;
        const float jz = jitter > 0 ? (unit_random(c.seed, ui, 2) * 2 - 1) * jitter : 0.0f;
        SplineInstance inst;
        inst.position = sm.position + sm.right * (offset.x + jx) + sm.up * offset.y - sm.tangent * (offset.z + jz);
        const math::Quat turn = math::Quat::axis_angle({0, 1, 0}, yaw * 3.14159265f / 180.0f);
        inst.rotation = c.align ? math::normalize(spline_rotation(sm.tangent, sm.up) * turn) : turn;
        const float k = sj > 0 ? 1.0f + (unit_random(c.seed, ui, 3) * 2 - 1) * sj : 1.0f;
        inst.scale = scale * k;
        out.push_back(inst);
    }
    return out;
}

std::uint32_t build_spline_geometry(scene::Scene& scene) {
    auto& w = scene.world();
    std::uint32_t built = 0;
    // Output whose source component is gone.
    if (w.count<SplineMeshOutput>() > 0) {
        std::vector<scene::Entity> orphans;
        w.each<SplineMeshOutput>([&](scene::Entity e, const SplineMeshOutput&) {
            if (!w.has<SplineMeshComponent>(e) || !w.has<SplineComponent>(e)) orphans.push_back(e);
        });
        for (const scene::Entity e : orphans) {
            w.remove<SplineMeshOutput>(e);
            if (w.has<scene::ProceduralMeshComponent>(e)) w.remove<scene::ProceduralMeshComponent>(e);
        }
    }
    if (w.count<SplineScatterCopy>() > 0) {
        std::vector<scene::Entity> orphans;
        w.each<SplineScatterCopy>([&](scene::Entity e, const SplineScatterCopy&) {
            const scene::Entity p = scene.parent(e);
            if (p.is_null() || !w.alive(p) || !w.has<SplineScatterComponent>(p) || !w.has<SplineComponent>(p)) orphans.push_back(e);
        });
        for (const scene::Entity e : orphans) scene.destroy(e);
    }
    if (w.count<SplineMeshComponent>() > 0) {
        std::vector<std::pair<scene::Entity, std::uint64_t>> stale;
        w.each<SplineMeshComponent, SplineComponent>([&](scene::Entity e, const SplineMeshComponent& m, const SplineComponent& sc) {
            const std::uint64_t fp = fingerprint(sc, m);
            if (m.built != fp) stale.emplace_back(e, fp);
        });
        for (const auto& [e, fp] : stale) {
            auto mesh = build_spline_mesh(*w.get<SplineComponent>(e), *w.get<SplineMeshComponent>(e));
            std::shared_ptr<const scene::ProceduralMesh> published;
            if (mesh) {
                if (auto p = scene::publish_mesh(std::move(*mesh))) published = std::move(*p);
            }
            if (published) {
                if (auto* pm = w.get<scene::ProceduralMeshComponent>(e)) pm->mesh = std::move(published);
                else w.add<scene::ProceduralMeshComponent>(e).mesh = std::move(published);
                if (!w.has<SplineMeshOutput>(e)) w.add<SplineMeshOutput>(e);
                if (!w.has<scene::MeshRendererComponent>(e)) w.add<scene::MeshRendererComponent>(e); // so it draws
            } else if (w.has<SplineMeshOutput>(e)) {
                w.remove<SplineMeshOutput>(e);
                if (w.has<scene::ProceduralMeshComponent>(e)) w.remove<scene::ProceduralMeshComponent>(e);
            }
            w.get<SplineMeshComponent>(e)->built = fp;
            ++built;
        }
    }
    if (w.count<SplineScatterComponent>() > 0) {
        std::vector<std::pair<scene::Entity, std::uint64_t>> stale;
        w.each<SplineScatterComponent, SplineComponent>([&](scene::Entity e, const SplineScatterComponent& c, const SplineComponent& sc) {
            const std::uint64_t fp = fingerprint(sc, c);
            if (c.built != fp) stale.emplace_back(e, fp);
        });
        for (const auto& [owner, fp] : stale) {
            for (const scene::Entity child : scene.children(owner))
                if (w.has<SplineScatterCopy>(child)) scene.destroy(child);
            const SplineScatterComponent c = *w.get<SplineScatterComponent>(owner); // copy: creating entities moves components
            const std::vector<SplineInstance> points = spline_scatter_points(*w.get<SplineComponent>(owner), c);
            for (std::size_t i = 0; i < points.size(); ++i) {
                const scene::Entity e = scene.create("Spline Copy " + std::to_string(i + 1), owner);
                w.add<scene::TransientComponent>(e);
                w.add<SplineScatterCopy>(e);
                auto* tr = w.get<scene::Transform>(e);
                tr->position = points[i].position;
                tr->rotation = points[i].rotation;
                tr->scale = points[i].scale;
                auto& mr = w.add<scene::MeshRendererComponent>(e);
                mr.mesh_asset = c.mesh_asset;
                mr.mesh_index = c.mesh_index;
                mr.primitive = c.mesh_asset.is_nil() ? c.primitive : std::string{};
                mr.material_asset = c.material_asset;
                mr.base_color = c.base_color;
                mr.cast_shadows = c.cast_shadows;
            }
            w.get<SplineScatterComponent>(owner)->built = fp;
            ++built;
        }
    }
    return built;
}

void update_spline_followers(scene::Scene& scene, float dt) {
    GAMUT_PROFILE_SCOPE("gameplay.spline_follow");
    auto& w = scene.world();
    if (w.count<SplineFollowerComponent>() == 0) return;
    if (game_paused(scene)) return;
    std::unordered_map<std::uint32_t, SplinePath> paths; // per spline entity, this frame
    w.each<SplineFollowerComponent>([&](scene::Entity e, SplineFollowerComponent& f) {
        if (f.spline.is_nil()) return;
        const scene::Entity se = scene.find(f.spline);
        if (se == scene::kNullEntity || se == e || !w.alive(se)) return;
        const SplineComponent* sc = w.get<SplineComponent>(se);
        if (!sc) return;
        const LodTick lt = simulation_lod_tick(w.get<SimulationLodComponent>(e), dt);
        if (!lt.due) return;
        auto [it, fresh] = paths.try_emplace(se.index);
        if (fresh) it->second = build_spline_path(*sc, scene.world_matrix(se));
        const SplinePath& path = it->second;
        if (path.empty()) return;
        const float len = path.length();
        if (!std::isfinite(f.distance)) f.distance = 0;
        if (f.playing && std::isfinite(f.speed) && f.speed != 0 && len > 0) {
            float d = f.distance + f.speed * f.direction * lt.dt;
            switch (f.mode) {
            case SplineFollowMode::Clamp:
                f.finished = d <= 0 || d >= len;
                d = std::clamp(d, 0.0f, len);
                break;
            case SplineFollowMode::Loop:
                d = std::fmod(d, len);
                if (d < 0) d += len;
                break;
            case SplineFollowMode::PingPong: {
                // Reflect off either end as often as the step needs.
                for (int guard = 0; guard < 64 && (d < 0 || d > len); ++guard) {
                    if (d > len) d = 2 * len - d;
                    else d = -d;
                    f.direction = -f.direction;
                }
                d = std::clamp(d, 0.0f, len);
                break;
            }
            }
            f.distance = d;
        }
        const SplineSample s = sample_spline(path, f.distance);
        const math::Vec3 pos = s.position + s.right * f.offset.x + s.up * f.offset.y - s.tangent * f.offset.z;
        // The facing follows the direction of travel (PingPong turns round on the way back).
        const bool backwards = (f.speed * f.direction) < 0;
        const math::Quat rot = spline_rotation(backwards ? s.tangent * -1.0f : s.tangent, s.up);
        scene::Transform* tr = w.get<scene::Transform>(e);
        if (!tr) return;
        const auto* h = w.get<scene::Hierarchy>(e);
        if (h && h->parent != scene::kNullEntity && w.alive(h->parent)) {
            const math::Mat4 pm = scene.world_matrix(h->parent);
            tr->position = math::inverse(pm).transform_point(pos);
            if (f.align) {
                math::Vec3 pt, ps;
                math::Quat pr;
                math::decompose(pm, pt, pr, ps);
                tr->rotation = math::normalize(pr.conjugate() * rot);
            }
        } else {
            tr->position = pos;
            if (f.align) tr->rotation = rot;
        }
    });
}

void register_spline_components() {
    static std::once_flag once;
    std::call_once(once, [] {
        using S = SplineComponent;
        scene::Schema<S>("Spline", "Gameplay")
            .field(&S::points, "points", {.speed = 0.05f, .tooltip = "Control points the curve passes through, in entity space"})
            .field(&S::closed, "closed", {.tooltip = "Join the last point back to the first (three or more points)"})
            .enumeration(&S::type, "type", {"catmull_rom", "linear"},
                         {.tooltip = "Catmull-Rom: smooth curve through every point; Linear: straight lines"})
            .field(&S::up, "up", {.speed = 0.01f, .tooltip = "Up direction followers keep while they face along the curve"})
            .commit();
        using M = SplineMeshComponent;
        scene::Schema<M>("SplineMesh", "Gameplay")
            .enumeration(&M::profile, "profile", {"flat", "box", "wall", "tube"},
                         {.tooltip = "Flat: a road or river surface; Box: a slab with sides; Wall: a wall or fence panel; Tube: a pipe, cable or rail"})
            .field(&M::width, "width", {.min = 0, .max = 1000, .speed = 0.05f, .tooltip = "Flat and Box: width across the curve; Wall: thickness (m)"})
            .field(&M::height, "height", {.min = 0, .max = 1000, .speed = 0.02f, .tooltip = "Box: thickness below the surface; Wall: height (m)"})
            .field(&M::radius, "radius", {.min = 0, .max = 100, .speed = 0.01f, .tooltip = "Tube radius (m)"})
            .field(&M::sides, "sides", {.min = 3, .max = 64, .tooltip = "Tube: faces around the ring"})
            .field(&M::segment_length, "segment_length", {.min = 0.02f, .max = 100, .speed = 0.01f, .tooltip = "Metres between rings along smooth curves; smaller is smoother"})
            .field(&M::uv_length, "uv_length", {.min = 0.01f, .max = 1000, .speed = 0.05f, .tooltip = "Metres along the curve per texture repeat"})
            .field(&M::offset_up, "offset_up", {.min = -100, .max = 100, .speed = 0.01f, .tooltip = "Raises the shape above the curve (m)"})
            .field(&M::caps, "caps", {.tooltip = "Close the ends of an open spline"})
            .commit();
        using SC = SplineScatterComponent;
        scene::Schema<SC>("SplineScatter", "Gameplay")
            .field(&SC::mesh_asset, "mesh_asset", {.tooltip = "Model to place; empty = the primitive", .hint = "model"})
            .field(&SC::mesh_index, "mesh_index")
            .field(&SC::primitive, "primitive", {.tooltip = "cube, sphere, plane or cylinder when no model is set"})
            .field(&SC::material_asset, "material_asset", {.hint = "material"})
            .field(&SC::base_color, "base_color")
            .field(&SC::spacing, "spacing", {.min = 0.05f, .max = 10000, .speed = 0.05f, .tooltip = "Metres between copies"})
            .field(&SC::start, "start", {.min = 0, .max = 10000, .speed = 0.05f, .tooltip = "Metres along the curve before the first copy"})
            .field(&SC::offset, "offset", {.speed = 0.05f, .tooltip = "Offset in the curve's frame: x right, y up, z back"})
            .field(&SC::scale, "scale", {.speed = 0.01f})
            .field(&SC::yaw, "yaw", {.min = -360, .max = 360, .speed = 1, .tooltip = "Degrees each copy is turned about its up axis", .hint = "degrees"})
            .field(&SC::align, "align", {.tooltip = "Copies face along the curve"})
            .field(&SC::jitter, "jitter", {.min = 0, .max = 100, .speed = 0.01f, .tooltip = "Random shift along and across the curve (m)"})
            .field(&SC::scale_jitter, "scale_jitter", {.min = 0, .max = 0.95f, .speed = 0.01f, .tooltip = "Random size change (fraction)"})
            .field(&SC::seed, "seed")
            .field(&SC::max_count, "max_count", {.min = 0, .max = 100000})
            .field(&SC::cast_shadows, "cast_shadows")
            .commit();
        using F = SplineFollowerComponent;
        scene::Schema<F>("SplineFollower", "Gameplay")
            .field(&F::spline, "spline", {.tooltip = "Entity with the Spline to move along", .hint = "entity"})
            .field(&F::speed, "speed", {.min = -1000, .max = 1000, .speed = 0.05f, .tooltip = "Metres per second along the curve; negative runs backwards"})
            .field(&F::distance, "distance", {.min = 0, .max = 1e6f, .speed = 0.05f, .tooltip = "Metres from the start of the curve"})
            .enumeration(&F::mode, "mode", {"clamp", "loop", "ping_pong"},
                         {.tooltip = "At the end: stop, start again, or turn round"})
            .field(&F::playing, "playing")
            .field(&F::align, "align", {.tooltip = "Face along the curve (-Z forward)"})
            .field(&F::offset, "offset", {.speed = 0.05f, .tooltip = "Offset in the curve's frame: x right, y up, z backwards"})
            .commit();
    });
}

} // namespace gamut::gameplay
