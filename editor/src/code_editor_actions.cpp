// SPDX-License-Identifier: Apache-2.0
// Studio's code loop (ADR-0504): New Script, Open in Code Editor (with file:line jumps from the
// Console and Problems) and Show in Folder.
#include "victus/editor/editor.hpp"

#include "victus/core/fs.hpp"
#include "victus/core/process.hpp"
#include "victus/platform/platform.hpp"
#include "victus/script/script.hpp"

#include <cctype>
#include <filesystem>
#include <format>
#include <system_error>

namespace victus::editor {

namespace sfs = std::filesystem;

namespace {
std::string file_url(const fs::Path& p) {
    std::string s = p.generic_string();
    std::string out = "file://";
    if (!s.empty() && s[0] != '/') out += '/'; // C:/... on Windows
    static constexpr char kHex[] = "0123456789ABCDEF";
    for (const unsigned char c : s) {
        if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~' || c == ':') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 15];
        }
    }
    return out;
}
} // namespace

fs::Path Editor::resolve_project_file(std::string_view file) const {
    if (file.empty()) return {};
    std::error_code ec;
    const fs::Path p{std::string(file)};
    if (p.is_absolute()) return sfs::exists(p, ec) ? p : fs::Path{};
    if (!project_) return {};
    for (const fs::Path& base : {project_->root(), project_->root() / "assets"}) {
        const fs::Path full = (base / p).lexically_normal();
        // Never leave the project through "..".
        const auto rel = full.lexically_relative(project_->root());
        if (rel.empty() || *rel.begin() == "..") continue;
        if (sfs::exists(full, ec)) return full;
    }
    return {};
}

void Editor::set_code_editor_command(std::string command) {
    if (command == code_editor_command_) return;
    code_editor_command_ = std::move(command);
    save_preferences();
}

Status Editor::open_in_code_editor(std::string_view file, int line, int column) {
    const fs::Path path = resolve_project_file(file);
    if (path.empty()) return make_error(ErrorCode::NotFound, std::format("{} is not a file in this project", file));
    const std::string project_dir = project_ ? project_->root().string() : path.parent_path().string();
    auto argv = code_editor_argv(code_editor_command_, project_dir, path.string(), line, column,
                                 [](std::string_view name) { return process::find_executable(name).ok(); });
    if (!argv) return std::move(argv).error();
    if (code_editor_launcher_) return code_editor_launcher_(*argv, path);
    if (argv->empty()) {
        // No code editor found: whatever the system opens this file type with.
        if (!platform::Platform::open_url(file_url(path)))
            return make_error(ErrorCode::NotFound, "no code editor found; set one in Edit > Preferences > Code Editor");
        return {};
    }
    process::LaunchOptions o;
    o.args = std::move(*argv);
    o.working_directory = project_dir;
    if (auto st = process::launch_detached(o); !st)
        return make_error(st.error().code, std::format("{} (check Edit > Preferences > Code Editor)", st.error().message));
    return {};
}

bool Editor::open_source_location(std::string_view message) {
    SourceLocation loc;
    if (!parse_source_location(message, loc)) return false;
    if (auto st = open_in_code_editor(loc.file, loc.line, loc.column); !st) {
        notify("Open in Code Editor: " + st.error().message, true);
        return false;
    }
    return true;
}

Status Editor::show_in_file_manager(std::string_view file) {
    fs::Path path = file.empty() && project_ ? project_->root() : resolve_project_file(file);
    if (path.empty()) return make_error(ErrorCode::NotFound, std::format("{} is not in this project", file));
    std::error_code ec;
    if (!sfs::is_directory(path, ec)) path = path.parent_path();
    if (code_editor_launcher_) return code_editor_launcher_({}, path);
    if (!platform::Platform::open_url(file_url(path)))
        return make_error(ErrorCode::IoError, "the system could not open " + path.string());
    return {};
}

Result<Uuid> Editor::create_script(std::string_view relative_path, scene::Entity attach_to) {
    if (!db_) return make_error(ErrorCode::InvalidArgument, "no project open");
    std::string rel(relative_path);
    if (rel.empty() || rel.ends_with('/')) {
        std::string folder = !rel.empty() ? rel.substr(0, rel.size() - 1) : asset_folder_.empty() ? std::string("scripts") : asset_folder_;
        if (folder.empty()) folder = "scripts";
        rel = folder + "/NewBehaviour.luau";
        for (int i = 2; sfs::exists(db_->assets_dir() / rel); ++i) rel = std::format("{}/NewBehaviour{}.luau", folder, i);
    } else if (!rel.ends_with(".luau") && !rel.ends_with(".lua")) {
        rel += ".luau";
    }
    auto clean = fs::sanitize_relative(rel);
    if (!clean) return std::move(clean).error();
    if (sfs::exists(db_->assets_dir() / *clean)) return make_error(ErrorCode::AlreadyExists, *clean + " already exists");
    std::error_code ec;
    sfs::create_directories((db_->assets_dir() / *clean).parent_path(), ec);
    const std::string text = script_template(script_class_name(fs::Path(*clean).stem().string()));
    VICTUS_TRY_STATUS(fs::write_atomic(db_->assets_dir() / *clean,
                                       std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size())));
    (void)db_->refresh();
    const assets::AssetRecord* rec = db_->find_path(*clean);
    if (!rec) return make_error(ErrorCode::IoError, "script was written but not registered: " + *clean);
    const Uuid id = rec->uuid;
    asset_focus_ = id;
    if (!attach_to.is_null() && active_scene().world().alive(attach_to)) {
        auto before = capture(active_scene(), {active_scene().uuid(attach_to)});
        auto& w = active_scene().world();
        if (!w.has<script::ScriptComponent>(attach_to)) w.add<script::ScriptComponent>(attach_to);
        w.get<script::ScriptComponent>(attach_to)->script = *clean;
        record_edit("Add new script", std::move(before));
    }
    notify("Created " + *clean);
    return id;
}

} // namespace victus::editor
