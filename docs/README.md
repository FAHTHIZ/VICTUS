# Gamut documentation

> Author's note: there are a lot of pages here, because the rule is "if it isn't written down, it
> doesn't exist". You do not need to read them all. Start with the first section, then jump to
> whatever you are trying to do today.

Everything here is also on the [website](https://fenxtd.github.io/gamut/docs/), with search, and
the [wiki](https://github.com/FenXtD/gamut/wiki) has a shorter guided tour.

## Start here

| Page | What it covers |
|---|---|
| [The journey](journey/README.md) | Eleven chapters from install to shipping, with real examples and recipes for big games |
| [Getting started](GETTING_STARTED.md) | Build, test, create a project, run it and export it |
| [User guide](USER_GUIDE.md) | Every Studio feature and Behaviour, in plain words |
| [Known limitations](KNOWN_LIMITATIONS.md) | How mature each subsystem is, without the marketing |
| [Platform support](PLATFORM_SUPPORT.md) | What has been built and run where |
| [The first hour](FIRST_HOUR_COMPARISON.md) | A beginner's first hour in Gamut next to other engines |
| [Unreal editor parity](UNREAL_EDITOR_PARITY.md) | A row-by-row check for people moving over from Unreal |
| [Building quickly](BUILDING.md) | Why the first build is slow and how later builds stay fast |
| [Modules](MODULES.md) | Download and build only the engine modules you need |

## Making games

| Page | What it covers |
|---|---|
| [Luau script reference](SCRIPT_REFERENCE.md) | Every global, library, entity method and callback |
| [Script API](SCRIPT_API.md) | How the Luau API is versioned and frozen |
| [Animation](ANIMATION.md) | Clips, state machines, blend spaces, IK and retargeting |
| [Sequencer](SEQUENCER.md) | Cutscenes and keyed timelines |
| [Dialogue](DIALOGUE.md) | The `.vdlg` screenplay format and the Conversation Behaviour |
| [Gameplay AI](AI.md) | Navmeshes, crowds, behaviour trees and perception |
| [Characters](CHARACTERS.md) | The starter mannequins and rigs |
| [Digital humans](DIGITAL_HUMANS.md) | MIMIC humans, eyes, expressions and lip sync |
| [MIMIC Human](MIMIC.md) | The scan-derived human base model |
| [Groom](GROOM.md) | Strand hair |
| [Vegetation](VEGETATION.md) | Procedural trees and foliage |
| [Photo to mesh](PHOTO_MESH.md) | A 3D model from one photo |
| [Plugins](PLUGINS.md) | Native plugins with a versioned C ABI |
| [Gamut Library](../library/README.md) | First-party CC0 characters, props and animations |

## Shipping

| Page | What it covers |
|---|---|
| [Android](ANDROID.md) | Packaging the player for phones |
| [Web](WEB.md) | The experimental WebAssembly and WebGL 2 export |
| [Diagnostics](DIAGNOSTICS.md) | Crash reports and problem bundles |
| [Remote compute](REMOTE_COMPUTE.md) | Running GPU jobs on Kaggle and friends |
| [Hardware validation](HARDWARE_VALIDATION.md) | How results on real devices are recorded |
| [Release process](RELEASE_PROCESS.md) | How Gamut itself is released |
| [Release readiness](RELEASE_READINESS.md) | What still blocks a first release |

## How it works

| Page | What it covers |
|---|---|
| [Architecture](ARCHITECTURE.md) | The modules and how they fit together |
| [Performance](PERFORMANCE_STRATEGY.md) | Budgets and how they are measured |
| [Visibility and residency](VISIBILITY_AND_RESIDENCY.md) | Culling, streaming and memory |
| [VAST](VAST.md) | Virtualised geometry |
| [Technology registry](TECHNOLOGY_REGISTRY.md) | Gamut's named technologies and how mature each one is |
| [Engine ownership](ENGINE_OWNERSHIP_AND_RESEARCH.md) | Which parts Gamut owns, and why |
| [Component matrix](ENGINE_COMPONENT_MATRIX.md) | Every engine component, its dependencies and its status |
| [Studio design](STUDIO_REDESIGN.md) | How Studio is laid out and why |
| [Collaboration](COLLABORATION.md) | The plan for multi-user editing (not built yet) |
| [Third-party licences](THIRD_PARTY_AND_LICENSES.md) | Every dependency and its licence |
| [Decision records](TECHNOLOGY_DECISIONS.md) | Why each choice was made; the code cites these as ADR numbers |

## Honest reviews

These pages exist to keep the project from believing its own hype.

| Page | What it covers |
|---|---|
| [Engine critique](ENGINE_CRITIQUE.md) | Why Gamut is not yet an engine people can just pick up, ranked |
| [Studio gap audit](STUDIO_GAP_AUDIT.md) | What Studio lacks next to Unity, Unreal and Godot |
| [MIMIC reference comparison](MIMIC_REFERENCE_COMPARISON.md) | MIMIC's bodies against MetaHuman, Daz and friends |

## MIMIC working documents

[MIMIC roadmap](MIMIC_ROADMAP.md), [baseline](MIMIC_BASELINE.md), [foundation inspection](MIMIC_FOUNDATION.md)
and [face replica](MIMIC_FACE_REPLICA.md). These are plans and inspection records for the
digital-human work rather than user guides.

## Project

[Roadmap](../ROADMAP.md), [changelog](../CHANGELOG.md), [contributing](../CONTRIBUTING.md),
[brand](BRAND.md), [naming](NAMING.md) and the
[vegetation production spec](VEGETATION_PRODUCTION_SPEC.md).
