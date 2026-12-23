# MIMIC Phase 2 — Digital Human Quality, Research & Continuous Improvement

Status: planned; **do not begin until Phase 1's anatomical foundation has been completed and independently inspected**.

This document extends `docs/MIMIC_ROADMAP.md`. It does not replace Phase 1, change its acceptance criteria, or authorize premature work on dependent systems. Read the main roadmap, baseline, current architecture, known limitations, and relevant ADRs before acting.

## Mission

Turn the approved anatomical foundation into a production-quality, reusable digital-human pipeline inside Gamut MIMIC. Improve the complete result—not merely one showcase character—including geometry, skin and other materials, hair, facial components, animation, secondary motion, clothing compatibility, LODs, export, rendering, creator UI, accessibility, performance, tests, documentation, and workflow.

The target user is a game developer who may rely on the editor, presets, sliders, visual controls, and ordinary settings rather than writing code. Advanced controls may exist, but routine character creation must not require scripting or specialist technical-art knowledge.

**Do not claim photorealism, production readiness, completeness, or success without inspectable evidence.** A polished render can conceal defective geometry, materials, rigging, physics, or export. Validate the asset and the complete pipeline.

## Execution gate and order

1. Finish Phase 1. Verify the delivered source model, exported model, topology, UVs, skeleton, skinning, deformation, scale, orientation, and documentation. Reproduce the stated tests. Record defects honestly.
2. Establish a baseline capture set using fixed cameras, lighting, exposure, render settings, body parameters, expressions, poses, and hardware. Preserve source assets and output images so later comparisons are meaningful.
3. Audit the current implementation before changing it. Map each required capability to existing code, tests, UI, ADRs, known limitations, and responsible agent/session.
4. Research and prototype the highest-impact gaps.
5. Implement in small, reviewable increments. Test each change and capture before/after evidence.
6. Integrate and validate the entire character pipeline, not just isolated components.
7. Profile and optimize only after correctness and visual quality are measured. Re-run quality checks after optimization.
8. Update documentation, limitations, benchmark records, and this roadmap. Do not mark a gate complete without evidence.

Do not start Phase 2 while Phase 1 has unresolved foundational defects. Do not rewrite functioning systems merely to create activity. Preserve working behavior and existing compatibility unless a measured defect justifies a change.

## Continuous critical-review loop — mandatory

Apply this loop to every substantial change, and revisit it throughout the project:

1. **Observe:** inspect the actual model, render, editor behavior, data, and runtime output. Never assess only source code or an agent's description.
2. **Compare:** compare against multiple high-quality, relevant references and the previous Gamut baseline under equivalent conditions.
3. **Identify the gap:** state precisely what looks or behaves wrong, where it occurs, how severe it is, and which users or downstream systems it affects.
4. **Explain the cause:** investigate the underlying reason. Examples include geometry, topology, UV distortion, texture resolution, material response, lighting, shader approximation, rig weights, corrective shapes, simulation, import/export, UI state, or performance.
5. **Propose alternatives:** research at least one credible alternative approach when the issue is non-trivial. Explain trade-offs, licensing, integration cost, performance and maintenance.
6. **Implement the smallest sound fix:** avoid unrelated rewrites and avoid masking a geometry or rendering defect with a material or lighting trick.
7. **Verify:** run relevant tests, inspect the result visually, compare measurements and timings, and test adjacent systems for regressions.
8. **Record:** document what failed, why it failed, what changed, evidence that it improved, remaining shortcomings, and the next highest-priority gap.

At every review checkpoint, explicitly answer:

- What is still not convincing, and what evidence shows it?
- Why does it fail to look or behave like the intended real-world reference?
- Is the limitation in the asset, algorithm, renderer, material, lighting, animation, UI, or evaluation method?
- What did we try that did not work, and why?
- What is the next most valuable improvement?
- Did the change introduce regressions or merely move the problem elsewhere?

