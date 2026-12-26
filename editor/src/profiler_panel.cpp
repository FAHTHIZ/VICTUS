// SPDX-License-Identifier: Apache-2.0
// Window > Profiler (ADR-0061): frame-time graph and percentiles, per-scope CPU timings (systems,
// scripts, render passes, GPU waits), memory and GPU resource counters, pause and trace recording.
#include "gamut/editor/editor.hpp"
#include "widgets.hpp"

#include "gamut/core/log.hpp"
#include "gamut/core/memory.hpp"
#include "gamut/render/gpu_context.hpp"
#include "gamut/runtime/scene_rendering.hpp"
#include "gamut/script/script.hpp"
#include "gamut/core/fs.hpp"
#include "gamut/platform/platform.hpp"

#include <charconv>
#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <chrono>
#include <format>

namespace gamut::editor {

namespace {

std::string bytes_label(double b) {
    if (b < 10 * 1024) return std::format("{:.0f} B", b);
    if (b < 10 * 1024 * 1024) return std::format("{:.1f} KB", b / 1024.0);
    return std::format("{:.1f} MB", b / (1024.0 * 1024.0));
}

} // namespace

profiler::FrameReport Editor::profiler_report() const {
    return frame_profiler_ ? frame_profiler_->report() : profiler::FrameReport{};
}

void Editor::set_profiler_paused(bool paused) noexcept {
    if (frame_profiler_) frame_profiler_->set_paused(paused);
}

bool Editor::profiler_paused() const noexcept { return frame_profiler_ && frame_profiler_->paused(); }

void Editor::record_profile_trace(std::size_t frames) {
    if (!frame_profiler_) frame_profiler_ = std::make_unique<profiler::FrameProfiler>(300);
    frame_profiler_->record(std::max<std::size_t>(frames, 1));
}

bool Editor::recording_profile_trace() const noexcept { return frame_profiler_ && frame_profiler_->recording(); }

memory::MemorySnapshot Editor::capture_memory_snapshot(std::string label) const {
    memory::MemorySnapshot snap;
    snap.label = std::move(label);
    const rhi::DeviceStats& ds = gpu_.device().stats();
    snap.frame = ds.frames_submitted;
    auto asset_name = [&](const Uuid& id) {
        if (db_)
            if (const assets::AssetRecord* r = db_->find(id)) return r->path;
        return id.to_string();
    };
    std::uint64_t tracked_gpu = 0;
    if (cache_) {
        for (const runtime::ResidentAsset& a : cache_->resident_assets()) {
            snap.add(a.model ? "GPU meshes" : "GPU textures", asset_name(a.uuid), a.bytes);
            tracked_gpu += a.bytes;
        }
    }
    // The device counts every texture and buffer; what residency does not track is render
    // targets, shadow atlases, environment maps, lightmaps, primitives and per-frame buffers.
    const std::uint64_t device_gpu = ds.texture_bytes + ds.buffer_bytes;
    snap.add("GPU other", "", device_gpu > tracked_gpu ? device_gpu - tracked_gpu : 0);
    if (audio_)
        for (const audio::ClipMemory& c : audio_->clip_memory()) snap.add("Audio clips", c.clip, c.bytes);
    auto ecs = [&](const char* name, const scene::Scene* sc) {
        if (!sc) return;
        const ecs::WorldStats ws = sc->world().stats();
        snap.add("ECS components", name, ws.component_bytes_reserved);
        snap.add("ECS entities", name, ws.entity_bytes);
    };
    ecs("edit scene", scene_.get());
    ecs("play scene", play_scene_.get());
    if (play_scripts_) snap.add("Script heaps", "play session", play_scripts_->stats().heap_bytes);
    if (edit_scripts_) snap.add("Script heaps", "inspector", edit_scripts_->stats().heap_bytes);
    snap.finish();
    return snap;
}

const memory::MemorySnapshot& Editor::take_memory_snapshot(std::string label) {
    if (label.empty()) label = std::format("Snapshot {}", ++memory_snapshot_serial_);
    if (memory_snapshots_.size() >= kMaxMemorySnapshots) memory_snapshots_.erase(memory_snapshots_.begin());
    memory_snapshots_.push_back(capture_memory_snapshot(std::move(label)));
    memory_view_ = static_cast<int>(memory_snapshots_.size()) - 1;
    if (memory_baseline_ >= memory_view_) memory_baseline_ = -1;
    return memory_snapshots_.back();
}

Result<std::filesystem::path> Editor::save_memory_snapshot(std::size_t index) {
    if (index >= memory_snapshots_.size()) return make_error(ErrorCode::InvalidArgument, "no such memory snapshot");
    const std::filesystem::path dir = project_ ? project_->root() / ".gamut" / "profiles" : std::filesystem::temp_directory_path();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    auto path = dir / std::format("memory-{:%Y%m%d-%H%M%S}.json", now);
    for (int i = 2; std::filesystem::exists(path); ++i) path.replace_filename(std::format("memory-{:%Y%m%d-%H%M%S}-{}.json", now, i));
    if (auto st = fs::write_text_atomic(path, json::stringify(memory::to_json(memory_snapshots_[index]))); !st) return st.error();
    notify_file("Memory snapshot saved: " + path.string(), path);
    return path;
}

Status Editor::connect_remote_profiler(std::string_view address, std::unique_ptr<net::Transport> transport) {
    std::string host(address);
    std::uint16_t port = net::kDefaultProfilePort;
    if (const auto colon = host.rfind(':'); colon != std::string::npos && host.find(':') == colon) {
        int v = 0;
        const auto tail = std::string_view(host).substr(colon + 1);
        const auto [ptr, ec] = std::from_chars(tail.data(), tail.data() + tail.size(), v);
        if (ec != std::errc{} || ptr != tail.data() + tail.size() || v <= 0 || v > 65535)
            return make_error(ErrorCode::InvalidArgument, std::format("'{}' is not a port number", tail));
        port = static_cast<std::uint16_t>(v);
        host.resize(colon);
    }
    if (host.empty()) host = "127.0.0.1";
    auto client = net::ProfileClient::connect(host, port, std::move(transport));
    if (!client) return std::move(client).error();
    remote_profiler_ = std::move(client).value();
    remote_profiler_address_ = std::string(address);
    profiler_remote_ = true;
    return {};
}

void Editor::disconnect_remote_profiler() noexcept { remote_profiler_.reset(); }

void Editor::update_profiler() {
    if (remote_profiler_) remote_profiler_->update(platform::Platform::seconds());
    // The profiler runs continuously so the graph has history the moment the window opens; zones
    // are cheap (a timestamp pair) and drained every frame.
    if (!frame_profiler_) frame_profiler_ = std::make_unique<profiler::FrameProfiler>(300);
    if (rhi::Device& dev = gpu_.device(); dev.gpu_timing())
        for (const rhi::GpuPassTiming& t : dev.take_gpu_timings()) frame_profiler_->gpu_pass(t.label, t.ms);
    frame_profiler_->frame();
    auto zones = frame_profiler_->take_recording();
    if (zones.empty()) return;
    const std::filesystem::path dir = project_ ? project_->root() / ".gamut" / "profiles" : std::filesystem::temp_directory_path();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    auto path = dir / std::format("trace-{:%Y%m%d-%H%M%S}.json", now);
    for (int i = 2; std::filesystem::exists(path); ++i) path.replace_filename(std::format("trace-{:%Y%m%d-%H%M%S}-{}.json", now, i));
    if (auto st = profiler::write_chrome_trace(path, zones); st) {
        last_profile_trace_ = path;
        notify_file("Profiler trace saved: " + path.string() + " (open in ui.perfetto.dev or chrome://tracing)", path);
    } else {
        notify("could not save the profiler trace: " + st.error().message, true);
    }
}

void Editor::draw_profiler() {
    if (!show_profiler_ || !frame_profiler_) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - 580, vp->WorkPos.y + 60), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(560, 600), ImGuiCond_FirstUseEver);
    if (profiler_focus_) {
        ImGui::SetNextWindowFocus();
        profiler_focus_ = false;
    }
    if (!ImGui::Begin("Profiler", &show_profiler_)) {
        ImGui::End();
        return;
    }
    // Target (ADR-0964): this Studio, or a Player started with --profile-port.
    int target = profiler_remote_ ? 1 : 0;
    ImGui::SetNextItemWidth(150);
    if (ImGui::Combo("Target", &target, "This Studio\0Remote Player\0")) profiler_remote_ = target == 1;
    const bool remote = profiler_remote_;
    if (remote) {
        ImGui::SameLine();
        char addr[128];
        std::snprintf(addr, sizeof addr, "%s", remote_profiler_address_.c_str());
        ImGui::SetNextItemWidth(170);
        if (ImGui::InputTextWithHint("##remoteaddr", "host[:port]", addr, sizeof addr)) remote_profiler_address_ = addr;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Start the game with gamut run <project> --profile-port %u (or the exported player with the same flag)",
                              static_cast<unsigned>(net::kDefaultProfilePort));
        ImGui::SameLine();
        if (remote_profiler_ && !remote_profiler_->status().empty() && !remote_profiler_->connected()) {
            if (ImGui::Button("Reconnect"))
                if (auto st = connect_remote_profiler(remote_profiler_address_); !st) notify("profiler: " + st.error().message, true);
        } else if (remote_profiler_) {
            if (ImGui::Button("Disconnect")) disconnect_remote_profiler();
        } else if (ImGui::Button("Connect")) {
            if (auto st = connect_remote_profiler(remote_profiler_address_); !st) notify("profiler: " + st.error().message, true);
        }
        const net::ProfileClient* rc = remote_profiler_.get();
        if (!rc) {
            ImGui::TextDisabled("Not connected.");
        } else if (!rc->status().empty()) {
            ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.35f, 1.0f), "%s", rc->status().c_str());
        } else if (!rc->connected()) {
            ImGui::TextDisabled("Connecting to %s...", rc->address().c_str());
        } else {
            ImGui::TextDisabled("%s  -  %llu reports", rc->target().empty() ? rc->address().c_str() : rc->target().c_str(),
                                static_cast<unsigned long long>(rc->reports_received()));
        }
        if (rc && rc->connected()) draw_remote_inspector();
        if (!rc || !rc->latest()) {
            ImGui::End();
            return;
        }
    }
    const profiler::FrameReport r = remote ? *remote_profiler_->latest() : frame_profiler_->report();
    if (remote) {
        if (ImGui::Button("Reset")) remote_profiler_->request_reset();
    } else {
    bool paused = frame_profiler_->paused();
    if (ImGui::Checkbox("Pause", &paused)) frame_profiler_->set_paused(paused);
    ImGui::SameLine();
    if (ImGui::Button("Reset")) frame_profiler_->reset();
    ImGui::SameLine();
    ImGui::BeginDisabled(frame_profiler_->recording());
    if (ImGui::Button(frame_profiler_->recording() ? "Recording..." : "Record Trace (300 frames)")) record_profile_trace(300);
    ImGui::EndDisabled();
    if (!last_profile_trace_.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("last: %s", last_profile_trace_.filename().string().c_str());
    }
    }

    std::vector<float> plot;
    if (remote) {
        plot = remote_profiler_->history(); // one sample per report: the player's frame time then
    } else {
        const auto samples = frame_profiler_->frame_times().ordered();
        plot.reserve(samples.size());
        for (const auto v : samples) plot.push_back(static_cast<float>(v));
    }
    const float top = static_cast<float>(std::max(r.max_ms, 33.4));
    const std::string overlay = std::format("{:.2f} ms ({:.0f} fps)", r.last_ms, r.last_ms > 0 ? 1000.0 / r.last_ms : 0.0);
    ImGui::PlotLines("##frametimes", plot.data(), static_cast<int>(plot.size()), 0, overlay.c_str(), 0.0f, top,
                     ImVec2(-1, 90));
    ImGui::Text("p50 %.2f   p95 %.2f   p99 %.2f ms", r.p50_ms, r.p95_ms, r.p99_ms);
    ImGui::TextDisabled("mean %.2f   max %.2f ms over %zu frames", r.mean_ms, r.max_ms, r.frames);

    if (ImGui::CollapsingHeader("CPU Scopes", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::BeginTable("##scopes", 5,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY |
                                  ImGuiTableFlags_Resizable,
                              ImVec2(0, 220))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Scope", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Mean ms", ImGuiTableColumnFlags_WidthFixed, 64);
            ImGui::TableSetupColumn("p95 ms", ImGuiTableColumnFlags_WidthFixed, 64);
            ImGui::TableSetupColumn("Max ms", ImGuiTableColumnFlags_WidthFixed, 64);
            ImGui::TableSetupColumn("Calls", ImGuiTableColumnFlags_WidthFixed, 48);
            ImGui::TableHeadersRow();
            const double frame_mean = std::max(r.mean_ms, 1e-6);
            for (const auto& s : r.scopes) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(s.name.c_str());
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%.1f%% of the mean frame", 100.0 * s.mean_ms / frame_mean);
                const kit::MonoFont mono; // timings: digits line up across rows
                ImGui::TableNextColumn();
                ImGui::Text("%.3f", s.mean_ms);
                ImGui::TableNextColumn();
                ImGui::Text("%.3f", s.p95_ms);
                ImGui::TableNextColumn();
                ImGui::Text("%.3f", s.max_ms);
                ImGui::TableNextColumn();
                ImGui::Text("%.1f", s.calls_per_frame);
            }
            ImGui::EndTable();
        }
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("gpu.* scopes are CPU time spent waiting on the GPU (swapchain, readbacks); pass.* scopes are CPU encode time per render pass.");
        ImGui::PopStyleColor();
    }

    if (ImGui::CollapsingHeader("Counters", ImGuiTreeNodeFlags_DefaultOpen)) {
        // Custom counters from game code and scripts (ADR-0602): profiler.set / profiler.add.
        if (r.custom.empty()) {
            ImGui::TextDisabled("No counters. Scripts publish them with profiler.set(name, value) or profiler.add(name).");
        } else if (ImGui::BeginTable("##counters", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY,
                                     ImVec2(0, std::min(220.0f, 24.0f * static_cast<float>(r.custom.size() + 1) + 8.0f)))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Counter", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Now", ImGuiTableColumnFlags_WidthFixed, 72);
            ImGui::TableSetupColumn("Mean", ImGuiTableColumnFlags_WidthFixed, 72);
            ImGui::TableSetupColumn("Min", ImGuiTableColumnFlags_WidthFixed, 64);
            ImGui::TableSetupColumn("Max", ImGuiTableColumnFlags_WidthFixed, 64);
            ImGui::TableHeadersRow();
            for (const auto& c : r.custom) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(c.name.c_str());
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", c.kind == profiler::CounterKind::PerFrame ? "Per frame: the sum of what was added each frame"
                                                                                     : "Value: the last number set");
                ImGui::TableNextColumn();
                ImGui::Text("%.6g", c.last);
                ImGui::TableNextColumn();
                ImGui::Text("%.4g", c.mean);
                ImGui::TableNextColumn();
                ImGui::Text("%.4g", c.min);
                ImGui::TableNextColumn();
                ImGui::Text("%.4g", c.max);
            }
            ImGui::EndTable();
        }
    }

    if (remote) {
        // The player's GPU passes and engine counters (draw calls, triangles, memory) as sent.
        if (ImGui::CollapsingHeader("GPU Passes", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (r.gpu_frames == 0) {
                ImGui::TextDisabled("No GPU timings (the player's device or build has no timestamp queries).");
            } else {
                ImGui::Text("GPU %.2f ms mean, %.2f p95, %.2f max over %zu frames", r.gpu_mean_ms, r.gpu_p95_ms, r.gpu_max_ms, r.gpu_frames);
                for (const auto& s : r.gpu_passes) ImGui::BulletText("%s  %.3f ms (p95 %.3f)", s.name.c_str(), s.mean_ms, s.p95_ms);
            }
        }
        if (ImGui::CollapsingHeader("Engine Counters", ImGuiTreeNodeFlags_DefaultOpen) &&
            ImGui::BeginTable("##remotecounters", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY,
                              ImVec2(0, 240))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Counter", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 110);
            ImGui::TableHeadersRow();
            for (const auto& [name, value] : r.counters) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(name.c_str());
                ImGui::TableNextColumn();
                if (name.ends_with("_bytes")) ImGui::TextUnformatted(bytes_label(value).c_str());
                else ImGui::Text("%.6g", value);
            }
            ImGui::EndTable();
        }
        ImGui::End();
        return;
    }

    if (ImGui::CollapsingHeader("GPU Passes", ImGuiTreeNodeFlags_DefaultOpen)) {
        rhi::Device& dev = gpu_.device();
        bool timing = dev.gpu_timing();
        ImGui::BeginDisabled(!dev.gpu_timing_supported());
        if (ImGui::Checkbox("Measure GPU pass times", &timing)) {
            dev.set_gpu_timing(timing);
            if (!timing) (void)dev.take_gpu_timings();
        }
        ImGui::EndDisabled();
        if (!dev.gpu_timing_supported()) {
            ImGui::SameLine();
            ImGui::TextDisabled("(unavailable)");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("GPU timestamps need SDL 3.6 (build with GAMUT_SDL_PREVIEW=ON) and a Vulkan, Metal or D3D12 device.");
        } else if (r.gpu_frames > 0) {
            ImGui::Text("GPU %.2f ms mean, %.2f p95, %.2f max over %zu frames", r.gpu_mean_ms, r.gpu_p95_ms, r.gpu_max_ms, r.gpu_frames);
            if (ImGui::BeginTable("##gpupasses", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY,
                                  ImVec2(0, 180))) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Pass", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Mean ms", ImGuiTableColumnFlags_WidthFixed, 64);
                ImGui::TableSetupColumn("p95 ms", ImGuiTableColumnFlags_WidthFixed, 64);
                ImGui::TableSetupColumn("Max ms", ImGuiTableColumnFlags_WidthFixed, 64);
                ImGui::TableHeadersRow();
                for (const auto& s : r.gpu_passes) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(s.name.c_str());
                    ImGui::TableNextColumn();
                    ImGui::Text("%.3f", s.mean_ms);
                    ImGui::TableNextColumn();
                    ImGui::Text("%.3f", s.p95_ms);
                    ImGui::TableNextColumn();
                    ImGui::Text("%.3f", s.max_ms);
                }
                ImGui::EndTable();
            }
            if (dev.stats().gpu_untimed_passes > 0)
                ImGui::TextDisabled("%llu passes past the per-command-buffer limit were not timed",
                                    static_cast<unsigned long long>(dev.stats().gpu_untimed_passes));
        } else if (timing) {
            ImGui::TextDisabled("Waiting for GPU results...");
        }
    }

    if (ImGui::CollapsingHeader("Memory & GPU", ImGuiTreeNodeFlags_DefaultOpen)) {
        const rhi::DeviceStats& ds = gpu_.device().stats();
        ImGui::Text("GPU textures: %u (%s)", ds.live_textures, bytes_label(static_cast<double>(ds.texture_bytes)).c_str());
        ImGui::Text("GPU buffers:  %u (%s)", ds.live_buffers, bytes_label(static_cast<double>(ds.buffer_bytes)).c_str());
        ImGui::Text("Pipelines: %u graphics, %u compute   Frames submitted: %llu", ds.live_pipelines,
                    ds.live_compute_pipelines, static_cast<unsigned long long>(ds.frames_submitted));
        if (memory::allocation_tracking_enabled()) {
            const auto ms = memory::allocation_stats();
            ImGui::Text("CPU heap: %s live, %s peak, %llu allocations", bytes_label(static_cast<double>(ms.live_bytes)).c_str(),
                        bytes_label(static_cast<double>(ms.peak_live_bytes)).c_str(),
                        static_cast<unsigned long long>(ms.allocations));
        } else {
            ImGui::TextDisabled("CPU heap tracking is off in this build.");
        }
        draw_memory_snapshots();
    }
    ImGui::End();
}

