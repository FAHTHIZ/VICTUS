// SPDX-License-Identifier: Apache-2.0
#include "victus/render/strands.hpp"

#include <algorithm>

namespace victus::render {

MeshData make_strand_chunk_mesh(std::uint32_t points) {
    points = std::clamp(points, kMinStrandPoints, kMaxStrandPoints);
    MeshData mesh;
    mesh.vertices.reserve(std::size_t{kStrandChunkStrands} * points * 2);
    mesh.indices.reserve(std::size_t{kStrandChunkStrands} * (points - 1) * 6);
    const float inv = 1.0f / static_cast<float>(points - 1);
    for (std::uint32_t s = 0; s < kStrandChunkStrands; ++s) {
        const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        for (std::uint32_t p = 0; p < points; ++p)
            for (const float side : {-1.0f, 1.0f}) {
                Vertex3D v;
                v.position = {static_cast<float>(s), static_cast<float>(p), side};
                v.normal = {0, 0, 1};
                v.uv = {static_cast<float>(points), static_cast<float>(p) * inv};
                mesh.vertices.push_back(v);
            }
        for (std::uint32_t p = 0; p + 1 < points; ++p) {
            const std::uint32_t a = first + p * 2, b = a + 1, c = a + 2, d = a + 3;
            mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
        }
    }
    mesh.skin.resize(mesh.vertices.size());
    return mesh;
}

std::uint32_t pack_strand_chunks(std::span<const math::Vec4> positions, std::span<const math::Vec3> colors,
                                 std::uint32_t points, std::vector<math::Mat4>& out) {
    out.clear();
    if (points < kMinStrandPoints || points > kMaxStrandPoints) return 0;
    const std::size_t strands = std::min(positions.size() / points, colors.size());
    if (strands == 0) return 0;
    const auto chunks = static_cast<std::uint32_t>((strands + kStrandChunkStrands - 1) / kStrandChunkStrands);
    const std::uint32_t stride = strand_stride(points);
    out.assign(std::size_t{chunks} * strand_chunk_matrices(points), math::Mat4{});
    for (math::Mat4& m : out)
        for (math::Vec4& c : m.c) c = {0, 0, 0, 0};
    const auto at = [&](std::size_t i) -> math::Vec4& { return out[i / 4].c[i % 4]; };
    for (std::size_t s = 0; s < strands; ++s) {
        const std::size_t d = s * stride;
        for (std::uint32_t p = 0; p < points; ++p) at(d + p) = positions[s * points + p];
        at(d + points) = math::Vec4{colors[s].x, colors[s].y, colors[s].z, 1.0f};
    }
    return chunks;
}

} // namespace victus::render
