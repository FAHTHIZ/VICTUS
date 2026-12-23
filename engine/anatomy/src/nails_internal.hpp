// SPDX-License-Identifier: Apache-2.0
// MIMIC nails (ADR-0643): one frame per finger and toe, measured on the rest (mean) surface at
// asset load, that drives the fingertip refinement and the nail-plate sculpt (mimic.cpp,
// mimic_nails.cpp) and the per-vertex nail coordinates the skin painter reads (mimic_skin.cpp).
#pragma once
#include "gamut/core/math.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace gamut::anatomy::detail {

inline constexpr int kNails = 20; // left hand thumb..pinky, right hand, left foot hallux..fifth, right foot

// A nail's frame. s runs along the digit from `o` (distal joint, or a point on the toe's axis), x
// across it in units of the plate's half width, h up from the axis along `d` (the nail side).
struct NailFrame {
    bool ok{false};
    math::Vec3 o{}, a{0, -1, 0}, d{1, 0, 0}, l{0, 0, 1};
    float s0{0}, s1{0}; // proximal fold and free edge along a (metres)
    float half_w{0};    // plate half width (metres)
    float top{0};       // dorsal surface height above o along d at the plate's middle
    float depth{0};     // digit thickness along d at the plate's middle
    bool thumb_or_hallux{false};
};

// Per-position nail coordinates: t from 0 (proximal fold) to 1 (free edge), x across the plate
// in [-1, 1] at its border. id is 0 away from every nail, else the nail index + 1.
struct NailCoord {
    float t{0}, x{0};
    std::uint8_t id{0};
};

// One hand's five finger frames (thumb..pinky) from rest positions, each position's dominant
// joint (`owner`) and the regressed rest joints.
struct NailJoints {
    std::array<std::array<math::Vec3, 3>, 5> finger{}; // [finger][joint 1..3] (Thumb1..Pinky3)
    std::array<int, 5> distal{};                       // joint index of each finger's joint 3
    float side{1};                                     // +1 left hand (x > 0)
};
void finger_nail_frames(std::span<const math::Vec3> pos, std::span<const int> owner, const NailJoints& j,
                        std::span<NailFrame> out5);

// A toe's frame from its axis (origin on the toe joint line, forward, outward) after the toe
// sculpt, measured on the surface.
[[nodiscard]] NailFrame toe_nail_frame(std::span<const math::Vec3> pos, math::Vec3 origin, math::Vec3 forward,
                                       math::Vec3 outward, float half_band, bool hallux);

// Refinement wanted at a rest point: true inside a frame's plate zone (plus a margin).
[[nodiscard]] bool nail_refine(std::span<const NailFrame> frames, math::Vec3 p);

// Raises each nail plate a little and cuts the nail fold groove around it on the rest surface;
// smooths the displacement over `tri` (welded triangles).
void sculpt_nails(std::span<const NailFrame> frames, std::vector<math::Vec3>& pos, std::span<const std::uint32_t> tri);

// Coordinates of each position (normals from `tri`).
[[nodiscard]] std::vector<NailCoord> nail_coords(std::span<const NailFrame> frames, std::span<const math::Vec3> pos,
                                                 std::span<const std::uint32_t> tri);

// Plate shape at (t, x): signed distance to the plate border in plate-relative units (positive
// inside; t-units scaled by length/half width so both axes are comparable), the lunula and the
// free edge (0..1).
struct NailLook {
    float plate{0}, edge_dist{0}, lunula{0}, free_edge{0};
};
[[nodiscard]] NailLook nail_look(float t, float x, float aspect, bool big);
// Plate relief at (t, x): 1 on the plate, minus a groove along the proximal and lateral fold
// (none at the free edge). `groove_w` is the groove's half width in half-width units.
[[nodiscard]] float nail_relief(float t, float x, float aspect, bool big, float groove_w);

} // namespace gamut::anatomy::detail
