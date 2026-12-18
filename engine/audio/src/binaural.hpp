// SPDX-License-Identifier: Apache-2.0
// Binaural voice (ADR-0391): a spherical-head model for sources close to the listener, where
// level panning sounds like a speaker and a real voice sounds like it is at your ear. Per ear:
//  - interaural time difference: Woodworth's formula, (a / c)(|phi| + sin |phi|) for lateral angle
//    phi, applied to the far ear through a fractional (linear) delay line (at most ~0.66 ms);
//  - head shadow: Brown and Duda's one-pole, one-zero filter (1 + alpha s / 2w0) / (1 + s / 2w0),
//    w0 = c / a, alpha = 1.05 + 0.95 cos(1.2 theta) for the angle theta between the ear's axis and
//    the source; unity at DC, up to +6 dB at the near ear and down to -20 dB at the far ear;
//  - near-field level difference: each ear's 1/r distance relative to the head centre (ears at
//    +-a), so a whisper 15 cm from the right ear is ~12 dB louder there than at the left;
//  - the source's distance attenuation, computed by the engine from its attenuation model.
// Input channels are averaged to mono; output is stereo (channel 0 left, 1 right). Parameters
// may be set from any thread and are ramped across the next block (no zipper noise).
#pragma once
#include <array>
#include <atomic>
#include <cstdint>

namespace victus::audio::detail {

constexpr double kHeadRadius = 0.0875; // m, average adult
constexpr double kSpeedOfSound = 343.0;

// Source in the listener's head frame: x right, y up, z forward; metres. `gain` is the distance
// attenuation (0..1) from the source's model.
struct BinauralParams {
    float x{0.0f}, y{0.0f}, z{1.0f};
    float gain{1.0f};
};

struct EarState {
    double delay_samples{0};  // this ear's interaural delay
    double gain{1};           // near-field 1/r ratio x distance gain
    double alpha{1};          // head-shadow high-frequency gain
};

// The per-ear model for a source at (x, y, z) in the head frame (pure, for tests).
// ear: 0 left, 1 right.
[[nodiscard]] EarState ear_state(const BinauralParams& p, int ear, std::uint32_t sample_rate) noexcept;
// Woodworth interaural time difference (seconds, >= 0) for lateral angle phi (radians).
[[nodiscard]] double woodworth_itd(double phi) noexcept;

class Binaural {
public:
    static constexpr std::uint32_t kDelayLen = 256; // samples; >= 0.7 ms at 192 kHz

    void init(std::uint32_t sample_rate) noexcept;
    void set(const BinauralParams& p) noexcept;
    [[nodiscard]] BinauralParams params() const noexcept;
    // `in` has in_channels, `out` has out_channels (both interleaved; may alias when equal). For
    // out_channels != 2 the mono signal goes to every output channel at the distance gain.
    void process(const float* in, std::uint32_t in_channels, float* out, std::uint32_t out_channels,
                 std::uint32_t frames) noexcept;
    void clear() noexcept;

private:
    struct Ear {
        std::array<float, kDelayLen> line{};
        double delay{0}, gain{1}, alpha{1}; // current (ramped) values
        double b0{1}, b1{0}, a1{0}; // head-shadow filter
        double z{0};
    };
    void design(Ear& e, double alpha) const noexcept;

    std::uint32_t rate_{48000};
    std::atomic<float> x_{0}, y_{0}, z_{1}, gain_{1};
    std::atomic<std::uint32_t> version_{0};
    std::uint32_t applied_{~0u};
    bool primed_{false};
    std::uint32_t write_{0};
    std::array<Ear, 2> ears_{};
    std::array<EarState, 2> target_{};
};

} // namespace victus::audio::detail
