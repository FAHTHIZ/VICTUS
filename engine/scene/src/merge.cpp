// SPDX-License-Identifier: Apache-2.0
// Three-way JSON merge for Gamut documents (ADR-0578). See merge.hpp for the rules.
#include "gamut/scene/merge.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace gamut::scene {
namespace {

using json::Array;
using json::Object;
using json::Value;

struct Ctx {
    const MergeOptions& options;
    MergeResult& out;
};

bool identifier_like(std::string_view key) {
    if (key.empty() || std::isdigit(static_cast<unsigned char>(key.front()))) return false;
    return std::all_of(key.begin(), key.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; });
}

std::string child_path(const std::string& path, std::string_view key) {
    if (identifier_like(key)) return path.empty() ? std::string(key) : path + "." + std::string(key);
    std::string p = path;
    p += "[\"";
    p += key;
    p += "\"]";
    return p;
}

// The identity rule chosen for an array of objects.
struct Identity {
    std::string field;    // "uuid", "id", "name", "key"; empty for prefab overrides
    bool override_pair{false}; // `component` + `field`
};

std::optional<std::string> identity_of(const Value& element, const Identity& id) {
    if (!element.is_object()) return std::nullopt;
    if (id.override_pair) {
        const Value* c = element.find("component");
        const Value* f = element.find("field");
        if (!c || !f || !c->is_string() || !f->is_string()) return std::nullopt;
        return c->as_string() + "\x1f" + f->as_string();
    }
    const Value* v = element.find(id.field);
    if (!v || !v->is_string() || v->as_string().empty()) return std::nullopt;
    return v->as_string();
}

bool array_has_identity(const Value* array, const Identity& id) {
    if (!array) return true;
    std::unordered_set<std::string> seen;
    for (const Value& e : array->as_array()) {
        auto key = identity_of(e, id);
        if (!key || !seen.insert(*key).second) return false;
    }
    return true;
}

std::optional<Identity> find_identity(const Value* b, const Value& o, const Value& t) {
    if (o.size() + t.size() + (b ? b->size() : 0) == 0) return std::nullopt;
    static const Identity kCandidates[] = {{"uuid", false}, {"id", false}, {"name", false}, {"key", false}, {"", true}};
    for (const Identity& id : kCandidates)
        if (array_has_identity(b, id) && array_has_identity(&o, id) && array_has_identity(&t, id)) return id;
    return std::nullopt;
}

bool unique_strings(const Value* array) {
    if (!array) return true;
    std::unordered_set<std::string> seen;
    for (const Value& e : array->as_array())
        if (!e.is_string() || !seen.insert(e.as_string()).second) return false;
    return true;
}

std::string element_label(const Value& element, const std::string& key, const Identity& id) {
    std::string label;
    if (id.override_pair) {
        label = element["component"].as_string_or("") + "." + element["field"].as_string_or("");
        return label;
    }
    if (id.field != "name") {
        if (const Value* n = element.find("name"); n && n->is_string()) label = "\"" + n->as_string() + "\" ";
        label += id.field == "uuid" ? key.substr(0, 8) : key;
        return label;
    }
    return "\"" + key + "\"";
}

Value pick(Ctx& ctx, MergeConflictKind kind, const std::string& path, const Value* b, const Value& o, const Value& t) {
    MergeConflict c;
    c.kind = kind;
    c.path = path.empty() ? "(document)" : path;
    if (b) c.base = *b;
    c.ours = o;
    c.theirs = t;
    c.took_theirs = ctx.options.prefer == MergePrefer::Theirs;
    ctx.out.conflicts.push_back(std::move(c));
    return ctx.options.prefer == MergePrefer::Theirs ? t : o;
}

// One side kept (and changed) a value the other deleted. Returns whether to keep `kept`.
bool changed_and_deleted(Ctx& ctx, const std::string& path, const Value& base, const Value& kept, bool kept_is_ours) {
    MergeConflict c;
    c.kind = MergeConflictKind::ChangedAndDeleted;
    c.path = path;
    c.base = base;
    if (kept_is_ours) c.ours = kept;
    else c.theirs = kept;
    const bool keep = ctx.options.prefer == MergePrefer::Ours ? kept_is_ours : !kept_is_ours;
    c.took_theirs = ctx.options.prefer == MergePrefer::Theirs;
    ctx.out.conflicts.push_back(std::move(c));
    return keep;
}

