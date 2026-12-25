// SPDX-License-Identifier: Apache-2.0
// Blender (.blend) import through a background Blender (ADR-1157).
#include "gamut/assets/blend_import.hpp"

#include "gamut/core/json.hpp"
#include "gamut/core/process.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <algorithm>
#include <mutex>

namespace gamut::assets {
namespace {

std::mutex g_path_mutex;
std::string g_path;

constexpr int kMinMajor = 3;
constexpr std::size_t kKeepLines = 12; // of Blender's output, for error messages

std::string trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) s.remove_suffix(1);
    return std::string(s);
}

std::vector<std::string> install_candidates() {
#if defined(_WIN32)
    std::vector<std::string> out;
    // Blender's installer puts each version in its own folder.
    for (const char* base : {"C:\\Program Files\\Blender Foundation", "C:\\Program Files (x86)\\Blender Foundation"}) {
        std::error_code ec;
        std::vector<std::filesystem::path> dirs;
        for (const auto& e : std::filesystem::directory_iterator(base, ec))
            if (e.is_directory(ec)) dirs.push_back(e.path());
        std::sort(dirs.rbegin(), dirs.rend()); // newest version first
        for (const auto& d : dirs) out.push_back((d / "blender.exe").string());
    }
    return out;
#elif defined(__APPLE__)
    return {"/Applications/Blender.app/Contents/MacOS/Blender", "/opt/homebrew/bin/blender", "/usr/local/bin/blender"};
#else
    return {"/usr/bin/blender", "/usr/local/bin/blender", "/opt/blender/blender", "/snap/bin/blender"};
#endif
}

} // namespace

void set_blender_path(std::string path) {
    std::lock_guard lock(g_path_mutex);
    g_path = std::move(path);
}

std::string blender_path() {
    std::lock_guard lock(g_path_mutex);
    return g_path;
}

Result<BlenderInfo> parse_blender_version(std::string_view out) {
    const auto at = out.find("Blender ");
    if (at == std::string_view::npos) return make_error(ErrorCode::InvalidArgument, "not Blender: --version printed no \"Blender <version>\"");
    std::string_view v = out.substr(at + 8);
    std::size_t n = 0;
    while (n < v.size() && ((v[n] >= '0' && v[n] <= '9') || v[n] == '.')) ++n;
    v = v.substr(0, n);
    BlenderInfo info;
    info.version = std::string(v);
    const auto dot = v.find('.');
    if (v.empty() || dot == 0 || dot == std::string_view::npos)
        return make_error(ErrorCode::InvalidArgument, std::format("cannot read the Blender version from \"{}\"", trim(out.substr(at, 40))));
    const auto num = [](std::string_view s) {
        int x = 0;
        for (const char c : s) {
            if (c < '0' || c > '9') break;
            x = x * 10 + (c - '0');
            if (x > 100000) break;
        }
        return x;
    };
    info.major = num(v.substr(0, dot));
    info.minor = num(v.substr(dot + 1));
    return info;
}

Result<BlenderInfo> probe_blender(const std::string& path) {
    process::LaunchOptions lo;
    lo.args = {path, "--version"};
    lo.stderr_to_stdout = true;
    lo.max_line_bytes = 1u << 20;
    auto child = process::ChildProcess::spawn(lo);
    if (!child) return make_error(ErrorCode::NotFound, std::format("cannot run {}: {}", path, child.error().message));
    auto out = (*child)->read_to_end(30000);
    if (!out) return std::move(out).error();
    if (!*out) {
        (*child)->kill();
        return make_error(ErrorCode::LimitExceeded, std::format("{} --version did not finish in 30 s", path));
    }
    (void)(*child)->wait(5000);
    auto info = parse_blender_version(**out);
    if (!info) return make_error(info.error().code, std::format("{}: {}", path, info.error().message));
    if (info->major < kMinMajor)
        return make_error(ErrorCode::Unsupported, std::format("{} is Blender {}; .blend import needs Blender 3.0 or newer", path, info->version));
    info->path = path;
    return info;
}

