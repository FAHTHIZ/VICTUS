// SPDX-License-Identifier: Apache-2.0
// Window icons (ADR-0433): the embedded VICTUS icon and a project's `window.icon`.
#include "victus/core/log.hpp"
#include "victus/platform/platform.hpp"
#include "victus/player/player.hpp"
#include "victus/render/image.hpp"

#include <algorithm>
#include <array>
#include <format>

namespace victus::player {

namespace {
constexpr std::array<std::uint8_t, 3286> kVictusIconPng{
#include "victus_icon_png.inc"
};
constexpr std::uint32_t kMaxIconSize = 256;

// Box filter down to at most kMaxIconSize on the longer side (window systems reject or rescale
// huge icons; a 1024 px source would otherwise cost 4 MB per window).
render::Image shrink(const render::Image& src) {
    const std::uint32_t longest = std::max(src.width, src.height);
    if (longest <= kMaxIconSize) return src;
    const std::uint32_t w = std::max<std::uint32_t>(1, src.width * kMaxIconSize / longest);
    const std::uint32_t h = std::max<std::uint32_t>(1, src.height * kMaxIconSize / longest);
    render::Image dst;
    dst.width = w;
    dst.height = h;
    dst.pixels.resize(static_cast<std::size_t>(w) * h * 4);
    for (std::uint32_t y = 0; y < h; ++y) {
        const std::uint32_t y0 = y * src.height / h, y1 = std::max(y0 + 1, (y + 1) * src.height / h);
        for (std::uint32_t x = 0; x < w; ++x) {
            const std::uint32_t x0 = x * src.width / w, x1 = std::max(x0 + 1, (x + 1) * src.width / w);
            std::array<std::uint64_t, 4> sum{};
            for (std::uint32_t sy = y0; sy < y1; ++sy)
                for (std::uint32_t sx = x0; sx < x1; ++sx)
                    for (int c = 0; c < 4; ++c)
                        sum[c] += src.pixels[(static_cast<std::size_t>(sy) * src.width + sx) * 4 + c];
            const std::uint64_t n = static_cast<std::uint64_t>(y1 - y0) * (x1 - x0);
            for (int c = 0; c < 4; ++c)
                dst.pixels[(static_cast<std::size_t>(y) * w + x) * 4 + c] = static_cast<std::uint8_t>(sum[c] / n);
        }
    }
    return dst;
}
} // namespace

std::span<const std::uint8_t> default_icon_png() noexcept { return kVictusIconPng; }

Status apply_window_icon(platform::Window& window, std::span<const std::uint8_t> encoded) {
    auto img = render::decode_image(encoded);
    if (!img) return std::move(img).error();
    const render::Image icon = shrink(*img);
    if (!window.set_icon(icon.pixels, static_cast<int>(icon.width), static_cast<int>(icon.height)))
        return make_error(ErrorCode::Unsupported, "the window system did not accept the icon");
    return {};
}

void apply_project_icon(platform::Window& window, const fs::Path& project_root, const std::string& icon) {
    if (!icon.empty()) {
        // Loose projects read the file; exports read the verbatim packed copy (the assets/ one
        // may be a cooked texture).
        for (const fs::Path& path : {project_root / icon, project_root / std::string(kPackedWindowIcon)}) {
            auto bytes = fs::read_binary(path);
            if (!bytes) continue;
            if (auto st = apply_window_icon(window, *bytes); st) return;
        }
        VICTUS_LOG_WARN("player", "window.icon '{}' could not be read or decoded; using the VICTUS icon", icon);
    }
    (void)apply_window_icon(window, default_icon_png());
}

} // namespace victus::player