Value merge_value(Ctx& ctx, const Value* b, const Value& o, const Value& t, const std::string& path);

Value merge_object(Ctx& ctx, const Value* b, const Value& o, const Value& t, const std::string& path) {
    const Value* bo = b && b->is_object() ? b : nullptr;
    Object result;
    for (const auto& [key, ov] : o.as_object()) {
        const Value* tv = t.find(key);
        const Value* bv = bo ? bo->find(key) : nullptr;
        const std::string p = child_path(path, key);
        if (tv) {
            result.emplace_back(key, merge_value(ctx, bv, ov, *tv, p));
        } else if (!bv) {
            ++ctx.out.stats.changes_from_ours; // added by ours
            result.emplace_back(key, ov);
        } else if (*bv == ov) {
            ++ctx.out.stats.changes_from_theirs; // deleted by theirs
        } else if (changed_and_deleted(ctx, p, *bv, ov, true)) {
            result.emplace_back(key, ov);
        }
    }
    for (const auto& [key, tv] : t.as_object()) {
        if (o.find(key)) continue;
        const Value* bv = bo ? bo->find(key) : nullptr;
        const std::string p = child_path(path, key);
        if (!bv) {
            ++ctx.out.stats.changes_from_theirs; // added by theirs
            result.emplace_back(key, tv);
        } else if (*bv == tv) {
            ++ctx.out.stats.changes_from_ours; // deleted by ours
        } else if (changed_and_deleted(ctx, p, *bv, tv, false)) {
            result.emplace_back(key, tv);
        }
    }
    return Value(std::move(result));
}

Value merge_string_set(Ctx& ctx, const Value& b, const Value& o, const Value& t) {
    std::unordered_set<std::string> in_b, in_o, in_t;
    for (const Value& e : b.as_array()) in_b.insert(e.as_string());
    for (const Value& e : o.as_array()) in_o.insert(e.as_string());
    for (const Value& e : t.as_array()) in_t.insert(e.as_string());
    Array result;
    for (const Value& e : o.as_array()) {
        if (in_b.count(e.as_string()) && !in_t.count(e.as_string())) {
            ++ctx.out.stats.changes_from_theirs; // removed by theirs
            continue;
        }
        result.push_back(e);
    }
    for (const Value& e : t.as_array()) {
        if (in_b.count(e.as_string()) || in_o.count(e.as_string())) continue;
        ++ctx.out.stats.changes_from_theirs; // added by theirs
        result.push_back(e);
    }
    return Value(std::move(result));
}

struct Indexed {
    std::vector<std::string> order;
    std::unordered_map<std::string, std::size_t> index;
};

Indexed index_array(const Value* array, const Identity& id) {
    Indexed x;
    if (!array) return x;
    for (std::size_t i = 0; i < array->size(); ++i) {
        std::string key = *identity_of((*array)[i], id);
        x.index.emplace(key, i);
        x.order.push_back(std::move(key));
    }
    return x;
}

// Identities of `a` that also exist in `other`, in `a`'s order.
std::vector<std::string> common_order(const Indexed& a, const Indexed& other) {
    std::vector<std::string> r;
    for (const std::string& k : a.order)
        if (other.index.count(k)) r.push_back(k);
    return r;
}

Value identity_list(const std::vector<std::string>& ids) {
    Array a;
    for (const std::string& k : ids) a.emplace_back(k);
    return Value(std::move(a));
}

