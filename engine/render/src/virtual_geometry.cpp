// SPDX-License-Identifier: Apache-2.0
// Cluster hierarchy build and per-view cluster selection (ADR-0700). See virtual_geometry.hpp.
#include "gamut/render/virtual_geometry.hpp"

#include <meshoptimizer.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <numeric>

namespace gamut::render {

using math::Vec3;
using math::Vec4;

namespace {

constexpr std::size_t kStride = sizeof(Vertex3D);

struct Pending {
    std::uint32_t cluster; // id in VirtualGeometry::clusters
};

Vec4 sphere_of(const meshopt_Bounds& b) { return {b.center[0], b.center[1], b.center[2], b.radius}; }

// Removes folded triangles from a simplified group (ADR-0710). On flat or nearly flat regions the
// simplifier can collapse a strip into a triangle and its mirror image over the same three
// positions: a zero-volume fold whose edges are shared by four triangles and which z-fights.
// Pairs of opposite winding cancel (both are dropped); same-winding copies keep one. Positions are
// compared through `remap`, so attribute seams count as one vertex. Zero-area slivers over three
// collinear locked border vertices are kept: dropping one side's sliver opens a T-junction when the
// other side kept the border vertex. Returns the triangles removed.
std::size_t remove_folds(std::vector<std::uint32_t>& tris, const std::vector<unsigned int>& remap) {
    struct Key {
        std::array<unsigned int, 3> v;
        bool odd; // winding parity relative to the sorted order
        std::size_t tri;
    };
    const std::size_t n = tris.size() / 3;
    std::vector<Key> keys;
    keys.reserve(n);
    for (std::size_t t = 0; t < n; ++t) {
        std::array<unsigned int, 3> v{remap[tris[t * 3]], remap[tris[t * 3 + 1]], remap[tris[t * 3 + 2]]};
        if (v[0] == v[1] || v[1] == v[2] || v[0] == v[2]) {
            keys.push_back({{0, 0, 0}, false, t}); // degenerate: dropped below
            continue;
        }
        // Rotate so the smallest id leads; the order of the other two gives the winding.
        while (v[0] > v[1] || v[0] > v[2]) v = {v[1], v[2], v[0]};
        const bool odd = v[1] > v[2];
        if (odd) std::swap(v[1], v[2]);
        keys.push_back({v, odd, t});
    }
    std::vector<char> drop(n, 0);
    std::size_t removed = 0;
    for (const Key& k : keys)
        if (k.v[0] == k.v[1] || k.v[1] == k.v[2] || k.v[0] == k.v[2]) {
            drop[k.tri] = 1;
            ++removed;
        }
    std::sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) { return a.v != b.v ? a.v < b.v : a.tri < b.tri; });
    for (std::size_t i = 0; i < keys.size();) {
        std::size_t j = i;
        while (j < keys.size() && keys[j].v == keys[i].v) ++j;
        if (j - i > 1 && !drop[keys[i].tri]) {
            std::vector<std::size_t> even, odd;
            for (std::size_t k = i; k < j; ++k) (keys[k].odd ? odd : even).push_back(keys[k].tri);
            const std::size_t pairs = std::min(even.size(), odd.size());
            // Keep at most one survivor: the windings that remain after cancelling pairs.
            std::vector<std::size_t> rest(even.begin() + static_cast<std::ptrdiff_t>(pairs), even.end());
            rest.insert(rest.end(), odd.begin() + static_cast<std::ptrdiff_t>(pairs), odd.end());
            for (std::size_t k = 0; k < pairs; ++k) drop[even[k]] = drop[odd[k]] = 1;
            for (std::size_t k = 1; k < rest.size(); ++k) drop[rest[k]] = 1;
            removed += 2 * pairs + (rest.empty() ? 0 : rest.size() - 1);
        }
        i = j;
    }
    if (removed == 0) return 0;
    std::size_t w = 0;
    for (std::size_t t = 0; t < n; ++t)
        if (!drop[t]) {
            for (int e = 0; e < 3; ++e) tris[w * 3 + e] = tris[t * 3 + e];
            ++w;
        }
    tris.resize(w * 3);
    return removed;
}

