// SPDX-License-Identifier: Apache-2.0
// gzip decoding for the vendored MakeHuman assets (ADR-0423), delegated to libdeflate (MIT), a
// mature, fuzzed and fast DEFLATE implementation. Input is untrusted: the declared size (ISIZE)
// is bounded before allocating, and libdeflate verifies the CRC-32 and exact length.
#include "victus/human/human.hpp"

#include <libdeflate.h>

#include <memory>

namespace victus::human {

Result<std::vector<std::uint8_t>> gunzip(std::span<const std::uint8_t> data, std::size_t max_bytes) {
    if (data.size() < 18 || data[0] != 0x1f || data[1] != 0x8b) return make_error(ErrorCode::ParseError, "not a gzip file");
    const std::uint8_t* tail = data.data() + data.size() - 4;
    const std::size_t isize = tail[0] | (tail[1] << 8) | (tail[2] << 16) | (static_cast<std::size_t>(tail[3]) << 24);
    if (isize > max_bytes) return make_error(ErrorCode::LimitExceeded, "gzip: decompressed size exceeds the limit");
    std::unique_ptr<libdeflate_decompressor, decltype(&libdeflate_free_decompressor)> d(libdeflate_alloc_decompressor(),
                                                                                      &libdeflate_free_decompressor);
    if (!d) return make_error(ErrorCode::OutOfMemory, "gzip: cannot allocate a decompressor");
    std::vector<std::uint8_t> out(isize);
    std::size_t in_used = 0, out_size = 0;
    const libdeflate_result r =
        libdeflate_gzip_decompress_ex(d.get(), data.data(), data.size(), out.data(), out.size(), &in_used, &out_size);
    if (r != LIBDEFLATE_SUCCESS || out_size != isize) return make_error(ErrorCode::ParseError, "gzip: damaged or truncated data");
    if (in_used != data.size()) return make_error(ErrorCode::ParseError, "gzip: trailing data after the member");
    return out;
}

} // namespace victus::human
