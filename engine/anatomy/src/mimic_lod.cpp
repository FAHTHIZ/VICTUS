// SPDX-License-Identifier: Apache-2.0
// MIMIC levels of detail (ADR-0620). Every level is a new index list over the body's own vertices,
// so skin weights, UVs and the ARKit morph targets apply to every level unchanged; this matches the
// engine's index-only mesh LODs (render::MeshData::lods).
//
// Surfaces (skin, socket, eyes, mouth) are simplified by quadric-error edge collapse (Garland and
// Heckbert 1997) restricted to half-edge collapses, which move a vertex onto an existing neighbour
// and so never create vertices. Part borders (including UV seams, which are borders in index space,
// and the lid and lip openings shared with the socket and mouth parts) are locked, so neighbouring
// parts stay sealed at every level. Quadrics on the head are weighted up so the face keeps its detail
// longest, as MetaHuman's LODs do. One progressive run per part records each level's triangles.
// Hair-like parts (lashes, brows) are thinned by whole strands; small parts drop out at far levels.
#include "gamut/anatomy/mimic.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <queue>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gamut::anatomy::mimic {
namespace {

using math::Vec3;

constexpr int kLevels = 4;
constexpr float kHeadWeight = 12.0f; // collapse cost multiplier on the head (the face keeps detail longest)
constexpr float kHeadGate = 3.0f; // the head's distance caps are this much tighter
// Largest distance a collapse may reach per level, for a 1.75 m body (scaled by height).
constexpr float kCap[kLevels] = {0.0015f, 0.004f, 0.010f, 0.016f};

// What happens to a part at LOD 1..4: `ratio` keeps that fraction of its triangles by edge
// collapse (1 = unchanged, 0 = dropped); a non-zero `strand` thins hair by keeping one strand in
// `stride` (strand = triangles per strand; stride 0 = dropped).
struct Rule {
    std::string_view part;
    std::array<float, kLevels> ratio;
    int strand{0};
    std::array<int, kLevels> stride{};
};
constexpr float kSkin = -1.0f; // use LodOptions::skin_ratio
constexpr Rule kRules[] = {
    {"skin", {kSkin, kSkin, kSkin, kSkin}},
    {"eye_socket", {kSkin, kSkin, kSkin, kSkin}},
    {"eye_sclera", {0.6f, 0.35f, 0.2f, 0.1f}},
    {"eye_iris", {0.6f, 0.35f, 0.2f, 0.1f}},
    {"eye_pupil", {0.6f, 0.35f, 0.2f, 0.1f}},
    {"eye_cornea", {0.6f, 0.35f, 0.2f, 0}},
    {"mouth_bag", {0.5f, 0.25f, 0.15f, 0.08f}},
    {"teeth_upper", {0.5f, 0.3f, 0.15f, 0}},
    {"teeth_lower", {0.5f, 0.3f, 0.15f, 0}},
    {"gum_upper", {0.5f, 0.3f, 0.15f, 0}},
    {"gum_lower", {0.5f, 0.3f, 0.15f, 0}},
    {"tongue", {0.5f, 0.3f, 0.15f, 0}},
    {"eye_lashes", {}, 8, {2, 4, 0, 0}},
    {"eye_tearline", {1, 1, 0, 0}},
    {"eye_caruncle", {1, 1, 0, 0}},
    {"eye_occlusion", {1, 1, 1, 0}},
    {"eye_occlusion_mid", {1, 1, 0, 0}},
    {"eye_occlusion_outer", {1, 0, 0, 0}},
    {"eye_brows", {}, 6, {2, 3, 0, 0}},
};

// Hair cards are ribbons of (segments + 1) vertex rows laid out contiguously, two triangles per
// segment (a, a+2, a+1 / a+1, a+2, a+3). Far levels re-index fewer rows of the same vertices
// (index-only, so the cards keep their exact silhouette at the kept rows) and thin whole cards.
std::vector<std::vector<std::uint32_t>> hair_card_lods(const std::vector<std::uint32_t>& tris, std::size_t levels) {
    struct Card {
        std::uint32_t first;
        int seg;
    };
    std::vector<Card> cards;
    for (std::size_t q = 0; q + 6 <= tris.size(); q += 6) {
        const std::uint32_t a = tris[q];
        if (!cards.empty() && a == cards.back().first + std::uint32_t(2 * cards.back().seg)) ++cards.back().seg;
        else cards.push_back({a, 1});
    }
    // Row stride per level relative to the card's segments, and the fraction of cards kept.
    constexpr int kRows[kLevels] = {2, 3, 4, 6};
    constexpr int kKeepOf[kLevels][2] = {{1, 1}, {3, 4}, {1, 2}, {1, 3}}; // keep n of every m cards
    std::vector<std::vector<std::uint32_t>> out(levels);
    for (std::size_t k = 0; k < levels; ++k)
        for (std::size_t ci = 0; ci < cards.size(); ++ci) {
            if (int(ci % std::size_t(kKeepOf[k][1])) >= kKeepOf[k][0]) continue;
            const Card& c = cards[ci];
            std::vector<int> rows;
            const int stride = std::max(1, std::min(kRows[k], c.seg / 2));
            for (int r = 0; r < c.seg; r += stride) rows.push_back(r);
            rows.push_back(c.seg);
            for (std::size_t r = 0; r + 1 < rows.size(); ++r) {
                const std::uint32_t a = c.first + std::uint32_t(2 * rows[r]), b = a + 1, c2 = c.first + std::uint32_t(2 * rows[r + 1]), d = c2 + 1;
                out[k].insert(out[k].end(), {a, c2, b, b, c2, d});
            }
        }
    return out;
}

struct Quadric {
    double a[10]{}; // xx xy xz xw yy yz yw zz zw ww
    double w{0};    // total plane weight: eval() / w is a mean squared distance
    void add_plane(double nx, double ny, double nz, double d, double weight) {
        w += weight;
        const double p[4] = {nx, ny, nz, d};
        int k = 0;
        for (int i = 0; i < 4; ++i)
            for (int j = i; j < 4; ++j) a[k++] += weight * p[i] * p[j];
    }
    Quadric& operator+=(const Quadric& o) {
        for (int i = 0; i < 10; ++i) a[i] += o.a[i];
        w += o.w;
        return *this;
    }
    [[nodiscard]] double eval(const Vec3& v) const {
        const double x = v.x, y = v.y, z = v.z;
        return a[0] * x * x + 2 * a[1] * x * y + 2 * a[2] * x * z + 2 * a[3] * x + a[4] * y * y + 2 * a[5] * y * z + 2 * a[6] * y +
               a[7] * z * z + 2 * a[8] * z + a[9];
    }
};

Vec3 tri_normal(const Vec3& a, const Vec3& b, const Vec3& c) { return math::cross(b - a, c - a); }

// Progressive half-edge-collapse simplification of one part. `tris` are global vertex indices;
// Distance from point p to triangle (a, b, c) (Ericson, Real-Time Collision Detection 5.1.5).
float point_triangle(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = math::dot(ab, ap), d2 = math::dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return math::length(ap);
    const Vec3 bp = p - b;
    const float d3 = math::dot(ab, bp), d4 = math::dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return math::length(bp);
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return math::length(p - (a + ab * (d1 / (d1 - d3))));
    const Vec3 cp = p - c;
    const float d5 = math::dot(ab, cp), d6 = math::dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return math::length(cp);
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return math::length(p - (a + ac * (d2 / (d2 - d6))));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return math::length(p - (b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)))));
    const float den = 1.0f / (va + vb + vc);
    return math::length(p - (a + ab * (vb * den) + ac * (vc * den)));
}

