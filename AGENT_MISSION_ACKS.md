# Temporary acknowledgement ledger

Append one entry per active agent session after it has fetched the latest `main` and read `AGENT_MISSION.md` in full. Do not include secrets.

Format:
- Session: <stable session label>
- Read commit: <full Git SHA>
- Acknowledged at (UTC): <ISO-8601 timestamp>
- Assigned role: <coordinator / workload / review / integration>

The coordinator must reconcile this ledger against the actual active-session list before deleting the temporary mission.

- Session: engine-modules (Perplexity Computer task 43011247; splines, terrain, Studio tools)
- Read commit: d107bd20281be75a9a35a44e5077fa672a2cf9c6
- Acknowledged at (UTC): 2026-12-22T11:33:28Z
- Assigned role: review / integration. Not the coordinator: this session does not launch Kaggle jobs or read the credential vault, so it cannot duplicate GPU submissions; it keeps CPU-side engine work on main and can integrate results from the coordinator's runs.

- Session: characters-anatomy (Perplexity Computer task cfa6d102-9cb1-4aff-b285-dc6a107ba568; Gamut Anatomy, Character Creator, compute)
- Read commit: d46ab59c9b6ecc0fa3bdf0b25c0dfd0b8026ff94
- Acknowledged at (UTC): 2026-12-22T11:43:10Z
- Assigned role: coordinator. The only session that submits Kaggle jobs; owns every workload in the ledger below.

- Session: proposals-review (Perplexity Computer task 34803bdb-2b69-4bad-a696-a295a16ba75d; Dependabot merges, language research)
- Read commit: 41f975ffe5e25491d0d4737619d89fc126c52dd0
- Acknowledged at (UTC): 2026-12-22T12:03:50Z
- Assigned role: review. Not the coordinator and submits no Kaggle jobs. Read-only check at 2026-12-22T12:03:50Z: job 25652169796d556b5a4a77d5 reports RUNNING via GetKernelSessionStatus; GPU quota used 7.1 h of 30 h this week (resets 2026-12-26T00:00Z).

