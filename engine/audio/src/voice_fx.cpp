// SPDX-License-Identifier: Apache-2.0
#include "voice_fx.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace victus::audio::detail {
namespace {

constexpr double kQ = 0.70710678118654752; // Butterworth
constexpr float kMinHighpass = 10.0f;
constexpr double kMaxDriveGain = 24.0;     // distortion 1 -> x24 into tanh
constexpr double kReference = 0.25;        // the peak level the drive's gain compensation keeps

float finite_or(float v, float fallback) noexcept { return std::isfinite(v) ? v : fallback; }

float lowpass_limit(std::uint32_t rate) noexcept { return std::min(20000.0f, 0.45f * static_cast<float>(rate)); }

inline double flush(double v) noexcept { return std::abs(v) < 1e-30 ? 0.0 : v; }

} // namespace

VoiceFxParams sanitize(VoiceFxParams p, std::uint32_t rate) noexcept {
    p.highpass = std::max(0.0f, finite_or(p.highpass, 0.0f));
    p.lowpass = std::max(0.0f, finite_or(p.lowpass, 0.0f));
    p.distortion = std::clamp(finite_or(p.distortion, 0.0f), 0.0f, 1.0f);
    if (p.highpass <= kMinHighpass) p.highpass = 0.0f;
    if (p.lowpass >= lowpass_limit(rate)) p.lowpass = 0.0f;
    if (p.highpass >= lowpass_limit(rate)) p.highpass = lowpass_limit(rate);
    return p;
}

bool active(const VoiceFxParams& raw, std::uint32_t rate) noexcept {
    const VoiceFxParams p = sanitize(raw, rate);
    return p.highpass > 0.0f || p.lowpass > 0.0f || p.distortion > 0.0f;
}

void VoiceFx::init(std::uint32_t sample_rate) noexcept {
    rate_ = sample_rate == 0 ? 48000 : sample_rate;
    applied_ = ~0u;
    clear();
}

void VoiceFx::set(const VoiceFxParams& raw) noexcept {
    const VoiceFxParams p = sanitize(raw, rate_);
    hp_.store(p.highpass, std::memory_order_relaxed);
    lp_.store(p.lowpass, std::memory_order_relaxed);
    drive_.store(p.distortion, std::memory_order_relaxed);
    version_.fetch_add(1, std::memory_order_release);
}

VoiceFxParams VoiceFx::params() const noexcept {
    return {hp_.load(std::memory_order_relaxed), lp_.load(std::memory_order_relaxed), drive_.load(std::memory_order_relaxed)};
}

void VoiceFx::clear() noexcept {
    hps_.fill({});
    lps_.fill({});
}

void VoiceFx::refresh() noexcept {
    const std::uint32_t v = version_.load(std::memory_order_acquire);
    if (v == applied_) return;
    applied_ = v;
    const double fs = rate_;
    const auto design = [&](Biquad& q, double f0, bool high) {
        q.on = f0 > 0.0;
        if (!q.on) return;
        const double w0 = 2.0 * std::numbers::pi * f0 / fs;
        const double cw = std::cos(w0), alpha = std::sin(w0) / (2.0 * kQ);
        const double a0 = 1.0 + alpha;
        const double b0 = high ? (1.0 + cw) / 2.0 : (1.0 - cw) / 2.0;
        const double b1 = high ? -(1.0 + cw) : 1.0 - cw;
        q.b0 = b0 / a0;
        q.b1 = b1 / a0;
        q.b2 = b0 / a0;
        q.a1 = -2.0 * cw / a0;
        q.a2 = (1.0 - alpha) / a0;
    };
    const bool hp_was = hpq_.on, lp_was = lpq_.on;
    design(hpq_, hp_.load(std::memory_order_relaxed), true);
    design(lpq_, lp_.load(std::memory_order_relaxed), false);
    // A stage switched on starts from rest (no click from a stale state).
    if (hpq_.on && !hp_was) hps_.fill({});
    if (lpq_.on && !lp_was) lps_.fill({});
    const double d = drive_.load(std::memory_order_relaxed);
    drive_on_ = d > 0.0;
    gain_ = 1.0 + (kMaxDriveGain - 1.0) * d * d;
    // Gain compensation: a peak at kReference (-12 dBFS, a typical dialogue peak) keeps its level,
    // so turning the drive up changes the timbre, not the loudness. Louder peaks are squashed
    // (never above 1); quieter passages come up, as through a cheap speaker's compression.
    norm_ = kReference / std::tanh(gain_ * kReference);
}

double VoiceFx::run(const Biquad& q, State& s, double x) noexcept {
    const double y = q.b0 * x + s.z1;
    s.z1 = flush(q.b1 * x - q.a1 * y + s.z2);
    s.z2 = flush(q.b2 * x - q.a2 * y);
    return y;
}

void VoiceFx::process(const float* in, float* out, std::uint32_t frames, std::uint32_t channels) noexcept {
    refresh();
    const std::uint32_t n = std::min(channels, kMaxChannels);
    for (std::uint32_t f = 0; f < frames; ++f) {
        for (std::uint32_t c = 0; c < channels; ++c) {
            const std::size_t i = static_cast<std::size_t>(f) * channels + c;
            double x = in != nullptr ? in[i] : 0.0;
            if (c < n) {
                if (hpq_.on) x = run(hpq_, hps_[c], x);
                if (lpq_.on) x = run(lpq_, lps_[c], x);
                // Distortion, gain-compensated: soft-clips peaks, leaves quiet passages near unity.
                if (drive_on_) x = std::tanh(gain_ * x) * norm_;
            }
            out[i] = static_cast<float>(x);
        }
    }
}

} // namespace victus::audio::detail
