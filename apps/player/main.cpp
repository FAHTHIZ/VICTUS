// SPDX-License-Identifier: Apache-2.0
// Standalone game player shipped with exported games. Runs the project in the folder given on
// the command line, or the `game/` folder next to the executable when none is given.
#include "gamut/core/cli.hpp"
#include "gamut/core/crash.hpp"
#include "gamut/core/fs.hpp"
#include "gamut/platform/platform.hpp"
#include "gamut/player/bundle.hpp"
#include "gamut/player/player.hpp"

#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

int main(int argc, char** argv) {
    gamut::platform::Platform::attach_parent_console(); // GUI subsystem on Windows (ADR-0433)
    gamut::cli::Parser p("gamut_player", "Gamut game player");
    p.positional("project", "project folder (default: <executable dir>/game)")
        .option("frames", "exit after N frames", "0")
        .option("screenshot", "write the last frame to this PNG")
        .option("quality", "rendering quality: low, medium, high or ultra (default: project setting)")
        .option("locale", "start in this language, e.g. fr or pt-BR; qps-ploc = pseudo-localized text (default: the game's)")
        .flag("fullscreen", "run fullscreen")
        .option("connect", "join a multiplayer server at host[:port]")
        .flag("host", "host a multiplayer session and play in it (listen server)")
        .option("port", "UDP port to host on", "27960")
        .option("max-clients", "players who may join a hosted session", "8")
        .option("key", "host secret key file, created if missing (default: <project>/.gamut/server.key)")
        .option("name", "player name shown to others when connected", "player")
        .option("server-key", "refuse servers whose public key differs")
        .option("password", "password of a protected server (or of the hosted session)")
        .flag("insecure", "no encryption: join a server started with --insecure, or host one")
        .option("profile-port", "stream live frame reports to Studio's Profiler on this UDP port (Studio's default is 27961), 0 = off", "0")
        .option("profile-password", "require this password from profilers and encrypt the link (or set GAMUT_PROFILE_PASSWORD)")
        .option("device-recoveries", "GPU device losses to recover from before giving up", "3")
        .option("saves", "save games folder (default: the per-user Gamut saves folder)")
        .flag("console", "allow the developer console (backquote key) even if the game turned it off")
        .flag("no-console", "never open the developer console");
    // "+set name value" console variable overrides (ADR-0513) are taken out before parsing.
    std::vector<std::string> cvar_args;
    std::vector<char*> args;
    for (int i = 0; i < argc; ++i) {
        if (std::string_view(argv[i]) == "+set" && i + 2 < argc) {
            cvar_args.insert(cvar_args.end(), {argv[i], argv[i + 1], argv[i + 2]});
            i += 2;
            continue;
        }
        args.push_back(argv[i]);
    }
    argc = static_cast<int>(args.size());
    argv = args.data();
    if (auto st = p.parse(argc, argv); !st) return std::fprintf(stderr, "%s\n%s", st.error().message.c_str(), p.help().c_str()), 2;
    if (p.help_requested()) {
        std::fputs(p.help().c_str(), stdout);
        std::fputs("\nConsole variables:\n  +set <name> <value>  e.g. +set r.quality low, +set r.render_scale 0.75, +set game.time_scale 0.5\n", stdout);
        return 0;
    }
    // Crash reports and a session log in the per-user diagnostics folder (ADR-0072).
    gamut::crash::Options crash_options;
    crash_options.app = "gamut_player";
    auto crash_session = gamut::crash::Session::start(crash_options);
    if (!crash_session) std::fprintf(stderr, "gamut_player: warning: crash reporting is off: %s\n", crash_session.error().message.c_str());
    gamut::player::PlayerOptions o;
    o.project = p.get("project");
    if (o.project.empty()) {
        // The executable's real location (argv[0] is unreliable when started from PATH or a
        // symlink); inside a macOS bundle the game is in Contents/Resources (ADR-0437).
        gamut::fs::Path dir = gamut::fs::executable_dir();
        if (dir.empty()) {
            std::error_code ec;
            const auto exe = std::filesystem::canonical(argc > 0 ? argv[0] : ".", ec);
            dir = ec ? std::filesystem::current_path() : exe.parent_path();
        }
        o.project = gamut::player::default_game_folder(dir);
    }
    o.max_frames = static_cast<std::uint64_t>(p.get_number("frames", 0));
    o.screenshot = p.get("screenshot");
    o.fullscreen = p.has("fullscreen");
    o.quality = p.get("quality");
    o.locale = p.get("locale");
    o.profile_port = static_cast<std::uint16_t>(p.get_number("profile-port", 0));
    if (p.has("profile-password")) o.profile_password = p.get("profile-password");
    o.connect = p.get("connect");
    o.player_name = p.get("name");
    o.server_key = p.get("server-key");
    o.net_password = p.get("password");
    o.insecure = p.has("insecure");
    o.host = p.has("host");
    o.host_port = static_cast<std::uint16_t>(p.get_number("port", 27960));
    o.max_clients = static_cast<std::uint16_t>(p.get_number("max-clients", 8));
    o.host_key = p.get("key");
    o.saves = p.get("saves");
    o.cvar_args = std::move(cvar_args);
    if (p.has("console")) o.console = true;
    if (p.has("no-console")) o.console = false;
    o.device_recoveries = static_cast<std::uint32_t>(p.get_number("device-recoveries", 3));
    auto r = gamut::player::run(o);
    if (!r) {
        std::fprintf(stderr, "gamut_player: %s\n", r.error().message.c_str());
        // Exported games usually have no console: show fatal device errors in a dialog too.
        if (r.error().code == gamut::ErrorCode::DeviceError) (void)gamut::platform::Platform::show_error_box("Gamut", r.error().message);
        return r.error().code == gamut::ErrorCode::DeviceError ? 3 : 1;
    }
    if (r->device_recoveries) std::fprintf(stderr, "gamut_player: GPU device recreated after %u device loss(es)\n", r->device_recoveries);
    return 0;
}
