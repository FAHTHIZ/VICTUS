// SPDX-License-Identifier: Apache-2.0
// Web entry point (ADR-0902). The page (shell.html) downloads game/game.vpak next to it and writes
// it into the in-memory file system at /game/game.vpak before main runs; the player then mounts it
// like an exported desktop game. The frame loop yields to the browser once per frame
// (emscripten_sleep in player::run, built with ASYNCIFY), so the page stays responsive.
#include "gamut/platform/main.hpp"

#include "gamut/core/log.hpp"
#include "gamut/player/export.hpp"
#include "gamut/player/player.hpp"

#include <emscripten.h>

#include <string>

namespace {
int fail(const std::string& message) {
    GAMUT_LOG_ERROR("web", "{}", message);
    EM_ASM({ if (typeof gamutFailed === "function") gamutFailed(UTF8ToString($0)); }, message.c_str());
    return 1;
}
} // namespace

int main(int /*argc*/, char** /*argv*/) {
    gamut::player::PlayerOptions o;
    o.project = gamut::fs::Path("/game");
    auto r = gamut::player::run(o);
    if (!r) return fail(r.error().message);
    GAMUT_LOG_INFO("web", "game ended after {} frames", r->frames);
    EM_ASM({ if (typeof gamutEnded === "function") gamutEnded(); });
    return 0;
}
