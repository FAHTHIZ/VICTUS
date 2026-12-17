# VICTUS Vegetation Library

**Status: asset pack not yet generated.** This directory is the target location for first-party vegetation assets. The architecture and build requirements are in [docs/VEGETATION.md](../../docs/VEGETATION.md).

## Requirements

- First-party assets are CC0-1.0, with the licence and source/provenance recorded per catalogue entry.
- Each model ships with a preview image, useful LODs, sane pivots and scale in metres, and material names that communicate their purpose.
- Where relevant, ship 3D near/mid meshes, 2D cards or impostors, alpha masks, wind masks and lightweight variants.
- Reuse shared texture atlases and materials where possible. Avoid one unique 4K texture set per small plant.
- All outputs must be reproducible from a script under `tools/library`, and `--check` must detect drift.
- Generated assets must be imported by VICTUS, appear in the Studio Asset Store, and be usable by the terrain foliage workflow.

## Initial pack

Ground cover: meadow grass, tall grass, dry grass, sedge, clover, small wildflowers.

Plants: fern, broadleaf ground plant, weed, sapling.

Shrubs: low shrub, dense branching bush, flowering shrub, dead bush.

Trees: young broadleaf, mature broadleaf, conifer and palm.

Forest floor: leaf litter, twigs, roots, fallen branches, logs, mossy rocks and small stones.

2D library: grass cards, crossed-card clumps, broadleaf cards, shrub cards, tree impostor atlases.

Do not mark an item as shipped until its source, generated files, preview, catalogue entry and import validation are committed.
