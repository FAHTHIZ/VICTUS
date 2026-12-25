# Release readiness audit

> Author's note: What stands between Gamut and a release you could use every day, sorted into
> blockers, before-1.0 and later. It is shorter than it was a month ago.

An audit of what stands between Gamut and a first official release that people can use as their everyday engine. Written 2026-12-24 against `main`. MIMIC (the digital-human generator) is out of scope here; its own plan is in [MIMIC_ROADMAP.md](MIMIC_ROADMAP.md). Per-subsystem detail is in [KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md); this page only ranks what blocks a release.

"Blocker" means a first release should not ship with it. "Before 1.0" means a prerelease can ship, but a stable 1.0 cannot. "Later" means it can follow 1.0.

## Verdict

Gamut is not ready for a stable release. A labelled prerelease (0.x) is reasonable once the build is green on every desktop platform and binaries are produced from a tag. The runtime is broad, but most of it has only run in its own tests, on software rendering, on Linux.

## Build and CI health

| Gap | Severity | State on 2026-12-24 |
|---|---|---|
| Windows does not build. MSVC 14.52 crashes generating code for `tests/physics/physics_tests.cpp` (C1001 at the first `make_world()` call). | Blocker | Broken since 2026-12-22 (last green `1af15890`); work-around in progress |
| `main` CI is red on Linux and macOS. Non-MIMIC failures (docs lint, a flaky plugin-reload test, the Sequencer curve test, the CLI smoke test) were fixed on 2026-12-24; the remaining failures are MIMIC tests. | Blocker | MIMIC failures are owned by the MIMIC work |
| Most commits on `main` never get a full CI run: with several pushes an hour, the queued run is replaced by the next push. In the last 40 runs, 36 were cancelled before they started. | Before 1.0 | A breaking commit is found hours later, not on push |
| No release has been tagged, so `release.yml` has never produced binaries. | Blocker | Owner decision |

## Platforms

| Gap | Severity | State |
|---|---|---|
| The Studio has never been used by a person on Windows or macOS. Most hobbyists use Windows. | Blocker | Builds only (when CI is green) |
| Rendering has never run on a consumer GPU (NVIDIA GeForce, AMD Radeon, Intel Arc or integrated). The only physical GPU is a headless datacenter Tesla T4 on Kaggle, with no swapchain or present. | Blocker | See [HARDWARE_VALIDATION.md](HARDWARE_VALIDATION.md) |
| Windows rendering has never been executed at all (no GPU on CI; D3D12 only on WARP). | Blocker | Untested |
| Android has never run on a phone or emulator. | Before 1.0 (or ship desktop-only) | APK builds only |
| Web export runs only in headless Chromium on SwiftShader. | Before 1.0 (or mark experimental) | Experimental |
| iOS, XR and consoles are not started. | Later | Missing |

## Distribution and stability

| Gap | Severity | State |
|---|---|---|
| No download: every user builds about 1,400 targets from source (20 minutes to 1.5 hours). | Blocker | `release.yml` exists, unused |
| No frozen public API. The C++ API changes freely; the plugin C ABI (`gamut_plugin.h`) is versioned but ships no SDK package. | Before 1.0 | Plugin ABI 1.3 |
| No crash minidumps or crash upload; the in-process handler can miss heap corruption. Crashes users hit cannot be collected. | Before 1.0 | Linux reports verified only |
| No installer, OS code signing or patching for exported games. | Before 1.0 | Missing |

## Experimental and missing subsystems

A release should either finish these or label them experimental in the Studio and README so users know not to depend on them.

| Subsystem | State | What a daily-driver release needs |
|---|---|---|
| Particles / VFX | Experimental | Every game uses particles. Needs to leave experimental first: 2D GPU emitters, live-particle-proportional cost, a Studio effect editor that previews without Play |
| Terrain and foliage | Experimental | Production starter assets, EXR and non-square heightmap import, physical-GPU performance numbers |
| Sequencer | Experimental | Cutscene workflow tested end to end (rotation curves ADR-0989 and system clipboard ADR-0990 done) |
| Networking (ENet) | Experimental | Runtime-spawned entities fully replicated, a test under real latency and loss, documented limits |
| Project tests | Experimental | Per-case isolation so one native crash does not end the run |
| Motion matching | Experimental | Turns and actions in the default database, root motion, mirroring |
| Groom | Experimental | Works without TAA; mesh-bound roots |
| Traffic, procedural city | Experimental | Can stay experimental (genre-specific) |
| Human generator | Experimental | Can stay experimental behind MIMIC |
| Studio GPU capture (RenderDoc), Run on Android Device | Experimental | Need one real run each |
| Studio collaboration | Missing | Later; version control and merge cover teams for now |

Subsystems marked Usable still carry long caveat lists in [KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md). The ones most likely to stop a typical game: prefab overrides are per top-level field; 2D navigation is a grid only; the audio engine has one shared reverb.

## Performance

Performance numbers so far come from a 2-core sandbox on software rendering or from the headless T4. There is no frame-time budget measured on a typical player's machine. Before 1.0:

1. Benchmark results from a physical GPU on every release (the Kaggle T4 lane runs `tools/hardware/run_validation.sh`).
2. A frame budget per template (2D, 3D third-person, open world) with a CI check that fails on regressions, using `tools/perf/compare_bench.py`.
3. Memory ceilings: the Studio and player have no tested upper bound for large scenes, and memory snapshots do not itemise CPU-side copies, physics, navigation or the asset database.

## Suggested order

1. Make CI green on all three desktop platforms and keep it green (Windows work-around; MIMIC failures fixed or quarantined by their owner).
2. Tag a 0.1 prerelease so `release.yml` publishes binaries.
3. Run the Studio by hand on Windows with a consumer GPU; record the result in [HARDWARE_VALIDATION.md](HARDWARE_VALIDATION.md).
4. Take Particles, Terrain and Sequencer out of experimental: almost every game needs them.
5. Freeze the public script API and plugin ABI for 1.0, then add crash minidumps.
