// SPDX-License-Identifier: Apache-2.0
// Image metrics for the rendering-artifact suite (docs/RENDERING_ARTIFACTS.md). Every metric works
// on what a player sees: the 8-bit sRGB output of SceneRenderer, decoded to linear light where
// energy matters (coverage, ghost residue) and kept in display units (0..255) where perception
// matters (flicker). References are box-filtered supersampled renders without any temporal filter.
// Header-only and free of GPU code, so the metrics are unit-tested on their own.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <vector>

namespace gamut::artifact {

// One output frame as display luma (0..255, Rec. 709 weights on sRGB values) and linear luma (0..1).
struct Frame {
    std::uint32_t w{0}, h{0};
    std::vector<float> display; // 0..255
    std::vector<float> linear;  // 0..1
    [[nodiscard]] std::size_t size() const noexcept { return display.size(); }
};

inline float srgb_to_linear(float v) noexcept {
    return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
}
inline float linear_to_srgb(float v) noexcept {
    v = std::clamp(v, 0.0f, 1.0f);
    return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
}

inline Frame from_rgba8(const std::vector<std::uint8_t>& rgba, std::uint32_t w, std::uint32_t h) {
    Frame f;
    f.w = w;
    f.h = h;
    const std::size_t n = std::size_t{w} * h;
    f.display.resize(n);
    f.linear.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const float r = rgba[i * 4] / 255.0f, g = rgba[i * 4 + 1] / 255.0f, b = rgba[i * 4 + 2] / 255.0f;
        f.display[i] = 255.0f * (0.2126f * r + 0.7152f * g + 0.0722f * b);
        f.linear[i] = 0.2126f * srgb_to_linear(r) + 0.7152f * srgb_to_linear(g) + 0.0722f * srgb_to_linear(b);
    }
    return f;
}

// Box-filters an RGBA8 sRGB image by an integer factor in linear light (a supersampled reference:
// factor 4 = 16 ordered-grid samples per output pixel), then encodes the result back to a Frame.
inline Frame downsample_reference(const std::vector<std::uint8_t>& rgba, std::uint32_t w, std::uint32_t h, std::uint32_t factor) {
    const std::uint32_t ow = w / factor, oh = h / factor;
    Frame f;
    f.w = ow;
    f.h = oh;
    f.display.resize(std::size_t{ow} * oh);
    f.linear.resize(std::size_t{ow} * oh);
    const float inv = 1.0f / static_cast<float>(factor * factor);
    for (std::uint32_t y = 0; y < oh; ++y)
        for (std::uint32_t x = 0; x < ow; ++x) {
            float c[3] = {0, 0, 0};
            for (std::uint32_t sy = 0; sy < factor; ++sy)
                for (std::uint32_t sx = 0; sx < factor; ++sx) {
                    const std::size_t i = (std::size_t{y * factor + sy} * w + x * factor + sx) * 4;
                    for (int k = 0; k < 3; ++k) c[k] += srgb_to_linear(rgba[i + k] / 255.0f);
                }
            const std::size_t o = std::size_t{y} * ow + x;
            for (float& v : c) v *= inv;
            f.linear[o] = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
            f.display[o] = 255.0f * (0.2126f * linear_to_srgb(c[0]) + 0.7152f * linear_to_srgb(c[1]) +
                                     0.0722f * linear_to_srgb(c[2]));
        }
    return f;
}

using Mask = std::vector<std::uint8_t>;

inline std::size_t count(const Mask& m) noexcept { return static_cast<std::size_t>(std::count(m.begin(), m.end(), std::uint8_t{1})); }

// Pixels on or next to an edge of the reference (display-luma gradient above `threshold`),
// dilated by `radius`. Aliasing, stair-stepping and shimmer live there; flat areas only dilute them.
inline Mask edge_mask(const Frame& ref, float threshold = 8.0f, int radius = 1) {
    const int w = static_cast<int>(ref.w), h = static_cast<int>(ref.h);
    Mask core(ref.size(), 0), out(ref.size(), 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float c = ref.display[std::size_t(y) * w + x];
            float g = 0;
            if (x + 1 < w) g = std::max(g, std::abs(ref.display[std::size_t(y) * w + x + 1] - c));
            if (y + 1 < h) g = std::max(g, std::abs(ref.display[std::size_t(y + 1) * w + x] - c));
            if (x > 0) g = std::max(g, std::abs(ref.display[std::size_t(y) * w + x - 1] - c));
            if (y > 0) g = std::max(g, std::abs(ref.display[std::size_t(y - 1) * w + x] - c));
            // A partially covered pixel of a sub-pixel feature is an edge too, even when its
            // neighbours differ by less than the threshold.
            if (g > threshold || (c > threshold && c < 255.0f - threshold)) core[std::size_t(y) * w + x] = 1;
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (!core[std::size_t(y) * w + x]) continue;
            for (int dy = -radius; dy <= radius; ++dy)
                for (int dx = -radius; dx <= radius; ++dx) {
                    const int xx = x + dx, yy = y + dy;
                    if (xx >= 0 && yy >= 0 && xx < w && yy < h) out[std::size_t(yy) * w + xx] = 1;
                }
        }
    return out;
}

