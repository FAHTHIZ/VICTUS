// SPDX-License-Identifier: Apache-2.0
// MIMIC accessories (ADR-0673): metal-frame glasses, a drop earring, a leather choker with a
// buckle and a chain necklace with a pendant, all built from the body they are worn on. Each is
// swept or lathed geometry laid against the skin with a clearance (nearest skin vertex along its
// normal), skinned rigidly to the joint that carries it (Head, Neck or Chest), so it follows the
// skeleton but not the face's expressions.
#include "gamut/anatomy/mimic.hpp"

#include "hair_internal.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <cmath>
#include <cstdint>
#include <span>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace gamut::anatomy::mimic {
namespace {

using math::Vec3;
constexpr float kPi = 3.14159265f;

Vec3 unit_or(Vec3 v, Vec3 fallback) {
    const float l = math::length(v);
    return l > 1e-9f ? v / l : fallback;
}
float smooth(float e0, float e1, float x) {
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
const BodyPart* find(const Body& b, std::string_view n) {
    for (const BodyPart& p : b.parts)
        if (p.name == n) return &p;
    return nullptr;
}
bool has_prefix(const Body& b, std::string_view n) {
    for (const BodyPart& p : b.parts)
        if (p.name.starts_with(n)) return true;
    return false;
}
int joint_index(const Body& b, std::string_view n) {
    for (std::size_t i = 0; i < b.joints.size(); ++i)
        if (b.joints[i].name == n) return int(i);
    return -1;
}

// Skin vertices on a hash grid: nearest vertex and the signed distance along its normal.
struct SkinIndex {
    const Body* body{nullptr};
    float cell{0.008f};
    std::unordered_map<std::int64_t, std::vector<std::uint32_t>> grid;
    std::int64_t key(int x, int y, int z) const { return (std::int64_t(x) * 73856093) ^ (std::int64_t(y) * 19349663) ^ (std::int64_t(z) * 83492791); }
    explicit SkinIndex(const Body& b) : body(&b) {
        const BodyPart* s = find(b, "skin");
        if (!s) return;
        std::vector<char> seen(b.positions.size(), 0);
        for (std::uint32_t i = 0; i < s->index_count; ++i) {
            const std::uint32_t v = b.indices[s->first_index + i];
            if (seen[v]) continue;
            seen[v] = 1;
            const Vec3 p = b.positions[v];
            grid[key(int(std::floor(p.x / cell)), int(std::floor(p.y / cell)), int(std::floor(p.z / cell)))].push_back(v);
        }
    }
    // Nearest skin vertex within ~2 cells (-1 if none).
    int nearest(Vec3 p) const {
        const int cx = int(std::floor(p.x / cell)), cy = int(std::floor(p.y / cell)), cz = int(std::floor(p.z / cell));
        int best = -1;
        float bd = 1e9f;
        for (int dx = -2; dx <= 2; ++dx)
            for (int dy = -2; dy <= 2; ++dy)
                for (int dz = -2; dz <= 2; ++dz) {
                    const auto it = grid.find(key(cx + dx, cy + dy, cz + dz));
                    if (it == grid.end()) continue;
                    for (const std::uint32_t v : it->second) {
                        const float d = math::length(body->positions[v] - p);
                        if (d < bd) bd = d, best = int(v);
                    }
                }
        return best;
    }
    // Signed distance to the skin's tangent plane at the nearest vertex (+ outside); 1 if far.
    float signed_distance(Vec3 p, Vec3* normal = nullptr) const {
        const int v = nearest(p);
        if (v < 0) return 1.0f;
        const Vec3 n = body->normals[std::size_t(v)];
        if (normal) *normal = n;
        return math::dot(p - body->positions[std::size_t(v)], n);
    }
    // Moves p out to at least `gap` above the skin (a few relaxation steps).
    Vec3 clear(Vec3 p, float gap) const {
        for (int it = 0; it < 6; ++it) {
            Vec3 n;
            const float d = signed_distance(p, &n);
            if (d >= gap || d > 0.5f) break;
            p = p + n * (gap - d);
        }
        return p;
    }
};

// Triangle mesh being built for one part.
struct Mesh {
    std::vector<Vec3> p, n;
    std::vector<std::array<float, 2>> uv;
    std::vector<std::uint32_t> idx;
    std::uint32_t add(Vec3 pos, Vec3 nrm, float u = 0, float v = 0) {
        p.push_back(pos), n.push_back(nrm), uv.push_back({u, v});
        return std::uint32_t(p.size() - 1);
    }
    // Quad strip between rings a and b of `count` vertices (closed around the ring), wound so the
    // face normal follows the vertex normals when the rings advance along +t and the ring runs
    // counter-clockwise seen from +t.
    void strip(std::uint32_t a, std::uint32_t b, std::uint32_t count) {
        for (std::uint32_t k = 0; k < count; ++k) {
            const std::uint32_t k1 = (k + 1) % count;
            idx.insert(idx.end(), {a + k, a + k1, b + k, a + k1, b + k1, b + k});
        }
    }
};

// A 2D profile point and its outward normal, in the sweep's (side, up) frame.
struct ProfilePoint {
    float x, y, nx, ny;
};
std::vector<ProfilePoint> circle_profile(float r, int sides) {
    std::vector<ProfilePoint> out;
    for (int k = 0; k < sides; ++k) {
        const float a = 2 * kPi * float(k) / float(sides);
        out.push_back({r * std::cos(a), r * std::sin(a), std::cos(a), std::sin(a)});
    }
    return out;
}
// Rounded rectangle (x half-extent hx, y half-extent hy, corner radius r).
std::vector<ProfilePoint> rounded_rect_profile(float hx, float hy, float r, int per_corner = 4) {
    r = std::min({r, hx, hy});
    std::vector<ProfilePoint> out;
    const float cx[4] = {hx - r, -(hx - r), -(hx - r), hx - r}, cy[4] = {hy - r, hy - r, -(hy - r), -(hy - r)};
    for (int c = 0; c < 4; ++c)
        for (int k = 0; k <= per_corner; ++k) {
            const float a = (float(c) + float(k) / float(per_corner)) * 0.5f * kPi;
            out.push_back({cx[c] + r * std::cos(a), cy[c] + r * std::sin(a), std::cos(a), std::sin(a)});
        }
    return out;
}

// Sweeps `profile` along `path`. `up` gives the profile's +y direction per path point (it is
// made perpendicular to the path); profile +x is up x tangent. Closed paths wrap; open ones get
// flat caps.
void sweep(Mesh& m, std::span<const Vec3> path, std::span<const Vec3> up, std::span<const ProfilePoint> prof, bool closed,
           float scale_end = 1.0f) {
    const std::size_t n = path.size();
    if (n < 2) return;
    const auto count = std::uint32_t(prof.size());
    std::uint32_t first = 0, prev = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const Vec3 a = path[closed ? (i + n - 1) % n : (i == 0 ? 0 : i - 1)];
        const Vec3 b = path[closed ? (i + 1) % n : std::min(i + 1, n - 1)];
        const Vec3 t = unit_or(b - a, Vec3{0, 0, 1});
        Vec3 u = unit_or(up[i] - t * math::dot(up[i], t), unit_or(math::cross(t, Vec3{1, 0, 0}), Vec3{0, 1, 0}));
        const Vec3 s = math::cross(u, t);
        const float sc = closed ? 1.0f : 1.0f + (scale_end - 1.0f) * float(i) / float(n - 1);
        const std::uint32_t ring = std::uint32_t(m.p.size());
        for (const ProfilePoint& q : prof)
            m.add(path[i] + (s * q.x + u * q.y) * sc, unit_or(s * q.nx + u * q.ny, u), float(i) / float(n - 1), 0);
        if (i == 0) first = ring;
        else m.strip(prev, ring, count);
        prev = ring;
    }
    if (closed) {
        m.strip(prev, first, count);
        return;
    }
    for (int e = 0; e < 2; ++e) { // flat caps
        const std::uint32_t ring = e == 0 ? first : prev;
        const Vec3 t = unit_or(path[e == 0 ? 1 : n - 1] - path[e == 0 ? 0 : n - 2], Vec3{0, 0, 1}) * (e == 0 ? -1.0f : 1.0f);
        Vec3 c{0, 0, 0};
        for (std::uint32_t k = 0; k < count; ++k) c = c + m.p[ring + k];
        const std::uint32_t base = std::uint32_t(m.p.size());
        const std::uint32_t mid = m.add(c / float(count), t);
        for (std::uint32_t k = 0; k < count; ++k) m.add(m.p[ring + k], t);
        for (std::uint32_t k = 0; k < count; ++k) {
            const std::uint32_t k1 = (k + 1) % count;
            if (e == 0) m.idx.insert(m.idx.end(), {mid, base + 1 + k1, base + 1 + k});
            else m.idx.insert(m.idx.end(), {mid, base + 1 + k, base + 1 + k1});
        }
    }
}
void tube(Mesh& m, std::span<const Vec3> path, Vec3 up, float radius, int sides, bool closed) {
    const std::vector<Vec3> ups(path.size(), up);
    const auto prof = circle_profile(radius, sides);
    sweep(m, path, ups, prof, closed);
}

// Appends `m` as a part. `bind(p)` gives the joints and weights of a vertex.
template <class Bind>
void append_part(Body& body, std::string name, const Mesh& m, Bind bind, std::array<float, 4> color, float roughness, float metallic,
                 bool double_sided = false) {
    BodyPart part;
    part.name = std::move(name);
    part.first_index = std::uint32_t(body.indices.size());
    const auto base = std::uint32_t(body.positions.size());
    for (std::size_t i = 0; i < m.p.size(); ++i) {
        body.positions.push_back(m.p[i]);
        body.normals.push_back(unit_or(m.n[i], Vec3{0, 0, 1}));
        body.uvs.push_back(m.uv[i]);
        std::array<std::uint8_t, 4> j{};
        std::array<float, 4> w{};
        bind(m.p[i], j, w);
        body.skin_joints.push_back(j);
        body.skin_weights.push_back(w);
    }
    for (const std::uint32_t i : m.idx) body.indices.push_back(base + i);
    part.index_count = std::uint32_t(body.indices.size()) - part.first_index;
    part.base_color = color;
    part.roughness = roughness;
    part.metallic = metallic;
    part.double_sided = double_sided;
    // Coarser levels keep the accessory whole (it is small next to the body).
    for (BodyLod& lod : body.lods) {
        const auto first = std::uint32_t(lod.indices.size());
        for (const std::uint32_t i : m.idx) lod.indices.push_back(base + i);
        lod.parts.push_back({first, std::uint32_t(m.idx.size())});
    }
    body.parts.push_back(std::move(part));
}
auto rigid(int joint) {
    return [joint](Vec3, std::array<std::uint8_t, 4>& j, std::array<float, 4>& w) {
        j = {std::uint8_t(std::max(joint, 0)), 0, 0, 0};
        w = {1, 0, 0, 0};
    };
}
std::array<float, 4> rgba(std::array<float, 3> c, float a = 1.0f) { return {c[0], c[1], c[2], a}; }

// Ear of one side (+1 = character's left, +x): top of the helix root, the lobe's piercing point
// and the ear's outward direction, from the skin vertices standing out from the side of the head.
struct Ear {
    Vec3 top, lobe, root;
    bool ok{false};
};
Ear find_ear(const Body& body, const detail::FacePoints& fp, int side) {
    Ear e;
    const BodyPart* s = find(body, "skin");
    if (!s) return e;
    const float mm = fp.mm;
    std::vector<std::uint32_t> ear;
    std::vector<char> seen(body.positions.size(), 0);
    for (std::uint32_t i = 0; i < s->index_count; ++i) {
        const std::uint32_t v = body.indices[s->first_index + i];
        if (seen[v]) continue;
        seen[v] = 1;
        const Vec3 q = (body.positions[v] - fp.eyes) / mm;
        if (q.x * float(side) > fp.ear_x / mm - 8.0f && std::abs(body.positions[v].z - fp.ear_z) / mm < 22.0f && q.y > -70.0f && q.y < 30.0f)
            ear.push_back(v);
    }
    if (ear.size() < 20) return e;
    float ymin = 1e9f, ymax = -1e9f;
    for (const std::uint32_t v : ear) ymin = std::min(ymin, body.positions[v].y), ymax = std::max(ymax, body.positions[v].y);
    Vec3 lobe{0, 0, 0}, top{0, 0, 0};
    int nl = 0, nt = 0;
    float xmin_top = 1e9f;
    for (const std::uint32_t v : ear) {
        const Vec3 p = body.positions[v];
        if (p.y < ymin + 5.0f * mm) lobe = lobe + p, ++nl;
        if (p.y > ymax - 6.0f * mm) top = top + p, ++nt, xmin_top = std::min(xmin_top, p.x * float(side));
    }
    e.lobe = lobe / float(std::max(nl, 1)) + Vec3{0, 4.0f * mm, 0};
    e.top = top / float(std::max(nt, 1));
    e.root = Vec3{xmin_top * float(side), e.top.y, e.top.z};
    e.ok = nl > 0 && nt > 0;
    return e;
}

} // namespace

