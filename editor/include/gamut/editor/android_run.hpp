// SPDX-License-Identifier: Apache-2.0
// Run on Android Device (ADR-0980, audit P2 and D3): the pieces of Studio's one-click
// export -> APK -> install -> start -> device log pipeline that do not need a window. Studio
// drives them in editor/src/android_run_panel.cpp; tests drive them with stand-in tools.
#pragma once
#include "gamut/core/fs.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gamut::editor::android {

// The activity every Gamut APK starts (platforms/android/app/src/main/AndroidManifest.xml).
inline constexpr std::string_view kActivity = "dev.gamut.player.GamutActivity";
// Tag of engine log lines on Android (engine/core/src/log.cpp).
inline constexpr std::string_view kEngineTag = "Gamut";

struct Device {
    std::string serial;
    std::string state; // "device", "unauthorized", "offline", "no permissions", ...
    std::string model; // "Pixel_7" from `adb devices -l`, empty when unknown
    [[nodiscard]] bool ready() const noexcept { return state == "device"; }
    // What the user can do when the device is not ready.
    [[nodiscard]] std::string advice() const;
};
// Parses `adb devices -l` (the header, daemon start messages and blank lines are skipped).
[[nodiscard]] std::vector<Device> parse_devices(std::string_view text);

enum class LogLevel : std::uint8_t { Verbose, Debug, Info, Warn, Error, Fatal };
[[nodiscard]] const char* log_level_name(LogLevel level) noexcept;
struct LogLine {
    std::string time; // "12-24 10:11:12.345"
    int pid{0};
    int tid{0};
    LogLevel level{LogLevel::Info};
    std::string tag;
    std::string message;
};
// Parses one `adb logcat -v threadtime` line; nullopt for "--------- beginning of main" and
// other non-entries.
[[nodiscard]] std::optional<LogLine> parse_logcat(std::string_view line);

// "My Game!" -> "dev.gamut.mygame": a valid Android application id from a project name
// (lowercase letters, digits and '_', each segment starting with a letter).
[[nodiscard]] std::string application_id_for(std::string_view project_name);
// Empty when `id` is a valid application id, otherwise what is wrong with it.
[[nodiscard]] std::string check_application_id(std::string_view id);

struct Tools {
    std::string adb;            // full path or a name found on PATH; empty when missing
    std::string gradle;         // gradlew in the Android project, or gradle on PATH
    fs::Path android_project;   // platforms/android of this Gamut
    [[nodiscard]] bool can_install() const noexcept { return !adb.empty(); }
    [[nodiscard]] bool can_build() const noexcept { return !adb.empty() && !gradle.empty() && !android_project.empty(); }
    // Every missing piece, as a sentence each.
    [[nodiscard]] std::vector<std::string> problems() const;
};
struct ToolSearch {
    std::string adb_override;     // preference; wins when set
    std::string gradle_override;
    fs::Path android_project;     // EditorOptions::android_project, else searched
    std::string android_home;     // $ANDROID_HOME
    std::string android_sdk_root; // $ANDROID_SDK_ROOT
    fs::Path exe_dir;             // Studio's bin folder: ../platforms/android is tried
};
[[nodiscard]] Tools find_tools(const ToolSearch& search);

struct RunOptions {
    fs::Path game_dir;       // exported pack folder (contains game/game.vpak)
    std::string application_id;
    std::string app_name;
    std::string serial;      // target device
    std::string orientation; // empty: the Gradle default (sensorLandscape)
};
struct Step {
    std::string label;             // "Building the APK"
    std::vector<std::string> args; // program first
};
// The debug APK Gradle writes.
[[nodiscard]] fs::Path apk_path(const fs::Path& android_project);
[[nodiscard]] Step build_step(const Tools& tools, const RunOptions& run);
[[nodiscard]] Step install_step(const Tools& tools, const RunOptions& run, const fs::Path& apk);
[[nodiscard]] Step start_step(const Tools& tools, const RunOptions& run);
[[nodiscard]] Step stop_step(const Tools& tools, const RunOptions& run);
[[nodiscard]] Step pid_step(const Tools& tools, const RunOptions& run);
[[nodiscard]] Step logcat_step(const Tools& tools, const RunOptions& run, int pid);
[[nodiscard]] Step devices_step(const Tools& tools);

} // namespace gamut::editor::android
