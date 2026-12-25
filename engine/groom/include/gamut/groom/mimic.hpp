// SPDX-License-Identifier: Apache-2.0
#pragma once
// MIMIC Human to strand groom in one call (ADR-1127): the scalp locks of a MIMIC hairstyle
// (anatomy::mimic::grow_hair_locks) become the guides of an engine groom layer whose style is
// read from the hairstyle's texture (curl type, wave flatness, clumps, frizz, colour), so a
// character made in MIMIC wears simulated, renderable strand hair without leaving the engine.

#include "gamut/anatomy/mimic.hpp"
#include "gamut/core/result.hpp"
#include "gamut/groom/binding.hpp"
#include "gamut/groom/groom.hpp"

#include <cstdint>

namespace gamut::groom {

struct MimicGroomOptions {
    float strands_per_cm2{150.0f};     // render strands per cm^2 of scalp (real scalps: 150-300 hairs)
    std::uint32_t max_strands{150000}; // cap on the render strands
    std::uint32_t min_segments{16};    // guide segments; curled locks get more (up to 128) to keep their curl
    float points_per_turn{6.0f};       // guide points per lock curl turn
    float root_width_mm{0.07f};        // fibre width at the root (millimetres)
    std::uint32_t seed{1};
};

struct MimicGroom {
    Groom groom;              // one Region::Scalp layer, "scalp"
    SurfaceSelection scalp;   // the head skin it is grown on (bind_layer it to follow the skin)
    std::size_t locks{0};     // MIMIC locks used as guides
    float scalp_area_cm2{0};  // scalp-mask weighted area
};

// Errors when `body` is not a MIMIC body, the style is None or no lock is usable.
[[nodiscard]] Result<MimicGroom> mimic_groom(const anatomy::Body& body, const anatomy::mimic::HairOptions& hair,
                                             const MimicGroomOptions& options = {});
// The groom style mimic_groom uses for a hairstyle (lengths and segments set by the locks).
[[nodiscard]] Style mimic_hair_style(const anatomy::mimic::HairOptions& hair, float mm_per_head_mm);

} // namespace gamut::groom