Be candid and technically specific. Do not defend weak output, lower the bar to make a milestone pass, cherry-pick flattering camera angles, or call a workaround a complete solution. If a target is not achievable with current tools or budget, state the limitation and offer a staged, measurable alternative.

## Research and reference scouting

Research is a recurring engineering activity, not a one-time preface.

For each major subsystem and each difficult visual or usability problem:

- Search for current primary documentation, technical talks, papers, implementation notes, credible production breakdowns, and open-source projects.
- Inspect actual reference implementations where their licenses permit study. Prefer source code, technical documentation, reproducible examples, and measured results over marketing claims.
- Study how established digital-human and character systems solve the same problem: for example, MetaHuman, MHR, Humanoit, MakeHuman, Blender workflows, and other relevant systems. Treat these as research references, not as permission to copy proprietary assets or code.
- Compare multiple references rather than imitating one screenshot. Separate observed facts from assumptions and personal judgement.
- Record source URLs, access dates, relevant versions, license terms, what was learned, and how the finding could apply to Gamut.
- Check asset, model, texture, dataset, code, and documentation licenses separately before adoption. Do not copy proprietary meshes, textures, scans, DNA, datasets, or restricted assets into Gamut. Preserve required attribution and notices. Prefer original work or compatible permissive sources.
- Prototype uncertain approaches before committing to architecture.
- Revisit research when a subsystem plateaus, a new defect appears, or a better technique becomes available.

Research must cover the **whole character experience**, not only anatomy: body generation, face, eyes, mouth, skin, hair, brows, facial hair, materials, lighting, animation, retargeting, soft-tissue dynamics, collision, clothing, LODs, rendering, import/export, creator UI, presets, undo/redo, accessibility, performance, testing, and documentation.

Do not browse aimlessly. Every research pass must answer a concrete engineering question and produce a short finding, decision, prototype, or explicit reason for not adopting the approach.

## Workstream A — Skin, textures and surface quality

Inspect the approved model's UVs and surface before authoring final maps. Produce a coherent, correctly mapped material set with appropriate resolution and mip behavior.

Evaluate and implement where justified:

- Base colour/albedo with plausible regional colour variation.
- Tangent-space normal maps and fine micro-normal detail.
- Roughness maps and appropriate specular response.
- Ambient occlusion or baked contact information where appropriate.
- Height/displacement only where it provides a measurable benefit.
- Subsurface-scattering/transmission parameters supported by Gamut's renderer.
- Anatomical region masks and material IDs.
- Detail layers for pores, fine folds, subtle creases, and natural surface variation.
- Texture filtering, mipmaps, compression, streaming, and memory budgets.

Avoid uniform, waxy, plastic, overly noisy, or procedurally repetitive skin. Do not use texture noise to disguise poor geometry. Check texture seams, stretching, mirrored regions, tangent consistency, colour-space handling, and appearance at multiple distances and lighting conditions.

Deliver source maps, generated maps, shader parameters, reproducible bake settings, and inspection images. Distinguish actual authored texture detail from shader-generated detail.

## Workstream B — Digital-human materials and rendering

Audit the skin shader and all character material profiles. Improve physically plausible response within Gamut's actual renderer capabilities.

Evaluate subsurface scattering, transmission, roughness variation, specular response, normal detail, clearcoat where appropriate, eye/cornea behavior, oral materials, hair anisotropy, and material consistency under varied illumination.

Build a repeatable look-development scene with neutral, soft studio, hard key, backlit, and varied environment lighting. Lock exposure and color management for comparisons. A material that works only under one flattering light is not finished.

If the renderer lacks a required capability, document the limitation and submit a scoped interface request rather than pretending a material flag implements a feature the renderer does not support.

## Workstream C — Anatomy, face and fine detail

Inspect every region of the approved foundation at close range and in motion. Verify anatomical continuity, proportions, landmarks, surface quality, and the transitions between regions.