void Editor::draw_memory_snapshots() {
    ImGui::SeparatorText("Memory snapshots");
    if (ImGui::Button("Capture")) take_memory_snapshot();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Records what Studio holds now by category: GPU textures and meshes per asset, decoded audio clips,\nECS storage per scene and script heaps. Capture again after a change and compare.");
    if (memory_snapshots_.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("No snapshots yet.");
        return;
    }
    const int n = static_cast<int>(memory_snapshots_.size());
    memory_view_ = std::clamp(memory_view_ < 0 ? n - 1 : memory_view_, 0, n - 1);
    if (memory_baseline_ >= n) memory_baseline_ = -1;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150);
    if (ImGui::BeginCombo("Show", memory_snapshots_[static_cast<std::size_t>(memory_view_)].label.c_str())) {
        for (int i = 0; i < n; ++i)
            if (ImGui::Selectable(memory_snapshots_[static_cast<std::size_t>(i)].label.c_str(), i == memory_view_)) memory_view_ = i;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150);
    const char* base_label = memory_baseline_ < 0 ? "(none)" : memory_snapshots_[static_cast<std::size_t>(memory_baseline_)].label.c_str();
    if (ImGui::BeginCombo("Compare to", base_label)) {
        if (ImGui::Selectable("(none)", memory_baseline_ < 0)) memory_baseline_ = -1;
        for (int i = 0; i < n; ++i)
            if (i != memory_view_ && ImGui::Selectable(memory_snapshots_[static_cast<std::size_t>(i)].label.c_str(), i == memory_baseline_))
                memory_baseline_ = i;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Save JSON")) {
        if (auto saved = save_memory_snapshot(static_cast<std::size_t>(memory_view_)); !saved)
            notify("could not save the memory snapshot: " + saved.error().message, true);
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear")) {
        clear_memory_snapshots();
        memory_view_ = memory_baseline_ = -1;
        return;
    }
    const memory::MemorySnapshot& snap = memory_snapshots_[static_cast<std::size_t>(memory_view_)];
    ImGui::Text("%s: %s total (frame %llu)", snap.label.c_str(), memory::format_bytes(static_cast<double>(snap.total())).c_str(),
                static_cast<unsigned long long>(snap.frame));
    if (memory_baseline_ >= 0 && memory_baseline_ != memory_view_) {
        const memory::MemorySnapshot& base = memory_snapshots_[static_cast<std::size_t>(memory_baseline_)];
        const auto changes = memory::diff(base, snap);
        const double total = static_cast<double>(snap.total()) - static_cast<double>(base.total());
        ImGui::Text("Change since %s: %s%s", base.label.c_str(), total > 0 ? "+" : "", memory::format_bytes(total).c_str());
        if (changes.empty()) ImGui::TextDisabled("No category or listed item changed.");
        else if (ImGui::BeginTable("##memdiff", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY, ImVec2(0, 160))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Category / item", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Now", ImGuiTableColumnFlags_WidthFixed, 80);
            ImGui::TableSetupColumn("Change", ImGuiTableColumnFlags_WidthFixed, 80);
            ImGui::TableHeadersRow();
            for (std::size_t i = 0; i < std::min<std::size_t>(changes.size(), 64); ++i) {
                const auto& c = changes[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (c.item.empty()) ImGui::TextUnformatted(c.category.c_str());
                else ImGui::Text("  %s / %s", c.category.c_str(), c.item.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(memory::format_bytes(static_cast<double>(c.after)).c_str());
                ImGui::TableNextColumn();
                const double d = static_cast<double>(c.delta());
                ImGui::TextColored(d > 0 ? ImVec4(1.0f, 0.55f, 0.45f, 1) : ImVec4(0.5f, 0.9f, 0.55f, 1), "%s%s", d > 0 ? "+" : "",
                                   memory::format_bytes(d).c_str());
            }
            ImGui::EndTable();
        }
    }
    if (ImGui::BeginTable("##memcats", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY, ImVec2(0, 220))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Category", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Items", ImGuiTableColumnFlags_WidthFixed, 48);
        ImGui::TableSetupColumn("Bytes", ImGuiTableColumnFlags_WidthFixed, 80);
        ImGui::TableHeadersRow();
        for (const auto& c : snap.categories) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const bool open = !c.items.empty() &&
                              ImGui::TreeNodeEx(c.name.c_str(), ImGuiTreeNodeFlags_SpanFullWidth);
            if (c.items.empty()) ImGui::TextUnformatted(c.name.c_str());
            ImGui::TableNextColumn();
            if (c.count > 0) ImGui::Text("%llu", static_cast<unsigned long long>(c.count));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(memory::format_bytes(static_cast<double>(c.bytes)).c_str());
            if (!open) continue;
            for (std::size_t i = 0; i < std::min<std::size_t>(c.items.size(), 32); ++i) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("  %s", c.items[i].name.c_str());
                ImGui::TableNextColumn();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(memory::format_bytes(static_cast<double>(c.items[i].bytes)).c_str());
            }
            if (c.items.size() > 32 || c.truncated) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextDisabled("  ... more items in the saved JSON");
            }
            ImGui::TreePop();
        }
        ImGui::EndTable();
    }
}

} // namespace gamut::editor
