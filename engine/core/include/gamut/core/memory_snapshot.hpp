// SPDX-License-Identifier: Apache-2.0
#pragma once
// Memory snapshots for the profiler (ADR-0565): what each subsystem holds, grouped into
// categories with their largest items, captured on demand, compared and saved as JSON.
// The snapshot is a plain data model; the subsystems that own memory report into it.
#include "gamut/core/json.hpp"
#include "gamut/core/result.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gamut::memory {

struct MemoryItem {
    std::string name;
    std::uint64_t bytes{0};
};

struct MemoryCategory {
    std::string name;
    std::uint64_t bytes{0};        // every item, listed or not
    std::uint64_t count{0};        // items reported
    std::vector<MemoryItem> items; // largest first; at most finish()'s limit
    bool truncated{false};         // items beyond the limit were dropped (their bytes stay in `bytes`)
};

struct MemorySnapshot {
    std::string label;
    std::uint64_t frame{0};
    std::vector<MemoryCategory> categories;

    // Adds `bytes` to `category` (created on first use, in report order). An empty item name
    // counts toward the total without being listed (aggregate memory).
    void add(std::string_view category, std::string_view item, std::uint64_t bytes);
    // Sorts every category's items largest first (ties by name) and keeps `max_items` per category.
    void finish(std::size_t max_items = 256);
    [[nodiscard]] const MemoryCategory* find(std::string_view category) const noexcept;
    [[nodiscard]] std::uint64_t total() const noexcept;
};

// One change between two snapshots: a category total (item empty) or a listed item.
struct MemoryDelta {
    std::string category;
    std::string item;
    std::uint64_t before{0};
    std::uint64_t after{0};
    [[nodiscard]] std::int64_t delta() const noexcept {
        return static_cast<std::int64_t>(after) - static_cast<std::int64_t>(before);
    }
};

// Category totals and listed items whose size changed, largest change first. An item missing
// from a truncated list is unknown rather than zero, so it is only compared where both lists
// are complete or it appears in both.
[[nodiscard]] std::vector<MemoryDelta> diff(const MemorySnapshot& before, const MemorySnapshot& after);

// Adds the largest sampled allocation sites (ADR-1186) as the "Heap allocation sites (sampled)"
// category, named by allocation_site_name. Nothing when sampling never recorded a site.
void add_allocation_sites(MemorySnapshot& snapshot, std::size_t max_sites = 64);

// {"format":"gamut.memory_snapshot","version":1,...}
[[nodiscard]] json::Value to_json(const MemorySnapshot& snapshot);
[[nodiscard]] Result<MemorySnapshot> snapshot_from_json(const json::Value& value);

// "12.4 MiB", "512 B": the profiler's byte label.
[[nodiscard]] std::string format_bytes(double bytes);

} // namespace gamut::memory