Ensure male and female adult reference configurations receive equivalent modelling and validation attention. Verify chest anatomy and surface landmarks, facial structure, hands, fingers, palms, feet, toes, joints, shoulders, back, pelvis, and limb transitions. Do not let any region become a low-quality placeholder hidden by clothing, hair, camera framing, or materials.

Preserve procedural flexibility: global proportions, regional controls, left/right asymmetry, seeded variation, and parameter serialization must remain coherent. Geometry and material changes must remain compatible with the same authoritative character parameter model.

## Workstream D — Face, eyes, mouth and expression

Audit facial geometry, eye placement, eyelids, lashes, brows, tear line, caruncle, cornea, iris, pupil, teeth, gums, tongue, mouth cavity, lips, and facial materials.

Test neutral state, gaze extremes, blinks, expressions, jaw movement, and combinations of controls. Inspect close-up renders and intersections, not just the full-body view. Validate that face customization does not detach or misalign dependent components.

Improve expression quality, control ranges, and material behavior without breaking the documented face-channel contract or existing animation integrations.

## Workstream E — Hair and grooming

Evaluate scalp coverage, hairline, silhouette, parting, clumping, card/strand representation, normals, anisotropy, color variation, flyaways where feasible, facial hair, brows, and lashes.

Check intersections and silhouette from all angles, in motion, under varied lighting, and at each LOD. Distinguish hairstyle controls that genuinely change geometry from controls that only alter appearance. Keep generation deterministic where seeded reproducibility is expected.

Research the trade-offs among cards, curves, strands, shell methods, and hybrid approaches. Choose based on measured image quality, memory, GPU cost, authoring complexity, and target hardware—not fashion.

## Workstream F — Rigging, animation and secondary motion

Validate skin weights, joint placement, corrective shapes, face channels, retargeting, root motion, pose transitions, and export behavior.

Audit the existing soft-tissue system and improve its stability, collision, damping, constraints, determinism, timestep independence, and performance where needed. Provide safe presets and understandable controls. Avoid unstable or exaggerated motion. Test rest poses, locomotion, abrupt stops, turns, bends, and representative animation clips.

Do not assume that a standalone simulation test proves integration with the actual runtime animation pipeline. Test the complete path.

## Workstream G — Clothing compatibility

Clothing remains a separate system from the anatomical base mesh.

Validate that garments can fit changing body proportions and regional morphology without corrupting the underlying body. Test garment coverage, thickness, intersections, skinning, collision, material response, LODs, and animation. Where cloth simulation is not implemented, state that clearly; fitted shells are not cloth simulation.

Preserve a clean interface between body generation and garment generation. Avoid hard-coded clothing geometry tied to one showcase character.

## Workstream H — LOD, export and interoperability

Inspect every LOD for silhouette preservation, facial readability, hair behavior, material consistency, deformation, and transition artifacts.

Validate the actual exported files by re-importing them into Gamut and, where useful, independent standards-compliant viewers or validators. Check skeletons, morphs, materials, textures, animation clips, coordinate conventions, units, and extension support.

Track file size, texture memory, vertex/triangle counts, import time, generation time, and runtime cost. Do not claim interoperability based only on successful file writing.

## Workstream I — Character Creator UI and workflow

Treat the editor as a first-class product surface. Research and compare established character-creator workflows, then evaluate Gamut's actual UI.

The intended user should be able to create and edit useful characters without writing scripts. Provide clear grouping, labels, units, sensible defaults, presets, reset behavior, undo/redo, deterministic randomization, immediate preview, save/load, and actionable validation messages.

Inspect every panel and control for:

- Discoverability and logical grouping.
- Clear names, descriptions, units, ranges, and defaults.
- Consistent behavior and visual hierarchy.
- Responsive interaction and preview performance.
- Safe slider behavior and understandable dependencies.
- Keyboard, mouse, and accessibility considerations.
- Undo/redo and serialization correctness.
- Useful error messages and recovery paths.
- No hidden destructive changes or surprising parameter coupling.

