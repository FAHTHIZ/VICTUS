# Gamut agent instructions

## Temporary urgent mission handoff

**If `AGENT_MISSION.md` exists, every active agent session must immediately sync the latest `main`, read that file in full, and acknowledge it in `AGENT_MISSION_ACKS.md` before doing unrelated work.** The coordinator must notify every active session through the available orchestration controls and reconcile acknowledgements against the active-session list. Do not delete the mission after only one session reads it. Delete `AGENT_MISSION.md`, `AGENT_MISSION_ACKS.md`, and this temporary hook only after every active session has acknowledged and the first real Kaggle NVIDIA T4 workload is verified running, as directed by the mission. If sessions cannot be enumerated or notified, leave the mission in place and report the limitation.

The durable priority is adoption, not feature count: continuously identify and close the highest-impact gaps that prevent serious developers from building complete, complex and visually demanding games with Gamut. Inspect the actual engine and workflows, implement integrated vertical slices, validate them with meaningful tests and real hardware where required, update limitations honestly, and commit/push focused work to `main`. Reassess and repeat; do not wait for another user prompt after finishing one task. Never overstate maturity or claim production readiness without evidence.

## Mandatory strategic context

Before substantial engine work, read:

- [Engine ownership and component research programme](docs/ENGINE_OWNERSHIP_AND_RESEARCH.md)
- [Engine component inventory and ownership matrix](docs/ENGINE_COMPONENT_MATRIX.md) (first deliverable, 2026-12-19)
- [Gamut VAST — Virtualized Geometry](docs/VAST.md) (canonical working name and engineering direction; preserve and independently document existing named systems such as A.R.C.)
- [First-party technology registry](docs/TECHNOLOGY_REGISTRY.md) (canonical names, proposals, scope and evidence; read before naming or renaming systems)
- [Known limitations](docs/KNOWN_LIMITATIONS.md)
- [Third-party software, assets and licensing](docs/THIRD_PARTY_AND_LICENSES.md)
- [Technology decisions](docs/TECHNOLOGY_DECISIONS.md)
- [Roadmap](ROADMAP.md)
- [Contributing](CONTRIBUTING.md)

The ownership/research programme applies to the whole engine, not only MIMIC. The current inventory includes all 34 `engine/*` modules plus Gamut Studio, platform adapters, tools, build/release infrastructure, tests, benchmarks, sample projects and shipped assets. Re-check the live repository tree rather than relying on a stale list.

## Current strategic task: engine-wide research and ownership audit

Carry out the research programme in `docs/ENGINE_OWNERSHIP_AND_RESEARCH.md`. Do not stop at MakeHuman or character creation. Audit each subsystem and its important dependencies. Use the strongest/highest-capability reasoning model available in this agent environment for research and architecture work; use specialist sub-agents for independent workstreams when available, then reconcile the results. Record the actual model/tool used; never imply access to unavailable models or tools.

The first deliverable is a sourced, dated component inventory and ownership matrix. Inspect implementation, public API, tests, benchmarks, data formats, serialization, Studio integration, script bindings, platform support and dependency versions. Compare current best-in-class systems using primary documentation, source code, release notes and relevant technical papers. Use model output to generate hypotheses and challenge designs, not as sole evidence. Validate claims with code, tests, prototypes, benchmarks or hardware captures.

For each component, decide whether Gamut should own the implementation, own an abstraction and retain a proven backend, extend upstream, or deliberately keep the dependency. Explain the decision and its maintenance/security/licensing cost. Do not assume that replacing every external library is safer or better.

## MIMIC / MakeHuman direction

MakeHuman currently provides CC0 assets and data used by the human generator. The upstream MakeHuman application code is AGPL-3.0 and is not included; see the exact entries in `docs/THIRD_PARTY_AND_LICENSES.md`. Do not describe the existing CC0 asset use as a licence violation.

The strategic opportunity is to evolve MIMIC into a Gamut-owned digital-human system: original base mesh/topology, phenotype and parameter model, morph/deformation data, rig and weights, facial system, materials, hair/groom integration, clothing/attachments, LODs and a first-party Studio workbench. Research this properly before committing to a design. Keep MakeHuman import compatibility as an optional transition/interchange path while a first-party vertical slice is developed and validated. Do not make MakeHuman modifier names, topology or data layout the permanent internal contract.

## Engineering guardrails

- No wholesale rewrites or simultaneous replacement of foundational dependencies.
- Do not copy proprietary source, assets or undocumented internals from other engines. Learn from public research and observable behavior; implement original Gamut code.
- Never create homegrown cryptography or security-sensitive protocols for the sake of ownership.
- Preserve project, asset, save, plugin and export compatibility with versioned migrations.
- Keep dependencies pinned, hash-verified, licensed and documented. Maintain adapters around replaceable third-party implementations.
- Establish before/after correctness and performance evidence. Never claim a test, benchmark or device run happened unless it actually did.
- Write/update ADRs for architectural choices and update limitations, dependency records, roadmap and changelog when the implementation changes.
- Report uncertainty, missing hardware validation and unverified assumptions plainly.

For a small bug fix, do the focused inspection and tests needed; do not mechanically repeat the entire engine audit. For a major subsystem redesign, complete that subsystem's research and ownership assessment before implementation.
