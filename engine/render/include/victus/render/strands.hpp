// SPDX-License-Identifier: Apache-2.0
// GPU layout of groom strands (ADR-0369, VICTUS MIMIC Groom). Strands are drawn as skinned
// instances of a shared "strand chunk" mesh with SceneRenderer::strand_vertex_stage(): each
// vertex of the chunk names a strand, a point along it and a ribbon side, and the draw's joint
// palette holds the strand points instead of matrices (see engine/render/shaders/strand.vert).
//
// Palette layout of one chunk, in vec4s (four per palette matrix): for each of its `strands`
// strands, `points` points (xyz position, w full width in metres) followed by one colour (linear
// rgb, w unused). Chunks are consecutive, so a groom of N chunks occupies
// N * strand_chunk_matrices(points) matrices and chunk i starts at i * strand_chunk_matrices().
#pragma once
#include "victus/core/math.hpp"
#include "victus/render/mesh.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace victus::render {

// Strands per chunk. A multiple of four, so every chunk starts on a palette matrix.
inline constexpr std::uint32_t kStrandChunkStrands = 64;
// Points per strand the chunk mesh supports (segments + 1).
inline constexpr std::uint32_t kMinStrandPoints = 2, kMaxStrandPoints = 64;

[[nodiscard]] constexpr std::uint32_t strand_stride(std::uint32_t points) noexcept { return points + 1; }
// Palette matrices one chunk of kStrandChunkStrands strands occupies.
[[nodiscard]] constexpr std::uint32_t strand_chunk_matrices(std::uint32_t points) noexcept {
    return kStrandChunkStrands * strand_stride(points) / 4;
}

// The chunk mesh for strands of `points` points (clamped to [kMinStrandPoints, kMaxStrandPoints]):
// two vertices per point and two triangles per segment, with a skin stream (all joint 0) so it
// draws through the skinned path. Positions encode (strand, point, side); uv x the point count,
// uv y 0 at the root .. 1 at the tip. Double-sided materials are not needed: ribbons face the viewer.
[[nodiscard]] MeshData make_strand_chunk_mesh(std::uint32_t points);

// Writes strands into the palette layout. `positions` holds `points` xyz + width entries per
// strand and `colors` one linear colour per strand; the last chunk is padded with zero-width
// strands. Returns the number of chunks written into `out` (resized to chunks * matrices).
std::uint32_t pack_strand_chunks(std::span<const math::Vec4> positions, std::span<const math::Vec3> colors,
                                 std::uint32_t points, std::vector<math::Mat4>& out);

} // namespace victus::render
