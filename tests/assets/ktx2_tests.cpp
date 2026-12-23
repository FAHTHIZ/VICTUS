// SPDX-License-Identifier: Apache-2.0
// KTX2 / Basis Universal textures (ADR-0803): ETC1S, UASTC (Zstd, mips), XUASTC and UASTC HDR
// files decode through render::decode_image / decode_image_hdr, import as texture assets and as
// glTF KHR_texture_basisu textures. Fixtures: tests/data/ktx2 (see its README) and the pinned
// Basis Universal download's test_files.
#include "gltf_writer.hpp"
#include "gamut/assets/database.hpp"
#include "gamut/assets/importers.hpp"
#include "gamut/core/fs.hpp"
#include "gamut/render/image.hpp"

#include "doctest.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

using namespace gamut;

namespace {

const fs::Path kDir{GAMUT_KTX2_DIR};
const fs::Path kUpstream{GAMUT_BASISU_TEST_FILES};

std::vector<std::uint8_t> bytes(const fs::Path& p) {
    auto b = fs::read_binary(p);
    REQUIRE_MESSAGE(b.ok(), p.string());
    return std::move(b).value();
}

// PSNR in dB over the channels [first, last].
double psnr(const render::Image& a, const render::Image& b, int first, int last) {
    double se = 0;
    std::size_t n = 0;
    for (std::size_t i = 0; i < a.pixels.size(); ++i) {
        const int c = static_cast<int>(i % 4);
        if (c < first || c > last) continue;
        const double d = static_cast<double>(a.pixels[i]) - static_cast<double>(b.pixels[i]);
        se += d * d;
        ++n;
    }
    if (se == 0) return 99.0;
    return 10.0 * std::log10(255.0 * 255.0 / (se / static_cast<double>(n)));
}

void check_ldr(const fs::Path& ktx2, const fs::Path& png, double rgb_db, double alpha_db) {
    CAPTURE(ktx2.string());
    const auto data = bytes(ktx2);
    CHECK(render::is_ktx2_image(data));
    CHECK_FALSE(render::is_hdr_image(data));
    auto img = render::decode_image(data);
    REQUIRE_MESSAGE(img.ok(), img.error().message);
    auto ref = render::load_image(png);
    REQUIRE(ref.ok());
    REQUIRE(img->width == ref->width);
    REQUIRE(img->height == ref->height);
    const double rgb = psnr(*img, *ref, 0, 2), a = psnr(*img, *ref, 3, 3);
    MESSAGE(ktx2.filename().string(), ": RGB PSNR ", rgb, " dB, alpha PSNR ", a, " dB");
    CHECK(rgb > rgb_db);
    CHECK(a > alpha_db);
}

} // namespace

TEST_CASE("ktx2: ETC1S, UASTC+Zstd and XUASTC files decode close to their source images") {
    check_ldr(kDir / "uastc_zstd_mips.ktx2", kDir / "pattern.png", 40.0, 40.0);
    check_ldr(kDir / "etc1s_alpha.ktx2", kDir / "pattern.png", 30.0, 30.0);
    check_ldr(kUpstream / "kodim23.ktx2", kUpstream / "kodim23.png", 28.0, 90.0);
    check_ldr(kUpstream / "kodim01.ktx2", kUpstream / "kodim01.png", 28.0, 45.0); // XUASTC codes opaque alpha near 255
    auto x = render::decode_image(bytes(kUpstream / "base_xuastc_zstd.ktx2"));
    REQUIRE_MESSAGE(x.ok(), x.error().message);
    CHECK(x->width == 512);
    CHECK(x->height == 512);
}

