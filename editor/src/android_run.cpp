// SPDX-License-Identifier: Apache-2.0
// Run on Android Device helpers (ADR-0980).
#include "gamut/editor/android_run.hpp"

#include "gamut/core/process.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <filesystem>
#include <format>

namespace gamut::editor::android {
namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

std::string_view next_token(std::string_view& s) {
    s = trim(s);
    std::size_t n = 0;
    while (n < s.size() && !std::isspace(static_cast<unsigned char>(s[n]))) ++n;
    const std::string_view t = s.substr(0, n);
    s.remove_prefix(n);
    return t;
}

bool to_int(std::string_view s, int& out) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    return r.ec == std::errc{} && r.ptr == s.data() + s.size();
}

bool is_file(const fs::Path& p) {
    std::error_code ec;
    return std::filesystem::is_regular_file(p, ec);
}

#if defined(_WIN32)
constexpr const char* kAdbName = "adb.exe";
constexpr const char* kGradlew = "gradlew.bat";
#else
constexpr const char* kAdbName = "adb";
constexpr const char* kGradlew = "gradlew";
#endif

std::vector<std::string> adb(const Tools& t, const RunOptions& r) {
    std::vector<std::string> a{t.adb};
    if (!r.serial.empty()) {
        a.emplace_back("-s");
        a.push_back(r.serial);
    }
    return a;
}

} // namespace

std::string Device::advice() const {
    if (ready()) return {};
    if (state == "unauthorized") return "Unlock the phone and accept \"Allow USB debugging\" for this computer.";
    if (state == "offline") return "The phone is not answering: unplug it and plug it in again, or restart adb.";
    if (state.find("permission") != std::string::npos)
        return "This computer may not talk to the phone: on Linux add a udev rule for it (see docs/ANDROID.md).";
    if (state == "recovery" || state == "bootloader" || state == "sideload") return "The phone is not booted into Android.";
    return "The phone is " + state + ".";
}

std::vector<Device> parse_devices(std::string_view text) {
    std::vector<Device> out;
    while (!text.empty()) {
        const std::size_t nl = text.find('\n');
        std::string_view line = trim(text.substr(0, nl));
        text.remove_prefix(nl == std::string_view::npos ? text.size() : nl + 1);
        if (line.empty() || line.starts_with("List of devices") || line.starts_with("*") || line.starts_with("adb "))
            continue;
        std::string_view rest = line;
        Device d;
        d.serial = std::string(next_token(rest));
        // The state can be two words ("no permissions"); properties have a colon.
        std::string state;
        while (true) {
            std::string_view save = rest;
            const std::string_view tok = next_token(rest);
            if (tok.empty() || tok.find(':') != std::string_view::npos) {
                rest = save;
                break;
            }
            if (!state.empty()) state += ' ';
            state += tok;
            if (state == "device" || state == "offline" || state == "unauthorized" || state == "recovery" ||
                state == "bootloader" || state == "sideload" || state == "authorizing" || state == "connecting")
                break;
            if (state.starts_with("no permissions")) {
                // "no permissions (user in plugdev group; ...)" : drop the explanation.
                const std::size_t paren = rest.find(')');
                if (trim(rest).starts_with("(") && paren != std::string_view::npos) rest.remove_prefix(paren + 1);
                break;
            }
        }
        d.state = state;
        while (!rest.empty()) {
            const std::string_view tok = next_token(rest);
            if (tok.starts_with("model:")) d.model = std::string(tok.substr(6));
            if (tok.empty()) break;
        }
        if (!d.serial.empty() && !d.state.empty()) out.push_back(std::move(d));
    }
    return out;
}

const char* log_level_name(LogLevel level) noexcept {
    switch (level) {
    case LogLevel::Verbose: return "V";
    case LogLevel::Debug: return "D";
    case LogLevel::Info: return "I";
    case LogLevel::Warn: return "W";
    case LogLevel::Error: return "E";
    case LogLevel::Fatal: return "F";
    }
    return "?";
}

std::optional<LogLine> parse_logcat(std::string_view line) {
    // "12-24 10:11:12.345  1234  1250 I Gamut   : message"
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.remove_suffix(1);
    std::string_view rest = line;
    const std::string_view date = next_token(rest);
    const std::string_view time = next_token(rest);
    if (date.size() != 5 || date[2] != '-' || time.size() < 8 || time[2] != ':') return std::nullopt;
    LogLine out;
    out.time = std::string(date) + " " + std::string(time);
    if (!to_int(next_token(rest), out.pid) || !to_int(next_token(rest), out.tid)) return std::nullopt;
    const std::string_view lvl = next_token(rest);
    if (lvl.size() != 1) return std::nullopt;
    switch (lvl[0]) {
    case 'V': out.level = LogLevel::Verbose; break;
    case 'D': out.level = LogLevel::Debug; break;
    case 'I': out.level = LogLevel::Info; break;
    case 'W': out.level = LogLevel::Warn; break;
    case 'E': out.level = LogLevel::Error; break;
    case 'F':
    case 'A': out.level = LogLevel::Fatal; break;
    default: return std::nullopt;
    }
    // The tag runs to the first ": " (tags may contain spaces in theory, never ": ").
    rest = trim(rest);
    const std::size_t colon = rest.find(": ");
    if (colon == std::string_view::npos) {
        if (!rest.ends_with(":")) return std::nullopt;
        out.tag = std::string(trim(rest.substr(0, rest.size() - 1)));
        return out;
    }
    out.tag = std::string(trim(rest.substr(0, colon)));
    out.message = std::string(rest.substr(colon + 2));
    return out;
}

