// SPDX-License-Identifier: Apache-2.0
// Building packed sprite atlases from loose images (ADR-0496): packs RGBA images into one atlas
// image and a packed SpriteSheet whose frames are named after the inputs.
#pragma once

#include "victus/animation/sprite.hpp"
#include "victus/core/result.hpp"
#include "victus/render/image.hpp"

#include <span>
#include <string>
#include <vector>

namespace victus::assets {

struct AtlasInput {
    std::string name;     // frame name (unique; e.g. the file stem)
    render::Image image;  // RGBA8
};

struct AtlasPackOptions {
    std::uint32_t padding{2};       // transparent pixels between frames and around the border
    std::uint32_t max_size{4096};   // largest atlas side
    bool extrude{true};             // repeat each frame's edge pixels into its padding (no bleeding)
    float pixels_per_unit{0};       // stored on the sheet (0 = keep the Sprite's size)
    float fps{10.0f};               // fps of the generated clips
};

struct PackedAtlas {
    render::Image image;
    animation::SpriteSheet sheet;   // texture left nil: set it once the atlas image is imported
};

// Frames keep input order. Clips: numbered names ("run_01", "run_02") group into clips by
// prefix, otherwise one "default" clip over every frame.
[[nodiscard]] Result<PackedAtlas> pack_sprite_atlas(std::span<const AtlasInput> inputs, const AtlasPackOptions& options = {});

} // namespace victus::assets
