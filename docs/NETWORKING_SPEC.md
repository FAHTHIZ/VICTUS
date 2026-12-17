# VICTUS Networking Specification

## Goals
Provide reusable foundations for local, peer-connected and dedicated-server games without forcing a proprietary online service. Networking is modular and game rules remain owned by the project.

## Architecture boundaries
Separate transport, connection/session lifecycle, serialization, replication, prediction, interpolation, relevancy, authority, matchmaking/service adapters, diagnostics and game-specific rules. Keep network-facing APIs behind VICTUS interfaces.

## Authority and replication
- Default to server-authoritative shared state.
- Define ownership and permissions for every replicated entity/property/event.
- Support reliable and unreliable message classes with explicit ordering semantics.
- Replicate snapshots/deltas with quantization/compression only after correctness tests.
- Interest management/relevancy must scale with world size and player count.
- Validate all client input and payloads; clients never authoritatively commit shared state.

## Responsive simulation
Support client-side prediction for eligible local actions, server reconciliation, snapshot interpolation and latency-tolerant movement. Design rollback only where gameplay determinism and profiling justify it. Document nondeterministic systems and reconciliation limits.

## Dedicated servers
Provide headless server builds that run authoritative gameplay/simulation without renderer, editor or audio device initialization. Include configuration, structured logs, health diagnostics, graceful shutdown, persistence hooks and deployment packaging.

## Test and debug
Provide deterministic network simulation for latency, jitter, packet loss, reordering and bandwidth caps. Add replication inspectors, per-entity ownership views, bandwidth counters, server tick metrics, replay/capture and reconnect tests. Test two or more clients against a local dedicated server in CI where feasible.
Implemented in Slice 30 (ADR-0032): `NetServer::replication()`/`client_diagnostics()` and `NetClient::replication()` expose per-entity owner, updates, bytes, variable traffic, last update tick and relevance, and per-client RTT, traffic, acks, input queue and violations; the editor shows them in its Network window.

## Listen servers
Implemented in Slice 27 (ADR-0029). `ServerOptions::host_player` spawns a server-owned (`kServerId`) copy of each player template for the host at the template position; input routing falls back to the server's own input for server-owned entities, so the host's character runs the same script code as offline. Rosters and `clients()` list the host first as id 0; `NetServer::local_player()` returns its character. Remote clients see it as an ordinary interpolated player. The host has no prediction, interpolation or corrections; the session ends when the host leaves (no migration yet).

## Reconnect
Implemented in Slice 28 (ADR-0030, protocol 4). Welcome: `u16 id, u32 tick, u64 token`; hello ends with `u64 token` (0 = new player). A connection that drops without a goodbye parks the client's character for `reconnect_grace` seconds (idle, out of the roster, counted toward capacity, `client_dropped`); a hello with its token restores id, name and character (`client_rejoined`), retiring any live connection still holding that token. Expiry despawns (`client_left`). Clients retry for `reconnect_window` seconds; on the rejoin welcome they reset baselines, input history and clock sync, re-confirm known entities from the re-sent spawns and prune the rest when the roster arrives.

## Secure sessions
Implemented in Slice 26 (`engine/net/src/secure.cpp`, ADR-0028). `with_encryption()` wraps any transport. Handshake on the reliable channel: the client sends `0xA1 "VSEC" version e_c`; the server answers `0xA2 e_s s_s tag`, where both sides compute `h = BLAKE2b("VICTUS-SECURE-1" e_c e_s s_s)` and `key_c2s/key_s2c = BLAKE2b(key h, DH(e_c,e_s) || DH(e_c,s_s) || "c2s"/"s2c")`, and `tag` is an empty XChaCha20-Poly1305 message under `key_s2c` with `h` as associated data. The client checks a pinned key if configured, verifies the tag and sends its password (possibly empty) encrypted; the server answers accept, or reject with a reason and disconnects. Data packets are `0xA3 counter:u64 ciphertext mac:16`; the nonce is the counter and channel, the header and channel are associated data, and the first plaintext byte is the message kind. Reliable counters must increase; unreliable counters pass a 64-packet window. Servers keep a long-term secret key (`<project>/.victus/server.key` for `victus serve`) whose public half players can pin with `--server-key`.

