## What changed

<!-- The user-facing or developer-facing change, in a sentence or two. Link the issue if there is one. -->

## Why

<!-- The problem it solves. Link the ROADMAP.md item or ADR. -->

## How you checked it

- [ ] `cmake --preset dev && cmake --build --preset dev && ctest --preset dev` passes with `-Werror`.
- [ ] GPU changes: `gamut_gpu_tests` pass on Vulkan (lavapipe) and on GLES (`GAMUT_GPU_DRIVER=gles`).
- [ ] Shader changes: `python3 tools/shaders/compile_shaders.py --check` is clean.
- [ ] Dependency changes: `python3 tools/deps/gamut_deps.py check` is clean and docs/THIRD_PARTY_AND_LICENSES.md is updated.
- [ ] New or updated tests, including the error and fallback paths.
- [ ] docs/KNOWN_LIMITATIONS.md, ROADMAP.md and CHANGELOG.md updated where behaviour changed; an ADR for architectural changes.

## Compatibility

- [ ] No change to file formats, the network protocol, the script API or the plugin ABI.
- [ ] Or: the change is versioned, described below and covered by tests.

Notes:
