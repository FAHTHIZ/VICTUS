// SPDX-License-Identifier: Apache-2.0
// Gamut MIMIC Groom skin binding (ADR-0974): grooms grown on a character's own mesh, with every
// guide root bound to the skin triangle it grew on and following that triangle as the mesh is
// skinned or morphed.
//
// The approach is the one Unreal Engine's Groom Binding ("Rigid" root interpolation) and AMD
// TressFX's triangle skinning use: a guide root keeps its triangle and barycentric coordinates;
// each frame the deformed triangle gives a position (the same barycentric point) and an
// orthonormal frame (first edge, face normal). The guide's rest shape is carried by the change
// of frame from rest to now, so a strand turns with the scalp under it rather than with one
// head transform. Only the vertices the guides' triangles use need deforming.
#pragma once
#include "gamut/core/math.hpp"
#include "gamut/core/result.hpp"
#include "gamut/groom/groom.hpp"
#include "gamut/groom/simulation.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace gamut::groom {

// The part of a larger mesh a groom grows on (for example the triangles of a body skinned to
// the head joint), as a compact Surface plus the source index of each of its vertices.
struct SurfaceSelection {
    Surface surface;
    std::vector<std::uint32_t> source_vertices; // surface vertex i is source vertex source_vertices[i]
};

// Keeps the triangles of a mesh whose three vertices all have `vertex_weight` >= `threshold`
// (an empty weight list keeps every triangle) and compacts them. `normals` may be empty.
// Errors when no triangle is kept or an index is out of range.
[[nodiscard]] Result<SurfaceSelection> select_surface(std::span<const math::Vec3> positions, std::span<const math::Vec3> normals,
                                                      std::span<const std::uint32_t> indices,
                                                      std::span<const float> vertex_weight, float threshold);

// Per-guide root binding of a layer to the surface it grew on.
struct Binding {
    std::vector<std::array<std::uint32_t, 3>> corners; // per guide: surface vertex indices of its triangle
    std::vector<math::Vec3> bary;                       // per guide: barycentric root position
    std::vector<math::Quat> rest_inverse;               // per guide: inverse of the rest triangle frame
    std::vector<math::Vec3> rest_root;                  // per guide: root position in the rest surface
    std::vector<math::Vec3> offset;                     // per guide: rest root minus its triangle point, in the triangle frame
    std::vector<std::uint32_t> vertices;                // ascending unique surface vertices the binding reads
    [[nodiscard]] std::size_t size() const noexcept { return corners.size(); }
};

// Binds every guide of `layer` to its triangle (Guide::triangle and Guide::bary, as grow_layer
// sets them) on `surface`, the rest pose it was grown on. Guides whose triangle is out of range
// or degenerate are bound to the nearest valid triangle by root distance. Errors when the
// surface has no usable triangle.
[[nodiscard]] Result<Binding> bind_layer(const Layer& layer, const Surface& surface);

// Root attachments for this frame: for each guide, the deformed root point and the rotation from
// its rest triangle frame to the deformed one. `deformed` holds the surface's vertex positions
// now (only Binding::vertices are read; same space as the result), `scale` the uniform scale of
// that space relative to the rest surface (1 when the surface is not scaled).
void bound_roots(const Binding& binding, std::span<const math::Vec3> deformed, float scale, std::vector<Attachment>& out);

// Morph targets (blend shapes) restricted to the surface vertices a binding reads, so the roots
// follow expressions and other shapes at a cost of the bound vertices only (ADR-0991). Built once
// per groom from the source mesh's targets; applied each frame before skinning.
struct MorphTargetView {
    std::span<const std::uint32_t> vertices; // ascending source mesh vertex indices
    std::span<const math::Vec3> positions;   // one position delta per entry of `vertices`
};
struct SurfaceMorphs {
    // Per kept target: surface vertex indices and their deltas. `target` is the source target
    // index each entry applies (targets that move no bound vertex are dropped).
    struct Target {
        std::uint32_t target{0};
        std::vector<std::uint32_t> vertices;
        std::vector<math::Vec3> deltas;
    };
    std::vector<Target> targets;
    [[nodiscard]] bool empty() const noexcept { return targets.empty(); }
};

// Keeps, of every target, the deltas of the vertices in `needed` (ascending surface vertex
// indices, e.g. the union of Binding::vertices) mapped through `selection.source_vertices`.
[[nodiscard]] SurfaceMorphs select_morphs(const SurfaceSelection& selection, std::span<const std::uint32_t> needed,
                                          std::span<const MorphTargetView> targets);

// Writes `rest` plus the weighted deltas (`weights` per source target; missing entries and
// non-finite weights count as 0, values are not clamped, as glTF) into `out` for the vertices in
// `needed`; other entries of `out` are left alone. Returns whether any delta was applied.
bool morph_surface(const SurfaceMorphs& morphs, std::span<const float> weights, std::span<const math::Vec3> rest,
                   std::span<const std::uint32_t> needed, std::vector<math::Vec3>& out);

// Rest guide points of a layer placed under per-guide attachments (what the simulation pulls
// toward), guide-major as guide_points(). With `roots` from bound_roots, the result follows the
// deformed surface.
void place_guides(const Layer& layer, std::span<const Attachment> roots, std::vector<math::Vec3>& out);

} // namespace gamut::groom
