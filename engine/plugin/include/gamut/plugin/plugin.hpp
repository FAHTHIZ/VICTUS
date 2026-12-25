// SPDX-License-Identifier: Apache-2.0
#pragma once
// Native plugin host: manifest parsing, dependency resolution, versioned C ABI loading and the
// plugin lifecycle (ADR-0078, docs/PLUGINS.md). Plugin authors include only gamut_plugin.h.
#include "gamut/core/fs.hpp"
#include "gamut/core/result.hpp"
#include "gamut/gameplay/gameplay.hpp"
#include "gamut/plugin/gamut_plugin.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace gamut::plugin {

inline constexpr std::string_view kManifestExtension = ".vplugin";
inline constexpr std::string_view kDefaultEntry = "gamut_plugin_entry";

struct Version {
    std::uint32_t major{0}, minor{0}, patch{0};
    friend constexpr auto operator<=>(const Version&, const Version&) = default;
};
// "1", "1.2" or "1.2.3" (missing parts are 0; pre-release/build suffixes are rejected).
[[nodiscard]] Result<Version> parse_version(std::string_view text);
[[nodiscard]] std::string to_string(const Version& v);

// True when a plugin requiring `required` (manifest "api") runs on a host offering `host`.
[[nodiscard]] constexpr bool api_compatible(Version required, Version host) noexcept {
    return required.major == host.major && required.minor <= host.minor;
}
[[nodiscard]] constexpr Version host_api_version() noexcept {
    return {GAMUT_PLUGIN_API_MAJOR, GAMUT_PLUGIN_API_MINOR, 0};
}

struct Dependency {
    std::string name;
    Version min_version; // the dependency's own "version" must be >= this
};

struct Manifest {
    std::string name;    // [a-z0-9_]+, unique per project; also the directory name
    Version version;
    Version api;         // minimum host plugin API (major must match)
    std::string description;
    std::string entry{kDefaultEntry};
    // Library per platform key ("linux", "windows", "macos", "android"), relative to `dir`.
    std::map<std::string, std::string> libraries;
    std::vector<Dependency> dependencies;
    std::vector<std::string> targets{"player", "editor"}; // hosts that load it
    bool enabled{true};
    fs::Path dir;           // directory holding the manifest
    fs::Path manifest_path; // the .vplugin file
};

// Platform key of the running host ("linux", "windows", "macos", "android").
[[nodiscard]] std::string_view platform_key() noexcept;

// Parses and validates a manifest. `dir` anchors library paths, which must stay inside it.
[[nodiscard]] Result<Manifest> parse_manifest(std::string_view json_text, const fs::Path& dir);
[[nodiscard]] Result<Manifest> read_manifest(const fs::Path& manifest_path);

struct DiscoveryIssue {
    fs::Path path;
    std::string message;
};
// Reads every `<plugins_dir>/<dir>/*.vplugin` (sorted). Invalid manifests become issues.
[[nodiscard]] std::vector<Manifest> discover(const fs::Path& plugins_dir, std::vector<DiscoveryIssue>* issues = nullptr);

struct ResolveResult {
    std::vector<std::size_t> order; // indices into the input, dependencies first
    // name -> reason for each plugin that cannot load (missing/too-old dependency, cycle,
    // duplicate name, incompatible API, dependent of an unloadable plugin).
    std::map<std::string, std::string> rejected;
};
// Topological order (ties broken by name) over enabled manifests compatible with `host_api`.
// Disabled manifests are ignored and do not satisfy dependencies.
[[nodiscard]] ResolveResult resolve(const std::vector<Manifest>& manifests, Version host_api = host_api_version());

enum class State : std::uint8_t {
    Disabled, // manifest disabled or not for this host target
    Rejected, // failed resolution (dependencies, API, duplicate)
    Failed,   // library, entry or init failed
    Skipped,  // a dependency failed to load
    Loaded,   // init succeeded; systems and functions are live
    Unloaded, // shut down
};
[[nodiscard]] std::string_view to_string(State s) noexcept;

struct PluginStatus {
    std::string name;
    Version version;
    State state{State::Disabled};
    std::string error;
    fs::Path library; // resolved library path (empty when none for this platform)
    std::vector<std::string> systems;   // registered system names
    std::vector<std::string> functions; // registered function names
    std::vector<std::string> commands;  // registered Studio command ids (editor target)
};

// gamut.editor.2 registrations (ADR-0966).
struct PanelInfo {
    std::string id;     // "<plugin>.<name>"
    std::string title;  // window title
    std::string plugin;
};
struct ComponentTypeInfo {
    std::string component;     // the component's name in scene files
    std::string label;         // shown in Add Component
    std::string plugin;
    std::string defaults_json; // a JSON object
};
// Receives gizmo lines: world-space endpoints and an RGBA colour (0..1).
using LineSink = std::function<void(const float a[3], const float b[3], const float rgba[4])>;
// Receives gizmo handles (ADR-1071): the plugin component the gizmo drew for, the key holding
// the point (entity-local [x, y, z]) and an RGBA colour.
using HandleSink = std::function<void(std::string_view component, std::string_view key, const float rgba[4])>;

