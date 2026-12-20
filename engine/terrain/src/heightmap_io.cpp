// SPDX-License-Identifier: Apache-2.0
// Heightmap import and export (Studio gap audit T1): 16-bit and 8-bit grayscale PNG and raw
// little-endian 16-bit (.r16/.raw), the formats World Machine, Gaea, Houdini, Unity and Unreal
// exchange. Untrusted input: sizes are checked before decoding and every decoder error is reported.
#include "victus/terrain/terrain.hpp"
#include "victus/core/fs.hpp"
#include "victus/core/zip.hpp"
#include "stb_static.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>

namespace victus::terrain {
namespace {
Error bad(std::string message) { return make_error(ErrorCode::ParseError, "heightmap: " + std::move(message)); }

bool is_square_power_plus_one(std::uint32_t n) noexcept { return valid_resolution(n); }

std::string lower_ext(const std::filesystem::path& p) {
    std::string e = p.extension().string();
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return e;
}

void put_be32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<std::uint8_t>(v >> s));
}

void put_chunk(std::vector<std::uint8_t>& out, const char type[4], std::span<const std::uint8_t> data) {
    put_be32(out, static_cast<std::uint32_t>(data.size()));
    const std::size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    put_be32(out, zip::crc32(std::span<const std::uint8_t>(out.data() + start, out.size() - start)));
}
} // namespace

HeightmapFormat heightmap_format_for(const std::filesystem::path& path) noexcept {
    const std::string e = lower_ext(path);
    if (e == ".png") return HeightmapFormat::Png;
    if (e == ".r16" || e == ".raw") return HeightmapFormat::Raw16;
    return HeightmapFormat::Auto;
}

std::uint32_t nearest_resolution(std::uint32_t size) noexcept {
    std::uint32_t best = kMinResolution;
    for (std::uint32_t r = kMinResolution; r <= kMaxResolution; r = (r - 1) * 2 + 1) {
        const auto d = [&](std::uint32_t x) { return x > size ? x - size : size - x; };
        if (d(r) <= d(best)) best = r; // ties go to the larger resolution
    }
    return best;
}