// Re-parents elements whose parent vanished and orders parents before children. Only for
// uuid-keyed arrays whose elements use `parent` (scene and prefab entity lists).
void repair_hierarchy(Ctx& ctx, Array& elements, const std::string& path, const Value* b, const Value& o, const Value& t) {
    bool has_parents = false;
    std::unordered_map<std::string, std::size_t> present;
    for (std::size_t i = 0; i < elements.size(); ++i) {
        present.emplace(elements[i]["uuid"].as_string(), i);
        if (const Value* p = elements[i].find("parent"); p && p->is_string()) has_parents = true;
    }
    if (!has_parents) return;
    // Parent links from every input, to walk up past deleted ancestors.
    std::unordered_map<std::string, std::string> known_parent;
    for (const Value* arr : {b, &o, &t}) {
        if (!arr || !arr->is_array()) continue;
        for (const Value& e : arr->as_array()) {
            const Value* u = e.find("uuid");
            if (!u || !u->is_string()) continue;
            const Value* p = e.find("parent");
            known_parent.emplace(u->as_string(), p && p->is_string() ? p->as_string() : std::string{});
        }
    }
    for (Value& e : elements) {
        const Value* p = e.find("parent");
        if (!p || !p->is_string() || present.count(p->as_string())) continue;
        const std::string missing = p->as_string();
        if (!known_parent.count(missing)) continue; // never part of these documents: leave alone
        std::string ancestor = missing;
        for (int guard = 0; guard < 256 && !ancestor.empty() && !present.count(ancestor); ++guard) {
            auto it = known_parent.find(ancestor);
            ancestor = it == known_parent.end() ? std::string{} : it->second;
        }
        MergeConflict c;
        c.kind = MergeConflictKind::ParentDeleted;
        c.path = path + "[" + element_label(e, e["uuid"].as_string(), Identity{"uuid", false}) + "].parent";
        c.base = Value(missing);
        c.ours = ancestor.empty() ? Value() : Value(ancestor);
        c.theirs = c.ours;
        ctx.out.conflicts.push_back(std::move(c));
        if (ancestor.empty() || !present.count(ancestor)) {
            Object& obj = e.as_object();
            obj.erase(std::remove_if(obj.begin(), obj.end(), [](const auto& kv) { return kv.first == "parent"; }), obj.end());
        } else {
            e.set("parent", Value(ancestor));
        }
    }
    // Stable order with parents first; skip the work when it already holds.
    auto parent_of = [](const Value& e) -> std::string {
        const Value* p = e.find("parent");
        return p && p->is_string() ? p->as_string() : std::string{};
    };
    bool ordered = true;
    {
        std::unordered_set<std::string> seen;
        for (const Value& e : elements) {
            const std::string p = parent_of(e);
            if (!p.empty() && present.count(p) && !seen.count(p)) { ordered = false; break; }
            seen.insert(e["uuid"].as_string());
        }
    }
    if (ordered) return;
    std::vector<bool> emitted(elements.size(), false);
    std::unordered_set<std::string> done;
    Array sorted;
    sorted.reserve(elements.size());
    for (bool progress = true; progress && sorted.size() < elements.size();) {
        progress = false;
        for (std::size_t i = 0; i < elements.size(); ++i) {
            if (emitted[i]) continue;
            const std::string p = parent_of(elements[i]);
            if (!p.empty() && present.count(p) && !done.count(p)) continue;
            emitted[i] = true;
            done.insert(elements[i]["uuid"].as_string());
            sorted.push_back(elements[i]);
            progress = true;
        }
    }
    if (sorted.size() < elements.size()) {
        // A parent cycle (each side re-parented one object under the other): report and keep
        // the remaining elements as roots so the scene still loads.
        for (std::size_t i = 0; i < elements.size(); ++i) {
            if (emitted[i]) continue;
            Value e = elements[i];
            MergeConflict c;
            c.kind = MergeConflictKind::BothChanged;
            c.path = path + "[" + element_label(e, e["uuid"].as_string(), Identity{"uuid", false}) + "].parent (cycle)";
            c.ours = e["parent"];
            c.theirs = e["parent"];
            ctx.out.conflicts.push_back(std::move(c));
            Object& obj = e.as_object();
            obj.erase(std::remove_if(obj.begin(), obj.end(), [](const auto& kv) { return kv.first == "parent"; }), obj.end());
            sorted.push_back(std::move(e));
        }
    }
    elements = std::move(sorted);
}

