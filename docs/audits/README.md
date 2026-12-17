# Audits and research notes

These are point-in-time audits and research notes. Each one gives the date it was written (and, for most, the VICTUS revision it describes) at the top. They are not kept up to date: when a note goes stale, write a new one instead of rewriting the old one. For current state, use [KNOWN_LIMITATIONS.md](../KNOWN_LIMITATIONS.md) and [STATUS.md](../STATUS.md); for the current visual-quality and performance plan, use [VISUAL_QUALITY_AND_PERFORMANCE_GAP_REGISTER.md](../VISUAL_QUALITY_AND_PERFORMANCE_GAP_REGISTER.md). External sources cited here are also logged in [RESEARCH_REGISTER.md](../RESEARCH_REGISTER.md).

`tools/lint/check_docs.py` fails if a file in this folder is missing from this index.

## Audits

- [COMPETITOR_BENCHMARK.md](COMPETITOR_BENCHMARK.md) (2026-11-18, rows refreshed up to 2026-11-22): feature table comparing VICTUS with Godot, Unity and Unreal.
- [STUDIO_UX_AUDIT.md](STUDIO_UX_AUDIT.md) (2026-11-18): first audit of Studio UX and workspace maturity, with requirements grouped into phases 1 to 7.
- [PHOTOREAL_LOW_END_AUDIT.md](PHOTOREAL_LOW_END_AUDIT.md) (2026-11-20): photoreal rendering on low-end hardware.
- [ENGINE_LANDSCAPE_AND_GAP_AUDIT.md](ENGINE_LANDSCAPE_AND_GAP_AUDIT.md) (2026-11-21, revision `2c38903`): competitor landscape and the original `GAP-xx` list. Historical; the gap register above supersedes its priorities.
- [CAMERA_RESPONSIVE_LOD.md](CAMERA_RESPONSIVE_LOD.md) (last updated 2026-11-22): how mesh LOD responds to FOV, render size and view type, with the tests that check it.
- [LOW_TIER_AA.md](LOW_TIER_AA.md) (2026-11-22): anti-aliasing measurements for the low tier (ADR-0188).
- [CPU_FRAME_ARCHITECTURE_VS_UNITY_UNREAL.md](CPU_FRAME_ARCHITECTURE_VS_UNITY_UNREAL.md) (started 2026-11-23): where the CPU side of a VICTUS frame loses time against Unity and Unreal, and the ordered fixes (ADR-0226 onward).

## Research notes, November 2026

- [UNITY_UNREAL_2026_11.md](UNITY_UNREAL_2026_11.md): what changed in Unity and Unreal, and what it means for VICTUS.
- [NETCODE_RESEARCH_2026_11.md](NETCODE_RESEARCH_2026_11.md): netcode (GAP-37).
- [AREA_LIGHTS_AND_COOKIES_RESEARCH.md](AREA_LIGHTS_AND_COOKIES_RESEARCH.md): area lights and light cookies (GAP-13).
- [PROFILING_AND_MOVEMENT_RESEARCH_2026_11.md](PROFILING_AND_MOVEMENT_RESEARCH_2026_11.md): profilers and character movement (GAP-04).
- [AUDIO_RESEARCH_2026_11.md](AUDIO_RESEARCH_2026_11.md): audio.
- [GAME_UI_RESEARCH_2026_11.md](GAME_UI_RESEARCH_2026_11.md): in-game UI.
