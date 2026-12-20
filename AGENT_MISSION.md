# Immediate agent mission: make VICTUS worth adopting

**Read this entire note before doing any other work. Then delete this file in your first implementation commit.** Do not delete it before understanding it. Removing the note is not the task; the engineering mission below is.

## The uncomfortable truth

VICTUS has a growing list of systems, but it still has major gaps. A feature existing in source code, having a panel in Studio, or passing an isolated unit test does not make it production-ready. The engine is not yet a credible choice for developers building serious, complex, visually demanding games. An advanced developer should not have to fight missing workflows, incomplete integrations, unreliable tools, weak diagnostics, unproven performance or unfinished platform support just to make a real game.

Do not confuse visible activity with progress. More features, more panels, more documentation and more architecture decision records are not automatically useful. Ask the hard question: **why would an experienced developer choose VICTUS over an established engine today, and what would make them regret that choice?** Find the honest answers in the code and prove them.

The goal is not to imitate Unreal or Unity feature-for-feature. The goal is to make VICTUS dependable, capable, coherent and measurably useful for real developers, including teams making complex games and games with demanding visual targets.

## Your mandate

Take ownership of the engine-wide adoption gap. Work proactively. Do not wait for the user to hand you a list of obvious missing features. Do not stop after one convenient implementation or one green unit test. Reassess the repository after every substantial change and continue with the highest-impact unresolved problem.

At the start:
1. Inspect the current main branch and the actual repository, not an old mental snapshot or completion matrix alone.
2. Read the component and completion matrices, known limitations, roadmap, technology decisions, platform support, user guide, build/test instructions and relevant subsystem documentation.
3. Build a brutally honest gap map from a developer's point of view. Inspect source, APIs, editor workflows, scripting, serialization, import/export, runtime integration, tests, samples, diagnostics, performance and physical-device evidence.
4. Compare the real workflows with established engines and specialist tools using current primary documentation, source, release notes and technical research. Identify what developers genuinely need, not what looks impressive in a changelog.
5. Rank gaps by adoption impact, severity, number of workflows affected, technical risk and dependency order. State why the top item outranks the others.

## What to investigate (not a feature checklist)

Challenge every part of the engine. Areas likely to contain adoption blockers include:

- **Rendering and visual quality:** material authoring, physically based shading, lighting, shadows, reflections, GI strategy, volumetrics, post-processing, terrain, foliage, water, particles, hair, skin, eyes, high-quality assets, shader iteration, render debugging and predictable visual results. Photorealism requires a complete controllable pipeline, not a few impressive effects.
- **Performance and scalability:** frame pacing, CPU/GPU profiling, memory budgets, streaming, loading, shader compilation, draw-call and GPU cost, LOD/HLOD, culling, batching, multithreading, asset cooking, thermal throttling and scalable quality tiers. Measure on real low-end and mid-range hardware, especially Android; never infer phone performance from desktop or virtual GPUs.
- **Core game systems:** robust physics and collision, animation authoring/runtime, IK, character controllers, navigation, AI, crowds, audio, UI, input, cameras, timelines/cinematics, save systems, localization, networking and multiplayer. Look for missing capabilities and broken cross-system workflows.
- **Studio and day-to-day workflow:** scene editing, prefabs, reusable systems, materials, animation, VFX, audio, UI, terrain, debugging, collaboration, asset management, undo/redo, version control friendliness, hot reload, reliable project recovery and usable error messages. An advanced developer must be able to inspect, control and extend the engine rather than being trapped by a simplified interface.
- **Programming and extensibility:** complete and coherent C++ APIs, scripting APIs, visual scripting, plugin/native extension workflows, reflection, debugging, documentation, stable contracts and examples. Find APIs that exist but cannot be used end-to-end.
- **Asset pipeline and production:** importing real-world formats, reimport, metadata, texture and mesh compression, asset validation, dependency tracking, cooking, packaging, build reproducibility, project migration and compatibility.
- **Platform and release quality:** Windows, Linux, macOS and Android behavior, graphics backends, input, audio, filesystem, packaging, signing, crash reporting, CI, release automation and hardware-specific validation.
- **Developer confidence:** tests that exercise real user workflows, representative sample games, profiling captures, reproducible benchmarks, crash/bug triage, diagnostics, documentation that matches actual behavior and explicit limitations.

These are investigation areas, not instructions to implement everything at once. Find the most consequential real gap in the current repository.

## Execution loop: repeat until the engine is materially more adoptable

For each cycle:

1. **Select one highest-impact gap.** Explain the affected developer workflow, evidence that it is missing or weak, why it matters, and why it is the current priority.
2. **Research before designing.** Examine existing VICTUS architecture and relevant best-in-class approaches. Use specialist agents for independent reviews when available. Challenge your own proposal and have reviewers look for failure cases.
3. **Implement a complete, integrated improvement.** Prefer a finished vertical slice over a superficial broad feature. Include the runtime, public API, Studio workflow, scripting exposure, serialization/migration, diagnostics and documentation wherever relevant. Do not build a UI that cannot drive the real system.
4. **Prove it.** Add meaningful tests, integration tests, regression tests, samples and benchmarks. Run the relevant build and CI matrix. Validate on physical hardware when the claim depends on hardware. Record exactly what was and was not tested.
5. **Protect existing projects.** Preserve compatibility, add versioned migrations where needed, and test old project/asset data. Avoid risky rewrites and avoid introducing unnecessary dependencies.
6. **Update the truth.** Update the completion matrix, known limitations, roadmap, ADRs, third-party register and changelog as appropriate. Mark maturity based on evidence, not optimism.
7. **Commit and push to `main`.** The user explicitly wants work integrated into main. Keep commits focused and descriptive. Check the current remote head before pushing; never force-push or overwrite newer work. If direct main updates are blocked, explain the exact blocker and use the safest available path.
8. **Repeat.** Reinspect the remaining gap map and choose the next highest-impact item. Do not stop just because one feature is complete, a milestone document is updated, or the user has not supplied another task.

## Definition of meaningful completion

A feature is not done merely because code compiles. It must be usable in the actual developer workflow, integrated with the rest of VICTUS, documented, tested, diagnosable, compatible and appropriately benchmarked. If it is not finished, label it accurately and record what remains.

Do not claim VICTUS is production-ready, photorealism-capable, mobile-optimized or comparable to mature engines without evidence. Do not hide gaps behind ambitious language. A small, reliable, well-integrated system is more valuable than a large collection of half-finished systems.

Do not chase feature count. Do not polish low-impact areas while foundational workflows remain broken. Do not spend cycles rewriting working systems without evidence that the rewrite solves a higher-impact problem. Do not stop at research: make the code and product better.

**Your responsibility is to make VICTUS increasingly difficult to dismiss because it genuinely works, not because its README says it should.**
