// SPDX-License-Identifier: Apache-2.0
// MIMIC external genitalia and perineum (ADR-0790, foundation defect D9). The groin of the MHR
// template is a smooth, non-explicit surface sampled at 15-50 mm. This module locates the body's
// sagittal midline curve through the crotch, refines the template around it at load (down to about
// 0.6 mm in the pudendal cleft) and, when a body asks for it, sculpts an anatomical vulva, perineum
// and anal verge as a height field over (s, u): s is the arc length along the midline curve in
// millimetres from the posterior commissure of the labia (positive towards the mons pubis, negative
// towards the anus) and u the distance from the midline. Dimensions follow published cohorts of
// adult women (Lloyd et al. 2005, BJOG 112:643; Kreklau et al. 2018, BJOG 125:1656). Used by
// generate() in mimic.cpp and by the skin bake in mimic_skin.cpp.
#pragma once
#include "gamut/core/math.hpp"

#include <cmath>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace gamut::anatomy::detail {

// The midline curve in the sagittal plane (x = mid_x), ordered from the back (sacrum, buttock
// cleft) under the crotch to the front (lower abdomen), resampled every 1 mm of arc.
struct PelvicCurve {
    bool ok{false};
    float mid_x{0};
    std::vector<std::array<float, 2>> yz; // metres
    float s_origin{0};                    // arc length (m) of the posterior commissure
};

// Builds the curve from the welded skin (positions and welded triangle corners) of a body whose
// Hips joint is `hips`. The posterior commissure is put 8 mm (template scale) in front of the curve's
// lowest point: in standing the perineum is the lowest part of the crotch and the vulva opens
// forwards and down from it.
[[nodiscard]] PelvicCurve pelvic_curve(std::span<const math::Vec3> pos, std::span<const std::uint32_t> tri,
                                       math::Vec3 hips);

struct CurveCoord {
    float s{0}; // mm from the posterior commissure along the curve (+ towards the mons)
    float d{0}; // mm from the curve in the sagittal plane
};
[[nodiscard]] CurveCoord curve_coord(const PelvicCurve& c, float y, float z);

// Refinement level (0 .. 5) a template triangle centroid needs, from its curve coordinates.
// Lateral coordinate u (mm) of a point dx mm off the midline plane and d mm from the midline curve
// within that plane. Between the thighs the crotch floor is only 10-15 mm wide before the skin turns
// down the inner thighs, where x hardly changes: u = x there squeezed the labia into a few
// millimetres and folded the surface. The distance to the curve (with the sign of x) follows the
// surface across the floor and up the walls.
[[nodiscard]] inline float surface_u(float dx, float d) { return std::copysign(std::sqrt(dx * dx + d * d), dx); }
[[nodiscard]] int genital_refine_level(float s, float u, float d);

// Per-position region weight on the template (0 outside the sculpted region).
[[nodiscard]] float genital_region_weight(float s, float u, float d);

// Shape multipliers (Params::genitals, clamped) for the height field.
struct VulvaShape {
    float mons{1};    // mons pubis fullness
    float majora{1};  // labia majora fullness
    float minora{0};  // labia minora protrusion, -1 hidden in the cleft .. +1 past the majora
    float hood{1};    // clitoral hood (prepuce) size
    float clitoris{1};// clitoral glans size
    float anus{1};    // anal verge depth and folds
};

// Height along the outward normal in template millimetres at (s, u) mm.
[[nodiscard]] float vulva_height(float s, float u, const VulvaShape& shape);

// What the skin bake paints at (s, u): 0 .. 1 cover of each tissue.
struct VulvaTissue {
    float pigment{0};  // hyperpigmented skin (labia majora inner face, perineum, anal verge)
    float minora{0};   // labia minora and hood: darker, thinner, smoother skin
    float mucosa{0};   // vestibule, introitus and glans: pink, moist mucosa
    float rugae{0};    // fine wrinkling (labia minora edges, anal folds) for the normal map
};
[[nodiscard]] VulvaTissue vulva_tissue(float s, float u, const VulvaShape& shape);

} // namespace gamut::anatomy::detail
