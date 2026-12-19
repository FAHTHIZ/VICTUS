# Engine ownership and component research programme

**Status:** Strategic engineering policy  
**Baseline reviewed:** `main` at `2c6d16a71824bdfda9bf58905afed4167592c725` (2026-12-19)

This document sets the direction for long-term VICTUS development: build and own the capabilities that define VICTUS, understand every engine subsystem deeply, and avoid becoming permanently dependent on another project's data model, authoring workflow or product roadmap.

This is an independence strategy, not a rule to rewrite every dependency. A first-party implementation is valuable only when it gives VICTUS better control, integration, performance, portability, safety or product differentiation at a maintainable cost.

## 1. Strategic direction

VICTUS should increasingly own its complete game-development experience: engine architecture, project and asset formats, runtime integration, Studio workflows, and the high-value systems that make the engine distinct.

For each subsystem, ask:

> We currently rely on this external project, library, dataset, format or workflow. What would it take to build a VICTUS-native system that serves our requirements better and remains maintainable over the long term?

Do not accept an upstream implementation as the permanent design simply because it is already integrated. Study it, understand its trade-offs, identify what is genuinely excellent, then decide whether VICTUS should adopt the approach, wrap it, extend it, replace it, or build an original system.

The goal is not to copy Unreal, Unity, Godot or any other engine. Study strong systems to learn their architecture, workflows, algorithms, failure modes and measurable results. VICTUS must develop its own architecture and product identity.

## 2. Immediate example: MIMIC and MakeHuman

The current `engine/human` implementation uses MakeHuman's CC0 hm08 base mesh, macro/detail targets, modifier data, rig/weights and facial pose assets. It also supports MakeHuman-style `.mhm` configuration and maps generated characters into the VICTUS Humanoid skeleton.

This is a useful foundation and the asset licensing is recorded in [THIRD_PARTY_AND_LICENSES.md](THIRD_PARTY_AND_LICENSES.md). The MakeHuman application code is AGPL-3.0 and is not included. The bundled assets are recorded as CC0-1.0. This is not an identified licence violation or a reason to discard the current implementation.

The long-term limitation is architectural and strategic: MIMIC's current generation path is coupled to MakeHuman's base topology, target library, modifier semantics and rig data. That constrains how freely VICTUS can evolve its own topology, deformation model, authoring experience and character pipeline.

### First-party MIMIC direction

Research and design a VICTUS-owned digital-human creation stack, with original, documented data contracts and a migration path:

1. **Original base body and topology:** a production-suitable VICTUS base mesh/topology strategy, with predictable edge flow, UVs, material regions and deformation across a useful range of body and facial forms.
2. **Parametric phenotype model:** VICTUS-owned parameters, constraints, presets and a stable mapping from user-facing controls to deformation data. Do not make MakeHuman modifier names the permanent internal API.
3. **Morph and deformation system:** original shape targets and/or a researched procedural deformation approach, corrective shapes, collision-aware constraints where needed, and predictable CPU/GPU cost.
4. **Rig and skinning:** VICTUS-owned skeleton definitions, retargeting rules, skin-weight generation, twist/corrective handling, validation and versioned rig profiles.
5. **Face and expression:** original facial topology and expression controls, FACS/ARKit interoperability where useful, corrective deformation, jaw/teeth/tongue integration, eye sockets and animation-ready facial data.
6. **Materials and surface detail:** skin, eyes, teeth, tongue and related shading/material workflows that work across VICTUS quality tiers.
7. **Hair and grooming:** integration with the VICTUS Groom system for scalp hair, brows, lashes and other supported regions, including authoring, simulation, LOD and mobile fallbacks.
8. **Clothing and attachments:** a documented way to fit, skin, simulate and author garments/accessories without tying them to one external character package.
9. **Studio creation workflow:** a VICTUS-native character workbench with previews, presets, validation, undo, project assets and clear quality/performance controls.
10. **Import compatibility:** retain MakeHuman `.mhm` and related import as an optional compatibility path while it is useful. It must not remain the source of truth for the future VICTUS-native character format.

