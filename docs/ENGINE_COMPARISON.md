# Is VICTUS better than Unreal Engine? (2026-12-20)

Short answer: **no, not today, and not on the axes most professional studios choose Unreal for.** This page explains why, where VICTUS is already ahead or level, and what is being done about the rest. It summarises the feature-by-feature comparison in [STUDIO_GAP_AUDIT.md](STUDIO_GAP_AUDIT.md) (Unity 6, Unreal Engine 5, Godot 4), which has the evidence for each row. Read this page with [KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md), which is the honest status of every subsystem.

## Why VICTUS is behind Unreal

1. **Nothing is proven on real hardware.** No VICTUS build has run on a physical Windows GPU PC, an Apple Silicon Mac or an Android phone (ROADMAP item 1). GPU work is tested on Mesa lavapipe, a software Vulkan driver. Unreal ships on every major platform and console. Until there are hardware captures, every VICTUS performance claim is a lab number.
2. **No shipped games.** Unreal's tools have been hardened by thousands of released titles. VICTUS has tests and samples, not production history.
3. **High-end rendering.** Unreal has virtualised geometry ([Nanite](https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-virtualized-geometry-in-unreal-engine)), [virtual shadow maps](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine) and dynamic global illumination ([Lumen](https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-global-illumination-and-reflections-in-unreal-engine)). VICTUS has a Forward+ clustered PBR renderer with cascaded shadows, SSAO, IBL, probes and irradiance volumes, TAA/TAAU, screen-space reflections and baked lightmaps, but none of those three (audit R3, R4).
4. **Team tooling.** Unreal has [multi-user editing](https://dev.epicgames.com/documentation/en-us/unreal-engine/multi-user-editing-in-unreal-engine), [source control in the editor](https://dev.epicgames.com/documentation/en-us/unreal-engine/source-control-in-unreal-engine) and [Unreal Insights](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-insights-in-unreal-engine) for profiling a running build. VICTUS has none of these yet (audit V1-V3, D1, D5).
5. **Content and animation tooling depth.** Unreal's animation sequence editor, IK retargeter, notifies, PCG graph, foliage mode and World Partition HLOD (all linked from the audit) are mature. VICTUS has the runtime pieces (state machines, IK, motion matching, foliage scatter, world streaming) but thinner Studio tooling around them (audit A1-A3, T3, T6, T7).
6. **Platforms and distribution.** No consoles, no iOS or Web build, no patching or DLC, no OS code signing (audit P3-P5).
7. **Ecosystem.** Marketplace, documentation volume, hiring pool and community answers are on a different scale.

## Where VICTUS is level or ahead

These are real, tested advantages. They matter most for small teams, beginners and remote work, not for AAA production.

- **First hour.** Templates produce a playable, exportable game without code ([FIRST_HOUR_COMPARISON.md](FIRST_HOUR_COMPARISON.md)).
- **Size and build time.** It is one CMake project with pinned dependencies and a headless build that CI runs on every push.
- **Text project format.** Scenes, prefabs and `victus.project` are JSON with verified save generations, so they diff in Git. A semantic merge tool is still missing (audit V3).
- **Sandboxed, hot-reloaded scripting.** Luau has a VM-level sandbox, heap and call budgets and a debugger. Visual scripts compile to the same Luau (ADR-0058).
- **Headless everything.** `victus check`, `victus export`, `victus serve` and `victus simulate` run without a GPU, so game projects can be tested in CI.
- **Licence.** Apache-2.0, with no royalty.
- **Honesty about limits.** Every subsystem has a written limitation and every decision has an ADR with evidence.

## How the gap closes

Work goes in the order of [ROADMAP.md](../ROADMAP.md): broken foundations first, then hardware evidence, then the daily Studio workflow (the "Next 15" list in the audit: undo in every asset editor, viewport view modes, frame step and time scale, component copy/paste/reset, build profiles with one-click Android run, version control and scene merge, remote profiling, localization tools, animation event markers, heightmap import), then high-end rendering once a physical GPU can validate it.

VICTUS does not try to match Unreal feature for feature. The goal is to be the engine where a small team, or one person, gets from idea to a shipped, tested game with the least friction, from 2D to realistic 3D, and where every claim is backed by a test.

## Programming language

VICTUS stays on C++20, with Luau for gameplay scripting. Rewriting it in Rust or moving gameplay to C# was considered and rejected for now. The reasons and the conditions for revisiting are in ADR-0507 ([TECHNOLOGY_DECISIONS.md](TECHNOLOGY_DECISIONS.md)).
