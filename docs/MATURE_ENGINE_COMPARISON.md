# Gamut against mature engines

A blunt comparison written 2026-12-24. It complements ENGINE_CRITIQUE.md.

## Why Gamut lags

| Area | Godot / Unity / Unreal | Gamut today | Consequence |
|---|---|---|---|
| Getting it | Godot ships a download of roughly 68 MB (Windows) to 132 MB (Linux) | Source build, 20 min to 1.5 h, no tag | Most users never reach the first scene |
| Shipped games | Godot had about 2,864 Steam releases in 2025-26, up from about 47 in 2020 | None | No bugs found by real content |
| Hardware | Tested by millions of drivers and devices | Software rasteriser, virtual Apple GPU, one headless T4 | Driver bugs are unknown, not absent |
| Stability | Versioned stable releases (Godot 1.0 came a year after open-sourcing) | No tag; C++ API changes freely | Plugin authors cannot depend on it |
| Scope | Depth first, breadth added over many releases | 36 modules, many experimental | Thin testing per module |
| Community | Forums, tutorials, plugins, answered questions | Authors only | Nothing to search when stuck |

## What mature engines did that Gamut has not

1. They shipped a small stable build early (Godot 1.0, December 2014) and let users find the bugs.
2. They validate on a driver and device matrix, not one environment. Certification-style matrices record GPU vendor, driver and feature level per row.
3. They freeze public APIs per major version.
4. They make a first-run download trivial.

## Ranked fixes

1. Tag a first prerelease (release.yml already exists).
2. Run the Kaggle T4 lane on every release and record results in HARDWARE_VALIDATION.md.
3. Add a driver/device matrix file listing each GPU, driver and test status, with unknown rows marked untested.
4. Mark experimental modules in the README and freeze new modules until core validation.
5. Publish a stable C ABI SDK package so plugins need no source tree.
6. Remove ADR numbers and internal names from user-facing docs.
