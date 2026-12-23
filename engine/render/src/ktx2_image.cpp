// SPDX-License-Identifier: Apache-2.0
// KTX2 / Basis Universal textures (ADR-0803): ETC1S (BasisLZ), UASTC and XUASTC LDR files are
// transcoded to RGBA8, UASTC HDR and ASTC HDR files to linear RGBA float, on the CPU with the
// Basis Universal transcoder. The result is cooked like any other image (mips, block compression,
// streaming), so no GPU transcode target is needed at run time.
#include "ktx2_image.hpp"

#include <cmath>
#include <cstring>
#include <format>
#include <mutex>

#include "basisu_transcoder.h"

namespace gamut::render::detail {

namespace {

constexpr std::uint8_t kKtx2Identifier[12] = {0xAB, 'K', 'T', 'X', ' ', '2', '0', 0xBB, '\r', '\n', 0x1A, '\n'};
// Largest texture side Gamut cooks (assets kMaxTextureDim).
constexpr std::uint32_t kMaxSide = 16384;

void init_once() {
    static std::once_flag once;
    std::call_once(once, [] { basist::basisu_transcoder_init(); });
}

// Opens `encoded` and checks the parts Gamut can import: a Basis Universal payload, one 2D image
// (no cube map, array or video), a sane size. On success the transcoder is ready for level 0.
Result<void> open(basist::ktx2_transcoder& t, std::span<const std::uint8_t> encoded) {
    init_once();
    if (encoded.size() > 0xffffffffu) return make_error(ErrorCode::ParseError, "KTX2 decode failed: file is larger than 4 GiB");
    if (!t.init(encoded.data(), static_cast<std::uint32_t>(encoded.size())))
        return make_error(ErrorCode::ParseError,
                          "KTX2 decode failed: corrupt file, or not Basis Universal (only ETC1S, UASTC and XUASTC "
                          "KTX2 files are supported, not raw GPU formats)");
    if (t.get_width() == 0 || t.get_height() == 0 || t.get_width() > kMaxSide || t.get_height() > kMaxSide)
        return make_error(ErrorCode::ParseError,
                          std::format("KTX2 decode failed: unsupported size {}x{}", t.get_width(), t.get_height()));
    if (t.get_faces() != 1) return make_error(ErrorCode::ParseError, "KTX2 decode failed: cube maps are not supported as textures");
    if (t.get_layers() > 1) return make_error(ErrorCode::ParseError, "KTX2 decode failed: texture arrays and videos are not supported");
    if (!t.start_transcoding()) return make_error(ErrorCode::ParseError, "KTX2 decode failed: corrupt Basis Universal data");
    return {};
}

} // namespace

bool is_ktx2(std::span<const std::uint8_t> encoded) noexcept {
    return encoded.size() >= sizeof kKtx2Identifier && std::memcmp(encoded.data(), kKtx2Identifier, sizeof kKtx2Identifier) == 0;
}

bool ktx2_is_hdr(std::span<const std::uint8_t> encoded) noexcept {
    if (!is_ktx2(encoded) || encoded.size() > 0xffffffffu) return false;
    init_once();
    basist::ktx2_transcoder t;
    return t.init(encoded.data(), static_cast<std::uint32_t>(encoded.size())) && t.is_hdr();
}

Result<Image> decode_ktx2(std::span<const std::uint8_t> encoded) {
    basist::ktx2_transcoder t;
    if (auto opened = open(t, encoded); !opened) return std::move(opened).error();
    if (t.is_hdr())
        return make_error(ErrorCode::ParseError, "KTX2 decode failed: HDR file where an LDR image was expected");
    Image img;
    img.width = t.get_width();
    img.height = t.get_height();
    img.pixels.resize(std::size_t{img.width} * img.height * 4);
    if (!t.transcode_image_level(0, 0, 0, img.pixels.data(), img.width * img.height,
                                 basist::transcoder_texture_format::cTFRGBA32, 0, img.width, img.height))
        return make_error(ErrorCode::ParseError, "KTX2 decode failed: corrupt Basis Universal image data");
    return img;
}

Result<ImageF> decode_ktx2_hdr(std::span<const std::uint8_t> encoded) {
    basist::ktx2_transcoder t;
    if (auto opened = open(t, encoded); !opened) return std::move(opened).error();
    const std::uint32_t w = t.get_width(), h = t.get_height();
    ImageF img;
    img.width = w;
    img.height = h;
    img.pixels.resize(std::size_t{w} * h * 4);
    if (!t.is_hdr()) {
        // An LDR file read as HDR: sRGB-decode it like stb_image does for LDR sources.
        auto ldr = decode_ktx2(encoded);
        if (!ldr) return std::move(ldr).error();
        const bool srgb = t.is_srgb();
        for (std::size_t i = 0; i < img.pixels.size(); ++i) {
            const float v = static_cast<float>(ldr->pixels[i]) / 255.0f;
            img.pixels[i] = (i % 4 == 3 || !srgb) ? v : std::pow(v, 2.2f);
        }
        return img;
    }
    std::vector<std::uint16_t> half(std::size_t{w} * h * 4);
    if (!t.transcode_image_level(0, 0, 0, half.data(), w * h, basist::transcoder_texture_format::cTFRGBA_HALF, 0, w, h))
        return make_error(ErrorCode::ParseError, "KTX2 decode failed: corrupt Basis Universal HDR image data");
    for (std::size_t i = 0; i < half.size(); ++i) {
        const float f = half_to_float(half[i]);
        // Untrusted input, as for .hdr files: no NaN, infinity or negative texels.
        img.pixels[i] = !std::isfinite(f) || f < 0.0f ? 0.0f : std::min(f, 65000.0f);
    }
    return img;
}

} // namespace gamut::render::detail
