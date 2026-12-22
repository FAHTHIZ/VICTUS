// SPDX-License-Identifier: Apache-2.0
// Editing Spline control points in the viewport (ADR-0598): picking points and the curve on
// screen and moving a point on a drag plane. Pure math over gizmo::View, so tests need no GPU.
#pragma once
#include "gamut/editor/gizmo.hpp"
#include "gamut/gameplay/spline.hpp"

#include <optional>

namespace gamut::editor::spline_edit {

// Pixels within which a point or the curve is picked.
inline constexpr float kPickPixels = 10.0f;

// Index of the control point nearest `pixel` within `pick` pixels (nearest to the camera on
// ties), or -1. `world` is the spline entity's world matrix.
[[nodiscard]] int pick_point(const gizmo::View& view, const math::Mat4& world, const gameplay::SplineComponent& spline,
                             math::Vec2 pixel, float pick = kPickPixels);

// Where a new point would go when the curve is clicked at `pixel`: the index it is inserted at
// and its position in entity space. nullopt when the curve is not under the pointer.
struct Insert {
    int index{0};
    math::Vec3 local;
};
[[nodiscard]] std::optional<Insert> pick_insert(const gizmo::View& view, const math::Mat4& world,
                                                const gameplay::SplineComponent& spline, math::Vec2 pixel,
                                                float pick = kPickPixels);

// The plane a point is dragged on: horizontal (normal = the curve's world up) unless the view
// looks along it, or `vertical` is set, in which case it faces the camera.
struct Plane {
    math::Vec3 point, normal;
};
[[nodiscard]] Plane drag_plane(const gizmo::View& view, math::Vec3 world_point, math::Vec3 up, bool vertical);

// World point under `pixel` on `plane`; nullopt when the ray misses it. With `step` > 0 the
// offset from the plane's point is rounded to multiples of it.
[[nodiscard]] std::optional<math::Vec3> drag_to(const gizmo::View& view, const Plane& plane, math::Vec2 pixel, float step = 0);

} // namespace gamut::editor::spline_edit
