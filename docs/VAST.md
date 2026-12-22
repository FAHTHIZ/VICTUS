# Gamut VAST — Virtualized Geometry

**Status:** Provisional technology name, approved for use as the working name.
**Underlying architecture:** ADR-0610, “Virtualised geometry, part 1: cluster hierarchy and per-view cut.”
**Scope:** Gamut-owned virtualized geometry and its rendering pipeline.

## Name

**Gamut VAST** means **Virtualized Adaptive Surface Technology**.

Use **VAST** as the technology/product-facing name in documentation, Studio labels, demos and future release notes. Use the existing internal identifier virtual_geometry or other precise identifiers where they fit C++ naming conventions. Do not perform a broad mechanical rename of code, serialized data, assets or public APIs merely to make the acronym appear everywhere.

VAST is intended to make very dense geometry practical across large and detailed environments by selecting geometric detail at cluster granularity for each view. Its long-term ambition is scalable, high-detail environment rendering with controlled geometric error, robust transitions and efficient GPU execution.

## Relationship to the existing implementation

ADR-0610 is the technical source of truth for the current first milestone. It describes a cluster hierarchy, simplification/error propagation, per-view cuts, crack-prevention constraints, culling, validation and serialization.

The ADR explicitly records that its first implementation is a data structure and CPU-side cut—not yet a complete GPU-rendered virtual geometry system. Preserve that distinction in all documentation and claims. Do not describe VAST as feature-complete, Nanite-equivalent, GPU-driven, production-ready or hardware-validated until the relevant implementation and evidence actually exist.

Continue incrementally from the existing renderer and pinned meshoptimizer dependency. Do not rewrite working renderer infrastructure or replace existing mesh LOD paths prematurely. Existing LODs remain valid fallbacks and may coexist with VAST during rollout.

## Engineering direction

The implementation roadmap should proceed through measured, reviewable stages:

1. **Geometry build and hierarchy:** Define cluster data, adjacency/boundary rules, simplification constraints, conservative bounds and monotonic geometric error. Validate degenerate, thin, disconnected and high-curvature geometry.
2. **Per-view cut:** Select clusters using projected screen-space error and conservative visibility tests. Support independent views/cameras without shared traversal state.
3. **Crack-free guarantees:** State the exact invariant that makes mixed-resolution neighboring clusters watertight. Test all hierarchy transitions, group boundaries, UV/normal seams and difficult topology; do not rely on visual inspection alone.
4. **Asset pipeline:** Cook, version, serialize, validate, cache and incrementally rebuild cluster data. Define fallback behavior for old assets and unsupported meshes.
5. **Renderer integration:** First connect the cut to the existing indirect-draw path, then evaluate GPU/compute selection and hierarchical culling against measured CPU and GPU costs.
6. **Streaming and residency:** Define page/cluster residency, prioritization, missing-data fallback, memory budgets, asynchronous upload and interaction with world streaming.
7. **Production validation:** Measure visual error, cracks, cluster count, build time, selection time, CPU/GPU time, memory, streaming stalls and triangle throughput on real target GPUs and representative environments.

Keep skinned, morphing or otherwise deforming geometry on supported fallback paths until a correct deformation-aware error/bounds strategy is designed and validated.

## Naming and claims

- The canonical name is **Gamut VAST**; spell it exactly this way.
- The expansion is **Virtualized Adaptive Surface Technology**.
- “Nanite-style” may be used as an explanatory comparison, not as a claim of equivalence or compatibility.
- Keep implementation status, platform support and benchmark claims tied to current tests and hardware evidence.
- Record substantial architectural changes in the Technology Decisions document and update the component matrix, known limitations and roadmap as evidence changes.

## Relationship to A.R.C. and other Gamut technologies

Gamut already has a separately named in-house technology/system referred to by the owner as **A.R.C.** Treat it as an existing Gamut name: inspect the current repository, code, documentation and decision records to establish its exact spelling, expansion, purpose, ownership and maturity. Preserve its identity. Do not invent an expansion, rename it, merge it into VAST or imply that VAST replaces it.

Maintain a small, accurate registry of Gamut's first-party named technologies as their identities are verified. Each entry should state its purpose, owner/module, public-facing name, implementation status and evidence. Keep distinct technologies distinct; connect them only where an actual technical integration exists.

## Agent instruction

The engine-wide session should pick up this naming decision when it next syncs the repository. Continue the existing engine-wide research/audit before committing to broad implementation changes. Treat this file as naming and direction guidance, not permission to skip architecture review, rewrite systems or claim unfinished capabilities.
