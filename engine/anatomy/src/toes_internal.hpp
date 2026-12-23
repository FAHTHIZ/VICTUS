// SPDX-License-Identifier: Apache-2.0
// MIMIC toes (ADR-0642): the forefoot field that drives the asset-load refinement of the
// forefoot (mimic.cpp) and the toe sculpt (mimic_toes.cpp).
#pragma once
#include "gamut/core/math.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace gamut::anatomy::detail {

inline constexpr int kToes = 5;
inline constexpr int kToeBins = 64; // lateral bins across the forefoot

// One foot's frame and toe layout, measured on the rest (mean) surface. s runs forward from the
// toe joint (metatarsophalangeal line), u outward from the foot's axis, y is height.
struct ToeField {
    bool ok{false};
    math::Vec3 mtp{};                    // toe joint (rest)
    math::Vec3 f{0, 0, 1};               // forward, horizontal
    math::Vec3 l{1, 0, 0};               // outward (lateral), horizontal
    float side{1};                       // +1 left foot (x > 0), -1 right
    float u0{0}, u1{0};                  // medial and lateral edge of the forefoot at the web line
    float scale{1};                      // foot length / 0.255 m
    std::array<float, kToes + 1> edge{}; // toe boundaries in u (edge[0] = u0, edge[5] = u1)
    std::array<float, kToeBins> tip{};   // front contour s per lateral bin
    [[nodiscard]] float s_of(math::Vec3 p) const { return math::dot(p - mtp, f); }
    [[nodiscard]] float u_of(math::Vec3 p) const { return math::dot(p - mtp, l); }
    [[nodiscard]] bool near(math::Vec3 p) const; // inside this foot's forefoot box
    [[nodiscard]] float tip_at(float u) const;   // front contour at lateral u
    [[nodiscard]] float web_at(float u) const;   // web (cleft base) s at lateral u
    // Toe index (0 = hallux) and local lateral coordinate in [-1, 1] across that toe.
    [[nodiscard]] int toe_at(float u, float& xhat) const;
};

// The field for one foot from rest positions and the toe and foot joints.
[[nodiscard]] ToeField toe_field(std::span<const math::Vec3> pos, math::Vec3 toe_joint, math::Vec3 foot_joint,
                                 float side);

// Refinement level wanted at a rest point: 0 none, 1 once (toe zone), 2 twice (clefts, tips).
[[nodiscard]] int toe_refine_level(const ToeField& F, math::Vec3 p);

// Sculpts separate toes into the refined rest surface: rounded toe sections pinched to webs at
// the clefts, and rounded tips in plan view. `tri` are welded (position) triangles, used to
// smooth the sculpt over the surface.
void sculpt_toes(const ToeField& F, std::vector<math::Vec3>& pos, std::span<const std::uint32_t> tri);

// Nail-bed mask (0..1) at a rest point for the skin painter: an oval on the dorsal tip of each
// toe. `toe` receives the toe index.
[[nodiscard]] float toe_nail_mask(const ToeField& F, math::Vec3 p, math::Vec3 n, int* toe = nullptr);

} // namespace gamut::anatomy::detail