Value merge_keyed(Ctx& ctx, const Value* b, const Value& o, const Value& t, const std::string& path, const Identity& id) {
    const Indexed ib = index_array(b, id), io = index_array(&o, id), it = index_array(&t, id);
    const bool ours_reordered = common_order(io, ib) != common_order(ib, io);
    const bool theirs_reordered = common_order(it, ib) != common_order(ib, it);
    bool primary_is_theirs = theirs_reordered && !ours_reordered;
    if (ours_reordered && theirs_reordered && common_order(io, it) != common_order(it, io)) {
        const Value base_order = identity_list(ib.order);
        pick(ctx, MergeConflictKind::BothChanged, path + " (order)", b ? &base_order : nullptr, identity_list(io.order),
             identity_list(it.order));
        primary_is_theirs = ctx.options.prefer == MergePrefer::Theirs;
    }
    const Indexed& primary = primary_is_theirs ? it : io;
    const Indexed& secondary = primary_is_theirs ? io : it;

    // Final order: the primary side's order, with elements only the secondary side has placed
    // after the nearest element that precedes them on that side.
    std::vector<std::string> front;
    std::unordered_map<std::string, std::vector<std::string>> after;
    const std::string* anchor = nullptr;
    for (const std::string& key : secondary.order) {
        if (primary.index.count(key)) {
            anchor = &key;
            continue;
        }
        (anchor ? after[*anchor] : front).push_back(key);
    }
    std::vector<std::string> order = front;
    order.reserve(io.order.size() + it.order.size());
    for (const std::string& key : primary.order) {
        order.push_back(key);
        if (auto a = after.find(key); a != after.end()) order.insert(order.end(), a->second.begin(), a->second.end());
    }

    Array result;
    result.reserve(order.size());
    for (const std::string& key : order) {
        const auto bi = ib.index.find(key);
        const auto oi = io.index.find(key);
        const auto ti = it.index.find(key);
        const Value* be = bi == ib.index.end() ? nullptr : &(*b)[bi->second];
        const Value* oe = oi == io.index.end() ? nullptr : &o[oi->second];
        const Value* te = ti == it.index.end() ? nullptr : &t[ti->second];
        if (!oe && !te) continue; // every key in `order` comes from ours or theirs
        const Value& any = oe ? *oe : *te;
        const std::string p = path + "[" + element_label(any, key, id) + "]";
        if (oe && te) {
            result.push_back(merge_value(ctx, be, *oe, *te, p));
        } else if (!be) {
            ++ctx.out.stats.elements_added;
            if (oe) ++ctx.out.stats.changes_from_ours;
            else ++ctx.out.stats.changes_from_theirs;
            result.push_back(any);
        } else if (*be == any) {
            ++ctx.out.stats.elements_removed; // the other side deleted it unchanged
            if (oe) ++ctx.out.stats.changes_from_theirs;
            else ++ctx.out.stats.changes_from_ours;
        } else if (changed_and_deleted(ctx, p, *be, any, oe != nullptr)) {
            result.push_back(any);
        }
    }
    // Deleted on both sides: counted once.
    for (const std::string& key : ib.order)
        if (!io.index.count(key) && !it.index.count(key)) ++ctx.out.stats.elements_removed;
    if (!id.override_pair && id.field == "uuid") repair_hierarchy(ctx, result, path, b, o, t);
    return Value(std::move(result));
}

// A short list of plain numbers: a position, scale, size, colour or similar.
bool small_vector(const Value& v) {
    if (!v.is_array() || v.size() < 2 || v.size() > 4) return false;
    return std::ranges::all_of(v.as_array(), [](const Value& e) { return e.is_number(); });
}

bool unit_length(const Value& v) {
    double sq = 0.0;
    for (const Value& e : v.as_array()) sq += e.as_number() * e.as_number();
    return std::abs(sq - 1.0) < 1e-3;
}

// Merges two edits of one vector axis by axis: one person moving an object along X and another
// along Z is not a conflict. Unit quaternions stay whole, because mixing the components of two
// rotations gives a rotation neither person made (any 4-vector of length 1 on all three sides
// counts as one, so a colour such as [0, 0, 0, 1] is also kept whole; that only costs a conflict).
// Returns nothing when an axis was changed differently by both sides; the caller reports the
// whole vector then.
std::optional<Value> merge_vector(Ctx& ctx, const Value& b, const Value& o, const Value& t) {
    if (!small_vector(b) || !small_vector(o) || !small_vector(t)) return std::nullopt;
    if (b.size() != o.size() || b.size() != t.size()) return std::nullopt;
    if (b.size() == 4 && unit_length(b) && unit_length(o) && unit_length(t)) return std::nullopt;
    Array merged;
    merged.reserve(b.size());
    bool from_ours = false, from_theirs = false;
    for (std::size_t i = 0; i < b.size(); ++i) {
        const Value &bi = b[i], &oi = o[i], &ti = t[i];
        if (oi == ti || bi == ti) {
            from_ours = from_ours || !(oi == bi);
            merged.push_back(oi);
        } else if (bi == oi) {
            from_theirs = true;
            merged.push_back(ti);
        } else {
            return std::nullopt;
        }
    }
    if (from_ours) ++ctx.out.stats.changes_from_ours;
    if (from_theirs) ++ctx.out.stats.changes_from_theirs;
    return Value(std::move(merged));
}

