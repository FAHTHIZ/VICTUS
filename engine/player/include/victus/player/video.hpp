// SPDX-License-Identifier: Apache-2.0
// Video files from `victus run --video` (ADR-0436): frames are piped as raw RGBA to an ffmpeg
// child process (no codec is linked into the engine) and the mixed game audio, rendered offline
// alongside the fixed-step frames, is muxed in when the run ends.
#pragma once
#include "victus/core/fs.hpp"
#include "victus/core/process.hpp"
#include "victus/core/result.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace victus::player {

// ffmpeg arguments for encoding raw RGBA frames from stdin to `out`; the codec follows the
// extension (.mp4/.mov/.mkv: H.264, .webm: VP9, .gif: palette GIF, else ffmpeg's default).
// Exposed for tests.
[[nodiscard]] std::vector<std::string> video_encode_args(const std::string& ffmpeg, const fs::Path& out, int width, int height,
                                                         int fps);

class VideoEncoder {
public:
    // Finds ffmpeg (VICTUS_FFMPEG, else PATH) and starts it; NotFound when it is missing.
    [[nodiscard]] static Result<std::unique_ptr<VideoEncoder>> open(const fs::Path& out, int width, int height, int fps);
    ~VideoEncoder();
    VideoEncoder(const VideoEncoder&) = delete;
    VideoEncoder& operator=(const VideoEncoder&) = delete;

    [[nodiscard]] int width() const noexcept { return width_; }
    [[nodiscard]] int height() const noexcept { return height_; }
    [[nodiscard]] std::uint64_t frames() const noexcept { return frames_; }
    // One width*height*4 RGBA frame (alpha ignored).
    [[nodiscard]] Status write_frame(std::span<const std::uint8_t> rgba);
    // Interleaved float audio to mux in at finish (may be called every frame).
    void append_audio(std::span<const float> interleaved) { audio_.insert(audio_.end(), interleaved.begin(), interleaved.end()); }
    // Ends the video stream, waits for ffmpeg and, when audio was appended, muxes it in.
    [[nodiscard]] Status finish(std::uint32_t channels, std::uint32_t sample_rate);

private:
    VideoEncoder() = default;
    std::unique_ptr<process::ChildProcess> child_;
    std::string ffmpeg_;
    fs::Path out_;
    fs::Path video_path_; // where ffmpeg writes (out_ itself when there is no audio pass)
    int width_{0};
    int height_{0};
    std::uint64_t frames_{0};
    std::vector<float> audio_;
    bool finished_{false};
};

} // namespace victus::player