// Adds one cluster from a triangle list (mesh vertex ids) at `level`.
std::uint32_t add_cluster(VirtualGeometry& vg, const MeshData& mesh, const std::uint32_t* idx, std::size_t count,
                          std::uint8_t level, Vec4 lod_bounds, float error) {
    VirtualCluster c;
    c.first_index = static_cast<std::uint32_t>(vg.indices.size());
    c.index_count = static_cast<std::uint32_t>(count);
    vg.indices.insert(vg.indices.end(), idx, idx + count);
    const meshopt_Bounds b = meshopt_computeClusterBounds(idx, count, &mesh.vertices[0].position.x,
                                                          mesh.vertices.size(), kStride);
    c.bounds = sphere_of(b);
    c.cone_apex = {b.cone_apex[0], b.cone_apex[1], b.cone_apex[2]};
    c.cone_axis = {b.cone_axis[0], b.cone_axis[1], b.cone_axis[2]};
    c.cone_cutoff = b.cone_cutoff;
    c.level = level;
    c.lod_bounds = level == 0 ? c.bounds : lod_bounds;
    c.error = error;
    vg.clusters.push_back(c);
    return static_cast<std::uint32_t>(vg.clusters.size() - 1);
}

// Splits a triangle list into meshlets and adds each as a cluster.
void add_meshlets(VirtualGeometry& vg, const MeshData& mesh, const std::vector<std::uint32_t>& tris,
                  const VirtualGeometrySettings& s, std::uint8_t level, Vec4 lod_bounds, float error,
                  std::vector<Pending>& out) {
    const std::size_t max_meshlets = meshopt_buildMeshletsBound(tris.size(), s.max_vertices, s.max_triangles);
    std::vector<meshopt_Meshlet> meshlets(max_meshlets);
    std::vector<unsigned int> mv(tris.size());
    std::vector<unsigned char> mt(tris.size());
    const std::size_t n = meshopt_buildMeshlets(meshlets.data(), mv.data(), mt.data(), tris.data(), tris.size(),
                                                &mesh.vertices[0].position.x, mesh.vertices.size(), kStride,
                                                s.max_vertices, s.max_triangles, 0.25f);
    std::vector<std::uint32_t> local;
    for (std::size_t i = 0; i < n; ++i) {
        const meshopt_Meshlet& m = meshlets[i];
        local.clear();
        for (std::uint32_t t = 0; t < m.triangle_count * 3; ++t)
            local.push_back(mv[m.vertex_offset + mt[m.triangle_offset + t]]);
        out.push_back({add_cluster(vg, mesh, local.data(), local.size(), level, lod_bounds, error)});
    }
}

bool contains(Vec4 outer, Vec4 inner, float eps) {
    const float d = length(inner.xyz() - outer.xyz());
    return d + inner.w <= outer.w + eps;
}

} // namespace

std::size_t VirtualGeometry::triangle_count(std::uint32_t level) const noexcept {
    std::size_t n = 0;
    for (const VirtualCluster& c : clusters)
        if (c.level == level) n += c.triangle_count();
    return n;
}

std::size_t VirtualGeometry::root_triangle_count() const noexcept {
    std::size_t n = 0;
    for (const VirtualCluster& c : clusters)
        if (c.root()) n += c.triangle_count();
    return n;
}