Do not attempt a risky all-at-once replacement. First research the best current approaches, write an ADR and acceptance criteria, then build a small original-character vertical slice. Compare it against the current MakeHuman-backed path for shape quality, deformation, animation, memory, generation time, runtime cost, portability and workflow. Migrate only when the first-party path is demonstrably useful. Keep existing projects and characters loading throughout the transition.

## 3. Engine-wide audit: no subsystem is exempt

The audit must cover the full repository, not only MIMIC or the most visible rendering systems. At minimum, inventory every current engine module and the surrounding product infrastructure:

| Area | Current modules / surfaces to inspect |
|---|---|
| Foundation and execution | `core`, `ecs`, `platform`, `runtime`, `player`, `scene`, `project` |
| Graphics and content | `rhi`, `render`, `shadercompiler`, materials/shaders, `assets`, import/cook/cache/streaming |
| Characters and simulation | `human`, `groom`, `animation`, `physics`, `navigation`, `ai`, `gameplay`, `traffic`, `world`, `procgen`, `terrain`, `tilemap`, `particles` |
| Interaction and media | `audio`, `text`, `ui`, `gameui`, `sequencer`, `net` |
| Authoring and extensibility | `editor` / VICTUS Studio, `graph`, `script`, `plugin`, `library` / asset catalogue |
| Product and delivery | `apps`, `platforms`, `tools`, `cmake`, CI, tests, benchmarks, packaging, documentation, samples and starter assets |

The current tree contains 34 directories under `engine/`. Re-read the actual tree before beginning: modules may be added, removed or split. Inspect each module's public headers, implementation, tests, benchmarks, serialization, script bindings, editor integration, platform paths and dependencies. A directory name alone is not evidence that a subsystem is complete.

### Required audit record for every component

Create a component matrix and a detailed research note. For each component, record:

- Purpose, users, public APIs, data formats, runtime/editor boundaries and dependent systems.
- What is implemented today, what is genuinely tested, what is merely claimed, and the current maturity from [KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md).
- Every important third-party library, upstream asset, dataset, tool, service, format or generated artifact it relies on. Record exact version, commit/tag, licence, maintenance activity, known advisories, platform restrictions and replacement/exit options.
- Best-in-class approaches from relevant engines, middleware, open-source projects, technical papers and production workflows. Compare actual capabilities and limitations, not marketing claims.
- Quality gaps: correctness, visuals/audio, usability, authoring workflow, accessibility, reliability, security, data migration and interoperability.
- Performance and scaling: CPU, GPU, memory, bandwidth, startup, import/build time, streaming, power and thermal costs. Include constrained desktop and mobile profiles where relevant.
- First-party ownership opportunities, the value they would provide, implementation/maintenance cost, technical risks and what should remain external.
- A proposed architecture, milestones, measurable acceptance criteria, regression tests, benchmark plan and migration/fallback strategy.

A subsystem is not researched merely because one model produced a summary. Verify key claims against primary sources, source code, technical papers, reproducible experiments or official documentation. Mark uncertain findings explicitly.

## 4. Research standard and model use

For research and architecture analysis, use the strongest/highest-capability reasoning model available to the agent in its current environment. Prefer the top reasoning/research model over a faster or cheaper model for this programme. If the agent can delegate independent work to specialist agents, split the audit into coherent workstreams, then have one lead reconcile the findings. Never claim to have used a model or tool that was not actually available.

For each workstream:

1. Start with VICTUS source, tests, ADRs, known limitations, roadmap and the exact dependency versions currently pinned.
2. Research current upstream documentation, implementation/source, release notes, issue trackers and maintenance status. For relevant engineering questions, read the original papers or technical references rather than relying on secondary summaries.
3. Compare the most relevant mature implementations. Include Unreal, Unity and Godot where applicable, but also evaluate focused projects and middleware that may be better technical references for a specific system.
4. Record URLs, exact versions/commits, publication or release dates, access date, licence, and the claim supported by each source. Prefer official and primary sources. Treat community posts as leads, not authoritative evidence.
5. Use the model to challenge the proposed design: ask it to identify hidden costs, failure modes, weak assumptions, alternatives and the smallest experiment that could disprove the preferred approach.
6. Validate important recommendations with code inspection, a prototype, tests, benchmarks or a device capture. Do not turn model-generated estimates into measured facts.