// Lists of objects or lists without an identity field (spline points, keys, polygon rings): when
// no element was added or removed and no element was changed by both sides, each position takes
// the side that changed it. Anything else (a length change, or one position edited on both sides,
// which is also what a reorder against an edit looks like) is left to the caller as one conflict,
// so a reordered list is never stitched together from two orders.
std::optional<Value> merge_positional(Ctx& ctx, const Value& b, const Value& o, const Value& t) {
    if (b.size() != o.size() || b.size() != t.size() || b.size() == 0) return std::nullopt;
    const auto structured = [](const Value& v) {
        return std::ranges::all_of(v.as_array(), [](const Value& e) { return e.is_object() || e.is_array(); });
    };
    if (!structured(b) || !structured(o) || !structured(t)) return std::nullopt;
    for (std::size_t i = 0; i < b.size(); ++i)
        if (!(o[i] == b[i]) && !(t[i] == b[i]) && !(o[i] == t[i])) return std::nullopt;
    Array merged;
    merged.reserve(b.size());
    bool from_ours = false, from_theirs = false;
    for (std::size_t i = 0; i < b.size(); ++i) {
        if (t[i] == b[i] || o[i] == t[i]) {
            from_ours = from_ours || !(o[i] == b[i]);
            merged.push_back(o[i]);
        } else {
            from_theirs = true;
            merged.push_back(t[i]);
        }
    }
    if (from_ours) ++ctx.out.stats.changes_from_ours;
    if (from_theirs) ++ctx.out.stats.changes_from_theirs;
    return Value(std::move(merged));
}

bool structured_list(const Value& v) {
    return std::ranges::all_of(v.as_array(), [](const Value& e) { return e.is_object() || e.is_array(); });
}

// For each element of `base`, the index of the element of `side` it is matched with by a longest
// common subsequence of equal elements, or -1 when `side` removed or replaced it. Returns nothing
// when the lists are too long for the quadratic table (the caller then keeps the list whole).
std::optional<std::vector<std::ptrdiff_t>> lcs_match(const Array& base, const Array& side) {
    const std::size_t nb = base.size(), ns = side.size();
    std::vector<std::ptrdiff_t> match(nb, -1);
    // Common prefix and suffix need no table, and are most of a typical edit.
    std::size_t pre = 0;
    while (pre < nb && pre < ns && base[pre] == side[pre]) {
        match[pre] = static_cast<std::ptrdiff_t>(pre);
        ++pre;
    }
    std::size_t suf = 0;
    while (suf < nb - pre && suf < ns - pre && base[nb - 1 - suf] == side[ns - 1 - suf]) {
        match[nb - 1 - suf] = static_cast<std::ptrdiff_t>(ns - 1 - suf);
        ++suf;
    }
    const std::size_t mb = nb - pre - suf, ms = ns - pre - suf;
    if (mb == 0 || ms == 0) return match;
    constexpr std::size_t kMaxCells = std::size_t{1} << 22; // 4M cells, 16 MB
    if ((mb + 1) > kMaxCells / (ms + 1)) return std::nullopt;
    // table[i][j]: LCS length of base[pre+i..] and side[pre+j..] within the middle range.
    std::vector<std::uint32_t> table((mb + 1) * (ms + 1), 0);
    const auto at = [&](std::size_t i, std::size_t j) -> std::uint32_t& { return table[i * (ms + 1) + j]; };
    for (std::size_t i = mb; i-- > 0;)
        for (std::size_t j = ms; j-- > 0;)
            at(i, j) = base[pre + i] == side[pre + j] ? at(i + 1, j + 1) + 1 : std::max(at(i + 1, j), at(i, j + 1));
    for (std::size_t i = 0, j = 0; i < mb && j < ms;) {
        if (base[pre + i] == side[pre + j]) {
            match[pre + i] = static_cast<std::ptrdiff_t>(pre + j);
            ++i;
            ++j;
        } else if (at(i + 1, j) >= at(i, j + 1)) {
            ++i;
        } else {
            ++j;
        }
    }
    return match;
}