// ---- Glasses -------------------------------------------------------------------------------
bool add_glasses(Body& body, const GlassesOptions& o) {
    detail::FacePoints fp;
    if (body.model != Model::Mimic || has_prefix(body, "acc_glasses") || !detail::mimic_face_points(body, fp)) return false;
    const int head = joint_index(body, "Head");
    const int eyel = joint_index(body, "Eye.L"), eyer = joint_index(body, "Eye.R");
    if (head < 0 || eyel < 0 || eyer < 0) return false;
    const SkinIndex skin(body);
    const float mm = fp.mm;
    const Vec3 eye[2] = {body.joints[std::size_t(eyer)].world_position, body.joints[std::size_t(eyel)].world_position}; // -x, +x
    const float half_w = 0.5f * o.lens_width_mm * mm, half_h = 0.5f * o.lens_height_mm * mm;
    const float wire = 0.5f * o.wire_mm * mm;
    const float expo = 2.0f + 4.0f * std::clamp(1.0f - o.roundness, 0.0f, 1.0f); // superellipse: 2 oval .. 6 square
    const float cx = (0.5f * o.bridge_mm) * mm + half_w;
    const float cy = 0.5f * (eye[0].y + eye[1].y) + o.lift_mm * mm;
    float z0 = 0.5f * (eye[0].z + eye[1].z) + (12.0f + o.vertex_mm) * mm;
    const float wrap = o.wrap_deg * kPi / 180.0f, tilt = o.tilt_deg * kPi / 180.0f;
    // Rim point of lens `side` (-1 right, +1 left) at angle a (0 = outer edge, CCW seen from the front).
    const auto rim_local = [&](float a) {
        const float c = std::cos(a), s = std::sin(a);
        float x = half_w * std::copysign(std::pow(std::abs(c), 2.0f / expo), c);
        float y = half_h * std::copysign(std::pow(std::abs(s), 2.0f / expo), s);
        // Upper edge a little flatter and wider than the lower one (a soft "rectangular oval").
        if (y < 0) x *= 1.0f - 0.10f * (-y / half_h);
        return std::array<float, 2>{x, y};
    };
    const auto place = [&](int side, float lx, float ly, float lz, float z) {
        // Wrap: the outer edge of each lens turns back; tilt: the lower edge tips in.
        const float sx = float(side);
        const float ca = std::cos(wrap), sa = std::sin(wrap);
        float x = lx * ca, zz = lz - lx * sa; // lx > 0 = outer
        const float ct = std::cos(tilt), st = std::sin(tilt);
        const float y = ly * ct;
        zz += ly * st; // bottom (ly < 0) moves toward the face
        return Vec3{sx * (cx + x), cy + y, z + zz};
    };
    // Lens base curve (sag toward the face at the edges).
    const auto sag = [&](float lx, float ly) { return -0.5f * (lx * lx + ly * ly) / (110.0f * mm); };
    // Clearance: move the frame forward until every rim point stands 3 mm off the skin.
    constexpr int kRim = 96;
    for (int it = 0; it < 30; ++it) {
        float worst = 1e9f;
        for (int side = -1; side <= 1; side += 2)
            for (int k = 0; k < kRim; ++k) {
                const auto r = rim_local(2 * kPi * float(k) / kRim);
                worst = std::min(worst, skin.signed_distance(place(side, r[0], r[1], sag(r[0], r[1]), z0)));
            }
        if (worst >= 3.0f * mm) break;
        z0 += 1.0f * mm;
    }
    Mesh frame, lens;
    const auto wire_prof = rounded_rect_profile(wire * 0.85f, wire * 1.15f, wire * 0.8f, 3);
    Vec3 hinge[2], inner_top[2], inner_low[2];
    for (int side = -1; side <= 1; side += 2) {
        std::vector<Vec3> path, up;
        for (int k = 0; k < kRim; ++k) {
            const float a = 2 * kPi * float(k) / kRim;
            const auto r = rim_local(a);
            path.push_back(place(side, r[0], r[1], sag(r[0], r[1]), z0));
            up.push_back(Vec3{0, 0, 1}); // profile y faces forward: the rim is deeper than it is wide
        }
        if (side < 0) std::reverse(path.begin(), path.end()); // same winding seen from the front
        sweep(frame, path, up, wire_prof, true);
        const int si = side > 0 ? 1 : 0;
        const auto rh = rim_local(0.22f), rt = rim_local(kPi - 0.55f), rl = rim_local(kPi + 0.45f);
        hinge[si] = place(side, rh[0] + wire, rh[1], sag(rh[0], rh[1]), z0);
        inner_top[si] = place(side, rt[0], rt[1], sag(rt[0], rt[1]), z0);
        inner_low[si] = place(side, rl[0], rl[1], sag(rl[0], rl[1]), z0);
        // Lens: a fan over the rim, slightly inside it.
        const std::uint32_t c = lens.add(place(side, 0, 0, sag(0, 0) - 0.2f * mm, z0), Vec3{0, 0, 1});
        const std::uint32_t r0 = std::uint32_t(lens.p.size());
        for (int k = 0; k < kRim; ++k) {
            const auto r = rim_local(2 * kPi * float(k) / kRim);
            const float lx = r[0] * 0.98f, ly = r[1] * 0.98f;
            const Vec3 P = place(side, lx, ly, sag(lx, ly) - 0.2f * mm, z0);
            lens.add(P, unit_or(Vec3{float(side) * lx, ly, 110.0f * mm}, Vec3{0, 0, 1}));
        }
        for (int k = 0; k < kRim; ++k) {
            const std::uint32_t a = r0 + std::uint32_t(k), b = r0 + std::uint32_t((k + 1) % kRim);
            if (side > 0) lens.idx.insert(lens.idx.end(), {c, a, b});
            else lens.idx.insert(lens.idx.end(), {c, b, a});
        }
    }
    // Bridge: a shallow arch between the inner upper rims, standing a little forward.
    {
        std::vector<Vec3> path, up;
        for (int k = 0; k <= 16; ++k) {
            const float t = float(k) / 16.0f;
            Vec3 p = inner_top[0] * (1 - t) + inner_top[1] * t;
            p.y += 2.5f * mm * std::sin(kPi * t);
            p.z += 1.0f * mm * std::sin(kPi * t);
            path.push_back(p), up.push_back(Vec3{0, 0, 1});
        }
        sweep(frame, path, up, wire_prof, false);
    }
    // Nose pads on short arms from the lower inner rims to the sides of the nose bridge.
    Mesh pads;
    for (int si = 0; si < 2; ++si) {
        const float sx = si == 1 ? 1.0f : -1.0f;
        Vec3 pad{sx * 7.5f * mm, cy - 6.0f * mm, z0};
        for (int it = 0; it < 60 && skin.signed_distance(pad) > 2.0f * mm; ++it) pad.z -= 1.0f * mm; // onto the nose
        pad = skin.clear(pad, 1.8f * mm);
        Vec3 nrm;
        (void)skin.signed_distance(pad, &nrm);
        const Vec3 arm_end = pad + nrm * 1.2f * mm;
        const Vec3 arm[4] = {inner_low[si], inner_low[si] * 0.6f + arm_end * 0.4f + Vec3{0, 0, -1.5f * mm}, arm_end * 0.8f + inner_low[si] * 0.2f, arm_end};
        const std::vector<Vec3> ap(arm, arm + 4);
        tube(frame, ap, Vec3{0, 1, 0}, wire * 0.55f, 8, false);
        // Pad: a small flattened capsule along the nose.
        std::vector<Vec3> pp, pu;
        for (int k = 0; k <= 6; ++k) pp.push_back(pad + Vec3{0, (float(k) / 6.0f - 0.5f) * 9.0f * mm, 0}), pu.push_back(nrm);
        const auto prof = rounded_rect_profile(2.6f * mm, 0.7f * mm, 0.6f * mm, 3);
        sweep(pads, pp, pu, prof, false, 0.7f);
    }
    // Temples: hinge block, then back along the side of the head to the top of the ear, then down
    // behind it.
    for (int si = 0; si < 2; ++si) {
        const int side = si == 1 ? 1 : -1;
        // To the ear's root, level with a slight fall (temples run nearly horizontal).
        Vec3 target{float(side) * fp.ear_x, hinge[si].y - 5.0f * mm, fp.ear_z + 2.0f * mm};
        target = skin.clear(target, wire + 1.2f * mm);
        std::vector<Vec3> path, up;
        Vec3 h = hinge[si] + Vec3{float(side) * 1.5f * mm, 0, -2.0f * mm};
        path.push_back(hinge[si]), up.push_back(Vec3{0, 1, 0});
        constexpr int kSeg = 40;
        for (int k = 1; k <= kSeg; ++k) {
            const float t = float(k) / kSeg;
            Vec3 p = h * (1 - t) + target * t;
            p.x += float(side) * 2.0f * mm * std::sin(kPi * t); // bows out round the temple
            p = skin.clear(p, wire + 1.2f * mm);
            path.push_back(p), up.push_back(Vec3{0, 1, 0});
        }
        // Ear hook: curves down behind the ear.
        for (int k = 1; k <= 14; ++k) {
            const float t = float(k) / 14.0f;
            const float a = t * 0.5f * kPi * 1.1f;
            Vec3 p = target + Vec3{0, -std::sin(a) * 20.0f * mm * t, -(1 - std::cos(a)) * 6.0f * mm - 10.0f * mm * t};
            p = skin.clear(p, wire + 0.8f * mm);
            path.push_back(p), up.push_back(Vec3{0, 1, 0});
        }
        // Smooth the path (clearance pushes make small kinks).
        for (int pass = 0; pass < 3; ++pass)
            for (std::size_t k = 1; k + 1 < path.size(); ++k) path[k] = skin.clear(path[k - 1] * 0.25f + path[k] * 0.5f + path[k + 1] * 0.25f, wire + 0.8f * mm);
        const auto prof = rounded_rect_profile(wire * 0.75f, wire * 1.6f, wire * 0.6f, 3);
        sweep(frame, path, up, prof, false, 1.15f);
        // Hinge block at the rim.
        const Vec3 b0 = hinge[si] + Vec3{-float(side) * 2.0f * mm, 0, 0}, b1 = hinge[si] + Vec3{0, 0, -3.0f * mm};
        const Vec3 blk[2] = {b0, b1};
        const std::vector<Vec3> bp(blk, blk + 2), bu(2, Vec3{0, 1, 0});
        const auto bprof = rounded_rect_profile(wire * 1.2f, wire * 2.2f, wire * 0.7f, 2);
        sweep(frame, bp, bu, bprof, false);
    }
    append_part(body, "acc_glasses_frame", frame, rigid(head), rgba(o.frame_color), o.frame_roughness, 1.0f);
    append_part(body, "acc_glasses_pads", pads, rigid(head), {0.85f, 0.86f, 0.84f, 1.0f}, 0.25f, 0.0f);
    append_part(body, "acc_glasses_lens", lens, rigid(head), o.lens_color, 0.04f, 0.0f, true);
    return true;
}

