# Vegetation and environment system

**Status: architecture and implementation brief.** This document records the current VICTUS baseline, comparative engine research, target architecture, asset-library requirements and validation gates. It does not claim that the future features below are implemented.

## Goal

Make VICTUS capable of authoring dense, convincing natural environments without requiring every blade, leaf or branch to be a full independent scene object. The system must scale from a handful of plants on a low-end device to large forests with layered ground cover, while preserving a common project format and visual intent.

This is an extension of the existing terrain and foliage systems, not a replacement.

## Current VICTUS baseline

The current implementation already provides:

- Heightfield terrain split into 32-quad chunks, with per-chunk LODs, skirts, frustum/occlusion culling and Jolt heightfield collision.
- Four terrain splat layers with sculpt, paint and auto-paint tools.
- A `FoliageComponent` whose `MeshRenderer` is scattered over its terrain or parent terrain.
- Deterministic jittered-grid placement driven by a selected splat layer, with density, seed, scale range, slope, normalized height, normal alignment and vertical offset controls.
- Runtime transforms retained per terrain chunk. Only chunks whose terrain revisions changed are rebuilt.
- Retained GPU instance groups, grouped into clusters of 32. Renderer quality settings can bias alpha-tested foliage LODs and scale foliage draw and shadow distances.

Important current boundaries:

- Foliage density follows a terrain splat layer. The current editor action adds a foliage entity; it is not yet a full species-painting workflow with brush, erase, replace and per-stroke instance overrides.
- Draw-distance and shadow-distance decisions are cluster-level, not exact per-instance fade.
- There is no foliage wind deformation, 2D impostor pipeline or 3D-to-2D representation transition.
- There is no first-party vegetation asset pack or terrain vegetation sample/template.
- The current component is one mesh renderer plus scatter settings, not a species asset with multiple representation tiers, wind metadata, collision policy and biome rules.

Keep these existing paths working while extending them.

## Comparative engine research

### Unreal Engine

Unreal's Foliage Mode is built around reusable foliage types and instanced static-mesh components. Its documented controls include density, cull distance, slope and height filters, landscape-layer filtering, and scalability. Density scaling is intended for small decorative foliage such as grass and bushes, while important collidable foliage such as trees should not disappear under the same density reduction.

**VICTUS takeaway:** make placement and scalability policy belong to a reusable species definition. Give small decorative ground cover and gameplay-relevant trees different density, collision and quality policies. Keep painting and filtering separate from the mesh asset itself.

