// SPDX-License-Identifier: Apache-2.0
// KTX2 / Basis Universal decoding behind render::decode_image and decode_image_hdr (ADR-0803).
#pragma once

#include "gamut/render/image.hpp"

#include <cstdint>
#include <span>

namespace gamut::render::detail {

[[nodiscard]] bool is_ktx2(std::span<const std::uint8_t> encoded) noexcept;
// A KTX2 file holding UASTC HDR / ASTC HDR data (decode with decode_ktx2_hdr).
[[nodiscard]] bool ktx2_is_hdr(std::span<const std::uint8_t> encoded) noexcept;
[[nodiscard]] Result<Image> decode_ktx2(std::span<const std::uint8_t> encoded);
[[nodiscard]] Result<ImageF> decode_ktx2_hdr(std::span<const std::uint8_t> encoded);

} // namespace gamut::render::detail
