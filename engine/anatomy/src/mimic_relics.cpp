// SPDX-License-Identifier: Apache-2.0
// MIMIC relics (ADR-0674): finished characters for the Gamut Library, each a .gbody recipe
// (design, skin, makeup, groom and accessories) plus a relic-local outfit and a display pose.
//
// The outfit is not a garment system (that is the wardrobe's job, ADR-0660). Each piece is an
// offset shell of the body's own skin: the skin triangles inside a region are copied, pushed out
// along the vertex normals by the garment's thickness, and closed with a wall along every open
// edge so the cloth reads as a layer with a hem. A shell vertex keeps its skin vertex's joints
// and weights, so the garment deforms exactly like the body under it and never needs its own
// skinning. Leather gets a tiled procedural grain (normal and roughness maps); buckles, rings and
// studs are swept metal on top.
#include "gamut/anatomy/mimic.hpp"

#include "mesh_build_internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace gamut::anatomy::mimic {
namespace {

using namespace build;
using math::Quat;

// ---- Small deterministic noise (no std::rand: the same bytes on every platform) -----------------
std::uint32_t hash3(std::int32_t x, std::int32_t y, std::uint32_t s) {
    std::uint32_t h = std::uint32_t(x) * 0x8da6b343u ^ std::uint32_t(y) * 0xd8163841u ^ s * 0xcb1ab31fu;
    h ^= h >> 13, h *= 0x5bd1e995u, h ^= h >> 15;
    return h;
}
float hash01(std::int32_t x, std::int32_t y, std::uint32_t s) { return float(hash3(x, y, s) & 0xffffffu) / float(0xffffff); }
// Tileable value noise with period `per` cells.
float vnoise(float x, float y, int per, std::uint32_t s) {
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    const float fx = x - float(x0), fy = y - float(y0);
    const auto at = [&](int i, int j) { return hash01(((i % per) + per) % per, ((j % per) + per) % per, s); };
    const float ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy);
    return (at(x0, y0) * (1 - ux) + at(x0 + 1, y0) * ux) * (1 - uy) + (at(x0, y0 + 1) * (1 - ux) + at(x0 + 1, y0 + 1) * ux) * uy;
}
// Tileable cellular (Worley F1) distance, used for the pebbled grain of leather.
float worley(float x, float y, int per, std::uint32_t s) {
    const int cx = int(std::floor(x)), cy = int(std::floor(y));
    float best = 9;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) {
            const int gx = cx + i, gy = cy + j;
            const int wx = ((gx % per) + per) % per, wy = ((gy % per) + per) % per;
            const float px = float(gx) + hash01(wx, wy, s), py = float(gy) + hash01(wx, wy, s + 7);
            best = std::min(best, (px - x) * (px - x) + (py - y) * (py - y));
        }
    return std::sqrt(best);
}

std::uint8_t u8(float v) { return std::uint8_t(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); }

// Leather maps, tiling: pebbled grain, a few soft creases, and roughness that is lower on the
// grain's crowns (worn shine) and higher in its pores. Returns {base colour, normal, orm}.
std::array<int, 3> leather_maps(Body& body, std::string_view name, std::array<float, 3> tint, float rough, float grain_cells,
                                float crease, std::uint32_t seed) {
    const std::uint32_t N = 512;
    const int cells = int(grain_cells);
    std::vector<float> h(std::size_t(N) * N);
    for (std::uint32_t y = 0; y < N; ++y)
        for (std::uint32_t x = 0; x < N; ++x) {
            const float u = float(x) / float(N), v = float(y) / float(N);
            const float w = worley(u * float(cells), v * float(cells), cells, seed);
            float g = std::min(w, 0.75f) / 0.75f; // 0 at a cell centre, 1 in the pores between cells
            g = 1 - g * g;
            const float f = vnoise(u * 8, v * 8, 8, seed + 3) * 0.6f + vnoise(u * 16, v * 16, 16, seed + 5) * 0.4f;
            // Creases: thin valleys along a slowly turning direction field.
            const float cr = std::abs(std::sin((u * 5 + vnoise(u * 3, v * 3, 3, seed + 9) * 1.6f) * 2 * kPi + v * 9.0f));
            const float valley = std::pow(1 - cr, 10.0f) * crease;
            h[std::size_t(y) * N + x] = g * 0.22f + f * 0.45f - valley; // fine, shallow grain: the reference hide is smooth
        }
    Texture tc, tn, to;
    tc.name = std::string(name) + "_basecolor";
    tn.name = std::string(name) + "_normal";
    to.name = std::string(name) + "_orm";
    for (Texture* t : {&tc, &tn, &to}) t->width = t->height = N, t->rgba.resize(std::size_t(N) * N * 4);
    const auto H = [&](int x, int y) { return h[std::size_t((y + int(N)) % int(N)) * N + std::size_t((x + int(N)) % int(N))]; };
    for (int y = 0; y < int(N); ++y)
        for (int x = 0; x < int(N); ++x) {
            const std::size_t o = (std::size_t(y) * N + std::size_t(x)) * 4;
            const float hv = H(x, y);
            const float dx = (H(x + 1, y) - H(x - 1, y)) * 1.1f, dy = (H(x, y + 1) - H(x, y - 1)) * 1.1f;
            const float il = 1.0f / std::sqrt(dx * dx + dy * dy + 1);
            tn.rgba[o] = u8(0.5f - dx * il * 0.5f), tn.rgba[o + 1] = u8(0.5f - dy * il * 0.5f), tn.rgba[o + 2] = u8(0.5f + il * 0.5f);
            tn.rgba[o + 3] = 255;
            const float shade = 0.85f + 0.3f * hv; // crowns slightly lighter (worn), pores darker
            const auto srgb = [](float l) { return l <= 0.0031308f ? l * 12.92f : 1.055f * std::pow(l, 1 / 2.4f) - 0.055f; };
            tc.rgba[o] = u8(srgb(tint[0] * shade)), tc.rgba[o + 1] = u8(srgb(tint[1] * shade)), tc.rgba[o + 2] = u8(srgb(tint[2] * shade));
            tc.rgba[o + 3] = 255;
            to.rgba[o] = u8(0.75f + 0.25f * hv);
            to.rgba[o + 1] = u8(rough * (1.25f - 0.45f * hv));
            to.rgba[o + 2] = 0;
            to.rgba[o + 3] = 255;
        }
    const int base = int(body.textures.size());
    body.textures.push_back(std::move(tc));
    body.textures.push_back(std::move(tn));
    body.textures.push_back(std::move(to));
    return {base, base + 1, base + 2};
}

