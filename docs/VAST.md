# Gamut VAST: virtualised geometry

> Author's note: yes, it is an acronym, and yes, I picked the words after the letters. VAST stands
> for Virtualized Adaptive Surface Technology. If you need it to mean "Very Annoying Seam
> Testing" during a debugging session, nobody will stop you.

VAST is the name for Gamut's virtualised geometry: meshes split into clusters, arranged in a
hierarchy, with each view picking the level of detail it needs cluster by cluster instead of mesh by
mesh. The goal is dense environments with a controlled geometric error and no visible popping or
cracks.

Code and serialised data keep the precise identifier `virtual_geometry`. VAST is the name used in
docs, Studio labels, demos and release notes. There is no plan to rename code or file formats to
match the acronym.

## Where it stands

The decision records are the source of truth:

| ADR | What it added |
|---|---|
| ADR-0700 | Cluster hierarchy, error propagation and a per-view cut on the CPU |
| ADR-0701 | The scene renderer draws the cluster cut |
| ADR-0702 | Clusters are cooked with imported models (`virtual_geometry` import setting, off by default) |
| ADR-0704 | Frustum and cone culling for the camera passes |

What it does not do yet, from [Known limitations](KNOWN_LIMITATIONS.md): the cut is a linear CPU
scan over every cluster (about 0.3 to 0.8 ms for 30,000 clusters on two cores), not a GPU pass with
hierarchical culling. Shadows and planar reflections draw the unculled cut. Skinned and morphing
meshes are refused, simplification near complex vertices can fold a triangle pair, and it has only
been validated on lavapipe.

So please don't call it Nanite-equivalent, GPU-driven or production ready. "Nanite-style" is fine as
a comparison that helps people picture it.

## Next steps

Each stage gets measured before the next one starts:

1. Geometry build and hierarchy: cluster data, boundary rules, simplification constraints,
   conservative bounds and a monotonic error. Tested against degenerate, thin, disconnected and
   high-curvature meshes.
2. Per-view cut: projected screen-space error and conservative visibility, with independent views
   that share no traversal state.
3. Crack-free transitions: a written invariant for why neighbouring clusters at different
   resolutions stay watertight, with tests at group boundaries and UV and normal seams. Eyeballing
   it does not count.
4. Asset pipeline: versioned, validated, cached and incrementally rebuilt cluster data, with a
   fallback for old assets.
5. GPU selection and hierarchical culling, compared against the CPU cost measured today.
6. Streaming and residency: page residency, priorities, memory budgets and asynchronous upload that
   cooperates with world streaming.
7. Validation on real GPUs and real scenes: visual error, cracks, build and selection time, memory
   and streaming stalls.

Deforming geometry stays on the regular LOD path until there is a deformation-aware error and
bounds scheme that has been tested. Existing mesh LODs remain a valid fallback throughout.

Other named Gamut technologies are listed in the [technology registry](TECHNOLOGY_REGISTRY.md).