TEST_CASE("ktx2: UASTC HDR decodes to linear float; as LDR it is clamped to sRGB") {
    const auto data = bytes(kDir / "uastc_hdr.ktx2");
    CHECK(render::is_hdr_image(data));
    auto hdr = render::decode_image_hdr(data);
    REQUIRE_MESSAGE(hdr.ok(), hdr.error().message);
    auto ref = render::decode_image_hdr(bytes(kDir / "pattern.hdr"));
    REQUIRE(ref.ok());
    REQUIRE(hdr->width == ref->width);
    REQUIRE(hdr->height == ref->height);
    // ASTC HDR blocks share endpoints across channels, so error is measured against each texel's
    // brightest channel (a dim channel beside a bright one is coded coarsely by design).
    double worst = 0, sum = 0;
    for (std::size_t p = 0; p < hdr->pixels.size(); p += 4) {
        const double peak = std::max({0.25, static_cast<double>(ref->pixels[p]), static_cast<double>(ref->pixels[p + 1]),
                                      static_cast<double>(ref->pixels[p + 2])});
        for (std::size_t c = 0; c < 3; ++c) {
            const double e = std::abs(static_cast<double>(hdr->pixels[p + c]) - static_cast<double>(ref->pixels[p + c])) / peak;
            worst = std::max(worst, e);
            sum += e;
        }
    }
    const double mean = sum / static_cast<double>(hdr->pixels.size() / 4 * 3);
    MESSAGE("uastc_hdr.ktx2: error relative to the texel peak: worst ", worst, ", mean ", mean);
    // Upstream's own unpack (basisu -unpack, RGBA_HALF) measures the same worst 0.358 / mean 0.0149:
    // the worst texel sits on a hard edge of the pattern, so this is codec error, not decoder error.
    CHECK(worst < 0.40);
    CHECK(mean < 0.02);
    // Bit-exact against the upstream reference unpack (half-float values, so exact in float).
    struct Texel { std::uint32_t x, y; float r, g, b; };
    constexpr Texel kRef[] = {
        {0, 0, 0.0017099380493164062F, 0.0014095306396484375F, 0.246337890625F},
        {1, 0, 0.0360107421875F, 0.026824951171875F, 0.279296875F},
        {3, 4, 0.10064697265625F, 0.198486328125F, 0.233642578125F},
        {29, 17, 1.8291015625F, 0.69775390625F, 0.243408203125F},
        {40, 23, 2.64453125F, 0.955078125F, 0.251708984375F},
        {63, 47, 3.884765625F, 1.9873046875F, 0.247802734375F},
    };
    for (const auto& t : kRef) {
        const std::size_t i = (static_cast<std::size_t>(t.y) * hdr->width + t.x) * 4;
        CAPTURE(t.x);
        CAPTURE(t.y);
        CHECK(hdr->pixels[i] == t.r);
        CHECK(hdr->pixels[i + 1] == t.g);
        CHECK(hdr->pixels[i + 2] == t.b);
    }
    auto ldr = render::decode_image(data);
    REQUIRE_MESSAGE(ldr.ok(), ldr.error().message);
    CHECK(ldr->pixel(ldr->width - 1, 0) != 0);
    // An LDR KTX2 read through the HDR path is sRGB-decoded to linear.
    auto lin = render::decode_image_hdr(bytes(kDir / "uastc_zstd_mips.ktx2"));
    REQUIRE(lin.ok());
    CHECK(lin->pixels.size() == std::size_t{64} * 48 * 4);
}

TEST_CASE("ktx2: corrupt, truncated and non-Basis files fail with a message, never crash") {
    for (const char* name : {"uastc_zstd_mips.ktx2", "etc1s_alpha.ktx2", "uastc_hdr.ktx2"}) {
        CAPTURE(name);
        const auto good = bytes(kDir / name);
        for (std::size_t cut = 0; cut < good.size(); cut += 7) {
            const std::span<const std::uint8_t> part(good.data(), cut);
            (void)render::decode_image(part);
            (void)render::decode_image_hdr(part);
        }
        for (std::size_t at = 12; at < good.size(); ++at) {
            std::vector<std::uint8_t> f = good;
            f[at] ^= 0x5a;
            auto r = render::decode_image(f);
            if (r.ok()) CHECK(r->pixels.size() == std::size_t{r->width} * r->height * 4);
        }
    }
    // A raw (non-Basis) KTX2: VK_FORMAT_R8G8B8A8_UNORM, 1x1, no supercompression.
    std::vector<std::uint8_t> raw = {0xAB, 'K', 'T', 'X', ' ', '2', '0', 0xBB, '\r', '\n', 0x1A, '\n'};
    const auto u32 = [&](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) raw.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    };
    u32(37); u32(1); u32(1); u32(1); u32(0); u32(0); u32(1); u32(1); u32(0);
    for (int i = 0; i < 4; ++i) u32(0);                      // dfd/kvd offsets and lengths
    for (int i = 0; i < 2; ++i) u32(0);                      // sgd offset (u64)
    for (int i = 0; i < 2; ++i) u32(0);                      // sgd length (u64)
    const std::uint32_t level_offset = static_cast<std::uint32_t>(raw.size()) + 24;
    u32(level_offset); u32(0); u32(4); u32(0); u32(4); u32(0); // one level: offset, size, uncompressed size
    for (int i = 0; i < 4; ++i) raw.push_back(0x80);
    auto bad = render::decode_image(raw);
    REQUIRE_FALSE(bad.ok());
    CHECK(bad.error().message.find("Basis") != std::string::npos);
}

