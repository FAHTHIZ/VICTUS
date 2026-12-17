// SPDX-License-Identifier: Apache-2.0
#include "victus/core/compress.hpp"

#include <zstd.h>

#include <algorithm>
#include <format>

namespace victus {

bool is_zstd_frame(std::span<const std::uint8_t> b) noexcept {
    return b.size() >= 4 && b[0] == 0x28 && b[1] == 0xB5 && b[2] == 0x2F && b[3] == 0xFD;
}

std::vector<std::uint8_t> zstd_compress(std::span<const std::uint8_t> bytes, int level) {
    std::vector<std::uint8_t> out(ZSTD_compressBound(bytes.size()));
    ZSTD_CCtx* cctx = ZSTD_createCCtx();
    if (!cctx) return {};
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_compressionLevel, std::clamp(level, 1, 19));
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_contentSizeFlag, 1);
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_checksumFlag, 1);
    const std::size_t n = ZSTD_compress2(cctx, out.data(), out.size(), bytes.data(), bytes.size());
    ZSTD_freeCCtx(cctx);
    if (ZSTD_isError(n)) return {};
    out.resize(n);
    return out;
}

Result<std::string> zstd_decompress(std::span<const std::uint8_t> frame, std::uint64_t max_bytes) {
    if (!is_zstd_frame(frame)) return make_error(ErrorCode::ParseError, "not a zstd frame");
    const unsigned long long size = ZSTD_getFrameContentSize(frame.data(), frame.size());
    if (size == ZSTD_CONTENTSIZE_ERROR) return make_error(ErrorCode::ParseError, "damaged zstd frame header");
    if (size == ZSTD_CONTENTSIZE_UNKNOWN) return make_error(ErrorCode::ParseError, "zstd frame without a content size");
    if (size > max_bytes)
        return make_error(ErrorCode::LimitExceeded, std::format("compressed data expands to {} bytes (limit {})", size, max_bytes));
    if (ZSTD_findFrameCompressedSize(frame.data(), frame.size()) != frame.size())
        return make_error(ErrorCode::ParseError, "truncated zstd frame or trailing bytes");
    std::string out(static_cast<std::size_t>(size), '\0');
    const std::size_t n = ZSTD_decompress(out.data(), out.size(), frame.data(), frame.size());
    if (ZSTD_isError(n)) return make_error(ErrorCode::ParseError, std::format("zstd: {}", ZSTD_getErrorName(n)));
    if (n != out.size()) return make_error(ErrorCode::ParseError, "zstd frame size mismatch");
    return out;
}

} // namespace victus