// Lists of objects or lists without an identity whose length changed on at least one side: the
// diff3 algorithm (as git uses for lines; Khanna, Kunal and Pierce, "A Formal Investigation of
// Diff3", 2007). Both sides are aligned to the base by a longest common subsequence of equal
// elements; runs where an element is unchanged on all three sides are stable, and each run
// between two stable ones takes the side that changed it. Two people inserting, removing or
// editing points in different stretches of one spline merge cleanly. A run changed on both sides
// in different ways (including both inserting at the same place) returns nothing, and the caller
// reports the whole list as one conflict, as before.
std::optional<Value> merge_aligned(Ctx& ctx, const Value& b, const Value& o, const Value& t) {
    if (!structured_list(b) || !structured_list(o) || !structured_list(t)) return std::nullopt;
    const Array &ba = b.as_array(), &oa = o.as_array(), &ta = t.as_array();
    const auto mo = lcs_match(ba, oa);
    const auto mt = lcs_match(ba, ta);
    if (!mo || !mt) return std::nullopt;
    const auto same = [](const Array& x, std::size_t x0, std::size_t x1, const Array& y, std::size_t y0, std::size_t y1) {
        if (x1 - x0 != y1 - y0) return false;
        for (std::size_t k = 0; k < x1 - x0; ++k)
            if (!(x[x0 + k] == y[y0 + k])) return false;
        return true;
    };
    Array merged;
    merged.reserve(std::max(oa.size(), ta.size()));
    bool from_ours = false, from_theirs = false;
    std::size_t ib = 0, io = 0, it = 0;
    const auto at_stable = [&](std::size_t i) {
        return (*mo)[i] == static_cast<std::ptrdiff_t>(io) && (*mt)[i] == static_cast<std::ptrdiff_t>(it);
    };
    for (;;) {
        while (ib < ba.size() && at_stable(ib)) {
            merged.push_back(ba[ib]);
            ++ib;
            ++io;
            ++it;
        }
        if (ib == ba.size() && io == oa.size() && it == ta.size()) break;
        // The next base element kept by both sides ends this unstable run.
        std::size_t jb = ib;
        while (jb < ba.size() && ((*mo)[jb] < 0 || (*mt)[jb] < 0)) ++jb;
        const std::size_t jo = jb < ba.size() ? static_cast<std::size_t>((*mo)[jb]) : oa.size();
        const std::size_t jt = jb < ba.size() ? static_cast<std::size_t>((*mt)[jb]) : ta.size();
        const bool ours_same = same(oa, io, jo, ba, ib, jb);
        const bool theirs_same = same(ta, it, jt, ba, ib, jb);
        const Array* src = nullptr;
        std::size_t s0 = 0, s1 = 0;
        if (ours_same) {
            src = &ta;
            s0 = it;
            s1 = jt;
            from_theirs = from_theirs || !theirs_same;
        } else if (theirs_same || same(oa, io, jo, ta, it, jt)) {
            src = &oa;
            s0 = io;
            s1 = jo;
            from_ours = true;
        } else {
            return std::nullopt;
        }
        for (std::size_t k = s0; k < s1; ++k) merged.push_back((*src)[k]);
        ib = jb;
        io = jo;
        it = jt;
    }
    if (from_ours) ++ctx.out.stats.changes_from_ours;
    if (from_theirs) ++ctx.out.stats.changes_from_theirs;
    return Value(std::move(merged));
}

Value merge_value(Ctx& ctx, const Value* b, const Value& o, const Value& t, const std::string& path) {
    if (o == t) return o;
    if (b && *b == o) {
        ++ctx.out.stats.changes_from_theirs;
        return t;
    }
    if (b && *b == t) {
        ++ctx.out.stats.changes_from_ours;
        return o;
    }
    if (o.is_object() && t.is_object() && (!b || b->is_object())) return merge_object(ctx, b, o, t, path);
    if (o.is_array() && t.is_array() && (!b || b->is_array())) {
        if (auto id = find_identity(b, o, t)) return merge_keyed(ctx, b, o, t, path, *id);
        if (b && unique_strings(b) && unique_strings(&o) && unique_strings(&t)) return merge_string_set(ctx, *b, o, t);
        if (b) {
            if (auto v = merge_vector(ctx, *b, o, t)) return std::move(*v);
            if (auto v = merge_positional(ctx, *b, o, t)) return std::move(*v);
            if (b->size() != o.size() || b->size() != t.size())
                if (auto v = merge_aligned(ctx, *b, o, t)) return std::move(*v);
        }
    }
    return pick(ctx, b ? MergeConflictKind::BothChanged : MergeConflictKind::BothAdded, path, b, o, t);
}