// ---- Joint weights and regions ------------------------------------------------------------------
struct Regions {
    const Body* body;
    std::vector<int> group; // per joint: bit set
    enum : int { kArm = 1, kHand = 2, kFingerTip = 4, kNeck = 8, kHead = 16, kFoot = 32, kLeg = 64, kTorso = 128, kThumbTip = 256 };
    explicit Regions(const Body& b) : body(&b), group(b.joints.size(), 0) {
        for (std::size_t j = 0; j < b.joints.size(); ++j) {
            const std::string& n = b.joints[j].name;
            int g = 0;
            if (n.starts_with("UpperArm") || n.starts_with("LowerArm") || n.starts_with("Shoulder")) g |= kArm;
            if (n.starts_with("Hand") || n.starts_with("Thumb") || n.starts_with("Index") || n.starts_with("Middle") ||
                n.starts_with("Ring") || n.starts_with("Pinky"))
                g |= kHand;
            if ((n.starts_with("Index") || n.starts_with("Middle") || n.starts_with("Ring") || n.starts_with("Pinky")) &&
                (n[n.size() - 3] == '2' || n[n.size() - 3] == '3'))
                g |= kFingerTip;
            if (n.starts_with("Thumb3")) g |= kThumbTip;
            if (n == "Neck") g |= kNeck;
            if (n == "Head" || n == "Jaw" || n.starts_with("Eye")) g |= kHead;
            if (n.starts_with("Foot") || n.starts_with("Toe")) g |= kFoot;
            if (n.starts_with("UpperLeg") || n.starts_with("LowerLeg")) g |= kLeg;
            if (n == "Hips" || n == "Spine" || n == "Chest") g |= kTorso;
            group[j] = g;
        }
    }
    float w(std::uint32_t v, int mask) const {
        float s = 0;
        for (int k = 0; k < 4; ++k)
            if (group[body->skin_joints[v][std::size_t(k)]] & mask) s += body->skin_weights[v][std::size_t(k)];
        return s;
    }
};

// ---- Offset shells ------------------------------------------------------------------------------
struct Material {
    std::array<float, 4> color{1, 1, 1, 1};
    float roughness{0.5f}, metallic{0};
    std::array<int, 3> maps{-1, -1, -1};
    float uv_tile{1};
    bool double_sided{false};
};

std::vector<std::uint32_t> skin_vertices(const Body& body) {
    const BodyPart* s = find(body, "skin");
    std::vector<std::uint32_t> out;
    if (!s) return out;
    std::vector<char> seen(body.positions.size(), 0);
    for (std::uint32_t i = 0; i < s->index_count; ++i) {
        const std::uint32_t v = body.indices[s->first_index + i];
        if (!seen[v]) seen[v] = 1, out.push_back(v);
    }
    return out;
}

void push_part(Body& body, std::string name, std::uint32_t first, const Material& m) {
    BodyPart part;
    part.name = std::move(name);
    part.first_index = first;
    part.index_count = std::uint32_t(body.indices.size()) - first;
    part.base_color = m.color;
    part.roughness = m.roughness;
    part.metallic = m.metallic;
    part.base_color_texture = m.maps[0];
    part.normal_texture = m.maps[1];
    part.orm_texture = m.maps[2];
    part.double_sided = m.double_sided;
    for (BodyLod& lod : body.lods) { // garments stay whole in every level (their skin is decimated under them)
        const auto f = std::uint32_t(lod.indices.size());
        lod.indices.insert(lod.indices.end(), body.indices.begin() + first, body.indices.end());
        lod.parts.push_back({f, part.index_count});
    }
    body.parts.push_back(std::move(part));
}

// Joints and weights of a point between skin vertices a and b (t from a): the four largest of
// the blended weights, renormalised.
void blend_weights(const Body& body, std::uint32_t a, std::uint32_t b, float t, std::array<std::uint8_t, 4>& j, std::array<float, 4>& w) {
    std::array<std::uint8_t, 8> jj{};
    std::array<float, 8> ww{};
    int n = 0;
    const auto acc = [&](std::uint32_t v, float s) {
        for (int k = 0; k < 4; ++k) {
            const float x = body.skin_weights[v][std::size_t(k)] * s;
            if (x <= 0) continue;
            const std::uint8_t id = body.skin_joints[v][std::size_t(k)];
            int q = 0;
            while (q < n && jj[std::size_t(q)] != id) ++q;
            if (q == n) jj[std::size_t(n)] = id, ww[std::size_t(n)] = 0, ++n;
            ww[std::size_t(q)] += x;
        }
    };
    acc(a, 1 - t), acc(b, t);
    j = {}, w = {};
    float sum = 0;
    for (int k = 0; k < 4; ++k) {
        int best = -1;
        for (int q = 0; q < n; ++q)
            if (ww[std::size_t(q)] > 0 && (best < 0 || ww[std::size_t(q)] > ww[std::size_t(best)])) best = q;
        if (best < 0) break;
        j[std::size_t(k)] = jj[std::size_t(best)], w[std::size_t(k)] = ww[std::size_t(best)], sum += ww[std::size_t(best)];
        ww[std::size_t(best)] = 0;
    }
    if (sum <= 0) w = body.skin_weights[a], j = body.skin_joints[a];
    else
        for (float& x : w) x /= sum;
}

