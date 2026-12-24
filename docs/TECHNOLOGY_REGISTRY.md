# Gamut technology registry

> Author's note: every engine eventually starts naming its subsystems in capital letters. This page
> exists so that we at least know which of ours are real, which are half-built, and which are a
> name I liked on a Tuesday.

This is the list of Gamut's first-party named technologies. Being listed here says nothing about
maturity. Check the status column and the evidence behind it.

| Name | Meaning | Scope | Status |
|---|---|---|---|
| Gamut VAST | Virtualized Adaptive Surface Technology | Virtualised geometry: cluster hierarchy, per-view detail selection, crack-free transitions, later GPU selection and streaming | Adopted. The renderer draws a CPU-selected cluster cut (ADR-0700 to ADR-0702, ADR-0704). GPU selection and hardware validation are still to come. See [VAST](VAST.md). |
| A.R.C. | Not defined yet | A physics research track. Its first stage is articulated ragdolls on Jolt (ADR-0091) | Existing name. The full scope and the expansion still need to be written down. Until then, don't treat A.R.C. as only the ragdoll work. |
| MIMIC | Not defined yet | Digital humans: the MakeHuman-based generator in `engine/human` (ADR-0423, ADR-0425, ADR-0584) and MIMIC Human, the scan-derived base model in `engine/anatomy` (ADR-0610) | Existing name. M1 is implemented and tested (`tests/anatomy/mimic_tests.cpp`, `tools/anatomy/verify_mimic_mhr.py`). Not production ready; see the [MIMIC roadmap](MIMIC_ROADMAP.md). |
| Gamut GI | Global Illumination | A possible umbrella for baked lightmaps, probes, screen-space diffuse GI (ADR-0564) and any future world-space solution | Proposed. These techniques have very different limits, so the name should not suggest one finished GI system. |
| Gamut FUSION | None | A possible layer that coordinates geometry, visibility, lighting and streaming, if research shows one is needed | Exploratory. No implementation and no accepted ADR. It may well be retired. |

## Rules for names

- Keep names that already appear in accepted ADRs. Don't make up expansions for them.
- A new name is a proposal until its scope and implementation are agreed.
- Keep internal module and API identifiers precise. Renaming code, file formats or public APIs to
  match a brand needs a versioned migration and a real reason.
- Every change to this table cites the implementation, ADR, tests, benchmarks or hardware run that
  supports it.

Status words: adopted (the name is approved, the work may be unfinished), existing (the name is in
the records but its scope still needs writing down), proposed (a candidate only), and validated (only
with named tests, benchmarks and hardware).
