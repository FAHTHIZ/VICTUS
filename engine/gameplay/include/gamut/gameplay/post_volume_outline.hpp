// SPDX-License-Identifier: Apache-2.0
// Studio outline of a post-process volume's shape (ADR-1063).
#pragma once

#include "gamut/core/math.hpp"

#include <utility>
#include <vector>

namespace gamut::gameplay {

struct PostProcessVolumeComponent;

// Appends the world-space line segments outlining `v` under `world`: the 12 edges of a box, or
// three great circles (`segments` each, at least 8) of a sphere, which the entity's scale turns
// into the same ellipsoid `post_volume_factor` measures. Global volumes add nothing. Returns the
// number of segments added.
std::size_t post_volume_outline(const PostProcessVolumeComponent& v, const math::Mat4& world,
                                std::vector<std::pair<math::Vec3, math::Vec3>>& out, int segments = 48);

} // namespace gamut::gameplay
