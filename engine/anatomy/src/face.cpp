// SPDX-License-Identifier: Apache-2.0
// Gamut Anatomy face (ADR-0606): sculpted features and ARKit-named expression shapes.
//
// Everything is a smooth field over face coordinates (u across, v up, both in face heights; see
// face_internal.hpp), so it fits every body, keeps UV seams closed (twins share u, v and
// position) and costs one pass over the ~2k head-front vertices. Features move vertices along
// the direction from the head centre; expressions are offsets in body space.
#include "gamut/anatomy/anatomy.hpp"
#include "face_internal.hpp"
#include "gamut/core/jobs.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#include <emmintrin.h>
#define GAMUT_ANATOMY_SSE2 1
#elif defined(__ARM_NEON) || defined(_M_ARM64)
#include <arm_neon.h>
#define GAMUT_ANATOMY_NEON 1
#endif
#ifndef GAMUT_ANATOMY_SSE2
#define GAMUT_ANATOMY_SSE2 0
#endif
#ifndef GAMUT_ANATOMY_NEON
#define GAMUT_ANATOMY_NEON 0
#endif

namespace gamut::anatomy {

using math::Vec3;

namespace {

inline float gauss(float u, float v, float cu, float cv, float su, float sv) {
    const float a = (u - cu) / su, b = (v - cv) / sv;
    return std::exp(-0.5f * (a * a + b * b));
}
inline float smoothstep(float e0, float e1, float x) {
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Slider -> multiplier on a feature's base strength.
inline float k(float slider, float range) { return 1.0f + range * slider; }

struct Feature {
    float mouth_width, nose_tip_v;
};
Feature feature_layout(const BodyParams& p) {
    return {k(p.mouth_width, 0.25f), 0.32f - 0.04f * p.nose_length};
}

// Height of the feature field (in face heights) at (u, v): positive raises the surface.
float feature_height(const BodyParams& p, float u, float v) {
    const float au = std::fabs(u);
    const Feature f = feature_layout(p);
    float d = 0;
    d += -0.044f * k(p.eye_depth, 0.6f) * gauss(au, v, 0.16f, 0.50f, 0.075f, 0.05f);  // eye sockets
    d += 0.018f * k(p.brow_ridge, 0.8f) * gauss(au, v, 0.15f, 0.605f, 0.11f, 0.03f); // brow ridge
    // Nose: a dorsum rising from the bridge to the tip, with the wings (alae) beside the tip.
    const float tip = f.nose_tip_v;
    const float t = std::clamp((0.56f - v) / (0.56f - tip), 0.0f, 1.0f);
    const float nw = k(p.nose_width, 0.35f);
    const float w = (0.028f + 0.022f * t) * nw;
    float amp = 0.010f * k(p.nose_bridge, 0.8f) + 0.066f * std::pow(t, 1.8f) * k(p.nose_bridge, 0.3f);
    if (v < tip) amp *= std::exp(-0.5f * ((v - tip) / 0.022f) * ((v - tip) / 0.022f));
    if (v > 0.56f) amp *= std::exp(-0.5f * ((v - 0.56f) / 0.03f) * ((v - 0.56f) / 0.03f));
    d += amp * std::exp(-0.5f * (u / w) * (u / w));
    d += 0.022f * gauss(au, v, 0.062f * nw, tip - 0.01f, 0.03f, 0.025f);
    d += 0.016f * k(p.cheekbones, 0.8f) * gauss(au, v, 0.26f, 0.42f, 0.085f, 0.055f);
    // Mouth: a forward muzzle, both lips, the lip line, its corners and the groove under the lip.
    const float mw = f.mouth_width, lips = k(p.lip_fullness, 0.7f);
    d += 0.040f * gauss(au, v, 0, 0.17f, 0.17f, 0.09f);
    d += 0.020f * lips * gauss(au, v, 0, 0.215f, 0.10f * mw, 0.024f);
    d += 0.022f * lips * gauss(au, v, 0, 0.163f, 0.085f * mw, 0.022f);
    d += -0.014f * gauss(au, v, 0, 0.19f, 0.115f * mw, 0.009f);
    d += -0.010f * gauss(au, v, 0.12f * mw, 0.19f, 0.02f, 0.02f);
    d += -0.009f * gauss(au, v, 0, 0.118f, 0.07f, 0.014f);
    d += 0.034f * k(p.chin, 0.8f) * gauss(au, v, 0, 0.05f, 0.08f, 0.04f);
    d += -0.010f * gauss(au, v, 0.40f, 0.56f, 0.06f, 0.07f); // temples
    return d;
}

// ---- expressions ----------------------------------------------------------------------------

constexpr std::array<std::string_view, 52> kNames = {
    "browDownLeft",      "browDownRight",      "browInnerUp",      "browOuterUpLeft",   "browOuterUpRight",
    "cheekPuff",         "cheekSquintLeft",    "cheekSquintRight", "eyeBlinkLeft",      "eyeBlinkRight",
    "eyeSquintLeft",     "eyeSquintRight",     "eyeWideLeft",      "eyeWideRight",      "jawForward",
    "jawLeft",           "jawOpen",            "jawRight",         "mouthClose",        "mouthDimpleLeft",
    "mouthDimpleRight",  "mouthFrownLeft",     "mouthFrownRight",  "mouthFunnel",       "mouthLeft",
    "mouthLowerDownLeft", "mouthLowerDownRight", "mouthPressLeft",  "mouthPressRight",   "mouthPucker",
    "mouthRight",        "mouthRollLower",     "mouthRollUpper",   "mouthShrugLower",   "mouthShrugUpper",
    "mouthSmileLeft",    "mouthSmileRight",    "mouthStretchLeft", "mouthStretchRight", "mouthUpperUpLeft",
    "mouthUpperUpRight", "noseSneerLeft",      "noseSneerRight",
    // ADR-0617: appended so the first 43 keep their indices. The mannequin has no eyeballs or
    // tongue, so its versions of these are empty.
    "eyeLookDownLeft",   "eyeLookInLeft",      "eyeLookOutLeft",   "eyeLookUpLeft",     "eyeLookDownRight",
    "eyeLookInRight",    "eyeLookOutRight",    "eyeLookUpRight",   "tongueOut",
};

struct Point {
    float u, v, au, mask;
    Vec3 p, radial; // rest position, unit direction from the head centre
};

struct Rig {
    detail::BodyFace face;
    float mw;
    Vec3 pivot; // jaw hinge
};

// Lower face that moves with the jaw (lower lip, chin, under the chin).
float jaw_weight(const Point& q) {
    return (1.0f - smoothstep(0.165f, 0.205f, q.v)) * (1.0f - smoothstep(0.30f, 0.45f, q.au));
}
float upper_lip(const Rig& r, const Point& q) { return gauss(q.au, q.v, 0, 0.215f, 0.11f * r.mw, 0.028f); }
float lower_lip(const Rig& r, const Point& q) { return gauss(q.au, q.v, 0, 0.163f, 0.10f * r.mw, 0.026f); }
float lips(const Rig& r, const Point& q) { return std::max(upper_lip(r, q), lower_lip(r, q)); }
// side = +1 for the character's left (+X), -1 for the right.
float corner(const Rig& r, const Point& q, float side) {
    return gauss(q.u * side, q.v, 0.115f * r.mw, 0.19f, 0.04f, 0.035f);
}
float half(const Point& q, float side) { return smoothstep(-0.06f, 0.06f, q.u * side); }

Vec3 jaw_open(const Rig& r, const Point& q) {
    const float w = jaw_weight(q);
    if (w <= 0) return {0, 0, 0};
    constexpr float kAngle = 0.24f;
    const Vec3 d = q.p - r.pivot;
    const float c = std::cos(kAngle), s = std::sin(kAngle);
    const Vec3 rot{d.x, d.y * c - d.z * s, d.y * s + d.z * c};
    return (rot - d) * w;
}

// Offset of `q` for shape `i` (metres).
Vec3 shape(int i, const Rig& r, const Point& q) {
    const float h = r.face.h;
    const auto V = [h](float x, float y, float z) { return Vec3{x * h, y * h, z * h}; };
    const float L = 1.0f, R = -1.0f;
    const std::string_view n = kNames[std::size_t(i)];
    const float side = n.ends_with("Left") ? L : R;
    if (n.starts_with("browDown")) {
        const float g = gauss(q.u * side, q.v, 0.13f, 0.61f, 0.10f, 0.05f);
        return V(-0.010f * side, -0.022f, 0.004f) * g;
    }
    if (n == "browInnerUp") return V(0, 0.026f, 0) * gauss(q.au, q.v, 0.06f, 0.61f, 0.06f, 0.05f);
    if (n.starts_with("browOuterUp")) return V(0, 0.024f, 0) * gauss(q.u * side, q.v, 0.21f, 0.61f, 0.07f, 0.05f);
    if (n == "cheekPuff") return q.radial * (0.035f * h * gauss(q.au, q.v, 0.20f, 0.24f, 0.10f, 0.09f));
    if (n.starts_with("cheekSquint")) return V(0, 0.018f, 0.004f) * gauss(q.u * side, q.v, 0.22f, 0.38f, 0.08f, 0.06f);
    if (n.starts_with("eyeBlink")) // no lids: the socket fills in
        return q.radial * (0.030f * h * gauss(q.u * side, q.v, 0.16f, 0.50f, 0.06f, 0.04f));
    if (n.starts_with("eyeSquint")) return V(0, 0.013f, 0.003f) * gauss(q.u * side, q.v, 0.16f, 0.45f, 0.065f, 0.03f);
    if (n.starts_with("eyeWide")) return V(0, 0.013f, 0) * gauss(q.u * side, q.v, 0.16f, 0.57f, 0.07f, 0.035f);
    if (n == "jawOpen") return jaw_open(r, q);
    if (n == "jawForward") return V(0, 0, 0.04f) * jaw_weight(q);
    if (n == "jawLeft") return V(0.04f, 0, 0) * jaw_weight(q);
    if (n == "jawRight") return V(-0.04f, 0, 0) * jaw_weight(q);
    if (n == "mouthClose") // used with jawOpen: brings the lower lip back up to the upper one
        return jaw_open(r, q) * (-lower_lip(r, q));
    if (n.starts_with("mouthDimple")) return V(0.008f * side, 0, -0.015f) * corner(r, q, side);
    if (n.starts_with("mouthFrown")) return V(0.004f * side, -0.030f, 0) * corner(r, q, side);
    if (n == "mouthFunnel") {
        const float m = lips(r, q);
        const float up = upper_lip(r, q), lo = lower_lip(r, q);
        return V(-q.u * 0.20f, 0.012f * up - 0.015f * lo, 0.025f) * m;
    }
    if (n == "mouthLeft") return V(0.04f, 0, 0) * std::max(lips(r, q), std::max(corner(r, q, L), corner(r, q, R)));
    if (n == "mouthRight") return V(-0.04f, 0, 0) * std::max(lips(r, q), std::max(corner(r, q, L), corner(r, q, R)));
    if (n.starts_with("mouthLowerDown")) return V(0, -0.025f, 0) * (lower_lip(r, q) * half(q, side));
    if (n.starts_with("mouthPress")) return V(0, 0, -0.010f) * (lips(r, q) * half(q, side));
    if (n == "mouthPucker") return V(-q.u * 0.35f, 0, 0.035f) * lips(r, q);
    if (n == "mouthRollLower") return V(0, 0.008f, -0.015f) * lower_lip(r, q);
    if (n == "mouthRollUpper") return V(0, -0.008f, -0.015f) * upper_lip(r, q);
    if (n == "mouthShrugLower")
        return V(0, 0.015f, 0.010f) * std::max(lower_lip(r, q), gauss(q.au, q.v, 0, 0.06f, 0.08f, 0.05f));
    if (n == "mouthShrugUpper") return V(0, 0.012f, 0.005f) * upper_lip(r, q);
    if (n.starts_with("mouthSmile")) {
        const Vec3 c = V(0.034f * side, 0.050f, -0.026f) * corner(r, q, side);
        return c + V(0, 0.012f, 0.006f) * gauss(q.u * side, q.v, 0.24f, 0.36f, 0.08f, 0.07f);
    }
    if (n.starts_with("mouthStretch")) return V(0.030f * side, -0.012f, -0.008f) * corner(r, q, side);
    if (n.starts_with("mouthUpperUp")) return V(0, 0.020f, 0) * (upper_lip(r, q) * half(q, side));
    if (n.starts_with("noseSneer")) return V(0, 0.015f, 0) * gauss(q.u * side, q.v, 0.06f, 0.33f, 0.035f, 0.04f);
    return {0, 0, 0};
}

} // namespace

namespace detail {

void sculpt_face(std::vector<Vec3>& positions, const BodyParams& p) {
    const FaceFrame& f = face_frame();
    const BodyFace b = body_face(positions);
    for (const FaceVertex& fv : f.verts) {
        const float d = feature_height(p, fv.u, fv.v) * b.h * fv.mask;
        if (d == 0) continue;
        Vec3 r = positions[fv.index] - b.centre;
        const float l = std::sqrt(math::dot(r, r));
        if (l < 1e-6f) continue;
        positions[fv.index] = positions[fv.index] + r * (d / l);
    }
}

} // namespace detail

std::span<const std::string_view> expression_names() noexcept { return kNames; }

namespace {
struct Mix {
    std::string_view preset, shape;
    float weight;
};
constexpr ExpressionPreset kPresets[] = {
    {"neutral", "Neutral"}, {"smile", "Smile"},   {"open", "Open mouth"}, {"surprise", "Surprise"}, {"frown", "Frown"},
    {"angry", "Angry"},     {"pucker", "Pucker"}, {"blink", "Blink"},     {"puff", "Cheek puff"},
};
constexpr Mix kMixes[] = {
    {"smile", "mouthSmileLeft", 0.9f},     {"smile", "mouthSmileRight", 0.9f},   {"smile", "cheekSquintLeft", 0.5f},
    {"smile", "cheekSquintRight", 0.5f},   {"smile", "eyeSquintLeft", 0.3f},     {"smile", "eyeSquintRight", 0.3f},
    {"open", "jawOpen", 1.0f},             {"surprise", "jawOpen", 0.6f},        {"surprise", "browInnerUp", 1.0f},
    {"surprise", "browOuterUpLeft", 0.8f}, {"surprise", "browOuterUpRight", 0.8f}, {"surprise", "eyeWideLeft", 1.0f},
    {"surprise", "eyeWideRight", 1.0f},    {"frown", "mouthFrownLeft", 1.0f},    {"frown", "mouthFrownRight", 1.0f},
    {"frown", "browDownLeft", 0.6f},       {"frown", "browDownRight", 0.6f},     {"angry", "browDownLeft", 1.0f},
    {"angry", "browDownRight", 1.0f},      {"angry", "noseSneerLeft", 0.7f},     {"angry", "noseSneerRight", 0.7f},
    {"angry", "mouthPressLeft", 0.6f},     {"angry", "mouthPressRight", 0.6f},   {"angry", "jawForward", 0.3f},
    {"pucker", "mouthPucker", 1.0f},       {"blink", "eyeBlinkLeft", 1.0f},      {"blink", "eyeBlinkRight", 1.0f},
    {"puff", "cheekPuff", 1.0f},
};
} // namespace

std::span<const ExpressionPreset> expression_presets() noexcept { return kPresets; }

std::vector<float> expression_weights(std::string_view preset) {
    std::vector<float> w(kNames.size(), 0.0f);
    for (const Mix& m : kMixes) {
        if (m.preset != preset) continue;
        for (std::size_t i = 0; i < kNames.size(); ++i)
            if (kNames[i] == m.shape) w[i] = m.weight;
    }
    return w;
}

namespace {
// The part of the template an expression can affect, fixed by the topology: `verts` are the
// vertices whose normal can change (on a triangle with a face vertex), `tris` every normal
// triangle touching their welded groups, `groups` those groups.
struct Region {
    std::vector<std::uint32_t> verts, tris, groups;
};

const Region& face_region(const std::vector<std::uint32_t>& indices) {
    static const Region r = [&] {
        Region out;
        const auto& weld = detail::weld_map();
        const std::size_t nv = weld.size(), end = std::min(indices.size(), detail::normal_index_count());
        std::vector<char> face(nv, 0), vert(nv, 0), group(nv, 0);
        for (const auto& fv : detail::face_frame().verts) face[weld[fv.index]] = group[weld[fv.index]] = 1;
        for (std::size_t t = 0; t + 2 < end; t += 3) {
            const std::uint32_t a = indices[t], b = indices[t + 1], c = indices[t + 2];
            if (face[weld[a]] || face[weld[b]] || face[weld[c]]) group[weld[a]] = group[weld[b]] = group[weld[c]] = 1;
        }
        for (std::uint32_t v = 0; v < nv; ++v)
            if (group[weld[v]]) out.verts.push_back(v), vert[v] = 1;
        for (std::size_t t = 0; t + 2 < end; t += 3) {
            const std::uint32_t a = indices[t], b = indices[t + 1], c = indices[t + 2];
            if (group[weld[a]] || group[weld[b]] || group[weld[c]]) out.tris.insert(out.tris.end(), {a, b, c});
        }
        for (const std::uint32_t t : out.tris)
            if (group[weld[t]] != 2) group[weld[t]] = 2, out.groups.push_back(weld[t]);
        return out;
    }();
    return r;
}
} // namespace

std::vector<Expression> expressions(const Body& body) {
    if (body.model == Model::Mimic) return detail::mimic_expressions(body);
    std::vector<Expression> out;
    if (body.positions.size() != template_vertex_count()) return out;
    const detail::FaceFrame& f = detail::face_frame();
    Rig rig;
    rig.face = detail::body_face(body.positions);
    rig.mw = feature_layout(body.params).mouth_width;
    rig.pivot = Vec3{rig.face.centre.x, rig.face.chin_y + 0.42f * rig.face.h, rig.face.centre.z - 0.05f * rig.face.h};
    std::vector<Point> pts(f.verts.size());
    for (std::size_t i = 0; i < f.verts.size(); ++i) {
        const auto& fv = f.verts[i];
        Point& q = pts[i];
        q.u = fv.u;
        q.v = fv.v;
        q.au = std::fabs(fv.u);
        q.mask = fv.mask;
        q.p = body.positions[fv.index];
        Vec3 r = q.p - rig.face.centre;
        const float l = std::sqrt(math::dot(r, r));
        q.radial = l > 1e-6f ? r * (1.0f / l) : Vec3{0, 0, 1};
    }
    const float eps = 1e-5f * rig.face.h;
    const Region& region = face_region(body.indices);
    const auto& weld = detail::weld_map();
    std::vector<Vec3> moved = body.positions, acc(body.positions.size(), Vec3{0, 0, 0});
    out.reserve(kNames.size());
    for (int i = 0; i < int(kNames.size()); ++i) {
        Expression e;
        e.name = kNames[std::size_t(i)];
        for (std::size_t k = 0; k < pts.size(); ++k) {
            const Vec3 d = shape(i, rig, pts[k]) * pts[k].mask;
            if (std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z) <= eps) continue;
            e.indices.push_back(f.verts[k].index);
            e.position_deltas.push_back(d);
        }
        // Normal offsets: only vertices on triangles that touch the face can change normal, so
        // just the triangles around those vertices (welded across UV seams) are re-accumulated.
        for (std::size_t k = 0; k < e.indices.size(); ++k) moved[e.indices[k]] = body.positions[e.indices[k]] + e.position_deltas[k];
        for (const std::uint32_t g : region.groups) acc[g] = Vec3{0, 0, 0};
        for (std::size_t t = 0; t < region.tris.size(); t += 3) {
            const std::uint32_t a = region.tris[t], b = region.tris[t + 1], c = region.tris[t + 2];
            const Vec3 n = math::cross(moved[b] - moved[a], moved[c] - moved[a]);
            acc[weld[a]] = acc[weld[a]] + n;
            acc[weld[b]] = acc[weld[b]] + n;
            acc[weld[c]] = acc[weld[c]] + n;
        }
        for (std::size_t k = 0; k < e.indices.size(); ++k) moved[e.indices[k]] = body.positions[e.indices[k]];
        std::vector<std::uint32_t> idx;
        std::vector<Vec3> dp, dn;
        std::size_t m = 0;
        for (const std::uint32_t v : region.verts) { // ascending, a superset of e.indices
            const Vec3 a = acc[weld[v]];
            const float l = std::sqrt(math::dot(a, a));
            const Vec3 dnv = (l > 1e-12f ? a * (1.0f / l) : Vec3{0, 1, 0}) - body.normals[v];
            const bool moved_v = m < e.indices.size() && e.indices[m] == v;
            if (!moved_v && std::fabs(dnv.x) + std::fabs(dnv.y) + std::fabs(dnv.z) < 1e-4f) continue;
            idx.push_back(v);
            dp.push_back(moved_v ? e.position_deltas[m] : Vec3{0, 0, 0});
            dn.push_back(dnv);
            if (moved_v) ++m;
        }
        e.indices = std::move(idx);
        e.position_deltas = std::move(dp);
        e.normal_deltas = std::move(dn);
        out.push_back(std::move(e));
    }
    return out;
}

void apply_expressions(const Body& body, std::span<const Expression> shapes, std::span<const float> weights,
                       std::vector<Vec3>& positions, std::vector<Vec3>& normals) {
    positions = body.positions;
    normals = body.normals;
    bool any = false;
    for (std::size_t s = 0; s < shapes.size() && s < weights.size(); ++s) {
        const float w = weights[s];
        if (w == 0) continue;
        any = true;
        const Expression& e = shapes[s];
        for (std::size_t k = 0; k < e.indices.size(); ++k) {
            positions[e.indices[k]] = positions[e.indices[k]] + e.position_deltas[k] * w;
            if (k < e.normal_deltas.size()) normals[e.indices[k]] = normals[e.indices[k]] + e.normal_deltas[k] * w;
        }
    }
    if (!any) return;
    for (Vec3& n : normals) {
        const float l = std::sqrt(math::dot(n, n));
        n = l > 1e-12f ? n * (1.0f / l) : Vec3{0, 1, 0};
    }
}

ExpressionEvaluator::ExpressionEvaluator(const Body& body, std::span<const Expression> shapes)
    : body_(&body), shape_count_(shapes.size()), positions_(body.positions), normals_(body.normals) {
    const std::size_t V = body.positions.size();
    std::vector<std::uint32_t> count(V, 0);
    for (const Expression& e : shapes)
        for (const std::uint32_t v : e.indices)
            if (v < V) ++count[v];
    std::vector<std::uint32_t> slot(V, ~0u);
    start_.push_back(0);
    for (std::uint32_t v = 0; v < V; ++v)
        if (count[v] > 0) {
            slot[v] = std::uint32_t(touched_.size());
            touched_.push_back(v);
            start_.push_back(start_.back() + count[v]);
        }
    deltas_.assign(std::size_t(start_.back()) * 6 + 4, 0);
    entry_shape_.resize(start_.back());
    std::vector<std::uint32_t> fill(start_.begin(), start_.end() - 1);
    scale_p_.assign(shapes.size(), 0.0f);
    scale_n_.assign(shapes.size(), 0.0f);
    const auto q = [](float x, float inv) {
        return std::int16_t(std::clamp(std::lround(double(x) * double(inv)), -32767l, 32767l));
    };
    // Shapes in order, so each vertex's entries are sorted by shape.
    for (std::size_t s = 0; s < shapes.size(); ++s) {
        const Expression& e = shapes[s];
        float mp = 0, mn = 0;
        for (std::size_t k = 0; k < e.indices.size(); ++k) {
            const Vec3 d = e.position_deltas[k];
            mp = std::max({mp, std::fabs(d.x), std::fabs(d.y), std::fabs(d.z)});
            if (k < e.normal_deltas.size()) {
                const Vec3 n = e.normal_deltas[k];
                mn = std::max({mn, std::fabs(n.x), std::fabs(n.y), std::fabs(n.z)});
            }
        }
        scale_p_[s] = mp / 32767.0f;
        scale_n_[s] = mn / 32767.0f;
        const float ip = mp > 0 ? 32767.0f / mp : 0.0f, in = mn > 0 ? 32767.0f / mn : 0.0f;
        for (std::size_t k = 0; k < e.indices.size(); ++k) {
            const std::uint32_t v = e.indices[k];
            if (v >= V) continue;
            const Vec3 d = e.position_deltas[k];
            const Vec3 n = k < e.normal_deltas.size() ? e.normal_deltas[k] : Vec3{0, 0, 0};
            const std::uint32_t at = fill[slot[v]]++;
            std::int16_t* out = deltas_.data() + std::size_t(at) * 6;
            out[0] = q(d.x, ip), out[1] = q(d.y, ip), out[2] = q(d.z, ip);
            out[3] = q(n.x, in), out[4] = q(n.y, in), out[5] = q(n.z, in);
            entry_shape_[at] = std::uint16_t(s);
        }
    }
}

void ExpressionEvaluator::evaluate(std::span<const float> weights, jobs::JobSystem* job_system) {
    const bool has_normals = normals_.size() == positions_.size();
    // Weight times dequantisation scale per shape, 0 past the end; `any` decides renormalisation
    // as in apply_expressions.
    float local[2 * 128];
    std::vector<float> wide;
    float* wp = local;
    if (shape_count_ > 128) {
        wide.resize(2 * shape_count_);
        wp = wide.data();
    }
    float* wn = wp + shape_count_;
    bool any = false;
    for (std::size_t s = 0; s < shape_count_; ++s) {
        const float w = s < weights.size() ? weights[s] : 0.0f;
        any = any || w != 0;
        wp[s] = w * scale_p_[s];
        wn[s] = w * scale_n_[s];
    }
    const Vec3* rest_p = body_->positions.data();
    const Vec3* rest_n = body_->normals.data();
    const std::int16_t* deltas = deltas_.data();
    const std::uint16_t* shape_of = entry_shape_.data();
    const auto range = [&](std::size_t t_begin, std::size_t t_end) {
        for (std::size_t t = t_begin; t < t_end; ++t) {
            const std::uint32_t v = touched_[t];
            float px = rest_p[v].x, py = rest_p[v].y, pz = rest_p[v].z;
            float nx = 0, ny = 0, nz = 0;
            if (has_normals) nx = rest_n[v].x, ny = rest_n[v].y, nz = rest_n[v].z;
            const std::uint32_t k0 = start_[t], k1 = start_[t + 1];
#if GAMUT_ANATOMY_SSE2
            // Two accumulator pairs break the add-latency chain of long vertex lists.
            __m128 ap = _mm_setzero_ps(), an = _mm_setzero_ps(), bp = _mm_setzero_ps(), bn = _mm_setzero_ps();
            const auto step = [&](std::uint32_t k, __m128& acc_p, __m128& acc_n) {
                // Lanes 0-2 of each load are the deltas; lane 3 is the next value and is discarded.
                const __m128i lo = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(deltas + std::size_t(k) * 6));
                const __m128i hi = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(deltas + std::size_t(k) * 6 + 3));
                const __m128 dp = _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(lo, lo), 16));
                const __m128 dn = _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(hi, hi), 16));
                const std::uint16_t s = shape_of[k];
                acc_p = _mm_add_ps(acc_p, _mm_mul_ps(dp, _mm_set1_ps(wp[s])));
                acc_n = _mm_add_ps(acc_n, _mm_mul_ps(dn, _mm_set1_ps(wn[s])));
            };
            std::uint32_t k = k0;
            for (; k + 1 < k1; k += 2) {
                step(k, ap, an);
                step(k + 1, bp, bn);
            }
            if (k < k1) step(k, ap, an);
            ap = _mm_add_ps(ap, bp);
            an = _mm_add_ps(an, bn);
            alignas(16) float sp[4], sn[4];
            _mm_store_ps(sp, ap);
            _mm_store_ps(sn, an);
            px += sp[0], py += sp[1], pz += sp[2], nx += sn[0], ny += sn[1], nz += sn[2];
