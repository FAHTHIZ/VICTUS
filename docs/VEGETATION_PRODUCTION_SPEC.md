# Vegetation production specification

> Author's note: This is the target, not the current state. It describes what a finished vegetation
> pipeline has to do, so that nothing gets called finished early.

This document expands the vegetation brief into a complete production checklist. It describes target behaviour; it does not imply that unimplemented runtime features already exist.

## Species and representation contract

A species is a reusable asset definition, not an entity-per-plant. It owns a stable ID, display name, category, source/licence, pivot, physical dimensions, default scale range, material set, wind response, collision policy, placement constraints, quality overrides and representation references.

Representations are optional by species:
- Near: full 3D mesh, authored normals/tangents, material maps and one or more LODs.
- Mid: simplified mesh, merged clump or crossed-card cluster.
- Far: camera-facing, fixed-view or octahedral impostor atlas where silhouettes justify it.
- Ground cover: 2D cards, crossed cards or thin 3D blades selected by target hardware and projected size.

All tiers share the same species ID and placement identity. LOD transitions use hysteresis and stable dithering/cross-fade where supported. Never switch a tree to a billboard without considering shadow, lighting and view-angle limitations.

## Asset authoring requirements

Every production species should have real-world scale in metres, consistent ground pivot, correct axes and documented bounds; clean topology and normals; base colour, normal and ORM maps where justified; alpha-coverage mipmaps for cards; optional translucency/subsurface; wind masks and conservative deformation bounds; LOD budgets, collision and shadow policies; preview renders; exact provenance/licence and output hashes; low/medium/high variants; and growth, colour and health variations without obvious repetition.

## Environment coverage

Cover meadow/tall/dry grasses, sedges, clover, moss, flowers, weeds, broadleaf plants, fern families, saplings, brambles, varied shrubs, young/mature broadleaf trees, conifers, palms, dead trees, vines, reeds, cattails, leaf litter, needles, cones, twigs, roots, exposed root plates, fallen branches, logs, stumps, stones, gravel and soil clumps. Prioritise coherent biome packs over unrelated one-off models.

## Placement and authoring UX

Extend deterministic terrain scatter with a searchable species palette, multi-species brushes, paint/erase/density-adjust/replace/smooth/sample tools, brush radius/falloff/spacing/jitter, terrain-layer/slope/altitude/normal/biome/moisture/exclusion filters, blue-noise placement, stable chunk-local IDs, manual protected instances, non-destructive regeneration, stroke-level undo/redo, save/load, copy/paste and estimated instance/memory cost before committing strokes.

## Rendering and materials

Support per-species and per-tier density, draw/shadow/collision/update budgets; spatial partitioning by terrain chunk and species; tight bounds; per-instance fade; projected-size LOD with hysteresis; alpha clipping and coverage-preserving mipmaps; two-sided leaf shading and optional translucency; GPU vertex wind; conservative animated bounds; simplified wind shadows; GPU instancing/indirect submission where supported; graceful fallback to retained instance groups; and streaming/memory budgets for meshes, cards, textures and impostors.

## Wind and interaction

Use a shared wind field with direction, strength, gust envelope and optional spatial variation. Species parameters control stiffness, amplitude, frequency and phase. Roots/trunks remain stable while tips move. Quality tiers may simplify or disable wind. Character and vehicle responses are local and bounded: grass bends, shrubs receive simple impulses, and trees use subtle response only when affordable. Avoid per-instance CPU animation.

## Biomes and seasons

Biome presets are data-driven mixtures with density curves and constraints. Initial presets: temperate meadow, temperate broadleaf forest, conifer forest, tropical understory, wetland/reeds, dry scrub and alpine edge. Parameters include elevation, slope, moisture, temperature band, soil/terrain layers and transition width. Generation is deterministic and artist-overridable. Seasonal states include leaf-on/off, dry grass, autumn colour and snow coverage as material/variant parameters, preserving hand-authored exclusions and protected placements.

## Quality and performance

Define Low/Medium/High/Ultra profiles with independent budgets for visible instances, clusters, shadow casters, texture resolution, impostor distance, wind complexity, interaction radius and collision. Benchmark CPU scatter/rebuild, upload bandwidth, draw submission, vertex cost, alpha overdraw, shadow passes, memory and streaming separately. Report hardware, API, resolution, camera path and warm-up; software rendering is not physical-GPU evidence.

## Validation gates

1. Validate import, scale, pivots, bounds, material slots, alpha edges, LOD order, licence and hashes.
2. Same seed/settings/terrain produce identical placement IDs and transforms.
3. Paint/erase/replace/undo/redo/save-load preserve unrelated species and manual overrides.
4. Only affected terrain chunks rebuild; adjacent chunks show no seams.
5. LOD transitions, fade, shadows, wind bounds and rotated terrain remain stable.
6. Benchmarks report CPU, GPU where available, memory, overdraw proxy and instance/cluster counts.
7. Old `.vterrain` files load unchanged; missing optional tiers fall back safely.
8. Catalogue references existing files; every shipped asset has preview, provenance and explicit licence.

## Delivery phases

- A: species schema, starter assets, catalogue validation and import smoke test.
- B: species palette and brush editing with undo/redo and serialization.
- C: renderer LOD/fade/density improvements and wind.
- D: biome authoring, seasonal variants and local interaction.
- E: complete first-party biome packs, benchmark scenes and hardware validation.
