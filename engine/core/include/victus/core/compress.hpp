// SPDX-License-Identifier: Apache-2.0
// One-shot zstd compression for engine files (save games, ADR-0275). A frame always records its
// decompressed size, so a reader can refuse an oversized frame before allocating for it.
#pragma once
#include "victus/core/result.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace victus {

// True when `bytes` starts with the zstd frame magic number (28 B5 2F FD).
[[nodiscard]] bool is_zstd_frame(std::span<const std::uint8_t> bytes) noexcept;
[[nodiscard]] inline bool is_zstd_frame(std::string_view bytes) noexcept {
    return is_zstd_frame({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
}

// Compresses `bytes` into one zstd frame with a content checksum. `level` is clamped to 1..19.
[[nodiscard]] std::vector<std::uint8_t> zstd_compress(std::span<const std::uint8_t> bytes, int level = 3);
[[nodiscard]] inline std::vector<std::uint8_t> zstd_compress(std::string_view bytes, int level = 3) {
    return zstd_compress({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()}, level);
}

// Decompresses exactly one frame. Fails (ParseError) on a damaged or truncated frame, trailing
// bytes, a checksum mismatch or a frame without a recorded size, and (LimitExceeded) when the
// decompressed size exceeds `max_bytes`.
[[nodiscard]] Result<std::string> zstd_decompress(std::span<const std::uint8_t> frame, std::uint64_t max_bytes);
[[nodiscard]] inline Result<std::string> zstd_decompress(std::string_view frame, std::uint64_t max_bytes) {
    return zstd_decompress({reinterpret_cast<const std::uint8_t*>(frame.data()), frame.size()}, max_bytes);
}

} // namespace victus