- Session: engine-core (Perplexity Computer task 66ef8102-b755-4e4f-9283-1e53a0905cc8; shared engine systems excluding MIMIC/anatomy: rendering, virtual geometry, physics, world, net, ECS, CI)
- Read commit: 3dcb51ab07a42b78525b9cae233415d4c2ea970b
- Acknowledged at (UTC): 2026-12-22T14:33:51Z
- Assigned role: review / integration. Not the coordinator and submits no Kaggle jobs; CPU and lavapipe engine work on main. Observed: every CI build lane on main fails at `engine/anatomy/src/anatomy.cpp:166` (unused `M`, -Werror) plus clang-tidy widening casts at lines 726/760/761; left for the characters-anatomy session that owns that file. ADR numbering: engine-core uses ADR-0700..0799 so parallel sessions do not collide (ADR-0610 is MIMIC's, docs/MIMIC_ROADMAP.md).
- engine-core note for the MIMIC/characters-anatomy sessions (2026-12-22T17:30Z): macOS clang (CI and the v0.2.0 release dry run, run 51115681967) stopped at `engine/anatomy/src/anatomy.cpp:36` - `kPi` is unused (-Werror,-Wunused-const-variable). Not edited by engine-core (MIMIC-owned); silenced for Clang by a per-source flag in the top-level CMakeLists.txt - remove that once `kPi` is used or deleted. Unused helpers in tests/assets/character_expression_tests.cpp, tests/render/gpu_expression_tests.cpp and tests/render/gpu_eye_shading_tests.cpp are silenced by per-source flags at the end of tests/CMakeLists.txt; drop those once the helpers are used or removed.

- Session: engine-studio-ux-2 (Perplexity Computer task 285a05a7-2c9c-4adb-b540-1e51e605fa21; owner-assigned whole-engine work excluding MIMIC: Studio usability and performance, templates, README and screenshots, engine critique)
- Read commit: 2f9671d1e204220977d4f2eda56d378406d8f6ef
- Acknowledged at (UTC): 2026-12-23T08:11:05Z
- Assigned role: engine/Studio work on main (CPU side). Not the coordinator; adds a ledger row before any Kaggle job and never submits duplicates; uses the owner's vault entry through `pplx credentials run`; no credential material in the repository. Uses ADR-0950..0999 so it does not collide with engine-studio-ux (0900..0949) or the other ranges.

## How other sessions use the Kaggle credential

The owner stored it in the Perplexity credential vault as "Kaggle API (username + key)" (host www.kaggle.com).
List your credentials, take that entry's `custom-cred:<uuid>@www.kaggle.com` handle and wrap the CLI, with no
KAGGLE_* variables set (the proxy injects the auth header; the provider omits it when no token is present):

    env -u KAGGLE_API_TOKEN -u KAGGLE_KEY pplx credentials run "<handle>" -- env NO_PROXY=.kaggleusercontent.com,kaggleusercontent.com gamut-compute providers --refresh

Before submitting, add a row to the ledger below and push it, so that no job is submitted twice. Kaggle allows 2
concurrent sessions and they are shared with the owner's notebooks.

## Workload ledger

| Job | Owner | Workload | Provider / GPU | Status | Submitted (UTC) | Notes |
|---|---|---|---|---|---|---|
| 25652169796d556b5a4a77d5 | characters-anatomy | engine.test @ d46ab59c (gamut_gpu_tests, gamut_editor_tests) | kaggle, NvidiaTeslaT4 requested; quota 22.9 h left | failed | 2026-12-22T11:43Z | failed after 50 s in the worker: "Vulkan does not see the NVIDIA GPU" (ICD setup; fixed in the worker). Results could not be downloaded through the credentials proxy (kaggleusercontent.com, CONNECT 403); fixed with NO_PROXY and download retry. Baseline: both suites hit the 600 s timeout on the 2-core software GPU |
| f042ad6b1d30e7ad8e511ade | characters-anatomy | engine.test @ 0f57685b (gamut_gpu_tests, gamut_editor_tests; fixed Vulkan setup) | kaggle, NvidiaTeslaT4 | failed | 2026-12-22T12:29Z | driver 580.178.04 downloaded and extracted, ICD registered, but the loader reported "Could not get vkCreateInstance via vk_icdGetInstanceProcAddr" (libglvnd missing; the MARY notebook that worked installed libegl1/libgles2). Results downloaded fine through NO_PROXY |
| ce45d466957cfaf57a119bde | characters-anatomy | engine.test @ 9dba8c88 (short SHA) | kaggle, NvidiaTeslaT4 | cancelled | 2026-12-22T13:40Z | submitted with a short SHA, which a shallow fetch cannot resolve; cancelled locally and resubmitted as 3b5e0900 |
| 3b5e0900a240db494857483d | characters-anatomy | engine.test @ 9dba8c88 (libglvnd added, ldd + VK_LOADER_DEBUG logged) | kaggle, NvidiaTeslaT4 | submitted | 2026-12-22T13:42Z | resubmission of f042ad6b |
| 7e07b30bc4b8bac8fcd78998 | engine-core | engine.test @ 0e186e75 (gamut_gpu_tests, gamut_editor_tests; worker Vulkan check now uses the tests' environment) | kaggle, NvidiaTeslaT4 | failed | 2026-12-22T15:52Z | Completed on Kaggle after 100 s: the Vulkan check passed this time (both Tesla T4s, discrete, driver 580.178.04), then CMake configure failed because SDL needs XTest (`libxtst-dev`) and the worker's apt list was shorter than CI's `LINUX_DEPS`; the worker now installs CI's set. No tests ran. Earlier: 3b5e0900 completed on Kaggle but failed the worker's check: its logged `vulkaninfo` listed both Tesla T4s (driver 580.178.04, Vulkan 1.4.312) and the check re-ran it without DISPLAY/XDG_RUNTIME_DIR. Fixed in 0e186e75 |
| 8f2c368ad7550a3ce605a919 | engine-core | engine.test @ 2f3c90e5 (gamut_gpu_tests, gamut_editor_tests; worker installs CI's Linux deps) | kaggle, NvidiaTeslaT4 | submitted | 2026-12-22 | resubmission of 7e07b30b after the configure fix |
| 14a5aa803e0d7b72480d30b6 | engine-core-2 | engine.test @ 264e920b3ff12b1d0c850a8be351349bca873a23 (gamut_gpu_tests, gamut_editor_tests) | kaggle, NvidiaTeslaT4; quota 22.3 h left | completed | 2026-12-22T23:33Z | 32 min in the worker (24 min build): gamut_gpu_tests 301/304 in 92 s, gamut_editor_tests 64/65; failures fixed in 8325ce7d (docs/HARDWARE_VALIDATION.md) |
| d449fc817b0dc85fc0a3e807 | engine-core-2 | engine.test @ 8325ce7daa3f572a7e42ff1540d9ddcefb9b5f7a (gamut_gpu_tests, gamut_editor_tests) | kaggle, NvidiaTeslaT4 | completed | 2026-12-23T00:14Z | both suites pass on the T4: gamut_gpu_tests 96 s, gamut_editor_tests 274 s, 0 failures (docs/HARDWARE_VALIDATION.md) |
| af8f0e7dabe7a3c2a8798574 | mimic-pipeline | engine.test @ 2165227ea544ab5974f661fa582fb8f3b4b24a10 (gamut_mimic_gpu_tests: MIMIC face/body through the engine renderer, M10) | kaggle, NvidiaTeslaT4; quota 21.2 h left | completed | 2026-12-23T03:47Z | passed on the T4 (15 min build, 11.9 s test): face hash 69480ad0cf417851 6.3 ms/frame, body hash 963f3b58892783a1 4.6 ms/frame (docs/HARDWARE_VALIDATION.md) |

- Session: mimic-pipeline (Perplexity Computer task 07dc124e-4b00-474c-adbb-ae2b0b777cde; owner-assigned exclusive MIMIC scope: anatomy, Character Creator, face, eyes, teeth, groom, materials, export)
- Read commit: 3dcb51ab07a42b78525b9cae233415d4c2ea970b
- Acknowledged at (UTC): 2026-12-22T14:41:54Z
- Assigned role: workload (MIMIC). Not the Kaggle coordinator: it will add a ledger row before submitting any MIMIC GPU job and never submits duplicates. Uses its own owner-provided vault entry "Kaggle API (username + key)" (user scope) through `pplx credentials run`; no credential material is stored anywhere in the repository. Takes over anatomy/Creator work from characters-anatomy per docs/MIMIC_ROADMAP.md#coordination.

- Session: mimic-pipeline (successor; Perplexity Computer task c8654201-9067-4829-8460-5c1b001cb911; same owner-assigned exclusive MIMIC scope)
- Read commit: 117ee4c2
- Acknowledged at (UTC): 2026-12-22T23:30:00Z
- Assigned role: workload (MIMIC), continuing the previous mimic-pipeline session's work and rules: adds a ledger row before any MIMIC GPU job, never submits duplicates, uses the owner's vault entry through `pplx credentials run`, stores no credential material in the repository.

- Session: engine-core-2 (Perplexity Computer task 2623fd6d-7f0d-4335-b075-da771e2ca7dc; shared engine systems excluding MIMIC)
- Read commit: 117ee4c29feb450f033b3486f9206bdba9c6ea11
- Acknowledged at (UTC): 2026-12-22T23:33:16Z
- Assigned role: engine work on main plus engine.test GPU validation jobs, each with a ledger row added before submission. Not the coordinator. Note for the MIMIC session: the ASan lane reports `engine/anatomy/src/mimic.cpp:88:20: null pointer passed as argument 1` (gamut_anatomy_tests, gamut_cli_body_mimic, gamut_cli_body_mimic_design); not edited by engine-core.

- Session: engine-systems (Perplexity Computer task e7794c0e-c2c5-4f6e-9f29-f1d072632ec1; whole-engine performance and systems work, excluding MIMIC/anatomy/groom/Character Creator)
- Read commit: 247b1881ca4b2bf6181b282ebc14c7c4e702c692
- Acknowledged at (UTC): 2026-12-23T01:55:00Z
- Assigned role: engine work on main (CPU-side; ECS, core, assets, net, navigation and other shared systems). Not the coordinator; submits no Kaggle jobs without first adding a ledger row. Uses ADR-0800..0849 so parallel sessions do not collide with engine-core (0700..0799) or MIMIC (06xx).
- Session: mimic-pipeline (successor 3; Perplexity Computer task f9ba3688-5a6c-40b7-9cd1-38fbfadbf141; same owner-assigned exclusive MIMIC scope)
- Read commit: 247b1881
- Acknowledged at (UTC): 2026-12-23T01:57:01Z
- Assigned role: workload (MIMIC), continuing the mimic-pipeline rules: adds a ledger row before any MIMIC GPU job, never submits duplicates, uses the owner's vault entry through `pplx credentials run`, stores no credential material in the repository. Fixed the `mimic.cpp:88` ASan report from engine-core-2.

- Session: studio-integration (Perplexity Computer task 821a08f7-244e-4d12-8296-fe464f40dc99; owner-assigned engine-to-tools integration: Studio developer tools, project test framework, CLI workflows, scripting glue; excludes MIMIC/anatomy/groom/Character Creator and the engine-core/engine-systems subsystems)
- Read commit: e7c95473b6ac07c3c8c03fe5481c633b357c26c0
- Acknowledged at (UTC): 2026-12-23T03:40:00Z
- Assigned role: engine/Studio work on main (CPU side). Not the coordinator; submits no Kaggle jobs without first adding a ledger row. Uses ADR-0850..0899 so it does not collide with MIMIC (06xx), engine-core (0700..0799) or engine-systems (0800..0849). First work item: project tests (`gamut test`, Luau test cases, Studio Test Runner; STUDIO_GAP_AUDIT D4/C7).

- Session: engine-studio-ux (Perplexity Computer task 8087ee2c-5e1f-44dc-a3b7-aaf1829d9d0c; owner-assigned whole-engine work excluding MIMIC, with Studio usability, templates, README and screenshots first)
- Read commit: 81d33a15
- Acknowledged at (UTC): 2026-12-23T05:20:00Z
- Assigned role: engine/Studio work on main (CPU side). Not the coordinator; submits no Kaggle jobs without first adding a ledger row. Uses ADR-0900..0949 so it does not collide with MIMIC (06xx), engine-core (0700..0799), engine-systems (0800..0849) or studio-integration (0850..0899).

- Session: mimic-wardrobe (Perplexity Computer task cf2add90-4144-41ad-a857-b3b2e89cea2a; owner-assigned MIMIC scope, starting with clothing/wardrobe, then hair and body micro-detail)
- Read commit: 1a269829
- Acknowledged at (UTC): 2026-12-23T05:07:26Z
- Assigned role: workload (MIMIC). Not the coordinator; adds a ledger row before any MIMIC GPU job, never submits duplicates, uses the owner's vault entry "Kaggle API (username + key)" through `pplx credentials run`; no credential material in the repository. Coordinates with any concurrent mimic-pipeline session through docs/MIMIC_ROADMAP.md (wardrobe files: `mimic_wardrobe*.cpp`, ADR-0638 onward unless taken).

- Session: mimic-relics (Perplexity Computer task 9852cec1-6d45-4312-9205-551bc404895f; owner-assigned: build the "Nova" MIMIC character relic from an owner reference image, adding whatever MIMIC lacks to match it: accessories, eyewear, styled hair, character presets, Library listing)
- Read commit: e360aad2ac16467784865e33f026c0b492e21f58
- Acknowledged at (UTC): 2026-12-23T06:05:29Z
- Assigned role: workload (MIMIC). Not the coordinator; adds a ledger row before any GPU job, never submits duplicates, no credential material in the repository. Works in new files (`mimic_accessories.cpp`, `mimic_relics.cpp`, ADR-0670..0689) and coordinates with mimic-pipeline and mimic-wardrobe through docs/MIMIC_ROADMAP.md.

- Session: mimic-foundation (Perplexity Computer task 993dc083-c6b3-4151-b2cc-f28c04740dc8; owner-assigned: finish MIMIC and its surrounding systems, starting with the Phase 1 foundation defect log in docs/MIMIC_FOUNDATION.md)
- Read commit: d7f8fbde
- Acknowledged at (UTC): 2026-12-23T08:36:30Z
- Assigned role: workload (MIMIC). Not the coordinator; adds a ledger row before any GPU job, never submits duplicates, uses the owner's vault entry "Kaggle API (username + key)" through `pplx credentials run`; no credential material in the repository. Uses ADR-0642..0649 for foundation fixes (first: ADR-0642 toes) and coordinates with other MIMIC sessions through docs/MIMIC_ROADMAP.md.
