// SPDX-License-Identifier: Apache-2.0
// Render subdivision (ADR-0791): Loop subdivision of a body's skin and the parts welded to it.
#include "gamut/anatomy/anatomy.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <utility>

namespace gamut::anatomy {
namespace {

using math::Vec3;

constexpr int kMaxLevels = 2;

std::uint64_t edge_key(std::uint32_t a, std::uint32_t b) {
    if (a > b) std::swap(a, b);
    return (std::uint64_t(a) << 32) | b;
}

struct PosKey {
    std::uint32_t x, y, z;
    bool operator==(const PosKey&) const = default;
};
struct PosHash {
    std::size_t operator()(const PosKey& k) const noexcept {
        std::uint64_t h = k.x * 0x9E3779B97F4A7C15ull;
        h ^= (h >> 29) + k.y * 0xBF58476D1CE4E5B9ull;
        h ^= (h >> 31) + k.z * 0x94D049BB133111EBull;
        return std::size_t(h ^ (h >> 32));
    }
};
PosKey pos_key(Vec3 p) {
    // +0 and -0 weld together.
    const auto bits = [](float f) { return f == 0.0f ? 0u : std::bit_cast<std::uint32_t>(f); };
    return {bits(p.x), bits(p.y), bits(p.z)};
}

// Parts that are smoothed: the skin ("skin", "skin_hidden") and every opaque, closed part that
// shares a welded position with it (eye sockets, mouth cavity).
std::vector<char> smoothed_parts(const Body& b, const std::vector<std::uint32_t>& weld, std::uint32_t welded) {
    std::vector<char> in(b.parts.size(), 0), mark(welded, 0);
    const auto eligible = [&](const BodyPart& p) { return !p.double_sided && p.alpha_cutoff <= 0.0f && !p.open; };
    bool any_skin = false;
    for (std::size_t k = 0; k < b.parts.size(); ++k)
        if (b.parts[k].name.rfind("skin", 0) == 0) in[k] = 1, any_skin = true;
    if (!any_skin) // not a MIMIC-style body: smooth every eligible part
        for (std::size_t k = 0; k < b.parts.size(); ++k) in[k] = eligible(b.parts[k]);
    for (bool grew = true; grew;) {
        grew = false;
        for (std::size_t k = 0; k < b.parts.size(); ++k) {
            if (!in[k]) continue;
            const BodyPart& p = b.parts[k];
            for (std::uint32_t i = p.first_index; i < p.first_index + p.index_count; ++i) mark[weld[b.indices[i]]] = 1;
        }
        for (std::size_t k = 0; k < b.parts.size(); ++k) {
            if (in[k] || !eligible(b.parts[k])) continue;
            const BodyPart& p = b.parts[k];
            for (std::uint32_t i = p.first_index; i < p.first_index + p.index_count; ++i)
                if (mark[weld[b.indices[i]]]) {
                    in[k] = 1;
                    grew = true;
                    break;
                }
        }
    }
    return in;
}

struct Edge {
    std::uint32_t count{0};
    std::uint32_t opp[2]{0, 0};
    std::uint32_t id{0}; // index among welded edges
    int part{-1};        // part of the first face
    bool seam{false};    // faces from two parts meet here (lip and eyelid rims): kept as a crease
    [[nodiscard]] bool sharp() const noexcept { return count != 2 || seam; }
};

Body subdivide_once(const Body& b, SubdivisionLevel& L) {
    const std::uint32_t n = std::uint32_t(b.positions.size());
    // Weld render vertices by position.
    std::vector<std::uint32_t> weld(n);
    std::vector<std::uint32_t> rep; // welded -> a render vertex
    {
        std::unordered_map<PosKey, std::uint32_t, PosHash> at;
        at.reserve(n);
        for (std::uint32_t v = 0; v < n; ++v) {
            const auto [it, fresh] = at.try_emplace(pos_key(b.positions[v]), std::uint32_t(rep.size()));
            if (fresh) rep.push_back(v);
            weld[v] = it->second;
        }
    }
    const std::uint32_t W = std::uint32_t(rep.size());
    const std::vector<char> part_in = smoothed_parts(b, weld, W);
    const std::size_t nt = b.indices.size() / 3;
    std::vector<int> tri_part(nt, -1);
    for (std::size_t k = 0; k < b.parts.size(); ++k)
        for (std::uint32_t t = b.parts[k].first_index / 3; t < (b.parts[k].first_index + b.parts[k].index_count) / 3; ++t)
            if (t < nt) tri_part[t] = int(k);
    const auto smoothed = [&](std::size_t t) { return tri_part[t] >= 0 && part_in[std::size_t(tri_part[t])]; };

    // Welded edges of the smoothed triangles.
    std::unordered_map<std::uint64_t, Edge> edges;
    edges.reserve(nt * 2);
    std::vector<char> in_v(W, 0);
    for (std::size_t t = 0; t < nt; ++t) {
        if (!smoothed(t)) continue;
        const std::uint32_t w[3] = {weld[b.indices[3 * t]], weld[b.indices[3 * t + 1]], weld[b.indices[3 * t + 2]]};
        if (w[0] == w[1] || w[1] == w[2] || w[0] == w[2]) continue; // degenerate after welding
        for (int e = 0; e < 3; ++e) {
            in_v[w[e]] = 1;
            auto [it, fresh] = edges.try_emplace(edge_key(w[e], w[(e + 1) % 3]));
            Edge& E = it->second;
            if (fresh) E.id = std::uint32_t(edges.size() - 1), E.part = tri_part[t];
            else if (E.part != tri_part[t]) E.seam = true;
            if (E.count < 2) E.opp[E.count] = w[(e + 2) % 3];
            ++E.count;
        }
    }
    // Neighbours per welded vertex (CSR) and their crease flags.
    std::vector<std::uint32_t> nb_start(W + 1, 0);
    for (const auto& [k, E] : edges) ++nb_start[std::uint32_t(k >> 32) + 1], ++nb_start[std::uint32_t(k) + 1];
    for (std::uint32_t w = 0; w < W; ++w) nb_start[w + 1] += nb_start[w];
    std::vector<std::uint32_t> nb(nb_start[W]), fill(nb_start.begin(), nb_start.end() - 1);
    std::vector<char> crease(nb_start[W]);
    for (const auto& [k, E] : edges) {
        const std::uint32_t a = std::uint32_t(k >> 32), c = std::uint32_t(k);
        crease[fill[a]] = E.sharp();
        nb[fill[a]++] = c;
        crease[fill[c]] = E.sharp();
        nb[fill[c]++] = a;
    }

    // Rows: original vertices first (same indices), then one vertex per smoothed render edge.
    L.from_vertices = n;
    L.start.assign(1, 0);
    L.src.clear();
    L.weight.clear();
    const auto push = [&](std::uint32_t s, float w) {
        L.src.push_back(s);
        L.weight.push_back(w);
    };
    for (std::uint32_t v = 0; v < n; ++v) {
        const std::uint32_t w = weld[v];
        if (!in_v[w]) {
            push(v, 1.0f);
        } else {
            const std::uint32_t b0 = nb_start[w], b1 = nb_start[w + 1], val = b1 - b0;
            std::uint32_t creases = 0, cr[2] = {0, 0};
            for (std::uint32_t i = b0; i < b1; ++i)
                if (crease[i]) {
                    if (creases < 2) cr[creases] = nb[i];
                    ++creases;
                }
            if (creases == 0 && val >= 3) {
                const float beta = val == 3 ? 3.0f / 16.0f : 3.0f / (8.0f * float(val));
                push(rep[w], 1.0f - float(val) * beta);
                for (std::uint32_t i = b0; i < b1; ++i) push(rep[nb[i]], beta);
            } else if (creases == 2) {
                push(rep[w], 0.75f);
                push(rep[cr[0]], 0.125f);
                push(rep[cr[1]], 0.125f);
            } else {
                push(rep[w], 1.0f); // corner or non-manifold vertex stays
            }
        }
        L.start.push_back(std::uint32_t(L.src.size()));
    }
    std::unordered_map<std::uint64_t, std::uint32_t> mid; // render edge -> new vertex
    mid.reserve(nt * 2);
    std::vector<std::uint32_t> mid_weld; // new vertex -> welded edge id
    const auto midpoint = [&](std::uint32_t ra, std::uint32_t rb) {
        const auto [it, fresh] = mid.try_emplace(edge_key(ra, rb), n + std::uint32_t(mid_weld.size()));
        if (!fresh) return it->second;
        const std::uint32_t wa = weld[ra], wb = weld[rb];
        const Edge& E = edges.at(edge_key(wa, wb));
        mid_weld.push_back(E.id);
        // Rows refer to the welded representatives, so the copies of a seam edge coincide.
        const std::uint32_t lo = std::min(wa, wb), hi = std::max(wa, wb);
        if (!E.sharp()) {
            push(rep[lo], 0.375f);
            push(rep[hi], 0.375f);
            push(rep[E.opp[0]], 0.125f);
            push(rep[E.opp[1]], 0.125f);
        } else {
            push(rep[lo], 0.5f);
            push(rep[hi], 0.5f);
        }
        L.start.push_back(std::uint32_t(L.src.size()));
        return it->second;
    };

    Body o = b;
    o.indices.clear();
    o.indices.reserve(b.indices.size() * 2);
    std::vector<std::uint32_t> part_first(b.parts.size(), ~0u), part_count(b.parts.size(), 0);
    for (std::size_t t = 0; t < nt; ++t) {
        const std::uint32_t a = b.indices[3 * t], c1 = b.indices[3 * t + 1], c2 = b.indices[3 * t + 2];
        const int k = tri_part[t];
        if (k >= 0 && part_first[std::size_t(k)] == ~0u) part_first[std::size_t(k)] = std::uint32_t(o.indices.size());
        const std::size_t before = o.indices.size();
        const bool degenerate = weld[a] == weld[c1] || weld[c1] == weld[c2] || weld[a] == weld[c2];
        if (smoothed(t) && !degenerate) {
            const std::uint32_t ab = midpoint(a, c1), bc = midpoint(c1, c2), ca = midpoint(c2, a);
            for (const std::uint32_t x : {a, ab, ca, ab, c1, bc, ca, bc, c2, ab, bc, ca}) o.indices.push_back(x);
        } else {
            o.indices.insert(o.indices.end(), {a, c1, c2});
        }
        if (k >= 0) part_count[std::size_t(k)] += std::uint32_t(o.indices.size() - before);
    }
    for (std::size_t k = 0; k < b.parts.size(); ++k) {
        o.parts[k].first_index = part_first[k] == ~0u ? std::uint32_t(o.indices.size()) : part_first[k];
        o.parts[k].index_count = part_count[k];
    }

    // Plain Loop shrinks convex detail by O(edge^2) (6-9 mm on the 30 mm cage at the nipples and
    // thighs), which would undo MIMIC's measured girths. Positions therefore use Loop applied to a
    // pre-sharpened cage, S (2I - S0) where S0 is the vertex rule: the originals land within a
    // fraction of a millimetre of where they were, and the stencil stays linear. Skin weights and
    // UVs use the plain (convex) rows.
    SubdivisionLevel C;
    C.from_vertices = n;
    C.start.assign(1, 0);
    {
        std::vector<float> acc(n, 0.0f);
        std::vector<std::uint32_t> used;
        const std::uint32_t rows = std::uint32_t(L.start.size() - 1);
        for (std::uint32_t i = 0; i < rows; ++i) {
            for (std::uint32_t r = L.start[i]; r < L.start[i + 1]; ++r) {
                const std::uint32_t u = L.src[r];
                const float w = L.weight[r];
                const bool ident = L.start[u + 1] - L.start[u] == 1 && L.src[L.start[u]] == u;
                const auto add = [&](std::uint32_t s, float x) {
                    if (acc[s] == 0.0f) used.push_back(s);
                    acc[s] += x;
                    if (acc[s] == 0.0f) acc[s] = 1e-30f; // keep it listed
                };
                if (ident) {
                    add(u, w);
                } else {
                    add(u, 2.0f * w);
                    for (std::uint32_t q = L.start[u]; q < L.start[u + 1]; ++q) add(L.src[q], -w * L.weight[q]);
                }
            }
            for (const std::uint32_t s : used) {
                if (std::fabs(acc[s]) > 1e-7f) {
                    C.src.push_back(s);
                    C.weight.push_back(acc[s]);
                }
                acc[s] = 0.0f;
            }
            used.clear();
            C.start.push_back(std::uint32_t(C.src.size()));
        }
    }
    // Vertex data through the rows.
    const std::uint32_t m = std::uint32_t(L.start.size() - 1);
    o.positions.assign(m, Vec3{0, 0, 0});
    o.uvs.resize(m);
    o.skin_joints.resize(m);
    o.skin_weights.resize(m);
    o.normals.resize(m);
    const bool has_uv = b.uvs.size() == n, has_skin = b.skin_joints.size() == n && b.skin_weights.size() == n;
    for (std::uint32_t i = 0; i < m; ++i) {
        Vec3 p{0, 0, 0};
        for (std::uint32_t r = C.start[i]; r < C.start[i + 1]; ++r) p = p + b.positions[C.src[r]] * C.weight[r];
        o.positions[i] = p;
        if (i < n) {
            if (has_uv) o.uvs[i] = b.uvs[i];
            if (has_skin) o.skin_joints[i] = b.skin_joints[i], o.skin_weights[i] = b.skin_weights[i];
            if (b.normals.size() == n) o.normals[i] = b.normals[i];
        }
    }
    // New vertices: UVs from their own render edge (linear), weights from their row.
    for (const auto& [k, v] : mid) {
        const std::uint32_t ra = std::uint32_t(k >> 32), rb = std::uint32_t(k);
        if (has_uv) o.uvs[v] = {0.5f * (b.uvs[ra][0] + b.uvs[rb][0]), 0.5f * (b.uvs[ra][1] + b.uvs[rb][1])};
    }
    if (has_skin) {
        for (std::uint32_t i = 0; i < m; ++i) {
            if (L.start[i + 1] - L.start[i] == 1 && L.src[L.start[i]] == i) continue; // unchanged original
            std::array<std::pair<float, std::uint16_t>, 64> acc{};
            std::size_t na = 0;
            for (std::uint32_t r = L.start[i]; r < L.start[i + 1]; ++r) {
                const std::uint32_t s = L.src[r];
                for (int j = 0; j < kSkinInfluences; ++j) {
                    const float w = b.skin_weights[s][std::size_t(j)] * L.weight[r];
                    if (w <= 0.0f) continue;
                    const std::uint16_t jt = b.skin_joints[s][std::size_t(j)];
                    std::size_t q = 0;
                    while (q < na && acc[q].second != jt) ++q;
                    if (q == na) {
                        if (na == acc.size()) continue;
                        acc[na++] = {0.0f, jt};
                    }
                    acc[q].first += w;
                }
            }
            std::sort(acc.begin(), acc.begin() + std::ptrdiff_t(na), [](const auto& x, const auto& y) { return x.first > y.first; });
            float sum = 0;
            for (std::size_t q = 0; q < std::min<std::size_t>(kSkinInfluences, na); ++q) sum += acc[q].first;
            SkinJoints jo{};
            SkinWeights wo{};
            for (std::size_t q = 0; q < std::min<std::size_t>(kSkinInfluences, na); ++q) {
                jo[q] = acc[q].second;
                wo[q] = sum > 0 ? acc[q].first / sum : 0.0f;
            }
            if (na == 0) jo = b.skin_joints[L.src[L.start[i]]], wo = b.skin_weights[L.src[L.start[i]]];
            o.skin_joints[i] = jo;
            o.skin_weights[i] = wo;
        }
    }
    // Smooth normals over the subdivided parts, per welded position (edge vertices weld by edge).
    {
        const std::uint32_t WE = W + std::uint32_t(edges.size());
        const auto wid = [&](std::uint32_t v) { return v < n ? weld[v] : W + mid_weld[v - n]; };
        std::vector<Vec3> acc(WE, Vec3{0, 0, 0});
        std::vector<char> touched(m, 0);
        for (std::size_t k = 0; k < b.parts.size(); ++k) {
            if (!part_in[k]) continue;
            for (std::uint32_t i = o.parts[k].first_index; i + 2 < o.parts[k].first_index + o.parts[k].index_count; i += 3) {
                const std::uint32_t v0 = o.indices[i], v1 = o.indices[i + 1], v2 = o.indices[i + 2];
                const Vec3 f = math::cross(o.positions[v1] - o.positions[v0], o.positions[v2] - o.positions[v0]);
                for (const std::uint32_t v : {v0, v1, v2}) {
                    acc[wid(v)] = acc[wid(v)] + f;
                    touched[v] = 1;
                }
            }
        }
        for (std::uint32_t v = 0; v < m; ++v) {
            if (!touched[v]) continue;
            const Vec3 a = acc[wid(v)];
            const float l = math::length(a);
            if (l > 1e-20f) o.normals[v] = a * (1.0f / l);
        }
    }
    L = std::move(C);
    o.subdivision = std::uint8_t(b.subdivision + 1);
    o.stats.vertices = m;
    return o;
}

} // namespace

std::uint32_t Subdivision::vertices() const noexcept {
    return levels.empty() ? 0 : std::uint32_t(levels.back().start.size() - 1);
}

std::vector<Vec3> Subdivision::apply(std::span<const Vec3> cage) const {
    std::vector<Vec3> cur(cage.begin(), cage.end()), next;
    for (const SubdivisionLevel& L : levels) {
        if (cur.size() != L.from_vertices) return {};
        const std::size_t m = L.start.size() - 1;
        next.assign(m, Vec3{0, 0, 0});
        for (std::size_t i = 0; i < m; ++i)
            for (std::uint32_t r = L.start[i]; r < L.start[i + 1]; ++r) next[i] = next[i] + cur[L.src[r]] * L.weight[r];
        std::swap(cur, next);
    }
    return cur;
}

Body subdivide(const Body& body, int levels, Subdivision* stencil) {
    levels = std::clamp(levels, 0, kMaxLevels);
    if (stencil) stencil->levels.clear();
    Body cur = body;
    for (int l = 0; l < levels; ++l) {
        SubdivisionLevel L;
        cur = subdivide_once(cur, L);
        if (stencil) stencil->levels.push_back(std::move(L));
    }
    return cur;
}

std::vector<Expression> subdivide_expressions(const Subdivision& stencil, std::span<const Expression> shapes) {
    std::vector<Expression> out;
    out.reserve(shapes.size());
    if (stencil.levels.empty()) {
        out.assign(shapes.begin(), shapes.end());
        return out;
    }
    const std::uint32_t n0 = stencil.levels.front().from_vertices;
    std::vector<Vec3> dp(n0), dn(n0);
    for (const Expression& e : shapes) {
        std::fill(dp.begin(), dp.end(), Vec3{0, 0, 0});
        std::fill(dn.begin(), dn.end(), Vec3{0, 0, 0});
        for (std::size_t i = 0; i < e.indices.size(); ++i) {
            if (e.indices[i] >= n0) continue;
            if (i < e.position_deltas.size()) dp[e.indices[i]] = e.position_deltas[i];
            if (i < e.normal_deltas.size()) dn[e.indices[i]] = e.normal_deltas[i];
        }
        const std::vector<Vec3> sp = stencil.apply(dp), sn = stencil.apply(dn);
        Expression s;
        s.name = e.name;
        for (std::uint32_t v = 0; v < sp.size(); ++v) {
            if (sp[v].x == 0.0f && sp[v].y == 0.0f && sp[v].z == 0.0f && sn[v].x == 0.0f && sn[v].y == 0.0f && sn[v].z == 0.0f)
                continue;
            s.indices.push_back(v);
            s.position_deltas.push_back(sp[v]);
            s.normal_deltas.push_back(sn[v]);
        }
        out.push_back(std::move(s));
    }
    return out;
}

} // namespace gamut::anatomy
