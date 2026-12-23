// SPDX-License-Identifier: Apache-2.0
#pragma once
// Octahedral impostors (ADR-0956): a mesh baked from a grid of directions over the upper
// hemisphere into one atlas, drawn far away as a single camera-facing quad that blends the three
// baked views nearest the viewing direction. The technique follows Ryan Brucks' "Octahedral
// Impostors" (2018) and the MIT-licensed Godot-Octahedral-Impostors add-on
// (github.com/wojtekpil/Godot-Octahedral-Impostors); the code here is Gamut's own.
//
// Frames: frame (i, j) of an N x N grid looks at the object from hemi_octahedral_decode(g) with
// g = (i, j) / (N - 1) * 2 - 1, so the grid's edge frames are horizon views and the centre one
// looks straight down. Frame (i, j) occupies atlas column i, row j (rows from the top). Within a
// frame the object's bounding sphere fills the square: x along impostor_basis().right, y along
// .up, both in [-1, 1] sphere radii. The CPU bake and impostor_surface_code() share this layout.

#include "gamut/core/math.hpp"
#include "gamut/core/result.hpp"
#include "gamut/render/image.hpp"
#include "gamut/render/mesh.hpp"

#include <cstdint>
#include <span>
#include <string_view>

namespace gamut::render {

// Upper-hemisphere octahedral mapping: a unit direction with y >= 0 (lower ones are clamped to
// the horizon) to a point of [-1, 1]^2, and back.
[[nodiscard]] math::Vec2 hemi_octahedral_encode(math::Vec3 direction) noexcept;
[[nodiscard]] math::Vec3 hemi_octahedral_decode(math::Vec2 grid) noexcept;

// Right and up of the view from `towards_viewer` (unit, object to viewer): right is horizontal
// (y up), up completes a right-handed frame. Straight down views use +x as right.
struct ImpostorBasis {
    math::Vec3 right{1, 0, 0}, up{0, 1, 0};
};
[[nodiscard]] ImpostorBasis impostor_basis(math::Vec3 towards_viewer) noexcept;

struct ImpostorBakeSettings {
    std::uint32_t frames{8};      // N: N x N views (2..16)
    std::uint32_t frame_size{64}; // pixels per frame edge (8..512, rounded up to a power of two)
    std::uint32_t supersample{2}; // rasterised at frame_size * supersample, box-filtered down (1..4)
};

// What the bake shades a mesh with: base colour times vertex colour times an optional sRGB RGBA8
// texture sampled at the mesh uvs (uv_scale/uv_offset as in Material). With alpha_cutoff > 0,
// texels below it are holes (leaf cards); otherwise every triangle is solid.
struct ImpostorLook {
    math::Color base_color{1, 1, 1, 1}; // linear
    const Image* base_color_texture{nullptr};
    math::Vec2 uv_scale{1, 1}, uv_offset{0, 0};
    float alpha_cutoff{0.0f};
};

struct ImpostorAtlas {
    std::uint32_t frames{0}, frame_size{0};
    // (frames * frame_size)^2 RGBA8 each. albedo: sRGB colour, alpha = coverage (colours dilated
    // into empty texels so filtering does not darken edges). normal: the surface normal in the
    // frame's view basis (x right, y up, z towards the viewer) as n * 0.5 + 0.5; alpha = depth
    // towards the viewer, 0.5 at the sphere centre, 0 and 1 one radius behind / in front.
    Image albedo, normal;
    math::Vec3 center;    // bounding sphere of the mesh, object space
    float radius{0.0f};
    std::uint32_t triangles{0}; // triangles rasterised per frame
    [[nodiscard]] float coverage() const noexcept; // share of atlas texels with alpha >= 0.5
};

// Rasterises `mesh` (LOD 0) on the CPU into an impostor atlas. Fails for an empty mesh or
// settings out of range. Deterministic: the same input always gives the same bytes.
[[nodiscard]] Result<ImpostorAtlas> bake_impostor(const MeshData& mesh, const ImpostorLook& look = {},
                                                  const ImpostorBakeSettings& settings = {});

// The quad an impostor draws with: four vertices with uvs at the corners of [0, 1]^2 whose
// positions span the bounding sphere's cube (so culling sees the sphere's bounds); the vertex
// function places the corners facing the viewer from the uvs alone.
[[nodiscard]] MeshData impostor_quad(math::Vec3 center, float radius);

// Surface shader code (vertex() and surface(), ADR-0170/0171) that draws impostor_quad() with an
// atlas: parameters `impostor_sphere` (centre xyz, radius) and `impostor_frames` (N), textures
// `impostor_albedo` and `impostor_normal`. In shadow passes the quad faces the light and its uvs
// address the nearest frame directly, so the alpha-tested shadow uses the baked silhouette.
[[nodiscard]] std::string_view impostor_surface_code() noexcept;

} // namespace gamut::render