// ---- Earring -------------------------------------------------------------------------------
bool add_earring(Body& body, const EarringOptions& o) {
    detail::FacePoints fp;
    const int side = o.side >= 0 ? 1 : -1;
    const std::string name = side > 0 ? "acc_earring_l" : "acc_earring_r";
    if (body.model != Model::Mimic || find(body, name) || !detail::mimic_face_points(body, fp)) return false;
    const Ear ear = find_ear(body, fp, side);
    const int head = joint_index(body, "Head");
    if (!ear.ok || head < 0) return false;
    const float mm = fp.mm, wire = 0.5f * o.wire_mm * mm;
    Mesh m;
    // Hoop through the lobe, in the plane across the lobe (x-y), hanging below the piercing.
    const float hr = o.hoop_mm * mm;
    const Vec3 hc = ear.lobe + Vec3{0, -hr + wire, 0};
    std::vector<Vec3> hoop;
    for (int k = 0; k < 48; ++k) {
        const float a = 2 * kPi * float(k) / 48.0f;
        hoop.push_back(hc + Vec3{std::cos(a) * hr * 0.9f, std::sin(a) * hr, 0});
    }
    tube(m, hoop, Vec3{0, 0, 1}, wire, 10, true);
    // Drop: a teardrop ring hanging from the hoop's bottom, point up, facing out of the ear.
    const float dh = o.drop_mm * mm, dw = 0.55f * dh;
    const Vec3 top = hc + Vec3{0, -hr - wire, 0};
    std::vector<Vec3> drop;
    // The drop turns to face three-quarters forward (it hangs free on the hoop).
    const Vec3 across = unit_or(Vec3{0.8f * float(side), 0, 0.6f}, Vec3{0, 0, 1});
    for (int k = 0; k < 64; ++k) {
        const float t = 2 * kPi * float(k) / 64.0f;
        const float x = 0.5f * dw * std::sin(t) * std::pow(std::abs(std::sin(0.5f * t)), 1.2f) * 1.6f;
        const float y = -0.5f * dh * (1 - std::cos(t));
        drop.push_back(top + Vec3{0, y, 0} + across * x);
    }
    tube(m, drop, math::cross(across, Vec3{0, 1, 0}), wire * 1.1f, 10, true);
    append_part(body, name, m, rigid(head), rgba(o.color), o.roughness, 1.0f);
    return true;
}