struct HostOptions {
    std::string target{"player"}; // matched against Manifest::targets
    // Further interfaces the host serves by name (Studio: "gamut.ui.1"). Editor hosts only;
    // return nullptr for names it does not know.
    std::function<const void*(std::string_view name)> extra_interface;
    // Receives gamut.editor.1 notify() calls (plugin name, message, is_error). Editor hosts only.
    std::function<void(std::string_view plugin, std::string_view message, bool error)> notify;
    // When set, each library is copied to a uniquely named file in this directory and loaded
    // from there (ADR-0707), so the original can be rebuilt while the plugin is loaded (Windows
    // locks loaded DLLs; rewriting a mapped .so in place crashes) and a reload always maps the
    // new build. Copies are deleted when the plugin unloads. `PluginStatus::library` keeps the
    // original path.
    fs::Path shadow_dir;
};

// Notices edits to a plugins directory for automatic hot reload (ADR-0707): the set of
// manifests and, for each, its manifest file and this platform's library (path, size and
// modification time). changed() reports a change once it has been stable for `settle` seconds,
// so a linker still writing the library is not caught half-way.
class PluginWatcher {
public:
    explicit PluginWatcher(fs::Path plugins_dir, double settle_seconds = 0.5);
    // Call periodically with a monotonic clock in seconds. True once per settled change.
    [[nodiscard]] bool changed(double now_seconds);
    // Takes the current state as the baseline (after a reload the caller did itself).
    void reset();
    [[nodiscard]] const fs::Path& dir() const noexcept { return dir_; }

private:
    [[nodiscard]] std::string fingerprint() const;
    fs::Path dir_;
    double settle_{0.5};
    std::string baseline_;
    std::string pending_;
    double pending_since_{0};
    double last_scan_{-1e9};
};

// A Studio command registered through gamut.editor.1 (editor target only).
struct Command {
    std::string id;     // "<plugin>.<name>"
    std::string label;  // shown in menus
    std::string plugin; // owner
};

// Creates `<plugins_dir>/<name>/` with a manifest, a C template (a system, a function and a Studio
// command), a CMake file, the SDK header and a .gitignore. Fails when the name is invalid or the
// folder exists. Used by `gamut plugins --new` and the Studio's Plugins panel.
Status scaffold(const fs::Path& plugins_dir, std::string_view name);
// Rewrites the manifest's "enabled" field, keeping every other field as it was.
Status set_enabled(const fs::Path& manifest_path, bool enabled);

class PluginManager {
public:
    explicit PluginManager(HostOptions options = {});
    ~PluginManager();
    PluginManager(const PluginManager&) = delete;
    PluginManager& operator=(const PluginManager&) = delete;

    // Discovers, resolves, loads and initializes every plugin under `plugins_dir`. Per-plugin
    // failures are recorded in statuses() and logged; they never fail the call. A missing
    // directory is fine (no plugins). Can be called once per manager.
    void load_directory(const fs::Path& plugins_dir);
    // Same, for manifests already in memory (tests, editor previews).
    void load(std::vector<Manifest> manifests);

    // Adds every registered plugin system to `sim` as "plugin.<plugin>.<name>".
    void attach(gameplay::Simulation& sim);

    // Calls a registered function ("<plugin>.<name>") with JSON arguments; returns its JSON result.
    [[nodiscard]] Result<std::string> call(std::string_view full_name, std::string_view args_json);
    [[nodiscard]] bool has_function(std::string_view full_name) const;
    [[nodiscard]] std::vector<std::string> function_names() const;

    // Studio commands of loaded plugins, in registration order.
    [[nodiscard]] std::vector<Command> commands() const;
    // Runs a command on `scene`. Errors name the command and carry the plugin's reason.
    Status run_command(std::string_view id, scene::Scene& scene);

    // ---- Studio extensions (gamut.editor.2, ADR-0966); only loaded plugins count ----
    [[nodiscard]] std::vector<PanelInfo> panels() const;
    // Calls the panel's draw callback with a read-only scene; false when the id is unknown.
    bool draw_panel(std::string_view id, GamutUi* ui, scene::Scene& scene);
    [[nodiscard]] std::vector<ComponentTypeInfo> component_types() const;
    [[nodiscard]] bool has_inspector(std::string_view component) const;
    // Calls every inspector registered for `component`; false when there is none.
    bool draw_inspector(std::string_view component, GamutUi* ui, scene::Scene& scene, scene::Entity e);
    // Calls the gizmos of each plugin component `e` has; returns how many ran.
    std::size_t draw_gizmos(scene::Scene& scene, scene::Entity e, const LineSink& sink, const HandleSink& handles = {});
    // Commands plugins asked to run (request_command), oldest first; clears the list.
    [[nodiscard]] std::vector<std::string> take_requested_commands();

    // Shuts loaded plugins down in reverse init order and unloads their libraries. Idempotent;
    // also run by the destructor.
    void shutdown();

    [[nodiscard]] const std::vector<PluginStatus>& statuses() const noexcept;
    [[nodiscard]] const PluginStatus* status(std::string_view name) const noexcept;
    [[nodiscard]] std::size_t loaded_count() const noexcept;

    struct Impl;

private:
    std::unique_ptr<Impl> impl_;
};

} // namespace gamut::plugin
