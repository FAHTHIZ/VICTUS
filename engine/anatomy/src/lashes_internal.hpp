// SPDX-License-Identifier: Apache-2.0
// MIMIC eyelashes (ADR-0614), shared between mimic.cpp (eye rig) and mimic_lashes.cpp (geometry).
#pragma once
#include "gamut/anatomy/anatomy.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace gamut::anatomy::detail {

// What the lashes are grown from: each eye's lid-opening rim (ordered render vertices, one loop)
// and its eyeball centre and radius on this body.
struct LashRig {
    std::array<std::vector<std::uint32_t>, 2> rim;
    std::array<math::Vec3, 2> centre;
    std::array<float, 2> radius{};
};

// Appends the "eye_lashes" part (tapered ribbons, double-sided) after the existing parts.
void mimic_add_lashes(Body& body, const LashRig& rig);
// Adds lash rows to expressions that move a lid rim: lashes are regrown from the moved rim, so
// they turn with the lid. Rows are appended (lash vertices come last, so rows stay sorted).
void mimic_lash_expressions(const Body& body, const LashRig& rig, std::vector<Expression>& out);

} // namespace gamut::anatomy::detail
