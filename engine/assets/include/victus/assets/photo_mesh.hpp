// SPDX-License-Identifier: Apache-2.0
// Photo to mesh (ADR-0264): builds a textured, watertight 3D model from one photograph, with no
// machine learning and no network access.
//
// What one photo can and cannot give: the colours of every visible point are known exactly, so
// the model's front, seen from the photo's camera, reproduces the photo pixel for pixel. Depth is
// not in a single image; it is estimated from two classical cues:
//
//  1. Silhouette inflation. The subject is separated from its background (alpha channel, or the
//     border colour flood-filled), then the Poisson equation  lap(u) = -1  is solved inside the
//     silhouette with u = 0 on its outline. sqrt(4u) is exactly a hemisphere for a disc and a
//     half-cylinder for a long strip, so limbs, heads and bodies get round cross-sections whose
//     thickness follows their width (Igarashi et al., "Teddy", SIGGRAPH 1999; Dvoroznak et al.,
//     "Monster Mash", SIGGRAPH Asia 2020, use the same inflation idea).
//  2. Shading relief. High-pass filtered luminance becomes surface relief: dark creases sink,
//     lit ridges rise (the "bump from photo" approach of texture tools; a crude shape from
//     shading that assumes front lighting and uniform albedo). A tangent-space normal map is
//     derived from the same relief at full image resolution.
//
// For a true metric replica, several photos from around the subject are needed (photogrammetry:
// structure from motion plus multi-view stereo, e.g. COLMAP or Meshroom); that is out of scope here.
#pragma once
#include "victus/assets/cooked.hpp"
#include "victus/core/result.hpp"
#include "victus/render/image.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace victus::assets {

enum class PhotoMask : std::uint8_t {
    Auto,    // alpha when the photo has transparent pixels; border for a plain backdrop; else segment
    Alpha,   // alpha >= 50% is the subject
    Border,  // pixels connected to the image border and close to its median colour are background
    None,    // the whole frame is the subject (a relief panel)
    Segment, // GrabCut: colour models of the border (background) and centre, separated by a graph cut
};

struct PhotoMeshSettings {
    std::uint32_t resolution{256};   // grid vertices along the longer image side (16..2048)
    float width{1.0f};               // model size along the longer image side, metres
    float inflation{0.8f};           // silhouette roundness: 1 = round (a disc becomes a hemisphere), 0 = flat
    float detail{0.015f};            // shading relief depth, metres per unit of high-passed luminance
    float detail_radius{0.02f};      // high-pass radius, fraction of the longer image side
    bool invert_detail{false};       // lit areas sink instead of rising (backlit subjects)
    PhotoMask mask{PhotoMask::Auto};
    float background_tolerance{0.12f}; // Border mask: colour distance (0..1) that still counts as background
    float min_island{0.002f};        // foreground pieces smaller than this fraction of the image are dropped
    bool back{true};                 // close the model with an inflated back (watertight); false = front shell only
    float back_depth{0.6f};          // back thickness relative to the front's inflation
    bool normal_map{true};           // derive a tangent-space normal map from the relief
    float normal_strength{2.0f};
    bool unlit{false};               // material ignores lighting: the photo's own shading is shown as is
    std::string name{"Photo"};
};

struct PhotoMesh {
    CookedModel model;     // one node, one mesh, one material (base colour + optional normal map)
    render::Image mask;    // subject mask at the photo's resolution (white = subject)
    render::Image depth;   // grid depth preview, 8-bit grey (white = nearest)
    std::uint32_t grid_width{0}, grid_height{0};
    float coverage{0};     // fraction of the photo that is subject
    PhotoMask mask_used{PhotoMask::None};
    float max_depth{0};    // metres from the outline plane to the nearest front point
};

// Builds the model. Fails on an empty or tiny photo, invalid settings or an empty subject mask.
[[nodiscard]] Result<PhotoMesh> photo_to_mesh(const render::Image& photo, const PhotoMeshSettings& settings = {});

// Subject mask only (same rules as photo_to_mesh), one byte per pixel (255 = subject).
[[nodiscard]] std::vector<std::uint8_t> photo_subject_mask(const render::Image& photo, PhotoMask mode,
                                                           float tolerance, float min_island, PhotoMask* used = nullptr);

// GrabCut segmentation (Rother et al. 2004, with the Boykov-Kolmogorov max-flow): a band of
// `border` (fraction of the longer side) along the image edge is background, the rest is refined
// over `iterations` rounds of colour mixture fitting and graph cuts. Runs at up to 512 pixels on
// the longer side and returns a mask at the photo's size (255 = subject). Works when the subject
// does not touch the border band and differs in colour from what surrounds it.
[[nodiscard]] std::vector<std::uint8_t> segment_subject(const render::Image& photo, std::uint32_t iterations = 5,
                                                        float border = 0.03f);

// Solves lap(u) = -1 on the cells where `inside` is non-zero (u = 0 elsewhere and on the grid
// border) and returns sqrt(4u): the inflation height in cell units. Exposed for tests and tools.
[[nodiscard]] std::vector<float> inflate_silhouette(std::span<const std::uint8_t> inside, std::uint32_t width,
                                                    std::uint32_t height);

// Writes a single-mesh model with its base-colour and normal textures as a binary glTF (.glb):
// positions, normals, tangents, UVs, 32-bit indices, PNG images, KHR_materials_unlit when unlit.
[[nodiscard]] Result<std::vector<std::uint8_t>> encode_textured_glb(const CookedModel& model);
[[nodiscard]] Status save_textured_glb(const CookedModel& model, const fs::Path& path);

} // namespace victus::assets
