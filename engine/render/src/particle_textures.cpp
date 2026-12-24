// SPDX-License-Identifier: Apache-2.0
#include "gamut/render/particle_textures.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gamut::render {

namespace {

// Lattice value noise from an integer hash (no transcendental functions).
float lattice(std::int32_t x, std::int32_t y, std::uint32_t seed) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 0x8da6b343u ^ static_cast<std::uint32_t>(y) * 0xd8163841u ^ seed * 0xcb1ab31fu;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xFFFFu) / 65535.0f;
}

float smooth(float t) { return t * t * (3.0f - 2.0f * t); }

float value_noise(float x, float y, std::uint32_t seed) {
    const float fx = std::floor(x), fy = std::floor(y);
    const auto ix = static_cast<std::int32_t>(fx), iy = static_cast<std::int32_t>(fy);
    const float tx = smooth(x - fx), ty = smooth(y - fy);
    const float a = lattice(ix, iy, seed), b = lattice(ix + 1, iy, seed);
    const float c = lattice(ix, iy + 1, seed), d = lattice(ix + 1, iy + 1, seed);
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
}

// Four octaves, 0..1.
float fbm(float x, float y, std::uint32_t seed) {
    float sum = 0.0f, amp = 0.5f, norm = 0.0f;
    for (std::uint32_t o = 0; o < 4; ++o) {
        sum += value_noise(x, y, seed + o * 101u) * amp;
        norm += amp;
        amp *= 0.5f;
        x = x * 2.03f + 17.1f;
        y = y * 2.03f + 9.7f;
    }
    return sum / norm;
}

float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }

std::uint8_t to_byte(float v) { return static_cast<std::uint8_t>(clamp01(v) * 255.0f + 0.5f); }

Image soft_disc() {
    Image disc;
    disc.width = disc.height = 64;
    disc.pixels.resize(64 * 64 * 4);
    for (std::uint32_t y = 0; y < 64; ++y)
        for (std::uint32_t x = 0; x < 64; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f) / 32.0f - 1.0f, dy = (static_cast<float>(y) + 0.5f) / 32.0f - 1.0f;
            const float f = std::max(0.0f, 1.0f - (dx * dx + dy * dy));
            std::uint8_t* px = disc.pixels.data() + (y * 64 + x) * 4;
            px[0] = px[1] = px[2] = 255;
            px[3] = to_byte(f * f);
        }
    return disc;
}

template <typename Shade>
Image flipbook(Shade&& shade) {
    constexpr std::uint32_t g = kBuiltinFlipbookGrid, f = kBuiltinFlipbookFrame, side = g * f;
    Image img;
    img.width = img.height = side;
    img.pixels.resize(static_cast<std::size_t>(side) * side * 4);
    for (std::uint32_t frame = 0; frame < g * g; ++frame) {
        const float t = static_cast<float>(frame) / static_cast<float>(g * g);
        const std::uint32_t ox = (frame % g) * f, oy = (frame / g) * f;
        for (std::uint32_t y = 0; y < f; ++y)
            for (std::uint32_t x = 0; x < f; ++x) {
                // u, v in -1..1, v = +1 at the top of the frame
                const float u = (static_cast<float>(x) + 0.5f) / (f * 0.5f) - 1.0f;
                const float v = 1.0f - (static_cast<float>(y) + 0.5f) / (f * 0.5f);
                float rgb = 1.0f, a = 0.0f;
                shade(u, v, t, rgb, a);
                // The outermost texel ring stays clear so bilinear filtering never bleeds a
                // neighbouring frame in.
                if (x == 0 || y == 0 || x == f - 1 || y == f - 1) a = 0.0f;
                std::uint8_t* px = img.pixels.data() + (static_cast<std::size_t>(oy + y) * side + ox + x) * 4;
                px[0] = px[1] = px[2] = to_byte(rgb);
                px[3] = to_byte(a);
            }
    }
    return img;
}

// Smoke runs once over a particle's life: frame 0 is a dense, compact puff; the last frame a wide,
// thin wisp breaking apart.
void smoke(float u, float v, float t, float& rgb, float& a) {
    const float radius = 0.86f + 0.12f * t;
    // Large billows plus a little finer detail; both drift with t so successive frames morph.
    const float n = fbm(u * 1.3f + 3.0f + t * 0.6f, v * 1.3f - t * 0.9f + 5.0f, 7u);
    // A lumpy outline: the billows push the edge in and out.
    const float r2 = (u * u + v * v) / (radius * radius) * (1.25f - 0.6f * n);
    if (r2 >= 1.0f) return;
    const float fall = 1.0f - r2;
    const float detail = fbm(u * 3.2f + t * 1.2f, v * 3.2f + 11.0f, 31u);
    const float density = 1.0f - 0.55f * t;
    const float body = fall * (0.45f + 0.95f * n) + 0.18f * (detail - 0.5f) - 0.1f - 0.25f * t * (1.0f - n);
    a = clamp01(body * 1.7f) * density;
    // Billows lit from above: lighter on top and on noise crests, darker underneath.
    rgb = clamp01(0.7f + 0.2f * v + 0.25f * (n - 0.5f));
}

// Flame loops (play it with flipbook_fps): two noise fields scrolling upward are cross-faded so
// the last frame flows into the first.
void flame(float u, float v, float t, float& rgb, float& a) {
    const float h = (v + 1.0f) * 0.5f; // 0 at the base, 1 at the top
    auto field = [&](float phase) {
        return fbm(u * 2.4f + 1.7f, h * 2.6f - phase * 2.6f + 4.0f, 53u);
    };
    const float n = field(t) * (1.0f - t) + field(t - 1.0f) * t;
    const float sway = (n - 0.5f) * 0.55f * h;
    const float x = u + sway;
    const float width = 0.58f * std::sqrt(clamp01(1.0f - h)) * (0.65f + 0.35f * (1.0f - h)) + 0.02f;
    const float across = clamp01(1.0f - std::abs(x) / width);
    const float base = clamp01(h * 6.0f); // rounded bottom
    const float tip = clamp01(1.15f - h * 1.25f + (n - 0.5f) * 1.2f);
    const float body = across * base * tip;
    a = clamp01(body * 1.5f);
    // Hot core (white) fading to a dimmer rim, so a tint reads as a gradient.
    rgb = clamp01(0.55f + 0.45f * across * across);
}

} // namespace

Image make_builtin_particle_texture(BuiltinParticleTexture kind) {
    switch (kind) {
    case BuiltinParticleTexture::Smoke: return flipbook(smoke);
    case BuiltinParticleTexture::Flame: return flipbook(flame);
    case BuiltinParticleTexture::SoftDisc: break;
    }
    return soft_disc();
}

} // namespace gamut::render
