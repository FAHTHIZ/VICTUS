// SPDX-License-Identifier: Apache-2.0
// Gamut Anatomy (ADR-0600): a parametric human from one embedded template mesh.
//
// The template is Mannequin M's skinned surface with a baked Mannequin F target on the same
// topology (tools/anatomy/bake_template.py). A body is the template blended by sex, then deformed
// per vertex through its own skin weights: every influencing bone maps the vertex into its rest
// frame, widens it about that bone's cross-section centre by the girth function (frame,
// fullness, muscle and the regional bells), stretches it by the bone's length and width scales and
// maps it back through the scaled skeleton. Topology, UVs and skin weights never change, so a
// body costs one pass over ~13.5k vertices.
#include "gamut/anatomy/anatomy.hpp"
#include "face_internal.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>
#include <span>
#include <stdexcept>

namespace gamut::anatomy::embedded {
std::span<const std::uint8_t> kAnatomyTemplate();
} // namespace gamut::anatomy::embedded

namespace gamut::anatomy {
namespace {

#include "layout.inc"

using math::Quat;
using math::Vec3;

constexpr float kPi = 3.14159265358979f;
constexpr float kInf = std::numeric_limits<float>::infinity();

// ---- parameter table ------------------------------------------------------------------------

#define GAMUT_P(id, label, group) ParamInfo{#id, label, group, -1.0f, 1.0f, 0.0f, &BodyParams::id}
constexpr ParamInfo kParams[] = {
    ParamInfo{"height_cm", "Height (cm)", "Body", 120.0f, 220.0f, 175.0f, &BodyParams::height_cm},
    ParamInfo{"sex", "Female - male", "Body", 0.0f, 1.0f, 1.0f, &BodyParams::sex},
    GAMUT_P(frame, "Frame", "Body"),
    GAMUT_P(fullness, "Fullness", "Body"),
    GAMUT_P(muscle, "Muscle", "Body"),
    GAMUT_P(shoulders, "Shoulder width", "Torso"),
    GAMUT_P(chest, "Chest", "Torso"),
    GAMUT_P(bust, "Bust", "Torso"),
    GAMUT_P(waist, "Waist", "Torso"),
    GAMUT_P(belly, "Belly", "Torso"),
    GAMUT_P(hips, "Hip width", "Torso"),
    GAMUT_P(seat, "Seat", "Torso"),
    GAMUT_P(torso_depth, "Torso depth", "Torso"),
    GAMUT_P(torso_length, "Torso length", "Torso"),
    GAMUT_P(leg_length, "Leg length", "Legs"),
    GAMUT_P(thigh_length, "Thigh length", "Legs"),
    GAMUT_P(thighs, "Thighs", "Legs"),
    GAMUT_P(knees, "Knees", "Legs"),
    GAMUT_P(calves, "Calves", "Legs"),
    GAMUT_P(ankles, "Ankles", "Legs"),
    GAMUT_P(foot_length, "Foot length", "Legs"),
    GAMUT_P(foot_width, "Foot width", "Legs"),
    GAMUT_P(arm_length, "Arm length", "Arms"),
    GAMUT_P(upper_arms, "Upper arms", "Arms"),
    GAMUT_P(forearms, "Forearms", "Arms"),
    GAMUT_P(wrists, "Wrists", "Arms"),
    GAMUT_P(hand_size, "Hand size", "Arms"),
    GAMUT_P(finger_length, "Finger length", "Arms"),
    GAMUT_P(neck_length, "Neck length", "Head"),
    GAMUT_P(neck_width, "Neck width", "Head"),
    GAMUT_P(head_size, "Head size", "Head"),
    GAMUT_P(head_width, "Head width", "Head"),
    GAMUT_P(jaw, "Jaw", "Head"),
    GAMUT_P(nose_length, "Nose length", "Face"),
    GAMUT_P(nose_width, "Nose width", "Face"),
    GAMUT_P(nose_bridge, "Nose bridge", "Face"),
    GAMUT_P(brow_ridge, "Brow ridge", "Face"),
    GAMUT_P(cheekbones, "Cheekbones", "Face"),
    GAMUT_P(eye_depth, "Eye depth", "Face"),
    GAMUT_P(lip_fullness, "Lip fullness", "Face"),
    GAMUT_P(mouth_width, "Mouth width", "Face"),
    GAMUT_P(chin, "Chin", "Face"),
};
#undef GAMUT_P

BodyParams make(float height, float sex, std::initializer_list<std::pair<float BodyParams::*, float>> v) {
    BodyParams p;
    p.height_cm = height;
    p.sex = sex;
    for (const auto& [f, x] : v) p.*f = x;
    return p;
}

const Preset kPresets[] = {
    {"average_male", "Average male", make(176, 1, {})},
    {"average_female", "Average female", make(163, 0, {})},
    {"athletic_male", "Athletic male", make(183, 1, {{&BodyParams::muscle, 0.8f}, {&BodyParams::shoulders, 0.5f},
                                                     {&BodyParams::waist, -0.3f}, {&BodyParams::fullness, -0.3f},
                                                     {&BodyParams::chest, 0.4f}, {&BodyParams::neck_width, 0.3f}})},
    {"athletic_female", "Athletic female", make(170, 0, {{&BodyParams::muscle, 0.6f}, {&BodyParams::shoulders, 0.2f},
                                                         {&BodyParams::waist, -0.3f}, {&BodyParams::fullness, -0.3f},
                                                         {&BodyParams::leg_length, 0.3f}})},
    {"heavy", "Heavy", make(174, 1, {{&BodyParams::fullness, 0.9f}, {&BodyParams::belly, 0.8f}, {&BodyParams::waist, 0.6f},
                                     {&BodyParams::frame, 0.4f}, {&BodyParams::neck_width, 0.5f}, {&BodyParams::thighs, 0.4f}})},
    {"curvy", "Curvy", make(165, 0, {{&BodyParams::fullness, 0.4f}, {&BodyParams::hips, 0.6f}, {&BodyParams::seat, 0.6f},
                                     {&BodyParams::bust, 0.6f}, {&BodyParams::waist, -0.2f}, {&BodyParams::thighs, 0.4f}})},
    {"slender", "Slender", make(178, 0.5f, {{&BodyParams::fullness, -0.8f}, {&BodyParams::muscle, -0.4f},
                                            {&BodyParams::frame, -0.5f}, {&BodyParams::leg_length, 0.4f},
                                            {&BodyParams::neck_length, 0.3f}})},
    {"stocky", "Stocky", make(165, 1, {{&BodyParams::frame, 0.8f}, {&BodyParams::muscle, 0.5f}, {&BodyParams::leg_length, -0.5f},
                                       {&BodyParams::arm_length, -0.3f}, {&BodyParams::neck_length, -0.5f},
                                       {&BodyParams::hand_size, 0.4f}})},
    {"heroic", "Heroic", make(190, 1, {{&BodyParams::muscle, 1.0f}, {&BodyParams::shoulders, 0.9f}, {&BodyParams::chest, 0.7f},
                                       {&BodyParams::waist, -0.5f}, {&BodyParams::leg_length, 0.5f}, {&BodyParams::head_size, -0.4f},
                                       {&BodyParams::fullness, -0.4f}, {&BodyParams::neck_width, 0.6f}})},
    {"stylised", "Stylised (big head)", make(140, 0.5f, {{&BodyParams::head_size, 1.0f}, {&BodyParams::leg_length, -0.6f},
                                                         {&BodyParams::hand_size, 0.6f}, {&BodyParams::fullness, 0.2f},
                                                         {&BodyParams::neck_length, -0.6f}})},
};

// ---- small math -----------------------------------------------------------------------------

inline float smooth01(float t) {
    t = std::min(1.0f, std::max(0.0f, t));
    return t * t * (3 - 2 * t);
}
// 1 at the centre, 0 at distance w (smoothstep falloff).
inline float bell(float x, float c, float w) { return smooth01(1.0f - std::fabs(x - c) / w); }

int joint_index(std::string_view name) {
    for (int i = 0; i < kLayoutJoints; ++i)
        if (name == kLayout[i].name) return i;
    return -1;
}
bool starts(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }
bool is_finger(std::string_view n) {
    return starts(n, "Thumb") || starts(n, "Index") || starts(n, "Middle") || starts(n, "Ring") || starts(n, "Pinky");
}

void bone_scale(std::vector<Vec3>& s, std::string_view name, Vec3 m) {
    const int j = joint_index(name);
    if (j >= 0) s[std::size_t(j)] = s[std::size_t(j)] * m;
}
void both(std::vector<Vec3>& s, std::string_view stem, Vec3 m) {
    bone_scale(s, std::string(stem) + ".L", m);
    bone_scale(s, std::string(stem) + ".R", m);
}

// ---- the rig --------------------------------------------------------------------------------

struct Rig {
    std::vector<Vec3> scale; // per joint bone-frame scale
    std::vector<Joint> joints;
};

// Joints for `in`. `scaled` = false keeps only the sex blend (the template's rest frames).
Rig build_rig(const BodyParams& in, bool scaled) {
    const BodyParams p = clamp(in);
    Rig f;
    const float sx = p.sex, fx = 1.0f - p.sex;
    // Bone-frame scales (children translations and profile axes).
    f.scale.assign(kLayoutJoints, Vec3{1, 1, 1});
    auto& S = f.scale;
    const float F = p.frame;
    bone_scale(S, "Hips", {1 + 0.06f * F + 0.12f * p.hips, 1 + 0.05f * p.torso_length, 1 + 0.12f * p.torso_depth});
    bone_scale(S, "Spine", {1 + 0.04f * F, 1 + 0.10f * p.torso_length, 1 + 0.12f * p.torso_depth});
    bone_scale(S, "Chest", {1 + 0.07f * F, 1 + 0.10f * p.torso_length, 1 + 0.12f * p.torso_depth});
    bone_scale(S, "Neck", {1, 1 + 0.25f * p.neck_length, 1});
    bone_scale(S, "Head", Vec3{1 + 0.08f * p.head_width, 1, 1} * (1 + 0.22f * p.head_size));
    both(S, "Shoulder", {1, 1 + 0.18f * p.shoulders + 0.08f * F, 1});
    both(S, "UpperArm", {1, 1 + 0.09f * p.arm_length, 1});
    both(S, "LowerArm", {1, 1 + 0.09f * p.arm_length, 1});
    both(S, "UpperLeg", {1, (1 + 0.10f * p.leg_length) * (1 + 0.08f * p.thigh_length), 1});
    both(S, "LowerLeg", {1, (1 + 0.10f * p.leg_length) * (1 - 0.08f * p.thigh_length), 1});
    both(S, "Foot", {1 + 0.12f * p.foot_width, 1 + 0.10f * p.foot_length, 1 + 0.06f * p.foot_width});
    both(S, "Toe", {1 + 0.12f * p.foot_width, 1 + 0.10f * p.foot_length, 1 + 0.06f * p.foot_width});
    const float hand = 1 + 0.12f * p.hand_size;
    both(S, "Hand", Vec3{hand, hand, hand});
    for (int j = 0; j < kLayoutJoints; ++j)
        if (is_finger(kLayout[j].name)) S[std::size_t(j)] = S[std::size_t(j)] * Vec3{hand, hand * (1 + 0.15f * p.finger_length), hand};

    if (!scaled) S.assign(kLayoutJoints, Vec3{1, 1, 1});
    // Joints: the layout's rest rotations, translations blended by sex and scaled by the parent.
    f.joints.resize(kLayoutJoints);
    for (int j = 0; j < kLayoutJoints; ++j) {
        const LayoutJoint& L = kLayout[j];
        Joint& J = f.joints[std::size_t(j)];
        J.name = L.name;
        J.parent = L.parent;
        Vec3 t{L.t_m[0] * sx + L.t_f[0] * fx, L.t_m[1] * sx + L.t_f[1] * fx, L.t_m[2] * sx + L.t_f[2] * fx};
        if (L.parent >= 0) t = t * S[std::size_t(L.parent)];
        J.translation = t;
        J.rotation = math::normalize(Quat{L.r[0], L.r[1], L.r[2], L.r[3]});
        if (L.parent < 0) {
            J.world_position = t;
            J.world_rotation = J.rotation;
        } else {
            const Joint& P = f.joints[std::size_t(L.parent)];
            J.world_position = P.world_position + P.world_rotation.rotate(t);
            J.world_rotation = math::normalize(P.world_rotation * J.rotation);
        }
    }
    return f;
}

// Girth multiplier of bone `name` at normalised position t along it and angle th around it.
float girth(const BodyParams& p, std::string_view name, float t, float th) {
    const float F = p.frame, M = p.muscle, W = p.fullness;
    const bool torso = name == "Hips" || name == "Spine" || name == "Chest";
    const bool limb = starts(name, "UpperArm") || starts(name, "LowerArm") || starts(name, "UpperLeg") || starts(name, "LowerLeg");
    const float front = std::pow(std::max(0.0f, std::sin(th)), 2.0f);
    const float back = std::pow(std::max(0.0f, -std::sin(th)), 2.0f);
    const float side = std::cos(th) * std::cos(th);
        float g = 1 + 0.04f * F;
        if (torso) g *= 1 + 0.16f * W;
        else if (name == "Neck") g *= 1 + 0.10f * W + 0.08f * M + 0.15f * p.neck_width;
        else if (limb) g *= 1 + 0.12f * W;
        else if (name == "Head") g *= 1 + 0.03f * W;
        else g *= 1 + 0.04f * W;
        if (name == "Spine") {
            g *= 1 + (0.30f * p.belly + 0.15f * std::max(W, 0.0f)) * front * bell(t, 0.3f, 0.45f);
            g *= 1 + 0.15f * p.waist * bell(t, 0.4f, 0.4f);
        } else if (name == "Hips") {
            g *= 1 + (0.22f * p.belly + 0.1f * std::max(W, 0.0f)) * front * bell(t, 0.85f, 0.3f);
            g *= 1 + 0.08f * p.waist * bell(t, 1.0f, 0.3f);
            g *= 1 + 0.05f * p.hips * side;
            g *= 1 + 0.22f * p.seat * back * bell(t, 0.25f, 0.35f);
        } else if (name == "Chest") {
            g *= 1 + 0.06f * M * (front + side);
            g *= 1 + 0.10f * p.chest * (side + 0.5f * front) * bell(t, 0.5f, 0.4f);
            g *= 1 + (0.35f * p.bust) * front * front * bell(t, 0.45f, 0.18f);
        } else if (starts(name, "Shoulder")) {
            g *= 1 + 0.12f * M;
        } else if (starts(name, "UpperArm")) {
            g *= 1 + (0.14f * M + 0.15f * p.upper_arms) * bell(t, 0.5f, 0.32f);
        } else if (starts(name, "LowerArm")) {
            g *= 1 + (0.10f * M + 0.14f * p.forearms) * bell(t, 0.28f, 0.3f);
            g *= 1 + 0.14f * p.wrists * bell(t, 0.95f, 0.12f);
        } else if (starts(name, "Hand")) {
            g *= 1 + 0.05f * p.wrists * bell(t, 0.0f, 0.2f);
        } else if (starts(name, "UpperLeg")) {
            g *= 1 + 0.08f * M + 0.14f * p.thighs * bell(t, 0.35f, 0.35f);
            g *= 1 + 0.10f * p.knees * bell(t, 1.0f, 0.15f);
        } else if (starts(name, "LowerLeg")) {
            g *= 1 + (0.12f * M + 0.16f * p.calves) * bell(t, 0.3f, 0.22f);
            g *= 1 + 0.10f * p.knees * bell(t, 0.0f, 0.15f);
            g *= 1 + 0.15f * p.ankles * bell(t, 0.95f, 0.15f);
        } else if (name == "Head") {
            g *= 1 + 0.12f * p.jaw * bell(t, 0.15f, 0.2f) * (side + 0.3f * front);
        }    return g;
}

// ---- the template ---------------------------------------------------------------------------

struct Template {
    std::uint32_t vertices{0};
    std::vector<Vec3> pos, female; // Mannequin M rest positions; F displacement
    std::vector<std::array<float, 2>> uv;
    std::vector<std::array<std::uint8_t, 4>> joints;
    std::vector<std::array<std::uint8_t, 4>> weights;
    std::vector<std::uint32_t> indices;
    std::vector<std::uint32_t> weld; // first vertex at the same position (UV seams share normals)
    std::vector<std::uint32_t> adj_start, adj; // welded neighbours of each welded vertex (CSR)
    std::array<int, kLayoutJoints> base{}; // twist joints deform with the bone they twist
    std::array<float, kLayoutJoints> length{};
    std::size_t open_edges{0}; // boundary edges of the welded template after capping (0 = closed)
    std::size_t capped_edges{0}; // boundary edges the caps closed (the seam under the jaw)
    std::size_t cap_begin{0};    // first index of the cap triangles (they take no part in normals)
};

// Closes the template's openings (the seam where the jaw's underside meets the neck, which showed
// the background through a gap under the chin) with triangles between existing vertices, so no
// vertex, UV or weight changes. Each boundary loop is ear-clipped in its Newell plane, shortest
// diagonal first, never reusing an edge the surface already has.
void cap_openings(Template& t) {
    std::vector<std::uint64_t> d, und;
    for (std::size_t i = 0; i + 2 < t.indices.size(); i += 3)
        for (int k = 0; k < 3; ++k) {
            const std::uint64_t a = t.weld[t.indices[i + std::size_t(k)]], b = t.weld[t.indices[i + std::size_t((k + 1) % 3)]];
            d.push_back(a << 32 | b);
            und.push_back(std::min(a, b) << 32 | std::max(a, b));
        }
    std::sort(d.begin(), d.end());
    std::sort(und.begin(), und.end());
    std::vector<std::pair<std::uint32_t, std::uint32_t>> open; // a -> b without b -> a
    for (const auto x : d)
        if (!std::binary_search(d.begin(), d.end(), (x & 0xffffffffu) << 32 | x >> 32))
            open.push_back({std::uint32_t(x >> 32), std::uint32_t(x & 0xffffffffu)});
    t.capped_edges = open.size();
    t.cap_begin = t.indices.size();
    if (open.empty()) return;
    std::sort(open.begin(), open.end());
    auto next_of = [&](std::uint32_t a) -> std::int64_t {
        auto it = std::lower_bound(open.begin(), open.end(), std::pair<std::uint32_t, std::uint32_t>{a, 0});
        return it != open.end() && it->first == a ? std::int64_t(it->second) : -1;
    };
    auto has_edge = [&](std::uint64_t a, std::uint64_t b) {
        return std::binary_search(und.begin(), und.end(), std::min(a, b) << 32 | std::max(a, b));
    };
    std::vector<char> used(t.vertices, 0);
    for (const auto& [start, unused] : open) {
        (void)unused;
        if (used[start]) continue;
        // Walk the loop; the cap runs against the boundary's direction.
        std::vector<std::uint32_t> loop;
        for (std::int64_t v = start; v >= 0 && !used[std::size_t(v)]; v = next_of(std::uint32_t(v))) {
            used[std::size_t(v)] = 1;
            loop.push_back(std::uint32_t(v));
        }
        if (loop.size() < 3) continue;
        std::reverse(loop.begin(), loop.end());
        Vec3 n{0, 0, 0}, c{0, 0, 0};
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const Vec3 a = t.pos[loop[i]], b = t.pos[loop[(i + 1) % loop.size()]];
            n = n + Vec3{(a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y)};
            c = c + a;
        }
        const float nl = std::sqrt(math::dot(n, n));
        if (nl < 1e-12f) continue;
        n = n * (1.0f / nl);
        const Vec3 ax = math::normalize(std::fabs(n.x) < 0.9f ? math::cross(n, Vec3{1, 0, 0}) : math::cross(n, Vec3{0, 1, 0}));
        const Vec3 ay = math::cross(n, ax);
        std::vector<std::array<float, 2>> q(loop.size());
        for (std::size_t i = 0; i < loop.size(); ++i) q[i] = {math::dot(t.pos[loop[i]], ax), math::dot(t.pos[loop[i]], ay)};
        auto turn = [&](std::size_t o, std::size_t a, std::size_t b) {
            return (q[a][0] - q[o][0]) * (q[b][1] - q[o][1]) - (q[a][1] - q[o][1]) * (q[b][0] - q[o][0]);
        };
        std::vector<std::size_t> idx(loop.size());
        for (std::size_t i = 0; i < idx.size(); ++i) idx[i] = i;
        while (idx.size() > 3) {
            const std::size_t m = idx.size();
            std::size_t best = m;
            float best_len = kInf;
            for (std::size_t k = 0; k < m; ++k) {
                const std::size_t i0 = idx[(k + m - 1) % m], i1 = idx[k], i2 = idx[(k + 1) % m];
                if (turn(i0, i1, i2) <= 0) continue; // reflex (the Newell normal makes the loop counter-clockwise)
                if (has_edge(loop[i0], loop[i2])) continue;
                bool inside = false;
                for (const std::size_t j : idx) {
                    if (j == i0 || j == i1 || j == i2) continue;
                    if (turn(i0, i1, j) > 0 && turn(i1, i2, j) > 0 && turn(i2, i0, j) > 0) {
                        inside = true;
                        break;
                    }
                }
                if (inside) continue;
                const Vec3 e = t.pos[loop[i0]] - t.pos[loop[i2]];
                const float len = math::dot(e, e);
                if (len < best_len) best_len = len, best = k;
            }
            if (best == m) break; // degenerate loop: leave the rest open
            const std::size_t i0 = idx[(best + m - 1) % m], i1 = idx[best], i2 = idx[(best + 1) % m];
            t.indices.insert(t.indices.end(), {loop[i0], loop[i1], loop[i2]});
            und.insert(std::upper_bound(und.begin(), und.end(), std::min<std::uint64_t>(loop[i0], loop[i2]) << 32 | std::max<std::uint64_t>(loop[i0], loop[i2])),
                       std::min<std::uint64_t>(loop[i0], loop[i2]) << 32 | std::max<std::uint64_t>(loop[i0], loop[i2]));
            idx.erase(idx.begin() + std::ptrdiff_t(best));
        }
        if (idx.size() == 3) t.indices.insert(t.indices.end(), {loop[idx[0]], loop[idx[1]], loop[idx[2]]});
    }
}

template <class T> void take(std::span<const std::uint8_t>& s, T* out, std::size_t n) {
    const std::size_t bytes = n * sizeof(T);
    if (s.size() < bytes) throw std::runtime_error("anatomy template is truncated");
    std::memcpy(out, s.data(), bytes);
    s = s.subspan(bytes);
}

Template load_template() {
    std::span<const std::uint8_t> s = embedded::kAnatomyTemplate();
    Template t;
    char magic[4];
    take(s, magic, 4);
    std::uint32_t head[4];
    take(s, head, 4);
    if (std::memcmp(magic, "GANT", 4) != 0 || head[0] != 1 || head[3] != std::uint32_t(kLayoutJoints))
        throw std::runtime_error("anatomy template has the wrong format");
    const std::uint32_t nv = head[1], ni = head[2];
    t.vertices = nv;
    std::vector<float> f(std::size_t(nv) * 3);
    t.pos.resize(nv);
    t.female.resize(nv);
    take(s, f.data(), f.size());
    for (std::uint32_t v = 0; v < nv; ++v) t.pos[v] = {f[v * 3], f[v * 3 + 1], f[v * 3 + 2]};
    take(s, f.data(), f.size());
    for (std::uint32_t v = 0; v < nv; ++v) t.female[v] = {f[v * 3], f[v * 3 + 1], f[v * 3 + 2]};
    t.uv.resize(nv);
    take(s, t.uv.data(), nv);
    t.joints.resize(nv);
    take(s, t.joints.data(), nv);
    t.weights.resize(nv);
    take(s, t.weights.data(), nv);
    t.indices.resize(ni);
    take(s, t.indices.data(), ni);
    for (int j = 0; j < kLayoutJoints; ++j) {
        std::uint8_t n = 0;
        take(s, &n, 1);
        std::string name(n, '\0');
        take(s, name.data(), n);
        if (name != kLayout[j].name) throw std::runtime_error("anatomy template joint order differs from the layout");
    }
    for (const auto i : t.indices)
        if (i >= nv) throw std::runtime_error("anatomy template index out of range");
    // Seams: vertices at one position share a normal.
    std::vector<std::uint32_t> order(nv);
    for (std::uint32_t v = 0; v < nv; ++v) order[v] = v;
    auto key = [&](std::uint32_t v) {
        const Vec3 p = t.pos[v];
        return std::array<long, 3>{std::lround(p.x * 1e5f), std::lround(p.y * 1e5f), std::lround(p.z * 1e5f)};
    };
    std::sort(order.begin(), order.end(), [&](auto a, auto b) { return key(a) < key(b); });
    t.weld.resize(nv);
    for (std::size_t i = 0; i < order.size(); ++i)
        t.weld[order[i]] = (i && key(order[i]) == key(order[i - 1])) ? t.weld[order[i - 1]] : order[i];
    cap_openings(t);
    // Welded edge graph for smoothing the deformation offsets.
    {
        std::vector<std::uint64_t> e;
        e.reserve(t.indices.size() * 2);
        for (std::size_t i = 0; i + 2 < t.indices.size(); i += 3)
            for (int k = 0; k < 3; ++k) {
                const std::uint64_t a = t.weld[t.indices[i + std::size_t(k)]], b = t.weld[t.indices[i + std::size_t((k + 1) % 3)]];
                if (a == b) continue;
                e.push_back(a << 32 | b);
                e.push_back(b << 32 | a);
            }
        std::sort(e.begin(), e.end());
        e.erase(std::unique(e.begin(), e.end()), e.end());
        t.adj_start.assign(nv + 1, 0);
        for (const auto x : e) ++t.adj_start[std::size_t(x >> 32) + 1];
        for (std::uint32_t v = 0; v < nv; ++v) t.adj_start[v + 1] += t.adj_start[v];
        t.adj.resize(e.size());
        for (std::size_t i = 0; i < e.size(); ++i) t.adj[i] = std::uint32_t(e[i] & 0xffffffffu);
        // Directed edges without a reverse are the template's openings.
        std::vector<std::uint64_t> d;
        d.reserve(t.indices.size());
        for (std::size_t i = 0; i + 2 < t.indices.size(); i += 3)
            for (int k = 0; k < 3; ++k)
                d.push_back(std::uint64_t(t.weld[t.indices[i + std::size_t(k)]]) << 32 | t.weld[t.indices[i + std::size_t((k + 1) % 3)]]);
        std::sort(d.begin(), d.end());
        for (const auto x : d)
            if (!std::binary_search(d.begin(), d.end(), (x & 0xffffffffu) << 32 | x >> 32)) ++t.open_edges;
    }
    // Bones: twist joints map to their bone; length = the farthest child along +Y.
    for (int j = 0; j < kLayoutJoints; ++j) {
        const std::string_view n = kLayout[j].name;
        t.base[std::size_t(j)] = j;
        const auto tw = n.find("Twist");
        if (tw != std::string_view::npos) {
            const int b = joint_index(std::string(n.substr(0, tw)) + std::string(n.substr(tw + 5)));
            if (b >= 0) t.base[std::size_t(j)] = b;
        }
        float len = 0;
        for (int c = 0; c < kLayoutJoints; ++c)
            if (kLayout[c].parent == j && std::string_view(kLayout[c].name).find("Twist") == std::string_view::npos)
                len = std::max(len, kLayout[c].t_m[1]);
        t.length[std::size_t(j)] = len;
    }
    for (int j = 0; j < kLayoutJoints; ++j)
        if (t.length[std::size_t(j)] <= 1e-4f) {
            const std::string_view n = kLayout[j].name;
            t.length[std::size_t(j)] = n == "Head" ? 0.22f : starts(n, "Hand") ? 0.09f : starts(n, "Foot") ? 0.14f : 0.03f;
        }
    return t;
}

const Template& tmpl() {
    static const Template t = load_template();
    return t;
}

} // namespace