struct DiffCtx {
    DocumentDiff& out;
    std::size_t max;
    void add(DocumentChange c) {
        switch (c.kind) {
        case DocumentChangeKind::Added: ++out.added; break;
        case DocumentChangeKind::Removed: ++out.removed; break;
        case DocumentChangeKind::Changed: ++out.changed; break;
        }
        if (out.changes.size() < max) out.changes.push_back(std::move(c));
        else out.truncated = true;
    }
};

// Paths inside `path` where `a` and `b` differ (identity arrays compared by identity, reorders
// ignored), appended to `fields` (at most 16).
void changed_fields(const Value& a, const Value& b, const std::string& path, std::vector<std::string>& fields) {
    if (fields.size() >= 16 || a == b) return;
    if (a.is_object() && b.is_object()) {
        for (const auto& [k, v] : a.as_object()) {
            const Value* w = b.find(k);
            if (!w) fields.push_back(child_path(path, k));
            else changed_fields(v, *w, child_path(path, k), fields);
        }
        for (const auto& [k, v] : b.as_object())
            if (!a.find(k)) fields.push_back(child_path(path, k));
        return;
    }
    if (a.is_array() && b.is_array())
        if (auto id = find_identity(nullptr, a, b); id && !a.as_array().empty() && a.as_array().front().is_object()) {
            const Indexed ia = index_array(&a, *id), ib = index_array(&b, *id);
            for (const std::string& k : ia.order) {
                const Value& ea = a[ia.index.at(k)];
                const std::string p = path + "[" + element_label(ea, k, *id) + "]";
                if (auto it = ib.index.find(k); it == ib.index.end()) fields.push_back(p);
                else changed_fields(ea, b[it->second], p, fields);
            }
            for (const std::string& k : ib.order)
                if (!ia.index.count(k)) fields.push_back(path + "[" + element_label(b[ib.index.at(k)], k, *id) + "]");
            return;
        }
    fields.push_back(path.empty() ? std::string("(document)") : path);
}

void diff_value(DiffCtx& ctx, const Value& a, const Value& b, const std::string& path) {
    if (a == b) return;
    if (a.is_object() && b.is_object()) {
        for (const auto& [k, v] : a.as_object()) {
            const Value* w = b.find(k);
            if (!w) ctx.add({DocumentChangeKind::Removed, child_path(path, k), {}});
            else diff_value(ctx, v, *w, child_path(path, k));
        }
        for (const auto& [k, v] : b.as_object())
            if (!a.find(k)) ctx.add({DocumentChangeKind::Added, child_path(path, k), {}});
        return;
    }
    if (a.is_array() && b.is_array() && (a.size() + b.size()) > 0) {
        const Value& probe = a.size() ? a[0] : b[0];
        if (probe.is_object())
            if (auto id = find_identity(nullptr, a, b)) {
                const Indexed ia = index_array(&a, *id), ib = index_array(&b, *id);
                for (const std::string& k : ia.order) {
                    const Value& ea = a[ia.index.at(k)];
                    const std::string p = path + "[" + element_label(ea, k, *id) + "]";
                    auto it = ib.index.find(k);
                    if (it == ib.index.end()) {
                        ctx.add({DocumentChangeKind::Removed, p, {}});
                        continue;
                    }
                    const Value& eb = b[it->second];
                    if (ea == eb) continue;
                    DocumentChange c{DocumentChangeKind::Changed, path + "[" + element_label(eb, k, *id) + "]", {}};
                    changed_fields(ea, eb, "", c.fields);
                    ctx.add(std::move(c));
                }
                for (const std::string& k : ib.order)
                    if (!ia.index.count(k)) ctx.add({DocumentChangeKind::Added, path + "[" + element_label(b[ib.index.at(k)], k, *id) + "]", {}});
                return;
            }
    }
    ctx.add({DocumentChangeKind::Changed, path.empty() ? std::string("(document)") : path, {}});
}

std::string short_json(const Value& v, bool absent) {
    if (absent) return "(deleted)";
    std::string s = json::stringify(v, false);
    if (s.size() > 60) s = s.substr(0, 57) + "...";
    return s;
}

} // namespace

