# Building Gamut quickly

Quick start: [GETTING_STARTED.md](GETTING_STARTED.md). This page explains why a first build takes a while and what the build does to keep later builds short.

## Where the time goes

All numbers below were measured on 2026-12-23 on a 2-core Linux VM with GCC 15, using a Release build of everything (engine, Studio, tests, samples). The source for the numbers is `.ninja_log`.

| Part | CPU time | Share |
|---|---|---|
| Gamut engine and Studio code | ~2,230 s | 55% |
| Gamut tests | ~920 s | 23% |
| Third-party code (glslang, SPIRV-Cross, HarfBuzz, Basis Universal, Jolt, Luau, ...) | ~880 s | 22% |
| Linking | ~15 s | <1% |

That is about 4,050 CPU-seconds, or roughly 35 minutes on 2 cores and 9 minutes on 8 cores. Third-party code is built once per build directory. Linking was never the problem.

Most of Gamut's own compile time is spent parsing headers, not compiling the file itself. For example, `editor/src/component_clipboard.cpp` has 132 lines, but after preprocessing it is 168,000 lines: 84% is the C++ standard library and most of the rest is `editor.hpp` and the engine headers it pulls in. Template instantiation accounts for 71% of the time spent parsing that file. Nearly all of it comes from the `Editor` class, whose several hundred `std::vector`, `std::unique_ptr` and `std::unordered_map` members are instantiated again in each of the 83 files that include `editor.hpp`.

## What the build does about it

| Setting | Default | Effect |
|---|---|---|
| `GAMUT_PCH` | ON (OFF on CI lanes that use a compiler cache) | Precompiles the 20 most-used standard headers for every Gamut target, plus `editor.hpp` and `imgui.h` for the Studio and its tests. A typical Studio file compiles 2.4x faster (5.0 s down to 2.1 s). |
| `GAMUT_CCACHE` | ON | Uses `ccache` or `sccache` automatically if it is installed. Rebuilding after a clean, a branch switch or a touched header becomes cache hits. |
| `GAMUT_FAST_LINKER` | ON | Links with `mold`, or `lld` if mold is missing, when either is installed (Linux). This matters most for Debug builds with debug info. |

Notes:

- GCC's `.gch` files are not byte-identical between builds, so after a clean the cache misses every file that uses a PCH. On CI the cache is the bigger win, which is why `GAMUT_PCH` turns itself off when `CI` is set and a cache launcher is configured.
- If you pass `-DCMAKE_CXX_COMPILER_LAUNCHER=ccache` yourself, also run `ccache --set-config sloppiness=pch_defines,time_macros,include_file_mtime,include_file_ctime`, or ccache will never hit on PCH files. The automatic launcher sets this for you.
- The clang-tidy lane configures with `GAMUT_PCH=OFF`, so a file that forgets an include still fails there.

## Build less

- `cmake --preset studio && cmake --build --preset studio` builds only the Studio, the player and the CLI: no tests, samples or benchmarks. That skips about a quarter of a full build.
- Build only the target you are working on, for example `cmake --build build/release --target gamut_editor` or `--target gamut_physics_tests`.
- Use the `dev` preset (Debug, `-O0`) while iterating. At `-O3`, the optimiser accounts for most of the time in large files such as `panels.cpp`; `-O2` saves almost nothing there.

## Known remaining costs

1. **`editor.hpp` is one 3,400-line header.** Every change to it recompiles the whole Studio (about 125 files). Splitting it by panel would make most Studio edits recompile one or two files. This is the biggest remaining win for Studio work.
2. **Generated shader library.** `engine/render/generated/builtin_shaders.cpp` is about 105,000 lines and is rebuilt whenever a shader changes.
3. **Large test files.** `studio_ux_tests.cpp` and `editor_tests.cpp` take about 55 s each. Splitting them would let them build in parallel.
