// SPDX-License-Identifier: Apache-2.0
// MIMIC appearance for the Character Creator (M8): the look a design wears (skin look, scalp hair,
// texture size) as .gbody lines, one call that builds the dressed body, and vertex-colour preview
// helpers for viewports without material textures. Original Gamut code.
#include "gamut/anatomy/mimic.hpp"
#include "gamut/core/charconv.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <string>
#include <vector>

namespace gamut::anatomy::mimic {

namespace {

std::string number(float v) {
    char buf[32];
    const auto r = std::to_chars(buf, buf + sizeof buf, v);
    return std::string(buf, r.ptr);
}

std::string_view trim(std::string_view v) {
    while (!v.empty() && (v.front() == ' ' || v.front() == '\t'))
        v.remove_prefix(1);
    while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '\r'))
        v.remove_suffix(1);
    return v;
}

std::vector<std::string_view> fields(std::string_view v) {
    std::vector<std::string_view> out;
    std::size_t at = 0;
    while (at < v.size()) {
        while (at < v.size() && (v[at] == ' ' || v[at] == '\t'))
            ++at;
        const std::size_t start = at;
        while (at < v.size() && v[at] != ' ' && v[at] != '\t')
            ++at;
        if (at > start) out.push_back(v.substr(start, at - start));
    }
    return out;
}

bool to_number(std::string_view s, float& out) {
    double d = 0;
    const auto [ptr, ec] = gamut::from_chars_double(s.data(), s.data() + s.size(), d);
    if (ec != std::errc{} || ptr != s.data() + s.size() || !std::isfinite(d)) return false;
    out = float(d);
    return true;
}

float srgb_to_linear(std::uint8_t c) {
    const float v = float(c) / 255.0f;
    return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

bool is_power_of_two(std::uint32_t v) { return v && (v & (v - 1)) == 0; }

} // namespace

std::string write_look(const Look& l) {
    const Look d;
    std::string out;
    const auto one = [&](std::string_view key, float v, float dv) {
        if (v != dv) out += std::format("{} {}\n", key, number(v));
    };
    const auto three = [&](std::string_view key, const std::array<float, 3>& v, const std::array<float, 3>& dv) {
        if (v != dv) out += std::format("{} {} {} {}\n", key, number(v[0]), number(v[1]), number(v[2]));
    };
    one("look.tone", l.skin.tone, d.skin.tone);
    one("look.warmth", l.skin.warmth, d.skin.warmth);
    one("look.flush", l.skin.flush, d.skin.flush);
    one("look.freckles", l.skin.freckles, d.skin.freckles);
    one("look.stubble", l.skin.stubble, d.skin.stubble);
    one("look.brows", l.skin.brows, d.skin.brows);
    one("look.pores", l.skin.pores, d.skin.pores);
    if (l.skin.seed != d.skin.seed) out += std::format("look.seed {}\n", l.skin.seed);
    three("look.iris", l.skin.iris_color, d.skin.iris_color);
    three("look.hair_color", l.skin.hair_color, d.skin.hair_color);
    three("look.color", l.flat_color, d.flat_color);
    if (l.texture_size != d.texture_size) out += std::format("look.textures {}\n", l.texture_size);
    if (l.hair_style != d.hair_style)
        out += std::format("hair.style {}\n", hair_style_names()[std::size_t(l.hair_style)]);
    one("hair.length", l.hair_length, d.hair_length);
    one("hair.density", l.hair_density, d.hair_density);
    if (l.hair_seed != d.hair_seed) out += std::format("hair.seed {}\n", l.hair_seed);
    return out;
}

LookResult parse_look(std::string_view text) {
    LookResult r;
    Look& l = r.look;
    std::size_t line_no = 0;
    while (!text.empty()) {
        const std::size_t nl = text.find('\n');
        std::string_view line = text.substr(0, nl);
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        ++line_no;
        if (const std::size_t hash = line.find('#'); hash != std::string_view::npos) line = line.substr(0, hash);
        line = trim(line);
        if (!line.starts_with("look.") && !line.starts_with("hair.")) continue;
        r.any = true;
        const auto f = fields(line);
        const std::string_view key = f[0];
        const auto warn = [&](const std::string& m) { r.warnings.push_back(std::format("line {}: {}", line_no, m)); };
        const auto one = [&](float& out, float lo, float hi) {
            float v = 0;
            if (f.size() != 2 || !to_number(f[1], v)) return warn(std::format("'{}' needs a number", key));
            if (v < lo || v > hi) warn(std::format("'{}' clamped to {} .. {}", key, lo, hi));
            out = std::clamp(v, lo, hi);
        };
        const auto three = [&](std::array<float, 3>& out) {
            std::array<float, 3> v{};
            if (f.size() != 4 || !to_number(f[1], v[0]) || !to_number(f[2], v[1]) || !to_number(f[3], v[2]))
                return warn(std::format("'{}' needs three numbers (linear RGB)", key));
            for (float& c : v)
                c = std::clamp(c, 0.0f, 1.0f);
            out = v;
        };
        const auto whole = [&](std::uint64_t& out, std::uint64_t hi) {
            float v = 0;
            if (f.size() != 2 || !to_number(f[1], v) || v < 0 || v != std::floor(v) || double(v) > double(hi))
                return warn(std::format("'{}' needs a whole number 0 .. {}", key, hi));
            out = std::uint64_t(v);
        };
        if (key == "look.tone")
            one(l.skin.tone, 0, 1);
        else if (key == "look.warmth")
            one(l.skin.warmth, 0, 1);
        else if (key == "look.flush")
            one(l.skin.flush, 0, 1);
        else if (key == "look.freckles")
            one(l.skin.freckles, 0, 1);
        else if (key == "look.stubble")
            one(l.skin.stubble, 0, 1);
        else if (key == "look.brows")
            one(l.skin.brows, 0, 1);
        else if (key == "look.pores")
            one(l.skin.pores, 0, 2);
        else if (key == "look.seed")
            whole(l.skin.seed, 1ull << 53);
        else if (key == "look.iris")
            three(l.skin.iris_color);
        else if (key == "look.hair_color")
            three(l.skin.hair_color);
        else if (key == "look.color")
            three(l.flat_color);
        else if (key == "look.textures") {
            std::uint64_t v = l.texture_size;
            whole(v, 8192);
            if (v != 0 && (v < 256 || !is_power_of_two(std::uint32_t(v))))
                warn("'look.textures' needs 0 or a power of two 256 .. 8192");
            else
                l.texture_size = std::uint32_t(v);
        } else if (key == "hair.style") {
            const auto names = hair_style_names();
            const auto it = f.size() == 2 ? std::find(names.begin(), names.end(), f[1]) : names.end();
            if (it == names.end())
                warn("'hair.style' needs none, crop, side_part, bob or long");
            else
                l.hair_style = HairStyle(it - names.begin());
        } else if (key == "hair.length")
            one(l.hair_length, 0.3f, 2.0f);
        else if (key == "hair.density")
            one(l.hair_density, 0.25f, 2.0f);
        else if (key == "hair.seed") {
            std::uint64_t v = l.hair_seed;
            whole(v, 0xffffffffull);
            l.hair_seed = std::uint32_t(v);
        } else
            warn(std::format("unknown look '{}'", key));
    }
    return r;
}

