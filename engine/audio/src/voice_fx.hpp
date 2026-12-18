// SPDX-License-Identifier: Apache-2.0
// Per-source filters (ADR-0390): a band-limiting and distortion chain on one sound, for sources
// heard through a device (a baby monitor, a telephone, a radio, a walkie-talkie) without baking a
// processed copy of every clip. Order: high-pass -> low-pass -> drive (soft clip). The filters are
// RBJ cookbook biquads (second order, Butterworth Q) in transposed direct form II, run in double
// precision so a 80 Hz high-pass at 48 kHz stays stable; drive is tanh waveshaping with gain
// compensation (a -12 dBFS peak keeps its level), so raising it adds harmonics and compression
// without making the source louder. Pure DSP, no
// miniaudio: the engine wraps it in a node per voice and tests drive it directly.
//
// Thread safety: `process` runs on the audio thread; `set` may be called from any thread (atomics,
// picked up at the start of the next block, with coefficients recomputed only on change).
#pragma once
#include <array>
#include <atomic>
#include <cstdint>

namespace victus::audio::detail {

struct VoiceFxParams {
    float highpass{0.0f};   // Hz; 0 (or <= 10 Hz) = off
    float lowpass{0.0f};    // Hz; 0 (or >= 0.45 of the sample rate, or >= 20 kHz) = off
    float distortion{0.0f}; // drive, [0, 1]; 0 = off
    friend bool operator==(const VoiceFxParams&, const VoiceFxParams&) = default;
};

// Clamps non-finite and out-of-range values to the meanings above (off where meaningless).
[[nodiscard]] VoiceFxParams sanitize(VoiceFxParams p, std::uint32_t sample_rate) noexcept;
// True when the chain would change the signal (at least one stage is on).
[[nodiscard]] bool active(const VoiceFxParams& p, std::uint32_t sample_rate) noexcept;

class VoiceFx {
public:
    static constexpr std::uint32_t kMaxChannels = 8;

    void init(std::uint32_t sample_rate) noexcept;
    void set(const VoiceFxParams& p) noexcept;
    [[nodiscard]] VoiceFxParams params() const noexcept;
    [[nodiscard]] std::uint32_t sample_rate() const noexcept { return rate_; }
    // Interleaved, `channels` (up to kMaxChannels; extra channels pass through); `out` may alias `in`.
    void process(const float* in, float* out, std::uint32_t frames, std::uint32_t channels) noexcept;
    void clear() noexcept;

private:
    struct Biquad {
        double b0{1}, b1{0}, b2{0}, a1{0}, a2{0};
        bool on{false};
    };
    struct State { double z1{0}, z2{0}; };
    void refresh() noexcept;
    static double run(const Biquad& q, State& s, double x) noexcept;

    std::uint32_t rate_{48000};
    std::atomic<float> hp_{0}, lp_{0}, drive_{0};
    std::atomic<std::uint32_t> version_{0};
    std::uint32_t applied_{~0u};
    Biquad hpq_{}, lpq_{};
    double gain_{1}, norm_{1};
    bool drive_on_{false};
    std::array<State, kMaxChannels> hps_{}, lps_{};
};

} // namespace victus::audio::detail