// One garment. `f[v]` is a signed field over the skin (metres, > 0 inside the garment): skin
// triangles are clipped along f = 0, so hems follow smooth curves instead of the template's
// triangle edges. `off[v]` is the cloth's height above the skin (relaxed over the surface so
// regions of different thickness meet without a step). Cut edges get a `hem` deep wall.
void add_shell(Body& body, std::string name, const std::vector<float>& f, std::vector<float> off, const Material& m, float hem = 0.0015f,
               int relax = 6, const std::vector<std::array<float, 2>>* uv_override = nullptr) {
    const BodyPart* s = find(body, "skin");
    if (!s) return;
    const std::uint32_t sf = s->first_index, sc = s->index_count;
    if (relax > 0) {
        std::vector<std::vector<std::uint32_t>> nb(body.positions.size());
        for (std::uint32_t t = 0; t + 2 < sc; t += 3)
            for (int k = 0; k < 3; ++k) {
                const std::uint32_t a = body.indices[sf + t + std::uint32_t(k)], b = body.indices[sf + t + std::uint32_t((k + 1) % 3)];
                if (f[a] > -0.03f || f[b] > -0.03f) nb[a].push_back(b), nb[b].push_back(a);
            }
        for (int it = 0; it < relax; ++it) {
            std::vector<float> nxt = off;
            for (std::size_t v = 0; v < nb.size(); ++v) {
                if (nb[v].empty()) continue;
                float sum = 0;
                for (const std::uint32_t q : nb[v]) sum += off[q];
                nxt[v] = 0.5f * off[v] + 0.5f * sum / float(nb[v].size());
            }
            off.swap(nxt);
        }
    }
    const auto uv_of = [&](std::uint32_t v) {
        if (uv_override) return (*uv_override)[v];
        return std::array<float, 2>{body.uvs[v][0] * m.uv_tile, body.uvs[v][1] * m.uv_tile};
    };
    // Shell vertices: a skin vertex (b == a) or a cut point between a and b.
    struct GV {
        std::uint32_t a, b;
        float t;
    };
    std::unordered_map<std::uint64_t, std::uint32_t> made;
    std::vector<float> depth; // per new vertex: its offset (for the hem)
    std::vector<Vec3> skin_n;
    const auto vertex = [&](GV g) {
        const std::uint64_t key = g.a == g.b ? (std::uint64_t(g.a) << 32) | g.a : (std::uint64_t(std::min(g.a, g.b)) << 32) | std::max(g.a, g.b) | (1ull << 63);
        if (const auto it = made.find(key); it != made.end()) return it->second;
        const float t = g.t;
        const Vec3 n = unit_or(body.normals[g.a] * (1 - t) + body.normals[g.b] * t, body.normals[g.a]);
        const float o = off[g.a] * (1 - t) + off[g.b] * t;
        const Vec3 p = body.positions[g.a] * (1 - t) + body.positions[g.b] * t + n * o;
        const auto ua = uv_of(g.a), ub = uv_of(g.b);
        std::array<std::uint8_t, 4> j;
        std::array<float, 4> w;
        blend_weights(body, g.a, g.b, t, j, w);
        body.positions.push_back(p);
        body.normals.push_back(n);
        body.uvs.push_back({ua[0] * (1 - t) + ub[0] * t, ua[1] * (1 - t) + ub[1] * t});
        body.skin_joints.push_back(j);
        body.skin_weights.push_back(w);
        depth.push_back(o);
        skin_n.push_back(n);
        const auto id = std::uint32_t(body.positions.size() - 1);
        made[key] = id;
        return id;
    };
    const std::uint32_t vbase = std::uint32_t(body.positions.size());
    const std::uint32_t first = std::uint32_t(body.indices.size());
    std::vector<std::array<std::uint32_t, 2>> cuts;
    for (std::uint32_t t = 0; t + 2 < sc; t += 3) {
        const std::uint32_t v[3] = {body.indices[sf + t], body.indices[sf + t + 1], body.indices[sf + t + 2]};
        const bool in[3] = {f[v[0]] >= 0, f[v[1]] >= 0, f[v[2]] >= 0};
        if (!in[0] && !in[1] && !in[2]) continue;
        GV poly[4];
        bool cut[4] = {};
        int np = 0;
        for (int k = 0; k < 3; ++k) {
            const std::uint32_t a = v[k], b = v[(k + 1) % 3];
            if (in[k]) poly[np++] = {a, a, 0};
            if (in[k] != in[(k + 1) % 3]) {
                const float fa = f[a], fb = f[b];
                const std::uint32_t lo = std::min(a, b), hi = std::max(a, b);
                const float ta = fa / (fa - fb); // from a
                cut[np] = true;
                poly[np++] = {lo, hi, lo == a ? ta : 1 - ta};
            }
        }
        std::uint32_t id[4];
        for (int k = 0; k < np; ++k) id[k] = vertex(poly[k]);
        for (int k = 1; k + 1 < np; ++k) body.indices.insert(body.indices.end(), {id[0], id[k], id[k + 1]});
        for (int k = 0; k < np; ++k)
            if (cut[k] && cut[(k + 1) % np]) cuts.push_back({id[k], id[(k + 1) % np]});
    }
    if (body.indices.size() == first) return;
    for (const auto& [ia, ib] : cuts) {
        if (hem <= 0) break;
        const Vec3 pa = body.positions[ia], pb = body.positions[ib];
        const Vec3 na = skin_n[ia - vbase], nb2 = skin_n[ib - vbase];
        const Vec3 out = unit_or(math::cross(pb - pa, unit_or(na + nb2, na)), na);
        const float da = std::min(hem, depth[ia - vbase] * 0.8f), db = std::min(hem, depth[ib - vbase] * 0.8f);
        const auto dup = [&](std::uint32_t src, Vec3 p, Vec3 n) {
            body.positions.push_back(p);
            body.normals.push_back(n);
            body.uvs.push_back(body.uvs[src]);
            body.skin_joints.push_back(body.skin_joints[src]);
            body.skin_weights.push_back(body.skin_weights[src]);
            return std::uint32_t(body.positions.size() - 1);
        };
        // Rounded hem: the outer corner keeps the shell position, the inner one sits `hem` below.
        const std::uint32_t oa = dup(ia, pa, unit_or(out + na, out)), ob = dup(ib, pb, unit_or(out + nb2, out));
        const std::uint32_t qa = dup(ia, pa - na * da, unit_or(out - na * 0.5f, out)), qb = dup(ib, pb - nb2 * db, unit_or(out - nb2 * 0.5f, out));
        body.indices.insert(body.indices.end(), {oa, qa, ob, ob, qa, qb});
        const std::size_t q = body.indices.size() - 6;
        const Vec3 fn = math::cross(body.positions[body.indices[q + 1]] - body.positions[body.indices[q]],
                                    body.positions[body.indices[q + 2]] - body.positions[body.indices[q]]);
        if (math::dot(fn, out) < 0) {
            std::swap(body.indices[q + 1], body.indices[q + 2]);
            std::swap(body.indices[q + 4], body.indices[q + 5]);
        }
    }
    push_part(body, std::move(name), first, m);
}

// A small rigid metal piece (buckle frame, ring, stud) placed on the skin: `centre` on the
// garment surface, `n` its outward normal, `along` the strap direction. Bound to the weights of
// the nearest skin vertex, so it rides the strap it sits on.
struct Piece {
    Mesh mesh;
    std::array<std::uint8_t, 4> joints{};
    std::array<float, 4> weights{1, 0, 0, 0};
};
void flush_piece(Body& body, std::string name, const Piece& pc, const Material& m) {
    const std::uint32_t base = std::uint32_t(body.positions.size()), first = std::uint32_t(body.indices.size());
    for (std::size_t i = 0; i < pc.mesh.p.size(); ++i) {
        body.positions.push_back(pc.mesh.p[i]);
        body.normals.push_back(unit_or(pc.mesh.n[i], Vec3{0, 0, 1}));
        body.uvs.push_back(pc.mesh.uv[i]);
        body.skin_joints.push_back(pc.joints);
        body.skin_weights.push_back(pc.weights);
    }
    for (const std::uint32_t i : pc.mesh.idx) body.indices.push_back(base + i);
    push_part(body, std::move(name), first, m);
}
// Rectangular frame (a buckle) of outer size w x h (metres) with a centre bar and prong.
void buckle_frame(Mesh& mesh, Vec3 c, Vec3 n, Vec3 along, float w, float h, float wire, bool prong = true) {
    const Vec3 a = unit_or(along - n * math::dot(along, n), Vec3{1, 0, 0}), b = math::cross(n, a);
    const float r = std::min(w, h) * 0.18f;
    std::vector<Vec3> path, up;
    for (int k = 0; k < 4; ++k)
        for (int s = 0; s <= 5; ++s) {
            const float ang = (float(k) + float(s) / 5.0f) * 0.5f * kPi;
            const float cx = (k == 0 || k == 3 ? 1.0f : -1.0f) * (w * 0.5f - r), cy = (k < 2 ? 1.0f : -1.0f) * (h * 0.5f - r);
            path.push_back(c + a * (cx + r * std::cos(ang)) + b * (cy + r * std::sin(ang)));
            up.push_back(n);
        }
    const auto prof = rounded_rect_profile(wire * 0.5f, wire * 0.35f, wire * 0.2f, 2);
    sweep(mesh, path, up, prof, true);
    if (prong) {
        const std::vector<Vec3> bar = {c - b * (h * 0.5f - r * 0.5f) + n * wire * 0.3f, c + b * (h * 0.5f - r * 0.5f) + n * wire * 0.3f};
        const std::vector<Vec3> up2(2, n);
        const auto p2 = rounded_rect_profile(wire * 0.35f, wire * 0.3f, wire * 0.1f, 2);
        sweep(mesh, bar, up2, p2, false);
        const std::vector<Vec3> pr = {c + n * wire * 0.5f, c + a * (w * 0.5f) + n * wire * 0.8f};
        sweep(mesh, pr, up2, p2, false);
    }
}
void ring(Mesh& mesh, Vec3 c, Vec3 n, float radius, float wire) {
    const Vec3 a = unit_or(math::cross(n, Vec3{0, 1, 0}), Vec3{1, 0, 0}), b = math::cross(n, a);
    std::vector<Vec3> path;
    for (int k = 0; k < 24; ++k) {
        const float ang = 2 * kPi * float(k) / 24;
        path.push_back(c + (a * std::cos(ang) + b * std::sin(ang)) * radius);
    }
    tube(mesh, path, n, wire * 0.5f, 8, true);
}
void stud(Mesh& mesh, Vec3 c, Vec3 n, float radius) {
    const Vec3 a = unit_or(math::cross(n, Vec3{0, 1, 0}), Vec3{1, 0, 0}), b = math::cross(n, a);
    const std::uint32_t top = mesh.add(c + n * radius * 0.6f, n);
    const std::uint32_t ring0 = std::uint32_t(mesh.p.size());
    for (int k = 0; k < 12; ++k) {
        const float ang = 2 * kPi * float(k) / 12;
        const Vec3 d = a * std::cos(ang) + b * std::sin(ang);
        mesh.add(c + d * radius, unit_or(d + n * 0.6f, n));
    }
    for (std::uint32_t k = 0; k < 12; ++k) mesh.idx.insert(mesh.idx.end(), {top, ring0 + k, ring0 + (k + 1) % 12});
}

