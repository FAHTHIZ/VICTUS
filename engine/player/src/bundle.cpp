// SPDX-License-Identifier: Apache-2.0
#include "victus/player/bundle.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <format>

namespace victus::player {
namespace {

// Bilinear resize with area averaging when shrinking by more than 2x (box pre-pass).
render::Image resize(const render::Image& src, std::uint32_t size) {
    render::Image cur = src;
    while (cur.width >= size * 2 && cur.height >= size * 2) { // halve: box filter
        render::Image half;
        half.width = cur.width / 2;
        half.height = cur.height / 2;
        half.pixels.resize(static_cast<std::size_t>(half.width) * half.height * 4);
        for (std::uint32_t y = 0; y < half.height; ++y)
            for (std::uint32_t x = 0; x < half.width; ++x)
                for (int c = 0; c < 4; ++c) {
                    const auto at = [&](std::uint32_t sx, std::uint32_t sy) {
                        return static_cast<unsigned>(cur.pixels[(static_cast<std::size_t>(sy) * cur.width + sx) * 4 + c]);
                    };
                    half.pixels[(static_cast<std::size_t>(y) * half.width + x) * 4 + c] = static_cast<std::uint8_t>(
                        (at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1) + 2) / 4);
                }
        cur = std::move(half);
    }
    // Fit the longer side, centred on a transparent square.
    render::Image dst;
    dst.width = dst.height = size;
    dst.pixels.assign(static_cast<std::size_t>(size) * size * 4, 0);
    const float scale = static_cast<float>(size) / static_cast<float>(std::max(cur.width, cur.height));
    const auto w = std::max<std::uint32_t>(1, static_cast<std::uint32_t>(static_cast<float>(cur.width) * scale + 0.5f));
    const auto h = std::max<std::uint32_t>(1, static_cast<std::uint32_t>(static_cast<float>(cur.height) * scale + 0.5f));
    const std::uint32_t ox = (size - std::min(w, size)) / 2, oy = (size - std::min(h, size)) / 2;
    for (std::uint32_t y = 0; y < std::min(h, size); ++y)
        for (std::uint32_t x = 0; x < std::min(w, size); ++x) {
            const float fx = std::clamp((static_cast<float>(x) + 0.5f) / scale - 0.5f, 0.0f, static_cast<float>(cur.width - 1));
            const float fy = std::clamp((static_cast<float>(y) + 0.5f) / scale - 0.5f, 0.0f, static_cast<float>(cur.height - 1));
            const auto x0 = static_cast<std::uint32_t>(fx), y0 = static_cast<std::uint32_t>(fy);
            const std::uint32_t x1 = std::min(x0 + 1, cur.width - 1), y1 = std::min(y0 + 1, cur.height - 1);
            const float tx = fx - static_cast<float>(x0), ty = fy - static_cast<float>(y0);
            for (int c = 0; c < 4; ++c) {
                const auto at = [&](std::uint32_t sx, std::uint32_t sy) {
                    return static_cast<float>(cur.pixels[(static_cast<std::size_t>(sy) * cur.width + sx) * 4 + c]);
                };
                const float top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * tx;
                const float bottom = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * tx;
                dst.pixels[(static_cast<std::size_t>(y + oy) * size + x + ox) * 4 + c] =
                    static_cast<std::uint8_t>(std::clamp(top + (bottom - top) * ty + 0.5f, 0.0f, 255.0f));
            }
        }
    return dst;
}

void put_be32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<std::uint8_t>(v >> s));
}

std::string xml_escape(std::string_view s) {
    std::string out;
    for (const char c : s) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += c;
        }
    }
    return out;
}

} // namespace

Result<std::vector<std::uint8_t>> make_icns(const render::Image& source) {
    if (source.width == 0 || source.height == 0 || source.pixels.size() != static_cast<std::size_t>(source.width) * source.height * 4)
        return make_error(ErrorCode::InvalidArgument, "icns: empty or malformed source image");
    // PNG-compressed members (macOS 10.7+).
    constexpr std::array<std::pair<const char*, std::uint32_t>, 6> kTypes{
        {{"icp4", 16}, {"icp5", 32}, {"icp6", 64}, {"ic07", 128}, {"ic08", 256}, {"ic09", 512}}};
    std::vector<std::uint8_t> body;
    for (const auto& [type, size] : kTypes) {
        auto png = render::encode_png(resize(source, size));
        if (!png) return std::move(png).error();
        body.insert(body.end(), type, type + 4);
        put_be32(body, static_cast<std::uint32_t>(png->size() + 8));
        body.insert(body.end(), png->begin(), png->end());
    }
    std::vector<std::uint8_t> out{'i', 'c', 'n', 's'};
    put_be32(out, static_cast<std::uint32_t>(body.size() + 8));
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

std::string bundle_identifier(std::string_view game_name) {
    std::string id;
    for (const char ch : game_name) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isalnum(c)) id += static_cast<char>(std::tolower(c));
        else if (!id.empty() && id.back() != '-') id += '-';
    }
    while (!id.empty() && id.back() == '-') id.pop_back();
    return "io.victus.game." + (id.empty() ? std::string("game") : id);
}

std::string macos_info_plist(std::string_view display_name, std::string_view executable, std::string_view identifier,
                             std::string_view icon_file, std::string_view version) {
    return std::format(R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleDevelopmentRegion</key><string>en</string>
  <key>CFBundleDisplayName</key><string>{0}</string>
  <key>CFBundleName</key><string>{0}</string>
  <key>CFBundleExecutable</key><string>{1}</string>
  <key>CFBundleIdentifier</key><string>{2}</string>
  <key>CFBundleIconFile</key><string>{3}</string>
  <key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>{4}</string>
  <key>CFBundleVersion</key><string>{4}</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.games</string>
  <key>LSMinimumSystemVersion</key><string>11.0</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSMicrophoneUsageDescription</key><string>This game can use the microphone for voice input.</string>
</dict>
</plist>
)",
                       xml_escape(display_name), xml_escape(executable), xml_escape(identifier), xml_escape(icon_file),
                       xml_escape(version));
}

fs::Path default_game_folder(const fs::Path& executable_dir) {
    std::error_code ec;
    const fs::Path beside = executable_dir / "game";
    if (std::filesystem::is_directory(beside, ec)) return beside;
    if (executable_dir.filename() == "MacOS" && executable_dir.parent_path().filename() == "Contents") {
        const fs::Path resources = executable_dir.parent_path() / "Resources" / "game";
        if (std::filesystem::is_directory(resources, ec)) return resources;
    }
    return beside;
}

} // namespace victus::player