#elif GAMUT_ANATOMY_NEON
            float32x4_t ap = vdupq_n_f32(0), an = vdupq_n_f32(0);
            for (std::uint32_t k = k0; k < k1; ++k) {
                const int16x4_t lo = vld1_s16(deltas + std::size_t(k) * 6);
                const int16x4_t hi = vld1_s16(deltas + std::size_t(k) * 6 + 3);
                const std::uint16_t s = shape_of[k];
                ap = vmlaq_n_f32(ap, vcvtq_f32_s32(vmovl_s16(lo)), wp[s]);
                an = vmlaq_n_f32(an, vcvtq_f32_s32(vmovl_s16(hi)), wn[s]);
            }
            px += vgetq_lane_f32(ap, 0), py += vgetq_lane_f32(ap, 1), pz += vgetq_lane_f32(ap, 2);
            nx += vgetq_lane_f32(an, 0), ny += vgetq_lane_f32(an, 1), nz += vgetq_lane_f32(an, 2);
#else
            float sp[3]{}, sn[3]{};
            for (std::uint32_t k = k0; k < k1; ++k) {
                const std::int16_t* e = deltas + std::size_t(k) * 6;
                const float a = wp[shape_of[k]], b = wn[shape_of[k]];
                for (int c = 0; c < 3; ++c) {
                    sp[c] += float(e[c]) * a;
                    sn[c] += float(e[3 + c]) * b;
                }
            }
            px += sp[0], py += sp[1], pz += sp[2], nx += sn[0], ny += sn[1], nz += sn[2];
#endif
            positions_[v] = Vec3{px, py, pz};
            if (!has_normals) continue;
            Vec3 nrm{nx, ny, nz};
            if (any) {
                const float l = std::sqrt(math::dot(nrm, nrm));
                nrm = l > 1e-12f ? nrm * (1.0f / l) : Vec3{0, 1, 0};
            }
            normals_[v] = nrm;
        }
    };
    // Vertices are independent, so the work splits across a job system without changing results.
    if (job_system && job_system->worker_count() > 0 && touched_.size() >= 4096)
        job_system->parallel_for(0, touched_.size(), 2048, range);
    else
        range(0, touched_.size());
}

} // namespace gamut::anatomy
