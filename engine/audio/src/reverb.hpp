// SPDX-License-Identifier: Apache-2.0
// The shared reverb of the audio engine (ADR-0273): a stereo Schroeder-Moorer reverberator in the
// Freeverb arrangement (Jezar at Dreampoint, public domain): early reflections from a tapped
// delay line, eight parallel low-pass-feedback comb filters per channel, then four series
// all-pass diffusers. The right channel's delay lines are 23 samples longer, which decorrelates
// the two sides. Pure DSP, no miniaudio: the engine wraps it in a node and tests drive it directly.
//
// Thread safety: `process` runs on the audio thread; the setters may be called from any thread
// (atomics, picked up at the start of the next block). `init` and `clear` must not race `process`.
#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace victus::audio::detail {

class Reverb {
public:
    static constexpr std::size_t kCombs = 8;
    static constexpr std::size_t kAllpasses = 4;
    static constexpr std::size_t kEarlyTaps = 6;
    static constexpr float kMaxDecay = 0.95f;

    // Sizes every delay line for `sample_rate` (tunings are given at 44.1 kHz and scaled) and
    // clears the state. Returns false for a zero rate.
    bool init(std::uint32_t sample_rate);
    // Comb feedback, clamped to [0, kMaxDecay]: higher rings longer (0.7 is a medium room).
    void set_decay(float decay) noexcept;
    // High-frequency damping inside the comb feedback, clamped to [0, 1]: 0 keeps the tail bright,
    // 1 makes it dark (absorbent rooms).
    void set_damping(float damping) noexcept;
    // Stereo width of the late tail, clamped to [0, 1]: 0 is mono, 1 fully decorrelated sides.
    void set_width(float width) noexcept;
    // Level of the early reflections relative to the late tail, clamped to [0, 1].
    void set_early(float early) noexcept;
    [[nodiscard]] float decay() const noexcept { return decay_.load(std::memory_order_relaxed); }
    [[nodiscard]] float damping() const noexcept { return damping_.load(std::memory_order_relaxed); }
    [[nodiscard]] float width() const noexcept { return width_.load(std::memory_order_relaxed); }
    [[nodiscard]] float early() const noexcept { return early_.load(std::memory_order_relaxed); }
    [[nodiscard]] std::uint32_t sample_rate() const noexcept { return rate_; }

    // Wet-only output: reads `frames` interleaved frames of `channels` from `in` (null = silence)
    // and writes the reverberated signal to `out` (may alias `in`). The input is summed to mono;
    // the left and right tails go to even and odd channels (mono output averages them).
    void process(const float* in, float* out, std::uint32_t frames, std::uint32_t channels) noexcept;
    // Silences every delay line (scene changes).
    void clear() noexcept;

private:
    struct Comb {
        std::vector<float> buffer;
        std::size_t pos{0};
        float store{0}; // one-pole low-pass state in the feedback path
    };
    struct Allpass {
        std::vector<float> buffer;
        std::size_t pos{0};
    };
    struct Side {
        std::array<Comb, kCombs> combs;
        std::array<Allpass, kAllpasses> allpasses;
    };
    std::array<Side, 2> sides_;
    std::vector<float> early_line_;
    std::size_t early_pos_{0};
    std::array<std::size_t, kEarlyTaps> early_taps_{};
    std::uint32_t rate_{0};
    std::atomic<float> decay_{0.7f}, damping_{0.25f}, width_{1.0f}, early_{0.35f};
};

} // namespace victus::audio::detail
