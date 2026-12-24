// SPDX-License-Identifier: Apache-2.0
// Line renderer ribbons (ADR-0421) and trail renderers (ADR-0970).
#include "gamut/gameplay/gameplay.hpp"
#include "gamut/core/profiler.hpp"

#include <cmath>

namespace gamut::gameplay {
namespace {

bool finite(math::Vec3 p) noexcept { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
float finite_or(float v, float fallback) noexcept { return std::isfinite(v) ? v : fallback; }

// The line's world-space points in order (loop closes it); non-finite points dropped.
void world_points(const LineRendererComponent& line, const math::Mat4& world, std::vector<math::Vec3>& pts) {
    pts.clear();
    for (const math::Vec3& p : line.points) {
        if (!finite(p)) continue;
        const math::Vec3 w = line.world_space ? p : world.transform_point(p);
        if (finite(w)) pts.push_back(w);
    }
    if (line.loop && pts.size() >= 3) pts.push_back(pts.front());
}

} // namespace

float line_length(const LineRendererComponent& line, const math::Mat4& world) {
    std::vector<math::Vec3> pts;
    world_points(line, world, pts);
    float len = 0;
    for (std::size_t i = 1; i < pts.size(); ++i) len += math::length(pts[i] - pts[i - 1]);
    return len;
}

std::size_t line_points(const LineRendererComponent& line, const math::Mat4& world, std::vector<LinePoint>& out,
                        math::Aabb& bounds) {
    if (!line.enabled) return 0;
    std::vector<math::Vec3> pts;
    world_points(line, world, pts);
    if (pts.size() < 2) return 0;
    const float w0 = std::max(0.0f, finite_or(line.width_start, 0)), w1 = std::max(0.0f, finite_or(line.width_end, 0));
    const float gain = std::max(0.0f, finite_or(line.intensity, 1));
    if ((w0 <= 0 && w1 <= 0) || gain <= 0 || (line.color_start.a <= 0 && line.color_end.a <= 0)) return 0;
    std::vector<float> along(pts.size(), 0.0f);
    for (std::size_t i = 1; i < pts.size(); ++i) along[i] = along[i - 1] + math::length(pts[i] - pts[i - 1]);
    const float total = along.back();
    const std::size_t first = out.size();
    for (std::size_t i = 0; i < pts.size(); ++i) {
        // By length, so unevenly spaced points still fade evenly; by index for a zero-length line.
        const float t = total > 0 ? along[i] / total : static_cast<float>(i) / static_cast<float>(pts.size() - 1);
        LinePoint p;
        p.position = pts[i];
        p.width = w0 + (w1 - w0) * t;
        const math::Color& a = line.color_start;
        const math::Color& b = line.color_end;
        p.color = {(a.r + (b.r - a.r) * t) * gain, (a.g + (b.g - a.g) * t) * gain, (a.b + (b.b - a.b) * t) * gain,
                   std::clamp(a.a + (b.a - a.a) * t, 0.0f, 1.0f)};
        p.v = t;
        out.push_back(p);
        const float h = p.width * 0.5f;
        bounds.min = math::min(bounds.min, p.position - math::Vec3{h, h, h});
        bounds.max = math::max(bounds.max, p.position + math::Vec3{h, h, h});
    }
    return out.size() - first;
}

void update_trails(scene::Scene& scene, float dt) {
    auto& w = scene.world();
    if (w.count<TrailRendererComponent>() == 0) return;
    GAMUT_PROFILE_SCOPE("gameplay.trails");
    const float step = std::isfinite(dt) ? std::max(dt, 0.0f) : 0.0f;
    w.each<TrailRendererComponent>([&](scene::Entity e, TrailRendererComponent& t) {
        t.clock += step;
        auto& s = t.samples;
        const double life = std::max(0.0f, finite_or(t.time, 0));
        // Drop expired points (oldest first), keeping one past the edge so the tail shrinks
        // smoothly instead of jumping a whole segment.
        std::size_t dead = 0;
        while (dead + 1 < s.size() && t.clock - s[dead + 1].born > life) ++dead;
        if (dead > 0) s.erase(s.begin(), s.begin() + static_cast<std::ptrdiff_t>(dead));
        if (s.size() == 1 && t.clock - s[0].born > life) s.clear();
        if (!t.enabled) {
            s.clear();
            return;
        }
        const math::Vec3 at = scene.world_matrix(e).transform_point({});
        if (!finite(at)) return;
        if (!s.empty()) {
            const float jump = math::length(at - s.back().position);
            const float teleport = std::max(0.0f, finite_or(t.teleport_distance, 0));
            if (teleport > 0 && jump > teleport) s.clear();
        }
        if (!t.emitting) return;
        const float spacing = std::max(0.0f, finite_or(t.min_vertex_distance, 0));
        if (s.empty() || math::length(at - s.back().position) >= std::max(spacing, 1e-4f)) {
            s.push_back({at, t.clock});
            const std::size_t cap = std::clamp<std::uint32_t>(t.max_points, 2, 4096);
            if (s.size() > cap) s.erase(s.begin(), s.begin() + static_cast<std::ptrdiff_t>(s.size() - cap));
        }
    });
}

std::size_t trail_points(const TrailRendererComponent& t, math::Vec3 head, std::vector<LinePoint>& out, math::Aabb& bounds) {
    if (!t.enabled || t.samples.empty()) return 0;
    const float life = std::max(0.0f, finite_or(t.time, 0));
    if (life <= 0) return 0;
    const float w0 = std::max(0.0f, finite_or(t.width_start, 0)), w1 = std::max(0.0f, finite_or(t.width_end, 0));
    const float gain = std::max(0.0f, finite_or(t.intensity, 1));
    if ((w0 <= 0 && w1 <= 0) || gain <= 0 || (t.color_start.a <= 0 && t.color_end.a <= 0)) return 0;
    const std::size_t first = out.size();
    const auto emit = [&](math::Vec3 p, float age) {
        const float k = std::clamp(age / life, 0.0f, 1.0f); // 0 at the head, 1 at the tail
        LinePoint lp;
        lp.position = p;
        lp.width = w0 + (w1 - w0) * k;
        const math::Color& a = t.color_start;
        const math::Color& b = t.color_end;
        lp.color = {(a.r + (b.r - a.r) * k) * gain, (a.g + (b.g - a.g) * k) * gain, (a.b + (b.b - a.b) * k) * gain,
                    std::clamp(a.a + (b.a - a.a) * k, 0.0f, 1.0f)};
        lp.v = 1.0f - k;
        out.push_back(lp);
        const float h = lp.width * 0.5f;
        bounds.min = math::min(bounds.min, p - math::Vec3{h, h, h});
        bounds.max = math::max(bounds.max, p + math::Vec3{h, h, h});
    };
    const auto& s = t.samples;
    for (std::size_t i = 0; i < s.size(); ++i) {
        float age = static_cast<float>(t.clock - s[i].born);
        math::Vec3 p = s[i].position;
        // The oldest point slides toward the next one as it expires, so the tail shortens smoothly.
        if (i == 0 && s.size() > 1 && age > life) {
            const float next_age = static_cast<float>(t.clock - s[1].born);
            const float span = age - next_age;
            const float f = span > 0 ? std::clamp((age - life) / span, 0.0f, 1.0f) : 1.0f;
            p = p + (s[1].position - p) * f;
            age = life;
        }
        emit(p, age);
    }
    const bool moving = finite(head) && math::length(head - s.back().position) > 1e-4f;
    if (moving && t.emitting) emit(head, 0.0f);
    const std::size_t n = out.size() - first;
    if (n < 2) {
        out.resize(first);
        return 0;
    }
    return n;
}

} // namespace gamut::gameplay
