// SPDX-License-Identifier: Apache-2.0
// Read-only views of the embedded MIMIC base model for other MIMIC sources (mimic.cpp owns it).
#pragma once
#include <cstdint>
#include <span>

namespace gamut::anatomy::detail {

struct MimicTopology {
    std::uint32_t positions{0};            // welded position vertices (MHR LOD 1 order)
    std::span<const std::uint32_t> map;    // render vertex -> position; render vertices come first in a body
    std::span<const std::uint32_t> tri;    // base skin triangles (render indices, incl. the mouth cover)
};
[[nodiscard]] MimicTopology mimic_topology();

} // namespace gamut::anatomy::detail
