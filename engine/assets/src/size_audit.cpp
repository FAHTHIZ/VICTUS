// SPDX-License-Identifier: Apache-2.0
// Asset size audit (ADR-1145): packed bytes per asset and unused assets. See size_audit.hpp.
#include "gamut/assets/size_audit.hpp"

#include "gamut/core/hash.hpp"

#include <algorithm>
#include <filesystem>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace gamut::assets {

namespace {

namespace sfs = std::filesystem;

std::uint64_t file_bytes(const fs::Path& p) {
    std::error_code ec;
    const auto n = sfs::file_size(p, ec);
    return ec ? 0 : static_cast<std::uint64_t>(n);
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

std::string parent_of(std::string_view rel) {
    const auto slash = rel.rfind('/');
    return slash == std::string_view::npos ? std::string() : std::string(rel.substr(0, slash));
}

// Model formats that name textures and buffers relative to their own folder.
bool names_siblings(std::string_view path) {
    const std::string ext = lower(fs::Path(std::string(path)).extension().string());
    return ext == ".gltf" || ext == ".obj" || ext == ".mtl" || ext == ".fbx";
}

// Kinds that only matter when something refers to them. Scenes are entry points, string tables
// load by locale and unknown files may be read by name, so those are never reported.
bool can_be_unused(AssetKind k) {
    return k != AssetKind::Scene && k != AssetKind::StringTable && k != AssetKind::Unknown;
}

constexpr std::uint64_t kMaxModelScan = 64ull << 20;

} // namespace

SizeAudit audit_sizes(const AssetDatabase& db, const ReferenceIndex* refs) {
    ReferenceIndex built;
    if (!refs) {
        built = ReferenceIndex::build(db);
        refs = &built;
    }
    const auto& records = db.records();
    std::unordered_map<std::string, std::size_t> by_file; // project-relative source -> record index
    for (std::size_t i = 0; i < records.size(); ++i) by_file.emplace(project_relative(records[i]), i);
    std::unordered_map<Uuid, std::size_t, UuidHash> by_uuid;
    for (std::size_t i = 0; i < records.size(); ++i) by_uuid.emplace(records[i].uuid, i);

    // users[i]: files referring to record i; a file that is another asset is kept as its index.
    std::vector<std::unordered_set<std::string>> users(records.size());
    for (const AssetReference& r : refs->all()) {
        auto it = by_uuid.find(r.target);
        if (it == by_uuid.end()) continue;
        if (r.file == project_relative(records[it->second])) continue;
        users[it->second].insert(r.file);
    }
    // Model files naming files beside them (folder-relative URIs the index does not resolve).
    for (std::size_t m = 0; m < records.size(); ++m) {
        if (!names_siblings(records[m].path)) continue;
        const fs::Path src = db.source_path(records[m]);
        if (file_bytes(src) > kMaxModelScan) continue;
        auto bytes = fs::read_binary(src);
        if (!bytes) continue;
        const std::string_view text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
        const std::string folder = parent_of(records[m].path);
        for (std::size_t i = 0; i < records.size(); ++i) {
            if (i == m) continue;
            const std::string& p = records[i].path;
            if (!folder.empty() && !(p.size() > folder.size() && p.starts_with(folder) && p[folder.size()] == '/')) continue;
            const std::string_view rel = folder.empty() ? std::string_view(p) : std::string_view(p).substr(folder.size() + 1);
            if (text.find(rel) != std::string_view::npos) users[i].insert(project_relative(records[m]));
        }
    }

    SizeAudit audit;
    audit.assets.reserve(records.size());
    for (std::size_t i = 0; i < records.size(); ++i) {
        const AssetRecord& r = records[i];
        AssetSize a;
        a.uuid = r.uuid;
        a.path = r.path;
        a.kind = r.kind;
        a.source_bytes = file_bytes(db.source_path(r));
        a.cooked = r.importer == "texture" || r.importer == "gltf";
        if (a.cooked) {
            a.cooked_bytes = file_bytes(db.cooked_path(r.uuid));
            if (a.cooked_bytes == 0) {
                a.not_imported = true;
            } else if (r.importer == "gltf") {
                a.cooked_bytes += file_bytes(db.skeleton_path(r.uuid));
            }
        }
        a.packed_bytes = a.cooked && !a.not_imported ? a.cooked_bytes : a.source_bytes;
        a.users = static_cast<std::uint32_t>(users[i].size());
        audit.assets.push_back(std::move(a));
    }

    // Used = reachable from the roots: files that are not assets (scenes/, gamut.project), scenes
    // and kinds the engine loads without a reference (string tables by locale, unknown files).
    std::unordered_map<std::string, std::vector<std::size_t>> uses; // file -> records it refers to
    for (std::size_t i = 0; i < records.size(); ++i)
        for (const std::string& f : users[i]) uses[f].push_back(i);
    std::vector<char> live(records.size(), 0);
    std::vector<std::string> todo;
    for (const auto& [file, targets] : uses)
        if (!by_file.contains(file)) todo.push_back(file);
    for (std::size_t i = 0; i < records.size(); ++i)
        if (!can_be_unused(records[i].kind)) {
            live[i] = 1;
            todo.push_back(project_relative(records[i]));
        }
    while (!todo.empty()) {
        const std::string f = std::move(todo.back());
        todo.pop_back();
        auto it = uses.find(f);
        if (it == uses.end()) continue;
        for (const std::size_t t : it->second)
            if (!live[t]) {
                live[t] = 1;
                todo.push_back(project_relative(records[t]));
            }
    }
    std::vector<char> unused(records.size(), 0);
    for (std::size_t i = 0; i < records.size(); ++i) unused[i] = live[i] ? 0 : 1;
    for (std::size_t i = 0; i < records.size(); ++i) {
        AssetSize& a = audit.assets[i];
        a.unused = unused[i] != 0;
        a.used_only_by_unused = a.unused && a.users > 0;
        audit.packed_bytes += a.packed_bytes;
        audit.source_bytes += a.source_bytes;
        if (a.unused) {
            ++audit.unused;
            audit.unused_bytes += a.packed_bytes;
        }
        if (a.not_imported) ++audit.not_imported;
        const auto k = static_cast<std::size_t>(a.kind);
        if (k < audit.kind_bytes.size()) {
            audit.kind_bytes[k] += a.packed_bytes;
            ++audit.kind_count[k];
        }
    }
    std::ranges::sort(audit.assets, [](const AssetSize& x, const AssetSize& y) {
        return x.packed_bytes != y.packed_bytes ? x.packed_bytes > y.packed_bytes : x.path < y.path;
    });
    return audit;
}

} // namespace gamut::assets
