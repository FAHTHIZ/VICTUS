// SPDX-License-Identifier: Apache-2.0
// Live face capture (ADR-1162): Live Link Face (iPhone, ARKit) streams one UDP datagram per
// tracked frame. Gamut reads packet version 6, written here from the published byte layout
// (all multi-byte fields big-endian):
//   u8  version (6)
//   i32 length + bytes  device id (UTF-8)
//   i32 length + bytes  subject name (UTF-8)
//   i32 frame number, f32 sub-frame, i32 rate numerator, i32 rate denominator
//   u8  count (61), then count f32: the 52 ARKit blend shapes in the app's order, then head
//       yaw, pitch, roll and left/right eye yaw, pitch, roll
// A packet that ends after the subject name carries no face (the app sends those while it
// searches). Other versions are rejected rather than guessed at.
#pragma once
#include "gamut/anatomy/capture.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gamut::anatomy::capture {

inline constexpr std::uint16_t kLiveLinkFacePort = 11111;
inline constexpr std::uint8_t kLiveLinkFaceVersion = 6;
inline constexpr std::size_t kLiveFaceShapes = 52;
inline constexpr std::size_t kLiveFaceRotations = 9;
inline constexpr std::size_t kLiveFaceMaxPacket = 1024;

// The 52 ARKit names in Live Link Face wire order, then the 9 rotation names, as the app's
// CSV export spells them ("EyeBlinkLeft", ..., "HeadYaw", ..., "RightEyeRoll").
[[nodiscard]] std::span<const std::string_view> live_face_channel_names() noexcept;

struct LiveFaceFrame {
    std::string device_id;
    std::string subject;
    std::int32_t frame{0};
    float sub_frame{0};
    std::int32_t rate_numerator{60};
    std::int32_t rate_denominator{1};
    bool tracked{false};                                // false: the packet had no face data
    std::array<float, kLiveFaceShapes> weights{};       // expression_names() order (not wire order)
    std::array<float, kLiveFaceRotations> rotations{};  // head yaw/pitch/roll, left eye, right eye
    // (frame + sub_frame) / rate; 0 when the rate is not positive.
    [[nodiscard]] double seconds() const noexcept;
};

struct LiveFaceParse {
    std::optional<LiveFaceFrame> frame;
    std::string error;
};
// Never reads past `bytes`; any malformed length, count or version gives an error.
[[nodiscard]] LiveFaceParse parse_live_face(std::span<const std::uint8_t> bytes);
// The inverse (tests, and a stand-in sender for machines without an iPhone). Untracked frames
// encode without the frame-time and blend-shape block.
[[nodiscard]] std::vector<std::uint8_t> encode_live_face(const LiveFaceFrame& frame);

// Collects frames of one subject into a FaceTrack (format "live_link_udp"). Frames older than
// the newest one (UDP reorders) and untracked frames are dropped; times start at 0.
class LiveFaceRecorder {
public:
    // Returns false when the frame was dropped. An empty `subject` filter keeps the first
    // subject seen and ignores others.
    bool add(const LiveFaceFrame& frame);
    [[nodiscard]] std::size_t frames() const noexcept { return times_.size(); }
    [[nodiscard]] std::size_t dropped() const noexcept { return dropped_; }
    [[nodiscard]] const std::string& subject() const noexcept { return subject_; }
    [[nodiscard]] FaceTrack track() const;
    // Head and eye rotations per frame (kLiveFaceRotations each), as sent.
    [[nodiscard]] const std::vector<float>& rotations() const noexcept { return rotations_; }
    // A Live Link Face style CSV (Timecode, BlendShapeCount, 61 channels) that parse_face reads
    // back. Timecodes are HH:MM:SS:FF.fff in 30 fps frames, so any stream rate survives.
    [[nodiscard]] std::string csv() const;
    void clear();

    std::string subject_filter;

private:
    std::string subject_;
    std::vector<double> times_;
    std::vector<float> weights_;
    std::vector<float> rotations_;
    double t0_{0};
    std::size_t dropped_{0};
};

// ---- Smoothing (ADR-1163) ---------------------------------------------------------------------
// The One Euro filter (Casiez, Roussel and Vogel, CHI 2012): a low-pass whose cutoff rises with
// the signal's speed, so a still face stops jittering while blinks and jaw moves keep their
// timing. The cutoff is min_cutoff + beta * |speed| (Hz, speed in units per second).
struct OneEuroOptions {
    float min_cutoff{1.5f}; // Hz at rest: lower removes more jitter and adds lag to slow moves
    float beta{0.5f};       // how fast the cutoff rises with speed: higher keeps fast moves sharp
    float d_cutoff{1.0f};   // Hz for the speed estimate
};

class OneEuroFilter {
public:
    explicit OneEuroFilter(const OneEuroOptions& options = {}) : options_(options) {}
    // Filters one sample `dt` seconds after the previous one (the first sample passes through;
    // dt <= 0 repeats the last output).
    float operator()(float x, double dt) noexcept;
    void reset() noexcept { primed_ = false; }

private:
    OneEuroOptions options_;
    bool primed_{false};
    float x_{0};
    float dx_{0};
};

// Filters every channel of a live stream in place (weights stay in [0, 1]). Feed it frames in
// arrival order; out-of-order and untracked frames pass through untouched.
class LiveFaceSmoother {
public:
    explicit LiveFaceSmoother(const OneEuroOptions& options = {});
    void apply(LiveFaceFrame& frame) noexcept;
    void reset() noexcept;

private:
    OneEuroOptions options_;
    std::array<OneEuroFilter, kLiveFaceShapes + kLiveFaceRotations> filters_;
    double last_{0};
    bool primed_{false};
};

// Filters a recorded track's weights forward along its times with the same causal filter a live
// preview uses, so a smoothed take matches what was seen while recording.
void smooth_face(FaceTrack& track, const OneEuroOptions& options = {});

struct LiveFaceReceiverOptions {
    std::uint16_t port{kLiveLinkFacePort}; // 0 = any free port (see port())
};

// A non-blocking UDP listener for Live Link Face packets (any interface).
class LiveFaceReceiver {
public:
    [[nodiscard]] static std::unique_ptr<LiveFaceReceiver> open(const LiveFaceReceiverOptions& options, std::string* error = nullptr);
    ~LiveFaceReceiver();
    LiveFaceReceiver(const LiveFaceReceiver&) = delete;
    LiveFaceReceiver& operator=(const LiveFaceReceiver&) = delete;

    // Reads every waiting datagram (at most `limit`) and appends the ones that parse.
    // Returns the number appended; bad packets count in rejected().
    std::size_t poll(std::vector<LiveFaceFrame>& out, std::size_t limit = 256);
    [[nodiscard]] std::uint16_t port() const noexcept;
    [[nodiscard]] std::uint64_t received() const noexcept;
    [[nodiscard]] std::uint64_t rejected() const noexcept;
    [[nodiscard]] const std::string& last_error() const noexcept;

    struct Impl;

private:
    explicit LiveFaceReceiver(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

// Sends one datagram to host:port (IPv4 dotted address; tests and stand-in senders).
bool send_live_face(std::string_view host, std::uint16_t port, std::span<const std::uint8_t> bytes);

} // namespace gamut::anatomy::capture
