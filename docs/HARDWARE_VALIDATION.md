# Hardware validation

Every VICTUS rendering result so far comes from Mesa's software renderers (lavapipe, llvmpipe) or the virtualised Apple GPU on CI ([KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md), [PLATFORM_SUPPORT.md](PLATFORM_SUPPORT.md)). This page explains how to turn a machine with a real GPU into evidence, so that results are repeatable and nobody has to guess what was measured (ADR-0459).

## One command on a Linux GPU machine

```bash
git clone https://github.com/FAHTHIZ/VICTUS && cd VICTUS
tools/hardware/run_validation.sh
```

The script installs the build packages (the same list CI uses, plus `vulkan-tools` and `mesa-utils`), builds Release with tests and benchmarks, and writes `build/hardware-results/<UTC time>-<revision>/` and a `.tar.gz` of it. Inside:

| File | Contents |
|---|---|
| `SUMMARY.md` | Machine, each step with pass/fail, and whether a hardware Vulkan device was present |
| `machine.txt` | CPU, threads, memory, OS, kernel, NVIDIA driver (if any), PCI display devices, build time |
| `vulkaninfo.txt`, `glxinfo.txt` | Driver and device reports |
| `gpu-vulkan.log`, `gpu-gles.log`, `gpu-backend.txt` | The GPU suite on Vulkan and on the OpenGL ES backend, and the backend the engine picked |
| `ctest.log` | The whole test suite |
| `player.png`, `showcase.png`, `test_output/` | A 300-frame windowed player run, the render showcase at 1920x1080 and the pixel-checked test images |
| `bench/*.json` | `victus.bench.v1` results from every benchmark executable |

Options: `--skip-deps`, `--skip-build` (reuse `--build-dir`), `--bench-reps N`, `--out DIR`.

The script exits with code 3 if Vulkan only reports a CPU or software device, because such a run is not a hardware result. `--allow-software` runs it anyway and the summary says, in bold, that no hardware GPU was used. NVIDIA cloud images need the proprietary driver installed first (`nvidia-smi` must work); the script does not install GPU drivers.

## From GitHub Actions

`.github/workflows/hardware.yml` runs the same script on a self-hosted runner, started by hand from the Actions tab (Hardware validation, Run workflow). Register the GPU machine as a runner with the labels `self-hosted`, `Linux` and a GPU label such as `gpu-nvidia`, and enter that label when starting the run. The results are uploaded as an artifact for 90 days and the summary is shown on the run page.

The workflow never runs on pull requests. Self-hosted runners in a public repository must not run code from forks.

## Cost on a rented machine

The script runs a single Release build, the test suites and the benchmarks. Stop or destroy the instance when it finishes; nothing in the script keeps it running. Build time is recorded in `machine.txt`, so the next run can be sized from real numbers instead of estimates.

## Recording results

Do not edit the platform matrix from memory. Attach the `.tar.gz` (or link the Actions artifact) to the change that updates [PLATFORM_SUPPORT.md](PLATFORM_SUPPORT.md) or [KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md), and compare benchmark runs only between captures from the same machine with `tools/perf/compare_bench.py`.

## Not covered yet

- Windows and macOS: the script is Linux only. On Windows, the CI steps in `.github/workflows/ci.yml` can be followed by hand.
- Android devices: use the APK from CI on a device lab (for example Samsung Remote Test Lab or Firebase Test Lab); there is no automated device run yet.
- Frame-time captures beyond the benchmark executables: per-pass GPU timings exist in SDL 3.6 preview builds (`victus run --profile`, ADR-0500) but the validation script does not build with `VICTUS_SDL_PREVIEW=ON` or export them to the results folder yet.