Body generate(const Design& design, const Look& look, bool textures) {
    Body body = generate(design.resolve());
    if (look.hair_style != HairStyle::None) {
        HairOptions h;
        h.style = look.hair_style;
        h.length_scale = look.hair_length;
        h.density = look.hair_density;
        h.color = look.skin.hair_color;
        h.seed = look.hair_seed;
        (void)add_hair(body, h);
    }
    if (textures && look.texture_size >= 256) {
        BakeOptions o;
        o.skin_size = look.texture_size;
        o.eye_size = std::min<std::uint32_t>(512, look.texture_size);
        o.mouth_size = std::min<std::uint32_t>(512, look.texture_size);
        if (bake_materials(body, look.skin, o)) return body;
    }
    // Untextured: flat skin, hair-coloured brows and (texture-free) iris.
    for (BodyPart& p : body.parts) {
        if (p.name == "skin")
            p.base_color = {look.flat_color[0], look.flat_color[1], look.flat_color[2], 1};
        else if (p.name == "eye_brows")
            p.base_color = {look.skin.hair_color[0], look.skin.hair_color[1], look.skin.hair_color[2], 1};
        else if (p.name == "eye_iris")
            p.base_color = {look.skin.iris_color[0], look.skin.iris_color[1], look.skin.iris_color[2], 1};
    }
    return body;
}

std::vector<std::array<float, 3>> preview_colors(const Body& body) {
    const std::size_t V = body.positions.size();
    std::vector<std::array<float, 3>> out(V, {0.8f, 0.8f, 0.8f});
    // Later parts win where vertices are shared (they are not, in MIMIC; parts own their vertices).
    for (const BodyPart& p : body.parts) {
        const Texture* tex = p.base_color_texture >= 0 && std::size_t(p.base_color_texture) < body.textures.size()
                                 ? &body.textures[std::size_t(p.base_color_texture)]
                                 : nullptr;
        if (tex &&
            (tex->width == 0 || tex->height == 0 || tex->rgba.size() < std::size_t(tex->width) * tex->height * 4))
            tex = nullptr;
        const std::uint32_t end =
            std::min<std::uint32_t>(p.first_index + p.index_count, std::uint32_t(body.indices.size()));
        for (std::uint32_t i = p.first_index; i < end; ++i) {
            const std::uint32_t v = body.indices[i];
            if (v >= V) continue;
            std::array<float, 3> c{p.base_color[0], p.base_color[1], p.base_color[2]};
            if (tex && v < body.uvs.size()) {
                // Nearest texel at the vertex UV (row 0 = v 0, wrapped).
                const float u = body.uvs[v][0] - std::floor(body.uvs[v][0]),
                            w = body.uvs[v][1] - std::floor(body.uvs[v][1]);
                const std::uint32_t x = std::min(tex->width - 1, std::uint32_t(u * float(tex->width)));
                const std::uint32_t y = std::min(tex->height - 1, std::uint32_t(w * float(tex->height)));
                const std::uint8_t* px = &tex->rgba[(std::size_t(y) * tex->width + x) * 4];
                for (int k = 0; k < 3; ++k)
                    c[std::size_t(k)] *= srgb_to_linear(px[k]);
            }
            out[v] = c;
        }
    }
    return out;
}

std::vector<std::uint32_t> preview_indices(const Body& body, bool masked) {
    std::vector<std::uint32_t> out;
    out.reserve(body.indices.size());
    for (const BodyPart& p : body.parts) {
        if (p.base_color[3] < 1.0f) continue;
        if (p.alpha_cutoff > 0 && !masked) continue;
        const std::uint32_t end =
            std::min<std::uint32_t>(p.first_index + p.index_count, std::uint32_t(body.indices.size()));
        out.insert(out.end(), body.indices.begin() + p.first_index, body.indices.begin() + end);
    }
    return out;
}

} // namespace gamut::anatomy::mimic