inline Mask full_mask(const Frame& f) { return Mask(f.size(), 1); }

inline Mask rect_mask(const Frame& f, int x0, int y0, int x1, int y1) {
    Mask m(f.size(), 0);
    for (int y = std::max(0, y0); y < std::min<int>(static_cast<int>(f.h), y1); ++y)
        for (int x = std::max(0, x0); x < std::min<int>(static_cast<int>(f.w), x1); ++x) m[std::size_t(y) * f.w + x] = 1;
    return m;
}

inline Mask mask_and(const Mask& a, const Mask& b) {
    Mask m(a.size());
    for (std::size_t i = 0; i < a.size(); ++i) m[i] = static_cast<std::uint8_t>(a[i] && b[i]);
    return m;
}

// Mean absolute error in display units (0..255) over a mask.
inline double mae(const Frame& a, const Frame& b, const Mask& m) {
    double s = 0;
    std::size_t n = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (m[i]) {
            s += std::abs(a.display[i] - b.display[i]);
            ++n;
        }
    return n ? s / static_cast<double>(n) : 0.0;
}

// Peak signal-to-noise ratio in dB over the whole frame (display units), capped at 99 dB.
inline double psnr(const Frame& a, const Frame& b) {
    double s = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const double d = a.display[i] - b.display[i];
        s += d * d;
    }
    const double mse = s / static_cast<double>(std::max<std::size_t>(a.size(), 1));
    return mse <= 1e-10 ? 99.0 : std::min(99.0, 10.0 * std::log10(255.0 * 255.0 / mse));
}

// Mean structural similarity (Wang et al. 2004) of display luma over 8x8 windows, stride 4.
inline double ssim(const Frame& a, const Frame& b) {
    constexpr double c1 = (0.01 * 255) * (0.01 * 255), c2 = (0.03 * 255) * (0.03 * 255);
    double total = 0;
    int windows = 0;
    for (std::uint32_t y = 0; y + 8 <= a.h; y += 4)
        for (std::uint32_t x = 0; x + 8 <= a.w; x += 4) {
            double ma = 0, mb = 0, va = 0, vb = 0, cov = 0;
            for (std::uint32_t j = 0; j < 8; ++j)
                for (std::uint32_t i = 0; i < 8; ++i) {
                    const std::size_t k = std::size_t{y + j} * a.w + x + i;
                    ma += a.display[k];
                    mb += b.display[k];
                }
            ma /= 64;
            mb /= 64;
            for (std::uint32_t j = 0; j < 8; ++j)
                for (std::uint32_t i = 0; i < 8; ++i) {
                    const std::size_t k = std::size_t{y + j} * a.w + x + i;
                    const double da = a.display[k] - ma, db = b.display[k] - mb;
                    va += da * da;
                    vb += db * db;
                    cov += da * db;
                }
            va /= 63;
            vb /= 63;
            cov /= 63;
            total += ((2 * ma * mb + c1) * (2 * cov + c2)) / ((ma * ma + mb * mb + c1) * (va + vb + c2));
            ++windows;
        }
    return windows ? total / windows : 1.0;
}

// Temporal stability of a sequence that should be still (static camera and scene; only the TAA
// jitter or dither varies): per-pixel standard deviation over the frames, in display units.
struct Flicker {
    double mean{0}; // mean per-pixel standard deviation over the mask
    double p99{0};  // 99th percentile per-pixel standard deviation (the worst shimmering pixels)
    double mean_step{0}; // mean absolute frame-to-frame change (what reads as flicker on a display)
};