TEST_CASE("ktx2: .ktx2 files are texture assets and import with mips (LDR) or as HDR") {
    CHECK(assets::kind_for_extension(".ktx2") == assets::AssetKind::Texture);
    auto ldr = assets::import_texture(kDir / "uastc_zstd_mips.ktx2", {});
    REQUIRE_MESSAGE(ldr.ok(), ldr.error().message);
    CHECK_FALSE(ldr->hdr);
    REQUIRE_FALSE(ldr->mips.empty());
    CHECK(ldr->mips[0].width == 64);
    CHECK(ldr->mips[0].height == 48);
    CHECK(ldr->mips.size() > 1);
    auto hdr = assets::import_texture(kDir / "uastc_hdr.ktx2", {});
    REQUIRE_MESSAGE(hdr.ok(), hdr.error().message);
    CHECK(hdr->hdr);
    CHECK(hdr->hdr_width == 64);
}

TEST_CASE("gltf import: KHR_texture_basisu textures import, with or without a fallback source") {
    const auto ktx2 = bytes(kDir / "uastc_zstd_mips.ktx2");
    auto png = render::encode_png(render::Image{2, 2, std::vector<std::uint8_t>(16, 255)});
    REQUIRE(png.ok());
    std::vector<float> pos = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    std::vector<std::uint8_t> bin(reinterpret_cast<const std::uint8_t*>(pos.data()),
                                  reinterpret_cast<const std::uint8_t*>(pos.data()) + pos.size() * 4);
    for (const bool with_fallback : {false, true}) {
        CAPTURE(with_fallback);
        const std::string images =
            with_fallback ? std::format(R"([{{"uri": "data:image/png;base64,{}"}}, {{"uri": "data:image/ktx2;base64,{}"}}])",
                                        test::base64(png.value()), test::base64(ktx2))
                          : std::format(R"([{{"uri": "data:image/ktx2;base64,{}"}}])", test::base64(ktx2));
        const std::string texture = with_fallback ? R"({"source": 0, "extensions": {"KHR_texture_basisu": {"source": 1}}})"
                                                  : R"({"extensions": {"KHR_texture_basisu": {"source": 0}}})";
        const std::string text = std::format(R"({{
  "asset": {{"version": "2.0"}},
  "extensionsUsed": ["KHR_texture_basisu"]{0},
  "buffers": [{{"byteLength": 36, "uri": "data:application/octet-stream;base64,{1}"}}],
  "bufferViews": [{{"buffer": 0, "byteOffset": 0, "byteLength": 36}}],
  "accessors": [{{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0,0,0], "max": [1,1,0]}}],
  "images": {2},
  "textures": [{3}],
  "materials": [{{"pbrMetallicRoughness": {{"baseColorTexture": {{"index": 0}}}}}}],
  "meshes": [{{"primitives": [{{"attributes": {{"POSITION": 0}}, "material": 0}}]}}],
  "nodes": [{{"mesh": 0}}], "scenes": [{{"nodes": [0]}}], "scene": 0
}})",
                                             with_fallback ? "" : R"(, "extensionsRequired": ["KHR_texture_basisu"])",
                                             test::base64(bin), images, texture);
        assets::ModelImportSettings s;
        s.optimize_meshes = false;
        s.lods = 0;
        s.generate_tangents = false;
        assets::ImportResult res;
        auto model = assets::import_gltf_memory(std::vector<std::uint8_t>(text.begin(), text.end()), "basisu.gltf", s, &res);
        REQUIRE_MESSAGE(model.ok(), model.error().message);
        for (const auto& w : res.warnings) CHECK_MESSAGE(w.find("not supported") == std::string::npos, w);
        for (const auto& w : res.warnings) CHECK_MESSAGE(w.find("skipped") == std::string::npos, w);
        REQUIRE(model->textures.size() == 1);
        CHECK(model->textures[0].mips.at(0).width == 64);
        CHECK(model->textures[0].mips.at(0).height == 48);
    }
}
