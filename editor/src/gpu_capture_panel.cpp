// SPDX-License-Identifier: Apache-2.0
// One-click GPU capture in Studio (ADR-0979, audit D8): a RenderDoc bar at the top of the Frame
// Debugger, Window > Capture GPU Frame, and the `gpu_capture` console command. RenderDoc is
// connected by main.cpp before the GPU device exists; this file only drives it.
#include "gamut/editor/editor.hpp"
#include "widgets.hpp"

#include "gamut/core/fs.hpp"
#include "gamut/core/json.hpp"
#include "gamut/core/log.hpp"

#include <imgui.h>

#include <cctype>
#include <filesystem>
#include <format>

namespace gamut::editor {

namespace tk = ui::tokens;

void Editor::set_gpu_capture(std::shared_ptr<platform::GpuCapture> capture) {
    gpu_capture_ = std::move(capture);
    gpu_captures_reported_ = gpu_capture_ ? gpu_capture_->captures().size() : 0;
    gpu_capture_wait_ = 0;
}

std::string Editor::gpu_capture_status() const {
    if (!gpu_capture_) return "RenderDoc is not loaded: turn on \"Load RenderDoc when Studio starts\" and restart, or launch Studio from RenderDoc";
    return gpu_capture_->status();
}

fs::Path Editor::gpu_capture_dir() const {
    if (project_) return project_->root() / ".gamut" / "captures";
    return preferences_file().parent_path() / "captures";
}

Status Editor::capture_gpu_frame(std::uint32_t frames) {
    if (!gpu_capture_available()) return make_error(ErrorCode::Unsupported, gpu_capture_status());
    std::string base = project_ ? project_->settings().name : std::string("Studio");
    for (char& c : base)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_')) c = '_';
    if (auto st = gpu_capture_->set_capture_template((gpu_capture_dir() / base).string()); !st) return st;
    if (auto st = gpu_capture_->trigger(frames); !st) return st;
    gpu_capture_wait_ = 120; // keep presenting (continuous_frame_reason) until RenderDoc wrote the file
    GAMUT_LOG_INFO("editor", "GPU capture of {} frame{} requested (RenderDoc)", frames, frames == 1 ? "" : "s");
    return {};
}

std::vector<platform::GpuCaptureFile> Editor::gpu_captures() const {
    return gpu_capture_ ? gpu_capture_->captures() : std::vector<platform::GpuCaptureFile>{};
}

Status Editor::open_gpu_capture(const std::string& path) {
    if (!gpu_capture_available()) return make_error(ErrorCode::Unsupported, gpu_capture_status());
    std::string file = path;
    if (file.empty()) {
        const auto list = gpu_captures();
        if (list.empty()) return make_error(ErrorCode::NotFound, "no GPU capture yet: press Capture GPU Frame first");
        file = list.back().path;
    }
    return gpu_capture_->open_replay_ui(file);
}

void Editor::set_load_renderdoc_at_startup(bool on) {
    if (load_renderdoc_ == on) return;
    load_renderdoc_ = on;
    save_preferences();
}

bool Editor::renderdoc_preference(const fs::Path& preferences_file) {
    auto text = fs::read_text(preferences_file, 4u << 20);
    if (!text) return false;
    auto doc = json::parse(*text);
    return doc && doc->is_object() && (*doc)["renderdoc"].as_bool(false);
}

void Editor::poll_gpu_captures() {
    if (!gpu_capture_ || !gpu_capture_->available()) return;
    if (gpu_capture_wait_ > 0) {
        --gpu_capture_wait_;
        }
    const auto list = gpu_capture_->captures();
    if (list.size() <= gpu_captures_reported_) return;
    for (std::size_t i = gpu_captures_reported_; i < list.size(); ++i)
        GAMUT_LOG_INFO("editor", "GPU capture saved: {} (Frame Debugger > Open in RenderDoc)", list[i].path);
    notify("GPU capture saved: " + std::filesystem::path(list.back().path).filename().string());
    gpu_captures_reported_ = list.size();
    gpu_capture_wait_ = 0;
}

void Editor::draw_gpu_capture_bar() {
    ImGui::PushID("gpu_capture");
    const bool ok = gpu_capture_available();
    ImGui::BeginDisabled(!ok);
    if (ImGui::Button("Capture GPU Frame")) {
        if (auto st = capture_gpu_frame(); !st) notify("GPU capture: " + st.error().message, true);
    }
    ImGui::EndDisabled();
    kit::tooltip(ok ? "Record the next frame with RenderDoc: every draw call, its shaders, state and textures. The file opens in "
                      "RenderDoc's own window."
                    : gpu_capture_status().c_str());
    const auto list = gpu_captures();
    ImGui::SameLine();
    ImGui::BeginDisabled(!ok || list.empty());
    if (ImGui::Button("Open in RenderDoc")) {
        if (auto st = open_gpu_capture(); !st) notify("RenderDoc: " + st.error().message, true);
    }
    ImGui::EndDisabled();
    kit::tooltip(list.empty() ? "No capture yet" : ("Open " + list.back().path).c_str());
    if (!list.empty()) {
        ImGui::SameLine();
        if (ImGui::Button("Show Folder")) (void)show_in_file_manager(gpu_capture_dir().string());
    }
    ImGui::SameLine();
    if (gpu_capture_wait_ > 0) ImGui::TextColored(tk::kWarning, "capturing...");
    else if (ok) ImGui::TextColored(tk::kTextMuted, "%zu capture%s", list.size(), list.size() == 1 ? "" : "s");
    else ImGui::TextColored(tk::kTextMuted, "RenderDoc not loaded");
    bool load = load_renderdoc_;
    if (!ok || gpu_capture_->loaded_by_us() || load) {
        if (ImGui::Checkbox("Load RenderDoc when Studio starts", &load)) set_load_renderdoc_at_startup(load);
        kit::tooltip("RenderDoc has to hook the GPU as Studio starts, so this takes effect after a restart. Install RenderDoc "
                     "from renderdoc.org first; Studio never ships it.");
        if (load != (gpu_capture_ && gpu_capture_->loaded_by_us()) && !(ok && !gpu_capture_->loaded_by_us())) {
            ImGui::SameLine();
            ImGui::TextColored(tk::kTextMuted, "(restart Studio)");
        }
    }
    ImGui::PopID();
}

} // namespace gamut::editor
