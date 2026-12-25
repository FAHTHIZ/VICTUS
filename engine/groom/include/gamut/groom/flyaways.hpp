// SPDX-License-Identifier: Apache-2.0
// Gamut MIMIC Groom flyaways (ADR-1112): the stray, fine hairs that break away from a groom's mass
// and catch the light at its silhouette. A real head is never a clean shell; a few per cent of the
// hairs leave it partway along, arc outward, and are finer and frizzier. They are built as their
// own sparse layer from a base layer: each flyaway follows one base guide to a break-away point,
// then leaves it. Every flyaway guide drives its own few strands, so the layer simulates
// (GuideSim), binds to the skin, takes the brushes and renders as any other layer, CPU or GPU.
#pragma once
#include "gamut/core/result.hpp"
#include "gamut/groom/groom.hpp"
#include "gamut/groom/simulation.hpp"

#include <cstdint>

namespace gamut::groom {

struct FlyawayOptions {
    float fraction{0.05f};               // share of the base guides that get a flyaway (0..1)
    std::uint32_t strands_per_guide{3};  // render strands per flyaway guide, a millimetre or so apart
    float length{0.9f};                  // flyaway length as a fraction of its base guide (randomised +-25 %)
    float break_away{0.45f};             // mean fraction of the length that follows the base guide
    float lift{0.55f};                   // 0 stays near the hair mass, 1 turns straight out from the head
    float curve{0.5f};                   // random sideways wander after the break (0..1)
    float frizz{0.12f};                  // fine waviness of the free part, fraction of the length
    float width{0.55f};                  // width relative to the base layer's strands
    float lighten{0.15f};                // tip colour lifted toward the base tip colour plus this much
    std::uint32_t seed{17};
};

// Builds the flyaway layer for `base` (grown or from curves) on its `surface`. Errors when the
// base has no guides, the options select none, or the surface cannot bind the roots.
[[nodiscard]] Result<Layer> make_flyaways(const Layer& base, const Surface& surface, const FlyawayOptions& options = {});

// Simulation settings for a flyaway layer from the base layer's: fine loose hair holds its shape
// less and catches more air.
[[nodiscard]] SimSettings flyaway_sim(const SimSettings& base) noexcept;

} // namespace gamut::groom