## Online services
Expose replaceable interfaces for identity, lobbies, matchmaking, friends, leaderboards, voice and platform services. Do not make any one vendor or hosted service mandatory. Document privacy, security, costs and platform restrictions before integrating providers.

## Acceptance
A sample multiplayer game must run with at least two clients and a dedicated authoritative server, show replicated state and responsive movement under simulated network conditions, and pass validation/security tests. Do not mark multiplayer complete based on local loopback alone.

## Current state (2026-12-17)

Since the 2026-11-22 review, ADR-0258 (replicated gameplay components), ADR-0259 (level travel) and ADR-0271 (link conditioner profiles, view time in input, lag-compensated hits) changed `engine/net`. Checked against `engine/net/include/victus/net/net.hpp`:

| Spec area | On main | Missing |
|---|---|---|
| Authority and replication | Server-authoritative ECS replication over ENet with reliable and unreliable channels (ADR-0020), delta snapshots against acknowledged baselines (ADR-0025), per-template ownership, a bandwidth budget with relevancy radius and priority, replicated script variables, replicated gameplay components (Attributes, Inventory, Tags; ADR-0258), and level travel that keeps the session across a host's scene change (ADR-0259). | Snapshots already carry quantised transforms and input axes (`session.cpp`). Scripts exchange named, ordered messages (`on_net_message`). Missing: property-level permissions, typed RPCs bound to entities, and interest groups beyond distance. |
| Responsive simulation | Client prediction of the local player, reconciliation with error blending (`correction_rate`), interpolation of remote entities (`interpolation_delay`), input redundancy, and server-side rewind for hits (`net::rewind_raycast`, Luau `net.rewind_raycast`, the Shooter behaviour's projectiles; bounded by `ServerOptions::max_rewind`, default 250 ms; ADR-0271). | Rollback. Rewind covers transforms of networked entities only, not animation poses. Prediction covers the player hierarchy only, not physics objects or abilities. Unity's Netcode for GameObjects added GhostObjects prediction in 2026 (see [the Unity/Unreal audit](audits/UNITY_UNREAL_2026_11.md)). |
| Dedicated servers | `victus serve` runs the authoritative session with a long-term key (ADR-0028). | Structured health endpoint, persistence hooks and deployment packaging. Never run off loopback. |
| Test and debug | In-process link conditioner (latency, jitter, loss, duplication, reordering, bandwidth; `profile=lan|good|average|poor|terrible`; seeded, so runs repeat; ADR-0271), replication inspector and per-client diagnostics (ADR-0032), play-in-editor clients over loopback UDP (ADR-0033). `victus_net_tests` runs sessions under 50/100/200 ms RTT with jitter, 1-10 % loss, duplication and reordering (see "Measured under emulated links"). | Kernel netem was not available in the test VM, so no run across processes with OS-level impairment; real ENet sockets have been used on loopback only. No packet capture or replay of network sessions. |
| Sessions | Encryption (ADR-0028), listen server (ADR-0029) and reconnect with tokens (ADR-0030); reconnect is also tested over a 100 ms, 5 % loss link. | NAT traversal, relays, matchmaking, lobbies and host migration. |

## Link conditioner

`net::with_conditions(transport, LinkConditions)` wraps any `Transport`; `net::parse_conditions` reads `latency=80,jitter=10,loss=0.05,duplicate=0.01,reorder=0.02,reorder_ms=30,bandwidth=256,seed=7` and `profile=NAME`, where later keys override the profile:

| Profile | One-way latency | Jitter | Loss | Duplicate | Reorder | Bandwidth |
|---|---|---|---|---|---|---|
| lan | 1 ms | 0 | 0 | 0 | 0 | unlimited |
| good | 25 ms | 5 ms | 1 % | 0 | 0 | unlimited |
| average | 50 ms | 10 ms | 2 % | 0 | 0 | unlimited |
| poor | 100 ms | 20 ms | 5 % | 1 % | 2 % | unlimited |
| terrible | 150 ms | 50 ms | 10 % | 2 % | 5 % | 256 kbit/s |

Latency is per direction: conditioning both ends gives twice the latency as RTT. Only unreliable packets are lost, duplicated or reordered; a lost reliable packet is delayed by one retransmit round trip. `PeerStats` counts dropped, duplicated and reordered packets. The same string is accepted by `--conditions` on `victus serve`, `victus simulate` and `victus run`, and by the Link conditions field in Window > Network.

## Lag compensation

- Each client input packet (protocol 5) carries the time its view of remote entities shows. The server keeps the pose of every networked root per tick for `max_rewind` (+ one tick).
- `NetContext::lag_view(shooter)` gives that time for the shooter's owner, clamped to `[now - max_rewind, now]`; claims outside it are counted as clamped. `rewind_delta(root, time)` gives the transform from a root's present pose to its recorded one.
- `net::rewind_raycast(scene, RewindQuery)` casts against hitboxes (sphere, box, capsule, cylinder as capsule, character controller) of networked entities at the rewound pose; the shooter's hierarchy is skipped and static, non-networked colliders block the ray. `raycast_hitboxes` is the same without rewind.
- Luau: `net.rewind_raycast(origin, direction, max_distance?, mask?, shooter?)` returns `{entity, root, point, normal, distance, rewind_ms, clamped}` or nil; `net.stats()` adds `rewinds` and `rewinds_clamped`. On clients and offline it casts against the present.
- The Shooter behaviour records the shooter's view time on each projectile; projectile hits against networked targets use the target pose at that time plus the projectile's age.

## Measured under emulated links

`victus_net_tests` ("a player that moves..." and "...duplicate and reorder..."), seed 1234 (99 for the duplicate/reorder rows), 9 s of a client walking a fixed pattern while a second client watches, both ends conditioned:

| RTT | Jitter | Loss | Dup / reorder | Corrections | Interpolation error mean / max | Proxy jumps | Server to client | Client to server |
|---|---|---|---|---|---|---|---|---|
| 50 ms | 5 ms | 1 % | 0 / 0 | 0 | 0.0007 / 0.032 m (before fix: 0.0021 / 0.131 m) | 0 | 8.9 kbit/s, 37 B per snapshot | 46.5 kbit/s |
| 100 ms | 10 ms | 5 % | 0 / 0 | 0 | 0.0006 / 0.023 m (before: 0.0011 / 0.107 m) | 0 | 8.6 kbit/s, 36 B | 45.4 kbit/s |
| 200 ms | 20 ms | 10 % | 0 / 0 | 10 (1.1/s), max prediction error 0.067 m | 0.0062 / 0.228 m | 3 (before: 5) | 8.3 kbit/s, 34 B | 43.6 kbit/s |
| 100 ms | 20 ms | 5 % | 2 % / 2 % | 0 | 0.0009 / 0.096 m | 0 | 8.9 kbit/s, 37 B | 45.1 kbit/s |
| 100 ms | 40 ms | 5 % | 2 % / 2 % | 5 (0.56/s), max prediction error 0.067 m | 0.0012 / 0.152 m | 0 | 8.9 kbit/s, 37 B | 45.2 kbit/s |

The 200 ms row's corrections come from held input ticks on the server when input packets arrive late; they are blended (`correction_rate`) and stay under 0.07 m. Lag compensation at 100 ms RTT: a target moving sideways at up to 5.7 m/s was hit 6/6 times with rewind (175 ms rewound) and 0/6 without; at 200 ms RTT 6/6 (225 ms). A forged view time 1 s old was clamped to 250 ms every time.

This is the "Networking (ENet)" row (Experimental) in [KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md).

Comparison with Unity Netcode 7.2 and Unreal Iris, and the recommended order of the missing pieces: [audits/NETCODE_RESEARCH_2026_11.md](audits/NETCODE_RESEARCH_2026_11.md).