// ---- Choker and necklace -------------------------------------------------------------------
namespace {
// Neck section at height y: outer skin radius per angle about the neck axis (64 bins).
struct Section {
    Vec3 centre;
    std::array<float, 64> r{};
};
Section neck_section(const Body& body, float y, float slab, float max_r) {
    // The centre is the neck's axis (Neck to Head joints); each bin takes the innermost skin
    // there, so the jaw, the back of the skull and the shoulders standing farther out are ignored.
    Section s;
    const BodyPart* sk = find(body, "skin");
    const int neck = joint_index(body, "Neck"), head = joint_index(body, "Head");
    if (!sk || neck < 0 || head < 0) return s;
    const Vec3 a = body.joints[std::size_t(neck)].world_position, b = body.joints[std::size_t(head)].world_position;
    const float t = std::clamp((y - a.y) / (b.y - a.y), -0.5f, 1.5f);
    s.centre = Vec3{0, y, a.z + (b.z - a.z) * t};
    // Per plane across the slab, the innermost crossing of the skin per angle (triangle edges
    // cut by the plane, so sparse vertices do not leave holes); across planes the widest, so a
    // band clears the whole height it covers.
    std::array<float, 64> widest{};
    constexpr int kPlanes = 5;
    for (int pl = 0; pl < kPlanes; ++pl) {
        const float yy = y - slab + 2.0f * slab * (float(pl) + 0.5f) / float(kPlanes);
        std::array<float, 64> inner;
        inner.fill(1e9f);
        for (std::uint32_t tri = 0; tri + 2 < sk->index_count; tri += 3) {
            const Vec3 q[3] = {body.positions[body.indices[sk->first_index + tri]], body.positions[body.indices[sk->first_index + tri + 1]],
                               body.positions[body.indices[sk->first_index + tri + 2]]};
            for (int e = 0; e < 3; ++e) {
                const Vec3 p0 = q[e], p1 = q[(e + 1) % 3];
                if ((p0.y - yy) * (p1.y - yy) > 0 || p0.y == p1.y) continue;
                const Vec3 p = p0 + (p1 - p0) * ((yy - p0.y) / (p1.y - p0.y));
                const float r = std::hypot(p.x, p.z - s.centre.z);
                if (r > max_r || r < 0.015f) continue;
                const float ang = std::atan2(p.x, p.z - s.centre.z); // 0 = front (+z)
                const int bin = int(std::floor((ang + kPi) / (2 * kPi) * 64.0f)) & 63;
                inner[std::size_t(bin)] = std::min(inner[std::size_t(bin)], r);
            }
        }
        for (int k = 0; k < 64; ++k)
            if (inner[std::size_t(k)] < 1e8f) widest[std::size_t(k)] = std::max(widest[std::size_t(k)], inner[std::size_t(k)]);
    }
    s.r = widest;
    // Fill empty bins, then a light smoothing that never moves the band inward.
    for (int pass = 0; pass < 8; ++pass) {
        std::array<float, 64> tt = s.r;
        for (int k = 0; k < 64; ++k) {
            const float l = s.r[std::size_t((k + 63) & 63)], m = s.r[std::size_t(k)], r = s.r[std::size_t((k + 1) & 63)];
            tt[std::size_t(k)] = m <= 0 ? std::max(l, r) : (pass < 2 ? std::max(m, 0.25f * l + 0.5f * m + 0.25f * r) : m);
        }
        s.r = tt;
    }
    return s;
}
float section_r(const Section& s, float a) {
    const float f = (a + kPi) / (2 * kPi) * 64.0f - 0.5f;
    const int b = int(std::floor(f));
    const float t = f - float(b);
    return s.r[std::size_t(b & 63)] * (1 - t) + s.r[std::size_t((b + 1) & 63)] * t;
}
} // namespace

