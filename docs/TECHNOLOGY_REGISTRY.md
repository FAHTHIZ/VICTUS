# Gamut technology registry

**Purpose:** A single index of Gamut's first-party named technologies and working names. This registry distinguishes established names from proposals; an entry here does not imply that the system is complete or production-ready.

**Naming rule:** Preserve names already used in accepted architecture decisions. Do not invent acronym expansions. New names remain proposals until their scope and implementation are agreed. Keep public-facing names consistent, but retain precise internal module/API identifiers where appropriate.

## Named technologies and systems

| Name | Meaning / expansion | Intended scope | Current evidence and status |
|---|---|---|---|
| **Gamut VAST** | **Virtualized Adaptive Surface Technology** | Virtualized geometry: cluster hierarchy, per-view detail selection, crack-free transitions, and eventual GPU-driven rendering and streaming. | **Working name adopted.** See [VAST](VAST.md) and [ADR-0610](TECHNOLOGY_DECISIONS.md). The current documented foundation is a CPU-side hierarchy and cut; renderer integration and GPU validation remain future work. |
| **A.R.C.** | Expansion not yet established in the inspected records; do not guess. | Existing Gamut-named physics/research workstream. Its first explicitly titled stage is articulated ragdolls on Jolt. | **Existing name; scope needs owner/agent confirmation.** See [ADR-0091](TECHNOLOGY_DECISIONS.md), which also points to the A.R.C. research register. Preserve the name and investigate the full intended scope before redefining it. |
| **Gamut GI** | Global Illumination | Proposed umbrella identity for Gamut's indirect-lighting technologies: baked lightmaps, probes/irradiance volumes, screen-space diffuse GI and any future world-space radiance solution. | **Proposed name, not yet an adopted product/technology label.** Relevant existing work includes [ADR-0564](TECHNOLOGY_DECISIONS.md) (screen-space diffuse GI) and the lightmap decision recorded in the same document. These techniques have different capabilities and limitations; do not present the umbrella as one unified or complete GI solution. |
| **Gamut FUSION** | No expansion assigned. | Proposed name for a possible future rendering integration/coherence layer, if research identifies a distinct system that coordinates geometry, visibility, lighting, streaming and rendering paths. | **Exploratory proposal only.** No separate implementation or accepted architecture decision is established by this entry. Do not create an artificial subsystem merely to justify the name. |
| **MIMIC** | Expansion not yet established in the inspected records; do not guess. | Existing owner-given name for Gamut's digital-human work: `engine/human` (MakeHuman-based generator, ADR-0423, ADR-0425, ADR-0584) and **MIMIC Human**, the scan-derived base model in `engine/anatomy` (ADR-0610), with eyes, mouth interior, materials, correctives, LODs, Creator integration and grooming to follow. | **Existing name.** MIMIC Human M1 implemented: `tests/anatomy/mimic_tests.cpp` (9 cases) and `tools/anatomy/verify_mimic_mhr.py` (bake matches MHR's reference runtime to 0.0004 mm). Not production-ready; open milestones in [MIMIC_ROADMAP](MIMIC_ROADMAP.md). |

## Agent instructions

1. Read this registry before introducing, renaming or documenting a first-party Gamut technology.
2. Keep **adopted**, **existing-but-unverified**, and **proposed** names visibly distinct.
3. For A.R.C., inspect its research register, code, docs and accepted decisions; establish the owner's intended expansion and full scope without guessing. Do not conflate the A.R.C. workstream with only its first ragdoll milestone.
4. For Gamut GI, inventory and map the existing lighting techniques and their limitations before adopting the umbrella name in APIs, Studio or marketing. In particular, distinguish screen-space GI from persistent world-space indirect lighting.
5. For FUSION, research whether a genuinely distinct integration system is warranted. It may remain only a proposal or be retired; do not add architecture solely to fit a name.
6. Every registry update should cite the relevant implementation, ADR, tests, benchmarks or hardware evidence. A name is not a maturity claim.
7. Do not mechanically rename internal code, serialized formats, assets or public APIs solely to match a brand name. Use versioned migrations and compatibility review when a real rename is justified.

## Status vocabulary

- **Adopted / working name:** approved naming direction; implementation may still be incomplete.
- **Existing / needs verification:** name already appears in project records, but intended scope or expansion needs confirmation.
- **Proposed:** candidate only; no implementation or commitment implied.
- **Implemented / validated:** use only with specific test, benchmark and hardware evidence, and state exactly what was validated.
