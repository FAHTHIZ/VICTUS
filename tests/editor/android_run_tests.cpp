// SPDX-License-Identifier: Apache-2.0
// Run on Android Device helpers (ADR-0980): adb output parsing, application ids, tool lookup and
// the commands of each step. GPU-free; the Studio pipeline is in studio_ux_tests.cpp.
#include "gamut/editor/android_run.hpp"

#include "doctest.h"

#include <filesystem>
#include <fstream>

using namespace gamut;
namespace android = gamut::editor::android;
namespace sfs = std::filesystem;

TEST_CASE("android run: adb devices -l lists phones with their state and model (ADR-0980)") {
    const auto devs = android::parse_devices("* daemon not running; starting now at tcp:5037\n"
                                             "* daemon started successfully\n"
                                             "List of devices attached\n"
                                             "R58M123ABC             device usb:1-1 product:beyond1 model:SM_G973F device:beyond1 transport_id:1\n"
                                             "emulator-5554          offline transport_id:2\n"
                                             "0123456789ABCDEF       unauthorized usb:1-2 transport_id:3\n"
                                             "ZY22         no permissions (user in plugdev group; are your udev rules wrong?); see [http://developer.android.com/tools/device.html] usb:1-3 transport_id:4\n"
                                             "\n");
    REQUIRE(devs.size() == 4);
    CHECK(devs[0].serial == "R58M123ABC");
    CHECK(devs[0].ready());
    CHECK(devs[0].model == "SM_G973F");
    CHECK(devs[0].advice().empty());
    CHECK(devs[1].state == "offline");
    CHECK_FALSE(devs[1].ready());
    CHECK(devs[2].state == "unauthorized");
    CHECK(devs[2].advice().find("Allow USB debugging") != std::string::npos);
    CHECK(devs[3].state == "no permissions");
    CHECK(devs[3].advice().find("udev") != std::string::npos);
    CHECK(android::parse_devices("List of devices attached\n\n").empty());
}

TEST_CASE("android run: logcat threadtime lines parse into level, tag and message (ADR-0980)") {
    auto l = android::parse_logcat("12-24 10:11:12.345  4242  4260 W Gamut   : [script] door.luau:3: nil value\r");
    REQUIRE(l);
    CHECK(l->time == "12-24 10:11:12.345");
    CHECK(l->pid == 4242);
    CHECK(l->tid == 4260);
    CHECK(l->level == android::LogLevel::Warn);
    CHECK(l->tag == "Gamut");
    CHECK(l->message == "[script] door.luau:3: nil value");
    auto e = android::parse_logcat("12-24 10:11:12.400  4242  4242 F libc    : Fatal signal 11 (SIGSEGV)");
    REQUIRE(e);
    CHECK(e->level == android::LogLevel::Fatal);
    CHECK(e->message.starts_with("Fatal signal"));
    auto empty = android::parse_logcat("12-24 10:11:12.401  4242  4242 I SDL     :");
    REQUIRE(empty);
    CHECK(empty->message.empty());
    CHECK_FALSE(android::parse_logcat("--------- beginning of main"));
    CHECK_FALSE(android::parse_logcat(""));
    CHECK_FALSE(android::parse_logcat("12-24 10:11:12.401  x  4242 I SDL     : y"));
    CHECK(std::string(android::log_level_name(android::LogLevel::Error)) == "E");
}

TEST_CASE("android run: application ids come from the project name and are checked (ADR-0980)") {
    CHECK(android::application_id_for("My Game!") == "dev.gamut.mygame");
    CHECK(android::application_id_for("3D Scene") == "dev.gamut.g3dscene");
    CHECK(android::application_id_for("") == "dev.gamut.game");
    CHECK(android::check_application_id("com.example.my_game").empty());
    CHECK(android::check_application_id(android::application_id_for("Zoo 2")).empty());
    CHECK_FALSE(android::check_application_id("mygame").empty());
    CHECK_FALSE(android::check_application_id("com..game").empty());
    CHECK_FALSE(android::check_application_id("com.3d.game").empty());
    CHECK_FALSE(android::check_application_id("com.my-game").empty());
    CHECK_FALSE(android::check_application_id("").empty());
}

TEST_CASE("android run: tools are found from ANDROID_HOME and the Gradle project, and steps use them (ADR-0980)") {
    const sfs::path root = sfs::temp_directory_path() / "gamut_android_tools";
    sfs::remove_all(root);
    sfs::create_directories(root / "sdk" / "platform-tools");
    sfs::create_directories(root / "repo" / "platforms" / "android");
    sfs::create_directories(root / "repo" / "bin");
#if defined(_WIN32)
    const char* adb_name = "adb.exe";
    const char* gradlew_name = "gradlew.bat";
#else
    const char* adb_name = "adb";
    const char* gradlew_name = "gradlew";
#endif
    std::ofstream(root / "sdk" / "platform-tools" / adb_name) << "x";
    std::ofstream(root / "repo" / "platforms" / "android" / "build.gradle") << "// gradle";
    std::ofstream(root / "repo" / "platforms" / "android" / gradlew_name) << "x";

    android::ToolSearch s;
    s.android_home = (root / "sdk").string();
    s.exe_dir = root / "repo" / "bin";
    android::Tools t = android::find_tools(s);
    CHECK(t.adb == (root / "sdk" / "platform-tools" / adb_name).string());
    CHECK(sfs::equivalent(t.android_project, root / "repo" / "platforms" / "android"));
    CHECK(t.gradle == (t.android_project / gradlew_name).string());
    CHECK(t.can_build());
    CHECK(t.problems().empty());

    // Overrides win; a project folder without Gradle files is not used.
    s.adb_override = "/opt/my/adb";
    s.android_project = root / "sdk";
    t = android::find_tools(s);
    CHECK(t.adb == "/opt/my/adb");
    CHECK(t.android_project.empty());
    android::Tools none;
    CHECK(none.problems().size() == 3);
    CHECK_FALSE(none.can_install());

    android::Tools tools;
    tools.adb = "adb";
    tools.gradle = "gradlew";
    tools.android_project = "/repo/platforms/android";
    android::RunOptions r;
    r.game_dir = "/p/.gamut/android/export";
    r.application_id = "dev.gamut.mygame";
    r.app_name = "My Game";
    r.serial = "R58M";
    const auto build = android::build_step(tools, r);
    CHECK(build.args.front() == "gradlew");
    CHECK(std::ranges::find(build.args, "assembleDebug") != build.args.end());
    CHECK(std::ranges::find(build.args, "-Pgamut.applicationId=dev.gamut.mygame") != build.args.end());
    CHECK(std::ranges::find(build.args, "-Pgamut.appName=My Game") != build.args.end());
    CHECK(std::ranges::find(build.args, "-Pgamut.game=" + r.game_dir.string()) != build.args.end());
    const auto install = android::install_step(tools, r, android::apk_path(tools.android_project));
    CHECK(install.args == std::vector<std::string>{"adb", "-s", "R58M", "install", "-r",
                                                   android::apk_path(tools.android_project).string()});
    const auto start = android::start_step(tools, r);
    CHECK(start.args.back() == "dev.gamut.mygame/dev.gamut.player.GamutActivity");
    CHECK(android::logcat_step(tools, r, 4242).args.back() == "--pid=4242");
    CHECK(android::stop_step(tools, r).args.back() == "dev.gamut.mygame");
    CHECK(android::devices_step(tools).args == std::vector<std::string>{"adb", "devices", "-l"});
    sfs::remove_all(root);
}
