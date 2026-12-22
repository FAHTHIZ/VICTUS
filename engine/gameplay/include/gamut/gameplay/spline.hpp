// SPDX-License-Identifier: Apache-2.0
// Splines (ADR-0596, audit T5), like Unity Splines and Godot Path3D: a curve through control
// points in entity space, and a follower that moves another entity along it at a speed. Roads,
// rivers, fences, rails, patrol routes and camera paths share one component; scripts and tools
// sample it by distance or find the closest point.
//
// Curves are centripetal Catmull-Rom (alpha 0.5): they pass through every point, never form
// cusps or self-loops within a segment, and need no tangent handles. Linear joins the points with
// straight lines. Open splines extend their end segments by reflection, so they start and end
// at the first and last point with a natural tangent.
#pragma once

#include "gamut/core/math.hpp"
#include "gamut/core/hash.hpp"
#include "gamut/scene/scene.hpp"

#include <cstdint>
#include <vector>

namespace gamut::gameplay {

enum class SplineType : std::uint8_t { CatmullRom, Linear };

// Serialized as "Spline".
struct SplineComponent {
    std::vector<math::Vec3> points{{0, 0, 0}, {0, 0, -5}, {5, 0, -10}}; // entity space
    bool closed{false};      // joins the last point back to the first (three or more points)
    SplineType type{SplineType::CatmullRom};
    math::Vec3 up{0, 1, 0};  // reference up for follower orientation, in entity space
};

enum class SplineFollowMode : std::uint8_t { Clamp, Loop, PingPong };

// Moves its entity along the spline on `spline` (an entity with a Spline component). Serialized
// as "SplineFollower". `distance` is metres along the curve and is advanced by `speed` per
// second while `playing`; Clamp stops at the ends, Loop wraps (closed splines run on, open
// ones jump back to the start), PingPong turns round. `offset` is in the curve's frame: x to the
// right, y up, z backwards, so a lane or a rider's height stays put around corners. With
// `align`, the entity faces along the curve (-Z forward, the engine's convention).
struct SplineFollowerComponent {
    Uuid spline;
    float speed{2.0f};       // metres per second; negative runs backwards
    float distance{0.0f};
    SplineFollowMode mode{SplineFollowMode::Loop};
    bool playing{true};
    bool align{true};
    math::Vec3 offset{0, 0, 0};
    // Runtime state (not serialized).
    float direction{1.0f};   // PingPong: -1 on the way back
    bool finished{false};    // Clamp: reached an end this run
};

// Number of curve segments: points - 1 when open, points when closed (0 for fewer than two
// points, or three when closed).
[[nodiscard]] std::size_t spline_segments(const SplineComponent& spline) noexcept;
// Point on the curve in entity space at parameter `u` in [0, segments] (segment index plus the
// fraction within it). Non-finite control points are skipped.
[[nodiscard]] math::Vec3 spline_point(const SplineComponent& spline, float u);

// A world-space polyline of the curve with cumulative lengths, for sampling by distance.
struct SplinePath {
    std::vector<math::Vec3> points;   // world space
    std::vector<math::Vec3> tangents; // unit, per point (central differences)
    std::vector<float> along;         // metres from the start, per point
    math::Vec3 up{0, 1, 0};           // world reference up
    bool closed{false};
    bool linear{false};               // corners: the tangent is the segment's direction
    [[nodiscard]] float length() const noexcept { return along.empty() ? 0.0f : along.back(); }
    [[nodiscard]] bool empty() const noexcept { return points.size() < 2; }
};
// Flattens the curve with `samples_per_segment` (1..256) points per segment, transformed by
// `world` (the spline entity's world matrix).
[[nodiscard]] SplinePath build_spline_path(const SplineComponent& spline, const math::Mat4& world,
                                           int samples_per_segment = 24);

struct SplineSample {
    math::Vec3 position;
    math::Vec3 tangent{0, 0, -1}; // unit direction of travel
    math::Vec3 right{1, 0, 0};    // unit, perpendicular to tangent and the path's up
    math::Vec3 up{0, 1, 0};       // unit, perpendicular to tangent and right
    float distance{0};            // metres along the path (wrapped or clamped)
};
// The path at `distance` metres from the start: wrapped for closed paths, clamped for open ones.
[[nodiscard]] SplineSample sample_spline(const SplinePath& path, float distance);
// The point of the path closest to `point` (world space).
[[nodiscard]] SplineSample closest_on_spline(const SplinePath& path, math::Vec3 point);
// Rotation that turns -Z to `tangent` and keeps +Y as close to `up` as possible.
[[nodiscard]] math::Quat spline_rotation(math::Vec3 tangent, math::Vec3 up = {0, 1, 0}) noexcept;

// Advances every SplineFollower by `dt` and places its entity (the "builtin.spline_follow"
// Update system added by add_builtin_systems). Honours simulation LOD; skips while paused.
void update_spline_followers(scene::Scene& scene, float dt);

void register_spline_components();

} // namespace gamut::gameplay