std::string application_id_for(std::string_view project_name) {
    std::string seg;
    for (const char c : project_name) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isalnum(u)) seg += static_cast<char>(std::tolower(u));
    }
    if (seg.empty()) seg = "game";
    if (!std::isalpha(static_cast<unsigned char>(seg.front()))) seg = "g" + seg;
    return "dev.gamut." + seg;
}

std::string check_application_id(std::string_view id) {
    if (id.empty()) return "the application id is empty";
    if (id.size() > 255) return "the application id is longer than 255 characters";
    int segments = 0;
    std::size_t start = 0;
    while (start <= id.size()) {
        const std::size_t dot = std::min(id.find('.', start), id.size());
        const std::string_view seg = id.substr(start, dot - start);
        if (seg.empty()) return "the application id has an empty part (two dots, or a dot at an end)";
        if (!std::isalpha(static_cast<unsigned char>(seg.front())))
            return std::format("'{}' must start with a letter", seg);
        for (const char c : seg)
            if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_'))
                return std::format("'{}' may only use letters, digits and _", seg);
        ++segments;
        start = dot + 1;
    }
    if (segments < 2) return "the application id needs at least two parts, like com.example.mygame";
    return {};
}

std::vector<std::string> Tools::problems() const {
    std::vector<std::string> out;
    if (adb.empty())
        out.emplace_back("adb was not found: install Android SDK Platform-Tools and set ANDROID_HOME, or choose adb below.");
    if (android_project.empty())
        out.emplace_back("The Android project (platforms/android) is not part of this copy of Gamut: build Studio from source, "
                         "or set GAMUT_ANDROID_PROJECT.");
    if (gradle.empty())
        out.emplace_back("Gradle was not found: install Gradle 9 (with JDK 17+, the Android SDK and NDK; docs/ANDROID.md).");
    return out;
}

Tools find_tools(const ToolSearch& s) {
    Tools t;
    if (!s.adb_override.empty()) {
        t.adb = s.adb_override;
    } else {
        for (const std::string& home : {s.android_home, s.android_sdk_root}) {
            if (home.empty()) continue;
            const fs::Path p = fs::Path(home) / "platform-tools" / kAdbName;
            if (is_file(p)) {
                t.adb = p.string();
                break;
            }
        }
        if (t.adb.empty())
            if (auto found = process::find_executable("adb")) t.adb = *found;
    }
    t.android_project = s.android_project;
    if (t.android_project.empty() && !s.exe_dir.empty()) {
        for (const fs::Path& c : {s.exe_dir / ".." / "platforms" / "android", s.exe_dir / ".." / ".." / ".." / "platforms" / "android"}) {
            if (is_file(c / "settings.gradle") || is_file(c / "build.gradle")) {
                t.android_project = std::filesystem::weakly_canonical(c);
                break;
            }
        }
    }
    if (!t.android_project.empty() && !is_file(t.android_project / "build.gradle") && !is_file(t.android_project / "settings.gradle"))
        t.android_project.clear();
    if (!s.gradle_override.empty()) {
        t.gradle = s.gradle_override;
    } else if (!t.android_project.empty() && is_file(t.android_project / kGradlew)) {
        t.gradle = (t.android_project / kGradlew).string();
    } else if (auto found = process::find_executable("gradle")) {
        t.gradle = *found;
    }
    return t;
}

fs::Path apk_path(const fs::Path& android_project) {
    return android_project / "app" / "build" / "outputs" / "apk" / "debug" / "app-debug.apk";
}

Step build_step(const Tools& t, const RunOptions& r) {
    Step s{"Building the APK (the first build compiles the engine for Android and takes a while)", {t.gradle}};
    s.args.insert(s.args.end(), {"-p", t.android_project.string(), "assembleDebug", "--console=plain",
                                 "-Pgamut.game=" + r.game_dir.string(), "-Pgamut.applicationId=" + r.application_id,
                                 "-Pgamut.appName=" + r.app_name});
    if (!r.orientation.empty()) s.args.push_back("-Pgamut.orientation=" + r.orientation);
    return s;
}

Step install_step(const Tools& t, const RunOptions& r, const fs::Path& apk) {
    Step s{"Installing on the phone", adb(t, r)};
    s.args.insert(s.args.end(), {"install", "-r", apk.string()});
    return s;
}

Step start_step(const Tools& t, const RunOptions& r) {
    Step s{"Starting the game", adb(t, r)};
    // -S stops a running copy first, so the new install starts fresh; -W waits until it is up.
    s.args.insert(s.args.end(), {"shell", "am", "start", "-S", "-W", "-n", r.application_id + "/" + std::string(kActivity)});
    return s;
}

Step stop_step(const Tools& t, const RunOptions& r) {
    Step s{"Stopping the game", adb(t, r)};
    s.args.insert(s.args.end(), {"shell", "am", "force-stop", r.application_id});
    return s;
}

Step pid_step(const Tools& t, const RunOptions& r) {
    Step s{"Finding the game's process", adb(t, r)};
    s.args.insert(s.args.end(), {"shell", "pidof", "-s", r.application_id});
    return s;
}

Step logcat_step(const Tools& t, const RunOptions& r, int pid) {
    Step s{"Device log", adb(t, r)};
    s.args.insert(s.args.end(), {"logcat", "-v", "threadtime", std::format("--pid={}", pid)});
    return s;
}

Step devices_step(const Tools& t) { return Step{"Listing devices", {t.adb, "devices", "-l"}}; }

} // namespace gamut::editor::android
