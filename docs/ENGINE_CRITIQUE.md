# Why Gamut is not yet an engine people can just use

> Author's note: I wrote this page to argue with myself. It lists, bluntly, why you probably should
> not pick Gamut for a project today, and what has to change before you should.

This is a review of Gamut as of 2026-12-23. It looks at the engine from four kinds of user: a beginner who has never made a game, a hobbyist who knows Unity or Godot, a professional programmer, and a studio evaluating it. It lists what stops each of them today, ranks the gaps by how many people they turn away, and says what is being done about each one. It complements [the first-hour comparison](FIRST_HOUR_COMPARISON.md) (beginner path only), [the Studio gap audit](STUDIO_GAP_AUDIT.md) (editor rows) and [Known limitations](KNOWN_LIMITATIONS.md) (per subsystem).

The short version: the runtime is broad and the Studio is far better than the old screenshots suggested, but **nobody can get Gamut without building 1,400 C++ targets, nothing it makes can be shared as a link, and nothing has run on real GPUs or phones**. Until those three change, feature work mostly benefits people who already have a clone and a compiler.

## The gaps, ranked by how many users they turn away

| # | Gap | Who it stops | Status |
|---|---|---|---|
| 1 | **No download.** No tag, no release, no installer. The first step is `cmake --build`, which takes about 1.5 hours on a 2-core machine and 20 to 40 minutes on a fast desktop, and needs a C++20 toolchain. | Everyone who is not a C++ developer: beginners, artists, designers, most hobbyists | `.github/workflows/release.yml` builds Linux, Windows and macOS archives and a draft release when a `v*` tag is pushed. Publishing the first tag is the owner's decision. |
| 2 | **No Web export.** Construct, GameMaker, Godot and Unity all end a first lesson with a link a friend can open. Gamut exports a desktop folder for the machine it runs on. | Beginners and game-jam users, who share builds as links | Experimental (ADR-0902): `gamut export --target web` and Studio Export > Web browsers produce a folder for itch.io or any static host (docs/WEB.md). Only checked in headless Chromium on software WebGL; no networking yet. |
| 3 | **Never validated on real hardware.** Every image, benchmark and test ran on Mesa's software rasteriser, Apple's paravirtualised GPU in CI or WARP. No NVIDIA, AMD or Intel driver, no phone. | Anyone shipping a game, and every studio | [Hardware validation](HARDWARE_VALIDATION.md) and the Kaggle T4 lane in [Remote compute](REMOTE_COMPUTE.md) are the first steps; there is still no driver matrix. |
| 4 | **The Studio has only ever been used on Linux.** It builds on Windows and macOS in CI but has never been opened interactively there. Most hobbyists use Windows. | Windows and macOS users | Unchanged. |
| 5 | **No moderated user testing.** Every usability finding comes from recordings, screenshots and automated tests. | Everyone, indirectly | Unchanged. |
| 6 | **Learning material is thin after the first hour.** Two in-editor lessons, one video course, reference pages written for programmers (ADR numbers and API names appear in user docs). | Beginners and hobbyists | Lessons are recorded from timelines (`tools/website/demos/`), so adding courses is cheap; few exist. |
| 7 | **No community.** No community plugins, tutorials or answered forum questions to search; nothing made by someone other than the engine authors. | Hobbyists and studios | The Studio Asset Store brings in free content from Poly Haven, ambientCG, Kenney, Sketchfab and others, so art is covered; code and knowledge are not. |
| 8 | **Breadth over depth.** 34 engine modules, many marked "Usable" with long caveat lists. Each subsystem works in its tests and templates, but large projects, long play sessions and unusual content are untested. | Professionals and studios | `gamut_robustness_tests`, fuzzing of importers and the template suite help; no shipped game exercises it. |

## The Studio, looked at as a new user

What is good: Studio 2 has workspace tabs (Build, World, Logic, Art, Animate, Characters, Audio, UI, Debug), Guided, Creator and Expert modes, a command palette, in-editor lessons that tick themselves off, one-click "Make it a..." roles, and the same project open in the player with one key. It is far ahead of the screenshot that headed the README until December 2026.

What still gets in the way, found by driving it at 1600x900:

- **It is slow on software rendering.** On a 2-core machine with llvmpipe a 3D template took about 11 s per frame in the Studio against about 1.2 s in the player. Most of that was the collider overlay: long debug lines crossing the camera plane (fixed in ADR-0900, now about 2.9 s). The remaining gap is the editor's extra passes (picking, outline, gizmos, thumbnails) and the UI. A beginner on an old laptop with no GPU driver still gets a sluggish editor.
- **Debug overlays were on by default.** Every collider in the scene was drawn in green over the art, which made templates look unfinished and cost frame time. Since ADR-0901 only the selected objects show their colliders unless View > Physics Colliders is on, as in Unity.
- **The viewport is small at laptop resolutions.** At 1600x900 the Getting Started dock, Hierarchy, Inspector and Assets leave the viewport about a third of the window. The World layout squeezes the Assets panel until names read "...".
- **The grid drew a lattice to the horizon** on large scenes (fixed in ADR-0900: distance fade, major lines, coloured origin axes).
- **Large parts are reached through panels that talk like the engine, not the user**: "SSGI", "TAA", "ADR-0563" in tooltips and docs, "vcapture", "vmat".
- **Temporal effects need several frames to settle.** One- or two-frame screenshots look grainy because TAA has not converged; anything that captures the editor (thumbnails, recordings, CI shots) must render enough frames or turn TAA off.

## What a professional programmer hits

- The C++ API is versioned only by "pre-1.0, anything can change". There is no stable SDK package; a native plugin is built against the engine's source tree.
- Build times are long for a game engine of this size, and there is no prebuilt engine library to link against.
- D3D12 runs only precompiled shaders (no terrain, eye or custom surface shading), so Windows users without a Vulkan driver get a reduced renderer.
- Script debugging works through the Debug Adapter Protocol and a VS Code extension, which is good; profiling is in-engine (profiler, Frame Debugger with per-pass GPU times), with no documented workflow for external GPU capture tools.

## What would change the picture fastest

1. Publish a first prerelease (owner decision): it removes the 1.5-hour wall for everyone.
2. A WebAssembly player on the GLES back end, with `gamut export --target web` and a Studio Export option: games become shareable links.
3. One real-GPU run per back end per release (Kaggle T4 for Vulkan on NVIDIA; a contributor machine for AMD, Intel and Windows) recorded in [Hardware validation](HARDWARE_VALIDATION.md).
4. Keep cutting Studio frame cost on software rendering, since that is what a beginner without drivers sees.
5. Three more recorded courses (hybrid 2.5D, 3D, top-down) and user docs without engine jargon.
