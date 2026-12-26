// SPDX-License-Identifier: Apache-2.0
// Run-time shader compilation for project shaders: GLSL 450 (Vulkan rules) to SPIR-V with
// glslang, SPIR-V to Metal Shading Language 2.1 and GLSL ES 3.00 (ADR-0144) with SPIRV-Cross,
// and resource counts for SDL_GPU shader creation. Thread-safe; every call is independent.
#pragma once
#include "gamut/core/result.hpp"

#include <filesystem>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gamut::shadercompiler {

enum class Stage : std::uint8_t { Vertex, Fragment, Compute };

struct ResourceCounts {
    std::uint32_t samplers{0}, storage_textures{0}, storage_buffers{0}, uniform_buffers{0};
    friend bool operator==(const ResourceCounts&, const ResourceCounts&) = default;
};

// One problem reported by the compiler. `line` is 0 when the message has no location.
struct Diagnostic {
    std::uint32_t line{0};
    std::string message;
};

struct CompileOptions {
    std::string name{"shader"};                                  // used in messages
    std::vector<std::pair<std::string, std::string>> defines;     // -D name=value
    bool want_msl{true};                                          // also produce MSL
    // Also produce GLSL ES 3.00 for the GLES backend, compiled with GAMUT_ESSL=1 and following
    // tools/shaders/compile_shaders.py (GL clip space, vx_io_<location> varyings, per-stage
    // "vs_"/"fs_" names, "//! sampler|ubo|storage" lines). Graphics stages only.
    bool want_essl{false};
};

struct CompiledShader {
    std::vector<std::uint8_t> spirv; // SPIR-V words as bytes (little endian)
    std::string msl;                 // empty when not requested
    std::string glsl_es;             // empty when not requested
    ResourceCounts counts;
};

// Error message lists every diagnostic as "<name>:<line>: <message>"; `diagnostics` (when not
// null) receives them individually.
[[nodiscard]] Result<CompiledShader> compile_glsl(std::string_view source, Stage stage, const CompileOptions& options = {},
                                                  std::vector<Diagnostic>* diagnostics = nullptr);

// ---- disk cache (ADR-0468) ----------------------------------------------------------------------
// compile_glsl keeps successful results in a content-addressed disk cache, so loading a project
// again (or another project using the same shaders) runs no glslang/SPIRV-Cross work. The key
// covers the cache format, the engine version and git revision, the stage, name, defines, output
// options and the full source. Entries carry a checksum; damaged, truncated or foreign files are
// deleted and recompiled. Failed compiles are never cached.
//
// Default directory: $GAMUT_SHADER_CACHE, else the per-user cache next to the shared cooked-asset
// cache (%LOCALAPPDATA%\Gamut\Cache\shaders, ~/Library/Caches/Gamut/shaders,
// $XDG_CACHE_HOME/gamut/shaders or ~/.cache/gamut/shaders); none on Android until the app sets
// one. GAMUT_SHADER_CACHE=off disables it. The folder is kept under 64 MiB, least recently used
// entries first (a hit refreshes the entry's file time): it is trimmed the first time it is used in a
// process and again whenever this process has written an eighth of the limit since the last trim, so
// a long editor session cannot grow it without bound (ADR-1225).
inline constexpr std::uint64_t kShaderCacheLimitBytes = 64ull << 20;
// Overrides the size limit (0 restores kShaderCacheLimitBytes). Mainly for tests and tools.
void set_cache_limit(std::uint64_t bytes);
// Overrides the directory; an empty path turns the cache off.
void set_cache_directory(std::filesystem::path dir);
[[nodiscard]] std::filesystem::path cache_directory();
struct CacheStats {
    std::uint64_t hits{0};     // results read from disk
    std::uint64_t compiles{0}; // glslang runs (misses, uncached calls and failures)
    std::uint64_t writes{0};   // entries stored
    std::uint64_t rejected{0}; // damaged entries deleted
};
[[nodiscard]] CacheStats cache_stats() noexcept;
void reset_cache_stats() noexcept;

// Resource counts of a SPIR-V module (bytes, as stored by CompiledShader::spirv).
[[nodiscard]] Result<ResourceCounts> reflect(const std::vector<std::uint8_t>& spirv);

} // namespace gamut::shadercompiler
