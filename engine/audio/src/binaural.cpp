// SPDX-License-Identifier: Apache-2.0
#include "binaural.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace victus::audio::detail {

namespace {

float finite_or(float v, float d) { return std::isfinite(v) ? v : d; }

double flush(double v) { return std::abs(v) < 1e-30 ? 0.0 : v; }

} // namespace

double woodworth_itd(double phi) noexcept {
    const double a = std::min(std::abs(phi), std::numbers::pi / 2);
    return kHeadRadius / kSpeedOfSound * (a + std::sin(a));
}

EarState ear_state(const BinauralParams& p, int ear, std::uint32_t sample_rate) noexcept {
    const double x = finite_or(p.x, 0), y = finite_or(p.y, 0), z = finite_or(p.z, 1);
    const double r = std::sqrt(x * x + y * y + z * z);
    const double side = ear == 0 ? -1.0 : 1.0;
    EarState s;
    // Direction; a source at the centre of the head is heard straight ahead.
    const double ux = r > 1e-6 ? x / r : 0.0;
    // Lateral angle (towards this ear is positive) -> the far ear is delayed.
    const double lateral = std::asin(std::clamp(ux * side, -1.0, 1.0));
    s.delay_samples = lateral < 0.0 ? woodworth_itd(-lateral) * sample_rate : 0.0;
    // Head shadow: theta between this ear's axis and the source.
    const double theta = std::acos(std::clamp(ux * side, -1.0, 1.0));
    s.alpha = 1.05 + 0.95 * std::cos(std::min(theta * 1.2, std::numbers::pi));
    // Near field: distance to this ear vs to the centre, clamped so a source inside the head
    // (or touching the ear) stays finite: at most +12 dB, at least -12 dB.
    const double ex = x - side * kHeadRadius;
    const double re = std::sqrt(ex * ex + y * y + z * z);
    const double ratio = r > 1e-6 ? r / std::max(re, 0.02) : 1.0;
    const double g = std::clamp(static_cast<double>(finite_or(p.gain, 1)), 0.0, 1.0);
    s.gain = std::clamp(ratio, 0.25, 4.0) * g;
    return s;
}

void Binaural::init(std::uint32_t sample_rate) noexcept {
    rate_ = sample_rate == 0 ? 48000 : sample_rate;
    applied_ = ~0u;
    primed_ = false;
    clear();
}

void Binaural::clear() noexcept {
    for (Ear& e : ears_) {
        e.line.fill(0.0f);
        e.z = 0;
    }
    write_ = 0;
}

void Binaural::set(const BinauralParams& p) noexcept {
    x_.store(finite_or(p.x, 0), std::memory_order_relaxed);
    y_.store(finite_or(p.y, 0), std::memory_order_relaxed);
    z_.store(finite_or(p.z, 1), std::memory_order_relaxed);
    gain_.store(std::clamp(finite_or(p.gain, 1), 0.0f, 1.0f), std::memory_order_relaxed);
    version_.fetch_add(1, std::memory_order_release);
}

BinauralParams Binaural::params() const noexcept {
    return {x_.load(std::memory_order_relaxed), y_.load(std::memory_order_relaxed), z_.load(std::memory_order_relaxed),
            gain_.load(std::memory_order_relaxed)};
}

void Binaural::design(Ear& e, double alpha) const noexcept {
    // Bilinear transform of H(s) = (beta + alpha s) / (beta + s), beta = 2 c / a.
    const double beta = 2.0 * kSpeedOfSound / kHeadRadius;
    const double k = 2.0 * rate_;
    const double d = beta + k;
    e.b0 = (beta + alpha * k) / d;
    e.b1 = (beta - alpha * k) / d;
    e.a1 = (beta - k) / d;
}

void Binaural::process(const float* in, std::uint32_t in_channels, float* out, std::uint32_t out_channels,
                       std::uint32_t frames) noexcept {
    if (frames == 0 || out_channels == 0) return;
    const std::uint32_t v = version_.load(std::memory_order_acquire);
    if (v != applied_) {
        applied_ = v;
        const BinauralParams p = params();
        for (int i = 0; i < 2; ++i) {
            target_[i] = ear_state(p, i, rate_);
        }
        if (!primed_) {
            for (int i = 0; i < 2; ++i) {
                ears_[i].delay = target_[i].delay_samples;
                ears_[i].gain = target_[i].gain;
                ears_[i].alpha = target_[i].alpha;
            }
            primed_ = true;
        }
    }
    if (!primed_) { // never set: straight ahead, unity
        for (int i = 0; i < 2; ++i) target_[i] = ear_state({}, i, rate_);
        primed_ = true;
    }
    const double inv = 1.0 / frames;
    std::array<double, 2> d0{}, dd{}, g0{}, dg{}, al0{}, dal{};
    for (int i = 0; i < 2; ++i) {
        d0[i] = ears_[i].delay;
        dd[i] = (std::min(target_[i].delay_samples, double(kDelayLen - 2)) - d0[i]) * inv;
        g0[i] = ears_[i].gain;
        dg[i] = (target_[i].gain - g0[i]) * inv;
        al0[i] = ears_[i].alpha;
        dal[i] = (target_[i].alpha - al0[i]) * inv;
    }
    const double in_scale = 1.0 / std::max<std::uint32_t>(1, in_channels);
    for (std::uint32_t f = 0; f < frames; ++f) {
        double mono = 0;
        if (in != nullptr)
            for (std::uint32_t c = 0; c < in_channels; ++c) mono += in[static_cast<std::size_t>(f) * in_channels + c];
        mono *= in_scale;
        const float m = static_cast<float>(mono);
        double ear_out[2];
        for (int i = 0; i < 2; ++i) {
            Ear& e = ears_[i];
            e.line[write_] = m;
            const double delay = d0[i] + dd[i] * (f + 1);
            const double pos = static_cast<double>(write_) - delay + kDelayLen;
            const auto i0 = static_cast<std::uint32_t>(pos);
            const double frac = pos - i0;
            const double s0 = e.line[i0 % kDelayLen], s1 = e.line[(i0 + 1) % kDelayLen];
            // pos counts back from write_; i0 is the older sample, i0 + 1 the newer.
            const double x = s0 + (s1 - s0) * frac;
            // b0 and b1 are linear in alpha, so ramping alpha ramps the filter without a step.
            design(e, al0[i] + dal[i] * (f + 1));
            const double y = e.b0 * x + e.z;
            e.z = flush(e.b1 * x - e.a1 * y);
            ear_out[i] = y * (g0[i] + dg[i] * (f + 1));
        }
        write_ = (write_ + 1) % kDelayLen;
        float* o = out + static_cast<std::size_t>(f) * out_channels;
        if (out_channels == 2) {
            o[0] = static_cast<float>(ear_out[0]);
            o[1] = static_cast<float>(ear_out[1]);
        } else {
            const auto g = static_cast<float>(0.5 * (ear_out[0] + ear_out[1]));
            for (std::uint32_t c = 0; c < out_channels; ++c) o[c] = g;
        }
    }
    for (int i = 0; i < 2; ++i) {
        ears_[i].delay = std::min(target_[i].delay_samples, double(kDelayLen - 2));
        ears_[i].gain = target_[i].gain;
        ears_[i].alpha = target_[i].alpha;
    }
}

} // namespace victus::audio::detail
