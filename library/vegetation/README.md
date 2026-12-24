# Gamut Vegetation Library

> Author's note: Three blockout meshes and three foliage cards. Modest, I know. They exist to test
> the pipeline, not to win art awards.

**Status: starter source assets committed; runtime integration is not yet complete.**

This folder now contains a small, original CC0 starter set: three low-poly OBJ blockout meshes and three scalable SVG foliage cards. They are intentionally modest prototypes for validating import, pivot, material and representation workflows. They are not being presented as finished high-definition vegetation.

## Contents

- `models/grass_tuft.obj`: ground-contact grass clump.
- `models/fern_starter.obj`: fern silhouette blockout.
- `models/sapling_starter.obj`: stylised young broadleaf tree blockout.
- `cards/grass_card.svg`, `fern_card.svg`, `broadleaf_card.svg`: transparent 2D source cards.
- `catalogue.json`: stable IDs, formats, categories, representation tiers, bounds and licence metadata.

All source assets in this starter pack are original Gamut work and CC0-1.0. The three OBJ meshes are listed in the first-party Gamut Asset Store catalogue and can be installed into projects through the existing OBJ importer. The SVGs remain source artwork, not yet engine-ready texture atlases. OBJ meshes have no final PBR texture sets, authored LODs or production wind masks.

## Required next asset tiers

Expand coverage to meadow/tall/dry grass, sedge, clover, flowers, weeds, broadleaf ground plants, multiple fern types, saplings, dense and flowering shrubs, mature broadleaf trees, conifers, palms, dead trees, vines, roots, leaf litter, twigs, logs, rocks, moss and forest debris. Each species should include appropriate near/mid/far representations, material maps, preview, collision policy, wind mask, scale/bounds and provenance.

See [VEGETATION.md](../../docs/VEGETATION.md) and [VEGETATION_PRODUCTION_SPEC.md](../../docs/VEGETATION_PRODUCTION_SPEC.md).