namespace detail {

// The face plate spans the top 95% of the head shell; its fields fade out towards the sides
// (by the direction from the head centre) and just under the chin.
constexpr float kFaceChin = 0.05f, kFaceSpan = 0.95f;

namespace {
BodyFace face_from(const std::vector<Vec3>& positions, std::uint32_t crown_v, std::uint32_t chin_v) {
    const Vec3 crown = positions[crown_v], chin = positions[chin_v];
    const float head = crown.y - chin.y;
    BodyFace b;
    b.h = head * kFaceSpan;
    b.chin_y = chin.y + head * kFaceChin;
    b.centre = Vec3{crown.x, b.chin_y + 0.5f * b.h, crown.z};
    return b;
}
} // namespace

BodyFace body_face(const std::vector<Vec3>& positions) {
    const FaceFrame& f = face_frame();
    return face_from(positions, f.crown, f.chin);
}

const FaceFrame& face_frame() {
    static const FaceFrame frame = [] {
        const Template& T = tmpl();
        FaceFrame f;
        const int head = joint_index("Head"), jaw = joint_index("Jaw");
        std::vector<char> in_head(T.vertices, 0);
        float top = -kInf;
        for (std::uint32_t v = 0; v < T.vertices; ++v) {
            int best = 0;
            for (int k = 1; k < 4; ++k)
                if (T.weights[v][std::size_t(k)] > T.weights[v][std::size_t(best)]) best = k;
            const int j = T.joints[v][std::size_t(best)];
            in_head[v] = j == head || j == jaw;
            if (in_head[v] && T.pos[v].y > top) {
                top = T.pos[v].y;
                f.crown = v;
            }
        }
        const Vec3 crown = T.pos[f.crown];
        float low = kInf;
        for (std::uint32_t v = 0; v < T.vertices; ++v)
            if (in_head[v] && T.pos[v].z > crown.z + 0.06f && std::fabs(T.pos[v].x) < 0.05f && T.pos[v].y < low) {
                low = T.pos[v].y;
                f.chin = v;
            }
        const BodyFace b = face_from(T.pos, f.crown, f.chin);
        for (std::uint32_t v = 0; v < T.vertices; ++v) {
            const Vec3 q = T.pos[v];
            const float u = q.x / b.h, vv = (q.y - b.chin_y) / b.h;
            if (vv < -0.03f || vv > 1.1f) continue;
            Vec3 d = q - b.centre;
            const float l = std::sqrt(math::dot(d, d));
            if (l > 0.9f * b.h || l < 1e-6f) continue;
            const float front = std::clamp((d.z / l - 0.1f) / 0.4f, 0.0f, 1.0f);
            const float neck = std::clamp((vv + 0.02f) / 0.05f, 0.0f, 1.0f);
            const float m = front * neck;
            if (m > 0) f.verts.push_back({v, u, vv, m});
        }
        return f;
    }();
    return frame;
}

const std::vector<std::uint32_t>& weld_map() { return tmpl().weld; }
std::size_t normal_index_count() { return tmpl().cap_begin; }

void build_normals(const std::vector<Vec3>& positions, const std::vector<std::uint32_t>& indices, std::vector<Vec3>& normals) {
    const auto& weld = tmpl().weld;
    const std::size_t nv = positions.size();
    std::vector<Vec3> acc(nv, Vec3{0, 0, 0});
    // The caps over the template's openings sit under the jaw; leaving them out keeps the jaw's
    // own shading on its rim.
    const std::size_t end = std::min(indices.size(), tmpl().cap_begin);
    for (std::size_t i = 0; i + 2 < end; i += 3) {
        const std::uint32_t a = indices[i], b = indices[i + 1], c = indices[i + 2];
        const Vec3 n = math::cross(positions[b] - positions[a], positions[c] - positions[a]);
        acc[weld[a]] = acc[weld[a]] + n;
        acc[weld[b]] = acc[weld[b]] + n;
        acc[weld[c]] = acc[weld[c]] + n;
    }
    normals.resize(nv);
    for (std::size_t v = 0; v < nv; ++v) {
        const Vec3 n = acc[weld[v]];
        const float l = std::sqrt(math::dot(n, n));
        normals[v] = l > 1e-12f ? n * (1.0f / l) : Vec3{0, 1, 0};
    }
}

} // namespace detail

