// SPDX-License-Identifier: Apache-2.0
// Photo to mesh (ADR-0264). See photo_mesh.hpp for what the method recovers and what it guesses.
#include "victus/assets/photo_mesh.hpp"

#include "victus/core/json.hpp"
#include "victus/render/mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>

namespace victus::assets {
namespace {

constexpr std::uint32_t kMaxTexture = 4096;

[[nodiscard]] float luma(const std::uint8_t* p) noexcept {
    return (0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2]) / 255.0f;
}

[[nodiscard]] float smoothstep01(float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Box-downsamples an RGBA8 image so neither side exceeds `max_side` (aspect kept).
[[nodiscard]] render::Image fit_image(const render::Image& src, std::uint32_t max_side) {
    const std::uint32_t longer = std::max(src.width, src.height);
    if (longer <= max_side) return src;
    const double s = static_cast<double>(max_side) / longer;
    render::Image dst;
    dst.width = std::max(1u, static_cast<std::uint32_t>(std::lround(src.width * s)));
    dst.height = std::max(1u, static_cast<std::uint32_t>(std::lround(src.height * s)));
    dst.pixels.resize(std::size_t{dst.width} * dst.height * 4);
    for (std::uint32_t y = 0; y < dst.height; ++y) {
        const std::uint32_t y0 = y * src.height / dst.height;
        const std::uint32_t y1 = std::max(y0 + 1, (y + 1) * src.height / dst.height);
        for (std::uint32_t x = 0; x < dst.width; ++x) {
            const std::uint32_t x0 = x * src.width / dst.width;
            const std::uint32_t x1 = std::max(x0 + 1, (x + 1) * src.width / dst.width);
            std::array<std::uint64_t, 4> sum{};
            for (std::uint32_t sy = y0; sy < y1; ++sy)
                for (std::uint32_t sx = x0; sx < x1; ++sx)
                    for (int c = 0; c < 4; ++c) sum[c] += src.pixels[(std::size_t{sy} * src.width + sx) * 4 + c];
            const std::uint64_t n = std::uint64_t{y1 - y0} * (x1 - x0);
            for (int c = 0; c < 4; ++c)
                dst.pixels[(std::size_t{y} * dst.width + x) * 4 + c] = static_cast<std::uint8_t>((sum[c] + n / 2) / n);
        }
    }
    return dst;
}

// Resamples a byte mask to w x h by area coverage (>= 50% of the source block is set).
[[nodiscard]] std::vector<std::uint8_t> resample_mask(const std::vector<std::uint8_t>& mask, std::uint32_t sw,
                                                      std::uint32_t sh, std::uint32_t w, std::uint32_t h) {
    std::vector<std::uint8_t> out(std::size_t{w} * h, 0);
    for (std::uint32_t y = 0; y < h; ++y) {
        const std::uint32_t y0 = y * sh / h, y1 = std::max(y0 + 1, (y + 1) * sh / h);
        for (std::uint32_t x = 0; x < w; ++x) {
            const std::uint32_t x0 = x * sw / w, x1 = std::max(x0 + 1, (x + 1) * sw / w);
            std::uint64_t on = 0;
            for (std::uint32_t sy = y0; sy < y1; ++sy)
                for (std::uint32_t sx = x0; sx < x1; ++sx) on += mask[std::size_t{sy} * sw + sx] ? 1 : 0;
            out[std::size_t{y} * w + x] = (on * 2 >= std::uint64_t{y1 - y0} * (x1 - x0)) ? 1 : 0;
        }
    }
    return out;
}

// Separable box blur of `v` weighted by `w` (normalized convolution): blur(v*w) / blur(w), so
// background outside the subject does not leak into it. Three passes approximate a Gaussian.
[[nodiscard]] std::vector<float> masked_blur(const std::vector<float>& v, const std::vector<float>& w,
                                             std::uint32_t width, std::uint32_t height, int radius) {
    std::vector<float> num(v.size()), den(w);
    for (std::size_t i = 0; i < v.size(); ++i) num[i] = v[i] * w[i];
    if (radius <= 0) return v;
    std::vector<float> tmp(v.size());
    auto pass = [&](std::vector<float>& a, bool horizontal) {
        const std::uint32_t n = horizontal ? width : height, lines = horizontal ? height : width;
        std::vector<double> prefix(n + 1);
        for (std::uint32_t l = 0; l < lines; ++l) {
            auto at = [&](std::uint32_t k) -> std::size_t {
                return horizontal ? std::size_t{l} * width + k : std::size_t{k} * width + l;
            };
            prefix[0] = 0;
            for (std::uint32_t k = 0; k < n; ++k) prefix[k + 1] = prefix[k] + a[at(k)];
            for (std::uint32_t k = 0; k < n; ++k) {
                const int lo = std::max(0, static_cast<int>(k) - radius);
                const int hi = std::min(static_cast<int>(n) - 1, static_cast<int>(k) + radius);
                tmp[at(k)] = static_cast<float>((prefix[hi + 1] - prefix[lo]) / (2 * radius + 1));
            }
            for (std::uint32_t k = 0; k < n; ++k) a[at(k)] = tmp[at(k)];
        }
    };
    for (int i = 0; i < 3; ++i) {
        pass(num, true), pass(num, false);
        pass(den, true), pass(den, false);
    }
    std::vector<float> out(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) out[i] = den[i] > 1e-6f ? num[i] / den[i] : v[i];
    return out;
}

// High-passed luminance of `image` inside `mask` (0/1 per pixel), roughly in [-0.5, 0.5].
[[nodiscard]] std::vector<float> relief_signal(const render::Image& image, const std::vector<std::uint8_t>& mask,
                                               int radius) {
    const std::size_t n = std::size_t{image.width} * image.height;
    std::vector<float> lum(n), w(n);
    for (std::size_t i = 0; i < n; ++i) {
        lum[i] = luma(&image.pixels[i * 4]);
        w[i] = mask[i] ? 1.0f : 0.0f;
    }
    const auto low = masked_blur(lum, w, image.width, image.height, radius);
    for (std::size_t i = 0; i < n; ++i) lum[i] = mask[i] ? lum[i] - low[i] : 0.0f;
    return lum;
}

// Labels 4-connected components of `mask` and clears those smaller than `min_pixels`.
void drop_islands(std::vector<std::uint8_t>& mask, std::uint32_t w, std::uint32_t h, std::size_t min_pixels) {
    if (min_pixels <= 1) return;
    std::vector<std::int32_t> label(mask.size(), -1);
    std::vector<std::size_t> stack, members;
    for (std::size_t start = 0; start < mask.size(); ++start) {
        if (!mask[start] || label[start] >= 0) continue;
        members.clear();
        stack.assign(1, start);
        label[start] = 1;
        while (!stack.empty()) {
            const std::size_t i = stack.back();
            stack.pop_back();
            members.push_back(i);
            const std::uint32_t x = static_cast<std::uint32_t>(i % w), y = static_cast<std::uint32_t>(i / w);
            const std::size_t nb[4] = {x > 0 ? i - 1 : i, x + 1 < w ? i + 1 : i, y > 0 ? i - w : i, y + 1 < h ? i + w : i};
            for (std::size_t j : nb)
                if (j != i && mask[j] && label[j] < 0) label[j] = 1, stack.push_back(j);
        }
        if (members.size() < min_pixels)
            for (std::size_t i : members) mask[i] = 0;
    }
}

// Grows subject colours into the background (a few pixels per pass) so texture filtering and
// mipmaps at the silhouette never pick up the backdrop. Alpha becomes opaque.
void pad_colours(render::Image& image, const std::vector<std::uint8_t>& mask, int passes) {
    const std::uint32_t w = image.width, h = image.height;
    std::vector<std::uint8_t> known(mask);
    std::vector<std::uint8_t> next;
    for (int pass = 0; pass < passes; ++pass) {
        next = known;
        bool changed = false;
        for (std::uint32_t y = 0; y < h; ++y)
            for (std::uint32_t x = 0; x < w; ++x) {
                const std::size_t i = std::size_t{y} * w + x;
                if (known[i]) continue;
                std::array<std::uint32_t, 3> sum{};
                std::uint32_t count = 0;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int nx = static_cast<int>(x) + dx, ny = static_cast<int>(y) + dy;
                        if (nx < 0 || ny < 0 || nx >= static_cast<int>(w) || ny >= static_cast<int>(h)) continue;
                        const std::size_t j = std::size_t(ny) * w + std::size_t(nx);
                        if (!known[j]) continue;
                        for (int c = 0; c < 3; ++c) sum[c] += image.pixels[j * 4 + c];
                        ++count;
                    }
                if (count == 0) continue;
                for (int c = 0; c < 3; ++c) image.pixels[i * 4 + c] = static_cast<std::uint8_t>(sum[c] / count);
                next[i] = 1;
                changed = true;
            }
        known.swap(next);
        if (!changed) break;
    }
    for (std::size_t i = 0; i < mask.size(); ++i) image.pixels[i * 4 + 3] = 255;
}

// Red-black SOR sweeps of lap(u) = -1 (cell units) on `inside` cells.
void relax(std::vector<float>& u, const std::vector<std::uint8_t>& inside, std::uint32_t w, std::uint32_t h,
           int sweeps) {
    constexpr float kOmega = 1.85f;
    auto at = [&](int x, int y) -> float {
        if (x < 0 || y < 0 || x >= static_cast<int>(w) || y >= static_cast<int>(h)) return 0.0f;
        return u[std::size_t(y) * w + std::size_t(x)];
    };
    for (int s = 0; s < sweeps; ++s)
        for (int colour = 0; colour < 2; ++colour)
            for (std::uint32_t y = 0; y < h; ++y)
                for (std::uint32_t x = (y + colour) & 1u; x < w; x += 2) {
                    const std::size_t i = std::size_t{y} * w + x;
                    if (!inside[i]) continue;
                    const int ix = static_cast<int>(x), iy = static_cast<int>(y);
                    const float gs = 0.25f * (at(ix - 1, iy) + at(ix + 1, iy) + at(ix, iy - 1) + at(ix, iy + 1) + 1.0f);
                    u[i] = std::max(0.0f, u[i] + kOmega * (gs - u[i]));
                }
}

// Coarse-to-fine solve: the coarse solution (u scales with length squared, so x4 per level)
// seeds each finer level, which then needs only a few sweeps.
[[nodiscard]] std::vector<float> solve_poisson(const std::vector<std::uint8_t>& inside, std::uint32_t w,
                                               std::uint32_t h) {
    std::vector<float> u(inside.size(), 0.0f);
    if (w > 24 && h > 24) {
        const std::uint32_t cw = (w + 1) / 2, ch = (h + 1) / 2;
        std::vector<std::uint8_t> coarse(std::size_t{cw} * ch, 0);
        for (std::uint32_t y = 0; y < ch; ++y)
            for (std::uint32_t x = 0; x < cw; ++x) {
                int on = 0, total = 0;
                for (std::uint32_t dy = 0; dy < 2; ++dy)
                    for (std::uint32_t dx = 0; dx < 2; ++dx) {
                        const std::uint32_t fx = 2 * x + dx, fy = 2 * y + dy;
                        if (fx >= w || fy >= h) continue;
                        ++total;
                        on += inside[std::size_t{fy} * w + fx] ? 1 : 0;
                    }
                coarse[std::size_t{y} * cw + x] = (on * 2 > total) ? 1 : 0;
            }
        const auto cu = solve_poisson(coarse, cw, ch);
        for (std::uint32_t y = 0; y < h; ++y)
            for (std::uint32_t x = 0; x < w; ++x) {
                const std::size_t i = std::size_t{y} * w + x;
                if (inside[i]) u[i] = 4.0f * cu[std::size_t{y / 2} * cw + x / 2];
            }
        relax(u, inside, w, h, 40);
    } else {
        relax(u, inside, w, h, 600);
    }
    return u;
}

[[nodiscard]] std::uint32_t pixel_index(std::uint32_t x, std::uint32_t y, std::uint32_t w) noexcept {
    return y * w + x;
}

[[nodiscard]] render::Image grey_image(const std::vector<std::uint8_t>& v, std::uint32_t w, std::uint32_t h) {
    render::Image img;
    img.width = w, img.height = h;
    img.pixels.resize(std::size_t{w} * h * 4);
    for (std::size_t i = 0; i < v.size(); ++i) {
        img.pixels[i * 4 + 0] = img.pixels[i * 4 + 1] = img.pixels[i * 4 + 2] = v[i];
        img.pixels[i * 4 + 3] = 255;
    }
    return img;
}

[[nodiscard]] CookedTexture make_texture(std::string name, const render::Image& image, bool srgb) {
    CookedTexture t;
    t.name = std::move(name);
    t.srgb = srgb;
    t.mips = render::build_mip_chain(image, srgb);
    return t;
}

} // namespace

