// SPDX-License-Identifier: Apache-2.0
// Sequencer > Export Video (ADR-0462): records the open scene with `victus run --video`
// (ADR-0436) in a child process and reports its progress in the Sequencer panel.
#include "victus/editor/editor.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>

namespace victus::editor {

namespace sfs = std::filesystem;

namespace {

constexpr const char* kVideoPopup = "Export Video";
constexpr float kMaxVideoSeconds = 600.0f;

bool video_extension(std::string ext) {
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".mp4" || ext == ".webm" || ext == ".mov" || ext == ".mkv" || ext == ".gif";
}

std::string default_cli() {
    if (const char* v = std::getenv("VICTUS_CLI"); v && *v) return v;
#if defined(_WIN32)
    const char* name = "victus.exe";
#else
    const char* name = "victus";
#endif
    const fs::Path next = fs::executable_dir() / name;
    std::error_code ec;
    return sfs::exists(next, ec) ? next.string() : std::string(name); // else PATH
}

} // namespace

Result<std::vector<std::string>> Editor::video_export_command(const VideoExportOptions& o) const {
    if (!project_) return make_error(ErrorCode::InvalidArgument, "no project open");
    if (scene_path_.empty()) return make_error(ErrorCode::InvalidArgument, "save the scene before exporting a video");
    if (dirty()) return make_error(ErrorCode::InvalidArgument, "save the scene first: the recording plays the saved file");
    if (seq_doc_ && seq_dirty_)
        return make_error(ErrorCode::InvalidArgument, "save the sequence first: the recording plays the saved file");
    if (o.fps == 0 || 60 % o.fps != 0)
        return make_error(ErrorCode::InvalidArgument, std::format("{} fps does not divide 60 (use 10, 12, 15, 20, 30 or 60)", o.fps));
    float seconds = o.seconds > 0.0f ? o.seconds : (seq_doc_ ? seq_doc_->duration : 0.0f);
    if (!(seconds > 0.0f)) return make_error(ErrorCode::InvalidArgument, "the video needs a length above 0 seconds");
    if (seconds > kMaxVideoSeconds)
        return make_error(ErrorCode::InvalidArgument, std::format("videos are limited to {:.0f} seconds", kMaxVideoSeconds));
    if (o.output.empty()) return make_error(ErrorCode::InvalidArgument, "choose an output file");
    fs::Path out(o.output);
    if (!video_extension(out.extension().string()))
        return make_error(ErrorCode::InvalidArgument, "the output must end in .mp4, .webm, .mov, .mkv or .gif");
    if (out.is_relative()) out = project_->root() / out;
    if (o.width < 0 || o.height < 0 || o.width > 7680 || o.height > 4320)
        return make_error(ErrorCode::InvalidArgument, "the video size must be at most 7680x4320");
    const auto frames = static_cast<std::uint64_t>(std::ceil(static_cast<double>(seconds) * 60.0 - 1e-6));
    std::vector<std::string> args{o.cli.empty() ? default_cli() : o.cli,
                                  "run",
                                  project_->root().string(),
                                  "--scene",
                                  scene_path_,
                                  "--frames",
                                  std::to_string(frames),
                                  "--video",
                                  out.lexically_normal().string(),
                                  "--video-fps",
                                  std::to_string(o.fps),
                                  "--no-hot-reload"};
    if (o.width > 0) args.insert(args.end(), {"--width", std::to_string(o.width)});
    if (o.height > 0) args.insert(args.end(), {"--height", std::to_string(o.height)});
    return args;
}

Status Editor::start_video_export(const VideoExportOptions& o) {
    if (video_process_) return make_error(ErrorCode::InvalidArgument, "a video export is already running");
    if (play_state_ != PlayState::Editing) return make_error(ErrorCode::InvalidArgument, "stop playing before exporting a video");
    auto args = video_export_command(o);
    if (!args) return std::move(args).error();
    std::error_code ec;
    const fs::Path out((*args)[8]);
    sfs::create_directories(out.parent_path(), ec);
    process::LaunchOptions lo;
    lo.args = *args;
    lo.working_directory = project_->root().string();
    lo.max_line_bytes = 64u * 1024u;
    auto child = process::ChildProcess::spawn(lo);
    if (!child)
        return make_error(child.error().code, std::format("could not start {}: {}", lo.args[0], child.error().message));
    video_process_ = std::move(child).value();
    video_output_ = out.string();
    video_log_.clear();
    video_failed_ = false;
    video_status_ = "Recording " + video_output_ + "...";
    return {};
}

void Editor::poll_video_export() {
    if (!video_process_) return;
    // Drain stdout so the child never blocks on a full pipe.
    for (int i = 0; i < 64; ++i) {
        auto line = video_process_->read_line(0);
        if (!line || !*line) break;
        if (!(*line)->empty()) {
            video_log_.push_back(**line);
            if (video_log_.size() > 200) video_log_.erase(video_log_.begin());
        }
    }
    if (video_process_->running()) return;
    for (;;) { // whatever is left after exit
        auto line = video_process_->read_line(0);
        if (!line || !*line) break;
        if (!(*line)->empty()) video_log_.push_back(**line);
    }
    const std::optional<int> code = video_process_->exit_code();
    video_process_.reset();
    std::error_code ec;
    const bool written = sfs::exists(video_output_, ec) && sfs::file_size(video_output_, ec) > 0;
    if (code && *code == 0 && written) {
        video_failed_ = false;
        video_status_ = "Exported " + video_output_;
        notify(video_status_);
        return;
    }
    video_failed_ = true;
    std::string why = video_log_.empty() ? std::string("no output (see the log)") : video_log_.back();
    video_status_ = std::format("Video export failed (exit code {}): {}", code ? *code : -1, why);
    notify(video_status_, true);
}

void Editor::cancel_video_export() {
    if (!video_process_) return;
    video_process_->kill();
    (void)video_process_->wait(2000);
    video_process_.reset();
    video_failed_ = true;
    video_status_ = "Video export cancelled";
    notify(video_status_);
}

void Editor::draw_video_export_popup() {
    poll_video_export();
    if (show_video_export_) {
        if (video_options_.output.empty() && seq_doc_) {
            fs::Path stem = fs::Path(seq_path_).stem();
            video_options_.output = "build/videos/" + (stem.empty() ? std::string("sequence") : stem.string()) + ".mp4";
        }
        ImGui::OpenPopup(kVideoPopup);
        show_video_export_ = false;
    }
    if (!ImGui::BeginPopupModal(kVideoPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    VideoExportOptions& o = video_options_;
    ImGui::TextWrapped("Records %s from its start with the game's audio, using `victus run --video` (needs ffmpeg).",
                       scene_path_.empty() ? "the scene" : scene_path_.c_str());
    ImGui::SetNextItemWidth(320);
    ImGui::InputText("File", &o.output);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Project-relative or absolute: .mp4, .webm, .mov, .mkv or .gif");
    static constexpr std::uint32_t kRates[] = {10, 12, 15, 20, 30, 60};
    ImGui::SetNextItemWidth(120);
    if (ImGui::BeginCombo("Frame rate", std::format("{} fps", o.fps).c_str())) {
        for (std::uint32_t r : kRates)
            if (ImGui::Selectable(std::format("{} fps", r).c_str(), r == o.fps)) o.fps = r;
        ImGui::EndCombo();
    }
    const float seq_len = seq_doc_ ? seq_doc_->duration : 0.0f;
    ImGui::SetNextItemWidth(120);
    ImGui::DragFloat("Length", &o.seconds, 0.05f, 0.0f, kMaxVideoSeconds, o.seconds > 0.0f ? "%.2f s" : "sequence");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("0 = the sequence's duration (%.2f s)", static_cast<double>(seq_len));
    ImGui::SetNextItemWidth(120);
    ImGui::InputInt("Width", &o.width, 0);
    ImGui::SetNextItemWidth(120);
    ImGui::InputInt("Height", &o.height, 0);
    ImGui::TextDisabled("0 = the project's window size");
    o.width = std::clamp(o.width, 0, 7680);
    o.height = std::clamp(o.height, 0, 4320);

    // The recording starts with the scene, so only auto-playing SequencePlayers show the sequence.
    bool autoplays = false;
    if (scene_ && seq_doc_)
        scene_->world().each<sequencer::SequencePlayerComponent>([&](scene::Entity, const sequencer::SequencePlayerComponent& c) {
            if (c.sequence == seq_path_ && c.play_on_start && c.enabled) autoplays = true;
        });
    if (seq_doc_ && !autoplays)
        ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.3f, 1.0f),
                           "No SequencePlayer plays %s on start, so it will not appear in the video.", seq_path_.c_str());

    auto cmd = video_export_command(o);
    if (!cmd) ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.4f, 1.0f), "%s", cmd.error().message.c_str());
    if (!video_status_.empty()) ImGui::TextWrapped("%s", video_status_.c_str());
    if (video_process_ && !video_log_.empty()) ImGui::TextDisabled("%s", video_log_.back().c_str());

    ImGui::BeginDisabled(!cmd || video_process_ != nullptr);
    if (ImGui::Button("Export")) {
        if (auto st = start_video_export(o); !st) notify(st.error().message, true);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (video_process_) {
        if (ImGui::Button("Cancel")) cancel_video_export();
    } else if (ImGui::Button("Close")) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace victus::editor
