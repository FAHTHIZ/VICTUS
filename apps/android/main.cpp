// SPDX-License-Identifier: Apache-2.0
// Android entry point. SDLActivity loads libSDL3.so and this libmain.so, then calls SDL_main on its
// own thread. The exported game ships inside the APK as assets/game.vpak; it is installed to the
// app's internal storage (packs are opened by path) and run fullscreen with the mobile quality tier.
#include "gamut/platform/main.hpp"

#include "gamut/core/log.hpp"
#include "gamut/platform/platform.hpp"
#include "gamut/player/export.hpp"
#include "gamut/player/mobile.hpp"
#include "gamut/player/player.hpp"

#include <SDL3/SDL.h>

#include <charconv>
#include <cstdint>
#include <format>
#include <string>

namespace {
int fail(const std::string& message) {
    GAMUT_LOG_ERROR("android", "{}", message);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Game failed to start", message.c_str(), nullptr);
    return 1;
}

// Benchmark APKs carry assets/gamut_benchmark.txt with a frame count (ADR-0972); 0 = a normal game.
std::uint64_t benchmark_frames() {
    std::size_t size = 0;
    void* data = SDL_LoadFile("gamut_benchmark.txt", &size);
    if (!data) return 0;
    std::uint64_t frames = 0;
    const auto* text = static_cast<const char*>(data);
    (void)std::from_chars(text, text + size, frames);
    SDL_free(data);
    return std::min<std::uint64_t>(frames, 100000);
}
} // namespace

int main(int /*argc*/, char** /*argv*/) {
    const std::string data = gamut::platform::Platform::user_data_dir("Gamut", "game");
    if (data.empty()) return fail("no writable app storage");
    auto installed = gamut::player::install_bundled_pack(std::string(gamut::player::kPackFile),
                                                          gamut::fs::Path(data) / "game");
    if (!installed) return fail(installed.error().message);
    gamut::player::PlayerOptions o;
    o.project = installed->game_dir;
    o.fullscreen = true;
    const std::uint64_t bench = benchmark_frames();
    if (bench > 0) {
        // Fixed frame count with the device-classified tier; the profile JSON stays in app storage.
        o.max_frames = bench;
        o.quality = "auto";
        o.profile = gamut::fs::Path(data) / "benchmark.json";
    }
    auto r = gamut::player::run(o);
    if (!r) return fail(r.error().message);
    GAMUT_LOG_INFO("android", "game ended after {} frames", r->frames);
    if (bench > 0) {
        const auto& p = r->profile;
        std::string text = std::format("{} frames in {:.1f} s ({:.1f} fps)\nCPU frame: mean {:.2f} ms, p50 {:.2f}, p95 {:.2f}, "
                                       "p99 {:.2f}, max {:.2f}\n",
                                       r->frames, r->seconds, r->seconds > 0 ? static_cast<double>(r->frames) / r->seconds : 0.0,
                                       p.mean_ms, p.p50_ms, p.p95_ms, p.p99_ms, p.max_ms);
        if (p.gpu_frames > 0) text += std::format("GPU frame: mean {:.2f} ms, p95 {:.2f}, max {:.2f}\n", p.gpu_mean_ms, p.gpu_p95_ms, p.gpu_max_ms);
        else text += "GPU frame: no timestamps on this device\n";
        text += std::format("Backend {} | quality {} | HDR {}\n{}", r->backend, r->quality, r->hdr_format, r->device_class);
        GAMUT_LOG_INFO("android", "benchmark: {}", text);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Gamut benchmark (take a screenshot)", text.c_str(), nullptr);
    }
    return 0;
}