std::span<const ParamInfo> parameters() noexcept { return kParams; }

const ParamInfo* find_parameter(std::string_view id) noexcept {
    for (const ParamInfo& p : kParams)
        if (p.id == id) return &p;
    return nullptr;
}

BodyParams clamp(const BodyParams& in) noexcept {
    BodyParams p = in;
    for (const ParamInfo& i : kParams) {
        float& v = p.*(i.field);
        v = std::isfinite(v) ? std::clamp(v, i.min, i.max) : i.neutral;
    }
    return p;
}

std::span<const Preset> presets() noexcept { return kPresets; }

const Preset* find_preset(std::string_view id) noexcept {
    for (const Preset& p : kPresets)
        if (p.id == id) return &p;
    return nullptr;
}

std::string write_params(const BodyParams& p) {
    std::string out = "# Gamut Anatomy body (ADR-0600)\n";
    char buf[96];
    for (const ParamInfo& i : kParams) {
        std::snprintf(buf, sizeof buf, "%.*s %.4g\n", int(i.id.size()), i.id.data(), double(p.*(i.field)));
        out += buf;
    }
    return out;
}

ParseResult parse_params(std::string_view text) {
    ParseResult r;
    std::size_t line_no = 0;
    while (!text.empty()) {
        const std::size_t nl = text.find('\n');
        std::string_view line = text.substr(0, nl);
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        ++line_no;
        if (const std::size_t hash = line.find('#'); hash != std::string_view::npos) line = line.substr(0, hash);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
        while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r')) line.remove_suffix(1);
        if (line.empty()) continue;
        const std::size_t sp = line.find_first_of(" \t");
        const std::string_view id = line.substr(0, sp);
        if (id == "preset" && sp != std::string_view::npos) {
            std::string_view v = line.substr(sp + 1);
            while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.remove_prefix(1);
            if (const Preset* pr = find_preset(v)) r.params = pr->params;
            else r.warnings.push_back("line " + std::to_string(line_no) + ": unknown preset '" + std::string(v) + "'");
            continue;
        }
        const ParamInfo* info = find_parameter(id);
        if (!info || sp == std::string_view::npos) {
            r.warnings.push_back("line " + std::to_string(line_no) + ": unknown parameter '" + std::string(id) + "'");
            continue;
        }
        const std::string value(line.substr(sp + 1));
        char* end = nullptr;
        const float v = std::strtof(value.c_str(), &end);
        if (end == value.c_str()) {
            r.warnings.push_back("line " + std::to_string(line_no) + ": '" + std::string(id) + "' needs a number");
            continue;
        }
        if (v < info->min || v > info->max)
            r.warnings.push_back("line " + std::to_string(line_no) + ": '" + std::string(id) + "' clamped to its range");
        r.params.*(info->field) = std::clamp(v, info->min, info->max);
    }
    return r;
}

