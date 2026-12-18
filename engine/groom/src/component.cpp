// SPDX-License-Identifier: Apache-2.0
#include "victus/groom/component.hpp"

#include "victus/core/log.hpp"
#include "victus/scene/reflect.hpp"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace victus::groom {

void register_components() {
    static std::once_flag once;
    std::call_once(once, [] {
        using G = GroomComponent;
        scene::Schema<G>("Groom", "Character")
            .field(&G::enabled, "enabled")
            .field(&G::regions, "regions",
                   {.tooltip = "Comma-separated: scalp, eyebrows, eyelashes, moustache, beard, sideburns, body"})
            .field(&G::seed, "seed", {.tooltip = "Changes the random growth"})
            .field(&G::head_radius, "head_radius", {.min = 0.02f, .max = 1, .speed = 0.001f, .tooltip = "Metres"})
            .field(&G::length_scale, "length_scale", {.min = 0.05f, .max = 10, .speed = 0.01f})
            .field(&G::density_scale, "density_scale", {.min = 0.01f, .max = 4, .speed = 0.01f})
            .field(&G::width_scale, "width_scale", {.min = 0.1f, .max = 10, .speed = 0.01f})
            .field(&G::root_color, "root_color", {.tooltip = "Linear colour; alpha 0 keeps the region presets"})
            .field(&G::tip_color, "tip_color", {.tooltip = "Linear colour; alpha 0 keeps the region presets"})
            .field(&G::curl, "curl", {.min = 0, .max = 50, .speed = 0.1f, .tooltip = "Curl radius, millimetres"})
            .field(&G::simulate, "simulate")
            .field(&G::stiffness, "stiffness", {.min = 0, .max = 4, .speed = 0.01f})
            .field(&G::wind, "wind", {.speed = 0.01f, .tooltip = "World-space wind, m/s"})
            .field(&G::gravity, "gravity", {.min = 0, .max = 4, .speed = 0.01f})
            .field(&G::quality, "quality",
                   {.min = 0.1f, .max = 4, .speed = 0.01f, .tooltip = "LOD bias: higher keeps full detail further away"})
            .field(&G::roughness, "roughness", {.min = 0.05f, .max = 1, .speed = 0.01f})
            .field(&G::shift, "shift", {.min = -0.3f, .max = 0.3f, .speed = 0.005f, .tooltip = "Highlight tilt"})
            .field(&G::scatter, "scatter", {.min = 0, .max = 1, .speed = 0.01f, .tooltip = "Light let through"})
            .commit();
    });
}

std::vector<Region> parse_regions(std::string_view list) {
    std::vector<Region> out;
    while (!list.empty()) {
        const auto comma = list.find(',');
        std::string_view item = list.substr(0, comma);
        list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
        while (!item.empty() && (item.front() == ' ' || item.front() == '\t')) item.remove_prefix(1);
        while (!item.empty() && (item.back() == ' ' || item.back() == '\t')) item.remove_suffix(1);
        if (item.empty()) continue;
        if (const auto r = parse_region(item)) {
            if (std::find(out.begin(), out.end(), *r) == out.end()) out.push_back(*r);
        } else {
            VICTUS_LOG_WARN("groom", "unknown groom region '{}'", item);
        }
    }
    return out;
}

Groom build_component_groom(const GroomComponent& c) {
    Groom g;
    g.name = "groom";
    const float radius = std::clamp(std::isfinite(c.head_radius) ? c.head_radius : 0.11f, 0.02f, 1.0f);
    Surface head = make_head_surface(radius);
    const Sphere sphere{{0, 0, 0}, radius};
    const auto finite_pos = [](float v, float fallback) { return std::isfinite(v) && v > 0 ? v : fallback; };
    std::uint32_t index = 0;
    for (const Region r : parse_regions(c.regions)) {
        Style st = region_style(r);
        // Presets are authored for an adult head (~0.11 m); keep proportions on other sizes.
        const float size = radius / 0.11f;
        st.length *= finite_pos(c.length_scale, 1.0f) * size;
        st.guide_spacing *= size;
        st.density *= finite_pos(c.density_scale, 1.0f);
        st.root_width *= finite_pos(c.width_scale, 1.0f);
        st.tip_width *= finite_pos(c.width_scale, 1.0f);
        if (c.root_color.a > 0) st.root_color = {c.root_color.r, c.root_color.g, c.root_color.b};
        if (c.tip_color.a > 0) st.tip_color = {c.tip_color.r, c.tip_color.g, c.tip_color.b};
        if (c.curl > 0 && std::isfinite(c.curl) && r != Region::Eyelashes && r != Region::Eyebrows) {
            st.curl_radius = c.curl * 0.001f;
            if (st.curl_frequency <= 0) st.curl_frequency = 1.0f / std::max(8.0f * st.curl_radius, 0.004f);
        }
        head.mask = region_mask(head, r, sphere);
        auto layer = grow_layer(head, r, st, c.seed * 977u + index++, std::string(region_name(r)));
        if (!layer) {
            VICTUS_LOG_WARN("groom", "groom region {}: {}", region_name(r), layer.error().message);
            continue;
        }
        if (layer->strands.empty()) continue;
        g.layers.push_back(std::move(*layer));
    }
    return g;
}

Lod select_lod(float pixels, float quality, std::uint32_t full_segments) {
    Lod lod;
    const float q = std::isfinite(quality) && quality > 0 ? quality : 1.0f;
    const float px = std::max(std::isfinite(pixels) ? pixels : 0.0f, 0.0f) * q;
    const float f = px / 600.0f; // a head 600 px tall keeps every strand
    lod.strands = std::clamp(f * f, 0.02f, 1.0f);
    const auto segs = static_cast<std::uint32_t>(std::ceil(px / 40.0f));
    lod.max_segments = std::clamp<std::uint32_t>(segs, std::min<std::uint32_t>(3, full_segments), std::max(full_segments, 1u));
    return lod;
}

} // namespace victus::groom