Result<VirtualGeometry> build_virtual_geometry(const MeshData& mesh, const VirtualGeometrySettings& s) {
    if (mesh.vertices.empty() || mesh.indices.size() < 3 || mesh.indices.size() % 3 != 0)
        return make_error(ErrorCode::InvalidArgument, "virtual geometry: the mesh has no triangles");
    if (mesh.skinned() || !mesh.morphs.empty())
        return make_error(ErrorCode::Unsupported,
                          "virtual geometry: skinned and morphing meshes are not supported (their error moves with the pose)");
    if (s.max_vertices < 3 || s.max_vertices > 256 || s.max_triangles < 1 || s.max_triangles > 255 || s.group_size < 2 ||
        !(s.reduction > 0.0f && s.reduction < 1.0f) || !(s.min_reduction > s.reduction && s.min_reduction <= 1.0f))
        return make_error(ErrorCode::InvalidArgument, "virtual geometry: settings out of range");
    for (std::uint32_t i : mesh.indices)
        if (i >= mesh.vertices.size())
            return make_error(ErrorCode::InvalidArgument, "virtual geometry: index out of range");

    VirtualGeometry vg;
    vg.vertex_count = static_cast<std::uint32_t>(mesh.vertices.size());
    vg.bounds = mesh.bounds();
    const float* positions = &mesh.vertices[0].position.x;
    const std::size_t vcount = mesh.vertices.size();

    // Vertices that share a position (attribute seams) act as one for grouping and locking.
    std::vector<unsigned int> remap(vcount);
    meshopt_generatePositionRemap(remap.data(), positions, vcount, kStride);

    std::vector<Pending> pending;
    add_meshlets(vg, mesh, mesh.indices, s, 0, {}, 0.0f, pending);

    const std::uint32_t attr_count = s.uv_weight > 0.0f ? 5u : 3u;
    const float weights[5] = {s.normal_weight, s.normal_weight, s.normal_weight, s.uv_weight, s.uv_weight};
    const float* attributes = &mesh.vertices[0].normal.x;
    const bool use_attributes = s.normal_weight > 0.0f || s.uv_weight > 0.0f;

    std::vector<int> owner(vcount);
    std::vector<unsigned char> locks(vcount);
    std::vector<unsigned int> part;
    std::vector<unsigned int> part_indices, part_counts;
    std::uint32_t level_index = 0;
    while (pending.size() > 1 && level_index + 1 < s.max_levels) {
        // Group neighbouring clusters.
        part_indices.clear();
        part_counts.clear();
        for (const Pending& p : pending) {
            const VirtualCluster& c = vg.clusters[p.cluster];
            part_counts.push_back(c.index_count);
            for (std::uint32_t k = 0; k < c.index_count; ++k) part_indices.push_back(remap[vg.indices[c.first_index + k]]);
        }
        part.assign(pending.size(), 0);
        std::size_t group_count = 1;
        if (pending.size() > s.group_size)
            group_count = meshopt_partitionClusters(part.data(), part_indices.data(), part_indices.size(), part_counts.data(),
                                                    part_counts.size(), positions, vcount, kStride, s.group_size);
        std::vector<std::vector<std::uint32_t>> groups(group_count);
        for (std::size_t i = 0; i < pending.size(); ++i) groups[part[i]].push_back(pending[i].cluster);

        // A vertex is on a group border when clusters of two groups use its position.
        std::fill(owner.begin(), owner.end(), -1);
        std::fill(locks.begin(), locks.end(), 0);
        for (std::size_t g = 0; g < groups.size(); ++g)
            for (std::uint32_t id : groups[g]) {
                const VirtualCluster& c = vg.clusters[id];
                for (std::uint32_t k = 0; k < c.index_count; ++k) {
                    const unsigned int r = remap[vg.indices[c.first_index + k]];
                    if (owner[r] == -1) owner[r] = static_cast<int>(g);
                    else if (owner[r] != static_cast<int>(g)) locks[r] = meshopt_SimplifyVertex_Lock;
                }
            }
        for (std::size_t v = 0; v < vcount; ++v) locks[v] = locks[remap[v]];

        std::vector<Pending> next;
        bool progressed = false;
        std::vector<std::uint32_t> merged, simplified;
        for (const auto& group : groups) {
            merged.clear();
            float child_error = 0.0f;
            std::uint8_t child_level = 0;
            std::vector<float> centres, radii;
            for (std::uint32_t id : group) {
                const VirtualCluster& c = vg.clusters[id];
                merged.insert(merged.end(), vg.indices.begin() + c.first_index,
                              vg.indices.begin() + c.first_index + c.index_count);
                child_error = std::max(child_error, c.error);
                child_level = std::max(child_level, c.level);
                centres.insert(centres.end(), {c.lod_bounds.x, c.lod_bounds.y, c.lod_bounds.z});
                radii.push_back(c.lod_bounds.w);
            }
            if (group.size() < 2) { // a lone cluster cannot be simplified against neighbours; retry next level
                next.push_back({group[0]});
                continue;
            }
            const auto target = static_cast<std::size_t>(static_cast<float>(merged.size() / 3) * s.reduction) * 3;
            simplified.resize(merged.size());
            float error = 0.0f;
            const unsigned int options = meshopt_SimplifySparse | meshopt_SimplifyErrorAbsolute;
            const std::size_t out =
                use_attributes
                    ? meshopt_simplifyWithAttributes(simplified.data(), merged.data(), merged.size(), positions, vcount,
                                                     kStride, attributes, kStride, weights, attr_count, locks.data(),
                                                     target, std::numeric_limits<float>::max(), options, &error)
                    : meshopt_simplifyWithAttributes(simplified.data(), merged.data(), merged.size(), positions, vcount,
                                                     kStride, nullptr, 0, nullptr, 0, locks.data(), target,
                                                     std::numeric_limits<float>::max(), options, &error);
            simplified.resize(out);
            vg.folds_removed += remove_folds(simplified, remap);
            const std::size_t kept = simplified.size();
            if (kept == 0 || static_cast<float>(kept) > static_cast<float>(merged.size()) * s.min_reduction) {
                for (std::uint32_t id : group) next.push_back({id}); // stays a root unless a later level succeeds
                continue;
            }
            progressed = true;
            const meshopt_Bounds gb = meshopt_computeSphereBounds(centres.data(), radii.size(), sizeof(float) * 3,
                                                                  radii.data(), sizeof(float));
            Vec4 group_sphere = sphere_of(gb);
            // computeSphereBounds is approximate: grow it until it contains every child sphere exactly.
            for (std::uint32_t id : group) {
                const Vec4 cs = vg.clusters[id].lod_bounds;
                const float need = length(cs.xyz() - group_sphere.xyz()) + cs.w;
                group_sphere.w = std::max(group_sphere.w, need * 1.0001f + 1e-7f);
            }
            const float group_error = std::max(error, child_error);
            const auto group_id = vg.group_count++;
            for (std::uint32_t id : group) {
                VirtualCluster& c = vg.clusters[id];
                c.parent_bounds = group_sphere;
                c.parent_error = group_error;
                c.group = group_id;
            }
            add_meshlets(vg, mesh, simplified, s, static_cast<std::uint8_t>(child_level + 1), group_sphere, group_error, next);
        }
        pending = std::move(next);
        ++level_index;
        if (!progressed) break;
    }
    // Clusters left pending are roots; give each its own group id.
    for (const Pending& p : pending) {
        VirtualCluster& c = vg.clusters[p.cluster];
        if (c.root()) c.group = vg.group_count++;
    }
    std::uint32_t max_level = 0;
    for (const VirtualCluster& c : vg.clusters) max_level = std::max<std::uint32_t>(max_level, c.level);
    vg.level_count = max_level + 1;
    return vg;
}