Result<BlenderInfo> find_blender() {
    std::vector<std::string> tried;
    std::string first_error;
    const auto attempt = [&](const std::string& p) -> std::optional<BlenderInfo> {
        if (p.empty()) return std::nullopt;
        for (const auto& t : tried)
            if (t == p) return std::nullopt;
        tried.push_back(p);
        auto info = probe_blender(p);
        if (info) return *info;
        if (first_error.empty()) first_error = info.error().message;
        return std::nullopt;
    };
    // An explicit choice is final: a wrong path should be reported, not silently replaced.
    if (const std::string configured = blender_path(); !configured.empty()) {
        if (auto info = attempt(configured)) return *info;
        return make_error(ErrorCode::NotFound, std::format("the Blender set in Preferences does not work: {}", first_error));
    }
    if (const char* env = std::getenv("GAMUT_BLENDER"); env && *env) {
        if (auto info = attempt(env)) return *info;
        return make_error(ErrorCode::NotFound, std::format("GAMUT_BLENDER does not point at a working Blender: {}", first_error));
    }
    if (auto on_path = process::find_executable("blender"))
        if (auto info = attempt(*on_path)) return *info;
    for (const auto& p : install_candidates()) {
        std::error_code ec;
        if (std::filesystem::exists(p, ec))
            if (auto info = attempt(p)) return *info;
    }
    return make_error(ErrorCode::NotFound,
                      std::format("Blender 3.0 or newer was not found{}{}. Install it from blender.org, or set its path in Edit > "
                                  "Preferences > External Tools > Blender (or the GAMUT_BLENDER environment variable)",
                                  first_error.empty() ? "" : ": ", first_error));
}

bool looks_like_blend(std::span<const std::uint8_t> head) noexcept {
    static constexpr std::uint8_t kPlain[] = {'B', 'L', 'E', 'N', 'D', 'E', 'R'};
    static constexpr std::uint8_t kZstd[] = {0x28, 0xB5, 0x2F, 0xFD}; // Blender 3.0+ compressed files
    const auto starts = [&](std::span<const std::uint8_t> magic) {
        return head.size() >= magic.size() && std::equal(magic.begin(), magic.end(), head.begin());
    };
    // Blender 2.x also wrote gzip-compressed files.
    static constexpr std::uint8_t kGzip[] = {0x1F, 0x8B};
    return starts(kPlain) || starts(kZstd) || starts(kGzip);
}

std::string blend_export_script() {
    // Options the exporter of this Blender does not know are dropped rather than failing the
    // export (names change between releases); the dropped names are printed.
    return "import bpy, sys, json\n"
           "argv = sys.argv[sys.argv.index('--') + 1:]\n"
           "out, opts = argv[0], json.loads(argv[1])\n"
           "props = bpy.ops.export_scene.gltf.get_rna_type().properties.keys()\n"
           "unknown = [k for k in opts if k not in props]\n"
           "if unknown: print('gamut: exporter ignores ' + ', '.join(unknown))\n"
           "opts = {k: v for k, v in opts.items() if k in props}\n"
           "res = bpy.ops.export_scene.gltf(filepath=out, **opts)\n"
           "if 'FINISHED' not in res: raise RuntimeError('glTF export failed: ' + str(res))\n"
           "print('gamut: exported ' + out)\n";
}

std::vector<std::string> blend_export_args(const BlenderInfo& blender, const fs::Path& blend, const fs::Path& out_glb,
                                           const BlendExportOptions& o) {
    json::Value opts = json::Value::object();
    opts.set("export_format", "GLB");
    opts.set("export_yup", true);
    opts.set("export_apply", o.apply_modifiers);
    opts.set("export_animations", o.animations);
    opts.set("export_cameras", o.cameras);
    opts.set("export_lights", o.lights);
    opts.set("export_extras", o.custom_properties);
    opts.set("use_visible", o.visible_only);
    opts.set("export_texcoords", true);
    opts.set("export_normals", true);
    opts.set("export_tangents", true);
    opts.set("export_skins", true);
    opts.set("export_morph", true);
    // --factory-startup: the user's add-ons and preferences cannot change the result; the
    // bundled glTF exporter is enabled in factory settings. Scripts inside the file stay off
    // (Blender's default without -y). --python-exit-code makes a Python error a failed exit.
    return {blender.path,
            "--background",
            "--factory-startup",
            "--python-exit-code",
            "3",
            blend.string(),
            "--python-expr",
            blend_export_script(),
            "--",
            out_glb.string(),
            json::stringify(opts, false)};
}

