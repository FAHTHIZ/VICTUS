// SPDX-License-Identifier: Apache-2.0
// CPU images: decode (PNG/JPEG/TGA/BMP/HDR via stb_image), PNG/HDR encode, mip generation,
// float (HDR) images and half-float conversion.
#pragma once
#include "gamut/core/fs.hpp"
#include "gamut/core/math.hpp"
#include "gamut/core/result.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace gamut::render {

struct Image {
    std::uint32_t width{0}, height{0};
    std::vector<std::uint8_t> pixels; // RGBA8, row-major, top row first
    [[nodiscard]] bool empty() const noexcept { return pixels.empty(); }
    [[nodiscard]] std::uint32_t pixel(std::uint32_t x, std::uint32_t y) const noexcept; // packed 0xAABBGGRR
};

// PNG, JPEG, TGA, BMP, GIF (first frame), PSD, PIC, PNM through stb_image, and WebP (lossy,
// lossless, with alpha; not animated) through libwebp (ADR-0802), and KTX2 with Basis Universal
// data (ETC1S, UASTC, XUASTC; HDR ones clamped to sRGB) through the Basis transcoder (ADR-0803).
// Always RGBA8.
[[nodiscard]] Result<Image> decode_image(std::span<const std::uint8_t> encoded);
// True when `encoded` starts with a WebP (RIFF/WEBP) header.
[[nodiscard]] bool is_webp_image(std::span<const std::uint8_t> encoded) noexcept;
// True when `encoded` starts with the KTX2 identifier.
[[nodiscard]] bool is_ktx2_image(std::span<const std::uint8_t> encoded) noexcept;

// Basis Universal KTX2 files hold GPU-transcodable data (ADR-0805): the cooker takes their own mip
// levels and transcodes block-compressed variants straight from them instead of re-encoding RGBA.
enum class Ktx2Target : std::uint8_t { RGBA8, BC1, BC3, BC7, ASTC4x4, ASTC6x6 };
struct Ktx2Info {
    std::uint32_t width{0}, height{0};
    std::uint32_t levels{0};      // stored mip levels; level i is max(1, width >> i) x max(1, height >> i)
    std::uint32_t block_width{4}; // Basis block size (4 for ETC1S/UASTC; 4..12 for XUASTC/ASTC LDR)
    std::uint32_t block_height{4};
    bool hdr{false};
    bool alpha{false};
    bool srgb{false};             // the file's transfer function
};
// Header facts of a Basis Universal KTX2 file (the same checks as decode_image: one 2D image, no
// cube map, array or video, sides up to 16384).
[[nodiscard]] Result<Ktx2Info> ktx2_info(std::span<const std::uint8_t> encoded);
// Transcodes stored levels [first, first + count) of a Basis Universal LDR KTX2 file. RGBA8 gives
// width * height * 4 bytes per level; block targets give rhi::mip_size_bytes-sized block data.
// Fails when the file is HDR, a level is missing or the transcoder cannot produce `target`.
[[nodiscard]] Result<std::vector<std::vector<std::uint8_t>>> transcode_ktx2_levels(std::span<const std::uint8_t> encoded,
                                                                                std::uint32_t first, std::uint32_t count,
                                                                                Ktx2Target target);
[[nodiscard]] Result<Image> load_image(const fs::Path& path);
[[nodiscard]] Result<std::vector<std::uint8_t>> encode_png(const Image& image);
[[nodiscard]] Status save_png(const fs::Path& path, const Image& image);
// Box-filtered mip chain (mip 0 = source). `srgb` filters in linear space.
[[nodiscard]] std::vector<Image> build_mip_chain(const Image& base, bool srgb);
// Fraction of texels whose alpha passes an alpha test at `cutoff` (alpha >= cutoff, 0..1).
[[nodiscard]] float alpha_coverage(const Image& image, float cutoff) noexcept;
// Coverage-preserving alpha mips (Castano 2010): rescales the alpha of chain[1..] so the fraction of
// texels passing an alpha test at `cutoff` matches chain[0]. Box-filtered alpha otherwise thins out
// with each level, so alpha-tested foliage and fences fade away as the camera zooms out. No-op
// when cutoff is outside (0, 1) or the chain has one level.
void preserve_alpha_coverage(std::span<Image> chain, float cutoff) noexcept;
[[nodiscard]] std::uint32_t mip_count(std::uint32_t width, std::uint32_t height) noexcept;
// High dynamic range images (linear RGBA float), e.g. Radiance .hdr environment maps.
struct ImageF {
    std::uint32_t width{0}, height{0};
    std::vector<float> pixels; // RGBA32F linear, row-major, top row first
    [[nodiscard]] bool empty() const noexcept { return pixels.empty(); }
    [[nodiscard]] math::Vec4 at(std::uint32_t x, std::uint32_t y) const noexcept;
};
// True when the encoded bytes are a floating-point format stb_image decodes as HDR (.hdr).
[[nodiscard]] bool is_hdr_image(std::span<const std::uint8_t> encoded) noexcept;
[[nodiscard]] Result<ImageF> decode_image_hdr(std::span<const std::uint8_t> encoded);
[[nodiscard]] Result<ImageF> load_image_hdr(const fs::Path& path);
// Radiance RGBE encoding (alpha dropped).
[[nodiscard]] Result<std::vector<std::uint8_t>> encode_hdr(const ImageF& image);
// Box-filters by integer factors until both sides fit `max_width` x `max_height`.
[[nodiscard]] ImageF downsample_to_fit(const ImageF& image, std::uint32_t max_width, std::uint32_t max_height);
// IEEE 754 binary16 conversion (round to nearest even, clamps to the finite range).
[[nodiscard]] std::uint16_t float_to_half(float f) noexcept;
[[nodiscard]] float half_to_float(std::uint16_t h) noexcept;
// RGBA16F bytes of an HDR image (for RGBA16_FLOAT textures).
[[nodiscard]] std::vector<std::uint8_t> to_rgba16f(const ImageF& image);

// Procedural checkerboard used by templates/tests.
[[nodiscard]] Image make_checker(std::uint32_t size, std::uint32_t cells, std::uint32_t a, std::uint32_t b);

} // namespace gamut::render
