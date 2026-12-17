# VICTUS Vegetation and environment system

**Status: existing runtime scatter plus committed starter assets; the full species renderer and authoring workflow remain planned.** See [the production specification](VEGETATION_PRODUCTION_SPEC.md) for the complete asset, authoring, rendering, biome, wind, quality and validation requirements.

## Current implementation boundary

The engine already has terrain splat layers, deterministic terrain-aware foliage scatter, chunk-local retained instance groups, LOD selection and culling. The starter library now adds three original CC0 OBJ blockout meshes (grass, fern, sapling), three SVG 2D card sources and a separate machine-readable catalogue under `library/vegetation/`.

The three OBJ starter models are now published in the first-party VICTUS Asset Store catalogue and can be installed into a project through the existing OBJ model-import path. They remain intentionally simple blockout geometry, not final high-definition models, and are not yet connected to species-based runtime rendering. The SVG cards remain source artwork pending raster/texture import support. No runtime wind, 2D/3D transitions, species brush workflow, biome authoring or per-instance fade is claimed as implemented.

## Architecture direction

Keep terrain splat painting and existing deterministic scatter compatible. Introduce reusable species definitions with stable IDs and near/mid/far representations. Place instances in bounded terrain-chunk/species clusters, use projected-size LOD with hysteresis, per-instance fade, density and shadow budgets, alpha-clipped cards with coverage-preserving mipmaps, and GPU-side wind with conservative bounds.

The authoring workflow should include species palette, paint/erase/replace/density/smooth tools, terrain and biome filters, blue-noise placement, manual protected instances, non-destructive regeneration and stroke undo/redo. Biomes should combine species, terrain layers, slope, altitude, moisture and seasonal variants. Include forest-floor assets, roots, vines, logs, rocks, reeds, litter and dead vegetation, not only green plants.

## Engine comparison takeaways

- Unreal-style reusable foliage types and per-species placement/scalability policies.
- Unity-style authored 3D-to-billboard transitions, with explicit billboard lighting and shadow limitations.
- Godot-style spatially partitioned instance batches with tight bounds, rather than one enormous forest batch.

These are design references, not copied implementations. The production specification defines the acceptance gates and full coverage checklist.