// targets are descending triangle counts and caps the largest distance (tighter on the head) an
// original vertex may move from the surface at each level; returns one triangle list per target.
std::vector<std::vector<std::uint32_t>> simplify(const Body& body, const std::vector<std::uint32_t>& tris,
                                                 const std::vector<std::size_t>& targets, const std::vector<float>& caps,
                                                 const std::vector<char>& head, std::span<const Expression> shapes,
                                                 const std::vector<char>& gated) {
    std::vector<std::vector<std::uint32_t>> out(targets.size());
    // Local vertex numbering.
    std::unordered_map<std::uint32_t, std::uint32_t> local;
    std::vector<std::uint32_t> global;
    std::vector<std::array<std::uint32_t, 3>> T(tris.size() / 3);
    for (std::size_t t = 0; t < T.size(); ++t)
        for (int k = 0; k < 3; ++k) {
            const std::uint32_t g = tris[t * 3 + std::size_t(k)];
            auto [it, fresh] = local.try_emplace(g, std::uint32_t(global.size()));
            if (fresh) global.push_back(g);
            T[t][std::size_t(k)] = it->second;
        }
    const std::size_t nv = global.size();
    std::vector<Vec3> P(nv);
    for (std::size_t v = 0; v < nv; ++v) P[v] = body.positions[global[v]];
    // Expressions that move this part (ADR-0745): each one's posed positions (local numbering) and,
    // per vertex, the expressions that move it. A collapse must pass the distance gate in each.
    std::vector<std::vector<Vec3>> posed;
    std::vector<std::vector<std::uint16_t>> vpose(nv);
    for (const Expression& e : shapes) {
        std::vector<Vec3> q;
        for (std::size_t i = 0; i < e.indices.size() && i < e.position_deltas.size(); ++i) {
            const Vec3 d = e.position_deltas[i];
            if (math::dot(d, d) < 1e-12f) continue;
            const auto it = local.find(e.indices[i]);
            if (it == local.end()) continue;
            if (q.empty()) q = P;
            q[it->second] = q[it->second] + d;
            vpose[it->second].push_back(std::uint16_t(posed.size()));
        }
        if (!q.empty()) posed.push_back(std::move(q));
        if (posed.size() >= 65535) break;
    }
    // Adjacency, borders.
    std::vector<std::vector<std::uint32_t>> vt(nv);
    for (std::size_t t = 0; t < T.size(); ++t)
        for (const std::uint32_t v : T[t]) vt[v].push_back(std::uint32_t(t));
    std::unordered_map<std::uint64_t, int> edge_count;
    edge_count.reserve(T.size() * 3);
    const auto key = [](std::uint32_t a, std::uint32_t b) { return a < b ? (std::uint64_t(a) << 32) | b : (std::uint64_t(b) << 32) | a; };
    for (const auto& t : T)
        for (int k = 0; k < 3; ++k) ++edge_count[key(t[std::size_t(k)], t[std::size_t((k + 1) % 3)])];
    std::vector<char> locked(nv, 0);
    for (const auto& [e, c] : edge_count)
        if (c != 2) locked[std::uint32_t(e >> 32)] = locked[std::uint32_t(e & 0xffffffffu)] = 1;
    // Quadrics.
    std::vector<Quadric> Q(nv);
    for (const auto& t : T) {
        const Vec3 n = tri_normal(P[t[0]], P[t[1]], P[t[2]]);
        const double l = math::length(n);
        if (l <= 0) continue;
        const double nx = n.x / l, ny = n.y / l, nz = n.z / l;
        const double d = -(nx * P[t[0]].x + ny * P[t[0]].y + nz * P[t[0]].z);
        const double area = 0.5 * l;
        for (const std::uint32_t v : t) Q[v].add_plane(nx, ny, nz, d, area);
    }
    std::vector<char> dead(T.size(), 0);
    std::vector<std::uint32_t> stamp(nv, 0);
    std::size_t live = T.size();
    struct Cand {
        double cost;
        std::uint32_t u, v, su, sv;
        bool operator<(const Cand& o) const { return cost > o.cost; } // min-heap
    };
    std::priority_queue<Cand> heap;
    // Classic Garland-Heckbert order (area-weighted squared plane distance of the kept vertex,
    // scaled up on the head); a local Hausdorff bound gates each level against its cap.
    const auto candidate = [&](std::uint32_t from, std::uint32_t to) {
        Quadric q = Q[from];
        q += Q[to];
        const double hw = (head[global[from]] || head[global[to]]) ? kHeadWeight : 1.0;
        return Cand{std::max(0.0, q.eval(P[to])) * hw, from, to, stamp[from], stamp[to]};
    };
    const auto push_edges = [&](std::uint32_t a) {
        for (const std::uint32_t t : vt[a]) {
            if (dead[t]) continue;
            for (const std::uint32_t b : T[t]) {
                if (b == a) continue;
                if (!locked[a]) heap.push(candidate(a, b));
                if (!locked[b]) heap.push(candidate(b, a));
            }
        }
    };
    for (std::uint32_t v = 0; v < nv; ++v)
        if (!locked[v]) push_edges(v);
    const auto snapshot = [&](std::size_t level) {
        auto& o = out[level];
        o.clear();
        o.reserve(live * 3);
        for (std::size_t t = 0; t < T.size(); ++t)
            if (!dead[t])
                for (const std::uint32_t v : T[t]) o.push_back(global[v]);
    };
    std::size_t level = 0;
    while (level < targets.size() && live <= targets[level]) snapshot(level++);
    std::vector<std::uint32_t> ring_u, ring_v;
    std::vector<std::array<std::uint32_t, 3>> fan;      // local vertices of the fan after the collapse
    std::vector<std::vector<std::uint32_t>> owned(nv); // original (local) vertices merged into each live one
    for (std::uint32_t v = 0; v < nv; ++v) owned[v] = {v};
    std::vector<std::uint16_t> poses;
    std::vector<std::uint32_t> pose_stamp(posed.size(), 0);
    std::uint32_t pose_round = 0;
    while (level < targets.size()) {
        if (heap.empty()) { // nothing under this level's cap is left: keep it, relax the cap
            snapshot(level++);
            if (level == targets.size()) break;
            for (std::uint32_t v = 0; v < nv; ++v)
                if (!locked[v]) push_edges(v);
            if (heap.empty()) break;
            continue;
        }
        const Cand c = heap.top();
        heap.pop();
        if (c.su != stamp[c.u] || c.sv != stamp[c.v] || locked[c.u]) continue;
        const bool on_head = head[global[c.u]] || head[global[c.v]];
        const float limit = caps[level] / (on_head ? kHeadGate : 1.0f);
        const std::uint32_t u = c.u, v = c.v;
        // Is (u, v) still an edge? Collect the one-rings.
        bool edge = false;
        ring_u.clear();
        ring_v.clear();
        for (const std::uint32_t t : vt[u])
            if (!dead[t])
                for (const std::uint32_t w : T[t]) {
                    if (w == v) edge = true;
                    if (w != u) ring_u.push_back(w);
                }
        if (!edge) continue;
        for (const std::uint32_t t : vt[v])
            if (!dead[t])
                for (const std::uint32_t w : T[t])
                    if (w != v) ring_v.push_back(w);
        std::sort(ring_u.begin(), ring_u.end());
        ring_u.erase(std::unique(ring_u.begin(), ring_u.end()), ring_u.end());
        std::sort(ring_v.begin(), ring_v.end());
        ring_v.erase(std::unique(ring_v.begin(), ring_v.end()), ring_v.end());
        // Link condition: an interior edge's endpoints share exactly the two opposite vertices.
        std::size_t common = 0;
        for (std::size_t i = 0, j = 0; i < ring_u.size() && j < ring_v.size();) {
            if (ring_u[i] < ring_v[j]) ++i;
            else if (ring_v[j] < ring_u[i]) ++j;
            else ++common, ++i, ++j;
        }
        if (common != 2) continue;
        // No triangle may flip or become a sliver.
        bool ok = true;
        for (const std::uint32_t t : vt[u]) {
            if (dead[t]) continue;
            const auto& tr = T[t];
            if (tr[0] == v || tr[1] == v || tr[2] == v) continue;
            Vec3 q[3];
            for (int k = 0; k < 3; ++k) q[k] = P[tr[std::size_t(k)] == u ? v : tr[std::size_t(k)]];
            const Vec3 n0 = tri_normal(P[tr[0]], P[tr[1]], P[tr[2]]), n1 = tri_normal(q[0], q[1], q[2]);
            const float l0 = math::length(n0), l1 = math::length(n1);
            const float e = std::max({math::length(q[1] - q[0]), math::length(q[2] - q[1]), math::length(q[0] - q[2])});
            if (l1 <= 1e-14f || math::dot(n0, n1) < 0.25f * l0 * l1 || l1 < 0.04f * e * e) {
                ok = false;
                break;
            }
        }
        if (!ok) continue;
        // Local Hausdorff bound: every original vertex merged into u or v must stay within `limit`
        // of the new fan around v (rejected edges come back when a neighbour changes or at the next level).
        fan.clear();
        for (const std::uint32_t t : vt[u]) {
            if (dead[t]) continue;
            const auto& tr = T[t];
            if (tr[0] == v || tr[1] == v || tr[2] == v) continue;
            fan.push_back({tr[0] == u ? v : tr[0], tr[1] == u ? v : tr[1], tr[2] == u ? v : tr[2]});
        }
        for (const std::uint32_t t : vt[v]) {
            if (dead[t]) continue;
            const auto& tr = T[t];
            if (tr[0] == u || tr[1] == u || tr[2] == u) continue;
            fan.push_back({tr[0], tr[1], tr[2]});
        }
        const auto within = [&](std::uint32_t w, const std::vector<Vec3>& X, const std::vector<Vec3>& orig) {
            for (const std::uint32_t o : owned[w]) {
                const Vec3& p = orig[o];
                float best = 1e9f;
                for (const auto& f : fan) best = std::min(best, point_triangle(p, X[f[0]], X[f[1]], X[f[2]]));
                if (best > limit) return false;
            }
            return true;
        };
        if (!within(u, P, P) || !within(v, P, P)) continue;
        // The same in every expression that moves a vertex of the fan or a merged original vertex.
        if (!posed.empty() && level < gated.size() && gated[level]) {
            ++pose_round;
            poses.clear();
            const auto gather = [&](std::uint32_t w) {
                for (const std::uint16_t p : vpose[w])
                    if (pose_stamp[p] != pose_round) pose_stamp[p] = pose_round, poses.push_back(p);
            };
            for (const auto& f : fan)
                for (const std::uint32_t w : f) gather(w);
            for (const std::uint32_t o : owned[u]) gather(o);
            for (const std::uint32_t o : owned[v]) gather(o);
            bool all = true;
            for (const std::uint16_t p : poses)
                if (!within(u, posed[p], posed[p]) || !within(v, posed[p], posed[p])) {
                    all = false;
                    break;
                }
            if (!all) continue;
        }
        // Collapse u onto v.
        for (const std::uint32_t t : vt[u]) {
            if (dead[t]) continue;
            auto& tr = T[t];
            if (tr[0] == v || tr[1] == v || tr[2] == v) {
                dead[t] = 1;
                --live;
                continue;
            }
            for (auto& w : tr)
                if (w == u) w = v;
            vt[v].push_back(t);
        }
        vt[u].clear();
        owned[v].insert(owned[v].end(), owned[u].begin(), owned[u].end());
        owned[u].clear();
        Q[v] += Q[u];
        locked[u] = 1; // gone
        ++stamp[u];
        ++stamp[v];
        for (const std::uint32_t w : ring_u) ++stamp[w];
        push_edges(v);
        for (const std::uint32_t w : ring_u)
            if (w != v) push_edges(w);
        while (level < targets.size() && live <= targets[level]) snapshot(level++);
    }
    for (; level < targets.size(); ++level) snapshot(level); // could not reach: keep the coarsest
    return out;
}