Result<HeightImage> decode_heightmap(std::span<const std::uint8_t> bytes, HeightmapFormat format) {
    if (bytes.empty()) return bad("the file is empty");
    if (format == HeightmapFormat::Auto)
        format = bytes.size() >= 8 && std::memcmp(bytes.data(), "\x89PNG\r\n\x1a\n", 8) == 0 ? HeightmapFormat::Png : HeightmapFormat::Raw16;
    HeightImage img;
    if (format == HeightmapFormat::Raw16) {
        if (bytes.size() % 2 != 0) return bad("a 16-bit raw file has an even number of bytes");
        const std::size_t samples = bytes.size() / 2;
        const auto side = static_cast<std::uint32_t>(std::llround(std::sqrt(static_cast<double>(samples))));
        if (static_cast<std::size_t>(side) * side != samples)
            return bad(std::format("{} samples is not a square; raw heightmaps must be N x N 16-bit samples", samples));
        if (side < 2 || side > kMaxHeightmapSize) return bad(std::format("{0} x {0} is outside 2..{1}", side, kMaxHeightmapSize));
        img.width = img.height = side;
        img.samples.resize(samples);
        for (std::size_t i = 0; i < samples; ++i)
            img.samples[i] = static_cast<std::uint16_t>(bytes[2 * i] | (bytes[2 * i + 1] << 8)); // little endian
        return img;
    }
    if (bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return bad("the file is too large");
    int w = 0, h = 0, comp = 0;
    const auto* data = reinterpret_cast<const stbi_uc*>(bytes.data());
    const int len = static_cast<int>(bytes.size());
    if (!stbi_info_from_memory(data, len, &w, &h, &comp)) return bad(std::string("not a readable PNG (") + stbi_failure_reason() + ")");
    if (w < 2 || h < 2 || w > static_cast<int>(kMaxHeightmapSize) || h > static_cast<int>(kMaxHeightmapSize))
        return bad(std::format("{} x {} is outside 2..{}", w, h, kMaxHeightmapSize));
    stbi_us* px = stbi_load_16_from_memory(data, len, &w, &h, &comp, 1); // grey; colour images use luminance
    if (!px) return bad(std::string("PNG decode failed (") + stbi_failure_reason() + ")");
    img.width = static_cast<std::uint32_t>(w);
    img.height = static_cast<std::uint32_t>(h);
    img.samples.assign(px, px + static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
    stbi_image_free(px);
    return img;
}

void apply_heightmap(Heightfield& hf, const HeightImage& img, const HeightmapImport& settings) {
    if (hf.empty() || img.width < 2 || img.height < 2 || img.samples.size() != static_cast<std::size_t>(img.width) * img.height) return;
    const float lo = std::clamp(settings.min_height, 0.0f, 1.0f);
    const float hi = std::clamp(settings.max_height, lo, 1.0f);
    const auto at = [&](std::uint32_t x, std::uint32_t y) {
        const std::uint32_t row = settings.flip_rows ? img.height - 1 - y : y;
        return static_cast<float>(img.samples[static_cast<std::size_t>(row) * img.width + x]) / 65535.0f;
    };
    const std::uint32_t n = hf.resolution;
    for (std::uint32_t z = 0; z < n; ++z) {
        const float fy = static_cast<float>(z) * static_cast<float>(img.height - 1) / static_cast<float>(n - 1);
        const auto y0 = std::min(static_cast<std::uint32_t>(fy), img.height - 2);
        const float ty = fy - static_cast<float>(y0);
        for (std::uint32_t x = 0; x < n; ++x) {
            const float fx = static_cast<float>(x) * static_cast<float>(img.width - 1) / static_cast<float>(n - 1);
            const auto x0 = std::min(static_cast<std::uint32_t>(fx), img.width - 2);
            const float tx = fx - static_cast<float>(x0);
            const float a = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * tx;
            const float b = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * tx;
            hf.heights[hf.index(x, z)] = lo + (a + (b - a) * ty) * (hi - lo);
        }
    }
    hf.touch_all();
}

Result<Heightfield> heightfield_from_heightmap(const HeightImage& img, const HeightmapImport& settings) {
    std::uint32_t res = settings.resolution;
    if (res == 0) res = img.width == img.height && is_square_power_plus_one(img.width) ? img.width : nearest_resolution(std::max(img.width, img.height));
    auto hf = make_flat(res);
    if (!hf) return hf.error();
    apply_heightmap(*hf, img, settings);
    return hf;
}

Result<Heightfield> import_heightmap_file(const std::filesystem::path& path, const HeightmapImport& settings) {
    auto bytes = fs::read_binary(path, 512ull << 20);
    if (!bytes) return bytes.error();
    auto img = decode_heightmap(*bytes, heightmap_format_for(path));
    if (!img) return img.error();
    return heightfield_from_heightmap(*img, settings);
}

std::vector<std::uint8_t> encode_heightmap(const Heightfield& hf, HeightmapFormat format) {
    std::vector<std::uint8_t> out;
    if (hf.empty()) return out;
    const std::uint32_t n = hf.resolution;
    const auto q = [&](std::size_t i) {
        return static_cast<std::uint16_t>(std::lround(std::clamp(hf.heights[i], 0.0f, 1.0f) * 65535.0f));
    };
    if (format == HeightmapFormat::Raw16) {
        out.resize(hf.heights.size() * 2);
        for (std::size_t i = 0; i < hf.heights.size(); ++i) {
            const std::uint16_t v = q(i);
            out[2 * i] = static_cast<std::uint8_t>(v & 0xff);
            out[2 * i + 1] = static_cast<std::uint8_t>(v >> 8);
        }
        return out;
    }
    // 16-bit greyscale PNG: filter byte 0 per row, samples big endian, zlib through stb.
    std::vector<std::uint8_t> raw;
    raw.reserve(static_cast<std::size_t>(n) * (1 + 2 * n));
    for (std::uint32_t z = 0; z < n; ++z) {
        raw.push_back(0);
        for (std::uint32_t x = 0; x < n; ++x) {
            const std::uint16_t v = q(hf.index(x, z));
            raw.push_back(static_cast<std::uint8_t>(v >> 8));
            raw.push_back(static_cast<std::uint8_t>(v & 0xff));
        }
    }
    int zlen = 0;
    unsigned char* z = stbi_zlib_compress(raw.data(), static_cast<int>(raw.size()), &zlen, 8);
    if (!z) return out;
    static constexpr std::uint8_t kSig[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    out.assign(std::begin(kSig), std::end(kSig));
    std::vector<std::uint8_t> ihdr;
    put_be32(ihdr, n);
    put_be32(ihdr, n);
    ihdr.insert(ihdr.end(), {16, 0, 0, 0, 0}); // 16-bit, greyscale, deflate, adaptive filters, no interlace
    put_chunk(out, "IHDR", ihdr);
    put_chunk(out, "IDAT", std::span<const std::uint8_t>(z, static_cast<std::size_t>(zlen)));
    STBIW_FREE(z);
    put_chunk(out, "IEND", {});
    return out;
}

Status export_heightmap_file(const std::filesystem::path& path, const Heightfield& hf) {
    const HeightmapFormat f = heightmap_format_for(path);
    if (f == HeightmapFormat::Auto) return make_error(ErrorCode::InvalidArgument, "heightmap: use a .png, .r16 or .raw file name");
    if (hf.empty()) return make_error(ErrorCode::InvalidArgument, "heightmap: the terrain has no samples");
    const auto bytes = encode_heightmap(hf, f);
    if (bytes.empty()) return make_error(ErrorCode::OutOfMemory, "heightmap: encoding failed");
    return fs::write_atomic(path, bytes);
}
} // namespace victus::terrain
