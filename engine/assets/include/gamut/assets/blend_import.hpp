// SPDX-License-Identifier: Apache-2.0
// Blender (.blend) import (ADR-1157). The .blend format is Blender's in-memory data dumped to
// disk and changes with every release, so Gamut does not parse it: it runs the user's Blender in
// the background to export the file as a binary glTF, then imports that like any .glb, the way
// Godot's Blender importer does. Blender 3.0 or newer is needed; it is found from
// set_blender_path(), the GAMUT_BLENDER environment variable, PATH and the usual install folders.
// Nothing of Blender is linked or shipped: it is a separate program the user installs.
#pragma once
#include "gamut/assets/importers.hpp"
#include "gamut/core/fs.hpp"
#include "gamut/core/result.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gamut::assets {

struct BlenderInfo {
    std::string path;    // executable
    std::string version; // "4.2.1"
    int major{0}, minor{0};
};

// What the Blender glTF exporter is asked to include.
struct BlendExportOptions {
    bool apply_modifiers{true};
    bool animations{true};
    bool cameras{true};
    bool lights{true};
    bool custom_properties{true}; // glTF extras
    bool visible_only{false};     // skip objects hidden in the viewport
    int timeout_seconds{600};
};

// Process-wide Blender executable chosen by the user (Studio Preferences, the CLI's --blender).
// Empty: search. Thread-safe.
void set_blender_path(std::string path);
[[nodiscard]] std::string blender_path();

// "Blender 4.2.1 LTS\n..." -> {4, 2, "4.2.1"}. Fails on anything else.
[[nodiscard]] Result<BlenderInfo> parse_blender_version(std::string_view version_output);
// Runs `<path> --version` and checks the version (3.0+).
[[nodiscard]] Result<BlenderInfo> probe_blender(const std::string& path);
// The configured path, then GAMUT_BLENDER, `blender` on PATH and the platform's install folders;
// the first that answers --version with Blender 3.0 or newer. NotFound says where to set it.
[[nodiscard]] Result<BlenderInfo> find_blender();

// True for an uncompressed ("BLENDER") or zstd-compressed (Blender 3.0+) .blend header.
[[nodiscard]] bool looks_like_blend(std::span<const std::uint8_t> head) noexcept;

// The Python run inside Blender and the full argument list (args[0] is the executable).
// Exposed for tests; the script reads the output path and a JSON object of exporter options
// after "--".
[[nodiscard]] std::string blend_export_script();
[[nodiscard]] std::vector<std::string> blend_export_args(const BlenderInfo& blender, const fs::Path& blend,
                                                         const fs::Path& out_glb, const BlendExportOptions& options);

// Converts `blend` to a .glb at `out_glb` with Blender. The error carries Blender's last lines.
[[nodiscard]] Status convert_blend_to_glb(const BlenderInfo& blender, const fs::Path& blend, const fs::Path& out_glb,
                                          const BlendExportOptions& options = {});

// Finds Blender, converts and imports the result with import_gltf_memory (the .glb is
// self-contained: images are packed by the exporter). The temporary .glb is deleted.
[[nodiscard]] Result<CookedModel> import_blend(const fs::Path& path, const ModelImportSettings& settings,
                                               ImportResult* result = nullptr, const BlendExportOptions& options = {});

} // namespace gamut::assets
