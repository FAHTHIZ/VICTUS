// SPDX-License-Identifier: Apache-2.0
// Approximate convex decomposition of collision meshes with V-HACD 4.1 (ADR-0705).
#include "gamut/physics/physics.hpp"

#include <algorithm>
#include <cmath>

// VHACD.h comes from a SYSTEM include directory (gamut_vhacd), so GCC and Clang do not warn in it.
#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define ENABLE_VHACD_IMPLEMENTATION 1
#define VHACD_DISABLE_THREADING 1
#include <VHACD.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace gamut::physics {

Result<std::vector<std::vector<math::Vec3>>> decompose_convex(const CollisionMesh& mesh, const ConvexDecompositionSettings& settings) {
    if (mesh.positions.empty() || mesh.indices.size() < 3)
        return Error{ErrorCode::InvalidArgument, "convex decomposition: the mesh has no triangles"};
    // Drop degenerate (repeated-index) triangles; V-HACD's voxeliser tolerates zero-area ones.
    std::vector<std::uint32_t> tris;
    tris.reserve(mesh.indices.size());
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const std::uint32_t a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
        if (a == b || b == c || a == c) continue;
        tris.insert(tris.end(), {a, b, c});
    }
    if (tris.empty()) return Error{ErrorCode::InvalidArgument, "convex decomposition: every triangle is degenerate"};
    std::vector<float> pts;
    pts.reserve(mesh.positions.size() * 3);
    for (const math::Vec3& p : mesh.positions) pts.insert(pts.end(), {p.x, p.y, p.z});

    VHACD::IVHACD::Parameters params;
    params.m_maxConvexHulls = std::clamp(settings.max_hulls, 1u, 256u);
    params.m_resolution = std::clamp(settings.resolution, 10'000u, 4'000'000u);
    params.m_maxNumVerticesPerCH = std::clamp(settings.max_vertices_per_hull, 8u, 256u);
    params.m_minimumVolumePercentErrorAllowed = std::clamp(static_cast<double>(settings.max_volume_error_percent), 0.001, 50.0);
    params.m_asyncACD = false;
    params.m_shrinkWrap = true;

    VHACD::IVHACD* v = VHACD::CreateVHACD();
    if (!v) return Error{ErrorCode::Unknown, "convex decomposition: cannot create V-HACD"};
    const bool ok = v->Compute(pts.data(), static_cast<std::uint32_t>(mesh.positions.size()), tris.data(),
                               static_cast<std::uint32_t>(tris.size() / 3), params);
    std::vector<std::vector<math::Vec3>> hulls;
    if (ok) {
        const std::uint32_t n = v->GetNConvexHulls();
        hulls.reserve(n);
        for (std::uint32_t i = 0; i < n; ++i) {
            VHACD::IVHACD::ConvexHull ch;
            if (!v->GetConvexHull(i, ch) || ch.m_points.size() < 4) continue;
            std::vector<math::Vec3> h;
            h.reserve(ch.m_points.size());
            for (const VHACD::Vertex& p : ch.m_points)
                h.push_back({static_cast<float>(p.mX), static_cast<float>(p.mY), static_cast<float>(p.mZ)});
            hulls.push_back(std::move(h));
        }
    }
    v->Clean();
    v->Release();
    if (hulls.empty()) return Error{ErrorCode::InvalidArgument, "convex decomposition: V-HACD produced no hull (flat or empty mesh?)"};
    return hulls;
}

} // namespace gamut::physics
