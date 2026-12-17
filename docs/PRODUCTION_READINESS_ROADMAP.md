# VICTUS Production Readiness Roadmap

This file tracks what keeps VICTUS from being used for a shipped game: the engine-wide production
blockers and the process rules adopted after mistakes. It does not repeat per-subsystem detail.
Subsystem maturity and limitations are in [KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md) (which also
defines the maturity labels), commands and measurements in [STATUS.md](STATUS.md), platform evidence
in [PLATFORM_SUPPORT.md](PLATFORM_SUPPORT.md), decisions in
[TECHNOLOGY_DECISIONS.md](TECHNOLOGY_DECISIONS.md) and the ordered work plan in
[../ROADMAP.md](../ROADMAP.md). Update this file in the same commit as any change that closes a
blocker or adds one.

**Overall verdict (2026-11-21): not production-ready.** VICTUS is broad and heavily tested on
Linux with a software rasteriser, but no game has shipped on it, no rendering has run on a
physical GPU on any platform, Android has never run on a device, and GPU device-loss recovery
(player only) has been exercised with injected failures, never a real driver reset. No subsystem
is labelled production-ready.

## Production blockers

Items that keep the whole engine from production use, regardless of feature work. Ordered by impact.

| # | Blocker | Why it blocks | Owner input needed | State |
|---|---|---|---|---|
| B1 | No physical-GPU validation | Every frame-time and image result comes from Mesa lavapipe or CI's virtual Apple GPU; real driver bugs, performance and thermals are unknown | Windows PC with GPU, Apple Silicon Mac, Android phones | [!] blocked on hardware |
| B2 | Android never run on a device | APK builds in CI only; lifecycle, input, GLES fallback, frame rate and thermals unverified | At least one Vulkan and one GLES-only phone | [!] blocked on hardware |
| B3 | GPU device loss only partly handled (fatal in the editor, untested on real hardware) | SDL_GPU 3.4 has no device-lost signal; loss is inferred from 30 failed operations in a row | A real driver reset/GPU removal to test against | [~] 2026-11-21 (ADR-0157): the player recreates the device and every GPU object and keeps the game running (up to 3 times); verified with injected failures only. The editor still autosaves and exits |
| B4 | No shipped or external project | Workflows are verified by tests, not by an external developer building a game | External testers | [ ] |
| B5 | Windows rendering untested | CI Windows runners have no GPU; D3D12 unusable (no DXIL) | Windows GPU machine | [!] blocked on hardware |
| B6 | Packaging lacks installers, OS code signing, patches, cross-export (pack compression and pack signing done, ADR-0154) | Required for store distribution | Signing certificates for release | [~] |
| B7 | Scripting API was unversioned | Game code could break between engine versions | — | [x] 2026-11-21 (ADR-0155): versioned, frozen snapshots enforced in CI; argument lists/return shapes not covered, no deprecation warnings yet |

## Subsystems

The per-subsystem table that used to be here (last reviewed 2026-11-21) duplicated
[KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md) and had fallen behind it. Use that page for maturity
labels and remaining weaknesses, and [../ROADMAP.md](../ROADMAP.md) for what comes next.

## Process weaknesses

- **Pack v2 (8649027) pushed with a use-after-free in its own test**, red on sanitizers, macOS and
  Windows. Rule: changes touching `engine/core` run the asan preset's core tests before push.
- **Commits recorded as verified while CI was red.** From d1f895b to 2096152 (2026-11-20/21) every
  push failed `victus_reference_scenes` in the Linux Release lane while STATUS.md listed only the
  suites that passed locally. Rule: a change that touches rendering runs
  `ctest -R victus_reference_scenes` locally under `VICTUS_REQUIRE_GPU=1`, and the next change does
  not start while main's CI is red.

## Completed improvements

Changes that moved a blocker or subsystem are listed in [../CHANGELOG.md](../CHANGELOG.md), with
their verification in [STATUS.md](STATUS.md). The 2026-11-21 entries that used to be listed here
(ADR-0153 to ADR-0161 and ADR-0163) are in the STATUS.md log for that date.