// ---- Patch texture: a tiny pixel font for the badge -------------------------------------------
const char* glyph(char ch) {
    switch (ch) {
    case 'V': return "10001100011000110001010100101000100";
    case 'I': return "01110001000010000100001000010001110";
    case 'C': return "01111100001000010000100001000001111";
    case 'T': return "11111001000010000100001000010000100";
    case 'U': return "10001100011000110001100011000101110";
    case 'S': return "01111100001000001110000010000111110";
    default: return "00000000000000000000000000000000000";
    }
}
int patch_texture(Body& body) {
    const int W = 256, Hh = 288;
    Texture t;
    t.name = "relic_patch_basecolor";
    t.width = W, t.height = Hh;
    t.rgba.assign(std::size_t(W * Hh * 4), 0);
    const auto put = [&](int x, int y, float l) {
        if (x < 0 || y < 0 || x >= W || y >= Hh) return;
        const std::size_t o = (std::size_t(y) * W + std::size_t(x)) * 4;
        const std::uint8_t g = u8(l);
        t.rgba[o] = t.rgba[o + 1] = t.rgba[o + 2] = g, t.rgba[o + 3] = 255;
    };
    for (int y = 0; y < Hh; ++y)
        for (int x = 0; x < W; ++x) {
            // Dark woven ground with a raised border and a stitched inner line.
            float l = 0.10f + 0.03f * hash01(x / 2, y / 2, 11);
            const int e = std::min({x, y, W - 1 - x, Hh - 1 - y});
            if (e < 10) l = 0.20f + 0.04f * hash01(x, y, 12);
            if (e >= 16 && e < 19 && ((x + y) / 6) % 2 == 0) l = 0.62f;
            put(x, y, l);
        }
    // "VICTUS" across the top.
    const std::string_view word = "VICTUS";
    const int px = 5, gw = 5 * px + px, x0 = (W - int(word.size()) * gw + px) / 2, y0 = 34;
    for (std::size_t i = 0; i < word.size(); ++i) {
        const char* g = glyph(word[i]);
        for (int r = 0; r < 7; ++r)
            for (int c = 0; c < 5; ++c)
                if (g[r * 5 + c] == '1')
                    for (int yy = 0; yy < px; ++yy)
                        for (int xx = 0; xx < px; ++xx) put(x0 + int(i) * gw + c * px + xx, y0 + r * px + yy, 0.86f);
    }
    // A large chevron V below.
    const float cx = W * 0.5f, top = 96, bot = 250, half = 70, thick = 15;
    for (int y = int(top); y < int(bot); ++y)
        for (int x = 0; x < W; ++x) {
            const float tt = (float(y) - top) / (bot - top);
            const float edge = half * (1 - tt);
            const float d = std::abs(std::abs(float(x) - cx) - edge);
            if (d < thick * (1 - 0.6f * tt)) put(x, y, 0.88f - 0.06f * hash01(x, y, 13));
        }
    body.textures.push_back(std::move(t));
    return int(body.textures.size()) - 1;
}

// ---- Nova's outfit ------------------------------------------------------------------------------
struct Frame {
    float neck_y, chest_y, hips_y, spine_y;
    Vec3 bust; // left bust apex (+x)
};
Frame frame_of(const Body& b, std::span<const std::uint32_t> verts) {
    Frame f{};
    f.neck_y = b.joints[std::size_t(std::max(0, joint_index(b, "Neck")))].world_position.y;
    f.chest_y = b.joints[std::size_t(std::max(0, joint_index(b, "Chest")))].world_position.y;
    f.hips_y = b.joints[std::size_t(std::max(0, joint_index(b, "Hips")))].world_position.y;
    f.spine_y = b.joints[std::size_t(std::max(0, joint_index(b, "Spine")))].world_position.y;
    float bz = -1;
    for (const std::uint32_t v : verts) {
        const Vec3 p = b.positions[v];
        if (p.x > 0.02f && p.x < 0.12f && p.y > f.chest_y && p.y < f.neck_y && p.z > bz) bz = p.z, f.bust = p;
    }
    return f;
}

float lerp(float a, float b, float t) { return a + (b - a) * std::clamp(t, 0.0f, 1.0f); }

// The skin point at height y on the torso's surface in the direction of x (front: z>0).
std::uint32_t torso_point(const Body& b, std::span<const std::uint32_t> verts, const Regions& R, float x, float y, bool front) {
    std::uint32_t best = verts[0];
    float bd = 1e9f;
    for (const std::uint32_t v : verts) {
        const Vec3 p = b.positions[v];
        if (R.w(v, Regions::kArm | Regions::kHand) > 0.2f) continue;
        if ((p.z > 0) != front) continue;
        const float d = (p.x - x) * (p.x - x) + (p.y - y) * (p.y - y) * 4 - (front ? p.z : -p.z) * 0.002f;
        if (d < bd) bd = d, best = v;
    }
    return best;
}

// Metres of surface per unit of skin UV (median over the skin's edges), so tiled maps get a
// physical scale whatever the template's layout.
float metres_per_uv(const Body& body) {
    const BodyPart* s = find(body, "skin");
    std::vector<float> r;
    for (std::uint32_t t = 0; s && t + 2 < s->index_count; t += 3 * 7) {
        const std::uint32_t a = body.indices[s->first_index + t], b = body.indices[s->first_index + t + 1];
        const float du = body.uvs[a][0] - body.uvs[b][0], dv = body.uvs[a][1] - body.uvs[b][1];
        const float duv = std::sqrt(du * du + dv * dv);
        if (duv > 1e-6f) r.push_back(math::length(body.positions[a] - body.positions[b]) / duv);
    }
    if (r.empty()) return 1.0f;
    std::nth_element(r.begin(), r.begin() + std::ptrdiff_t(r.size() / 2), r.end());
    return r[r.size() / 2];
}

