// SPDX-License-Identifier: Apache-2.0
#include "victus/player/video.hpp"

#include "victus/audio/audio.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <string_view>
#include <system_error>

namespace victus::player {
namespace {

std::string lower_extension(const fs::Path& p) {
    std::string ext = p.extension().string();
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

// "clip.mp4" -> "clip.video.mp4": the silent video before the audio is muxed in.
fs::Path sibling(const fs::Path& out, std::string_view tag) {
    fs::Path p = out;
    p.replace_filename(out.stem().string() + std::string(tag) + out.extension().string());
    return p;
}

Status run_to_exit(const std::vector<std::string>& args) {
    process::LaunchOptions lo;
    lo.args = args;
    auto child = process::ChildProcess::spawn(lo);
    if (!child) return std::move(child).error();
    (*child)->close_stdin();
    const auto code = (*child)->wait(-1);
    if (!code || *code != 0)
        return make_error(ErrorCode::IoError, "ffmpeg failed (exit " + (code ? std::to_string(*code) : std::string("?")) + ")");
    return {};
}

} // namespace

std::vector<std::string> video_encode_args(const std::string& ffmpeg, const fs::Path& out, int width, int height, int fps) {
    std::vector<std::string> a{ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgba", "-s",
                               std::to_string(width) + "x" + std::to_string(height), "-r", std::to_string(fps), "-i", "-"};
    const std::string ext = lower_extension(out);
    if (ext == ".gif") {
        // One palette per clip, generated and applied in a single pass.
        a.insert(a.end(), {"-vf", "split[a][b];[a]palettegen=stats_mode=diff[p];[b][p]paletteuse=dither=bayer:bayer_scale=4"});
    } else {
        // 4:2:0 needs even dimensions; pad by one pixel rather than fail on odd window sizes.
        a.insert(a.end(), {"-vf", "pad=ceil(iw/2)*2:ceil(ih/2)*2", "-pix_fmt", "yuv420p"});
        if (ext == ".webm") a.insert(a.end(), {"-b:v", "0", "-crf", "32"});
        else a.insert(a.end(), {"-crf", "18"});
        if (ext == ".mp4" || ext == ".mov") a.insert(a.end(), {"-movflags", "+faststart"});
    }
    a.push_back(out.string());
    return a;
}

Result<std::unique_ptr<VideoEncoder>> VideoEncoder::open(const fs::Path& out, int width, int height, int fps) {
    if (width <= 0 || height <= 0 || fps <= 0) return make_error(ErrorCode::InvalidArgument, "video: bad frame size or rate");
    std::string ffmpeg;
    if (const char* env = std::getenv("VICTUS_FFMPEG"); env && *env) ffmpeg = env;
    else {
        auto found = process::find_executable("ffmpeg");
        if (!found)
            return make_error(ErrorCode::NotFound, "--video needs ffmpeg on PATH (or VICTUS_FFMPEG set to it); "
                                                   "use --capture-dir for a PNG sequence instead");
        ffmpeg = std::move(found).value();
    }
    std::unique_ptr<VideoEncoder> e(new VideoEncoder());
    e->ffmpeg_ = ffmpeg;
    e->out_ = out;
    e->width_ = width;
    e->height_ = height;
    // GIFs carry no audio, so they are written in place; other containers get a silent video
    // first and the audio muxed in by finish().
    e->video_path_ = lower_extension(out) == ".gif" ? out : sibling(out, ".video");
    if (out.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(out.parent_path(), ec);
    }
    process::LaunchOptions lo;
    lo.args = video_encode_args(ffmpeg, e->video_path_, width, height, fps);
    auto child = process::ChildProcess::spawn(lo);
    if (!child) return std::move(child).error();
    e->child_ = std::move(child).value();
    return e;
}

VideoEncoder::~VideoEncoder() {
    if (child_ && !finished_) {
        child_->close_stdin();
        (void)child_->wait(5000);
    }
}

Status VideoEncoder::write_frame(std::span<const std::uint8_t> rgba) {
    if (finished_ || !child_) return make_error(ErrorCode::InvalidArgument, "video: encoder is closed");
    if (rgba.size() != static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_) * 4u)
        return make_error(ErrorCode::InvalidArgument, "video: the frame size changed during the recording");
    if (auto st = child_->write(std::string_view(reinterpret_cast<const char*>(rgba.data()), rgba.size())); !st)
        return make_error(ErrorCode::IoError, "video: ffmpeg stopped accepting frames (" + st.error().message + ")");
    ++frames_;
    return {};
}

Status VideoEncoder::finish(std::uint32_t channels, std::uint32_t sample_rate) {
    if (finished_) return {};
    finished_ = true;
    child_->close_stdin();
    const auto code = child_->wait(-1);
    child_.reset();
    if (!code || *code != 0)
        return make_error(ErrorCode::IoError, "ffmpeg failed to encode the video (exit " + (code ? std::to_string(*code) : std::string("?")) + ")");
    if (video_path_ == out_) return {};
    std::error_code ec;
    if (audio_.empty() || channels == 0 || sample_rate == 0) {
        std::filesystem::rename(video_path_, out_, ec);
        if (ec) return make_error(ErrorCode::IoError, "video: cannot move " + video_path_.string() + ": " + ec.message());
        return {};
    }
    const fs::Path wav = sibling(out_, ".audio").replace_extension(".wav");
    if (auto st = audio::write_wav(wav, audio_.data(), audio_.size() / channels, channels, sample_rate); !st) return st;
    Status st = run_to_exit({ffmpeg_, "-hide_banner", "-loglevel", "error", "-y", "-i", video_path_.string(), "-i", wav.string(),
                             "-c:v", "copy", "-shortest", out_.string()});
    std::filesystem::remove(wav, ec);
    std::filesystem::remove(video_path_, ec);
    return st;
}

} // namespace victus::player
