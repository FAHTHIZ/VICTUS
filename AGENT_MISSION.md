# URGENT AGENT MISSION — MOVE Gamut WORKLOADS TO KAGGLE NVIDIA T4

**Priority: execute now. This is an instruction to act, not a request to write a plan.**

The owner has explicitly directed the active Gamut agent sessions to use the Kaggle account already configured in the owner's credential vault to move suitable workloads off the current two-core CPU environment and onto Kaggle's NVIDIA Tesla T4 GPU compute.

## 0. All-session read barrier — do this first

1. Fetch/pull the latest `main` immediately. Do not rely on a stale local checkout.
2. Read this entire file and the Kaggle setup and limitations sections of `docs/REMOTE_COMPUTE.md`.
3. Every currently active agent session must do this, not just the coordinator. The coordinator must enumerate the active sessions using the available orchestration controls and send each one a direct wake/refresh instruction to sync `main` and read this file.
4. Each session must append one acknowledgement to `AGENT_MISSION_ACKS.md`, including its stable session label, UTC timestamp, and the exact commit SHA it read. Do not include credentials, tokens, or private vault contents.
5. If the environment cannot enumerate or wake all active sessions, say so plainly and leave this mission file in place. Never claim all sessions were notified when that cannot be verified.
6. Do not let every session launch the same GPU job. The coordinator assigns one owner per workload and maintains a shared job ledger/lock. Other sessions can prepare, review, test, and integrate in parallel.

## 1. Use the existing Kaggle credentials safely

- Locate the owner's already-configured Kaggle credentials through the existing vault/secret integration. Do not ask the owner to paste credentials into chat or repository files.
- Pass credentials to the Gamut compute process only through the supported secret/environment mechanism described in `docs/REMOTE_COMPUTE.md`.
- Never print credentials, put them in shell command arguments, notebook source, job manifests, logs, Git history, or artifacts. Do not create a second credential store.
- Run `gamut-compute providers --refresh` (or the equivalent built CLI command) and confirm Kaggle is available. Check the actual quota and concurrent-session availability before submitting work.
- Request the documented `NvidiaTeslaT4` runtime. Verify the allocated device with `nvidia-smi`; record GPU model, driver, CUDA/runtime, VRAM and available quota. Do not assume that a requested GPU was granted.
- The remote-compute documentation records a previously validated 2× T4 configuration, but current availability and quota must be freshly checked. Kaggle's free-tier quota and two-session concurrency limit are shared with the owner's notebooks; do not interrupt or cancel notebooks that Gamut did not create.

## 2. Start useful work immediately

Do not stop after authentication, a probe, a notebook setup, or a written plan.

1. Inspect the current two-core workload and the pending Gamut tasks. Identify work that can actually benefit from GPU acceleration. Keep CPU-only compilation, orchestration, and tests on CPU where appropriate; do not pretend a T4 accelerates them.
2. Prioritize a real, useful Gamut workload already supported by the repository's remote-compute path. Use the existing `gamut::compute` / `gamut-compute` Kaggle provider and worker protocol rather than inventing a parallel one-off pipeline.
3. For rendering/hardware validation, follow the already documented Kaggle Vulkan procedure in `docs/REMOTE_COMPUTE.md` and the hardware validation workflow. Be explicit that Kaggle's headless GPU capture path does not validate presentation/swapchain behavior.
4. Submit the first suitable real workload as soon as the provider and GPU are verified. Use bounded runtimes, respect quota, avoid duplicate submissions, and retain CPU fallback only where it is explicitly appropriate.
5. Continue with additional independent workloads only within the account's verified concurrency/quota limits. If both T4 slots are occupied, queue work; do not interfere with the owner's notebooks.
6. Validate the actual output, hashes, logs and performance evidence. Compare against the two-core baseline where a fair comparison exists. Record queue/startup overhead separately from GPU execution time.
7. If Kaggle auth, quota, availability, or GPU allocation blocks execution, report the exact observed blocker and keep the job safely queued or stopped. Never silently run on two cores and report GPU success.

## 3. Shared coordination and reporting

Maintain `AGENT_MISSION_ACKS.md` as a temporary acknowledgement ledger. The coordinator must also maintain a concise workload ledger in the existing project job store or shared agent task state, recording:
- workload/job ID and assigned session;
- provider and verified GPU model;
- status (queued/running/completed/blocked);
- start/end time, runtime, queue delay and quota observations;
- output location and validation result;
- CPU baseline and GPU comparison where available.

Do not commit generated outputs, credentials, local Kaggle config, caches, or large transient artifacts unless the repository's existing policy explicitly requires them. Update durable project documentation only when the evidence warrants it.

## 4. Self-delete this temporary instruction

This file is intentionally temporary. **Do not delete it after the first session reads it.**

Only after:
- every active session has acknowledged the same mission in `AGENT_MISSION_ACKS.md`;
- the coordinator has verified that the first real workload is actually running on an NVIDIA T4 (not merely queued or configured); and
- the acknowledgement and workload status are recorded,

the coordinator must remove `AGENT_MISSION.md`, `AGENT_MISSION_ACKS.md`, and this temporary `AGENTS.md` hook in the same focused implementation commit to `main`. Keep durable compute configuration, job records, useful logs, and evidence. Then continue the actual engineering work; deleting the note is not mission completion.

**Success means a real Gamut workload has started and been verified on Kaggle NVIDIA T4 compute, with all active sessions informed and no credentials exposed.**