bool add_nova_outfit(Body& body) {
    const std::vector<std::uint32_t> verts = skin_vertices(body);
    if (verts.empty() || body.joints.empty()) return false;
    const Regions R(body);
    const Frame F = frame_of(body, verts);
    const std::size_t nv = body.positions.size();
    const float mpu = metres_per_uv(body);
    const auto J = [&](std::string_view n) { return body.joints[std::size_t(std::max(0, joint_index(body, n)))].world_position; };
    constexpr float kOut = -1.0f; // field value far outside

    const std::array<float, 3> black{0.016f, 0.015f, 0.016f};
    Material jacket_m;
    jacket_m.roughness = 1;
    jacket_m.maps = leather_maps(body, "relic_leather_jacket", black, 0.34f, 28, 0.25f, 101);
    jacket_m.uv_tile = mpu / 0.05f; // one 512 px tile per 5 cm: ~2 mm pebbles
    jacket_m.double_sided = true;
    Material top_m = jacket_m;
    top_m.maps = leather_maps(body, "relic_leather_top", {0.014f, 0.013f, 0.014f}, 0.26f, 32, 0.0f, 202);
    top_m.uv_tile = mpu / 0.05f;
    Material strap_m = top_m;
    // Two map sets keep the GLB small: the jacket's and pants' heavier hide, the top's, straps'
    // and gloves' smoother, glossier one.
    Material pants_m = jacket_m;
    Material glove_m = top_m;
    Material metal_m;
    metal_m.color = {0.78f, 0.78f, 0.80f, 1};
    metal_m.roughness = 0.24f;
    metal_m.metallic = 1;

    const float ny = F.neck_y;             // 1.378 for Nova
    const float under = F.bust.y - 0.068f; // under-bust line
    // Arm axes: a point's distance past the wrist (towards the hand) per side.
    const Vec3 elbow[2] = {J("LowerArm.R"), J("LowerArm.L")}, wrist[2] = {J("Hand.R"), J("Hand.L")};
    const auto past_wrist = [&](Vec3 p) {
        const int sd = p.x > 0 ? 1 : 0;
        const Vec3 ax = unit_or(wrist[sd] - elbow[sd], Vec3{0, -1, 0});
        return math::dot(p - wrist[sd], ax);
    };
    const auto limb = [&](std::uint32_t v) { // upper/lower arm weight, without the clavicle
        float s = 0;
        for (int k = 0; k < 4; ++k) {
            const std::string& n = body.joints[body.skin_joints[v][std::size_t(k)]].name;
            if (n.starts_with("UpperArm") || n.starts_with("LowerArm")) s += body.skin_weights[v][std::size_t(k)];
        }
        return s;
    };

    // Jacket ---------------------------------------------------------------------------------
    // A cropped moto jacket worn open. The front edge is a smooth line e(y) (half-width from the
    // midline): narrow at the neck point, opening around the bust and hanging straight to the
    // waist hem. Above the break point a notched lapel lies over the front (its own part, so its
    // rim reads), and the collar stands only behind the neck.
    std::vector<float> jf(nv, kOut), jo(nv, 0.009f);
    const float hem = F.spine_y - 0.045f;
    const Vec3 neck_j = J("Neck");
    const float brk = F.bust.y - 0.010f;          // lapel break point
    const float notch = ny - 0.028f;              // gorge line: collar meets lapel
    // Above the break the edge runs just outside the halter strap (as in the reference, where the
    // lapel's inner edge lies along the strap), so no sliver of skin shows between them.
    const float cup_top_j = F.bust.y + 0.072f;
    const auto strap_line = [&](float y) { return lerp(0.048f, 0.030f, (y - (cup_top_j - 0.01f)) / (ny + 0.02f - cup_top_j)); };
    const auto edge = [&](float y) {              // front-edge half-width
        if (y > ny) return 0.040f;
        const float hi = cup_top_j - 0.01f;
        if (y > hi) return strap_line(y) + 0.004f; // over the strap's outer edge (half-width 6 mm)
        if (y > brk) return lerp(0.096f, strap_line(hi) + 0.004f, (y - brk) / (hi - brk));
        return lerp(0.096f, 0.118f, (brk - y) / 0.07f);
    };
    const auto lapel_w = [&](float y) {           // lapel width from the edge, outwards
        if (y < brk || y > ny + 0.022f) return 0.0f;
        const float t = (y - brk) / (notch - brk);
        if (y <= notch) return lerp(0.0f, 0.062f, t);
        return lerp(0.042f, 0.012f, (y - notch) / (ny + 0.022f - notch)); // collar end above notch
    };
    std::vector<float> lpf(nv, kOut), lpo(nv, 0);
    for (const std::uint32_t v : verts) {
        const Vec3 p = body.positions[v];
        const float arm = limb(v), ax = std::abs(p.x);
        const float f_wrist = -0.006f - past_wrist(p);
        const float f_neck = ny + 0.060f - p.y;
        const float f_hem = p.y - hem + arm * 0.3f;
        const bool front = p.z > neck_j.z + 0.010f;
        // On the neck itself only the back half carries the collar.
        // Around the neck the collar keeps the sides and back: more than 50 degrees from the front.
        const float around = std::atan2(std::abs(p.x - neck_j.x), p.z - neck_j.z) * (180.0f / kPi);
        // Only the neck column itself: the shoulder line above the neck joint stays jacket.
        const float neck_r = std::hypot(p.x - neck_j.x, (p.z - neck_j.z) * 0.9f);
        const bool on_neck = p.y > ny + 0.004f && arm < 0.2f && neck_r < 0.068f + std::max(0.0f, p.y - ny) * 0.3f;
        const float f_collar = on_neck ? (around - 55.0f) * 0.001f : 1.0f;
        const float f_open = front && arm < 0.5f && !on_neck ? ax - edge(p.y) : 1.0f;
        const float f_leg = 0.1f - R.w(v, Regions::kLeg | Regions::kFoot);
        jf[v] = std::min({f_wrist, f_neck, f_hem, f_open, f_collar, f_leg});
        float o = 0.009f + 0.003f * std::clamp(arm * 2 - 0.5f, 0.0f, 1.0f);
        // The collar stands off the neck and flares as it rises.
        if (arm < 0.3f) o += 0.014f * std::clamp((p.y - (ny - 0.015f)) / 0.06f, 0.0f, 1.0f);
        jo[v] = o;
        // Lapel: a band outside the front edge, with the notch cut where it meets the collar.
        if (front && arm < 0.4f && p.y > brk - 0.004f && p.y < ny + 0.022f) {
            const float d = ax - edge(p.y);
            const float notch_cut = std::abs(p.y - notch) * 1.4f + (d - 0.040f) * 0.6f; // V notch
            lpf[v] = std::min({d + 0.002f, lapel_w(p.y) - d, notch_cut + 0.004f});
            lpo[v] = o + 0.0060f + 0.002f * std::clamp(1 - d / 0.03f, 0.0f, 1.0f); // rolls at the edge
        }
    }
    add_shell(body, "relic_jacket", jf, jo, jacket_m, 0.004f);
    add_shell(body, "relic_lapels", lpf, lpo, top_m, 0.0045f, 3);

    // Shoulder strap (her left) over the jacket.
    const float sx = 0.122f;
    std::vector<float> sf(nv, kOut), so(nv, 0);
    for (const std::uint32_t v : verts) {
        const Vec3 p = body.positions[v];
        sf[v] = std::min({jf[v] - 0.004f, 0.012f - std::abs(p.x - sx), 0.6f - limb(v)});
        so[v] = jo[v] + 0.0035f;
    }
    add_shell(body, "relic_jacket_strap", sf, so, strap_m, 0.0025f, 3);

    // VICTUS patch on the left upper arm, facing front-out.
    {
        const Vec3 a0 = J("UpperArm.L"), a1 = J("LowerArm.L");
        const Vec3 axis = unit_or(a1 - a0, Vec3{0, -1, 0});
        const Vec3 c0 = a0 + (a1 - a0) * 0.40f;
        const Vec3 want = unit_or(Vec3{0.55f, 0.0f, 0.85f} - axis * math::dot(Vec3{0.55f, 0.0f, 0.85f}, axis), Vec3{0, 0, 1});
        std::uint32_t cv = verts[0];
        float best = -1e9f;
        for (const std::uint32_t v : verts) {
            if (jf[v] < 0 || limb(v) < 0.6f) continue;
            const Vec3 d = body.positions[v] - c0;
            const float along = math::dot(d, axis);
            if (std::abs(along) > 0.012f) continue;
            const float sc = math::dot(unit_or(d - axis * along, want), want);
            if (sc > best) best = sc, cv = v;
        }
        const Vec3 pc = body.positions[cv], n = body.normals[cv];
        const Vec3 up = unit_or((axis * -1.0f) - n * math::dot(axis * -1.0f, n), Vec3{0, 1, 0}), side = math::cross(up, n);
        std::vector<float> pf(nv, kOut), po(nv, 0);
        std::vector<std::array<float, 2>> uv(nv, {0, 0});
        const float hw = 0.023f, hh = 0.027f;
        for (const std::uint32_t v : verts) {
            const Vec3 d = body.positions[v] - pc;
            const float x = math::dot(d, side), y = math::dot(d, up);
            pf[v] = std::min({hw - std::abs(x), hh - std::abs(y), 0.02f - std::abs(math::dot(d, n)), math::dot(body.normals[v], n) - 0.3f});
            po[v] = jo[v] + 0.0018f;
            uv[v] = {0.5f + x / (2 * hw), 0.5f - y / (2 * hh)};
        }
        Material patch_m;
        patch_m.roughness = 0.8f;
        patch_m.maps = {patch_texture(body), -1, -1};
        add_shell(body, "relic_jacket_patch", pf, po, patch_m, 0.0012f, 0, &uv);
    }

    // Halter crop top ----------------------------------------------------------------------------
    std::vector<float> tf(nv, kOut), to(nv, 0.0026f);
    const float cup_top = F.bust.y + 0.072f;
    const float strap_top = lerp(ny, J("Head").y, 0.62f) - 0.004f; // under the choker band
    for (const std::uint32_t v : verts) {
        const Vec3 p = body.positions[v];
        const float ax = std::abs(p.x);
        // The cups' inner edges bow outwards along the inner breast (both ends stay put, so the
        // straps still meet the cup tops), opening the V onto the cleavage as in the reference.
        const float vt = std::clamp((p.y - under) / std::max(0.05f, cup_top - under), 0.0f, 1.0f);
        const float v_edge = 0.004f + (p.y - under) * 0.32f + 0.016f * std::sin(vt * kPi);
        const float top_edge = ax < 0.05f ? cup_top : cup_top - (ax - 0.05f) * 1.2f;
        const float f_cup = std::min({p.y - under, (ax - v_edge) * 0.9f, top_edge - p.y, p.z + 0.02f});
        // The band runs down behind both under-bust straps, so the gap between them shows leather,
        // not skin, as in the reference.
        const float f_band = std::min({p.y - (under - 0.056f), under + 0.045f - p.y, std::max(0.03f - p.z, under + 0.004f - p.y)});
        // The halter straps run up into the choker (its default height, ADR-0673), as in the
        // reference, instead of stopping on the collarbones.
        const float strap_x = std::max(0.024f, lerp(0.048f, 0.030f, (p.y - (cup_top - 0.01f)) / (ny + 0.02f - cup_top)));
        const float f_strap = std::min({0.0062f - std::abs(ax - strap_x), p.y - (cup_top - 0.02f), strap_top - p.y, p.z});
        tf[v] = std::min(std::max({f_cup, f_band, f_strap}), 0.25f - limb(v));
    }
    add_shell(body, "relic_top", tf, to, top_m, 0.0018f, 4);

    // Two buckled straps under the bust, around the ribs.
    std::vector<float> bf(nv, kOut), bo(nv, 0.0058f);
    const float b1 = under - 0.008f, b2 = under - 0.044f, bw = 0.0155f;
    for (const std::uint32_t v : verts) {
        const Vec3 p = body.positions[v];
        bf[v] = std::min(std::max(bw - std::abs(p.y - b1), bw - std::abs(p.y - b2)), 0.2f - limb(v));
    }
    add_shell(body, "relic_top_straps", bf, bo, strap_m, 0.0025f, 2);

    // Pants and belt -----------------------------------------------------------------------------
    std::vector<float> pf(nv, kOut), po(nv, 0.0035f), lf(nv, kOut), lo(nv, 0.0075f);
    const float rise = F.hips_y + 0.050f; // low rise
    const float ankle = J("Foot.L").y + 0.035f;
    for (const std::uint32_t v : verts) {
        const Vec3 p = body.positions[v];
        const float zf = std::clamp(p.z / 0.08f, -1.0f, 1.0f); // front +1 .. back -1
        const float top = rise + 0.009f - 0.015f * std::max(0.0f, zf) + std::abs(p.x) * 0.05f;
        const float f_arm = 0.1f - R.w(v, Regions::kArm | Regions::kHand);
        pf[v] = std::min({top - p.y, p.y - ankle, f_arm});
        lf[v] = std::min({top + 0.002f - p.y, p.y - (top - 0.040f), f_arm});
    }
    add_shell(body, "relic_pants", pf, po, pants_m, 0.002f);
    add_shell(body, "relic_belt", lf, lo, strap_m, 0.003f, 2);

    // Fingerless gloves: from a cuff up the forearm to the middle of the first finger bones.
    std::vector<float> gf(nv, kOut), go(nv, 0.0016f);
    struct Finger {
        Vec3 base, dir;
        float cut;
        int j0, j1;
    };
    std::vector<Finger> fingers;
    for (const char* side : {".R", ".L"})
        for (const char* fn : {"Index", "Middle", "Ring", "Pinky", "Thumb"}) {
            const bool thumb = std::string_view(fn) == "Thumb";
            const std::string n1 = std::string(fn) + (thumb ? "2" : "1") + side, n2 = std::string(fn) + (thumb ? "3" : "2") + side;
            const int j0 = joint_index(body, n1), j1 = joint_index(body, n2);
            if (j0 < 0 || j1 < 0) continue;
            const Vec3 a = body.joints[std::size_t(j0)].world_position, b = body.joints[std::size_t(j1)].world_position;
            fingers.push_back({a, unit_or(b - a, Vec3{0, -1, 0}), math::length(b - a) * (thumb ? 0.55f : 0.45f), j0, j1});
        }
    for (const std::uint32_t v : verts) {
        const Vec3 p = body.positions[v];
        if (R.w(v, Regions::kHand | Regions::kArm) < 0.5f) continue;
        float f_finger = 1;
        // The finger a vertex belongs to: the one whose chain carries most of its weight.
        float bestw = 0.3f;
        for (const Finger& fg : fingers) {
            float w = 0;
            for (int k = 0; k < 4; ++k) {
                const std::string& jn = body.joints[body.skin_joints[v][std::size_t(k)]].name;
                const std::string& fnm = body.joints[std::size_t(fg.j0)].name;
                if (jn.substr(0, jn.size() - 3) == fnm.substr(0, fnm.size() - 3) && jn.ends_with(fnm.substr(fnm.size() - 2)))
                    w += body.skin_weights[v][std::size_t(k)];
            }
            if (w > bestw) bestw = w, f_finger = fg.cut - math::dot(p - fg.base, fg.dir);
        }
        gf[v] = std::min(0.045f + past_wrist(p), f_finger);
        if (past_wrist(p) < 0) go[v] = 0.0022f;
    }
    add_shell(body, "relic_gloves", gf, go, glove_m, 0.0015f, 3);

    // Metal hardware --------------------------------------------------------------------------
    Piece hw;
    const auto bind_to = [&](std::uint32_t v) {
        hw.joints = body.skin_joints[v];
        hw.weights = body.skin_weights[v];
    };
    // Belt buckle (large, slightly to her right of centre).
    {
        const std::uint32_t v = torso_point(body, verts, R, -0.040f, rise - 0.026f, true);
        bind_to(v);
        buckle_frame(hw.mesh, body.positions[v] + body.normals[v] * 0.0105f, body.normals[v], Vec3{1, 0, 0}, 0.056f, 0.038f, 0.0055f);
        flush_piece(body, "relic_buckle_belt", hw, metal_m);
    }
    // Under-bust strap buckles and an O-ring.
    const struct {
        float x, y;
        int kind;
    } hardware[] = {{-0.075f, b1, 0}, {0.010f, b1, 0}, {0.105f, b1, 1}, {-0.030f, b2, 0}, {0.060f, b2, 0}};
    for (const auto& h : hardware) {
        hw = {};
        const std::uint32_t v = torso_point(body, verts, R, h.x, h.y, true);
        bind_to(v);
        const Vec3 c = body.positions[v] + body.normals[v] * 0.0080f;
        if (h.kind == 0) buckle_frame(hw.mesh, c, body.normals[v], Vec3{1, 0, 0}, 0.024f, 0.022f, 0.0028f);
        else ring(hw.mesh, c, body.normals[v], 0.009f, 0.0026f);
        flush_piece(body, "relic_buckle_top", hw, metal_m);
    }
    // Shoulder strap buckles and the collar's snaps.
    for (const float y : {F.bust.y + 0.035f, F.bust.y - 0.075f}) {
        hw = {};
        std::uint32_t v = verts[0];
        float bd = 1e9f;
        for (const std::uint32_t q : verts) {
            const Vec3 p = body.positions[q];
            if (p.z <= 0 || sf[q] < 0) continue;
            const float d = std::abs(p.y - y) + std::abs(p.x - sx);
            if (d < bd) bd = d, v = q;
        }
        bind_to(v);
        buckle_frame(hw.mesh, body.positions[v] + body.normals[v] * (so[v] + 0.0035f), body.normals[v], Vec3{0, 1, 0}, 0.030f, 0.024f, 0.003f);
        flush_piece(body, "relic_buckle_strap", hw, metal_m);
    }
    for (const float side : {-1.0f, 1.0f}) {
        hw = {};
        std::uint32_t v = verts[0];
        float bd = 1e9f;
        for (const std::uint32_t q : verts) {
            const Vec3 p = body.positions[q];
            if (jf[q] < 0.004f || p.z <= 0.02f) continue;
            const float d = std::abs(p.y - (ny - 0.04f)) + std::abs(p.x - side * 0.09f);
            if (d < bd) bd = d, v = q;
        }
        bind_to(v);
        stud(hw.mesh, body.positions[v] + body.normals[v] * (jo[v] + 0.001f), body.normals[v], 0.0035f);
        flush_piece(body, "relic_studs", hw, metal_m);
    }
    return true;
}

