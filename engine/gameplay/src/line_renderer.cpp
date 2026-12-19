// SPDX-License-Identifier: Apache-2.0
// Line renderer ribbons (ADR-0421).
#include "victus/gameplay/gameplay.hpp"

#include <cmath>

namespace victus::gameplay {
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

} // namespace victus::gameplay
