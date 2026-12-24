// SPDX-License-Identifier: Apache-2.0
// Android Device window (ADR-0980, audit P2 one-click device run and D3 device log): export an
// Android pack, build the debug APK with Gradle, install it with adb, start it and stream its
// logcat. Each step is a ChildProcess read without blocking once per frame.
#include "gamut/editor/editor.hpp"
#include "widgets.hpp"

#include "gamut/core/fs.hpp"
#include "gamut/core/json.hpp"
#include "gamut/core/log.hpp"
#include "gamut/core/process.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>

namespace gamut::editor {

namespace tk = ui::tokens;
namespace sfs = std::filesystem;
using Phase = Editor::AndroidPhase;

struct Editor::AndroidRunState {
    std::vector<android::Device> devices;
    std::string serial;
    std::string application_id, app_name; // empty: from the project name
    std::string loaded_for;               // project root the settings were read for
    Phase phase{Phase::Idle};
    std::string error;
    std::vector<std::string> output;
    std::vector<android::LogLine> log;
    std::unique_ptr<process::ChildProcess> child;
    std::string child_text; // everything a short step printed (pidof, am start)
    android::RunOptions run;
    android::Tools tools;
    int pid{0};
    int attach_tries{0};
    double next_attach{0};
    bool show_all_tags{true};
    int min_level{static_cast<int>(android::LogLevel::Verbose)};
    std::string filter;
    bool follow{true};
    std::string saved_target; // export_target_ during our export
};

namespace {
constexpr std::size_t kMaxOutput = 4000;
constexpr std::size_t kMaxLog = 20000;

double now_seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

template <typename T>
void cap(std::vector<T>& v, std::size_t n) {
    if (v.size() > n) v.erase(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() - n * 3 / 4));
}

ImVec4 level_colour(android::LogLevel l) {
    switch (l) {
    case android::LogLevel::Warn: return tk::kWarning;
    case android::LogLevel::Error:
    case android::LogLevel::Fatal: return tk::kDanger;
    case android::LogLevel::Verbose:
    case android::LogLevel::Debug: return tk::kTextMuted;
    default: return tk::kText;
    }
}
} // namespace

const char* Editor::android_phase_name(AndroidPhase phase) noexcept {
    switch (phase) {
    case Phase::Idle: return "idle";
    case Phase::Exporting: return "exporting the Android pack";
    case Phase::Building: return "building the APK";
    case Phase::Installing: return "installing";
    case Phase::Starting: return "starting the game";
    case Phase::Attaching: return "waiting for the game's process";
    case Phase::Running: return "running";
    case Phase::Failed: return "failed";
    }
    return "";
}

Editor::AndroidRunState& Editor::android_state() const {
    if (!android_) android_ = std::make_shared<AndroidRunState>();
    AndroidRunState& st = *android_;
    const std::string root = project_ ? project_->root().string() : std::string();
    if (st.loaded_for != root) {
        st.loaded_for = root;
        st.application_id.clear();
        st.app_name.clear();
        if (project_) {
            if (auto text = fs::read_text(project_->root() / ".gamut" / "android_run.json", 1u << 20)) {
                if (auto doc = json::parse(*text); doc && doc->is_object()) {
                    st.application_id = (*doc)["application_id"].as_string_or("");
                    st.app_name = (*doc)["app_name"].as_string_or("");
                    if (st.serial.empty()) st.serial = (*doc)["device"].as_string_or("");
                }
            }
        }
    }
    return st;
}

android::Tools Editor::android_tools() const {
    android::ToolSearch s;
    s.adb_override = android_adb_override_;
    s.gradle_override = android_gradle_override_;
    s.android_project = options_.android_project;
    if (s.android_project.empty())
        if (const char* env = std::getenv("GAMUT_ANDROID_PROJECT"); env && *env) s.android_project = env;
    if (const char* env = std::getenv("ANDROID_HOME")) s.android_home = env;
    if (const char* env = std::getenv("ANDROID_SDK_ROOT")) s.android_sdk_root = env;
    s.exe_dir = fs::executable_dir();
    return android::find_tools(s);
}

