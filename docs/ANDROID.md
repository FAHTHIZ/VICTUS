# Android

> Author's note: The APK builds in CI every day. It has still never been installed on a real phone,
> so read the device sections as "should work" until someone sends a frame-time capture.

Gamut games run on Android arm64 phones and tablets (Android 9 / API 28 and newer; Vulkan 1.1, or OpenGL ES 3.0 without it).
The Android app is a thin shell: SDL's `SDLActivity` owns the window, input, audio and lifecycle,
and the whole engine plus the player run natively from `libmain.so`. The game itself is the same
`game.vpak` that `gamut export` produces for desktop.

## Requirements

| Tool | Version | Notes |
| --- | --- | --- |
| JDK | 17 or newer | Temurin 17 is used in CI |
| Gradle | 9.6 or newer | no wrapper is committed; CI uses 9.9.1 |
| Android Gradle Plugin | 9.5.1 | declared in `platforms/android/build.gradle` |
| Android SDK | platform 36, Build Tools 36.0.0, CMake 3.31.6 | `sdkmanager "platforms;android-36" "build-tools;36.0.0" "cmake;3.31.6"` |
| NDK | r29 (29.0.14206865) | `sdkmanager "ndk;29.0.14206865"` |

## Run from Studio

File > Run on Android Device... does the three steps below in one click (ADR-0980): pick the phone (USB debugging on; press Refresh), check the app id, and press Build and Run. Studio exports the pack to `<project> Android` next to the project folder, runs Gradle on `platforms/android`, installs the APK, starts it and shows the game's log in the Device Log tab (engine warnings and errors also go to the Console). Install and Run Last Build reinstalls without rebuilding. Studio finds adb in `$ANDROID_HOME/platform-tools` or on `PATH`, and Gradle as `platforms/android/gradlew` or `gradle` on `PATH`; both can be set in Edit > Preferences > Debugging. A Studio from a release archive needs `GAMUT_ANDROID_PROJECT` pointing at a checkout's `platforms/android`. An "unauthorized" phone needs you to accept the USB debugging prompt on its screen; on Linux, "no permissions" means a missing udev rule for the phone.

## Building an APK

```sh
# 1. Export the game on the desktop (any template or project). --target android ships the
#    textures as ASTC only, at up to 1024 px (ADR-0149); packs are typically 5-8x smaller.
gamut export path/to/project --out out/mygame --name mygame --pack-only --target android

# 2. Build the APK (debug-signed). gamut.game accepts the export folder or its game/ subfolder.
gradle -p platforms/android assembleDebug -Pgamut.game=$PWD/out/mygame \
    -Pgamut.applicationId=com.example.mygame -Pgamut.appName="My Game"

# 3. Install on a device with USB debugging enabled.
adb install -r platforms/android/app/build/outputs/apk/debug/app-debug.apk
```

Gradle properties:

| Property | Default | Meaning |
| --- | --- | --- |
| `gamut.game` | (required) | exported game folder containing `game.vpak` |
| `gamut.applicationId` | `dev.gamut.game` | Android package name |
| `gamut.appName` | `Gamut Game` | launcher label |
| `gamut.versionCode` / `gamut.versionName` | `1` / `0.1.0` | store version |
| `gamut.orientation` | `sensorLandscape` | activity `screenOrientation`; `GamutActivity` keeps it when SDL creates the window (ADR-0150), so a phone with rotation locked upright still starts in landscape. `unspecified` hands the choice back to SDL |
| `gamut.sdlSource` | (download) | local SDL 3 source tree to take the Java glue from |
| `gamut.nativeBuildType` | `RelWithDebInfo` | CMake build type of debug APKs; `Release` skips debug info (smaller, faster build) |

Release builds (`assembleRelease`) need your own signing config; add it to
`platforms/android/app/build.gradle` or an init script. Debug APKs still compile the engine
with optimizations (`RelWithDebInfo`), because an unoptimized renderer is unusable on phones.

## Benchmark APK

`-Pgamut.benchmarkFrames=N` builds an APK that runs N frames with quality `auto` and then shows
its frame times (CPU mean/p50/p95/p99/max, GPU time when the device has timestamps), backend,
quality tier and device class in a message box; take a screenshot of it. The profiler JSON is
also written to the app's internal storage as `benchmark.json` (ADR-0972). CI uploads one as
`android-benchmark-debug-apk` (package `dev.gamut.benchmark`, 1800 frames of the 3D template), so
it installs beside a game APK. The "Android benchmark APK" workflow (Actions > Run workflow)
builds one on demand with a chosen frame count and template. Frames are capped by the display's vsync, so a phone that keeps up
reports about 16.7 ms on a 60 Hz screen.

