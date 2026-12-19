// SPDX-License-Identifier: Apache-2.0
// Prefabs: reusable entity trees saved as `.vprefab` assets and instantiated into scenes.
//
// A prefab file is JSON in the scene snapshot format:
//
//     {"format": "victus.prefab", "version": 1, "name": "Coin",
//      "entities": [ {uuid, name, parent?, next?, components}, ... ]}   // root first, parents first
//
// The uuids inside a prefab are local to it. An instance is an ordinary entity subtree:
//   - its root carries `PrefabInstance` (the prefab asset's UUID and the instance's overrides);
//   - every other entity that came from the prefab carries `PrefabPart` (the local uuid it came from).
// Instance entity uuids are derived from the instance root's uuid and the local uuid, so the same
// prefab instantiated with the same root uuid always produces the same uuids (stable references,
// network spawning, deterministic tests), and entity references between entities of the prefab
// (joints, script properties holding uuids) are remapped to the instance.
//
// Updating an instance from a changed prefab keeps the root's name, Transform, parent and sibling
// position, every component listed in its overrides, and entities the user added under the
// instance; parts the prefab no longer contains are removed.
//
// Nested prefabs and variants (ADR-0270). A prefab's entities may themselves contain instances
// of other prefabs, stored the way a scene stores an instance: the nested root carries
// `PrefabInstance` (the inner prefab and the overrides this prefab makes to it) and the inner
// entities carry `PrefabPart` with their uuid inside the inner prefab. The stored inner content is
// a cache: resolve_prefab() rebuilds it from the inner prefab files, so a change to an inner
// prefab reaches every outer prefab, variant and scene instance, and overrides made at each
// level are kept. A variant is a prefab whose root is such an instance (of its base). Inside a
// scene an instance stays flat: one `PrefabInstance` on the outer root and `PrefabPart` on every
// other entity, with keys local to the outer prefab, so scene overrides are applied last and win
// over every prefab level. `PrefabPart::prefab` marks entities that are nested instance roots.
// Files that use none of this are written as format version 1, unchanged.
#pragma once
#include "victus/scene/scene.hpp"

#include <functional>
#include <optional>

namespace victus::scene {

// Version 2 adds nested instances and variants; files without them are still written as 1.
inline constexpr int kPrefabFormatVersion = 2;
// The versioned victus.prefab format and its migration chain (ADR-0100).
[[nodiscard]] const migration::Format& prefab_format();
inline constexpr std::string_view kPrefabExtension = ".vprefab";

struct PrefabOverride {
    Uuid part;             // local uuid of the prefab entity (the prefab root's uuid for the root)
    std::string component; // serializer name, or "name" for the entity name
    // One top-level field of the component (ADR-0292); empty = the whole component. A field
    // override keeps only that field when the instance is updated, so the prefab's changes to the
    // component's other fields still reach the instance.
    std::string field;
    friend bool operator==(const PrefabOverride&, const PrefabOverride&) = default;
};

struct PrefabInstance {
    Uuid prefab; // asset UUID of the .vprefab
    std::vector<PrefabOverride> overrides;
    // Local uuids of prefab entities deleted from this instance (ADR-0478). Updating the instance
    // does not bring them (or their prefab children) back; revert does. Saved as "removed", only
    // when not empty, so instances without deletions keep their previous JSON.
    std::vector<Uuid> removed;
};

struct PrefabPart {
    Uuid source; // local uuid inside the prefab
    Uuid prefab; // when this entity is the root of a nested instance: that prefab's asset UUID
};

struct Prefab {
    std::string name{"Prefab"};
    json::Value entities = json::Value::array(); // snapshots, root first, parents before children
    std::vector<std::string> migrations;         // what parse_prefab upgraded (ADR-0100); empty when current