bool add_choker(Body& body, const ChokerOptions& o) {
    detail::FacePoints fp;
    if (body.model != Model::Mimic || has_prefix(body, "acc_choker") || !detail::mimic_face_points(body, fp)) return false;
    const int neck = joint_index(body, "Neck"), head = joint_index(body, "Head");
    if (neck < 0 || head < 0) return false;
    const float mm = fp.mm;
    const float y0 = body.joints[std::size_t(neck)].world_position.y, y1 = body.joints[std::size_t(head)].world_position.y;
    const float y = y0 + std::clamp(o.height, 0.0f, 1.0f) * (y1 - y0);
    const float hw = 0.5f * o.width_mm * mm, th = o.thickness_mm * mm, gap = 0.6f * mm;
    // The band's radius per angle: the widest skin section over its height, plus the gap.
    Section sec = neck_section(body, y, hw + 1.0f * mm, 110.0f * mm);
    constexpr int kSeg = 128;
    Mesh band;
    std::vector<Vec3> path, up;
    for (int k = 0; k < kSeg; ++k) {
        const float a = -kPi + 2 * kPi * float(k) / kSeg;
        const float r = section_r(sec, a) + gap + 0.5f * th;
        path.push_back(sec.centre + Vec3{std::sin(a) * r, 0, std::cos(a) * r});
        up.push_back(Vec3{0, 1, 0});
    }
    // Around +y counter-clockwise seen from above is -a here; reverse so the profile's +x faces out.
    std::reverse(path.begin(), path.end());
    const auto prof = rounded_rect_profile(0.5f * th, hw, std::min(0.5f * th, 1.2f * mm), 3);
    sweep(band, path, up, prof, true);
    // Stitching: two thin raised lines along the band's edges read as leather.
    for (int e = -1; e <= 1; e += 2) {
        std::vector<Vec3> line, lu;
        for (const Vec3& p : path) {
            const Vec3 out = unit_or(Vec3{p.x - sec.centre.x, 0, p.z - sec.centre.z}, Vec3{0, 0, 1});
            line.push_back(p + out * (0.5f * th) + Vec3{0, float(e) * (hw - 1.6f * mm), 0});
            lu.push_back(Vec3{0, 1, 0});
        }
        sweep(band, line, lu, circle_profile(0.25f * mm, 5), true);
    }
    append_part(body, "acc_choker", band, rigid(neck), rgba(o.color), o.roughness, 0.0f);
    if (o.buckle) {
        Mesh m;
        const float r_front = section_r(sec, 0.0f) + gap + th;
        const float bs = 0.5f * o.buckle_mm * mm, bw = 0.6f * mm;
        const Vec3 c = sec.centre + Vec3{0, 0, r_front + bw + 0.3f * mm};
        // Square ring (rounded corners) facing forward.
        std::vector<Vec3> ring;
        const auto corners = rounded_rect_profile(bs, bs, 0.35f * bs, 6);
        for (const ProfilePoint& q : corners) ring.push_back(c + Vec3{q.x, q.y, 0});
        std::reverse(ring.begin(), ring.end());
        sweep(m, ring, std::vector<Vec3>(ring.size(), Vec3{0, 0, 1}), rounded_rect_profile(bw, bw * 1.3f, bw * 0.8f, 3), true);
        // Small O-ring hanging from the square's bottom bar.
        std::vector<Vec3> o_ring;
        const float orr = 0.42f * bs;
        const Vec3 oc = c + Vec3{0, -bs - orr + bw, 0.4f * mm};
        for (int k = 0; k < 32; ++k) {
            const float a = 2 * kPi * float(k) / 32.0f;
            o_ring.push_back(oc + Vec3{std::cos(a) * orr, std::sin(a) * orr, 0});
        }
        tube(m, o_ring, Vec3{0, 0, 1}, bw * 0.75f, 8, true);
        append_part(body, "acc_choker_buckle", m, rigid(neck), rgba(o.buckle_color), 0.22f, 1.0f);
    }
    return true;
}