const char* to_string(MergeConflictKind kind) noexcept {
    switch (kind) {
    case MergeConflictKind::BothChanged: return "both changed";
    case MergeConflictKind::BothAdded: return "both added";
    case MergeConflictKind::ChangedAndDeleted: return "changed and deleted";
    case MergeConflictKind::ParentDeleted: return "parent deleted";
    }
    return "conflict";
}

Result<MergeResult> merge_documents(const Value& base, const Value& ours, const Value& theirs, const MergeOptions& options) {
    if (!ours.is_object()) return make_error(ErrorCode::InvalidArgument, "ours is not a JSON object");
    if (!theirs.is_object()) return make_error(ErrorCode::InvalidArgument, "theirs is not a JSON object");
    if (!base.is_null() && !base.is_object()) return make_error(ErrorCode::InvalidArgument, "base is not a JSON object");
    const Value* fo = ours.find("format");
    const Value* ft = theirs.find("format");
    if (fo && ft && fo->is_string() && ft->is_string() && fo->as_string() != ft->as_string())
        return make_error(ErrorCode::InvalidArgument,
                          "documents have different formats: '" + fo->as_string() + "' and '" + ft->as_string() + "'");
    MergeResult result;
    Ctx ctx{options, result};
    result.merged = merge_value(ctx, base.is_null() ? nullptr : &base, ours, theirs, "");
    return result;
}

const char* to_string(DocumentChangeKind kind) noexcept {
    switch (kind) {
    case DocumentChangeKind::Added: return "added";
    case DocumentChangeKind::Removed: return "removed";
    case DocumentChangeKind::Changed: return "changed";
    }
    return "changed";
}

std::string DocumentDiff::summary() const {
    if (empty()) return "no changes";
    std::string s;
    auto part = [&](std::size_t n, const char* what) {
        if (!n) return;
        if (!s.empty()) s += ", ";
        s += std::format("{} {}", n, what);
    };
    part(added, "added");
    part(removed, "removed");
    part(changed, "changed");
    return s;
}

DocumentDiff diff_documents(const Value& before, const Value& after, std::size_t max_changes) {
    DocumentDiff d;
    DiffCtx ctx{d, max_changes};
    diff_value(ctx, before, after, "");
    return d;
}

std::string describe_conflicts(const std::vector<MergeConflict>& conflicts, std::size_t max_lines) {
    std::string out;
    std::size_t n = 0;
    for (const MergeConflict& c : conflicts) {
        if (n++ == max_lines) {
            out += "  ... and " + std::to_string(conflicts.size() - max_lines) + " more\n";
            break;
        }
        out += "  " + c.path + ": " + to_string(c.kind);
        if (c.kind == MergeConflictKind::ParentDeleted) {
            out += c.ours.is_null() ? ", kept as a root object\n" : ", moved under " + c.ours.as_string_or("") + "\n";
            continue;
        }
        const bool ours_absent = c.kind == MergeConflictKind::ChangedAndDeleted && c.ours.is_null();
        const bool theirs_absent = c.kind == MergeConflictKind::ChangedAndDeleted && c.theirs.is_null();
        out += " (ours " + short_json(c.ours, ours_absent) + ", theirs " + short_json(c.theirs, theirs_absent) + "; kept " +
               (c.took_theirs ? "theirs" : "ours") + ")\n";
    }
    return out;
}

Value merge_report(const MergeResult& result) {
    Value report = Value::object();
    report.set("format", "gamut.merge_report");
    report.set("version", 1);
    Value list = Value::array();
    for (const MergeConflict& c : result.conflicts) {
        Value e = Value::object();
        e.set("path", c.path);
        e.set("kind", to_string(c.kind));
        e.set("base", c.base);
        e.set("ours", c.ours);
        e.set("theirs", c.theirs);
        e.set("kept", c.took_theirs ? "theirs" : "ours");
        list.push(std::move(e));
    }
    report.set("conflicts", std::move(list));
    Value stats = Value::object();
    stats.set("changes_from_ours", static_cast<std::uint64_t>(result.stats.changes_from_ours));
    stats.set("changes_from_theirs", static_cast<std::uint64_t>(result.stats.changes_from_theirs));
    stats.set("elements_added", static_cast<std::uint64_t>(result.stats.elements_added));
    stats.set("elements_removed", static_cast<std::uint64_t>(result.stats.elements_removed));
    report.set("stats", std::move(stats));
    return report;
}

} // namespace gamut::scene
