// SPDX-License-Identifier: Apache-2.0
// Image comparison for compute results and visual regression (ADR-0508): decode/encode,
// resampling, SSIM and PSNR, and an amplified difference image. Metrics flag candidates; a
// person still looks at the images before a result is accepted into a project.
#pragma once
#include "victus/core/result.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace victus::compute {

struct Image {
    std::uint32_t width{0}, height{0};
    std::vector<std::uint8_t> rgba; // 8-bit RGBA, row major
    [[nodiscard]] bool empty() const noexcept { return width == 0 || height == 0; }
};

inline constexpr std::uint32_t kMaxImageSide = 16384;

// PNG, JPEG, TGA or BMP. Untrusted input: dimensions are checked before decoding.
[[nodiscard]] Result<Image> decode_image(std::span<const std::uint8_t> bytes);
[[nodiscard]] std::vector<std::uint8_t> encode_png(const Image& img);
// Bicubic (Catmull-Rom) and box (area average) resampling of all four channels.
[[nodiscard]] Image resize_bicubic(const Image& img, std::uint32_t width, std::uint32_t height);
[[nodiscard]] Image resize_box(const Image& img, std::uint32_t width, std::uint32_t height);

struct Similarity {
    double ssim{0};        // mean SSIM of luminance over 8x8 windows (1 = identical)
    double psnr{0};        // dB over RGB, 99 when identical
    double max_abs{0};     // largest per-channel difference, 0..255
    double changed{0};     // fraction of pixels with any RGB channel differing by more than `threshold`
};
// Both images must have the same size. `threshold` is in 0..255 units.
[[nodiscard]] Result<Similarity> compare(const Image& a, const Image& b, int threshold = 8);
// |a - b| per channel, multiplied by `gain` (alpha forced opaque), for inspection.
[[nodiscard]] Result<Image> difference_image(const Image& a, const Image& b, float gain = 8.0f);

} // namespace victus::compute