// ---- Recipes --------------------------------------------------------------------------------
// Nova: fitted from the reference portrait with the photo fit (ADR-0670), then the body, skin,
// makeup, groom and accessories set by hand against it.
constexpr std::string_view kNova = R"(# Nova (MIMIC relic, ADR-0674)
model mimic
height 168
identity.body01 1.044
identity.body04 -0.40800002
identity.head00 -1.5893291
identity.head01 -0.61493903
identity.head02 -0.17858577
identity.head03 -0.024755131
identity.head04 -0.14244522
identity.head05 -0.1637442
identity.head06 0.0049872785
identity.head07 0.11629144
identity.head08 -0.007172501
identity.head09 0.2427081
identity.head10 -0.057282865
identity.head11 -0.3234351
identity.head12 0.05469999
identity.head13 -0.1098168
identity.head14 -0.2197231
identity.head15 0.3290483
identity.head16 -0.1845468
identity.head17 -0.09494293
identity.head18 0.13311233
identity.head19 0.17949136
proportion.spine_length -0.036000002
proportion.neck_length 0
proportion.shoulder_width -0.0906
proportion.uparms -0.015000001
proportion.lowarms -0.0096
proportion.r_hands -0.013200001
proportion.l_hands -0.013200001
proportion.hip_width 0.024600001
girth.bust 0.2
detail.ptosis -1
detail.cleavage 1
detail.bust_height 1
detail.landmarks 1
detail.navel 0.6
head_size 1
face.nose_width -0.8
face.nose_length 0
face.nose_projection 0.5675
face.nose_bridge 0.07683
face.cheekbones 0.339
face.cheek_fullness 0.4608
face.jaw_width -0.399
face.chin_projection -0.2581
face.chin_height 0.00905
face.chin_width -0.18
face.upper_lip 0.171
face.lower_lip 0.1
face.mouth_width -0.7
face.brow_ridge -0.51
face.forehead -0.2087
face.eye_spacing 1
face.eye_height 0.987
face.eye_depth 0.4124
face.eye_tilt 0.2655
face.eye_size 0.783
face.eye_open 1
face.nose_size -1
face.lower_face -0.8
face.jaw_taper 0.8
face.eye_scale 1
brow.density 1.4
brow.thickness 1.15
brow.length 1.2
brow.arch 0
slider.fullness -0.6
slider.muscle 0.45
slider.bust 1
slider.waist -10
slider.neck -3.5
slider.shoulder_width -2
slider.hips 3
slider.upper_arm -7
slider.forearm -16
slider.wrist -1
look.tone 0.12
look.warmth 0.4
look.flush 0.3
look.iris 0.09 0.07 0.055
look.hair_color 0.01 0.009 0.01
makeup.liner 0.95
makeup.liner_width 1.1
makeup.wing 0.35
makeup.lower_liner 0.45
makeup.shadow 0.75
makeup.lipstick 0.85
makeup.gloss 0.5
makeup.blush 0.45
makeup.mascara 0.9
makeup.lip_color 0.45 0.1 0.09
look.textures 2048
hair.style bob
hair.density 2
hair.fringe 0.9
hair.sides 1.6
hair.layers 0.55
hair.part 0
hair.sweep -0.8
hair.volume 0.8
hair.bang_side -0.5
hair.tuck 0
hair.frizz 0.08
hair.width 0.8
hair.clump 0.95
hair.wisp 1
accessory.glasses 1
accessory.glasses.lens_color 0.3 0.32 0.35 0.05
accessory.glasses.wire_mm 1.2
accessory.glasses.roundness 0.75
accessory.glasses.lift_mm -1.5
accessory.glasses.lens_width_mm 55
accessory.glasses.lens_height_mm 42
accessory.glasses.frame_color 0.25 0.25 0.26
accessory.earring 1
accessory.choker 1
accessory.choker.width_mm 18
accessory.necklace 1
accessory.necklace.wire_mm 2
accessory.necklace.pendant_mm 26
accessory.necklace.drop_mm 82
)";