std::string validate_virtual_geometry(const VirtualGeometry& vg) {
    if (vg.clusters.empty()) return "no clusters";
    const float eps = 1e-4f * std::max(1.0f, length(vg.bounds.max - vg.bounds.min));
    std::vector<const VirtualCluster*> group_parent(vg.group_count, nullptr);
    std::size_t roots = 0;
    for (std::size_t i = 0; i < vg.clusters.size(); ++i) {
        const VirtualCluster& c = vg.clusters[i];
        const std::string at = "cluster " + std::to_string(i) + ": ";
        if (c.index_count == 0 || c.index_count % 3 != 0) return at + "index count is not a positive multiple of 3";
        if (std::uint64_t{c.first_index} + c.index_count > vg.indices.size()) return at + "index range out of bounds";
        for (std::uint32_t k = 0; k < c.index_count; ++k)
            if (vg.indices[c.first_index + k] >= vg.vertex_count) return at + "vertex index out of range";
        if (!(c.error >= 0.0f) || (c.level == 0 && c.error != 0.0f)) return at + "bad error";
        if (c.group >= vg.group_count) return at + "group out of range";
        if (c.root()) {
            ++roots;
            continue;
        }
        if (!(c.parent_error >= c.error)) return at + "parent error is smaller than the cluster's";
        if (!contains(c.parent_bounds, c.lod_bounds, eps)) return at + "parent sphere does not contain the cluster's";
        const VirtualCluster*& first = group_parent[c.group];
        if (!first) first = &c;
        else if (first->parent_error != c.parent_error || first->parent_bounds.x != c.parent_bounds.x ||
                 first->parent_bounds.w != c.parent_bounds.w)
            return at + "members of one group disagree on their parent";
    }
    if (roots == 0) return "no root clusters";
    return {};
}

namespace {

// Pixels covered by `error` measured from `sphere` (object space) under `view`.
float projected_error(const ClusterView& v, Vec4 sphere, float error, float scale) {
    if (error == 0.0f) return 0.0f;
    if (v.orthographic) return error * scale * v.pixels_per_unit;
    const Vec3 c = v.model.transform_point(sphere.xyz());
    const float d = length(c - v.eye) - sphere.w * scale;
    if (!(d > 1e-6f)) return std::numeric_limits<float>::infinity();
    return error * scale * v.pixels_per_unit / d;
}

} // namespace

