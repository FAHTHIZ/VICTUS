// SPDX-License-Identifier: Apache-2.0
#include "gamut/assets/export_profile.hpp"

#include <algorithm>
#include <format>

namespace gamut::assets {

Result<TextureExportProfile> texture_export_profile(std::string_view target) {
    TextureExportProfile p;
    p.target = std::string(target.empty() ? "all" : target);
    if (p.target == "all") return p;
    if (p.target == "desktop") {
        p.drop_mobile_codecs = true;
        // Every desktop GPU the player supports samples BC7 (the GLES fallback decodes it on the
        // CPU at load, as phones without ASTC do), so large levels ship compressed only (ADR-0435).
        p.rgba8_max_size = 64;
        p.compress_codecs = {TextureCodec::BC7};
        return p;
    }
    if (p.target == "android") {
        // Phones render at 720p-1440p (and below with dynamic resolution): 1024 px is the
        // largest level a phone screen resolves on a character or prop.
        p.max_size = 1024;
        p.drop_desktop_codecs = true;
        p.rgba8_max_size = 64;
        p.compress_codecs = {TextureCodec::ASTC4x4};
        return p;
    }
    if (p.target == "web") {
        // ADR-0902: browsers on desktops sample BC7 through EXT_texture_compression_bptc; the
        // GLES back end decodes it on the CPU where the extension is missing (most phones).
        // Every byte is a download, so levels above 2048 px are dropped.
        p.max_size = 2048;
        p.drop_mobile_codecs = true;
        p.rgba8_max_size = 64;
        p.compress_codecs = {TextureCodec::BC7};
        return p;
    }
    return make_error(ErrorCode::InvalidArgument, std::format("unknown export target '{}' (all, desktop, android, web)", target));
}

Status apply_texture_profile(CookedTexture& t, const TextureExportProfile& p, TextureProfileStats* stats, bool compressible) {
    if (t.hdr || t.mips.empty()) return {};
    if (stats) ++stats->textures;
    // Export-time compression (ADR-0435): before the size cap, so every level gets a variant.
    if (compressible && !p.compress_codecs.empty() && t.has_rgba8() &&
        std::max(t.mips[0].width, t.mips[0].height) >= p.compress_min_size) {
        const bool usable = std::ranges::any_of(t.compressed, [&](const CompressedMips& v) {
            return v.levels.size() == t.mips.size() &&
                   (is_desktop_codec(v.codec) ? !p.drop_desktop_codecs : !p.drop_mobile_codecs);
        });
        if (!usable) {
            for (const TextureCodec codec : p.compress_codecs) {
                auto c = compress_mips(t.mips, codec, t.srgb);
                if (!c) return std::move(c).error();
                t.compressed.push_back(std::move(*c));
            }
            if (stats) ++stats->textures_compressed;
        }
    }
    // Variants whose level count does not match are never used by the runtime: drop them.
    const std::size_t before = t.compressed.size();
    std::erase_if(t.compressed, [&](const CompressedMips& v) {
        if (v.levels.size() != t.mips.size()) return true;
        const bool desktop = is_desktop_codec(v.codec);
        return desktop ? p.drop_desktop_codecs : p.drop_mobile_codecs;
    });
    if (stats) stats->variants_dropped += before - t.compressed.size();
    if (p.max_size > 0) {
        std::size_t drop = 0;
        while (drop + 1 < t.mips.size() && std::max(t.mips[drop].width, t.mips[drop].height) > p.max_size) ++drop;
        if (drop > 0) {
            t.mips.erase(t.mips.begin(), t.mips.begin() + static_cast<std::ptrdiff_t>(drop));
            for (auto& v : t.compressed) v.levels.erase(v.levels.begin(), v.levels.begin() + static_cast<std::ptrdiff_t>(drop));
            if (stats) stats->levels_dropped += drop;
        }
    }
    if (p.rgba8_max_size > 0 && !t.compressed.empty()) {
        for (auto& m : t.mips) {
            if (std::max(m.width, m.height) <= p.rgba8_max_size || m.pixels.empty()) continue;
            m.pixels.clear();
            m.pixels.shrink_to_fit();
            if (stats) ++stats->rgba8_stripped;
        }
    }
    return {};
}

Status apply_texture_profile(CookedModel& m, const TextureExportProfile& p, TextureProfileStats* stats) {
    for (auto& t : m.textures) GAMUT_TRY_STATUS(apply_texture_profile(t, p, stats, true));
    return {};
}

Result<std::vector<std::uint8_t>> apply_texture_profile(std::span<const std::uint8_t> bytes, const TextureExportProfile& p,
                                                        TextureProfileStats* stats, bool compressible) {
    if (p.target == "all") return std::vector<std::uint8_t>(bytes.begin(), bytes.end());
    auto header = read_header(bytes);
    if (!header) return std::move(header).error();
    if (header->kind == AssetKind::Texture) {
        auto t = deserialize_texture(bytes);
        if (!t) return std::move(t).error();
        GAMUT_TRY_STATUS(apply_texture_profile(*t, p, stats, compressible));
        return serialize(*header, *t);
    }
    if (header->kind == AssetKind::Model) {
        auto m = deserialize_model(bytes);
        if (!m) return std::move(m).error();
        GAMUT_TRY_STATUS(apply_texture_profile(*m, p, stats));
        return serialize(*header, *m);
    }
    return std::vector<std::uint8_t>(bytes.begin(), bytes.end());
}

} // namespace gamut::assets