// Largest distance from the vertices of `full` to the surface `lod` (uniform grid, 1 cm cells);
// `face` gets the same over head vertices.
void surface_error(std::span<const Vec3> positions, const std::vector<std::uint32_t>& full,
                   const std::vector<std::uint32_t>& lod, const std::vector<char>& head, float& all, float& face,
                   const std::vector<char>* only = nullptr, const Vec3* box = nullptr) {
    if (lod.empty() || full.empty()) return;
    constexpr float kCell = 0.01f;
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> grid;
    const auto cell = [&](int x, int y, int z) {
        return (std::uint64_t(std::uint32_t(x + (1 << 20))) << 42) ^ (std::uint64_t(std::uint32_t(y + (1 << 20))) << 21) ^ std::uint64_t(std::uint32_t(z + (1 << 20)));
    };
    for (std::size_t t = 0; t + 2 < lod.size(); t += 3) {
        Vec3 lo = positions[lod[t]], hi = lo;
        for (int k = 1; k < 3; ++k) lo = math::min(lo, positions[lod[t + std::size_t(k)]]), hi = math::max(hi, positions[lod[t + std::size_t(k)]]);
        if (box && (hi.x < box[0].x || hi.y < box[0].y || hi.z < box[0].z || lo.x > box[1].x || lo.y > box[1].y || lo.z > box[1].z))
            continue; // outside the measured region (and its 4 cm search radius)
        for (int x = int(std::floor(lo.x / kCell)); x <= int(std::floor(hi.x / kCell)); ++x)
            for (int y = int(std::floor(lo.y / kCell)); y <= int(std::floor(hi.y / kCell)); ++y)
                for (int z = int(std::floor(lo.z / kCell)); z <= int(std::floor(hi.z / kCell)); ++z) grid[cell(x, y, z)].push_back(std::uint32_t(t));
    }
    std::vector<char> seen(positions.size(), 0);
    for (const std::uint32_t v : full) {
        if (seen[v] || (only && !(*only)[v])) continue;
        seen[v] = 1;
        const Vec3 p = positions[v];
        const int cx = int(std::floor(p.x / kCell)), cy = int(std::floor(p.y / kCell)), cz = int(std::floor(p.z / kCell));
        float best = 1e9f;
        for (int r = 1; r <= 4 && best > float(r - 1) * kCell; ++r) {
            for (int x = cx - r; x <= cx + r; ++x)
                for (int y = cy - r; y <= cy + r; ++y)
                    for (int z = cz - r; z <= cz + r; ++z) {
                        const auto it = grid.find(cell(x, y, z));
                        if (it == grid.end()) continue;
                        for (const std::uint32_t t : it->second)
                            best = std::min(best, point_triangle(p, positions[lod[t]], positions[lod[t + 1]], positions[lod[t + 2]]));
                    }
            if (best <= float(r) * kCell) break;
        }
        if (best > 1e8f) best = 4 * kCell; // nothing within 4 cm: report the search radius
        all = std::max(all, best);
        if (head[v]) face = std::max(face, best);
    }
}

} // namespace