bool add_necklace(Body& body, const NecklaceOptions& o) {
    detail::FacePoints fp;
    if (body.model != Model::Mimic || has_prefix(body, "acc_necklace") || !detail::mimic_face_points(body, fp)) return false;
    const int neck = joint_index(body, "Neck"), chest = joint_index(body, "Chest");
    if (neck < 0 || chest < 0) return false;
    const SkinIndex skin(body);
    const float mm = fp.mm;
    const float yn = body.joints[std::size_t(neck)].world_position.y;
    const float y_back = yn + o.height_mm * mm;
    Section sec = neck_section(body, y_back, 3.0f * mm, 110.0f * mm);
    // Behind the neck the section runs out over the trapezius; the chain lies higher on the neck
    // there instead (it is cleared up onto the skin below), so cap it at the neck's side width.
    {
        const float side = std::max(section_r(sec, 0.5f * kPi), section_r(sec, -0.5f * kPi));
        for (float& r : sec.r) r = std::min(r, 1.1f * side);
    }
    const float wire = 0.5f * o.wire_mm * mm;
    constexpr int kSeg = 160;
    // Behind and beside the neck the chain lies on the neck's section; in front (|angle| < a0)
    // it hangs from the sides of the neck to its lowest point, laid onto the chest from in front.
    const float a0 = 62.0f * kPi / 180.0f, gap = wire + 0.6f * mm;
    const auto ring = [&](float a) {
        const float r = section_r(sec, a) + gap;
        return sec.centre + Vec3{std::sin(a) * r, 0, std::cos(a) * r};
    };
    const auto onto_front = [&](float x, float y, float z_min) {
        for (float z = sec.centre.z + 0.25f; z > sec.centre.z - 0.05f; z -= 0.0005f)
            if (skin.signed_distance(Vec3{x, y, z}) < gap) return Vec3{x, y, std::max(z + 0.0005f, z_min)};
        return Vec3{x, y, z_min};
    };
    std::vector<Vec3> path;
    for (int k = 0; k < kSeg; ++k) {
        const float a = -kPi + 2 * kPi * float(k) / kSeg; // 0 = front
        if (std::abs(a) >= a0) {
            path.push_back(ring(a));
            continue;
        }
        const Vec3 S = ring(std::copysign(a0, a));
        const float s = 1.0f - std::abs(a) / a0; // 0 at the side .. 1 at the front
        const float x = S.x * std::cos(0.5f * kPi * s);
        const float y = y_back - o.drop_mm * mm * std::pow(std::sin(0.5f * kPi * s), 1.4f);
        path.push_back(onto_front(x, y, S.z * (1 - s)));
    }
    // Hang straight across hollows (the sternal notch): smooth the curve, never letting it sink
    // into the skin (points only move outward when they are cleared).
    for (int pass = 0; pass < 12; ++pass) {
        std::vector<Vec3> next = path;
        for (int k = 0; k < kSeg; ++k) {
            const Vec3 pa = path[std::size_t((k + kSeg - 1) % kSeg)], pb = path[std::size_t((k + 1) % kSeg)];
            next[std::size_t(k)] = path[std::size_t(k)] * 0.5f + (pa + pb) * 0.25f;
        }
        for (int k = 0; k < kSeg; ++k) {
            Vec3 nrm;
            const float d = skin.signed_distance(next[std::size_t(k)], &nrm);
            // Pushed out level (the chain does not climb the neck): along the normal's horizontal part.
            const Vec3 h = unit_or(Vec3{nrm.x, 0, nrm.z}, Vec3{0, 0, 1});
            const float hn = std::max(0.35f, math::dot(h, nrm));
            if (d < gap && d < 0.5f) next[std::size_t(k)] = next[std::size_t(k)] + h * ((gap - d) / hn);
        }
        path = std::move(next);
    }
    Mesh m;
    // A fine chain: a twisted pair of strands reads as links at this size.
    for (int strand = 0; strand < 2; ++strand) {
        std::vector<Vec3> sp;
        for (int k = 0; k < kSeg; ++k) {
            const Vec3 p = path[std::size_t(k)];
            const Vec3 t = unit_or(path[std::size_t((k + 1) % kSeg)] - path[std::size_t((k + kSeg - 1) % kSeg)], Vec3{1, 0, 0});
            const Vec3 out = unit_or(Vec3{p.x, 0, p.z - sec.centre.z}, Vec3{0, 0, 1});
            const Vec3 b = unit_or(math::cross(t, out), Vec3{0, 1, 0});
            const float ph = float(k) * 1.7f + float(strand) * kPi;
            sp.push_back(p + (out * std::cos(ph) + b * std::sin(ph)) * (wire * 0.45f));
        }
        tube(m, sp, Vec3{0, 1, 0}, wire * 0.6f, 6, true);
    }
    const auto bind = [&](Vec3 p, std::array<std::uint8_t, 4>& j, std::array<float, 4>& w) {
        const float c = smooth(yn + 0.01f, yn - 0.03f, p.y);
        j = {std::uint8_t(neck), std::uint8_t(chest), 0, 0};
        w = {1.0f - c, c, 0, 0};
        if (w[0] <= 0) j = {std::uint8_t(chest), 0, 0, 0}, w = {1, 0, 0, 0};
        else if (w[1] <= 0) j[1] = 0, w[1] = 0;
    };
    append_part(body, "acc_necklace", m, bind, rgba(o.color), o.roughness, 1.0f);
    if (o.pendant) {
        // Chevron (V) hanging at the lowest point, laid on the chest.
        std::size_t lo = 0;
        for (std::size_t k = 0; k < path.size(); ++k)
            if (path[k].y < path[lo].y) lo = k;
        Vec3 nrm{0, 0, 1};
        (void)skin.signed_distance(path[lo], &nrm);
        nrm = unit_or(Vec3{nrm.x * 0.3f, nrm.y * 0.5f, std::max(nrm.z, 0.6f)}, Vec3{0, 0, 1});
        const float L = o.pendant_mm * mm;
        const Vec3 tip = path[lo] + Vec3{0, -L * 0.9f - 2.0f * mm, 0};
        const float ang = 32.0f * kPi / 180.0f;
        Mesh pm;
        const auto prof = rounded_rect_profile(1.1f * mm, 0.6f * mm, 0.4f * mm, 2);
        for (int s = -1; s <= 1; s += 2) {
            const Vec3 end = tip + Vec3{float(s) * std::sin(ang) * L, std::cos(ang) * L, 0};
            std::vector<Vec3> bar;
            for (int k = 0; k <= 8; ++k) {
                const float t = float(k) / 8.0f;
                bar.push_back(skin.clear(tip * (1 - t) + end * t, 1.6f * mm));
            }
            sweep(pm, bar, std::vector<Vec3>(bar.size(), nrm), prof, false, 0.75f);
        }
        // Jump ring from the chain to the V's centre top.
        std::vector<Vec3> jr;
        const Vec3 jc = path[lo] + Vec3{0, -1.6f * mm, 0};
        for (int k = 0; k < 20; ++k) {
            const float a = 2 * kPi * float(k) / 20.0f;
            jr.push_back(jc + Vec3{0, std::cos(a) * 1.6f * mm, std::sin(a) * 1.6f * mm});
        }
        tube(pm, jr, Vec3{1, 0, 0}, 0.35f * mm, 6, true);
        append_part(body, "acc_necklace_pendant", pm, rigid(chest), rgba(o.color), 0.18f, 1.0f);
    }
    return true;
}

