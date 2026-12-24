// SPDX-License-Identifier: Apache-2.0
// Built-in particle textures (ADR-0987): procedurally generated flipbooks that ship with the
// engine, so smoke and fire look like smoke and fire without importing a texture.
#pragma once

#include "gamut/render/image.hpp"

#include <cstdint>

namespace gamut::render {

enum class BuiltinParticleTexture : std::uint8_t {
    SoftDisc = 0, // 64x64 white disc, smooth alpha falloff (the default)
    Smoke = 1,    // 4x4 flipbook, 64 px frames: a billowing puff that spreads and thins over its life
    Flame = 2,    // 4x4 flipbook, 64 px frames: a licking tongue of flame, bright core, flickering tip
};

inline constexpr std::uint32_t kBuiltinFlipbookGrid = 4;  // columns = rows for Smoke and Flame
inline constexpr std::uint32_t kBuiltinFlipbookFrame = 64; // pixels per frame side

// RGBA8 image of a built-in texture, generated on the CPU from integer-hashed value noise (no
// random state, so every run produces the same image). Colour is white or near-white so emitter
// colours tint it; the shape is in alpha (and, for smoke, a little self-shadowing in RGB).
[[nodiscard]] Image make_builtin_particle_texture(BuiltinParticleTexture kind);

} // namespace gamut::render