Test complete user journeys, not isolated widgets: create from preset, customize body and face, randomize selected regions, change materials, configure physics, fit clothing, save, reload, and export. Record usability problems and fix the highest-impact friction first.

Advanced technical controls may be available in an advanced section, but ordinary use must remain approachable.

## Workstream J — Performance and scalability

Profile before optimizing. Measure CPU and GPU time, memory, allocations, texture residency, generation latency, slider responsiveness, animation cost, simulation cost, draw calls, and export/import time.

Test representative hardware tiers and clearly label hardware, driver, build configuration, resolution, and test conditions. Use LODs, scalable shader paths, sensible texture budgets, asynchronous work, caching, and quality settings where they materially help.

Maintain visual-quality comparisons after optimization. Do not silently reduce detail, disable systems, or change defaults to make a benchmark look better. Report quality/performance trade-offs explicitly.

## Workstream K — Validation and evidence

Add or improve automated tests for geometry integrity, topology, UVs, texture/material assignment, parameter bounds, determinism, serialization, skinning, deformation, expressions, animation, physics, collision, LODs, export/re-import, and regressions.

Use visual regression captures for fixed canonical bodies, poses, expressions, lighting setups, and LODs. Where exact pixel comparison is unsuitable, use appropriate geometric or perceptual measurements plus human inspection.

Every reported result must include the test or capture name, commit, build configuration, hardware where relevant, and actual outcome. Separate:
- Implemented
- Unit-tested
- Integration-tested
- Visually reviewed
- Benchmarked
- Validated on target hardware

These are different evidence levels. Never conflate them.

## Required review artifacts

Maintain these artifacts as the work progresses:

1. A subsystem audit mapping current implementation, owner, files, tests, UI, known gaps, and dependencies.
2. A reference/research log with links, dates, licenses, findings, and decisions.
3. A visual baseline and before/after capture set with fixed conditions.
4. A defect log explaining symptoms, root causes, attempted fixes, and remaining work.
5. A performance ledger with reproducible benchmark conditions.
6. A compatibility and regression matrix across body presets, parameter extremes, poses, expressions, LODs, materials, and export.
7. An updated known-limitations list.
8. A milestone report distinguishing completed, tested, visually reviewed, and still unverified work.

## Completion gates

Phase 2 is not complete until:

- The approved anatomical foundation remains intact and all critical defects are resolved or explicitly accepted.
- Skin textures and material profiles are complete, correctly mapped, and visually reviewed under multiple lighting conditions.
- Face, eyes, mouth, hair, and body materials work together without visible integration defects.
- Animation, deformation, secondary motion, and collision pass representative tests.
- Clothing compatibility is verified without embedding garments into the body asset.
- LODs preserve acceptable visual quality and runtime behavior.
- Exported assets re-import correctly and preserve required data.
- The Creator supports the documented end-to-end no-code workflow.
- Performance is measured on named hardware tiers and quality trade-offs are documented.
- Automated tests pass, visual evidence is archived, and known limitations are honest and current.
- The research log and defect log show that critical review continued throughout the work.

## Operating rules

- Read the current roadmap and coordination notes before editing.
- Respect existing session ownership and file boundaries. Coordinate shared renderer, importer, editor-shell, animation, and scripting changes through documented interface requests.
- Pull/rebase before committing when multiple sessions are active. Avoid overwriting parallel work.
- Keep changes incremental, tested, and attributable to a clear objective.
- Preserve third-party notices and verify licenses before using any external code or asset.
- Do not add large assets, credentials, private datasets, or restricted source material to the repository.
- Do not fabricate reference comparisons, benchmark results, test outcomes, or visual evidence.
- If blocked, report the exact blocker, attempted approaches, and smallest useful next step.
- Keep working through the highest-priority verified gap; do not stop at the first attractive screenshot.

**The standard:** MIMIC should make high-quality character creation accessible. The agent's job is not to convince the owner that the output is excellent. Its job is to find what is still wrong, explain why, and improve it with evidence.