bool add_accessories(Body& body, const Accessories& a) {
    bool any = false;
    if (a.glasses) any |= add_glasses(body, a.glasses_options);
    if (a.earring) any |= add_earring(body, a.earring_options);
    if (a.choker) any |= add_choker(body, a.choker_options);
    if (a.necklace) any |= add_necklace(body, a.necklace_options);
    return any;
}

// ---- .gbody lines --------------------------------------------------------------------------
namespace {
struct Field {
    std::string_view key;                       // "glasses.wire_mm"
    std::span<float> (*get)(Accessories&);       // the field's floats
};
template <auto M, auto F>
std::span<float> member(Accessories& a) {
    auto& v = (a.*M).*F;
    if constexpr (std::is_same_v<std::remove_reference_t<decltype(v)>, float>) return {&v, 1};
    else return {v.data(), v.size()};
}
using A = Accessories;
constexpr Field kFields[] = {
    {"glasses.lens_width_mm", member<&A::glasses_options, &GlassesOptions::lens_width_mm>},
    {"glasses.lens_height_mm", member<&A::glasses_options, &GlassesOptions::lens_height_mm>},
    {"glasses.roundness", member<&A::glasses_options, &GlassesOptions::roundness>},
    {"glasses.bridge_mm", member<&A::glasses_options, &GlassesOptions::bridge_mm>},
    {"glasses.wire_mm", member<&A::glasses_options, &GlassesOptions::wire_mm>},
    {"glasses.vertex_mm", member<&A::glasses_options, &GlassesOptions::vertex_mm>},
    {"glasses.lift_mm", member<&A::glasses_options, &GlassesOptions::lift_mm>},
    {"glasses.wrap_deg", member<&A::glasses_options, &GlassesOptions::wrap_deg>},
    {"glasses.tilt_deg", member<&A::glasses_options, &GlassesOptions::tilt_deg>},
    {"glasses.frame_color", member<&A::glasses_options, &GlassesOptions::frame_color>},
    {"glasses.frame_roughness", member<&A::glasses_options, &GlassesOptions::frame_roughness>},
    {"glasses.lens_color", member<&A::glasses_options, &GlassesOptions::lens_color>},
    {"earring.hoop_mm", member<&A::earring_options, &EarringOptions::hoop_mm>},
    {"earring.drop_mm", member<&A::earring_options, &EarringOptions::drop_mm>},
    {"earring.wire_mm", member<&A::earring_options, &EarringOptions::wire_mm>},
    {"earring.color", member<&A::earring_options, &EarringOptions::color>},
    {"earring.roughness", member<&A::earring_options, &EarringOptions::roughness>},
    {"choker.height", member<&A::choker_options, &ChokerOptions::height>},
    {"choker.width_mm", member<&A::choker_options, &ChokerOptions::width_mm>},
    {"choker.thickness_mm", member<&A::choker_options, &ChokerOptions::thickness_mm>},
    {"choker.color", member<&A::choker_options, &ChokerOptions::color>},
    {"choker.roughness", member<&A::choker_options, &ChokerOptions::roughness>},
    {"choker.buckle_mm", member<&A::choker_options, &ChokerOptions::buckle_mm>},
    {"choker.buckle_color", member<&A::choker_options, &ChokerOptions::buckle_color>},
    {"necklace.height_mm", member<&A::necklace_options, &NecklaceOptions::height_mm>},
    {"necklace.drop_mm", member<&A::necklace_options, &NecklaceOptions::drop_mm>},
    {"necklace.wire_mm", member<&A::necklace_options, &NecklaceOptions::wire_mm>},
    {"necklace.pendant_mm", member<&A::necklace_options, &NecklaceOptions::pendant_mm>},
    {"necklace.color", member<&A::necklace_options, &NecklaceOptions::color>},
    {"necklace.roughness", member<&A::necklace_options, &NecklaceOptions::roughness>},
};
std::string num(float v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.6g", double(v));
    return b;
}
} // namespace

