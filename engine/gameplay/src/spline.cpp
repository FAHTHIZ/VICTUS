// SPDX-License-Identifier: Apache-2.0
// Splines and spline followers (ADR-0596).
#include "gamut/gameplay/spline.hpp"

#include "gamut/core/profiler.hpp"
#include "gamut/gameplay/gameplay.hpp"
#include "gamut/gameplay/sim_lod.hpp"
#include "gamut/scene/reflect.hpp"

#include <algorithm>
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