constexpr RelicInfo kRelics[] = {
    {"nova", "Nova", "Black-haired cyberpunk courier in a leather moto jacket, halter crop top, belted pants and fingerless gloves; "
                     "thin metal glasses, choker and V pendant."},
};

// Two-bone IK in the rest pose's world frame: turns for the upper and lower arm that put the
// wrist at `target` with the elbow pointing towards `pole`.
void arm_ik(std::span<const Joint> rest, std::vector<Quat>& delta, int up, int lo, int hand, Vec3 target, Vec3 pole) {
    const Vec3 s = rest[std::size_t(up)].world_position, e = rest[std::size_t(lo)].world_position, w = rest[std::size_t(hand)].world_position;
    const float l1 = math::length(e - s), l2 = math::length(w - e);
    Vec3 to = target - s;
    float d = std::clamp(math::length(to), std::abs(l1 - l2) + 1e-3f, l1 + l2 - 1e-3f);
    const Vec3 dir = unit_or(to, Vec3{0, -1, 0});
    // Elbow position: law of cosines, in the plane of dir and the pole.
    const float a = (l1 * l1 - l2 * l2 + d * d) / (2 * d), hgt = std::sqrt(std::max(0.0f, l1 * l1 - a * a));
    const Vec3 pp = unit_or(pole - dir * math::dot(pole, dir), Vec3{0, -1, 0});
    const Vec3 elbow = s + dir * a + pp * hgt, wrist = s + dir * d;
    const auto rot_between = [](Vec3 from, Vec3 tov) {
        from = unit_or(from, Vec3{0, 1, 0}), tov = unit_or(tov, Vec3{0, 1, 0});
        const Vec3 ax = math::cross(from, tov);
        const float c = std::clamp(math::dot(from, tov), -1.0f, 1.0f), sn = math::length(ax);
        if (sn < 1e-6f) return Quat{};
        return Quat::axis_angle(ax / sn, std::atan2(sn, c));
    };
    const Quat q1 = rot_between(e - s, elbow - s);
    delta[std::size_t(up)] = q1;
    // The lower arm's rest direction after the upper turn, then the extra turn to the wrist.
    const Vec3 lo_dir = q1.rotate(w - e);
    // A child's delta is applied in the rest frame under its parent's: total = q1 * D.
    delta[std::size_t(lo)] = q1.conjugate() * rot_between(lo_dir, wrist - elbow) * q1;
}

} // namespace

