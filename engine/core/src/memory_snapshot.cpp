// SPDX-License-Identifier: Apache-2.0
#include "gamut/core/memory_snapshot.hpp"
#include "gamut/core/memory.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <map>

namespace gamut::memory {

void add_allocation_sites(MemorySnapshot& snapshot, std::size_t max_sites) {
    for (const memory::AllocationSite& site : memory::allocation_sites(max_sites))
        snapshot.add("Heap allocation sites (sampled)", memory::allocation_site_name(site), site.bytes);
}

void MemorySnapshot::add(std::string_view category, std::string_view item, std::uint64_t bytes) {
    auto it = std::find_if(categories.begin(), categories.end(), [&](const MemoryCategory& c) { return c.name == category; });
    if (it == categories.end()) {
        categories.push_back(MemoryCategory{std::string(category), 0, 0, {}, false});
        it = categories.end() - 1;
    }
    it->bytes += bytes;
    if (item.empty()) return;
    ++it->count;
    it->items.push_back(MemoryItem{std::string(item), bytes});
}

void MemorySnapshot::finish(std::size_t max_items) {
    for (auto& c : categories) {
        std::sort(c.items.begin(), c.items.end(), [](const MemoryItem& a, const MemoryItem& b) {
            return a.bytes != b.bytes ? a.bytes > b.bytes : a.name < b.name;
        });
        if (c.items.size() > max_items) {
            c.items.resize(max_items);
            c.truncated = true;
        }
    }
}

const MemoryCategory* MemorySnapshot::find(std::string_view category) const noexcept {
    for (const auto& c : categories)
        if (c.name == category) return &c;
    return nullptr;
}

std::uint64_t MemorySnapshot::total() const noexcept {
    std::uint64_t n = 0;
    for (const auto& c : categories) n += c.bytes;
    return n;
}

std::vector<MemoryDelta> diff(const MemorySnapshot& before, const MemorySnapshot& after) {
    std::vector<MemoryDelta> out;
    std::vector<std::string> names;
    for (const auto& c : before.categories) names.push_back(c.name);
    for (const auto& c : after.categories)
        if (std::find(names.begin(), names.end(), c.name) == names.end()) names.push_back(c.name);
    static const MemoryCategory empty{};
    for (const auto& name : names) {
        const MemoryCategory* a = before.find(name);
        const MemoryCategory* b = after.find(name);
        const MemoryCategory& ca = a ? *a : empty;
        const MemoryCategory& cb = b ? *b : empty;
        if (ca.bytes != cb.bytes) out.push_back({name, {}, ca.bytes, cb.bytes});
        // Items with the same name are summed (a name may repeat, e.g. two entities' clips).
        std::map<std::string, std::pair<std::uint64_t, std::uint64_t>> items; // name -> (before, after)
        std::map<std::string, std::uint8_t> seen;                          // bit 1 before, bit 2 after
        for (const auto& i : ca.items) { items[i.name].first += i.bytes; seen[i.name] |= 1; }
        for (const auto& i : cb.items) { items[i.name].second += i.bytes; seen[i.name] |= 2; }
        for (const auto& [item, ab] : items) {
            const std::uint8_t s = seen[item];
            if (s == 2 && ca.truncated) continue; // may have been below the old list's cut
            if (s == 1 && cb.truncated) continue;
            if (ab.first != ab.second) out.push_back({name, item, ab.first, ab.second});
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const MemoryDelta& x, const MemoryDelta& y) {
        const auto dx = std::llabs(x.delta()), dy = std::llabs(y.delta());
        if (dx != dy) return dx > dy;
        return x.item.empty() && !y.item.empty(); // a category before its items on ties
    });
    return out;
}

json::Value to_json(const MemorySnapshot& s) {
    json::Value root = json::Value::object();
    root.set("format", "gamut.memory_snapshot");
    root.set("version", 1);
    root.set("label", s.label);
    root.set("frame", s.frame);
    json::Value cats = json::Value::array();
    for (const auto& c : s.categories) {
        json::Value cv = json::Value::object();
        cv.set("name", c.name);
        cv.set("bytes", c.bytes);
        cv.set("count", c.count);
        cv.set("truncated", c.truncated);
        json::Value items = json::Value::array();
        for (const auto& i : c.items) {
            json::Value iv = json::Value::object();
            iv.set("name", i.name);
            iv.set("bytes", i.bytes);
            items.push(std::move(iv));
        }
        cv.set("items", std::move(items));
        cats.push(std::move(cv));
    }
    root.set("categories", std::move(cats));
    return root;
}

Result<MemorySnapshot> snapshot_from_json(const json::Value& v) {
    if (!v.is_object() || v["format"].as_string_or("") != "gamut.memory_snapshot")
        return make_error(ErrorCode::ParseError, "not a gamut.memory_snapshot document");
    const auto version = v["version"].as_int(0);
    if (version != 1)
        return make_error(ErrorCode::VersionMismatch, std::format("memory snapshot version {} is not supported (1)", version));
    auto count = [](const json::Value& n) { return static_cast<std::uint64_t>(std::max<std::int64_t>(0, n.as_int(0))); };
    MemorySnapshot s;
    s.label = v["label"].as_string_or("");
    s.frame = count(v["frame"]);
    if (const json::Value* cats = v.find("categories"); cats && cats->is_array()) {
        for (const auto& cv : cats->as_array()) {
            if (!cv.is_object()) return make_error(ErrorCode::ParseError, "memory snapshot category is not an object");
            MemoryCategory c;
            c.name = cv["name"].as_string_or("");
            c.bytes = count(cv["bytes"]);
            c.count = count(cv["count"]);
            c.truncated = cv["truncated"].as_bool(false);
            if (const json::Value* items = cv.find("items"); items && items->is_array())
                for (const auto& iv : items->as_array()) c.items.push_back({iv["name"].as_string_or(""), count(iv["bytes"])});
            s.categories.push_back(std::move(c));
        }
    }
    return s;
}

std::string format_bytes(double bytes) {
    const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    int u = 0;
    const bool neg = bytes < 0;
    double b = neg ? -bytes : bytes;
    while (b >= 1024.0 && u < 4) {
        b /= 1024.0;
        ++u;
    }
    if (u == 0) return std::format("{}{:.0f} B", neg ? "-" : "", b);
    return std::format("{}{:.1f} {}", neg ? "-" : "", b, units[u]);
}

} // namespace gamut::memory