    [[nodiscard]] Uuid root() const;
    [[nodiscard]] std::size_t size() const noexcept { return entities.size(); }
    // Asset UUID of the prefab this one is a variant of (its root is an instance of it), or nil.
    [[nodiscard]] Uuid base() const;
    [[nodiscard]] bool is_variant() const { return !base().is_nil(); }
    // Prefabs this one references directly (the base, then nested instances), without repeats.
    [[nodiscard]] std::vector<Uuid> dependencies() const;
    // True when any entity carries PrefabInstance/PrefabPart (nested instances or a base).
    [[nodiscard]] bool has_links() const;
};

// Reads the unresolved prefab file of an asset UUID (an asset database lookup, a pack index...).
using PrefabLoader = std::function<Result<Prefab>(const Uuid& asset)>;

struct PrefabResolveReport {
    std::vector<Uuid> missing; // referenced prefabs that could not be loaded (cached content kept)
    std::vector<std::string> problems; // one line per missing prefab: "<prefab>: <reason>"
};

// Rebuilds the content of every nested instance (and the base of a variant) from the current
// inner prefabs, recursively, keeping the overrides recorded at each level. `self` is the asset
// UUID of `prefab` (nil if unknown) and is used for cycle detection. A reference cycle is an
// error naming the chain; a missing inner prefab keeps the cached content and is reported in
// `report`. A prefab without links is returned unchanged.
[[nodiscard]] Result<Prefab> resolve_prefab(const Prefab& prefab, const PrefabLoader& load, const Uuid& self = {},
                                            PrefabResolveReport* report = nullptr);
// Loads `asset` with `load` and resolves it.
[[nodiscard]] Result<Prefab> load_resolved_prefab(const Uuid& asset, const PrefabLoader& load,
                                                  PrefabResolveReport* report = nullptr);
// True when `prefab_asset` references `dependency` directly or through other prefabs.
[[nodiscard]] Result<bool> prefab_depends_on(const Uuid& prefab_asset, const Uuid& dependency, const PrefabLoader& load);

// A new variant of `base` (resolved, asset UUID `base_asset`): its root is an instance of the
// base without overrides. `name` empty = "<base name> Variant".
[[nodiscard]] Result<Prefab> make_variant(const Prefab& base, const Uuid& base_asset, std::string name = {});

// Records as overrides of each nested instance in `prefab` the components that differ from what
// resolving it would produce (so edits made inside nested instances survive the next resolve).
[[nodiscard]] Status detect_nested_overrides(Prefab& prefab, const PrefabLoader& load, const Uuid& self = {});

// Parses and validates a prefab document: format/version, unique non-nil uuids, exactly one root
// (first entity), every parent defined earlier, components an object.
[[nodiscard]] Result<Prefab> parse_prefab(const json::Value& doc);
[[nodiscard]] Result<Prefab> load_prefab_file(const std::filesystem::path& path);
[[nodiscard]] json::Value prefab_to_json(const Prefab& prefab);
[[nodiscard]] Status save_prefab_file(const Prefab& prefab, const std::filesystem::path& path);

// Builds a prefab from `root` and its descendants. Entities that are parts of an instance keep
// their local uuid when they belong to `root`'s own instance (so "apply" keeps identities);
// other entities use their current uuid. The root's position is stored as zero (an instance's
// placement belongs to the instance); rotation and scale are kept. Instances of other prefabs
// inside the subtree stay linked as nested instances (with their overrides); `root`'s own
// instance is unpacked (its parts become ordinary entities of the new prefab).
[[nodiscard]] Prefab make_prefab(const Scene& scene, Entity root);

// Turns `root`'s subtree into an instance of the prefab created from it with make_prefab (adds
// PrefabInstance to the root and PrefabPart to its descendants; uuids are unchanged). Instances
// of other prefabs in the subtree become nested parts of the new instance.
void link_as_instance(Scene& scene, Entity root, const Uuid& prefab_asset);

struct InstantiateOptions {
    Entity parent;                       // null = scene root
    std::optional<math::Vec3> position;  // local position of the instance root (else the prefab's)
    Uuid uuid;                           // instance root uuid; nil = random
    std::string name;                    // empty = the prefab root's name
};
// Creates an instance of `prefab` (whose asset UUID is `prefab_asset`) and returns its root.
[[nodiscard]] Result<Entity> instantiate(Scene& scene, const Prefab& prefab, const Uuid& prefab_asset,
                                         const InstantiateOptions& options = {});

// Uuid of the instance entity created from local uuid `part` under an instance root with `root`.
[[nodiscard]] Uuid derive_part_uuid(const Uuid& root, const Uuid& part) noexcept;

// The instance root `e` belongs to (itself when it is a root; the nearest ancestor with
// PrefabInstance otherwise), or null when `e` is not part of an instance.
[[nodiscard]] Entity instance_root(const Scene& scene, Entity e);
// Local uuid of `e` within its instance (root -> prefab root uuid given the prefab), nil if none.
[[nodiscard]] Uuid part_source(const Scene& scene, Entity e, const Prefab& prefab);

// Records that `component` (serializer name or "name") of `e` differs from the prefab on purpose.
// No-op when `e` is not part of an instance. Returns true when an override was added. With
// `field`, only that top-level field of the component is overridden (ignored when the whole
// component already is); a whole-component override replaces the component's field overrides.
bool mark_override(Scene& scene, Entity e, std::string_view component, const Prefab& prefab, std::string_view field = {});
// What an edit of an entity changed, as {component, field} pairs from two `save_entity`
// snapshots: "name" for the name; a component whose fields changed gives one pair per changed
// field; a component added, removed or whose set of fields changed gives {component, ""}.
[[nodiscard]] std::vector<std::pair<std::string, std::string>> override_changes(const json::Value& before, const json::Value& after);
// True when the component (whole or any of its fields) is overridden.
[[nodiscard]] bool is_overridden(const Scene& scene, Entity e, std::string_view component, const Prefab& prefab);
// True when `field` of the component is overridden, on its own or with the whole component.
[[nodiscard]] bool is_field_overridden(const Scene& scene, Entity e, std::string_view component, std::string_view field,
                                       const Prefab& prefab);
// The fields of the component that are overridden one by one (empty when none or when the whole
// component is overridden).
[[nodiscard]] std::vector<std::string> overridden_fields(const Scene& scene, Entity e, std::string_view component,
                                                         const Prefab& prefab);

// Brings the instance rooted at `root` in line with `prefab` (see the header comment). With
// `keep_overrides` false every override is dropped first ("revert").
[[nodiscard]] Status update_instance(Scene& scene, Entity root, const Prefab& prefab, bool keep_overrides = true);
// Updates every instance of `prefab_asset` in the scene; returns how many were updated.
[[nodiscard]] Result<std::size_t> update_instances(Scene& scene, const Uuid& prefab_asset, const Prefab& prefab);
// Every instance root in the scene (optionally only those of one prefab), in hierarchy order.
[[nodiscard]] std::vector<Entity> find_instances(const Scene& scene, const Uuid& prefab_asset = {});

// Creates the prefab content from the instance rooted at `root` ("apply"): parts keep their local
// uuids, entities added under the instance become new parts, the prefab root keeps `previous`'s
// root Transform. The instance's overrides are cleared and the added entities are linked.
[[nodiscard]] Prefab apply_instance(Scene& scene, Entity root, const Prefab& previous);
// The same for prefabs with nested instances or a base: `previous` is the resolved prefab. The
// nesting is kept, edits inside nested instances become overrides of this prefab, instances of
// other prefabs added under the instance become nested instances, and a result that would make
// the prefab reference itself is refused. `asset` is the prefab's asset UUID.
[[nodiscard]] Result<Prefab> apply_instance(Scene& scene, Entity root, const Prefab& previous, const Uuid& asset,
                                            const PrefabLoader& load);

// Unpacks one level: the instance rooted at `root` (of resolved `prefab`) stops being an
// instance, nested instances in it become instances of their own prefabs, and a variant's root
// becomes an instance of its base. Scene overrides on nested parts move to those instances
// (overrides of a nested root itself need `load` to find the inner prefab's root uuid).
void unpack_instance(Scene& scene, Entity root, const Prefab& prefab, const PrefabLoader* load = nullptr);

// The prefabs an entity of an instance comes from, outermost first: level 0 is the scene
// instance's prefab, each next level the prefab nested in (or the base of) the previous one.
struct PrefabLevel {
    Uuid asset;                          // prefab asset UUID
    std::string name;                    // prefab name
    Uuid local;                          // the entity's uuid inside that prefab
    std::vector<std::string> overrides;  // components of the entity this prefab overrides over the next level
};
[[nodiscard]] Result<std::vector<PrefabLevel>> prefab_levels(const Scene& scene, Entity e, const PrefabLoader& load);

// A prefab to write back after an edit (unresolved content is fine; it is resolved on load).
struct PrefabEdit {
    Uuid asset;
    Prefab prefab;
};
// Applies `component` (serializer name or "name") of `e` to the prefab at `level` of
// prefab_levels(): the value is written there, recorded as that prefab's override when the entity
// comes from a deeper prefab, and the overrides of the same component at outer levels and in the
// scene are removed so the applied value shows through. Returns the prefabs to save. Values that
// reference other entities can only be applied to level 0. With `field` (ADR-0299) only that
// top-level field is written (a level without the component gets the whole component) and only
// that field's overrides are removed or, at `level`, recorded.
[[nodiscard]] Result<std::vector<PrefabEdit>> apply_override(Scene& scene, Entity e, std::string_view component,
                                                             std::size_t level, const PrefabLoader& load,
                                                             std::string_view field = {});
// Records that the prefab part `e` was deleted from its instance on purpose (ADR-0478), so updates
// keep it deleted. Call before destroying `e`. Returns false when `e` is not a part (an instance
// root, an entity added under an instance, or not in an instance) or is already recorded.
bool mark_removed(Scene& scene, Entity e);
// Brings a deleted part back: drops `part` (a local uuid of the instance's prefab) from the
// removed list of the instance rooted at `root`; the caller updates the instance afterwards.
bool restore_removed(Scene& scene, Entity root, const Uuid& part);
// The deleted parts of the instance rooted at `root` with their names in `prefab` (resolved),
// topmost deletions only, in prefab order. Parts the prefab no longer has are skipped.
struct RemovedPart {
    Uuid part;
    std::string name;
};
[[nodiscard]] std::vector<RemovedPart> removed_parts(const Scene& scene, Entity root, const Prefab& prefab);

// Drops the scene override of `component` on `e`, whole and per field, or with `field` only that
// field's override (the caller updates the instance afterwards).
bool remove_override(Scene& scene, Entity e, std::string_view component, const Prefab& prefab, std::string_view field = {});

namespace detail {
void register_prefab_serializers(SerializerRegistry& registry);
}

} // namespace victus::scene