std::span<const RelicInfo> relics() noexcept { return kRelics; }

std::string_view relic_recipe(std::string_view id) noexcept {
    if (id == "nova") return kNova;
    return {};
}

bool add_relic_outfit(Body& body, std::string_view id) {
    if (id == "nova") return add_nova_outfit(body);
    return false;
}

std::optional<Body> make_relic(std::string_view id, std::uint32_t texture_size) {
    const std::string_view text = relic_recipe(id);
    if (text.empty()) return std::nullopt;
    const TextResult d = parse_text(text);
    LookResult l = parse_look(text);
    if (texture_size) l.look.texture_size = texture_size;
    // The hair grows for the display pose (ADR-0684): world down, turned back into the head's rest
    // frame, so the posed head's tilt leaves it hanging straight.
    const auto hair_down = [id](const Body& b) -> std::array<float, 3> {
        const std::optional<Pose> P = relic_pose(b, id);
        const int head = joint_index(b, "Head");
        if (!P || head < 0) return {0.0f, -1.0f, 0.0f};
        std::vector<Quat> wr(b.joints.size());
        for (std::size_t j = 0; j < b.joints.size(); ++j) {
            const int p = b.joints[j].parent;
            wr[j] = p < 0 ? P->rotation[j] : wr[std::size_t(p)] * P->rotation[j];
        }
        const Quat delta = wr[std::size_t(head)] * b.joints[std::size_t(head)].world_rotation.conjugate();
        const Vec3 dn = delta.conjugate().rotate(Vec3{0, -1, 0});
        return {dn.x, dn.y, dn.z};
    };
    Body body = generate(d.design, l.look, texture_size > 0, hair_down);
    add_relic_outfit(body, id);
    return body;
}

std::optional<Pose> relic_pose(const Body& body, std::string_view id) {
    if (id != "nova") return std::nullopt;
    const std::span<const Joint> rest = body.joints;
    std::vector<Quat> delta(rest.size());
    const auto J = [&](std::string_view n) { return joint_index(body, n); };
    const auto turn = [&](const std::string& n, Vec3 axis, float deg) {
        const int j = J(n);
        if (j >= 0) delta[std::size_t(j)] = Quat::axis_angle(axis, deg * kPi / 180.0f) * delta[std::size_t(j)];
    };
    // Right hand up at the glasses' temple: the forearm rises almost upright in front of the
    // shoulder with the elbow down and forward (as in the reference), not out to the side.
    const int ua = J("UpperArm.R"), la = J("LowerArm.R"), ha = J("Hand.R"), head = J("Head");
    if (ua < 0 || la < 0 || ha < 0 || head < 0) return std::nullopt;
    const Vec3 hp = rest[std::size_t(head)].world_position;
    // The hand's offset from the head scales with the head (ADR-0681), so it stays at the temple.
    arm_ik(rest, delta, ua, la, ha, hp + Vec3{-0.110f, -0.030f, 0.080f} * body.head_scale, Vec3{-0.4f, -1.0f, 0.3f});
    // Fingers loosely curled towards the palm, the index lifted to the glasses' temple.
    for (const auto& [fn, a1, a2] : {std::tuple{"Index", 18.0f, 30.0f}, {"Middle", 38.0f, 50.0f}, {"Ring", 48.0f, 55.0f}, {"Pinky", 55.0f, 55.0f}}) {
        turn(std::string(fn) + "1.R", Vec3{0, 0, 1}, a1);
        turn(std::string(fn) + "2.R", Vec3{0, 0, 1}, a2);
        turn(std::string(fn) + "3.R", Vec3{0, 0, 1}, a2 * 0.6f);
    }
    turn("Thumb2.R", Vec3{0, 0, 1}, 20);
    turn("Hand.R", Vec3{0, 0, 1}, -50); // wrist bent back: fingers up the side of the face
    turn("UpperArm.L", Vec3{0, 0, 1}, -28);
    turn("LowerArm.L", Vec3{1, 0, 0}, -10);
    turn("Neck", Vec3{0, 0, 1}, 4);
    turn("Head", Vec3{0, 0, 1}, 9);
    turn("Head", Vec3{1, 0, 0}, 6);
    // Face turned towards her right, as in the reference: the landmark likeness score against the
    // photo (tools/anatomy/fit/likeness.py) is lowest at about -14 degrees (8.4% frontal, 3.1% here).
    turn("Head", Vec3{0, 1, 0}, -14);
    turn("Chest", Vec3{0, 1, 0}, 6);
    return pose_from_turns(rest, delta, "Nova portrait");
}

} // namespace gamut::anatomy::mimic