Research must be current as of the date it is performed. Do not assume a model's training knowledge is current. If a source or version cannot be verified, say so and do not build a decision on an invented detail.

## 5. Ownership policy: build, wrap or retain

Classify each external dependency or subsystem into one of these strategies:

- **Own:** VICTUS's differentiating behavior, user experience, formats, integration layer and product-specific systems. Prefer first-party implementations where they provide clear control or value.
- **Own the interface; retain the implementation:** use a replaceable VICTUS abstraction and adapter around a proven library. Keep third-party types and assumptions out of public VICTUS APIs and project formats wherever practical.
- **Extend upstream:** contribute fixes or maintain a small, clearly documented patch when that is lower risk than a fork. Track patch anchors and rebase costs.
- **Retain intentionally:** keep a mature external implementation when replacing it would create disproportionate maintenance, security, compatibility or performance risk. Document why, how it is isolated, and what would trigger reconsideration.
- **Replace:** only after a measured first-party or alternative implementation demonstrates a material advantage and a migration plan exists.

Evaluate dependencies against: strategic importance, licence and redistribution terms, security/advisory history, upstream health, platform coverage, API stability, performance, feature fit, debugging ability, portability, maintenance burden, community/ecosystem and realistic replacement cost.

### Important boundary

Do not rewrite low-level systems merely to claim they are first-party. In particular, do not invent cryptography, authentication protocols, GPU drivers, operating-system interfaces, compression formats or security-sensitive parsers as a branding exercise. Use vetted implementations, keep them pinned and audited, isolate them behind VICTUS-owned contracts, and replace them only with a strong engineering case and appropriate specialist review.

Similarly, SDL, physics solvers, audio backends, scripting VMs, Unicode shaping, shader compilers and import libraries may remain sensible dependencies. Their use is not automatically a weakness. The goal is to control VICTUS's architecture, data contracts and user experience, and to retain a credible exit path for important dependencies.

## 6. Implementation discipline

- Do not launch a repository-wide rewrite or replace several foundational libraries in one change.
- Do not break existing projects, asset UUIDs, saved scenes, scripts, plugins or exported games without a versioned migration plan.
- Write an ADR before a meaningful architectural replacement. State alternatives, evidence, risks, rejected options and rollback/compatibility plan.
- Build vertical slices that exercise the complete path: authoring in Studio, save/import/cook, runtime use, scripting/API access, export and target-platform behavior.
- Preserve current working functionality while an alternative is developed. Use adapters, feature flags or dual-read migration when they reduce risk.
- Establish measurable quality and performance baselines before optimizing or claiming superiority.
- Add automated tests, reference scenes/projects, fuzzing for untrusted input where appropriate, benchmarks and real-device captures where needed.
- Update [KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md), [THIRD_PARTY_AND_LICENSES.md](THIRD_PARTY_AND_LICENSES.md), [TECHNOLOGY_DECISIONS.md](TECHNOLOGY_DECISIONS.md), [ROADMAP.md](../ROADMAP.md) and [CHANGELOG.md](../CHANGELOG.md) as the work warrants.
- Never remove a third-party notice, attribution or licence record merely because an adapter or replacement has been introduced. Re-audit what is still shipped and used.

## 7. Deliverables and order of work

The first output of this programme should be a dated engine component inventory and research matrix, not a large code rewrite. Cover all modules, mark unknowns honestly, and rank the findings by user impact, strategic value, upstream risk, feasibility and maintenance cost.

Then produce:

1. An engine-wide dependency and ownership map.
2. Component-by-component research notes with sources and comparison findings.
3. A prioritised first-party development plan, including what should deliberately stay external.
4. ADRs and staged migration plans for the highest-value opportunities.
5. A small number of benchmarked vertical slices that prove the proposed ownership direction.

Do not let the research programme become a reason to stop shipping useful improvements. Run it in parallel with normal work: research a coherent subsystem before making a major change to it, update the matrix as evidence arrives, and select implementation work by measured value. The long-term result should be an engine that understands and controls its foundations, not an engine that has unnecessarily reimplemented everything.
