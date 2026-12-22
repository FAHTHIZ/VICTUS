// SPDX-License-Identifier: Apache-2.0
// Approximate convex decomposition of collision meshes with V-HACD 4.1 (ADR-0705).
#include "gamut/physics/physics.hpp"
#include "gamut/core/hash.hpp"
#include "gamut/core/log.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <format>
#include <fstream>
#include <mutex>
#include <system_error>
#include <unordered_map>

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

namespace {

// Bump when the decomposition parameters, V-HACD version or file layout change.
constexpr std::uint32_t kCacheVersion = 1;
constexpr char kMagic[4] = {'G', 'V', 'H', 'L'};
constexpr std::size_t kMaxEntries = 1024;

struct Cache {
    std::mutex mutex;
    std::unordered_map<std::uint64_t, std::shared_ptr<const ConvexPieces>> map;
    std::deque<std::uint64_t> order; // insertion order, oldest evicted first
    ConvexDecompositionCacheStats stats;
};
Cache& cache() {
    static Cache c;
    return c;
}

template <class T> std::span<const std::uint8_t> bytes_of(const std::vector<T>& v) {
    return {reinterpret_cast<const std::uint8_t*>(v.data()), v.size() * sizeof(T)};
}

std::uint64_t key_of(const CollisionMesh& mesh, const ConvexDecompositionSettings& s) {
    std::uint64_t h = fnv1a64(bytes_of(mesh.positions));
    h = fnv1a64(bytes_of(mesh.indices), h);
    const std::uint32_t p[6] = {kCacheVersion, s.max_hulls, s.resolution, s.max_vertices_per_hull,
                                static_cast<std::uint32_t>(mesh.positions.size()), static_cast<std::uint32_t>(mesh.indices.size())};
    float e = s.max_volume_error_percent;
    std::uint8_t raw[sizeof p + sizeof e];
    std::memcpy(raw, p, sizeof p);
    std::memcpy(raw + sizeof p, &e, sizeof e);
    return fnv1a64(std::span<const std::uint8_t>(raw, sizeof raw), h);
}

std::filesystem::path file_of(const std::filesystem::path& dir, std::uint64_t key) {
    return dir / std::format("{:016x}.vhull", key);
}

std::shared_ptr<const ConvexPieces> read_file(const std::filesystem::path& path, std::uint64_t key) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return nullptr;
    char magic[4];
    std::uint32_t version = 0, count = 0;
    std::uint64_t stored = 0;
    in.read(magic, 4);
    in.read(reinterpret_cast<char*>(&version), sizeof version);
    in.read(reinterpret_cast<char*>(&stored), sizeof stored);
    in.read(reinterpret_cast<char*>(&count), sizeof count);
    if (!in || std::memcmp(magic, kMagic, 4) != 0 || version != kCacheVersion || stored != key || count == 0 || count > 256)
        return nullptr;
    auto pieces = std::make_shared<ConvexPieces>(count);
    for (auto& piece : *pieces) {
        std::uint32_t n = 0;
        in.read(reinterpret_cast<char*>(&n), sizeof n);
        if (!in || n < 4 || n > 4096) return nullptr;
        piece.resize(n);
        in.read(reinterpret_cast<char*>(piece.data()), static_cast<std::streamsize>(n * sizeof(math::Vec3)));
        if (!in) return nullptr;
        for (const math::Vec3& p : piece)
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return nullptr;
    }
    if (in.peek() != std::char_traits<char>::eof()) return nullptr; // trailing bytes: not ours
    return pieces;
}

void write_file(const std::filesystem::path& dir, std::uint64_t key, const ConvexPieces& pieces) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::filesystem::path final_path = file_of(dir, key);
    std::filesystem::path tmp = final_path;
    tmp += std::format(".{:x}.tmp", reinterpret_cast<std::uintptr_t>(&pieces));
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return;
        const auto count = static_cast<std::uint32_t>(pieces.size());
        out.write(kMagic, 4);
        out.write(reinterpret_cast<const char*>(&kCacheVersion), sizeof kCacheVersion);
        out.write(reinterpret_cast<const char*>(&key), sizeof key);
        out.write(reinterpret_cast<const char*>(&count), sizeof count);
        for (const auto& piece : pieces) {
            const auto n = static_cast<std::uint32_t>(piece.size());
            out.write(reinterpret_cast<const char*>(&n), sizeof n);
            out.write(reinterpret_cast<const char*>(piece.data()), static_cast<std::streamsize>(n * sizeof(math::Vec3)));
        }
        if (!out) {
            out.close();
            std::filesystem::remove(tmp, ec);
            return;
        }
    }
    std::filesystem::rename(tmp, final_path, ec);
    if (ec) {
        GAMUT_LOG_DEBUG("physics", "cannot store a convex decomposition in {}: {}", dir.string(), ec.message());
        std::filesystem::remove(tmp, ec);
    }
}

void remember(Cache& c, std::uint64_t key, std::shared_ptr<const ConvexPieces> pieces) {
    if (c.map.emplace(key, std::move(pieces)).second) c.order.push_back(key);
    while (c.map.size() > kMaxEntries && !c.order.empty()) {
        c.map.erase(c.order.front());
        c.order.pop_front();
    }
    c.stats.entries = c.map.size();
}

} // namespace

Result<std::shared_ptr<const ConvexPieces>> decompose_convex_cached(const CollisionMesh& mesh, const ConvexDecompositionSettings& settings,
                                                                  const std::filesystem::path& disk_dir) {
    const std::uint64_t key = key_of(mesh, settings);
    Cache& c = cache();
    {
        std::lock_guard lock(c.mutex);
        if (const auto it = c.map.find(key); it != c.map.end()) {
            ++c.stats.memory_hits;
            return it->second;
        }
    }
    if (!disk_dir.empty()) {
        if (auto pieces = read_file(file_of(disk_dir, key), key)) {
            std::lock_guard lock(c.mutex);
            ++c.stats.disk_hits;
            remember(c, key, pieces);
            return std::shared_ptr<const ConvexPieces>(std::move(pieces));
        }
    }
    auto made = decompose_convex(mesh, settings);
    if (!made) return std::move(made).error();
    auto pieces = std::make_shared<const ConvexPieces>(std::move(*made));
    if (!disk_dir.empty()) write_file(disk_dir, key, *pieces);
    std::lock_guard lock(c.mutex);
    ++c.stats.computed;
    remember(c, key, pieces);
    return pieces;
}

ConvexDecompositionCacheStats convex_decomposition_cache_stats() {
    Cache& c = cache();
    std::lock_guard lock(c.mutex);
    return c.stats;
}

void clear_convex_decomposition_cache() {
    Cache& c = cache();
    std::lock_guard lock(c.mutex);
    c.map.clear();
    c.order.clear();
    c.stats = {};
}

} // namespace gamut::physics
