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

#include <string>

namespace {
int fail(const std::string& message) {
    GAMUT_LOG_ERROR("android", "{}", message);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Game failed to start", message.c_str(), nullptr);
    return 1;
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
    auto r = gamut::player::run(o);
    if (!r) return fail(r.error().message);
    GAMUT_LOG_INFO("android", "game ended after {} frames", r->frames);
    return 0;
}
