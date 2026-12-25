# Gamut Studio Collaboration

> Author's note: This is a design, not a feature. Nothing on this page is built yet. It is written
> down early so the scene format and undo system grow in a direction that can support it.

Status: design proposal. Live collaboration is not implemented. This page describes how real-time co-editing in Studio should feel and the order we plan to build it in.

## Product goal

Multiple developers should be able to open the same Gamut project and work in Studio at the same time. Scene, script, material and supported asset changes should appear for teammates without manual export/import cycles. Each person should see who is present, what they are editing and whether their changes have been accepted.

This is collaboration on the authored project, not multiplayer gameplay. Existing `gamut::net` gameplay replication remains a separate system.

## User experience

A collaboration session should provide:

- **Presence:** participant list, connection state, cursor/viewport presence, selected entities and current editing context.
- **Live scene editing:** entity creation/deletion, hierarchy changes, component edits, transforms, terrain edits and prefab operations appear for connected teammates.
- **Live document editing:** script and other text documents support concurrent edits without one person's save overwriting another person's work.
- **Asset sharing:** asset metadata and project changes synchronize; large binary assets transfer in the background and are verified before becoming available.
- **Conflict visibility:** incompatible edits are surfaced with enough context to resolve them. Silent data loss is unacceptable.
- **Permissions:** project owner, editor and viewer roles at minimum, with server-side authorization for every mutation.
- **Recovery:** reconnecting clients receive a consistent project snapshot and then replay changes made since that snapshot.
- **Session history:** inspect recent changes and restore a known-good checkpoint.

The normal local/offline workflow must continue to work when no collaboration session is running.

## Architectural boundaries

### Collaboration session service

Introduce a Studio-facing collaboration service responsible for session lifecycle, identity, permissions, presence, operation validation, ordering, persistence and reconnect. It may run as a hosted service or a self-hosted process. The editor must not depend on a single vendor-hosted backend.

### Authoring protocol

Use a versioned authoring protocol with distinct traffic classes:

1. **Durable operations:** validated project mutations, acknowledged and ordered by the session authority.
2. **Ephemeral presence:** cursors, viewport camera, selection and typing indicators. These are lossy, short-lived updates and must never be persisted as project edits.
3. **Bulk transfer:** content-addressed, resumable transfer for large assets and snapshots. Do not push large binary payloads through the operation stream.

Every durable operation needs a unique operation ID, author/session identity, protocol/schema version and causal or base revision information. Duplicate delivery must be idempotent. A client must not treat an unacknowledged local preview as committed project state.

### Scene and project operations

Represent editor mutations as semantic, validated operations rather than broadcasting arbitrary memory changes or whole-scene JSON on every edit. Operations should identify stable entity UUIDs and the affected component/property.

- Independent property edits should merge without replacing unrelated fields.
- Structural edits (create, delete, reparent, prefab apply/revert) should be validated and committed as transactions.
- Concurrent edits to the same non-mergeable property must have an explicit policy: a short-lived edit lease, an explicit conflict, or a domain-specific merge. Do not silently choose last-writer-wins for destructive scene operations.
- Undo/redo must be scoped to the author's operation history and must create compensating operations, not rewind other collaborators' committed work.
- Scene snapshots and the operation log must be versioned and migratable with the existing scene/project formats.

### Text and binary assets

Text editing needs a proven concurrent-editing model such as an OT or CRDT implementation, selected after dependency, license, memory and platform review. Do not invent a text merge algorithm in the editor.

Binary assets should use immutable content hashes, chunked/resumable transfer and atomic promotion into the project. The session should synchronize asset references and metadata separately from file bytes. Existing asset UUIDs and `.meta` sidecars remain authoritative.

### Transport and security

Evaluate reuse of the existing `gamut::net::Transport` for authenticated, encrypted reliable delivery, but keep gameplay replication messages and authoring operations separate. Collaboration requires project membership, role checks, session expiry, protocol negotiation, payload limits, rate limits and safe handling of untrusted project data. A connected editor must never gain arbitrary filesystem or command execution authority through the collaboration channel.

The server/session authority validates every durable operation. Client-side UI permissions are convenience only, not a security boundary.

## Implementation sequence

1. **Foundation:** protocol types, session lifecycle, identity/roles, presence, version negotiation, in-memory transport tests and a headless session host.
2. **Scene synchronization:** operation model for entity/component/property edits, authoritative ordering, idempotency, snapshots, reconnect and conflict reporting.
3. **Studio integration:** participant panel, remote selections/cursors, local optimistic previews, operation acknowledgements and safe undo/redo.
4. **Documents and assets:** concurrent text editing, asset metadata synchronization and resumable content-addressed binary transfer.
5. **Production hardening:** persistence, access control, abuse limits, network emulation, recovery tests, platform validation and self-hosting documentation.

Do not start by synchronizing every editor panel. Prove the operation model and recovery semantics on scene entities first.

## Required validation

- Two or more Studio clients can edit one project and converge on the same serialized scene.
- Simultaneous edits to different properties preserve both changes.
- Same-property and structural conflicts are visible and recoverable.
- Duplicate, delayed, reordered and interrupted messages do not corrupt the project.
- Disconnect/reconnect restores the latest acknowledged state without losing committed operations.
- A client without edit permission cannot mutate the project, even by sending a crafted operation.
- Large asset transfer is resumable, hash-verified and atomic.
- Undo by one collaborator does not erase another collaborator's later work.
- Offline editing and existing gameplay multiplayer tests remain unchanged.
- Headless session tests run without graphics, windowing or audio initialization.

## Non-goals

- Replacing Git or removing the ability to work offline.
- Reusing gameplay entity replication as the editor synchronization protocol.
- Streaming the entire project or all asset bytes on every edit.
- Claiming real-time collaboration is complete before multi-client convergence, conflict and recovery tests pass.