// The mannequins' sockets (local to their joint) for the M and F layouts.
struct SocketSpec {
    const char* name;
    const char* parent;
    float t_m[3], t_f[3];
    float r_m[4], r_f[4];
};
constexpr SocketSpec kSocketSpecs[] = {
    {"Socket.Root", nullptr, {0, 0, 0}, {0, 0, 0}, {0, 0, 0, 1}, {0, 0, 0, 1}},
    {"Socket.Head", "Head", {0, 0.141171f, 0.005862f}, {0, 0.133490f, 0.006919f}, {0.020750f, 0, 0, 0.999785f}, {0.025889f, 0, 0, 0.999665f}},
    {"Socket.Face", "Head", {0, 0.034874f, 0.106517f}, {0, 0.029930f, 0.098456f}, {0.020750f, 0, 0, 0.999785f}, {0.025889f, 0, 0, 0.999665f}},
    {"Socket.Back", "Chest", {0, 0.071664f, -0.075951f}, {0, 0.083055f, -0.066956f}, {-0.058168f, 0, 0, 0.998307f}, {0.022205f, 0, 0, 0.999753f}},
    {"Socket.Hand.L", "Hand.L", {-0.019151f, 0.087266f, -0.016070f}, {-0.019151f, 0.072727f, -0.016070f}, {0, -0.906308f, 0, 0.422618f}, {0, -0.906308f, 0, 0.422618f}},
    {"Socket.Hand.R", "Hand.R", {0.019151f, 0.087266f, -0.016070f}, {0.019151f, 0.072727f, -0.016070f}, {0, 0.906308f, 0, 0.422618f}, {0, 0.906308f, 0, 0.422618f}},
    {"Socket.Hip.L", "Hips", {0.179503f, -0.018789f, -0.006855f}, {0.187866f, -0.016907f, -0.010684f}, {0.174019f, 0, 0, 0.984742f}, {0.278055f, 0, 0, 0.960565f}},
    {"Socket.Hip.R", "Hips", {-0.179503f, -0.018789f, -0.006855f}, {-0.187866f, -0.016907f, -0.010684f}, {0.174019f, 0, 0, 0.984742f}, {0.278055f, 0, 0, 0.960565f}},
};