std::string write_accessories(const Accessories& a) {
    std::string out;
    const bool on[4] = {a.glasses, a.earring, a.choker, a.necklace};
    const std::string_view names[4] = {"glasses", "earring", "choker", "necklace"};
    for (int i = 0; i < 4; ++i)
        if (on[i]) out += "accessory." + std::string(names[i]) + " 1\n";
    if (a.earring && a.earring_options.side < 0) out += "accessory.earring.side -1\n";
    if (a.choker && !a.choker_options.buckle) out += "accessory.choker.buckle 0\n";
    if (a.necklace && !a.necklace_options.pendant) out += "accessory.necklace.pendant 0\n";
    Accessories copy = a;
    Accessories def;
    for (const Field& f : kFields) {
        const std::string_view owner = f.key.substr(0, f.key.find('.'));
        const bool enabled = (owner == "glasses" && a.glasses) || (owner == "earring" && a.earring) || (owner == "choker" && a.choker) ||
                             (owner == "necklace" && a.necklace);
        if (!enabled) continue;
        const std::span<float> v = f.get(copy), d = f.get(def);
        if (std::equal(v.begin(), v.end(), d.begin())) continue;
        out += "accessory." + std::string(f.key);
        for (const float x : v) out += " " + num(x);
        out += "\n";
    }
    return out;
}

bool set_accessory(Accessories& a, std::string_view key, std::span<const float> values) {
    if (key.starts_with("accessory.")) key.remove_prefix(10);
    const auto flag = [&](bool& b) {
        if (values.size() != 1) return false;
        b = values[0] != 0.0f;
        return true;
    };
    if (key == "glasses") return flag(a.glasses);
    if (key == "earring") return flag(a.earring);
    if (key == "choker") return flag(a.choker);
    if (key == "necklace") return flag(a.necklace);
    if (key == "choker.buckle") return flag(a.choker_options.buckle);
    if (key == "necklace.pendant") return flag(a.necklace_options.pendant);
    if (key == "earring.side") {
        if (values.size() != 1) return false;
        a.earring_options.side = values[0] < 0 ? -1 : 1;
        return true;
    }
    for (const Field& f : kFields)
        if (f.key == key) {
            const std::span<float> v = f.get(a);
            if (values.size() != v.size()) return false;
            std::copy(values.begin(), values.end(), v.begin());
            return true;
        }
    return false;
}

} // namespace gamut::anatomy::mimic