void select_clusters(const VirtualGeometry& vg, const ClusterView& view, std::vector<std::uint32_t>& out,
                     ClusterSelectionStats* stats) {
    ClusterSelectionStats st;
    const Vec3 ax = view.model.c[0].xyz(), ay = view.model.c[1].xyz(), az = view.model.c[2].xyz();
    const float sx = length(ax), sy = length(ay), sz = length(az);
    const float scale = std::max({sx, sy, sz});
    const float min_scale = std::min({sx, sy, sz});
    // Cones are only meaningful when the transform keeps angles (uniform scale, no mirroring issues
    // for the orientation test since both apex and axis are transformed alike).
    const bool cones = view.backface_culling && !view.orthographic && min_scale > 0.0f && scale - min_scale <= 1e-3f * scale;
    for (std::size_t i = 0; i < vg.clusters.size(); ++i) {
        const VirtualCluster& c = vg.clusters[i];
        ++st.tested;
        if (projected_error(view, c.lod_bounds, c.error, scale) > view.error_pixels) continue;
        if (!c.root() && projected_error(view, c.parent_bounds, c.parent_error, scale) <= view.error_pixels) continue;
        if (view.frustum) {
            const Vec3 wc = view.model.transform_point(c.bounds.xyz());
            const float wr = c.bounds.w * scale;
            bool outside = false;
            for (const Vec4& p : view.frustum->planes)
                if (dot(p.xyz(), wc) + p.w < -wr * length(p.xyz())) {
                    outside = true;
                    break;
                }
            if (outside) {
                ++st.frustum_culled;
                continue;
            }
        }
        if (cones && c.cone_cutoff < 1.0f) {
            const Vec3 apex = view.model.transform_point(c.cone_apex);
            const Vec3 axis = normalize((view.model * Vec4(c.cone_axis, 0.0f)).xyz());
            const Vec3 to = apex - view.eye;
            const float len = length(to);
            if (len > 0.0f && dot(to, axis) >= c.cone_cutoff * len) {
                ++st.backface_culled;
                continue;
            }
        }
        out.push_back(static_cast<std::uint32_t>(i));
        ++st.selected;
        st.triangles += c.triangle_count();
    }
    if (stats) *stats = st;
}

bool attach_virtual_geometry(MeshData& mesh, std::size_t min_triangles, const VirtualGeometrySettings& settings) {
    if (mesh.skinned() || !mesh.morphs.empty() || mesh.triangle_count() < std::max<std::size_t>(min_triangles, 1)) return false;
    auto vg = build_virtual_geometry(mesh, settings);
    if (!vg) return false;
    mesh.virtual_geometry = std::make_shared<const VirtualGeometry>(std::move(vg).value());
    return true;
}

std::size_t cluster_runs(const VirtualGeometry& vg, std::span<const std::uint32_t> selection, std::uint32_t index_base,
                         std::vector<ClusterRun>& out) {
    std::size_t triangles = 0;
    for (std::uint32_t id : selection) {
        const VirtualCluster& c = vg.clusters[id];
        triangles += c.triangle_count();
        const std::uint32_t first = index_base + c.first_index;
        if (!out.empty() && out.back().first_index + out.back().index_count == first) out.back().index_count += c.index_count;
        else out.push_back({first, c.index_count});
    }
    return triangles;
}

void gather_cluster_indices(const VirtualGeometry& vg, std::span<const std::uint32_t> selection,
                            std::vector<std::uint32_t>& out) {
    for (std::uint32_t id : selection) {
        const VirtualCluster& c = vg.clusters[id];
        out.insert(out.end(), vg.indices.begin() + c.first_index, vg.indices.begin() + c.first_index + c.index_count);
    }
}

// --- Binary form -------------------------------------------------------------------------------
namespace {

constexpr std::uint32_t kMagic = 0x31475647u; // "GVG1"

void put(std::vector<std::uint8_t>& b, const void* p, std::size_t n) {
    const auto* s = static_cast<const std::uint8_t*>(p);
    b.insert(b.end(), s, s + n);
}
template <class T> void put(std::vector<std::uint8_t>& b, const T& v) { put(b, &v, sizeof(T)); }

struct Reader {
    std::span<const std::uint8_t> b;
    std::size_t at{0};
    bool get(void* p, std::size_t n) {
        if (n > b.size() - at) return false;
        std::memcpy(p, b.data() + at, n);
        at += n;
        return true;
    }
    template <class T> bool get(T& v) { return get(&v, sizeof(T)); }
};

struct PackedCluster {
    std::uint32_t first_index, index_count;
    float bounds[4], lod_bounds[4], error, parent_bounds[4], parent_error;
    float cone_apex[3], cone_axis[3], cone_cutoff;
    std::uint32_t group;
    std::uint32_t level;
};
static_assert(sizeof(PackedCluster) == 100);

} // namespace