// Local scale of joint j in `rig` relative to `rest`: the ratio of its child bone lengths.
float local_scale(const Rig& rest, const Rig& rig, int j) {
    for (std::size_t c = 0; c < rig.joints.size(); ++c)
        if (rig.joints[c].parent == j) {
            const float a = std::sqrt(math::dot(rest.joints[c].translation, rest.joints[c].translation));
            const float b = std::sqrt(math::dot(rig.joints[c].translation, rig.joints[c].translation));
            if (a > 1e-6f) return b / a;
        }
    return 1.0f;
}

std::vector<Joint> skeleton(const BodyParams& params) { return build_rig(params, true).joints; }

std::uint32_t template_vertex_count() { return tmpl().vertices; }

Body generate(const BodyParams& params, const GenerateOptions& options) {
    const auto t0 = std::chrono::steady_clock::now();
    const Template& T = tmpl();
    const BodyParams p = clamp(params);
    const Rig rest = build_rig(p, false), rig = build_rig(p, true);
    const float fx = 1.0f - p.sex;
    const std::size_t nv = T.vertices;
    Body body;

    // Per bone: rest frame, cross-section centre curve (bins along the bone).
    constexpr int kBins = 10;
    struct Frame {
        Quat inv;
        Vec3 o, o2;
        Quat r2;
        Vec3 s;
        float len;
        std::array<float, kBins> cx{}, cz{}, cw{};
    };
    std::vector<Frame> fr(kLayoutJoints);
    for (int j = 0; j < kLayoutJoints; ++j) {
        Frame& f = fr[std::size_t(j)];
        f.inv = rest.joints[std::size_t(j)].world_rotation.conjugate();
        f.o = rest.joints[std::size_t(j)].world_position;
        f.o2 = rig.joints[std::size_t(j)].world_position;
        f.r2 = rig.joints[std::size_t(j)].world_rotation;
        f.s = rig.scale[std::size_t(j)];
        f.len = T.length[std::size_t(j)];
    }
    std::vector<Vec3> base(nv);
    for (std::size_t v = 0; v < nv; ++v) base[v] = T.pos[v] + T.female[v] * fx;
    auto bin_of = [&](float tt) { return std::clamp(int(std::floor((tt + 0.2f) / 1.4f * float(kBins))), 0, kBins - 1); };
    for (std::size_t v = 0; v < nv; ++v)
        for (int k = 0; k < 4; ++k) {
            if (T.weights[v][std::size_t(k)] < 128) continue;
            Frame& f = fr[std::size_t(T.base[T.joints[v][std::size_t(k)]])];
            const Vec3 q = f.inv.rotate(base[v] - f.o);
            const int b = bin_of(q.y / f.len);
            f.cx[std::size_t(b)] += q.x;
            f.cz[std::size_t(b)] += q.z;
            f.cw[std::size_t(b)] += 1;
        }
    for (Frame& f : fr) {
        // Empty bins borrow from the nearest filled one; then a light smoothing.
        std::array<float, kBins> x{}, z{};
        for (int b = 0; b < kBins; ++b) {
            int best = -1;
            for (int d = 0; d < kBins && best < 0; ++d) {
                if (b - d >= 0 && f.cw[std::size_t(b - d)] > 0) best = b - d;
                else if (b + d < kBins && f.cw[std::size_t(b) + std::size_t(d)] > 0) best = b + d;
            }
            if (best >= 0) {
                x[std::size_t(b)] = f.cx[std::size_t(best)] / f.cw[std::size_t(best)];
                z[std::size_t(b)] = f.cz[std::size_t(best)] / f.cw[std::size_t(best)];
            }
        }
        for (int b = 0; b < kBins; ++b) {
            const int a = std::max(0, b - 1), c = std::min(kBins - 1, b + 1);
            f.cx[std::size_t(b)] = 0.25f * x[std::size_t(a)] + 0.5f * x[std::size_t(b)] + 0.25f * x[std::size_t(c)];
            f.cz[std::size_t(b)] = 0.25f * z[std::size_t(a)] + 0.5f * z[std::size_t(b)] + 0.25f * z[std::size_t(c)];
        }
    }
    std::array<std::string_view, kLayoutJoints> names{};
    for (int j = 0; j < kLayoutJoints; ++j) names[std::size_t(j)] = kLayout[j].name;

    // Deform through the skin weights.
    body.positions.resize(nv);
    body.skin_joints.resize(T.joints.size());
    for (std::size_t v = 0; v < T.joints.size(); ++v)
        for (std::size_t k = 0; k < 4; ++k) body.skin_joints[v][k] = T.joints[v][k];
    body.skin_weights.resize(nv);
    for (std::size_t v = 0; v < nv; ++v) {
        Vec3 acc{0, 0, 0};
        float wsum = 0;
        for (int k = 0; k < 4; ++k) {
            const float w = float(T.weights[v][std::size_t(k)]) * (1.0f / 255.0f);
            body.skin_weights[v][std::size_t(k)] = w;
            if (w <= 0) continue;
            const int j = T.base[T.joints[v][std::size_t(k)]];
            const Frame& f = fr[std::size_t(j)];
            const Vec3 q = f.inv.rotate(base[v] - f.o);
            const float tt = q.y / f.len;
            const float u = std::clamp((tt + 0.2f) / 1.4f * float(kBins) - 0.5f, 0.0f, float(kBins - 1));
            const int b0 = std::min(int(u), kBins - 2);
            const float fb = u - float(b0);
            const float cx = f.cx[std::size_t(b0)] + (f.cx[std::size_t(b0) + 1] - f.cx[std::size_t(b0)]) * fb;
            const float cz = f.cz[std::size_t(b0)] + (f.cz[std::size_t(b0) + 1] - f.cz[std::size_t(b0)]) * fb;
            const float dx = q.x - cx, dz = q.z - cz;
            const float g = girth(p, names[std::size_t(j)], std::clamp(tt, -0.2f, 1.2f), std::atan2(dz, dx));
            const Vec3 q2{(cx + dx * g) * f.s.x, q.y * f.s.y, (cz + dz * g) * f.s.z};
            acc = acc + (f.o2 + f.r2.rotate(q2)) * w;
            wsum += w;
        }
        body.positions[v] = wsum > 0 ? acc * (1.0f / wsum) : base[v];
        float s = 0;
        for (const float w : body.skin_weights[v]) s += w;
        for (float& w : body.skin_weights[v]) w = s > 0 ? w / s : 0.25f;
    }
    // Neighbouring bones apply slightly different girths where their weights meet; smoothing the
    // offset field (not the positions) removes those steps and keeps the template's detail.
    {
        std::vector<Vec3> d(nv), tmp(nv);
        for (std::size_t v = 0; v < nv; ++v) d[v] = body.positions[v] - base[v];
        for (int it = 0; it < std::max(0, options.offset_smoothing); ++it) {
            for (std::size_t v = 0; v < nv; ++v) {
                if (T.weld[v] != v) continue;
                const std::uint32_t a = T.adj_start[v], b = T.adj_start[v + 1];
                if (a == b) {
                    tmp[v] = d[v];
                    continue;
                }
                Vec3 m{0, 0, 0};
                for (std::uint32_t k = a; k < b; ++k) m = m + d[T.adj[k]];
                tmp[v] = d[v] * 0.5f + m * (0.5f / float(b - a));
            }
            for (std::size_t v = 0; v < nv; ++v) d[v] = tmp[T.weld[v]];
        }
        for (std::size_t v = 0; v < nv; ++v) body.positions[v] = base[T.weld[v]] + d[v];
    }
    body.indices = T.indices;
    body.uvs = T.uv;

    // Stand on Y = 0 at the requested height.
    float ymin = kInf, ymax = -kInf;
    for (const Vec3& q : body.positions) {
        ymin = std::min(ymin, q.y);
        ymax = std::max(ymax, q.y);
    }
    const float target = p.height_cm * 0.01f;
    const float s = ymax > ymin ? target / (ymax - ymin) : 1.0f;
    for (Vec3& q : body.positions) q = Vec3{q.x * s, (q.y - ymin) * s, q.z * s};
    body.joints = rig.joints;
    for (Joint& j : body.joints) {
        j.translation = j.translation * s;
        if (j.parent < 0) j.translation.y -= ymin * s;
        j.world_position = Vec3{j.world_position.x * s, (j.world_position.y - ymin) * s, j.world_position.z * s};
    }

    // Sculpted face features, then area-weighted normals shared across UV seams.
    detail::sculpt_face(body.positions, p);
    detail::build_normals(body.positions, body.indices, body.normals);
    // Sockets: the mannequins' offsets, sex-blended and scaled with their joint.
    const float sx = std::clamp(p.sex, 0.0f, 1.0f);
    for (const SocketSpec& spec : kSocketSpecs) {
        Socket sock;
        sock.name = spec.name;
        float k = s;
        if (spec.parent) {
            for (std::size_t j = 0; j < body.joints.size(); ++j)
                if (body.joints[j].name == spec.parent) sock.parent = int(j);
            if (sock.parent >= 0) k *= local_scale(rest, rig, sock.parent);
        }
        const auto mix = [&](const float* m, const float* f, int i) { return f[i] + (m[i] - f[i]) * sx; };
        sock.translation = Vec3{mix(spec.t_m, spec.t_f, 0), mix(spec.t_m, spec.t_f, 1), mix(spec.t_m, spec.t_f, 2)} * k;
        math::Quat q{mix(spec.r_m, spec.r_f, 0), mix(spec.r_m, spec.r_f, 1), mix(spec.r_m, spec.r_f, 2), mix(spec.r_m, spec.r_f, 3)};
        const float ql = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        sock.rotation = math::Quat{q.x / ql, q.y / ql, q.z / ql, q.w / ql};
        body.sockets.push_back(std::move(sock));
    }
    body.height_m = target;
    body.params = p;
    body.stats.vertices = std::uint32_t(nv);
    body.stats.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return body;
}

