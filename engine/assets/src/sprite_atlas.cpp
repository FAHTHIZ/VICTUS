// SPDX-License-Identifier: Apache-2.0
#include "victus/assets/sprite_atlas.hpp"

#include <algorithm>
#include <cstring>
#include <format>

namespace victus::assets {

Result<PackedAtlas> pack_sprite_atlas(std::span<const AtlasInput> inputs, const AtlasPackOptions& options) {
    if (inputs.empty()) return make_error(ErrorCode::InvalidArgument, "atlas: no images");
    std::vector<std::pair<std::uint32_t, std::uint32_t>> sizes;
    sizes.reserve(inputs.size());
    for (const AtlasInput& in : inputs) {
        if (in.image.width == 0 || in.image.height == 0 ||
            in.image.pixels.size() != static_cast<std::size_t>(in.image.width) * in.image.height * 4)
            return make_error(ErrorCode::InvalidArgument, std::format("atlas: image '{}' is empty or not RGBA8", in.name));
        sizes.emplace_back(in.image.width, in.image.height);
    }
    // Extruding needs one pixel of padding on each side.
    const std::uint32_t padding = options.extrude ? std::max<std::uint32_t>(options.padding, 2) : options.padding;
    auto packed = animation::pack_rectangles(sizes, padding, options.max_size);
    if (!packed) return std::move(packed).error();
    PackedAtlas out;
    out.image.width = packed->width;
    out.image.height = packed->height;
    out.image.pixels.assign(static_cast<std::size_t>(packed->width) * packed->height * 4, 0);
    const auto put = [&](std::uint32_t x, std::uint32_t y, const std::uint8_t* px) {
        std::memcpy(&out.image.pixels[(static_cast<std::size_t>(y) * packed->width + x) * 4], px, 4);
    };
    out.sheet.width = packed->width;
    out.sheet.height = packed->height;
    out.sheet.pixels_per_unit = std::max(options.pixels_per_unit, 0.0f);
    // The sheet is built through the atlas importer so packed and imported atlases share one
    // set of rules (frame names, clip grouping by numbered names, fps).
    json::Value doc = json::Value::object();
    json::Value meta = json::Value::object();
    json::Value size = json::Value::object();
    size.set("w", packed->width);
    size.set("h", packed->height);
    meta.set("size", std::move(size));
    meta.set("app", "victus");
    doc.set("meta", std::move(meta));
    json::Value frames = json::Value::array();
    const float duration = options.fps > 0 ? 1000.0f / options.fps : 100.0f;
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        const AtlasInput& in = inputs[i];
        const animation::PackedRect p = packed->positions[i];
        const std::uint32_t w = in.image.width, h = in.image.height;
        for (std::uint32_t y = 0; y < h; ++y)
            std::memcpy(&out.image.pixels[(static_cast<std::size_t>(p.y + y) * packed->width + p.x) * 4],
                        &in.image.pixels[static_cast<std::size_t>(y) * w * 4], static_cast<std::size_t>(w) * 4);
        if (options.extrude) {
            const auto src = [&](std::uint32_t x, std::uint32_t y) { return &in.image.pixels[(static_cast<std::size_t>(y) * w + x) * 4]; };
            for (std::uint32_t y = 0; y < h; ++y) {
                put(p.x - 1, p.y + y, src(0, y));
                put(p.x + w, p.y + y, src(w - 1, y));
            }
            for (std::uint32_t x = 0; x < w; ++x) {
                put(p.x + x, p.y - 1, src(x, 0));
                put(p.x + x, p.y + h, src(x, h - 1));
            }
            put(p.x - 1, p.y - 1, src(0, 0));
            put(p.x + w, p.y - 1, src(w - 1, 0));
            put(p.x - 1, p.y + h, src(0, h - 1));
            put(p.x + w, p.y + h, src(w - 1, h - 1));
        }
        json::Value f = json::Value::object();
        f.set("filename", in.name.empty() ? std::format("frame_{}", i) : in.name);
        json::Value r = json::Value::object();
        r.set("x", p.x);
        r.set("y", p.y);
        r.set("w", w);
        r.set("h", h);
        f.set("frame", std::move(r));
        f.set("duration", duration);
        frames.push(std::move(f));
    }
    doc.set("frames", std::move(frames));
    animation::AtlasImportOptions io;
    io.pixels_per_unit = out.sheet.pixels_per_unit;
    io.default_fps = options.fps;
    auto sheet = animation::import_atlas_json(doc, Uuid{}, io);
    if (!sheet) return std::move(sheet).error();
    out.sheet = std::move(*sheet);
    out.sheet.pack = {.present = true, .padding = options.padding, .max_size = options.max_size, .extrude = options.extrude, .fps = options.fps};
    return out;
}

} // namespace victus::assets
