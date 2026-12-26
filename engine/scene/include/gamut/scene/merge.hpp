// SPDX-License-Identifier: Apache-2.0
// Three-way merge of Gamut JSON documents (ADR-0578): scenes, prefabs, materials, animation
// controllers, behaviour trees, dialogue, sequences, string tables, import settings and the
// project file. Used by `gamut merge`, which git runs as a merge driver, so two people who edit
// different objects or different fields of one scene no longer get a text conflict.
//
// The merge works on the JSON tree, not on lines:
//  - objects merge key by key (ours' key order, then keys only theirs added);
//  - arrays of objects that carry an identity (`uuid`, `id`, `name`, `key`, or a prefab
//    override's `component` + `field`) merge element by element, so added, removed, reordered
//    and edited entities are matched by identity rather than by position;
//  - arrays of strings merge as sets (additions and removals from both sides);
//  - vectors of two to four numbers (`position`, `scale`, colours) merge axis by axis, so moving
//    an object along X on one side and along Z on the other is clean; unit quaternions
//    (`rotation`) stay whole, since mixing two rotations' components makes a third;
//  - lists of objects or lists without an identity (spline points, keys, polygon rings) merge
//    by position when neither side added or removed an element and no element changed on both
//    sides (ADR-1227); when a length changed, both sides are aligned to the base with diff3
//    (ADR-1228), so insertions, removals and edits in different stretches merge; a stretch
//    changed on both sides makes the list one conflict, so a reorder is never mixed with an edit;
//  - every other value (numbers, longer number lists, mixed arrays) is atomic: if both sides
//    changed it to different values, that is a conflict.
// Arrays whose elements have a `parent` reference are re-ordered stably so parents come before
// children (prefabs require the root first). An element whose parent was deleted on the other
// side is kept and reported, because silently dropping someone's new object loses work.
//
// Conflicts never stop the merge: each is reported with a readable path and the three values,
// and the merged document holds ours' value (or theirs' with MergePrefer::Theirs).
#pragma once
#include "gamut/core/json.hpp"
#include "gamut/core/result.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace gamut::scene {

enum class MergePrefer { Ours, Theirs };

enum class MergeConflictKind {
    BothChanged,       // both sides set different values
    BothAdded,         // no common ancestor, both sides added different values
    ChangedAndDeleted, // one side changed what the other deleted
    ParentDeleted,     // an element's parent no longer exists in the merge
};

struct MergeConflict {
    MergeConflictKind kind{MergeConflictKind::BothChanged};
    std::string path;   // readable location, e.g. entities["Player" 1a2b3c4d].components.Transform.position
    json::Value base;   // null when absent
    json::Value ours;   // null when absent (deleted)
    json::Value theirs; // null when absent (deleted)
    bool took_theirs{false};
};

struct MergeOptions {
    MergePrefer prefer{MergePrefer::Ours};
};

struct MergeStats {
    std::size_t changes_from_ours{0};   // values where only ours differed from base
    std::size_t changes_from_theirs{0}; // values where only theirs differed from base (taken)
    std::size_t elements_added{0};      // identity elements added by either side
    std::size_t elements_removed{0};    // identity elements removed by either side
};

struct MergeResult {
    json::Value merged;
    std::vector<MergeConflict> conflicts;
    MergeStats stats;
    [[nodiscard]] bool clean() const noexcept { return conflicts.empty(); }
};

// `base` may be null (git passes an empty ancestor when both sides added the file). `ours` and
// `theirs` must be JSON objects; documents whose `format` differ are rejected because merging a
// scene with a material is never meaningful.
[[nodiscard]] Result<MergeResult> merge_documents(const json::Value& base, const json::Value& ours, const json::Value& theirs,
                                                  const MergeOptions& options = {});

[[nodiscard]] const char* to_string(MergeConflictKind kind) noexcept;

// One line per conflict, for terminals and git's output.
[[nodiscard]] std::string describe_conflicts(const std::vector<MergeConflict>& conflicts, std::size_t max_lines = 50);

// {"format": "gamut.merge_report", "version": 1, "conflicts": [...], "stats": {...}}
[[nodiscard]] json::Value merge_report(const MergeResult& result);

// Two-way structural diff (ADR-0580), used by Studio's version-control panel to summarise what
// changed in a scene or asset since the last commit. Uses the same identity rules as the merge:
// an entity that moved in the list is not a change, an edited entity is one change listing the
// fields that differ.
enum class DocumentChangeKind { Added, Removed, Changed };
struct DocumentChange {
    DocumentChangeKind kind{DocumentChangeKind::Changed};
    std::string path;                // readable location (see MergeConflict::path)
    std::vector<std::string> fields; // for a changed identity element: the paths inside it that changed
};
struct DocumentDiff {
    std::vector<DocumentChange> changes; // at most `max_changes`; the counts include the rest
    std::size_t added{0}, removed{0}, changed{0};
    bool truncated{false};
    [[nodiscard]] bool empty() const noexcept { return added + removed + changed == 0; }
    // "2 added, 1 removed, 3 changed" or "no changes".
    [[nodiscard]] std::string summary() const;
};
[[nodiscard]] DocumentDiff diff_documents(const json::Value& before, const json::Value& after, std::size_t max_changes = 200);
[[nodiscard]] const char* to_string(DocumentChangeKind kind) noexcept;

} // namespace gamut::scene