std::vector<std::uint8_t> serialize_virtual_geometry(const VirtualGeometry& vg) {
    static_assert(std::endian::native == std::endian::little, "virtual geometry blobs are little-endian");
    std::vector<std::uint8_t> b;
    b.reserve(40 + vg.indices.size() * 4 + vg.clusters.size() * sizeof(PackedCluster));
    put(b, kMagic);
    put(b, kVirtualGeometryVersion);
    put(b, vg.vertex_count);
    put(b, vg.level_count);
    put(b, vg.group_count);
    put(b, vg.bounds.min);
    put(b, vg.bounds.max);
    put(b, static_cast<std::uint32_t>(vg.clusters.size()));
    put(b, static_cast<std::uint32_t>(vg.indices.size()));
    for (const VirtualCluster& c : vg.clusters) {
        PackedCluster p{};
        p.first_index = c.first_index;
        p.index_count = c.index_count;
        std::memcpy(p.bounds, &c.bounds, 16);
        std::memcpy(p.lod_bounds, &c.lod_bounds, 16);
        p.error = c.error;
        std::memcpy(p.parent_bounds, &c.parent_bounds, 16);
        p.parent_error = c.parent_error;
        std::memcpy(p.cone_apex, &c.cone_apex, 12);
        std::memcpy(p.cone_axis, &c.cone_axis, 12);
        p.cone_cutoff = c.cone_cutoff;
        p.group = c.group;
        p.level = c.level;
        put(b, p);
    }
    put(b, vg.indices.data(), vg.indices.size() * sizeof(std::uint32_t));
    return b;
}

Result<VirtualGeometry> deserialize_virtual_geometry(std::span<const std::uint8_t> bytes) {
    Reader r{bytes};
    std::uint32_t magic = 0, version = 0, clusters = 0, indices = 0;
    VirtualGeometry vg;
    if (!r.get(magic) || magic != kMagic) return make_error(ErrorCode::ParseError, "virtual geometry: bad magic");
    if (!r.get(version)) return make_error(ErrorCode::ParseError, "virtual geometry: truncated header");
    if (version != kVirtualGeometryVersion)
        return make_error(ErrorCode::VersionMismatch, "virtual geometry: unsupported version " + std::to_string(version));
    if (!r.get(vg.vertex_count) || !r.get(vg.level_count) || !r.get(vg.group_count) || !r.get(vg.bounds.min) ||
        !r.get(vg.bounds.max) || !r.get(clusters) || !r.get(indices))
        return make_error(ErrorCode::ParseError, "virtual geometry: truncated header");
    const std::size_t remaining = bytes.size() - r.at;
    if (std::uint64_t{clusters} * sizeof(PackedCluster) + std::uint64_t{indices} * 4 != remaining)
        return make_error(ErrorCode::ParseError, "virtual geometry: size does not match the header");
    vg.clusters.resize(clusters);
    for (VirtualCluster& c : vg.clusters) {
        PackedCluster p{};
        (void)r.get(p);
        if (p.level > 255) return make_error(ErrorCode::ParseError, "virtual geometry: bad level");
        c.first_index = p.first_index;
        c.index_count = p.index_count;
        std::memcpy(&c.bounds, p.bounds, 16);
        std::memcpy(&c.lod_bounds, p.lod_bounds, 16);
        c.error = p.error;
        std::memcpy(&c.parent_bounds, p.parent_bounds, 16);
        c.parent_error = p.parent_error;
        std::memcpy(&c.cone_apex, p.cone_apex, 12);
        std::memcpy(&c.cone_axis, p.cone_axis, 12);
        c.cone_cutoff = p.cone_cutoff;
        c.group = p.group;
        c.level = static_cast<std::uint8_t>(p.level);
    }
    vg.indices.resize(indices);
    (void)r.get(vg.indices.data(), vg.indices.size() * 4);
    if (std::string problem = validate_virtual_geometry(vg); !problem.empty())
        return make_error(ErrorCode::ParseError, "virtual geometry: " + problem);
    return vg;
}

} // namespace gamut::render
