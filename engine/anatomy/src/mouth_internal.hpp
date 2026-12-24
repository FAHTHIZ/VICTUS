// SPDX-License-Identifier: Apache-2.0
// MIMIC mouth interior (ADR-0612), shared between mimic.cpp (topology) and mimic_mouth.cpp
// (geometry and expressions).
#pragma once
#include "gamut/anatomy/anatomy.hpp"

#include <cstdint>
#include <vector>

namespace gamut::anatomy::detail {

// The mouth opening of the MIMIC skin, found once on the mean body: MHR seals the lips with a
// cover of bridge triangles between the inner lip margins, which jawDrop stretches into a sheet.
struct MouthRim {
    std::vector<char> cover;        // per base triangle: 1 = part of the mouth cover
    std::vector<std::uint32_t> rim; // render vertices of the opening, in the cover's edge direction
    std::vector<float> lower;       // per rim vertex: 0 = upper lip margin, 1 = lower lip margin
    bool ok{false};
};

// Appends the oral cavity (closing the rim), the teeth, gums and tongue as parts after the
// existing ones. The skin indices must already exclude rim.cover.
void mimic_add_mouth(Body& body, const MouthRim& rim);
// Adds the mouth rows to expressions made for `body` (sorted rows stay sorted): the cavity
// follows its rim, and for the jaw expressions (names starting with "jaw") the lower teeth, lower
// gum and tongue follow the jaw's rigid motion, which is fitted to the skin over the mandible.
void mimic_mouth_expressions(const Body& body, const MouthRim& rim, std::vector<Expression>& out);
// ADR-0617: adds the tongue rows of "tongueOut" (the tongue reaches forward over the lower lip,
// narrowing and drooping at the tip). Call after mimic_mouth_expressions.
void mimic_tongue_out(const Body& body, const MouthRim& R, std::vector<Expression>& out);
// ADR-0641: area-weighted normals of the "skin" part (all indices when it does not exist yet)
// for `verts`, welded across UV seams; for passes that move skin after the normals were set.
void refresh_skin_normals(Body& body, const std::vector<std::uint32_t>& verts);
// True when `body` has the mouth parts.
[[nodiscard]] bool mimic_has_mouth(const Body& body);

} // namespace gamut::anatomy::detail
