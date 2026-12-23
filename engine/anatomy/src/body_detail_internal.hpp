// SPDX-License-Identifier: Apache-2.0
// MIMIC body landmarks (ADR-0645): bony and muscular surface detail that the scan-population mean
// averages away (foundation defect D2). Used by generate() in mimic.cpp.
#pragma once
#include "gamut/core/math.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace gamut::anatomy::detail {

// Soft-tissue thickness at each landmark region of the mean body, measured once from the template's
// rest positions and joints, so a body's own thickness can be compared against it.
enum class DetailRegion : std::uint8_t { Neck, Chest, Back, Lumbar, Elbow, Knee, Ankle, Count };
inline constexpr std::size_t kDetailRegions = std::size_t(DetailRegion::Count);

struct BodyDetailRef {
    bool ok{false};
    std::array<float, kDetailRegions> thickness{}; // metres, divided by the region's scale
};

// Per-position skin data the field needs (welded positions).
struct BodyDetailInput {
    std::span<const math::Vec3> normals;
    std::span<const std::array<std::uint8_t, 4>> joints;
    std::span<const std::array<float, 4>> weights;
    std::span<const math::Vec3> J; // the 60 layout joints of this body, layout order
};

// Thickness of every region on a body (the same measure as BodyDetailRef::thickness). The torso
// regions are probed on the left; the limb regions on the side asked for, so a one-sided girth
// slider only changes that side's landmarks.
[[nodiscard]] std::array<float, kDetailRegions> detail_thickness(std::span<const math::Vec3> pos,
                                                                 std::span<const math::Vec3> J, bool right = false);

// Visibility per side: [0] the body's left (x > 0), [1] its right.
using DetailVisibility = std::array<std::array<float, kDetailRegions>, 2>;

// How strongly each region's landmarks show on this body: about 0.93 at the mean body's thickness,
// 1 when thinner, fading to 0 at 1.25 times the mean.
[[nodiscard]] DetailVisibility detail_visibility(const BodyDetailRef& ref, std::span<const math::Vec3> pos,
                                                 std::span<const math::Vec3> J);

// Moves `pos` along the input normals by the landmark field, scaled per region by `vis`.
void apply_body_detail(std::vector<math::Vec3>& pos, const BodyDetailInput& in, const DetailVisibility& vis);

} // namespace gamut::anatomy::detail