inline Flicker flicker(const std::vector<Frame>& frames, const Mask& m) {
    Flicker r;
    if (frames.size() < 2) return r;
    std::vector<float> sd;
    double steps = 0;
    std::size_t step_n = 0;
    for (std::size_t i = 0; i < frames[0].size(); ++i) {
        if (!m[i]) continue;
        double s = 0, s2 = 0;
        for (std::size_t f = 0; f < frames.size(); ++f) {
            const double v = frames[f].display[i];
            s += v;
            s2 += v * v;
            if (f > 0) {
                steps += std::abs(v - frames[f - 1].display[i]);
                ++step_n;
            }
        }
        const double n = static_cast<double>(frames.size());
        sd.push_back(static_cast<float>(std::sqrt(std::max(0.0, s2 / n - (s / n) * (s / n)))));
    }
    if (sd.empty()) return r;
    r.mean = std::accumulate(sd.begin(), sd.end(), 0.0) / static_cast<double>(sd.size());
    std::sort(sd.begin(), sd.end());
    r.p99 = sd[std::min(sd.size() - 1, static_cast<std::size_t>(0.99 * static_cast<double>(sd.size())))];
    r.mean_step = step_n ? steps / static_cast<double>(step_n) : 0.0;
    return r;
}

// Temporal stability of the error against a per-frame reference (a moving camera): flicker of
// (output - reference), so content motion itself does not count as shimmer.
inline Flicker error_flicker(const std::vector<Frame>& out, const std::vector<Frame>& ref, const std::vector<Mask>& masks) {
    Flicker r;
    if (out.size() < 2) return r;
    double steps = 0, sum = 0;
    std::size_t n = 0;
    std::vector<float> step_values;
    for (std::size_t f = 1; f < out.size(); ++f)
        for (std::size_t i = 0; i < out[f].size(); ++i) {
            if (!masks[f][i]) continue;
            const double e1 = out[f].display[i] - ref[f].display[i];
            const double e0 = out[f - 1].display[i] - ref[f - 1].display[i];
            const double d = std::abs(e1 - e0);
            steps += d;
            sum += std::abs(e1);
            step_values.push_back(static_cast<float>(d));
            ++n;
        }
    if (!n) return r;
    r.mean_step = steps / static_cast<double>(n);
    r.mean = sum / static_cast<double>(n);
    std::sort(step_values.begin(), step_values.end());
    r.p99 = step_values[std::min(step_values.size() - 1, static_cast<std::size_t>(0.99 * static_cast<double>(step_values.size())))];
    return r;
}

// Linear-light energy (sum of linear luma) over a mask: coverage of thin features in pixels.
inline double energy(const Frame& f, const Mask& m) {
    double s = 0;
    for (std::size_t i = 0; i < f.size(); ++i)
        if (m[i]) s += f.linear[i];
    return s;
}

// High-frequency energy: mean absolute 4-neighbour Laplacian of display luma over a mask.
// detail_ratio = laplacian(output) / laplacian(reference): 1 keeps the reference's fine detail,
// < 1 is blur, > 1 is aliasing or over-sharpening (both are reported, neither is "better").
inline double laplacian(const Frame& f, const Mask& m) {
    double s = 0;
    std::size_t n = 0;
    const int w = static_cast<int>(f.w), h = static_cast<int>(f.h);
    for (int y = 1; y + 1 < h; ++y)
        for (int x = 1; x + 1 < w; ++x) {
            const std::size_t i = std::size_t(y) * w + x;
            if (!m[i]) continue;
            const float l = 4.0f * f.display[i] - f.display[i - 1] - f.display[i + 1] - f.display[i - w] - f.display[i + w];
            s += std::abs(l);
            ++n;
        }
    return n ? s / static_cast<double>(n) : 0.0;
}

// Ghost residue: energy the output shows where the reference has none of it. For every pixel of
// the mask (the trail an object left, the region a camera cut replaced) the linear excess of the
// output over the reference is summed and divided by `normaliser` (usually the object's own
// energy in the reference), so 0.1 means a ghost carrying 10 % of the object's light.
inline double ghost_residue(const Frame& out, const Frame& ref, const Mask& m, double normaliser) {
    double s = 0;
    for (std::size_t i = 0; i < out.size(); ++i)
        if (m[i]) s += std::abs(out.linear[i] - ref.linear[i]);
    return normaliser > 0 ? s / normaliser : s;
}

// Largest display-unit difference inside a mask (the most visible ghost pixel).
inline double max_abs(const Frame& out, const Frame& ref, const Mask& m) {
    double r = 0;
    for (std::size_t i = 0; i < out.size(); ++i)
        if (m[i]) r = std::max(r, static_cast<double>(std::abs(out.display[i] - ref.display[i])));
    return r;
}

} // namespace gamut::artifact
