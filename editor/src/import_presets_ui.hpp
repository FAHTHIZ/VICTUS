// SPDX-License-Identifier: Apache-2.0
// Studio widgets for import presets and folder import defaults (ADR-0605).
#pragma once
#include "gamut/core/fs.hpp"
#include "gamut/core/json.hpp"

#include <string>
#include <string_view>

namespace gamut::editor::import_presets_ui {

// A "Preset" combo that applies a saved preset to `settings` (the keys it holds are set over
// them) and a "Save as Preset" name field. Returns true when `settings` changed. `message`
// receives a status line (prefixed with "!" for errors).
bool preset_row(const fs::Path& project_root, std::string_view importer, json::Value& settings, std::string& message);

// Menu items for a folder's context menu: Textures / Models default preset submenus. Returns
// the importer whose default changed ("" when none did).
std::string folder_defaults_menu(const fs::Path& project_root, const std::string& folder, std::string& message);

} // namespace gamut::editor::import_presets_ui