void build_lods(Body& body, const LodOptions& options) {
    body.lods.clear();
    if (body.parts.empty()) return;
    // Head vertices: mostly bound to Head, Jaw or the eyes.
    std::vector<int> head_joint;
    for (std::size_t j = 0; j < body.joints.size(); ++j) {
        const std::string_view n = body.joints[j].name;
        if (n == "Head" || n == "Jaw" || n == "Eye.L" || n == "Eye.R") head_joint.push_back(int(j));
    }
    std::vector<char> head(body.positions.size(), 0);
    for (std::size_t v = 0; v < body.positions.size(); ++v) {
        float w = 0;
        for (int k = 0; k < kSkinInfluences; ++k)
            if (std::find(head_joint.begin(), head_joint.end(), int(body.skin_joints[v][std::size_t(k)])) != head_joint.end())
                w += body.skin_weights[v][std::size_t(k)];
        head[v] = w > 0.5f;
    }
    const std::size_t levels = std::min<std::size_t>(std::size_t(kLevels), options.skin_ratio.size());
    if (levels == 0) return;
    body.lods.resize(levels);
    for (BodyLod& l : body.lods) l.parts.assign(body.parts.size(), {0, 0});
    std::vector<std::vector<std::vector<std::uint32_t>>> per_part(body.parts.size()); // [part][level] -> tris
    for (std::size_t pi = 0; pi < body.parts.size(); ++pi) {
        const BodyPart& part = body.parts[pi];
        const std::vector<std::uint32_t> tris(body.indices.begin() + std::ptrdiff_t(part.first_index),
                                              body.indices.begin() + std::ptrdiff_t(part.first_index + part.index_count));
        const Rule* rule = nullptr;
        for (const Rule& r : kRules)
            if (r.part == part.name) rule = &r;
        per_part[pi].assign(levels, {});
        if (part.hidden) continue; // skin under clothing (ADR-0770): never drawn
        if (part.name.starts_with("cloth_")) { // garments (ADR-0770) simplify like the skin
            static constexpr Rule kCloth{"cloth", {kSkin, kSkin, kSkin, kSkin}};
            rule = &kCloth;
        }
        if (part.name.starts_with("hair_")) { // scalp hair cards (ADR-0622)
            per_part[pi] = hair_card_lods(tris, levels);
            continue;
        }
        if (!rule) { // unknown part: keep it
            for (std::size_t k = 0; k < levels; ++k) per_part[pi][k] = tris;
            continue;
        }
        if (rule->strand > 0) {
            const std::size_t per = std::size_t(rule->strand) * 3, strands = tris.size() / per;
            for (std::size_t k = 0; k < levels; ++k) {
                const int stride = rule->stride[k];
                if (stride <= 0) continue;
                for (std::size_t s = 0; s < strands; s += std::size_t(stride))
                    per_part[pi][k].insert(per_part[pi][k].end(), tris.begin() + std::ptrdiff_t(s * per), tris.begin() + std::ptrdiff_t((s + 1) * per));
            }
            continue;
        }
        std::vector<std::size_t> targets;
        std::vector<std::size_t> which;
        const std::size_t n = tris.size() / 3;
        float prev = 1.0f;
        for (std::size_t k = 0; k < levels; ++k) {
            float r = rule->ratio[k] == kSkin ? options.skin_ratio[k] : rule->ratio[k];
            r = std::clamp(std::min(r, prev), 0.0f, 1.0f);
            prev = r;
            if (r <= 0) continue;
            if (r >= 1) {
                per_part[pi][k] = tris;
                continue;
            }
            targets.push_back(std::max<std::size_t>(4, std::size_t(std::lround(double(n) * r))));
            which.push_back(k);
        }
        if (!targets.empty()) {
            std::vector<float> caps;
            std::vector<char> gated; // expression gate on LOD 1-3; LOD 4 (under 7 % of the screen) at rest only
            for (const std::size_t k : which) {
                caps.push_back(kCap[k] * std::max(body.height_m, 0.5f) / 1.75f);
                gated.push_back(k + 1 < std::size_t(kLevels) ? 1 : 0);
            }
            auto res = simplify(body, tris, targets, caps, head, options.shapes, gated);
            for (std::size_t i = 0; i < which.size(); ++i) per_part[pi][which[i]] = std::move(res[i]);
        }
    }
    for (std::size_t k = 0; k < levels; ++k) {
        BodyLod& l = body.lods[k];
        for (std::size_t pi = 0; pi < body.parts.size(); ++pi) {
            const auto& t = per_part[pi][k];
            l.parts[pi] = {std::uint32_t(l.indices.size()), std::uint32_t(t.size())};
            l.indices.insert(l.indices.end(), t.begin(), t.end());
            // Error over simplified surface parts that are kept (strands and unchanged parts are exact or dropped).
            const BodyPart& part = body.parts[pi];
            if (!t.empty() && t.size() < part.index_count && part.name != "eye_lashes" && part.name != "eye_brows") {
                const std::vector<std::uint32_t> full(body.indices.begin() + std::ptrdiff_t(part.first_index),
                                                      body.indices.begin() + std::ptrdiff_t(part.first_index + part.index_count));
                surface_error(body.positions, full, t, head, l.max_error, l.face_error);
            }
        }
        // Switch when this level's error spans under 2 px of a 1080-pixel-high view: the body's
        // height covers `screen_coverage` of the screen there.
        const float h = std::max(body.height_m, 0.1f);
        l.screen_coverage = l.max_error > 0 ? std::min(1.0f, h / (l.max_error * 540.0f)) : 1.0f;
        // Never earlier than MetaHuman-like defaults: strand thinning and dropped parts are not in max_error.
        constexpr float kDefault[] = {0.5f, 0.3f, 0.15f, 0.07f, 0.03f, 0.01f};
        l.screen_coverage = std::min(l.screen_coverage, kDefault[std::min<std::size_t>(k, std::size(kDefault) - 1)]);
        if (k > 0) l.screen_coverage = std::min(l.screen_coverage, body.lods[k - 1].screen_coverage);
    }
}