std::vector<std::uint8_t> photo_subject_mask(const render::Image& photo, PhotoMask mode, float tolerance,
                                             float min_island, PhotoMask* used) {
    const std::uint32_t w = photo.width, h = photo.height;
    const std::size_t n = std::size_t{w} * h;
    std::vector<std::uint8_t> mask(n, 255);
    if (n == 0 || photo.pixels.size() < n * 4) {
        if (used) *used = PhotoMask::None;
        return {};
    }
    if (mode == PhotoMask::Auto) {
        std::size_t transparent = 0;
        for (std::size_t i = 0; i < n; ++i) transparent += photo.pixels[i * 4 + 3] < 128 ? 1 : 0;
        if (transparent > n / 200) {
            mode = PhotoMask::Alpha;
        } else {
            // A plain backdrop: nine in ten border pixels within the tolerance of the border's
            // median colour. The border flood fill keeps the photo's own outline exactly; busier
            // backgrounds (a sky over a floor, a room) go to the graph cut.
            std::array<std::vector<std::uint8_t>, 3> border;
            auto add = [&](std::uint32_t x, std::uint32_t y) {
                for (int c = 0; c < 3; ++c) border[c].push_back(photo.pixels[pixel_index(x, y, w) * 4ull + c]);
            };
            for (std::uint32_t x = 0; x < w; ++x) add(x, 0), add(x, h - 1);
            for (std::uint32_t y = 0; y < h; ++y) add(0, y), add(w - 1, y);
            std::array<float, 3> med{};
            for (int c = 0; c < 3; ++c) {
                auto b = border[c];
                std::nth_element(b.begin(), b.begin() + static_cast<std::ptrdiff_t>(b.size() / 2), b.end());
                med[c] = b[b.size() / 2] / 255.0f;
            }
            std::size_t close = 0;
            const float tol2 = tolerance * tolerance * 3.0f;
            for (std::size_t s = 0; s < border[0].size(); ++s) {
                float d = 0;
                for (int c = 0; c < 3; ++c) d += (border[c][s] / 255.0f - med[c]) * (border[c][s] / 255.0f - med[c]);
                close += d <= tol2 ? 1 : 0;
            }
            mode = close * 10 >= border[0].size() * 9 ? PhotoMask::Border : PhotoMask::Segment;
        }
    }
    if (mode == PhotoMask::Segment) {
        mask = segment_subject(photo);
        std::size_t on = 0;
        for (auto m : mask) on += m ? 1 : 0;
        if (on < n / 200) { // nothing separable: treat the frame as a relief panel
            mask.assign(n, 255);
            mode = PhotoMask::None;
        }
    }
    if (mode == PhotoMask::Alpha) {
        for (std::size_t i = 0; i < n; ++i) mask[i] = photo.pixels[i * 4 + 3] >= 128 ? 255 : 0;
    } else if (mode == PhotoMask::Border) {
        // Background colour: per-channel median of the border pixels.
        std::array<std::vector<std::uint8_t>, 3> border;
        auto add = [&](std::uint32_t x, std::uint32_t y) {
            for (int c = 0; c < 3; ++c) border[c].push_back(photo.pixels[pixel_index(x, y, w) * 4ull + c]);
        };
        for (std::uint32_t x = 0; x < w; ++x) add(x, 0), add(x, h - 1);
        for (std::uint32_t y = 0; y < h; ++y) add(0, y), add(w - 1, y);
        std::array<float, 3> bg{};
        for (int c = 0; c < 3; ++c) {
            auto& b = border[c];
            std::nth_element(b.begin(), b.begin() + static_cast<std::ptrdiff_t>(b.size() / 2), b.end());
            bg[c] = b[b.size() / 2] / 255.0f;
        }
        const float tol2 = tolerance * tolerance * 3.0f;
        auto is_bg = [&](std::size_t i) {
            float d = 0;
            for (int c = 0; c < 3; ++c) {
                const float e = photo.pixels[i * 4 + c] / 255.0f - bg[c];
                d += e * e;
            }
            return d <= tol2;
        };
        // Flood fill from the border through background-coloured pixels only, so subject pixels
        // that happen to match the backdrop (a white shirt on white) stay subject when enclosed.
        std::vector<std::size_t> stack;
        auto seed = [&](std::size_t i) {
            if (mask[i] && is_bg(i)) mask[i] = 0, stack.push_back(i);
        };
        for (std::uint32_t x = 0; x < w; ++x) seed(pixel_index(x, 0, w)), seed(pixel_index(x, h - 1, w));
        for (std::uint32_t y = 0; y < h; ++y) seed(pixel_index(0, y, w)), seed(pixel_index(w - 1, y, w));
        while (!stack.empty()) {
            const std::size_t i = stack.back();
            stack.pop_back();
            const std::uint32_t x = static_cast<std::uint32_t>(i % w), y = static_cast<std::uint32_t>(i / w);
            if (x > 0) seed(i - 1);
            if (x + 1 < w) seed(i + 1);
            if (y > 0) seed(i - w);
            if (y + 1 < h) seed(i + w);
        }
        std::size_t background = 0;
        for (auto m : mask) background += m ? 0 : 1;
        // A backdrop covering under 1% of the frame is noise along the edges, not a backdrop.
        if (background < n / 100) {
            std::fill(mask.begin(), mask.end(), std::uint8_t{255});
            mode = PhotoMask::None;
        }
    }
    if (mode != PhotoMask::None) {
        drop_islands(mask, w, h, static_cast<std::size_t>(std::max(0.0f, min_island) * static_cast<float>(n)));
    }
    if (used) *used = mode;
    return mask;
}