Status Editor::refresh_android_devices() {
    AndroidRunState& st = android_state();
    const android::Tools tools = android_tools();
    if (!tools.can_install()) return make_error(ErrorCode::NotFound, tools.problems().front());
    process::LaunchOptions lo;
    lo.args = android::devices_step(tools).args;
    lo.stderr_to_stdout = true;
    auto child = process::ChildProcess::spawn(lo);
    if (!child) return make_error(ErrorCode::IoError, "cannot run adb: " + child.error().message);
    auto text = (*child)->read_to_end(5000);
    if (!text) return text.error();
    if (!text->has_value()) {
        (*child)->kill();
        return make_error(ErrorCode::IoError, "adb did not answer within 5 seconds");
    }
    (void)(*child)->wait(2000);
    st.devices = android::parse_devices(**text);
    const bool known = std::ranges::any_of(st.devices, [&](const android::Device& d) { return d.serial == st.serial; });
    if (!known) {
        st.serial.clear();
        for (const android::Device& d : st.devices)
            if (d.ready()) {
                st.serial = d.serial;
                break;
            }
    }
    return {};
}

const std::vector<android::Device>& Editor::android_devices() const { return android_state().devices; }
const std::string& Editor::android_device() const { return android_state().serial; }
void Editor::set_android_device(std::string serial) { android_state().serial = std::move(serial); }

std::string Editor::android_application_id() const {
    const AndroidRunState& st = android_state();
    if (!st.application_id.empty()) return st.application_id;
    return android::application_id_for(project_ ? project_->settings().name : std::string("game"));
}

Status Editor::set_android_application_id(std::string id) {
    if (!project_) return make_error(ErrorCode::InvalidArgument, "no project open");
    if (const std::string why = android::check_application_id(id); !why.empty()) return make_error(ErrorCode::InvalidArgument, why);
    AndroidRunState& st = android_state();
    st.application_id = std::move(id);
    json::Value doc = json::Value::object();
    doc.set("application_id", st.application_id);
    if (!st.app_name.empty()) doc.set("app_name", st.app_name);
    if (!st.serial.empty()) doc.set("device", st.serial);
    std::error_code ec;
    sfs::create_directories(project_->root() / ".gamut", ec);
    return fs::write_text_atomic(project_->root() / ".gamut" / "android_run.json", json::stringify(doc));
}

void Editor::set_android_tool_overrides(std::string adb, std::string gradle) {
    android_adb_override_ = std::move(adb);
    android_gradle_override_ = std::move(gradle);
    save_preferences();
}

Editor::AndroidPhase Editor::android_phase() const { return android_state().phase; }
bool Editor::android_busy() const {
    const Phase p = android_state().phase;
    return p != Phase::Idle && p != Phase::Failed && p != Phase::Running;
}
const std::string& Editor::android_error() const { return android_state().error; }
const std::vector<std::string>& Editor::android_output() const { return android_state().output; }
const std::vector<android::LogLine>& Editor::android_log() const { return android_state().log; }
void Editor::clear_android_log() { android_state().log.clear(); }

Status Editor::run_on_android(bool rebuild) {
    if (!project_) return make_error(ErrorCode::InvalidArgument, "open a project first");
    AndroidRunState& st = android_state();
    if (android_busy()) return make_error(ErrorCode::InvalidArgument, "a device run is already in progress");
    st.tools = android_tools();
    if (rebuild ? !st.tools.can_build() : !st.tools.can_install()) return make_error(ErrorCode::NotFound, st.tools.problems().front());
    if (st.serial.empty()) (void)refresh_android_devices();
    const auto dev = std::ranges::find_if(st.devices, [&](const android::Device& d) { return d.serial == st.serial; });
    if (st.serial.empty() || dev == st.devices.end())
        return make_error(ErrorCode::NotFound, "no phone found: connect one with USB debugging turned on, then press Refresh");
    if (!dev->ready()) return make_error(ErrorCode::Unsupported, dev->advice());
    const std::string id = android_application_id();
    if (const std::string why = android::check_application_id(id); !why.empty()) return make_error(ErrorCode::InvalidArgument, why);
    stop_android_run(false);
    st.error.clear();
    st.output.clear();
    st.log.clear();
    st.run = {};
    // Beside the project, like the Export dialog's "<project> Export": exports may not live inside
    // the project folder because the next export would pack them.
    {
        const fs::Path root = project_->root().lexically_normal();
        const fs::Path base = root.has_filename() ? root : root.parent_path();
        st.run.game_dir = base.parent_path() / (base.filename().string() + " Android");
    }
    st.run.application_id = id;
    st.run.app_name = st.app_name.empty() ? project_->settings().name : st.app_name;
    st.run.serial = st.serial;
    st.pid = 0;
    if (!rebuild) {
        std::error_code ec;
        if (!sfs::is_regular_file(android::apk_path(st.tools.android_project), ec))
            return make_error(ErrorCode::NotFound, "no APK built yet: use Build and Run first");
        st.phase = Phase::Installing;
        st.output.push_back("> " + android::install_step(st.tools, st.run, android::apk_path(st.tools.android_project)).label);
        return {};
    }
    st.saved_target = export_target_;
    export_target_ = "android";
    auto started = start_export(st.run.game_dir, player::executable_base_name(project_->settings().name));
    export_target_ = st.saved_target;
    if (!started) return started;
    st.phase = Phase::Exporting;
    st.output.push_back("> Exporting the game for Android (ASTC textures)");
    GAMUT_LOG_INFO("editor", "Run on Android: {} on {}", id, st.serial);
    return {};
}