std::vector<float> lod_expression_errors(const Body& body, std::span<const Expression> shapes, std::size_t level) {
    std::vector<float> out(shapes.size(), 0.0f);
    if (level >= body.lods.size()) return out;
    const BodyLod& l = body.lods[level];
    const std::vector<char> head(body.positions.size(), 1); // every measured vertex counts
    std::vector<Vec3> posed = body.positions;
    std::vector<char> moved(body.positions.size(), 0);
    for (std::size_t s = 0; s < shapes.size(); ++s) {
        const Expression& e = shapes[s];
        // The shape at weight 1; only the vertices it moves are measured (the rest keep the rest-pose
        // error, LOD::max_error).
        for (std::size_t i = 0; i < e.indices.size() && i < e.position_deltas.size(); ++i) {
            const Vec3 d = e.position_deltas[i];
            if (math::dot(d, d) < 1e-12f) continue;
            posed[e.indices[i]] = body.positions[e.indices[i]] + d;
            moved[e.indices[i]] = 1;
        }
        Vec3 box[2] = {Vec3{1e9f, 1e9f, 1e9f}, Vec3{-1e9f, -1e9f, -1e9f}};
        for (const std::uint32_t v : e.indices)
            if (moved[v]) box[0] = math::min(box[0], posed[v]), box[1] = math::max(box[1], posed[v]);
        box[0] = box[0] - Vec3{0.05f, 0.05f, 0.05f};
        box[1] = box[1] + Vec3{0.05f, 0.05f, 0.05f};
        float all = 0, face = 0;
        for (std::size_t pi = 0; pi < body.parts.size(); ++pi) {
            const BodyPart& part = body.parts[pi];
            const std::uint32_t first = l.parts[pi][0], count = l.parts[pi][1];
            if (count == 0 || count >= part.index_count || part.name == "eye_lashes" || part.name == "eye_brows") continue;
            const std::vector<std::uint32_t> full(body.indices.begin() + std::ptrdiff_t(part.first_index),
                                                  body.indices.begin() + std::ptrdiff_t(part.first_index + part.index_count));
            const std::vector<std::uint32_t> t(l.indices.begin() + std::ptrdiff_t(first),
                                               l.indices.begin() + std::ptrdiff_t(first + count));
            surface_error(posed, full, t, head, all, face, &moved, box);
        }
        out[s] = all;
        for (const std::uint32_t v : e.indices) {
            posed[v] = body.positions[v];
            moved[v] = 0;
        }
    }
    return out;
}

} // namespace gamut::anatomy::mimic
