// SPDX-License-Identifier: Apache-2.0
// Import presets and per-folder import defaults (ADR-0605).
//
//   <project>/import_presets/<slug>.json    {"version": 1, "name": "Pixel Art", "importer": "texture",
//                                            "settings": {"nearest": true, "mipmaps": false}}
//   <project>/assets/<folder>/.importdefaults.json
//                                           {"version": 1, "presets": {"texture": "Pixel Art"}}
//
// A preset holds only the settings that differ from the importer's defaults, so applying it
// changes just those (a Pixel Art preset does not turn a normal map's linear colour into sRGB).
// A new asset takes the preset named by the nearest folder (its own, then each parent up to
// assets/) that has one for its importer; assets that already have a .meta are never changed
// unless the preset is applied to them explicitly.
#pragma once
#include "gamut/core/fs.hpp"
#include "gamut/core/json.hpp"
#include "gamut/core/result.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gamut::assets {

inline constexpr std::string_view kImportPresetsDir = "import_presets";
inline constexpr std::string_view kFolderDefaultsFile = ".importdefaults.json";

struct ImportPreset {
    std::string name;     // 1 to 64 characters: letters, digits, space, - and _
    std::string importer; // "texture" or "gltf"
    json::Value settings = json::Value::object();
};

[[nodiscard]] Result<void> validate_import_preset_name(std::string_view name);
// "Pixel Art" -> "pixel_art"; the preset's file stem.
[[nodiscard]] std::string import_preset_slug(std::string_view name);
// The importer's default settings (TextureImportSettings{} / ModelImportSettings{}), or an empty
// object for importers without settings.
[[nodiscard]] json::Value importer_default_settings(std::string_view importer);
// The keys of `settings` whose values differ from the importer's defaults. Model settings that
// belong to one file (clips, skeleton_migrations, correctives) are left out.
[[nodiscard]] json::Value settings_diff(std::string_view importer, const json::Value& settings);
// `base` with every key of `overlay` set over it (one level; both must be objects).
[[nodiscard]] json::Value merge_settings(json::Value base, const json::Value& overlay);

// Presets in <project>/import_presets, sorted by name; `importer` filters when not empty. Files
// that do not parse are skipped (their names go to `problems` when given).
[[nodiscard]] std::vector<ImportPreset> list_import_presets(const fs::Path& project_root, std::string_view importer = {},
                                                            std::vector<std::string>* problems = nullptr);
[[nodiscard]] std::optional<ImportPreset> find_import_preset(const fs::Path& project_root, std::string_view name);
// Writes the preset, keeping only the settings that differ from the defaults. Replaces a
// preset with the same name (another importer's preset with that name is an error).
[[nodiscard]] Status save_import_preset(const fs::Path& project_root, ImportPreset preset);
[[nodiscard]] Status delete_import_preset(const fs::Path& project_root, std::string_view name);

// Folder defaults. `folder` is relative to assets/ with forward slashes ("" for assets/ itself).
[[nodiscard]] json::Value folder_import_defaults(const fs::Path& project_root, std::string_view folder);
// Sets (or with an empty `preset` clears) the folder's default preset for `importer`. The
// file is removed when it no longer names any preset.
[[nodiscard]] Status set_folder_import_default(const fs::Path& project_root, std::string_view folder, std::string_view importer,
                                               std::string_view preset);

struct FolderDefault {
    std::string preset;
    std::string folder; // where it was set ("" = assets/)
};
// The preset a new asset at `asset_path` (relative to assets/) gets for `importer`.
[[nodiscard]] std::optional<FolderDefault> folder_default_for(const fs::Path& project_root, std::string_view asset_path,
                                                              std::string_view importer);
// `base` settings for a new asset with its folder's default preset applied (unchanged when
// there is none or the preset is missing or for another importer).
[[nodiscard]] json::Value settings_with_folder_default(const fs::Path& project_root, std::string_view asset_path,
                                                       std::string_view importer, json::Value base);

} // namespace gamut::assets
