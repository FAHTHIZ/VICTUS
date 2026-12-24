// SPDX-License-Identifier: Apache-2.0
// One-click GPU frame capture through RenderDoc's in-application API (ADR-0979).
//
// RenderDoc is never linked or shipped. GpuCapture::connect finds a copy that is already in the
// process (Studio launched from RenderDoc, or its Vulkan layer injected) or, when asked, loads the
// library the user installed. Loading must happen before the first GPU device is created, because
// RenderDoc hooks the graphics API when the device is made. Everything else is a thin, checked
// wrapper over the API table, so a missing RenderDoc is a status message, never a crash.
#pragma once
#include "gamut/core/result.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace gamut::platform {

struct GpuCaptureFile {
    std::string path;          // the .rdc file RenderDoc wrote
    std::uint64_t timestamp{0}; // seconds since the Unix epoch, as RenderDoc reports it
};

enum class GpuCaptureLoad : std::uint8_t {
    AttachOnly, // use RenderDoc only if it is already in the process
    Load,       // also load the installed library (call before any GPU device exists)
};

class GpuCapture {
public:
    GpuCapture() = default;

    // Finds RenderDoc. `library` overrides the file loaded in Load mode (default: the platform's
    // usual names, then RenderDoc's install folder on Windows). Never fails: check available().
    [[nodiscard]] static GpuCapture connect(GpuCaptureLoad mode, const std::string& library = {});
    // Wraps an API table the caller provides (RENDERDOC_API_1_6_0 layout); used by tests.
    [[nodiscard]] static GpuCapture from_api_table(void* table, std::string origin = "test");
    // File names tried in Load mode, in order.
    [[nodiscard]] static std::vector<std::string> library_candidates();

    [[nodiscard]] bool available() const noexcept { return api_ != nullptr; }
    // "RenderDoc 1.36 (launched from RenderDoc)", or why it is unavailable.
    [[nodiscard]] const std::string& status() const noexcept { return status_; }
    [[nodiscard]] bool loaded_by_us() const noexcept { return loaded_; }

    // Captures the next `frames` presented frames (1..10). Unsupported when unavailable.
    Status trigger(std::uint32_t frames = 1);
    // Path prefix for new captures, e.g. "<project>/.gamut/captures/MyGame"; RenderDoc appends
    // a frame number and ".rdc". The folder is created.
    Status set_capture_template(const std::string& prefix);
    [[nodiscard]] std::string capture_template() const;
    // Every capture RenderDoc made in this session, oldest first.
    [[nodiscard]] std::vector<GpuCaptureFile> captures() const;
    // Opens RenderDoc's replay UI connected to this process, optionally loading `capture`.
    // If a replay UI is already connected it is brought to the front instead.
    Status open_replay_ui(const std::string& capture = {});
    [[nodiscard]] bool replay_ui_connected() const;
    // RenderDoc's in-window overlay (frame counter, capture list). Studio hides it by default
    // because it draws over the editor's menus.
    void set_overlay(bool visible);

private:
    void* api_{nullptr};
    std::string status_{"RenderDoc not found"};
    bool loaded_{false};
};

} // namespace gamut::platform