Status convert_blend_to_glb(const BlenderInfo& blender, const fs::Path& blend, const fs::Path& out_glb,
                            const BlendExportOptions& options) {
    process::LaunchOptions lo;
    lo.args = blend_export_args(blender, blend, out_glb, options);
    lo.stderr_to_stdout = true;
    lo.max_line_bytes = 1u << 20;
    auto child = process::ChildProcess::spawn(lo);
    if (!child) return make_error(ErrorCode::IoError, std::format("cannot start Blender: {}", child.error().message));
    (*child)->close_stdin();
    std::deque<std::string> tail;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(std::max(1, options.timeout_seconds));
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (left <= 0) {
            (*child)->kill();
            return make_error(ErrorCode::LimitExceeded, std::format("Blender did not finish converting in {} s", options.timeout_seconds));
        }
        auto line = (*child)->read_line(static_cast<int>(std::min<long long>(left, 1000)));
        if (!line) break; // end of output
        if (!*line) continue;
        std::string l = trim(**line);
        if (l.empty()) continue;
        tail.push_back(std::move(l));
        if (tail.size() > kKeepLines) tail.pop_front();
    }
    const auto code = (*child)->wait(10000);
    std::error_code ec;
    const bool written = std::filesystem::is_regular_file(out_glb, ec) && std::filesystem::file_size(out_glb, ec) > 0;
    if (code && *code == 0 && written) return {};
    std::string why;
    for (const auto& l : tail) {
        if (!why.empty()) why += " | ";
        why += l;
    }
    return make_error(ErrorCode::IoError, std::format("Blender could not export the file (exit code {}){}{}", code ? *code : -1,
                                                      why.empty() ? "" : ": ", why));
}

Result<CookedModel> import_blend(const fs::Path& path, const ModelImportSettings& settings, ImportResult* result,
                                 const BlendExportOptions& options) {
    std::uint8_t head[8]{};
    {
        std::ifstream in(path, std::ios::binary);
        if (!in) return make_error(ErrorCode::NotFound, std::format("cannot open {}", path.string()));
        in.read(reinterpret_cast<char*>(head), sizeof head);
        if (!looks_like_blend(std::span<const std::uint8_t>(head, static_cast<std::size_t>(in.gcount()))))
            return make_error(ErrorCode::InvalidArgument, "not a Blender file (no BLENDER header)");
    }
    auto blender = find_blender();
    if (!blender) return std::move(blender).error();
    static std::atomic<std::uint32_t> counter{0};
    std::error_code ec;
    const fs::Path tmp = std::filesystem::temp_directory_path(ec) /
                         std::format("gamut-blend-{}-{}-{}.glb", std::chrono::steady_clock::now().time_since_epoch().count(),
                                     counter.fetch_add(1), path.stem().string());
    struct Remove {
        const fs::Path& p;
        ~Remove() {
            std::error_code e;
            std::filesystem::remove(p, e);
        }
    } remove{tmp};
    if (auto st = convert_blend_to_glb(*blender, path, tmp, options); !st.ok()) return std::move(st).error();
    auto bytes = fs::read_binary(tmp, 1ull << 31);
    if (!bytes) return std::move(bytes).error();
    auto model = import_gltf_memory(*bytes, path.stem().string() + ".glb", settings, result);
    if (model && result) result->warnings.insert(result->warnings.begin(), std::format("converted with Blender {}", blender->version));
    return model;
}

} // namespace gamut::assets