void Editor::stop_android_run(bool stop_app) {
    if (!android_) return;
    AndroidRunState& st = *android_;
    if (st.child) {
        st.child->kill();
        (void)st.child->wait(1000);
        st.child.reset();
    }
    if (stop_app && !st.run.application_id.empty() && st.tools.can_install()) {
        process::LaunchOptions lo;
        lo.args = android::stop_step(st.tools, st.run).args;
        lo.discard_stderr = true;
        if (auto c = process::ChildProcess::spawn(lo)) (void)(*c)->wait(3000);
    }
    if (st.phase != Phase::Failed) st.phase = Phase::Idle;
}

void Editor::poll_android_run() {
    if (!android_) return;
    AndroidRunState& st = *android_;
    if (st.phase == Phase::Idle || st.phase == Phase::Failed) return;
    const auto fail = [&](std::string why) {
        st.error = std::move(why);
        st.output.push_back("! " + st.error);
        st.phase = Phase::Failed;
        if (st.child) {
            st.child->kill();
            st.child.reset();
        }
        notify("Run on Android: " + st.error, true);
    };
    const auto launch = [&](const android::Step& step) {
        process::LaunchOptions lo;
        lo.args = step.args;
        lo.stderr_to_stdout = true;
        lo.max_line_bytes = 1u << 20;
        auto c = process::ChildProcess::spawn(lo);
        if (!c) {
            fail(std::format("cannot run {}: {}", step.args.front(), c.error().message));
            return false;
        }
        st.child = std::move(c).value();
        st.child_text.clear();
        st.output.push_back("> " + step.label);
        return true;
    };
    // Reads what the running step printed; returns its exit code once it is done.
    const auto pump = [&]() -> std::optional<int> {
        for (int i = 0; i < 400; ++i) {
            auto line = st.child->read_line(0);
            if (!line) break; // end of output (the error carries a last partial line)
            if (!line->has_value()) return std::nullopt;
            if (st.phase == Phase::Running) {
                if (auto l = android::parse_logcat(**line)) {
                    if (l->tag == android::kEngineTag && l->level >= android::LogLevel::Warn)
                        GAMUT_LOG_WARN("device", "{}", l->message);
                    st.log.push_back(std::move(*l));
                }
            } else {
                st.output.push_back(**line);
                st.child_text += **line + "\n";
            }
        }
        if (st.child->running()) return std::nullopt;
        return st.child->exit_code().value_or(-1);
    };

    switch (st.phase) {
    case Phase::Exporting: {
        poll_export();
        if (exporting()) return;
        if (!export_error_.empty() || !export_report_) {
            fail("export failed: " + (export_error_.empty() ? std::string("no report") : export_error_));
            return;
        }
        st.output.push_back(std::format("  {} files, {:.1f} MB pack", export_report_->files,
                                        static_cast<double>(export_report_->pack_bytes) / (1024.0 * 1024.0)));
        st.phase = Phase::Building;
        (void)launch(android::build_step(st.tools, st.run));
        return;
    }
    case Phase::Building:
    case Phase::Installing:
    case Phase::Starting: {
        if (!st.child) {
            const android::Step step = st.phase == Phase::Installing
                                           ? android::install_step(st.tools, st.run, android::apk_path(st.tools.android_project))
                                           : android::start_step(st.tools, st.run);
            st.output.pop_back(); // the label pushed by run_on_android(false); launch() repeats it
            (void)launch(step);
            return;
        }
        const auto code = pump();
        if (!code) return;
        st.child.reset();
        if (st.phase == Phase::Building) {
            std::error_code ec;
            if (*code != 0 || !sfs::is_regular_file(android::apk_path(st.tools.android_project), ec)) {
                fail(std::format("Gradle failed (exit {}); the last lines above say why", *code));
                return;
            }
            st.phase = Phase::Installing;
            (void)launch(android::install_step(st.tools, st.run, android::apk_path(st.tools.android_project)));
        } else if (st.phase == Phase::Installing) {
            // adb install prints "Success" or "Failure [INSTALL_FAILED_...]" and may exit 0 on failure.
            if (*code != 0 || st.child_text.find("Success") == std::string::npos) {
                const std::size_t f = st.child_text.find("Failure");
                fail(f != std::string::npos ? "install " + st.child_text.substr(f, st.child_text.find('\n', f) - f)
                                            : std::format("adb install failed (exit {})", *code));
                return;
            }
            st.phase = Phase::Starting;
            (void)launch(android::start_step(st.tools, st.run));
        } else {
            if (*code != 0 || st.child_text.find("Error") != std::string::npos) {
                fail("the game did not start: " + (st.child_text.empty() ? std::format("exit {}", *code) : st.child_text));
                return;
            }
            st.phase = Phase::Attaching;
            st.attach_tries = 0;
            st.next_attach = 0;
        }
        return;
    }
    case Phase::Attaching: {
        if (!st.child) {
            if (now_seconds() < st.next_attach) return;
            if (!launch(android::pid_step(st.tools, st.run))) return;
            st.output.pop_back(); // quiet retries
            return;
        }
        const auto code = pump();
        if (!code) return;
        st.child.reset();
        int pid = 0;
        try {
            pid = std::stoi(st.child_text);
        } catch (...) {
            pid = 0;
        }
        while (!st.output.empty() && st.output.back() + "\n" == st.child_text) st.output.pop_back();
        if (pid <= 0) {
            if (++st.attach_tries >= 20) {
                fail("the game started but its process is gone: it probably crashed at startup (see the log with "
                     "adb logcat -s Gamut)");
                return;
            }
            st.next_attach = now_seconds() + 0.25;
            return;
        }
        st.pid = pid;
        st.phase = Phase::Running;
        if (launch(android::logcat_step(st.tools, st.run, pid)))
            notify(std::format("{} is running on the phone", st.run.app_name));
        return;
    }
    case Phase::Running: {
        if (!st.child) return;
        const auto code = pump();
        cap(st.log, kMaxLog);
        if (!code) return;
        st.child.reset();
        st.output.push_back("  the game's process ended");
        st.phase = Phase::Idle;
        return;
    }
    default:
        return;
    }
}

