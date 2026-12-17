// SPDX-License-Identifier: Apache-2.0
#include "reverb.hpp"

#include <algorithm>
#include <cmath>

namespace victus::audio::detail {
namespace {

// Freeverb's tunings in samples at 44.1 kHz (mutually prime-ish so the combs' resonances do not
// line up); the right channel adds kStereoSpread.
constexpr std::array<double, Reverb::kCombs> kCombTuning{1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
constexpr std::array<double, Reverb::kAllpasses> kAllpassTuning{556, 441, 341, 225};
constexpr double kStereoSpread = 23;
constexpr double kTuningRate = 44100.0;
// Early reflections: Moorer-style taps (ms) with falling gains, alternately panned.
constexpr std::array<double, Reverb::kEarlyTaps> kEarlyMs{7.1, 11.3, 16.7, 23.9, 31.1, 41.3};
constexpr std::array<float, Reverb::kEarlyTaps> kEarlyGain{0.84f, 0.70f, 0.58f, 0.47f, 0.38f, 0.30f};
constexpr float kAllpassFeedback = 0.5f;
// Input gain of the late tail. With eight decorrelated combs this keeps the tail level close to
// the four-comb reverb it replaced at the same decay, so existing mixes do not jump in loudness.
constexpr float kLateGain = 0.021f;
constexpr float kEarlyLevel = 0.3f;
constexpr float kDampScale = 0.8f; // damping 1 -> one-pole coefficient 0.8

std::size_t scaled(double samples, std::uint32_t rate) {
    return std::max<std::size_t>(1, static_cast<std::size_t>(std::lround(samples * rate / kTuningRate)));
}

inline float flush(float v) noexcept { return std::abs(v) < 1e-25f ? 0.0f : v; } // no denormals in the tails

} // namespace

bool Reverb::init(std::uint32_t sample_rate) {
    if (sample_rate == 0) return false;
    rate_ = sample_rate;
    for (std::size_t s = 0; s < sides_.size(); ++s) {
        const double spread = s == 0 ? 0.0 : kStereoSpread;
        for (std::size_t c = 0; c < kCombs; ++c) sides_[s].combs[c].buffer.assign(scaled(kCombTuning[c] + spread, rate_), 0.0f);
        for (std::size_t a = 0; a < kAllpasses; ++a) sides_[s].allpasses[a].buffer.assign(scaled(kAllpassTuning[a] + spread, rate_), 0.0f);
    }
    std::size_t longest = 1;
    for (std::size_t t = 0; t < kEarlyTaps; ++t) {
        early_taps_[t] = std::max<std::size_t>(1, static_cast<std::size_t>(std::lround(kEarlyMs[t] * 0.001 * rate_)));
        longest = std::max(longest, early_taps_[t]);
    }
    early_line_.assign(longest + 1, 0.0f);
    clear();
    return true;
}

void Reverb::set_decay(float decay) noexcept {
    decay_.store(std::isfinite(decay) ? std::clamp(decay, 0.0f, kMaxDecay) : 0.0f, std::memory_order_relaxed);
}
void Reverb::set_damping(float damping) noexcept {
    damping_.store(std::isfinite(damping) ? std::clamp(damping, 0.0f, 1.0f) : 0.0f, std::memory_order_relaxed);
}
void Reverb::set_width(float width) noexcept {
    width_.store(std::isfinite(width) ? std::clamp(width, 0.0f, 1.0f) : 1.0f, std::memory_order_relaxed);
}
void Reverb::set_early(float early) noexcept {
    early_.store(std::isfinite(early) ? std::clamp(early, 0.0f, 1.0f) : 0.0f, std::memory_order_relaxed);
}

void Reverb::clear() noexcept {
    for (Side& side : sides_) {
        for (Comb& c : side.combs) {
            std::fill(c.buffer.begin(), c.buffer.end(), 0.0f);
            c.pos = 0;
            c.store = 0.0f;
        }
        for (Allpass& a : side.allpasses) {
            std::fill(a.buffer.begin(), a.buffer.end(), 0.0f);
            a.pos = 0;
        }
    }
    std::fill(early_line_.begin(), early_line_.end(), 0.0f);
    early_pos_ = 0;
}

void Reverb::process(const float* in, float* out, std::uint32_t frames, std::uint32_t channels) noexcept {
    if (out == nullptr || channels == 0) return;
    if (rate_ == 0 || early_line_.empty()) {
        std::fill(out, out + static_cast<std::size_t>(frames) * channels, 0.0f);
        return;
    }
    const float feedback = decay();
    const float damp = damping() * kDampScale;
    const float w = width();
    const float wet1 = 0.5f * w + 0.5f, wet2 = 0.5f * (1.0f - w);
    const float er = early() * kEarlyLevel;
    const float inv_ch = 1.0f / static_cast<float>(channels);
    const std::size_t line = early_line_.size();
    for (std::uint32_t f = 0; f < frames; ++f) {
        float x = 0.0f;
        if (in != nullptr) {
            const float* frame = in + static_cast<std::size_t>(f) * channels;
            for (std::uint32_t c = 0; c < channels; ++c) x += frame[c];
            x *= inv_ch;
        }
        // Early reflections from the tapped line, alternately panned left and right.
        early_line_[early_pos_] = x;
        float er_l = 0.0f, er_r = 0.0f;
        for (std::size_t t = 0; t < kEarlyTaps; ++t) {
            const std::size_t tap = early_taps_[t]; // < line, so one wrap at most
            const float v = early_line_[early_pos_ >= tap ? early_pos_ - tap : early_pos_ + line - tap] * kEarlyGain[t];
            ((t & 1u) == 0 ? er_l : er_r) += v;
            ((t & 1u) == 0 ? er_r : er_l) += 0.35f * v;
        }
        if (++early_pos_ == line) early_pos_ = 0;
        const float input = x * kLateGain;
        std::array<float, 2> late{};
        for (std::size_t s = 0; s < 2; ++s) {
            Side& side = sides_[s];
            float acc = 0.0f;
            for (Comb& c : side.combs) {
                const float y = c.buffer[c.pos];
                c.store = flush(y * (1.0f - damp) + c.store * damp);
                c.buffer[c.pos] = input + c.store * feedback;
                if (++c.pos == c.buffer.size()) c.pos = 0;
                acc += y;
            }
            for (Allpass& a : side.allpasses) {
                const float b = a.buffer[a.pos];
                a.buffer[a.pos] = flush(acc + b * kAllpassFeedback);
                acc = b - acc;
                if (++a.pos == a.buffer.size()) a.pos = 0;
            }
            late[s] = acc;
        }
        const float left = late[0] * wet1 + late[1] * wet2 + er * er_l;
        const float right = late[1] * wet1 + late[0] * wet2 + er * er_r;
        float* o = out + static_cast<std::size_t>(f) * channels;
        if (channels == 1) {
            o[0] = 0.5f * (left + right);
        } else {
            for (std::uint32_t c = 0; c < channels; ++c) o[c] = (c & 1u) == 0 ? left : right;
        }
    }
}

} // namespace victus::audio::detail