std::vector<float> inflate_silhouette(std::span<const std::uint8_t> inside, std::uint32_t width,
                                      std::uint32_t height) {
    std::vector<std::uint8_t> in(inside.begin(), inside.end());
    in.resize(std::size_t{width} * height, 0);
    for (auto& v : in) v = v ? 1 : 0;
    auto u = solve_poisson(in, width, height);
    for (auto& v : u) v = std::sqrt(std::max(0.0f, 4.0f * v));
    return u;
}

Result<PhotoMesh> photo_to_mesh(const render::Image& source, const PhotoMeshSettings& s) {
    if (source.width < 4 || source.height < 4 || source.pixels.size() < std::size_t{source.width} * source.height * 4)
        return make_error(ErrorCode::InvalidArgument, "photo is empty or smaller than 4x4 pixels");
    if (s.resolution < 16 || s.resolution > 2048)
        return make_error(ErrorCode::InvalidArgument, std::format("resolution {} is outside 16..2048", s.resolution));
    auto finite_in = [](float v, float lo, float hi) { return std::isfinite(v) && v >= lo && v <= hi; };
    if (!finite_in(s.width, 1e-3f, 1e4f)) return make_error(ErrorCode::InvalidArgument, "width must be 0.001..10000 m");
    if (!finite_in(s.inflation, 0.0f, 4.0f)) return make_error(ErrorCode::InvalidArgument, "inflation must be 0..4");
    if (!finite_in(s.detail, -1e3f, 1e3f)) return make_error(ErrorCode::InvalidArgument, "detail is not finite");
    if (!finite_in(s.detail_radius, 0.0f, 0.5f))
        return make_error(ErrorCode::InvalidArgument, "detail_radius must be 0..0.5");
    if (!finite_in(s.back_depth, 0.0f, 4.0f)) return make_error(ErrorCode::InvalidArgument, "back_depth must be 0..4");
    if (!finite_in(s.background_tolerance, 0.0f, 1.0f))
        return make_error(ErrorCode::InvalidArgument, "background_tolerance must be 0..1");

    PhotoMesh out;
    const render::Image photo = fit_image(source, kMaxTexture);
    const std::uint32_t pw = photo.width, ph = photo.height;
    auto mask = photo_subject_mask(photo, s.mask, s.background_tolerance, s.min_island, &out.mask_used);
    std::size_t on = 0;
    for (auto m : mask) on += m ? 1 : 0;
    out.coverage = static_cast<float>(on) / static_cast<float>(mask.size());
    if (on == 0) return make_error(ErrorCode::InvalidArgument, "no subject found in the photo (the mask is empty)");
    out.mask = grey_image(mask, pw, ph);

    // Vertex grid: `resolution` samples along the longer side.
    const std::uint32_t longer = std::max(pw, ph);
    const std::uint32_t gw = std::max(2u, static_cast<std::uint32_t>(std::lround(double(pw) * s.resolution / longer)));
    const std::uint32_t gh = std::max(2u, static_cast<std::uint32_t>(std::lround(double(ph) * s.resolution / longer)));
    out.grid_width = gw, out.grid_height = gh;
    const float cell = s.width / static_cast<float>(std::max(gw, gh) - 1);
    const auto gmask = resample_mask(mask, pw, ph, gw, gh);
    const std::size_t gn = std::size_t{gw} * gh;

    // Cells whose four corners are covered become two triangles each. Vertices on a cell edge
    // with a single neighbouring cell are the outline, which the back shares with the front. An
    // interior edge joining two outline vertices would then belong to four triangles, so each
    // cell takes the diagonal that avoids that, and cells where every choice makes one (parts a
    // single cell thin) are removed until none is left.
    const std::uint32_t cw = gw - 1, ch = gh - 1;
    std::vector<std::uint8_t> cells(std::size_t{cw} * ch, 0);
    for (std::uint32_t y = 0; y < ch; ++y)
        for (std::uint32_t x = 0; x < cw; ++x) {
            const std::uint32_t a = pixel_index(x, y, gw);
            cells[std::size_t{y} * cw + x] = gmask[a] && gmask[a + 1] && gmask[a + gw] && gmask[a + gw + 1];
        }
    auto cell_at = [&](int x, int y) -> bool {
        return x >= 0 && y >= 0 && x < static_cast<int>(cw) && y < static_cast<int>(ch) && cells[std::size_t(y) * cw + std::size_t(x)];
    };
    std::vector<std::uint8_t> used(gn, 0), outline(gn, 0);
    for (int pass = 0; pass < 4096; ++pass) {
        std::fill(used.begin(), used.end(), std::uint8_t{0});
        std::fill(outline.begin(), outline.end(), std::uint8_t{0});
        for (std::uint32_t y = 0; y < ch; ++y)
            for (std::uint32_t x = 0; x < cw; ++x) {
                if (!cells[std::size_t{y} * cw + x]) continue;
                const int ix = static_cast<int>(x), iy = static_cast<int>(y);
                const std::uint32_t a = pixel_index(x, y, gw), b = a + 1, c = a + gw, d = c + 1;
                used[a] = used[b] = used[c] = used[d] = 1;
                if (!cell_at(ix, iy - 1)) outline[a] = outline[b] = 1; // top edge
                if (!cell_at(ix, iy + 1)) outline[c] = outline[d] = 1; // bottom edge
                if (!cell_at(ix - 1, iy)) outline[a] = outline[c] = 1; // left edge
                if (!cell_at(ix + 1, iy)) outline[b] = outline[d] = 1; // right edge
            }
        std::vector<std::size_t> thin;
        for (std::uint32_t y = 0; y < ch; ++y)
            for (std::uint32_t x = 0; x < cw; ++x) {
                if (!cells[std::size_t{y} * cw + x]) continue;
                const int ix = static_cast<int>(x), iy = static_cast<int>(y);
                const std::uint32_t a = pixel_index(x, y, gw), b = a + 1, c = a + gw, d = c + 1;
                const bool chord_edge = (cell_at(ix, iy - 1) && outline[a] && outline[b]) ||
                                        (cell_at(ix, iy + 1) && outline[c] && outline[d]) ||
                                        (cell_at(ix - 1, iy) && outline[a] && outline[c]) ||
                                        (cell_at(ix + 1, iy) && outline[b] && outline[d]);
                const bool both_diagonals = outline[b] && outline[c] && outline[a] && outline[d];
                if (chord_edge || both_diagonals) thin.push_back(std::size_t{y} * cw + x);
            }
        if (thin.empty()) break;
        for (auto i : thin) cells[i] = 0;
    }
    std::vector<std::array<std::uint32_t, 3>> tris;
    for (std::uint32_t y = 0; y < ch; ++y)
        for (std::uint32_t x = 0; x < cw; ++x) {
            if (!cells[std::size_t{y} * cw + x]) continue;
            const std::uint32_t a = pixel_index(x, y, gw), b = a + 1, c = a + gw, d = c + 1;
            // Front faces +Z; image rows run downward (-Y), so (a, c, b) is counter-clockwise.
            if (!(outline[b] && outline[c])) {
                tris.push_back({a, c, b});
                tris.push_back({b, c, d});
            } else {
                tris.push_back({a, c, d});
                tris.push_back({a, d, b});
            }
        }
    if (tris.empty()) return make_error(ErrorCode::InvalidArgument, "the subject is too thin for the grid resolution");
    std::vector<std::uint8_t> interior(gn, 0);
    for (std::size_t i = 0; i < gn; ++i) interior[i] = used[i] && !outline[i];
    const auto inflate = inflate_silhouette(interior, gw, gh); // cell units

    // Relief at grid resolution: the photo resampled to the grid, high-passed inside the subject.
    render::Image grid_photo;
    grid_photo.width = gw, grid_photo.height = gh;
    grid_photo.pixels.resize(gn * 4);
    for (std::uint32_t y = 0; y < gh; ++y)
        for (std::uint32_t x = 0; x < gw; ++x) {
            const std::uint32_t sx = std::min(pw - 1, static_cast<std::uint32_t>((x + 0.5) * pw / gw));
            const std::uint32_t sy = std::min(ph - 1, static_cast<std::uint32_t>((y + 0.5) * ph / gh));
            std::memcpy(&grid_photo.pixels[pixel_index(x, y, gw) * 4ull], &photo.pixels[pixel_index(sx, sy, pw) * 4ull], 4);
        }
    const int grid_radius = std::max(1, static_cast<int>(std::lround(s.detail_radius * std::max(gw, gh))));
    const auto grid_relief = relief_signal(grid_photo, gmask, grid_radius);
    const float relief_sign = s.invert_detail ? -1.0f : 1.0f;

    std::vector<float> zf(gn, 0.0f), zb(gn, 0.0f);
    for (std::size_t i = 0; i < gn; ++i) {
        if (!used[i]) continue;
        const float h = inflate[i] * s.inflation * cell;
        const float fade = smoothstep01(inflate[i] / 3.0f); // keep the outline on the z = 0 plane
        zf[i] = h + relief_sign * s.detail * grid_relief[i] * fade;
        zb[i] = -h * s.back_depth;
    }

    // Subject bounds: centre horizontally, rest the lowest point on y = 0.
    std::uint32_t minx = gw, maxx = 0, maxy = 0;
    for (std::uint32_t y = 0; y < gh; ++y)
        for (std::uint32_t x = 0; x < gw; ++x)
            if (used[pixel_index(x, y, gw)]) minx = std::min(minx, x), maxx = std::max(maxx, x), maxy = std::max(maxy, y);
    const float cx = 0.5f * static_cast<float>(minx + maxx);

    render::MeshData mesh;
    std::vector<std::uint32_t> front(gn, UINT32_MAX), back(gn, UINT32_MAX);
    auto vertex = [&](std::uint32_t x, std::uint32_t y, float z) {
        render::Vertex3D v;
        v.position = {(static_cast<float>(x) - cx) * cell, static_cast<float>(maxy - y) * cell, z};
        v.normal = {0, 0, z >= 0 ? 1.0f : -1.0f};
        v.uv = {(static_cast<float>(x) + 0.5f) / gw, (static_cast<float>(y) + 0.5f) / gh};
        mesh.vertices.push_back(v);
        return static_cast<std::uint32_t>(mesh.vertices.size() - 1);
    };
    float max_depth = 0.0f;
    for (std::uint32_t y = 0; y < gh; ++y)
        for (std::uint32_t x = 0; x < gw; ++x) {
            const std::size_t i = pixel_index(x, y, gw);
            if (!used[i]) continue;
            front[i] = vertex(x, y, zf[i]);
            max_depth = std::max(max_depth, zf[i]);
        }
    for (const auto& t : tris) mesh.indices.insert(mesh.indices.end(), {front[t[0]], front[t[1]], front[t[2]]});
    if (s.back) {
        for (std::uint32_t y = 0; y < gh; ++y)
            for (std::uint32_t x = 0; x < gw; ++x) {
                const std::size_t i = pixel_index(x, y, gw);
                if (!used[i]) continue;
                back[i] = outline[i] ? front[i] : vertex(x, y, zb[i]); // shared outline: watertight
            }
        for (const auto& t : tris) mesh.indices.insert(mesh.indices.end(), {back[t[0]], back[t[2]], back[t[1]]});
    }
    out.max_depth = max_depth;
    render::compute_normals(mesh);
    render::compute_tangents(mesh);
    (void)render::generate_lods(mesh);
    render::optimize_mesh(mesh);

    // Depth preview (grid resolution).
    std::vector<std::uint8_t> depth8(gn, 0);
    for (std::size_t i = 0; i < gn; ++i)
        if (used[i] && max_depth > 0)
            depth8[i] = static_cast<std::uint8_t>(std::lround(std::clamp(zf[i] / max_depth, 0.0f, 1.0f) * 254.0f) + 1);
    out.depth = grey_image(depth8, gw, gh);

    // Textures: the photo itself (colours padded past the silhouette) and the relief normal map.
    render::Image albedo = photo;
    std::vector<std::uint8_t> bin(mask.size());
    for (std::size_t i = 0; i < mask.size(); ++i) bin[i] = mask[i] ? 1 : 0;
    pad_colours(albedo, bin, 16);
    CookedModel& model = out.model;
    model.textures.push_back(make_texture(s.name + "_basecolor", albedo, true));

    ModelMaterial mat;
    mat.name = s.name;
    mat.metallic = 0.0f;
    mat.roughness = 0.65f;
    mat.unlit = s.unlit;
    mat.base_color_texture = 0;
    if (s.normal_map && s.detail != 0.0f && !s.unlit) {
        const int radius = std::max(1, static_cast<int>(std::lround(s.detail_radius * longer)));
        const auto relief = relief_signal(photo, bin, radius);
        const float texel = s.width / static_cast<float>(longer); // metres per texel
        render::Image nm;
        nm.width = pw, nm.height = ph;
        nm.pixels.resize(std::size_t{pw} * ph * 4);
        auto hgt = [&](int x, int y) {
            x = std::clamp(x, 0, static_cast<int>(pw) - 1), y = std::clamp(y, 0, static_cast<int>(ph) - 1);
            return relief_sign * s.detail * relief[pixel_index(std::uint32_t(x), std::uint32_t(y), pw)];
        };
        for (std::uint32_t y = 0; y < ph; ++y)
            for (std::uint32_t x = 0; x < pw; ++x) {
                const int ix = static_cast<int>(x), iy = static_cast<int>(y);
                const float dx = (hgt(ix + 1, iy) - hgt(ix - 1, iy)) / (2.0f * texel) * s.normal_strength;
                const float drow = (hgt(ix, iy + 1) - hgt(ix, iy - 1)) / (2.0f * texel) * s.normal_strength;
                // Tangent space: +X along u, +Y up the image (rows run down), +Z out of the surface.
                math::Vec3 n{-dx, drow, 1.0f};
                const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
                auto enc = [](float c) { return static_cast<std::uint8_t>(std::lround((c * 0.5f + 0.5f) * 255.0f)); };
                std::uint8_t* p = &nm.pixels[pixel_index(x, y, pw) * 4ull];
                p[0] = enc(n.x / len), p[1] = enc(n.y / len), p[2] = enc(n.z / len), p[3] = 255;
            }
        model.textures.push_back(make_texture(s.name + "_normal", nm, false));
        mat.normal_texture = 1;
    }
    model.materials.push_back(std::move(mat));
    ModelMesh mm;
    mm.name = s.name;
    mm.data = std::move(mesh);
    model.meshes.push_back(std::move(mm));
    ModelNode node;
    node.name = s.name;
    node.meshes = {0};
    model.nodes.push_back(std::move(node));
    return out;
}