## How it fits together

- `platforms/android` is the Gradle project. `app/build.gradle` builds the repository root
  `CMakeLists.txt` with the NDK (targets `main` and `SDL3-shared`, `arm64-v8a`, `c++_shared`).
- SDL's Java glue (`org.libsdl.app`) is not committed. The `gamutSdlJava` task reads the SDL URL
  and SHA-256 that `cmake/GamutDependencies.cmake` pins, downloads that release once, verifies
  the hash and extracts `android-project/app/src/main/java`.
- `dev.gamut.player.GamutActivity` extends `SDLActivity` and loads `libSDL3.so`, then
  `libmain.so`. SDL is a shared library on Android because its JNI entry points must stay
  exported; elsewhere it is linked statically.
- `apps/android/main.cpp` defines `main`, which `gamut/platform/main.hpp` renames to the
  exported `SDL_main`. It installs the bundled pack and calls `gamut::player::run`.
- APK assets are not files, but packs are opened by path. On first launch, and whenever the
  bundled pack changes (an app update), `player::install_bundled_pack` streams
  `assets/game.vpak` to the app's internal storage in 1 MiB chunks. It writes to a `.tmp` file
  and renames it into place, so an interrupted copy never leaves a broken pack. The installed
  pack is reused when its size and 64-byte header match: the header holds the BLAKE2b-256 of the
  table of contents, which holds the digest of every payload (ADR-0154). The APK stores the pack
  without its own zip compression (`noCompress 'vpak'`); entries inside are zstd frames already.
- Save games go to the app's internal storage (`Platform::user_data_dir`).

## Runtime behaviour on phones

- **Quality.** The player uses `rendering.mobile_quality` (default `medium`) and
  `rendering.mobile_target_fps` (default 30, dynamic resolution) from `gamut.project` instead
  of the desktop `quality` / `target_fps`. `0` turns the frame-rate target off.
- **Lifecycle.** When the app goes to the background (`AppWillEnterBackground`) the player stops
  rendering, mutes the master bus and pauses the simulation. Networked sessions keep simulating
  so the connection survives. On `AppDidEnterForeground` it resumes without a time jump. Low
  memory warnings are logged. SDL also blocks its event loop while the activity is paused.
- **Touch.** Taps arrive as left mouse clicks (SDL's touch-to-mouse events), so mouse-driven UI
  works unchanged. Scripts read every finger with `input.touch_count()` and
  `input.touch(i)`. `touch(i)` returns a vector `(x, y, pressure)` normalized to the window,
  plus the finger id.
- **Graphics.** The player first asks SDL_GPU for a Vulkan 1.1 device. The RHI relaxes optional
  Vulkan features that mobile drivers often lack. If no Vulkan device can be created, it falls
  back to the Gamut OpenGL ES 3.0 backend (ADR-0144) and creates its window with OpenGL. GLES has
  no compute shaders, so GPU particles, GPU occlusion culling and volumetric fog are off there and
  `quality = "auto"` caps the tier at Medium. The manifest declares Vulkan optional and
  `glEsVersion` 0x30000 as required. If both backends fail, the app shows an error dialog
  instead of crashing. The GLES path is tested on Mesa llvmpipe only, not on a phone.
- **Anti-aliasing.** The Low tier renders the opaque pass with 4x MSAA, which tile-based phone
  GPUs can resolve on chip, and alpha-tested foliage with alpha to coverage (ADR-0152). If the device
  does not report 4x for the HDR and depth formats, the pass steps down to 2x, then to one sample.
- **Textures.** ASTC is the mobile texture format (SDL_GPU exposes no ETC2). Cook textures with
  `"compression": "auto"` (BC7 + ASTC 4x4) or `"small"` (BC1 + ASTC 6x6). The runtime uploads the
  first variant the GPU samples and falls back to RGBA8.
- **Logs.** Engine log lines go to logcat (`adb logcat -s Gamut`).
- **16 KB pages.** Native libraries are linked with `max-page-size=16384` and packaged
  uncompressed, as Android 15+ devices with 16 KB page kernels require.

## Limitations

- Only `arm64-v8a` is built. 32-bit ARM and x86_64 emulator images are not.
- No physical device or emulator run has been done yet. The APK build, its contents, the
  `SDL_main` export and 16 KB alignment are verified in CI, and the install and lifecycle logic is
  unit-tested on desktop.
- There are no on-screen virtual sticks or buttons yet: games read touches directly.
  Touches are not recorded in regression captures.
- No thermal or memory profiling, Android Game Mode or Performance Hint integration yet.
- The pack is copied once to internal storage, so it uses the pack size twice on disk. Export
  with `--target android` to keep it small.
