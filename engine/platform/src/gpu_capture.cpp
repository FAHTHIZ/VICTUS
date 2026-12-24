// SPDX-License-Identifier: Apache-2.0
// RenderDoc in-application API wrapper (ADR-0979).
#include "gamut/platform/gpu_capture.hpp"

// renderdoc_app.h only knows Windows, Linux, the BSDs and Apple and stops with "Unknown platform"
// elsewhere. It needs the platform only to pick the calling convention, which is the default
// one on the web, so the web build borrows the Linux branch for the include (the header stays unmodified).
#if defined(__EMSCRIPTEN__) && !defined(__linux__)
#define __linux__ 1
#define GAMUT_RENDERDOC_LINUX_SHIM
#endif
#include "renderdoc_app.h"
#if defined(GAMUT_RENDERDOC_LINUX_SHIM)
#undef __linux__
#undef GAMUT_RENDERDOC_LINUX_SHIM
#endif

#include <algorithm>
#include <filesystem>
#include <format>
#include <iterator>
#include <string_view>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace gamut::platform {
namespace {

using Api = RENDERDOC_API_1_6_0;

Api* api_of(void* p) { return static_cast<Api*>(p); }

#if defined(_WIN32)
void* find_symbol(void* module, const char* name) {
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(module), name));
}
void* already_loaded(const char* name) { return GetModuleHandleA(name); }
void* load(const std::string& name) { return LoadLibraryA(name.c_str()); }
#elif !defined(__EMSCRIPTEN__) // the web build never loads RenderDoc (see connect)
void* find_symbol(void* module, const char* name) { return dlsym(module, name); }
void* already_loaded(const char* name) { return dlopen(name, RTLD_NOW | RTLD_NOLOAD); }
void* load(const std::string& name) { return dlopen(name.c_str(), RTLD_NOW | RTLD_GLOBAL); }
#endif

// Library names RenderDoc uses when it is injected into a process.
#if defined(_WIN32)
constexpr const char* kAttachNames[] = {"renderdoc.dll"};
constexpr const char* kInstallPaths[] = {"C:\\Program Files\\RenderDoc\\renderdoc.dll"};
#elif defined(__ANDROID__)
constexpr const char* kAttachNames[] = {"libVkLayer_GLES_RenderDoc.so", "libVkLayer_RenderDoc.so"};
constexpr const char* kInstallPaths[] = {"libVkLayer_GLES_RenderDoc.so"};
#elif defined(__APPLE__)
constexpr const char* kAttachNames[] = {"librenderdoc.dylib"};
constexpr const char* kInstallPaths[] = {"librenderdoc.dylib"};
#else
constexpr const char* kAttachNames[] = {"librenderdoc.so"};
constexpr const char* kInstallPaths[] = {"/usr/lib/librenderdoc.so", "/usr/lib/x86_64-linux-gnu/librenderdoc.so",
                                         "/usr/local/lib/librenderdoc.so", "/opt/renderdoc/lib/librenderdoc.so"};
#endif

std::string version_text(Api* api) {
    int major = 0, minor = 0, patch = 0;
    if (api->GetAPIVersion) api->GetAPIVersion(&major, &minor, &patch);
    return std::format("RenderDoc API {}.{}.{}", major, minor, patch);
}

} // namespace

std::vector<std::string> GpuCapture::library_candidates() {
    std::vector<std::string> names;
    names.reserve(std::size(kAttachNames) + std::size(kInstallPaths));
    for (const char* n : kAttachNames) names.push_back(std::string(n));
    for (const char* n : kInstallPaths)
        if (std::find(names.begin(), names.end(), std::string_view(n)) == names.end()) names.push_back(std::string(n));
    return names;
}