// ---------------------------------------------------------------------------------------------
// Binary glTF writer with textures.

Result<std::vector<std::uint8_t>> encode_textured_glb(const CookedModel& model) {
    if (model.meshes.empty()) return make_error(ErrorCode::InvalidArgument, "model has no meshes");
    std::vector<std::uint8_t> bin;
    json::Value views = json::Value::array(), accessors = json::Value::array();
    auto add_view = [&](const void* data, std::size_t bytes, int target) {
        while (bin.size() % 4) bin.push_back(0);
        const std::size_t offset = bin.size();
        const auto* p = static_cast<const std::uint8_t*>(data);
        bin.insert(bin.end(), p, p + bytes);
        json::Value v = json::Value::object();
        v.set("buffer", 0);
        v.set("byteOffset", static_cast<std::uint64_t>(offset));
        v.set("byteLength", static_cast<std::uint64_t>(bytes));
        if (target) v.set("target", target);
        views.push(std::move(v));
        return static_cast<std::uint32_t>(views.size() - 1);
    };
    auto add_accessor = [&](std::uint32_t view, int component, std::size_t count, const char* type,
                            json::Value min = {}, json::Value max = {}) {
        json::Value a = json::Value::object();
        a.set("bufferView", view);
        a.set("componentType", component);
        a.set("count", static_cast<std::uint64_t>(count));
        a.set("type", type);
        if (!min.is_null()) a.set("min", std::move(min)), a.set("max", std::move(max));
        accessors.push(std::move(a));
        return static_cast<std::uint32_t>(accessors.size() - 1);
    };

    json::Value meshes = json::Value::array();
    for (const auto& m : model.meshes) {
        const auto& verts = m.data.vertices;
        if (verts.empty() || m.data.indices.empty())
            return make_error(ErrorCode::InvalidArgument, std::format("mesh '{}' is empty", m.name));
        for (auto i : m.data.indices)
            if (i >= verts.size()) return make_error(ErrorCode::InvalidArgument, std::format("mesh '{}' has an index out of range", m.name));
        std::vector<float> pos, nrm, tan, uv;
        constexpr float kBig = std::numeric_limits<float>::max();
        std::array<float, 3> lo{kBig, kBig, kBig}, hi{-kBig, -kBig, -kBig};
        for (const auto& v : verts) {
            pos.insert(pos.end(), {v.position.x, v.position.y, v.position.z});
            nrm.insert(nrm.end(), {v.normal.x, v.normal.y, v.normal.z});
            tan.insert(tan.end(), {v.tangent.x, v.tangent.y, v.tangent.z, v.tangent.w < 0 ? -1.0f : 1.0f});
            uv.insert(uv.end(), {v.uv.x, v.uv.y});
            const float c[3] = {v.position.x, v.position.y, v.position.z};
            for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], c[k]), hi[k] = std::max(hi[k], c[k]);
        }
        json::Value jmin = json::Value::array(), jmax = json::Value::array();
        for (int k = 0; k < 3; ++k) jmin.push(lo[k]), jmax.push(hi[k]);
        json::Value attrs = json::Value::object();
        attrs.set("POSITION", add_accessor(add_view(pos.data(), pos.size() * 4, 34962), 5126, verts.size(), "VEC3",
                                           std::move(jmin), std::move(jmax)));
        attrs.set("NORMAL", add_accessor(add_view(nrm.data(), nrm.size() * 4, 34962), 5126, verts.size(), "VEC3"));
        attrs.set("TANGENT", add_accessor(add_view(tan.data(), tan.size() * 4, 34962), 5126, verts.size(), "VEC4"));
        attrs.set("TEXCOORD_0", add_accessor(add_view(uv.data(), uv.size() * 4, 34962), 5126, verts.size(), "VEC2"));
        json::Value prim = json::Value::object();
        prim.set("attributes", std::move(attrs));
        prim.set("indices", add_accessor(add_view(m.data.indices.data(), m.data.indices.size() * 4, 34963), 5125,
                                         m.data.indices.size(), "SCALAR"));
        prim.set("material", std::min<std::uint32_t>(m.material, static_cast<std::uint32_t>(std::max<std::size_t>(1, model.materials.size()) - 1)));
        prim.set("mode", 4);
        json::Value jm = json::Value::object();
        jm.set("name", m.name);
        json::Value prims = json::Value::array();
        prims.push(std::move(prim));
        jm.set("primitives", std::move(prims));
        meshes.push(std::move(jm));
    }

    json::Value images = json::Value::array(), textures = json::Value::array();
    for (const auto& t : model.textures) {
        if (t.mips.empty() || t.mips[0].empty())
            return make_error(ErrorCode::InvalidArgument, std::format("texture '{}' has no RGBA8 pixels", t.name));
        auto png = render::encode_png(t.mips[0]);
        if (!png) return png.error();
        json::Value img = json::Value::object();
        img.set("name", t.name);
        img.set("mimeType", "image/png");
        img.set("bufferView", add_view(png.value().data(), png.value().size(), 0));
        images.push(std::move(img));
        json::Value tex = json::Value::object();
        tex.set("sampler", 0);
        tex.set("source", static_cast<std::uint64_t>(images.size() - 1));
        textures.push(std::move(tex));
    }

    bool any_unlit = false;
    json::Value materials = json::Value::array();
    auto tex_ref = [&](std::int32_t index) {
        json::Value r = json::Value::object();
        r.set("index", index);
        return r;
    };
    auto valid_tex = [&](std::int32_t i) { return i >= 0 && static_cast<std::size_t>(i) < model.textures.size(); };
    for (const auto& mat : model.materials) {
        json::Value pbr = json::Value::object();
        json::Value bc = json::Value::array();
        bc.push(mat.base_color.r), bc.push(mat.base_color.g), bc.push(mat.base_color.b), bc.push(mat.base_color.a);
        pbr.set("baseColorFactor", std::move(bc));
        pbr.set("metallicFactor", mat.metallic);
        pbr.set("roughnessFactor", mat.roughness);
        if (valid_tex(mat.base_color_texture)) pbr.set("baseColorTexture", tex_ref(mat.base_color_texture));
        if (valid_tex(mat.metallic_roughness_texture))
            pbr.set("metallicRoughnessTexture", tex_ref(mat.metallic_roughness_texture));
        json::Value jm = json::Value::object();
        jm.set("name", mat.name);
        jm.set("pbrMetallicRoughness", std::move(pbr));
        if (valid_tex(mat.normal_texture)) {
            json::Value n = tex_ref(mat.normal_texture);
            n.set("scale", mat.normal_scale);
            jm.set("normalTexture", std::move(n));
        }
        if (valid_tex(mat.emissive_texture)) jm.set("emissiveTexture", tex_ref(mat.emissive_texture));
        if (mat.double_sided) jm.set("doubleSided", true);
        if (mat.unlit) {
            json::Value ext = json::Value::object();
            ext.set("KHR_materials_unlit", json::Value::object());
            jm.set("extensions", std::move(ext));
            any_unlit = true;
        }
        materials.push(std::move(jm));
    }
    if (model.materials.empty()) {
        json::Value jm = json::Value::object();
        jm.set("name", "default");
        materials.push(std::move(jm));
    }

    json::Value nodes = json::Value::array(), roots = json::Value::array();
    std::vector<json::Value> children(model.nodes.size(), json::Value::array());
    for (std::size_t i = 0; i < model.nodes.size(); ++i) {
        const auto parent = model.nodes[i].parent;
        if (parent >= 0 && static_cast<std::size_t>(parent) < i) children[std::size_t(parent)].push(static_cast<std::uint64_t>(i));
        else roots.push(static_cast<std::uint64_t>(i));
    }
    for (std::size_t i = 0; i < model.nodes.size(); ++i) {
        const auto& n = model.nodes[i];
        json::Value jn = json::Value::object();
        jn.set("name", n.name);
        json::Value t = json::Value::array(), r = json::Value::array(), sc = json::Value::array();
        t.push(n.translation.x), t.push(n.translation.y), t.push(n.translation.z);
        r.push(n.rotation.x), r.push(n.rotation.y), r.push(n.rotation.z), r.push(n.rotation.w);
        sc.push(n.scale.x), sc.push(n.scale.y), sc.push(n.scale.z);
        jn.set("translation", std::move(t));
        jn.set("rotation", std::move(r));
        jn.set("scale", std::move(sc));
        if (!n.meshes.empty() && n.meshes[0] < model.meshes.size()) jn.set("mesh", n.meshes[0]);
        if (children[i].size() > 0) jn.set("children", std::move(children[i]));
        nodes.push(std::move(jn));
    }
    if (model.nodes.empty()) {
        json::Value jn = json::Value::object();
        jn.set("mesh", 0);
        nodes.push(std::move(jn));
        roots.push(0);
    }

    while (bin.size() % 4) bin.push_back(0);
    json::Value doc = json::Value::object();
    json::Value asset = json::Value::object();
    asset.set("version", "2.0");
    asset.set("generator", "VICTUS photo_mesh");
    doc.set("asset", std::move(asset));
    if (any_unlit) {
        json::Value used = json::Value::array();
        used.push("KHR_materials_unlit");
        doc.set("extensionsUsed", std::move(used));
    }
    doc.set("scene", 0);
    json::Value scene = json::Value::object();
    scene.set("nodes", std::move(roots));
    json::Value scenes = json::Value::array();
    scenes.push(std::move(scene));
    doc.set("scenes", std::move(scenes));
    doc.set("nodes", std::move(nodes));
    doc.set("meshes", std::move(meshes));
    doc.set("materials", std::move(materials));
    if (textures.size() > 0) {
        json::Value sampler = json::Value::object();
        sampler.set("magFilter", 9729);
        sampler.set("minFilter", 9987);
        sampler.set("wrapS", 33071);
        sampler.set("wrapT", 33071);
        json::Value samplers = json::Value::array();
        samplers.push(std::move(sampler));
        doc.set("samplers", std::move(samplers));
        doc.set("images", std::move(images));
        doc.set("textures", std::move(textures));
    }
    doc.set("accessors", std::move(accessors));
    doc.set("bufferViews", std::move(views));
    json::Value buffer = json::Value::object();
    buffer.set("byteLength", static_cast<std::uint64_t>(bin.size()));
    json::Value buffers = json::Value::array();
    buffers.push(std::move(buffer));
    doc.set("buffers", std::move(buffers));

    std::string text = json::stringify(doc, false);
    while (text.size() % 4) text.push_back(' ');
    const std::uint64_t total = 12 + 8 + text.size() + 8 + bin.size();
    if (total > 0xFFFFFFFFull) return make_error(ErrorCode::InvalidArgument, "model is too large for a .glb (over 4 GiB)");
    std::vector<std::uint8_t> glb;
    glb.reserve(static_cast<std::size_t>(total));
    auto u32 = [&](std::uint32_t v) {
        for (int k = 0; k < 4; ++k) glb.push_back(static_cast<std::uint8_t>(v >> (8 * k)));
    };
    u32(0x46546C67u); // "glTF"
    u32(2);
    u32(static_cast<std::uint32_t>(total));
    u32(static_cast<std::uint32_t>(text.size()));
    u32(0x4E4F534Au); // "JSON"
    glb.insert(glb.end(), text.begin(), text.end());
    u32(static_cast<std::uint32_t>(bin.size()));
    u32(0x004E4942u); // "BIN\0"
    glb.insert(glb.end(), bin.begin(), bin.end());
    return glb;
}

Status save_textured_glb(const CookedModel& model, const fs::Path& path) {
    auto glb = encode_textured_glb(model);
    if (!glb) return glb.error();
    return fs::write_atomic(path, glb.value());
}

} // namespace victus::assets