Reference: [Unreal Engine Foliage Mode](https://dev.epicgames.com/documentation/en-us/unreal-engine/foliage-mode-in-unreal-engine) and [Foliage Tool](https://dev.epicgames.com/documentation/en-us/unreal-engine/foliage-tool).

### Unity

Unity Terrain supports grass/detail meshes and tree prototypes. Its Tree Editor can transition from 3D tree geometry to 2D billboards, with a blend zone to reduce visible popping. SpeedTree imports can use configured LOD groups and billboard shadow options. Unity documents limitations for billboard local lighting, so billboards must not be treated as universally equivalent to full geometry.

**VICTUS takeaway:** representations should transition gradually and be authored as one species. Billboard lighting and shadow behaviour must be explicit, not hidden behind an assumed quality promise.

References: [Unity Terrain trees](https://docs.unity.com/en-us/engine/7000.0/manual/creating-environments/script-terrain/terrain-trees.md), [Tree LOD](https://docs.unity.com/en-us/engine/7000.0/manual/creating-environments/script-terrain/terrain-trees/terrain-tree-lod.md), [SpeedTree import](https://docs.unity.com/en-us/engine/7000.0/manual/creating-environments/script-terrain/terrain-trees/speed-tree/speed-tree.md).

### Godot

Godot's MultiMesh is designed to draw thousands of copies of a mesh with very low submission overhead. Its documentation also warns that a MultiMesh is culled as one object: widely separated instances can waste work because visibility is all-or-none for the whole batch. The documented workaround is to partition instances into spatially local MultiMeshes.

**VICTUS takeaway:** preserve spatial clusters. Do not merge an entire forest into one unbounded batch. Keep cluster bounds tight, expose visible-instance budgets, and update instance data in contiguous buffers.

References: [Godot MultiMesh performance](https://docs.godotengine.org/en/stable/tutorials/performance/using_multimesh.html), [MultiMesh class](https://docs.godotengine.org/en/stable/classes/class_multimesh.html).

## Target architecture

### 1. Species assets

Introduce a reusable vegetation species asset, separate from terrain placement. A species definition should reference:

- Near representation: one or more 3D meshes and their authored/imported LODs.
- Mid representation: simplified mesh, crossed cards or a compact cluster mesh.
- Far representation: camera-facing or octahedral impostor atlas where appropriate.
- Materials: alpha-cutout policy, two-sided shading, wind response, subsurface/translucency parameters and shadow policy.
- Placement defaults: density, scale range, slope and height ranges, terrain-layer/biome masks, random rotation and seed.
- Runtime policy: per-instance fade range, collision mode, interaction radius, shadow distance, streaming priority and quality-tier overrides.
- Provenance: creator, source URL, exact licence, modifications and included file hashes.

A species may omit a representation when it does not make sense. Grass does not need a tree impostor. A large tree should have useful 3D LODs and a far representation.

### 2. Representation pipeline

Use one species and one stable placement set across representation changes:

- **Near:** full 3D geometry with authored LODs, normal maps and high-quality leaf materials.
- **Mid:** lower-poly mesh or compact card cluster. Blend between tiers using a stable transition, not a hard pop.
- **Far:** 2D billboard/impostor for large silhouettes such as trees and dense shrubs. Use atlas views and appropriate mipmaps.
- **Ground cover:** alpha-clipped cards or thin 3D blades selected per species and quality tier. Avoid transparent overdraw where alpha clipping is sufficient.

The renderer should select representation by projected size and quality policy, not only raw distance. Preserve temporal stability and avoid rapid LOD oscillation.

### 3. Placement and authoring

Retain the existing deterministic scatter and terrain splat integration as the baseline. Extend it in stages:

- Species palette with multi-select painting, erase, replace, density adjustment and randomized brush strokes.
- Per-species density maps and exclusion masks, plus slope, altitude, surface material and biome filters.
- Deterministic blue-noise/Poisson-style placement option to reduce visible grid structure while retaining reproducibility.
- Manual placement and protected instances for authored set dressing.
- Non-destructive placement data so changing a species asset does not destroy terrain edits.
- Undo/redo and save/load tests for all foliage authoring operations.

### 4. Rendering and performance

- Keep instances spatially partitioned by terrain chunk and species. Add tighter cluster bounds and per-instance fade inside visible clusters.
- Keep instance transforms and per-instance parameters in contiguous GPU-friendly buffers. Avoid one ECS entity or draw call per plant.
- Use frustum and occlusion culling, projected-size LOD, hysteresis and cross-fades.
- Add visible-instance budgets and separate density controls for ground cover, shrubs and trees.
- Use mesh LODs for 3D representations and impostors only where the silhouette and lighting remain acceptable.
- Avoid expensive real-time collision for grass. Use no collision by default for small plants, simplified collision for selected shrubs and authored/low-density collision for trees.
- Profile CPU scatter rebuilds, upload cost, vertex cost, alpha overdraw, shadow cost and memory independently on real GPUs. Lavapipe results are not hardware performance evidence.

### 5. Wind and interaction

Wind should be a shared environment field, not a unique CPU update for every plant:

- Global direction, strength, gust envelope and optional spatial variation.
- Per-species stiffness, amplitude, frequency and phase variation.
- Vertex shader deformation using authored vertex weights or a vertex colour channel.
- Trunk/root stability with stronger motion at leaf tips.
- Optional interaction impulses for player/vehicle contact, with bounded local updates.
- Wind must be disabled or reduced by quality tier and must not invalidate static instance bounds without conservative deformation bounds.

### 6. Environment and biomes

Foliage is not the whole environment. The library and authoring tools should also cover ground litter, roots, vines, fallen branches, logs, rocks, moss, flowers and dead vegetation. Biomes should be data-driven combinations of species, terrain-layer masks, density curves, altitude, slope and climate parameters. Procedural generation must remain seed-stable and allow artists to override individual areas.

## First-party vegetation library

Build a dedicated CC0 pack using the existing `tools/library` pipeline conventions. Do not add marketplace assets unless their exact licence permits redistribution in this repository. Every asset needs a catalogue entry, preview, source/provenance record and reproducible build step.

Initial coverage should include:

- Ground cover: several grass silhouettes, dry grass, sedges, clover and small flowering plants.
- Ferns and broadleaf plants: fern, hosta-like broad leaves, weeds and saplings.
- Shrubs: low dense shrub, branching bush, flowering shrub and dead/dry bush.
- Trees: young broadleaf, mature broadleaf, conifer and palm, each with sensible LODs.
- Forest floor: leaf litter, twigs, roots, fallen branches, logs, mossy stones and small rocks.
- 2D assets: individual alpha cards, crossed-card clumps, foliage atlas sheets and tree impostor atlases.
- Materials: leaf/grass base colour, normal and ORM maps, alpha masks and wind masks at multiple texture sizes.

Asset tiers should include lightweight variants for lower-end hardware and high-detail variants for close-up scenes. Prefer shared atlases and material reuse to reduce draw calls and texture memory.

## Implementation sequence

1. **Audit and instrumentation:** trace the current terrain scatter, retained instance-group renderer, quality settings, editor authoring, serialization and asset import path. Add foliage-specific counters and a repeatable dense-forest benchmark scene before changing runtime behaviour.
2. **Species and asset pipeline:** define the species asset format and importer metadata. Build the first CC0 grass, fern, shrub and tree assets, with previews, LODs and catalogue integration.
3. **Authoring:** add species palette, brush paint/erase/replace, filters, density controls and undo/redo. Keep terrain splat painting as one placement mask source.
4. **Renderer:** improve cluster bounds, per-instance fade, representation LOD transitions and density budgets. Add GPU-side wind with stable bounds.
5. **Biomes and interaction:** add biome presets, deterministic distribution, local interaction response and optional simplified collision.
6. **Production validation:** add low/medium/high/ultra reference scenes, benchmark reports, visual comparisons, streaming tests and real-device captures.

Do not mark a phase complete because the editor displays the controls. The runtime, serialization, asset pipeline, tests and performance evidence must all work.

## Required acceptance tests

- Same seed, same terrain and same species settings produce byte-stable placement data.
- Painting or sculpting one terrain region rebuilds only affected foliage clusters.
- Painting, erasing, replacing and undo/redo preserve unrelated species and manual overrides.
- Two adjacent terrain chunks do not create visible placement seams or density discontinuities.
- Representation transitions do not visibly pop or flicker under camera movement.
- Per-instance fade and cluster culling remain correct when the terrain is translated or rotated.
- Wind is deterministic for a given time/seed, has conservative bounds and works on Vulkan, Metal and GLES paths.
- Shadow, collision and density policies can differ by species and quality tier.
- A dense benchmark reports instance count, visible count, draw/cluster count, CPU update time, GPU time where available, overdraw proxy and memory.
- The terrain/vegetation sample opens and runs on every supported target; unsupported features degrade cleanly.

## Non-goals

- One enormous unculled forest batch.
- One scene entity and draw call per blade of grass.
- Requiring Nanite, hardware ray tracing or a single GPU vendor.
- Treating a billboard as a fully lit 3D tree.
- Replacing terrain splat painting or breaking existing `.vterrain` assets.
- Importing third-party vegetation without redistribution rights.