void Editor::draw_android_device() {
    poll_android_run();
    {
        AndroidRunState& st = android_state();
        cap(st.output, kMaxOutput);
    }
    if (!show_android_device_) return;
    ImGui::SetNextWindowSize(ImVec2(640, 520), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title(Panel::AndroidDevice), &show_android_device_)) {
        ImGui::End();
        return;
    }
    AndroidRunState& st = android_state();
    const android::Tools tools = android_tools();
    ImGui::PushTextWrapPos(0);
    for (const std::string& p : tools.problems()) ImGui::TextColored(tk::kWarning, "%s", p.c_str());
    ImGui::PopTextWrapPos();

    // Device picker.
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Phone");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 18);
    std::string current = st.serial.empty() ? std::string("(none)") : st.serial;
    for (const android::Device& d : st.devices)
        if (d.serial == st.serial && !d.model.empty()) current = d.model + "  " + d.serial;
    if (ImGui::BeginCombo("##device", current.c_str())) {
        for (const android::Device& d : st.devices) {
            const std::string label = (d.model.empty() ? d.serial : d.model + "  " + d.serial) + (d.ready() ? "" : "  (" + d.state + ")");
            if (ImGui::Selectable(label.c_str(), d.serial == st.serial)) st.serial = d.serial;
            if (!d.ready()) kit::tooltip(d.advice().c_str());
        }
        if (st.devices.empty()) ImGui::TextDisabled("No phones: press Refresh");
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!tools.can_install());
    if (ImGui::Button("Refresh"))
        if (auto r = refresh_android_devices(); !r) notify("adb: " + r.error().message, true);
    ImGui::EndDisabled();
    kit::tooltip("List phones connected over USB (or adb connect) with USB debugging on");
    for (const android::Device& d : st.devices)
        if (d.serial == st.serial && !d.ready()) ImGui::TextColored(tk::kWarning, "%s", d.advice().c_str());

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("App id");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 18);
    std::string id = android_application_id();
    ImGui::BeginDisabled(!project_);
    if (ImGui::InputText("##appid", &id, ImGuiInputTextFlags_EnterReturnsTrue) || (ImGui::IsItemDeactivatedAfterEdit()))
        if (auto r = set_android_application_id(id); !r) notify(r.error().message, true);
    ImGui::EndDisabled();
    kit::tooltip("Android package name of the game, e.g. com.yourname.mygame. Games with different ids install side by side.");

    const bool busy = android_busy();
    ImGui::BeginDisabled(busy || !tools.can_build() || !project_);
    if (kit::icon_text_button("Build and Run", kit::Icon::Play, true))
        if (auto r = run_on_android(true); !r) notify("Run on Android: " + r.error().message, true);
    ImGui::EndDisabled();
    kit::tooltip("Export the game for phones, build the APK with Gradle, install it and start it. The first build compiles the "
                 "engine for Android (tens of minutes); later builds only repackage.");
    ImGui::SameLine();
    ImGui::BeginDisabled(busy || !tools.can_install() || !project_);
    if (ImGui::Button("Install and Run Last Build"))
        if (auto r = run_on_android(false); !r) notify("Run on Android: " + r.error().message, true);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(st.phase == Phase::Idle || st.phase == Phase::Failed);
    if (ImGui::Button("Stop")) stop_android_run(true);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextColored(st.phase == Phase::Failed ? tk::kDanger : tk::kTextMuted, "%s", android_phase_name(st.phase));

    if (ImGui::BeginTabBar("##androidtabs")) {
        if (ImGui::BeginTabItem("Device Log")) {
            ImGui::Checkbox("Engine only", &st.show_all_tags);
            kit::tooltip("Only lines the engine and your scripts log (tag Gamut); off shows everything the game's process logs");
            ImGui::SameLine();
            static constexpr const char* kLevels[] = {"Verbose", "Debug", "Info", "Warning", "Error", "Fatal"};
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
            ImGui::Combo("##lvl", &st.min_level, kLevels, 6);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
            ImGui::InputTextWithHint("##filter", "Filter", &st.filter);
            ImGui::SameLine();
            ImGui::Checkbox("Follow", &st.follow);
            ImGui::SameLine();
            if (ImGui::Button("Clear")) st.log.clear();
            if (ImGui::BeginChild("##log", ImVec2(0, 0), ImGuiChildFlags_Borders)) {
                for (const android::LogLine& l : st.log) {
                    if (st.show_all_tags && l.tag != android::kEngineTag) continue;
                    if (static_cast<int>(l.level) < st.min_level) continue;
                    if (!st.filter.empty() && l.message.find(st.filter) == std::string::npos && l.tag.find(st.filter) == std::string::npos)
                        continue;
                    ImGui::TextColored(level_colour(l.level), "%s %s %s: %s", l.time.c_str() + std::min<std::size_t>(6, l.time.size()),
                                       android::log_level_name(l.level), l.tag.c_str(), l.message.c_str());
                }
                if (st.follow && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4) ImGui::SetScrollHereY(1.0f);
                if (st.log.empty())
                    ImGui::TextDisabled(st.phase == Phase::Running ? "Waiting for the game to log..." : "Build and Run to see the game's log here.");
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Build Output")) {
            if (ImGui::BeginChild("##out", ImVec2(0, 0), ImGuiChildFlags_Borders)) {
                for (const std::string& line : st.output) {
                    const ImVec4 c = line.starts_with("!") ? tk::kDanger : line.starts_with(">") ? tk::kAccent : tk::kTextMuted;
                    ImGui::TextColored(c, "%s", line.c_str());
                }
                if (busy) ImGui::SetScrollHereY(1.0f);
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

} // namespace gamut::editor