GpuCapture GpuCapture::connect(GpuCaptureLoad mode, const std::string& library) {
    GpuCapture out;
#if defined(__EMSCRIPTEN__)
    (void)mode;
    (void)library;
    out.status_ = "RenderDoc capture is not available in web builds";
    return out;
#else
    void* module = nullptr;
    std::string origin;
    for (const char* n : kAttachNames) {
        if ((module = already_loaded(n)) != nullptr) {
            origin = "launched from RenderDoc";
            break;
        }
    }
    if (!module && mode == GpuCaptureLoad::Load) {
        std::vector<std::string> names = library.empty() ? library_candidates() : std::vector<std::string>{library};
        for (const std::string& n : names) {
            if ((module = load(n)) != nullptr) {
                origin = "loaded " + n;
                out.loaded_ = true;
                break;
            }
        }
        if (!module) {
            out.status_ = library.empty() ? "RenderDoc is not installed (install it from renderdoc.org, or set its library path)"
                                          : "could not load " + library;
            return out;
        }
    }
    if (!module) {
        out.status_ = "RenderDoc is not loaded: turn on \"Load RenderDoc when Studio starts\" and restart, or launch Studio from RenderDoc";
        return out;
    }
    auto get_api = reinterpret_cast<pRENDERDOC_GetAPI>(find_symbol(module, "RENDERDOC_GetAPI"));
    void* table = nullptr;
    if (!get_api || get_api(eRENDERDOC_API_Version_1_6_0, &table) != 1 || !table) {
        out.status_ = "this RenderDoc is too old (Studio needs API 1.6, RenderDoc 1.24 or newer)";
        return out;
    }
    out = from_api_table(table, origin);
    out.loaded_ = origin.starts_with("loaded");
    return out;
#endif
}

GpuCapture GpuCapture::from_api_table(void* table, std::string origin) {
    GpuCapture out;
    if (!table) return out;
    out.api_ = table;
    out.status_ = std::format("{} ({})", version_text(api_of(table)), origin);
    out.set_overlay(false);
    return out;
}

Status GpuCapture::trigger(std::uint32_t frames) {
    if (!api_) return make_error(ErrorCode::Unsupported, status_);
    if (frames < 1 || frames > 10) return make_error(ErrorCode::InvalidArgument, "capture 1 to 10 frames");
    Api* api = api_of(api_);
    if (frames == 1 || !api->TriggerMultiFrameCapture) api->TriggerCapture();
    else api->TriggerMultiFrameCapture(frames);
    return {};
}

Status GpuCapture::set_capture_template(const std::string& prefix) {
    if (!api_) return make_error(ErrorCode::Unsupported, status_);
    if (prefix.empty()) return make_error(ErrorCode::InvalidArgument, "empty capture path");
    std::error_code ec;
    const std::filesystem::path parent = std::filesystem::path(prefix).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);
    if (ec) return make_error(ErrorCode::IoError, std::format("cannot create {}: {}", parent.string(), ec.message()));
    api_of(api_)->SetCaptureFilePathTemplate(prefix.c_str());
    return {};
}

std::string GpuCapture::capture_template() const {
    if (!api_ || !api_of(api_)->GetCaptureFilePathTemplate) return {};
    const char* t = api_of(api_)->GetCaptureFilePathTemplate();
    return t ? std::string(t) : std::string();
}

std::vector<GpuCaptureFile> GpuCapture::captures() const {
    std::vector<GpuCaptureFile> out;
    if (!api_) return out;
    Api* api = api_of(api_);
    const std::uint32_t n = std::min<std::uint32_t>(api->GetNumCaptures(), 4096);
    for (std::uint32_t i = 0; i < n; ++i) {
        std::uint32_t length = 0;
        std::uint64_t when = 0;
        if (api->GetCapture(i, nullptr, &length, &when) != 1 || length == 0 || length > 65536) continue;
        std::string path(length, '\0');
        if (api->GetCapture(i, path.data(), &length, &when) != 1) continue;
        path.resize(std::min<std::size_t>(path.find('\0'), path.size()));
        out.push_back({std::move(path), when});
    }
    return out;
}

bool GpuCapture::replay_ui_connected() const {
    return api_ && api_of(api_)->IsTargetControlConnected && api_of(api_)->IsTargetControlConnected() != 0;
}

Status GpuCapture::open_replay_ui(const std::string& capture) {
    if (!api_) return make_error(ErrorCode::Unsupported, status_);
    Api* api = api_of(api_);
    if (replay_ui_connected() && capture.empty()) {
        if (api->ShowReplayUI) (void)api->ShowReplayUI();
        return {};
    }
    // The command line is passed to qrenderdoc; a capture path opens that file.
    const std::string cmdline = capture.empty() ? std::string() : "\"" + capture + "\"";
    if (api->LaunchReplayUI(1, cmdline.empty() ? nullptr : cmdline.c_str()) == 0)
        return make_error(ErrorCode::IoError, "RenderDoc's replay UI (qrenderdoc) could not be started");
    return {};
}

void GpuCapture::set_overlay(bool visible) {
    if (!api_ || !api_of(api_)->MaskOverlayBits) return;
    if (visible) api_of(api_)->MaskOverlayBits(~0u, eRENDERDOC_Overlay_Default);
    else api_of(api_)->MaskOverlayBits(eRENDERDOC_Overlay_None, eRENDERDOC_Overlay_None);
}

} // namespace gamut::platform
