// SPDX-License-Identifier: Apache-2.0
#include "gamut/assets/import_presets.hpp"

#include "gamut/assets/importers.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <format>

namespace gamut::assets {
namespace {

constexpr int kVersion = 1;

fs::Path presets_dir(const fs::Path& root) { return root / std::string(kImportPresetsDir); }

fs::Path folder_file(const fs::Path& root, std::string_view folder) {
    fs::Path p = root / "assets";
    if (!folder.empty()) p /= fs::Path(std::string(folder));
    return p / std::string(kFolderDefaultsFile);
}

bool known_importer(std::string_view importer) { return importer == "texture" || importer == "gltf"; }

bool safe_folder(std::string_view folder) {
    if (folder.empty()) return true;
    if (folder.front() == '/' || folder.find('\\') != std::string_view::npos || folder.find(':') != std::string_view::npos)
        return false;
    std::size_t start = 0;
    while (start <= folder.size()) {
        const std::size_t end = std::min(folder.find('/', start), folder.size());
        const std::string_view part = folder.substr(start, end - start);
        if (part.empty() || part == "." || part == "..") return false;
        start = end + 1;
    }
    return true;
}

std::optional<ImportPreset> parse_preset(const json::Value& doc) {
    if (!doc.is_object() || doc["version"].as_int(0) < 1) return std::nullopt;
    ImportPreset p;
    p.name = doc["name"].as_string_or("");
    p.importer = doc["importer"].as_string_or("");
    if (!validate_import_preset_name(p.name) || !known_importer(p.importer)) return std::nullopt;
    p.settings = doc["settings"].is_object() ? doc["settings"] : json::Value::object();
    return p;
}

} // namespace

Result<void> validate_import_preset_name(std::string_view name) {
    const bool ok = !name.empty() && name.size() <= 64 && name.front() != ' ' && name.back() != ' ' &&
                    std::ranges::all_of(name, [](char c) {
                        return std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '-' || c == '_';
                    });
    if (!ok) return make_error(ErrorCode::InvalidArgument, "preset names are 1 to 64 letters, digits, spaces, - or _");
    return {};
}

std::string import_preset_slug(std::string_view name) {
    std::string s;
    for (const char c : name) {
        const auto u = static_cast<unsigned char>(c);
        s += std::isalnum(u) ? static_cast<char>(std::tolower(u)) : (c == '-' ? '-' : '_');
    }
    return s;
}

json::Value importer_default_settings(std::string_view importer) {
    if (importer == "texture") return TextureImportSettings{}.to_json();
    if (importer == "gltf") return ModelImportSettings{}.to_json();
    return json::Value::object();
}

json::Value settings_diff(std::string_view importer, const json::Value& settings) {
    json::Value out = json::Value::object();
    if (!settings.is_object()) return out;
    const json::Value defaults = importer_default_settings(importer);
    for (const auto& [key, value] : settings.as_object()) {
        // Per-file settings name clips, joints and files of one model: never part of a preset.
        if (importer == "gltf" && (key == "clips" || key == "skeleton_migrations" || key == "correctives")) continue;
        const json::Value* d = defaults.find(key);
        if (!d || !(*d == value)) out.set(key, value);
    }
    return out;
}

json::Value merge_settings(json::Value base, const json::Value& overlay) {
    if (!base.is_object()) base = json::Value::object();
    if (overlay.is_object())
        for (const auto& [key, value] : overlay.as_object()) base.set(key, value);
    return base;
}

std::vector<ImportPreset> list_import_presets(const fs::Path& root, std::string_view importer, std::vector<std::string>* problems) {
    std::vector<ImportPreset> out;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(presets_dir(root), ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        if (it->path().extension() != ".json") continue;
        auto text = fs::read_text(it->path(), 1u << 20);
        auto doc = text ? json::parse(*text) : Result<json::Value>(std::move(text).error());
        auto p = doc ? parse_preset(*doc) : std::nullopt;
        if (!p) {
            if (problems) problems->push_back(std::format("{}: not an import preset", it->path().filename().string()));
            continue;
        }
        if (importer.empty() || p->importer == importer) out.push_back(std::move(*p));
    }
    std::ranges::sort(out, {}, &ImportPreset::name);
    return out;
}

std::optional<ImportPreset> find_import_preset(const fs::Path& root, std::string_view name) {
    if (!validate_import_preset_name(name)) return std::nullopt;
    auto text = fs::read_text(presets_dir(root) / (import_preset_slug(name) + ".json"), 1u << 20);
    if (!text) return std::nullopt;
    auto doc = json::parse(*text);
    if (!doc) return std::nullopt;
    auto p = parse_preset(*doc);
    if (!p || p->name != name) return std::nullopt;
    return p;
}

Status save_import_preset(const fs::Path& root, ImportPreset preset) {
    GAMUT_TRY_STATUS(validate_import_preset_name(preset.name));
    if (!known_importer(preset.importer))
        return make_error(ErrorCode::InvalidArgument, std::format("presets are for texture or gltf imports, not '{}'", preset.importer));
    const fs::Path file = presets_dir(root) / (import_preset_slug(preset.name) + ".json");
    std::error_code ec;
    if (std::filesystem::exists(file, ec)) {
        auto text = fs::read_text(file, 1u << 20);
        auto doc = text ? json::parse(*text) : Result<json::Value>(std::move(text).error());
        auto old = doc ? parse_preset(*doc) : std::nullopt;
        if (old && old->importer != preset.importer)
            return make_error(ErrorCode::AlreadyExists, std::format("a {} preset is already called '{}'", old->importer == "gltf" ? "model" : "texture",
                                                                    old->name));
        if (old && old->name != preset.name)
            return make_error(ErrorCode::AlreadyExists, std::format("'{}' uses the same file name; pick another name", old->name));
    }
    std::filesystem::create_directories(presets_dir(root), ec);
    if (ec) return make_error(ErrorCode::IoError, "cannot create " + presets_dir(root).string());
    json::Value doc = json::Value::object();
    doc.set("version", kVersion);
    doc.set("name", preset.name);
    doc.set("importer", preset.importer);
    doc.set("settings", settings_diff(preset.importer, preset.settings));
    return fs::write_text_atomic(file, json::stringify(doc, true) + "\n");
}

Status delete_import_preset(const fs::Path& root, std::string_view name) {
    GAMUT_TRY_STATUS(validate_import_preset_name(name));
    if (!find_import_preset(root, name)) return make_error(ErrorCode::NotFound, std::format("no import preset '{}'", name));
    std::error_code ec;
    std::filesystem::remove(presets_dir(root) / (import_preset_slug(name) + ".json"), ec);
    if (ec) return make_error(ErrorCode::IoError, ec.message());
    return {};
}

json::Value folder_import_defaults(const fs::Path& root, std::string_view folder) {
    if (!safe_folder(folder)) return json::Value::object();
    auto text = fs::read_text(folder_file(root, folder), 1u << 16);
    if (!text) return json::Value::object();
    auto doc = json::parse(*text);
    if (!doc || !doc->is_object() || !(*doc)["presets"].is_object()) return json::Value::object();
    json::Value out = json::Value::object();
    for (const auto& [importer, name] : (*doc)["presets"].as_object())
        if (known_importer(importer) && name.is_string() && validate_import_preset_name(name.as_string())) out.set(importer, name);
    return out;
}

Status set_folder_import_default(const fs::Path& root, std::string_view folder, std::string_view importer, std::string_view preset) {
    if (!safe_folder(folder)) return make_error(ErrorCode::InvalidArgument, std::format("not a folder inside assets/: '{}'", folder));
    if (!known_importer(importer)) return make_error(ErrorCode::InvalidArgument, std::format("unknown importer '{}'", importer));
    if (!preset.empty()) GAMUT_TRY_STATUS(validate_import_preset_name(preset));
    const fs::Path file = folder_file(root, folder);
    std::error_code ec;
    if (!std::filesystem::is_directory(file.parent_path(), ec))
        return make_error(ErrorCode::NotFound, std::format("no folder assets/{}", folder));
    json::Value presets = folder_import_defaults(root, folder);
    json::Value next = json::Value::object();
    for (const auto& [k, v] : presets.as_object())
        if (k != importer) next.set(k, v);
    if (!preset.empty()) next.set(importer, std::string(preset));
    if (next.size() == 0) {
        std::filesystem::remove(file, ec);
        return {};
    }
    json::Value doc = json::Value::object();
    doc.set("version", kVersion);
    doc.set("presets", std::move(next));
    return fs::write_text_atomic(file, json::stringify(doc, true) + "\n");
}

std::optional<FolderDefault> folder_default_for(const fs::Path& root, std::string_view asset_path, std::string_view importer) {
    std::string folder(asset_path);
    for (;;) {
        const std::size_t slash = folder.rfind('/');
        folder = slash == std::string::npos ? std::string() : folder.substr(0, slash);
        const json::Value d = folder_import_defaults(root, folder);
        if (const json::Value* name = d.find(importer); name && name->is_string()) return FolderDefault{name->as_string(), folder};
        if (folder.empty()) return std::nullopt;
    }
}

json::Value settings_with_folder_default(const fs::Path& root, std::string_view asset_path, std::string_view importer, json::Value base) {
    const auto d = folder_default_for(root, asset_path, importer);
    if (!d) return base;
    const auto preset = find_import_preset(root, d->preset);
    if (!preset || preset->importer != importer) return base;
    return merge_settings(std::move(base), preset->settings);
}

} // namespace gamut::assets