std::vector<std::string> validate(const Body& body) {
    std::vector<std::string> issues;
    const std::size_t nv = body.positions.size();
    if (nv == 0 || body.indices.empty()) {
        issues.emplace_back("the body has no surface");
        return issues;
    }
    if (body.normals.size() != nv || body.skin_joints.size() != nv || body.skin_weights.size() != nv)
        issues.emplace_back("vertex streams differ in length");
    if (body.indices.size() % 3) issues.emplace_back("index count is not a multiple of 3");
    std::size_t bad = 0;
    for (std::size_t v = 0; v < nv; ++v) {
        const Vec3 p = body.positions[v];
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) ++bad;
    }
    if (bad) issues.push_back(std::to_string(bad) + " vertices are not finite");
    std::size_t badw = 0;
    for (std::size_t v = 0; v < body.skin_weights.size(); ++v) {
        const auto& w = body.skin_weights[v];
        float sum = 0;
        for (const float x : w) sum += x;
        if (std::fabs(sum - 1.0f) > 1e-3f) ++badw;
        for (const auto j : body.skin_joints[v])
            if (j >= body.joints.size()) ++badw;
    }
    if (badw) issues.push_back(std::to_string(badw) + " vertices have invalid skin weights");
    for (const std::uint32_t i : body.indices)
        if (i >= nv) {
            issues.emplace_back("an index is out of range");
            break;
        }
    // Edge use on the welded surface (UV seams split vertices but not the surface): a closed
    // 2-manifold uses each directed edge once and its reverse once.
    const bool templ = nv == tmpl().vertices && body.indices == tmpl().indices;
    std::vector<std::uint32_t> order(nv), weld(nv);
    for (std::uint32_t v = 0; v < nv; ++v) order[v] = v;
    // Subdivided bodies (ADR-0791) have edges shorter than the 10 um weld grid; their seam copies
    // coincide exactly, so they weld by exact position.
    const float grid = body.subdivision ? 1e9f : 1e5f;
    auto key = [&](std::uint32_t v) {
        const Vec3 p = body.positions[v];
        return std::array<long, 3>{std::lround(double(p.x) * grid), std::lround(double(p.y) * grid), std::lround(double(p.z) * grid)};
    };
    std::sort(order.begin(), order.end(), [&](auto a, auto b) { return key(a) < key(b); });
    for (std::size_t i = 0; i < order.size(); ++i)
        weld[order[i]] = (i && key(order[i]) == key(order[i - 1])) ? weld[order[i - 1]] : order[i];
    if (templ) weld = tmpl().weld;
    std::vector<std::uint64_t> edges;
    edges.reserve(body.indices.size());
    // Double-sided parts (lash ribbons, ADR-0614) are open sheets by design: not part of the
    // closed surface.
    std::vector<char> sheet(body.indices.size() / 3, 0);
    for (const BodyPart& p : body.parts)
        if (p.double_sided || p.open)
            for (std::size_t t = p.first_index / 3; t < (std::size_t(p.first_index) + p.index_count) / 3 && t < sheet.size(); ++t) sheet[t] = 1;
    for (std::size_t t = 0; t + 2 < body.indices.size(); t += 3)
        for (int e = 0; e < 3 && !sheet[t / 3]; ++e) {
            const std::uint64_t a = weld[body.indices[t + std::size_t(e)]], b = weld[body.indices[t + std::size_t((e + 1) % 3)]];
            edges.push_back(a << 32 | b);
        }
    std::sort(edges.begin(), edges.end());
    std::size_t dup = 0, open = 0;
    for (std::size_t i = 0; i < edges.size(); ++i) {
        if (i && edges[i] == edges[i - 1]) ++dup;
        const std::uint64_t rev = (edges[i] & 0xffffffffu) << 32 | edges[i] >> 32;
        if (!std::binary_search(edges.begin(), edges.end(), rev)) ++open;
    }
    // The template is closed once its openings are capped (see cap_openings); allow only what the
    // caps could not close.
    const std::size_t allowed = templ ? tmpl().open_edges : 0;
    if (open > allowed) issues.push_back(std::to_string(open) + " boundary edges (the surface has new openings)");
    if (dup) issues.push_back(std::to_string(dup) + " repeated directed edges (non-manifold)");
    return issues;
}

} // namespace gamut::anatomy
