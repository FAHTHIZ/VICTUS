// SPDX-License-Identifier: Apache-2.0
#include "victus/compute/image_qa.hpp"
#include "stb_static.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>

namespace victus::compute {

Result<Image> decode_image(std::span<const std::uint8_t> bytes) {
    if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return make_error(ErrorCode::ParseError, "image: empty or too large");
    const auto* data = reinterpret_cast<const stbi_uc*>(bytes.data());
    const int len = static_cast<int>(bytes.size());
    int w = 0, h = 0, c = 0;
    if (!stbi_info_from_memory(data, len, &w, &h, &c))
        return make_error(ErrorCode::ParseError, std::string("image: unreadable (") + stbi_failure_reason() + ")");
    if (w < 1 || h < 1 || w > static_cast<int>(kMaxImageSide) || h > static_cast<int>(kMaxImageSide))
        return make_error(ErrorCode::LimitExceeded, std::format("image: {} x {} is outside 1..{}", w, h, kMaxImageSide));
    stbi_uc* px = stbi_load_from_memory(data, len, &w, &h, &c, 4);
    if (!px) return make_error(ErrorCode::ParseError, std::string("image: decode failed (") + stbi_failure_reason() + ")");
    Image img;
    img.width = static_cast<std::uint32_t>(w);
    img.height = static_cast<std::uint32_t>(h);
    img.rgba.assign(px, px + static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
    stbi_image_free(px);
    return img;
}

std::vector<std::uint8_t> encode_png(const Image& img) {
    std::vector<std::uint8_t> out;
    if (img.empty()) return out;
    stbi_write_png_to_func(
        [](void* ctx, void* data, int size) {
            auto* o = static_cast<std::vector<std::uint8_t>*>(ctx);
            const auto* d = static_cast<const std::uint8_t*>(data);
            o->insert(o->end(), d, d + size);
        },
        &out, static_cast<int>(img.width), static_cast<int>(img.height), 4, img.rgba.data(), static_cast<int>(img.width * 4));
    return out;
}

namespace {
float cubic(float x) { // Catmull-Rom
    x = std::abs(x);
    if (x < 1) return 1.5f * x * x * x - 2.5f * x * x + 1;
    if (x < 2) return -0.5f * x * x * x + 2.5f * x * x - 4 * x + 2;
    return 0;
}
} // namespace

Image resize_bicubic(const Image& img, std::uint32_t width, std::uint32_t height) {
    Image out;
    if (img.empty() || width == 0 || height == 0) return out;
    out.width = width;
    out.height = height;
    out.rgba.resize(static_cast<std::size_t>(width) * height * 4);
    const float sx = static_cast<float>(img.width) / static_cast<float>(width);
    const float sy = static_cast<float>(img.height) / static_cast<float>(height);
    const auto px = [&](int x, int y, int c) {
        x = std::clamp(x, 0, static_cast<int>(img.width) - 1);
        y = std::clamp(y, 0, static_cast<int>(img.height) - 1);
        return static_cast<float>(img.rgba[(static_cast<std::size_t>(y) * img.width + static_cast<std::size_t>(x)) * 4 + static_cast<std::size_t>(c)]);
    };
    for (std::uint32_t y = 0; y < height; ++y) {
        const float fy = (static_cast<float>(y) + 0.5f) * sy - 0.5f;
        const int iy = static_cast<int>(std::floor(fy));
        float wy[4];
        for (int k = 0; k < 4; ++k) wy[k] = cubic(fy - static_cast<float>(iy - 1 + k));
        for (std::uint32_t x = 0; x < width; ++x) {
            const float fx = (static_cast<float>(x) + 0.5f) * sx - 0.5f;
            const int ix = static_cast<int>(std::floor(fx));
            float wx[4];
            for (int k = 0; k < 4; ++k) wx[k] = cubic(fx - static_cast<float>(ix - 1 + k));
            for (int c = 0; c < 4; ++c) {
                float acc = 0, wsum = 0;
                for (int j = 0; j < 4; ++j)
                    for (int i = 0; i < 4; ++i) {
                        const float w = wx[i] * wy[j];
                        acc += w * px(ix - 1 + i, iy - 1 + j, c);
                        wsum += w;
                    }
                out.rgba[(static_cast<std::size_t>(y) * width + x) * 4 + static_cast<std::size_t>(c)] =
                    static_cast<std::uint8_t>(std::clamp(acc / wsum + 0.5f, 0.0f, 255.0f));
            }
        }
    }
    return out;
}

Image resize_box(const Image& img, std::uint32_t width, std::uint32_t height) {
    Image out;
    if (img.empty() || width == 0 || height == 0) return out;
    out.width = width;
    out.height = height;
    out.rgba.resize(static_cast<std::size_t>(width) * height * 4);
    const double sx = static_cast<double>(img.width) / width, sy = static_cast<double>(img.height) / height;
    for (std::uint32_t y = 0; y < height; ++y) {
        const double y0 = y * sy, y1 = (y + 1) * sy;
        for (std::uint32_t x = 0; x < width; ++x) {
            const double x0 = x * sx, x1 = (x + 1) * sx;
            double acc[4] = {0, 0, 0, 0}, area = 0;
            for (auto yy = static_cast<std::uint32_t>(y0); yy < std::min<double>(std::ceil(y1), img.height); ++yy) {
                const double hy = std::min<double>(yy + 1, y1) - std::max<double>(yy, y0);
                for (auto xx = static_cast<std::uint32_t>(x0); xx < std::min<double>(std::ceil(x1), img.width); ++xx) {
                    const double w = hy * (std::min<double>(xx + 1, x1) - std::max<double>(xx, x0));
                    const std::uint8_t* p = &img.rgba[(static_cast<std::size_t>(yy) * img.width + xx) * 4];
                    for (int c = 0; c < 4; ++c) acc[c] += w * p[c];
                    area += w;
                }
            }
            for (int c = 0; c < 4; ++c)
                out.rgba[(static_cast<std::size_t>(y) * width + x) * 4 + static_cast<std::size_t>(c)] =
                    static_cast<std::uint8_t>(std::clamp(acc[c] / area + 0.5, 0.0, 255.0));
        }
    }
    return out;
}

Result<Similarity> compare(const Image& a, const Image& b, int threshold) {
    if (a.width != b.width || a.height != b.height || a.empty())
        return make_error(ErrorCode::InvalidArgument, std::format("compare: sizes differ ({}x{} vs {}x{})", a.width, a.height, b.width, b.height));
    Similarity s;
    const std::size_t n = static_cast<std::size_t>(a.width) * a.height;
    double se = 0;
    std::size_t changed = 0;
    std::vector<float> ya(n), yb(n);
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint8_t* p = &a.rgba[i * 4];
        const std::uint8_t* q = &b.rgba[i * 4];
        int worst = 0;
        for (int c = 0; c < 3; ++c) {
            const int d = std::abs(static_cast<int>(p[c]) - static_cast<int>(q[c]));
            worst = std::max(worst, d);
            se += static_cast<double>(d) * d;
        }
        s.max_abs = std::max(s.max_abs, static_cast<double>(worst));
        if (worst > threshold) ++changed;
        ya[i] = (0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]) / 255.0f;
        yb[i] = (0.299f * q[0] + 0.587f * q[1] + 0.114f * q[2]) / 255.0f;
    }
    const double mse = se / (static_cast<double>(n) * 3.0) / (255.0 * 255.0);
    s.psnr = mse <= 1e-12 ? 99.0 : 10.0 * std::log10(1.0 / mse);
    s.changed = static_cast<double>(changed) / static_cast<double>(n);
    constexpr std::uint32_t k = 8;
    const std::uint32_t bw = a.width / k, bh = a.height / k;
    if (bw == 0 || bh == 0) {
        s.ssim = mse < 1e-6 ? 1.0 : 0.0;
        return s;
    }
    constexpr double c1 = 0.01 * 0.01, c2 = 0.03 * 0.03;
    double total = 0;
    for (std::uint32_t by = 0; by < bh; ++by)
        for (std::uint32_t bx = 0; bx < bw; ++bx) {
            double ma = 0, mb = 0;
            for (std::uint32_t y = 0; y < k; ++y)
                for (std::uint32_t x = 0; x < k; ++x) {
                    const std::size_t i = static_cast<std::size_t>(by * k + y) * a.width + bx * k + x;
                    ma += ya[i];
                    mb += yb[i];
                }
            ma /= k * k;
            mb /= k * k;
            double va = 0, vb = 0, cov = 0;
            for (std::uint32_t y = 0; y < k; ++y)
                for (std::uint32_t x = 0; x < k; ++x) {
                    const std::size_t i = static_cast<std::size_t>(by * k + y) * a.width + bx * k + x;
                    va += (ya[i] - ma) * (ya[i] - ma);
                    vb += (yb[i] - mb) * (yb[i] - mb);
                    cov += (ya[i] - ma) * (yb[i] - mb);
                }
            va /= k * k;
            vb /= k * k;
            cov /= k * k;
            total += ((2 * ma * mb + c1) * (2 * cov + c2)) / ((ma * ma + mb * mb + c1) * (va + vb + c2));
        }
    s.ssim = total / (static_cast<double>(bw) * bh);
    return s;
}

Result<Image> difference_image(const Image& a, const Image& b, float gain) {
    if (a.width != b.width || a.height != b.height || a.empty()) return make_error(ErrorCode::InvalidArgument, "difference: sizes differ");
    Image d{a.width, a.height, std::vector<std::uint8_t>(a.rgba.size())};
    for (std::size_t i = 0; i < a.rgba.size(); i += 4) {
        for (int c = 0; c < 3; ++c) {
            const float v = std::abs(static_cast<float>(a.rgba[i + static_cast<std::size_t>(c)]) - static_cast<float>(b.rgba[i + static_cast<std::size_t>(c)])) * gain;
            d.rgba[i + static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(std::min(v, 255.0f));
        }
        d.rgba[i + 3] = 255;
    }
    return d;
}

} // namespace victus::compute
