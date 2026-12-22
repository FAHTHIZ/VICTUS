// SPDX-License-Identifier: Apache-2.0
// MIMIC Human (ADR-0610): loads the embedded MHR-derived base model and generates bodies.
//
// Asset format (little-endian, written by tools/anatomy/bake_mimic.py):
//   "GMIM" u32 version=1, P positions, R render vertices, T triangles, J=60, NI identity, NE facs
//   f32[P][3] rest positions (metres, starter A-pose)      u8[P][4] joints   u8[P][4] weights (sum 255)
//   u32[R] position of each render vertex                    f32[R][2] uv
//   u32[T][3] render indices (counter-clockwise from outside)
//   J x { u32 n, u32[n] positions, f32[n] affine weights }   joint regressor
//   (NI + NE) x { u8 len, name, f32 scale, u32 n, u32[n] positions, i16[n][3] deltas } shapes
//   u32 NP=68, NP x { u8 len, name, f32 min, f32 max, f32 scale, u32 n, u32[n] positions,
//                     i16[n][3] deltas, f32[J][3] joint deltas }      proportions (per unit)
//   u8[P] left wrist-subtree weight (x/255), u8[P] right            exact hand scale
//   2 x { u32 n, u32[n] positions, f32[n][3] residual }               wrist blend band, left/right
//   "GMIE"
#include "gamut/anatomy/mimic.hpp"
#include "face_internal.hpp"
#include "measure_internal.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <queue>
#include <stdexcept>
#include <string>

namespace gamut::anatomy::embedded {
std::span<const std::uint8_t> kMimicLod1();
} // namespace gamut::anatomy::embedded

namespace gamut::anatomy {
namespace {

#include "layout.inc"

using math::Quat;
using math::Vec3;

constexpr float kInf = std::numeric_limits<float>::infinity();

struct Shape {
    std::string name;
    float scale{0};
    std::vector<std::uint32_t> idx;
    std::vector<std::array<std::int16_t, 3>> d;
};

struct Proportion {
    Shape shape;
    float min{0}, max{0};
    std::array<Vec3, kLayoutJoints> joint{};
};

struct Regressor {
    std::vector<std::uint32_t> idx;
    std::vector<float> w;
};

struct Asset {
    std::uint32_t np{0}, nr{0}, nt{0};
    std::vector<Vec3> pos;
    std::vector<std::array<std::uint8_t, 4>> joints;
    std::vector<std::array<float, 4>> weights;
    std::vector<std::uint32_t> map; // render vertex -> position
    std::vector<std::array<float, 2>> uv;
    std::vector<std::uint32_t> tri;
    std::array<Regressor, kLayoutJoints> reg;
    std::vector<Shape> shapes; // identity then facs
    std::vector<Proportion> props;
    std::array<std::vector<float>, 2> hand_w; // left, right
    std::array<std::vector<std::uint32_t>, 2> hand_e_idx;
    std::array<std::vector<Vec3>, 2> hand_e;
    // Derived adjacency.
    std::vector<std::uint32_t> first_render;          // position -> one render vertex
    std::vector<std::uint32_t> render_start, render_of; // position -> render vertices (CSR)
    std::vector<std::uint32_t> tri_start, tri_of;       // position -> incident triangles (CSR)
    float rest_height{0};
};

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> s) : s_(s) {}
    template <class T> void read(T* out, std::size_t n) {
        const std::size_t bytes = sizeof(T) * n;
        if (bytes > s_.size() - at_) throw std::runtime_error("mimic asset is truncated");
        std::memcpy(out, s_.data() + at_, bytes);
        at_ += bytes;
    }
    template <class T> T get() {
        T v{};
        read(&v, 1);
        return v;
    }
    [[nodiscard]] std::size_t left() const { return s_.size() - at_; }

private:
    std::span<const std::uint8_t> s_;
    std::size_t at_{0};
};

void csr(std::size_t n, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& pairs, std::vector<std::uint32_t>& start,
         std::vector<std::uint32_t>& items) {
    start.assign(n + 1, 0);
    for (const auto& [k, _] : pairs) ++start[k + 1];
    for (std::size_t i = 0; i < n; ++i) start[i + 1] += start[i];
    items.resize(pairs.size());
    std::vector<std::uint32_t> fill(start.begin(), start.end() - 1);
    for (const auto& [k, v] : pairs) items[fill[k]++] = v;
}

Asset load() {
    Reader r(embedded::kMimicLod1());
    char magic[4];
    r.read(magic, 4);
    if (std::memcmp(magic, "GMIM", 4) != 0) throw std::runtime_error("mimic asset: bad magic");
    std::uint32_t h[7];
    r.read(h, 7);
    if (h[0] != 2 || h[4] != std::uint32_t(kLayoutJoints) || h[5] != mimic::kIdentityCount || h[6] != mimic::kFacsCount)
        throw std::runtime_error("mimic asset: unsupported version or layout");
    Asset a;
    a.np = h[1];
    a.nr = h[2];
    a.nt = h[3];
    a.pos.resize(a.np);
    std::vector<float> f(std::size_t(a.np) * 3);
    r.read(f.data(), f.size());
    for (std::uint32_t i = 0; i < a.np; ++i) a.pos[i] = Vec3{f[3 * i], f[3 * i + 1], f[3 * i + 2]};
    a.joints.resize(a.np);
    r.read(a.joints.data(), a.np);
    std::vector<std::array<std::uint8_t, 4>> w8(a.np);
    r.read(w8.data(), a.np);
    a.weights.resize(a.np);
    for (std::uint32_t i = 0; i < a.np; ++i) {
        for (int k = 0; k < 4; ++k) {
            if (a.joints[i][std::size_t(k)] >= kLayoutJoints) throw std::runtime_error("mimic asset: bad joint index");
            a.weights[i][std::size_t(k)] = float(w8[i][std::size_t(k)]) / 255.0f;
        }
    }
    a.map.resize(a.nr);
    r.read(a.map.data(), a.nr);
    for (const std::uint32_t m : a.map)
        if (m >= a.np) throw std::runtime_error("mimic asset: bad render map");
    a.uv.resize(a.nr);
    r.read(a.uv.data(), a.nr);
    a.tri.resize(std::size_t(a.nt) * 3);
    r.read(a.tri.data(), a.tri.size());
    for (const std::uint32_t t : a.tri)
        if (t >= a.nr) throw std::runtime_error("mimic asset: bad triangle index");
    for (Regressor& g : a.reg) {
        const auto n = r.get<std::uint32_t>();
        g.idx.resize(n);
        g.w.resize(n);
        r.read(g.idx.data(), n);
        r.read(g.w.data(), n);
        for (const std::uint32_t i : g.idx)
            if (i >= a.np) throw std::runtime_error("mimic asset: bad regressor index");
    }
    for (std::size_t s = 0; s < mimic::kIdentityCount + mimic::kFacsCount; ++s) {
        Shape sh;
        const auto len = r.get<std::uint8_t>();
        sh.name.resize(len);
        r.read(sh.name.data(), len);
        sh.scale = r.get<float>();
        const auto n = r.get<std::uint32_t>();
        sh.idx.resize(n);
        sh.d.resize(n);
        r.read(sh.idx.data(), n);
        r.read(sh.d.data(), n);
        for (const std::uint32_t i : sh.idx)
            if (i >= a.np) throw std::runtime_error("mimic asset: bad shape index");
        a.shapes.push_back(std::move(sh));
    }
    const auto read_shape = [&](Shape& sh) {
        const auto len = r.get<std::uint8_t>();
        sh.name.resize(len);
        r.read(sh.name.data(), len);
    };
    if (r.get<std::uint32_t>() != mimic::kProportionCount) throw std::runtime_error("mimic asset: bad proportion count");
    a.props.resize(mimic::kProportionCount);
    for (Proportion& pr : a.props) {
        read_shape(pr.shape);
        pr.min = r.get<float>();
        pr.max = r.get<float>();
        pr.shape.scale = r.get<float>();
        const auto n = r.get<std::uint32_t>();
        pr.shape.idx.resize(n);
        pr.shape.d.resize(n);
        r.read(pr.shape.idx.data(), n);
        r.read(pr.shape.d.data(), n);
        for (const std::uint32_t i : pr.shape.idx)
            if (i >= a.np) throw std::runtime_error("mimic asset: bad proportion index");
        std::vector<float> jd(std::size_t(kLayoutJoints) * 3);
        r.read(jd.data(), jd.size());
        for (int j = 0; j < kLayoutJoints; ++j)
            pr.joint[std::size_t(j)] = Vec3{jd[3 * std::size_t(j)], jd[3 * std::size_t(j) + 1], jd[3 * std::size_t(j) + 2]};
        if (!(pr.min <= 0.0f && pr.max >= 0.0f)) throw std::runtime_error("mimic asset: bad proportion range");
    }
    for (auto& hw : a.hand_w) {
        std::vector<std::uint8_t> b(a.np);
        r.read(b.data(), a.np);
        hw.resize(a.np);
        for (std::uint32_t i = 0; i < a.np; ++i) hw[i] = float(b[i]) / 255.0f;
    }
    for (std::size_t side = 0; side < 2; ++side) {
        const auto n = r.get<std::uint32_t>();
        a.hand_e_idx[side].resize(n);
        r.read(a.hand_e_idx[side].data(), n);
        for (const std::uint32_t i : a.hand_e_idx[side])
            if (i >= a.np) throw std::runtime_error("mimic asset: bad hand residual index");
        std::vector<float> e(std::size_t(n) * 3);
        r.read(e.data(), e.size());
        a.hand_e[side].resize(n);
        for (std::uint32_t i = 0; i < n; ++i) a.hand_e[side][i] = Vec3{e[3 * i], e[3 * i + 1], e[3 * i + 2]};
    }
    r.read(magic, 4);
    if (std::memcmp(magic, "GMIE", 4) != 0 || r.left() != 0) throw std::runtime_error("mimic asset: bad trailer");

    a.first_render.assign(a.np, ~0u);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> pr, pt;
    pr.reserve(a.nr);
    for (std::uint32_t v = 0; v < a.nr; ++v) {
        if (a.first_render[a.map[v]] == ~0u) a.first_render[a.map[v]] = v;
        pr.emplace_back(a.map[v], v);
    }
    csr(a.np, pr, a.render_start, a.render_of);
    pt.reserve(a.tri.size());
    for (std::uint32_t t = 0; t < a.nt; ++t)
        for (int e = 0; e < 3; ++e) pt.emplace_back(a.map[a.tri[3 * t + std::uint32_t(e)]], t);
    csr(a.np, pt, a.tri_start, a.tri_of);
    float ymin = kInf, ymax = -kInf;
    for (const Vec3& p : a.pos) {
        ymin = std::min(ymin, p.y);
        ymax = std::max(ymax, p.y);
    }
    a.rest_height = ymax - ymin;
    return a;
}

const Asset& asset() {
    static const Asset a = load();
    return a;
}

// Starter M rest skeleton (world), the reference the socket offsets were authored against.
struct StarterRig {
    std::array<Vec3, kLayoutJoints> p;
    std::array<Quat, kLayoutJoints> q;
};
const StarterRig& starter() {
    static const StarterRig s = [] {
        StarterRig r;
        for (int j = 0; j < kLayoutJoints; ++j) {
            const LayoutJoint& L = kLayout[j];
            const Quat lq{L.r[0], L.r[1], L.r[2], L.r[3]};
            const Vec3 t{L.t_m[0], L.t_m[1], L.t_m[2]};
            if (L.parent < 0) {
                r.q[std::size_t(j)] = lq;
                r.p[std::size_t(j)] = t;
            } else {
                r.q[std::size_t(j)] = math::normalize(r.q[std::size_t(L.parent)] * lq);
                r.p[std::size_t(j)] = r.p[std::size_t(L.parent)] + r.q[std::size_t(L.parent)].rotate(t);
            }
        }
        return r;
    }();
    return s;
}

int layout_index(std::string_view name) {
    for (int j = 0; j < kLayoutJoints; ++j)
        if (name == kLayout[j].name) return j;
    return -1;
}

float len(Vec3 v) { return std::sqrt(math::dot(v, v)); }

// Normals of the welded surface `wp` (one per position), area weighted.
void position_normals(const Asset& A, const std::vector<Vec3>& wp, std::vector<Vec3>& n) {
    n.assign(A.np, Vec3{0, 0, 0});
    for (std::uint32_t t = 0; t < A.nt; ++t) {
        const std::uint32_t a = A.map[A.tri[3 * t]], b = A.map[A.tri[3 * t + 1]], c = A.map[A.tri[3 * t + 2]];
        const Vec3 f = math::cross(wp[b] - wp[a], wp[c] - wp[a]);
        n[a] = n[a] + f;
        n[b] = n[b] + f;
        n[c] = n[c] + f;
    }
    for (Vec3& v : n) {
        const float l = len(v);
        v = l > 1e-12f ? v * (1.0f / l) : Vec3{0, 1, 0};
    }
}

struct Term {
    int shape;
    float w;
};

// One expression for `body` from a weighted sum of FACS shapes.
Expression make_expression(const Body& body, std::string_view name, std::span<const Term> terms, std::vector<Vec3>& dp,
                           std::vector<char>& touched, std::vector<Vec3>& wp) {
    const Asset& A = asset();
    const float s = body.model_scale;
    std::vector<std::uint32_t> moved;
    for (const Term& t : terms) {
        const Shape& sh = A.shapes[std::size_t(t.shape)];
        const float k = sh.scale * t.w * s;
        for (std::size_t i = 0; i < sh.idx.size(); ++i) {
            const std::uint32_t p = sh.idx[i];
            if (!touched[p]) {
                touched[p] = 1;
                moved.push_back(p);
            }
            dp[p] = dp[p] + Vec3{float(sh.d[i][0]), float(sh.d[i][1]), float(sh.d[i][2])} * k;
        }
    }
    std::sort(moved.begin(), moved.end());
    // Positions whose normal can change: every vertex of a triangle touching a moved position.
    std::vector<std::uint32_t> affected;
    for (const std::uint32_t p : moved)
        for (std::uint32_t k = A.tri_start[p]; k < A.tri_start[p + 1]; ++k)
            for (int e = 0; e < 3; ++e) affected.push_back(A.map[A.tri[3 * A.tri_of[k] + std::uint32_t(e)]]);
    std::sort(affected.begin(), affected.end());
    affected.erase(std::unique(affected.begin(), affected.end()), affected.end());
    for (const std::uint32_t p : moved) wp[p] = wp[p] + dp[p];

    Expression e;
    e.name = name;
    struct Row {
        std::uint32_t v;
        Vec3 dp, dn;
    };
    std::vector<Row> rows;
    for (const std::uint32_t p : affected) {
        Vec3 acc{0, 0, 0};
        for (std::uint32_t k = A.tri_start[p]; k < A.tri_start[p + 1]; ++k) {
            const std::uint32_t t = A.tri_of[k];
            const std::uint32_t a = A.map[A.tri[3 * t]], b = A.map[A.tri[3 * t + 1]], c = A.map[A.tri[3 * t + 2]];
            acc = acc + math::cross(wp[b] - wp[a], wp[c] - wp[a]);
        }
        const float l = len(acc);
        const Vec3 nn = l > 1e-12f ? acc * (1.0f / l) : Vec3{0, 1, 0};
        for (std::uint32_t k = A.render_start[p]; k < A.render_start[p + 1]; ++k) {
            const std::uint32_t v = A.render_of[k];
            const Vec3 dn = nn - body.normals[v];
            const Vec3 d = touched[p] ? dp[p] : Vec3{0, 0, 0};
            if (!touched[p] && std::fabs(dn.x) + std::fabs(dn.y) + std::fabs(dn.z) < 1e-4f) continue;
            rows.push_back({v, d, dn});
        }
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.v < b.v; });
    e.indices.reserve(rows.size());
    for (const Row& r : rows) {
        e.indices.push_back(r.v);
        e.position_deltas.push_back(r.dp);
        e.normal_deltas.push_back(r.dn);
    }
    // Restore scratch.
    for (const std::uint32_t p : moved) {
        wp[p] = wp[p] - dp[p];
        dp[p] = Vec3{0, 0, 0};
        touched[p] = 0;
    }
    return e;
}

std::vector<Vec3> welded_positions(const Body& body) {
    const Asset& A = asset();
    std::vector<Vec3> wp(A.np);
    for (std::uint32_t p = 0; p < A.np; ++p) wp[p] = body.positions[A.first_render[p]];
    return wp;
}

bool compatible(const Body& body) {
    const Asset& A = asset();
    return body.model == Model::Mimic && body.positions.size() == A.nr && body.normals.size() == A.nr;
}

constexpr std::array<std::string_view, mimic::kFacsCount> kFacs = {
    "browLowerer_L", "browLowerer_R", "cheekPuff_L", "cheekPuff_R", "cheekRaiser_L", "cheekRaiser_R", "cheekSuck_L",
    "cheekSuck_R", "chinRaiser_B", "chinRaiser_T", "dimpler_L", "dimpler_R", "eyesClosed_L", "eyesClosed_R",
    "eyesLookDown_L", "eyesLookDown_R", "eyesLookLeft_L", "eyesLookLeft_R", "eyesLookRight_L", "eyesLookRight_R",
    "eyesLookUp_L", "eyesLookUp_R", "innerBrowRaiser_L", "innerBrowRaiser_R", "jawDrop", "jawSidewaysLeft",
    "jawSidewaysRight", "jawThrust", "lidTightener_L", "lidTightener_R", "lipCornerDepressor_L",
    "lipCornerDepressor_R", "lipCornerPuller_L", "lipCornerPuller_R", "lipFunneler_LB", "lipFunneler_LT",
    "lipFunneler_RB", "lipFunneler_RT", "lipPressor_L", "lipPressor_R", "lipPucker_L", "lipPucker_R",
    "lipStretcher_L", "lipStretcher_R", "lipSuck_LB", "lipSuck_LT", "lipSuck_RB", "lipSuck_RT", "lipTightener_L",
    "lipTightener_R", "lipsToward_LB", "lipsToward_LT", "lipsToward_RB", "lipsToward_RT", "lowerLipDepressor_L",
    "lowerLipDepressor_R", "mouthLeft", "mouthRight", "noseWrinkler_L", "noseWrinkler_R", "outerBrowRaiser_L",
    "outerBrowRaiser_R", "upperLidRaiser_L", "upperLidRaiser_R", "upperLipRaiser_L", "upperLipRaiser_R", "tongueOut",
    "tongueUp", "tongueDown", "tongueLeft", "tongueRight", "tongueWide",
};

constexpr std::array<std::string_view, mimic::kIdentityCount> kIdentity = {
    "body00", "body01", "body02", "body03", "body04", "body05", "body06", "body07", "body08", "body09",
    "body10", "body11", "body12", "body13", "body14", "body15", "body16", "body17", "body18", "body19",
    "head00", "head01", "head02", "head03", "head04", "head05", "head06", "head07", "head08", "head09",
    "head10", "head11", "head12", "head13", "head14", "head15", "head16", "head17", "head18", "head19",
    "hand00", "hand01", "hand02", "hand03", "hand04",
};

// ARKit name -> FACS terms. Left/Right are the character's sides (+X = left), matching MHR's _L/_R.
struct Recipe {
    std::string_view arkit;
    std::array<mimic::ArkitTerm, 4> t;
    std::size_t n;
};
constexpr Recipe kRecipes[] = {
    {"browDownLeft", {{{"browLowerer_L", 1}}}, 1},
    {"browDownRight", {{{"browLowerer_R", 1}}}, 1},
    {"browInnerUp", {{{"innerBrowRaiser_L", 1}, {"innerBrowRaiser_R", 1}}}, 2},
    {"browOuterUpLeft", {{{"outerBrowRaiser_L", 1}}}, 1},
    {"browOuterUpRight", {{{"outerBrowRaiser_R", 1}}}, 1},
    {"cheekPuff", {{{"cheekPuff_L", 1}, {"cheekPuff_R", 1}}}, 2},
    {"cheekSquintLeft", {{{"cheekRaiser_L", 1}}}, 1},
    {"cheekSquintRight", {{{"cheekRaiser_R", 1}}}, 1},
    {"eyeBlinkLeft", {{{"eyesClosed_L", 1}}}, 1},
    {"eyeBlinkRight", {{{"eyesClosed_R", 1}}}, 1},
    {"eyeSquintLeft", {{{"lidTightener_L", 1}}}, 1},
    {"eyeSquintRight", {{{"lidTightener_R", 1}}}, 1},
    {"eyeWideLeft", {{{"upperLidRaiser_L", 1}}}, 1},
    {"eyeWideRight", {{{"upperLidRaiser_R", 1}}}, 1},
    {"jawForward", {{{"jawThrust", 1}}}, 1},
    {"jawLeft", {{{"jawSidewaysLeft", 1}}}, 1},
    {"jawOpen", {{{"jawDrop", 1}}}, 1},
    {"jawRight", {{{"jawSidewaysRight", 1}}}, 1},
    // FACS AU8 "lips toward each other" closes the lips over an open jaw, as ARKit's mouthClose.
    {"mouthClose", {{{"lipsToward_LB", 1}, {"lipsToward_LT", 1}, {"lipsToward_RB", 1}, {"lipsToward_RT", 1}}}, 4},
    {"mouthDimpleLeft", {{{"dimpler_L", 1}}}, 1},
    {"mouthDimpleRight", {{{"dimpler_R", 1}}}, 1},
    {"mouthFrownLeft", {{{"lipCornerDepressor_L", 1}}}, 1},
    {"mouthFrownRight", {{{"lipCornerDepressor_R", 1}}}, 1},
    {"mouthFunnel", {{{"lipFunneler_LB", 1}, {"lipFunneler_LT", 1}, {"lipFunneler_RB", 1}, {"lipFunneler_RT", 1}}}, 4},
    {"mouthLeft", {{{"mouthLeft", 1}}}, 1},
    {"mouthLowerDownLeft", {{{"lowerLipDepressor_L", 1}}}, 1},
    {"mouthLowerDownRight", {{{"lowerLipDepressor_R", 1}}}, 1},
    {"mouthPressLeft", {{{"lipPressor_L", 1}}}, 1},
    {"mouthPressRight", {{{"lipPressor_R", 1}}}, 1},
    {"mouthPucker", {{{"lipPucker_L", 1}, {"lipPucker_R", 1}}}, 2},
    {"mouthRight", {{{"mouthRight", 1}}}, 1},
    {"mouthRollLower", {{{"lipSuck_LB", 1}, {"lipSuck_RB", 1}}}, 2},
    {"mouthRollUpper", {{{"lipSuck_LT", 1}, {"lipSuck_RT", 1}}}, 2},
    {"mouthShrugLower", {{{"chinRaiser_B", 1}}}, 1},
    {"mouthShrugUpper", {{{"chinRaiser_T", 1}}}, 1},
    {"mouthSmileLeft", {{{"lipCornerPuller_L", 1}}}, 1},
    {"mouthSmileRight", {{{"lipCornerPuller_R", 1}}}, 1},
    {"mouthStretchLeft", {{{"lipStretcher_L", 1}}}, 1},
    {"mouthStretchRight", {{{"lipStretcher_R", 1}}}, 1},
    {"mouthUpperUpLeft", {{{"upperLipRaiser_L", 1}}}, 1},
    {"mouthUpperUpRight", {{{"upperLipRaiser_R", 1}}}, 1},
    {"noseSneerLeft", {{{"noseWrinkler_L", 1}}}, 1},
    {"noseSneerRight", {{{"noseWrinkler_R", 1}}}, 1},
};

int facs_index(std::string_view n) {
    for (std::size_t i = 0; i < kFacs.size(); ++i)
        if (kFacs[i] == n) return int(i);
    return -1;
}

} // namespace

namespace detail {

std::span<const std::uint32_t> mimic_weld() { return asset().map; }
std::vector<Expression> mimic_expressions(const Body& body) {
    std::vector<Expression> out;
    if (!compatible(body)) return out;
    const Asset& A = asset();
    std::vector<Vec3> dp(A.np, Vec3{0, 0, 0}), wp = welded_positions(body);
    std::vector<char> touched(A.np, 0);
    const auto names = expression_names();
    out.reserve(names.size());
    for (const std::string_view n : names) {
        std::vector<Term> terms;
        for (const mimic::ArkitTerm& t : mimic::arkit_recipe(n)) terms.push_back({int(mimic::kIdentityCount) + facs_index(t.facs), t.weight});
        out.push_back(make_expression(body, n, terms, dp, touched, wp));
    }
    return out;
}
} // namespace detail

namespace mimic {

std::span<const std::string_view> identity_names() noexcept { return kIdentity; }
std::span<const std::string_view> facs_names() noexcept { return kFacs; }

std::span<const ProportionInfo> proportions() {
    static const std::vector<ProportionInfo> list = [] {
        std::vector<ProportionInfo> v;
        for (const Proportion& p : asset().props) v.push_back({p.shape.name, p.min, p.max});
        return v;
    }();
    return list;
}

int proportion_index(std::string_view name) noexcept {
    try {
        const auto list = proportions();
        for (std::size_t i = 0; i < list.size(); ++i)
            if (list[i].name == name) return int(i);
    } catch (...) {
        return -1;
    }
    return -1;
}

std::span<const ArkitTerm> arkit_recipe(std::string_view arkit_name) noexcept {
    for (const Recipe& r : kRecipes)
        if (r.arkit == arkit_name) return {r.t.data(), r.n};
    return {};
}

const Info& info() {
    static const Info i = [] {
        const Asset& A = asset();
        Info r;
        r.vertices = A.nr;
        r.positions = A.np;
        r.triangles = A.nt;
        r.rest_height_m = A.rest_height;
        r.source = "MIMIC Human, derived from Meta Momentum Human Rig v1.2.2 (Apache-2.0)";
        return r;
    }();
    return i;
}

std::vector<Expression> facs(const Body& body) {
    std::vector<Expression> out;
    if (!compatible(body)) return out;
    const Asset& A = asset();
    std::vector<Vec3> dp(A.np, Vec3{0, 0, 0}), wp = welded_positions(body);
    std::vector<char> touched(A.np, 0);
    out.reserve(kFacsCount);
    for (std::size_t i = 0; i < kFacsCount; ++i) {
        const Term t{int(kIdentityCount + i), 1.0f};
        out.push_back(make_expression(body, kFacs[i], {&t, 1}, dp, touched, wp));
    }
    return out;
}

namespace {

// Local girths: P += k * w(p) * window(t) * (P - axis(t)), where t is the position along the
// bone a -> b, w(p) a smooth saturation of the vertex's skin weight on the limb's joints (full
// effect wherever the limb clearly owns the vertex) and window(t) a window over the tape
// measurement's span (a raised-cosine bump, or a plateau with cosine ramps). Both factors are C1, so the surface has no ledges; the cm
// sliders calibrate the resulting gain. Both sides, joints unchanged.
// Params::girth for one side (0 left, 1 right, -1 unsided), with girth_side applied and clamped.
float side_girth(const std::array<float, kGirthCount>& girth, const std::array<float, kGirthCount>& girth_side, std::size_t g,
                 int side) {
    const float k = std::isfinite(girth[g]) ? girth[g] : 0.0f;
    const float s = side < 0 || !std::isfinite(girth_side[g]) ? 0.0f : std::clamp(girth_side[g], -0.2f, 0.2f);
    return std::clamp(side == 1 ? k - s : k + s, -0.3f, 0.5f);
}

void apply_girths(const Asset& A, const std::array<float, kGirthCount>& girth, const std::array<float, kGirthCount>& girth_side,
                  std::vector<Vec3>& P, const std::array<Vec3, kLayoutJoints>& J) {
    struct Spec {
        const char* a;
        const char* b;
        std::array<const char*, 3> joints;
        float centre, flat, ramp; // plateau centre +/- flat, then a cosine ramp, in bone lengths
    };
    static constexpr Spec kSpecs[std::size_t(Girth::Bust)] = {
        {"Neck", "Head", {"Neck", nullptr, nullptr}, 0.5f, 0.35f, 0.3f},
        {"UpperArm", "LowerArm", {"UpperArm", "UpperArmTwist", nullptr}, 0.5f, 0.0f, 0.6f},
        {"LowerArm", "Hand", {"LowerArm", "LowerArmTwist", nullptr}, 0.4f, 0.0f, 0.5f},
        {"LowerArm", "Hand", {"LowerArm", "LowerArmTwist", "Hand"}, 0.9f, 0.0f, 0.3f},
        {"UpperLeg", "LowerLeg", {"UpperLeg", "UpperLegTwist", nullptr}, 0.5f, 0.0f, 0.45f},
        {"LowerLeg", "Foot", {"LowerLeg", nullptr, nullptr}, 0.35f, 0.0f, 0.5f},
        {"LowerLeg", "Foot", {"LowerLeg", "Foot", nullptr}, 0.85f, 0.0f, 0.25f},
    };
    const auto smooth = [](float x) {
        x = std::clamp(x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    };
    for (std::size_t g = 0; g < std::size(kSpecs); ++g) {
        const Spec& sp = kSpecs[g];
        const bool sided = g != std::size_t(Girth::Neck);
        for (int side = 0; side < (sided ? 2 : 1); ++side) {
            const float k = side_girth(girth, girth_side, g, sided ? side : -1);
            if (k == 0.0f) continue;
            const auto name = [&](const char* n) {
                return sided ? std::string(n) + (side == 0 ? ".L" : ".R") : std::string(n);
            };
            const Vec3 a = J[std::size_t(layout_index(name(sp.a)))], b = J[std::size_t(layout_index(name(sp.b)))];
            const Vec3 ab = b - a;
            const float len2 = math::dot(ab, ab);
            if (len2 < 1e-10f) continue;
            std::array<int, 3> js{-1, -1, -1};
            for (std::size_t i = 0; i < 3; ++i)
                if (sp.joints[i]) js[i] = layout_index(name(sp.joints[i]));
            for (std::uint32_t p = 0; p < A.np; ++p) {
                float w = 0;
                for (std::size_t s = 0; s < 4; ++s) {
                    const int j = int(A.joints[p][s]);
                    if (j == js[0] || j == js[1] || j == js[2]) w += A.weights[p][s];
                }
                if (w <= 0.0f) continue;
                const float t = math::dot(P[p] - a, ab) / len2;
                const float x = (std::abs(t - sp.centre) - sp.flat) / sp.ramp;
                if (x >= 1.0f) continue;
                const float win = x <= 0.0f ? 1.0f : 0.5f + 0.5f * std::cos(3.14159265f * x);
                const Vec3 axis = a + ab * std::clamp(t, 0.0f, 1.0f);
                P[p] = P[p] + (P[p] - axis) * (k * smooth(w / 0.6f) * win);
            }
        }
    }
}


// Bust (Gamut, not MHR): MHR's identity space moves the bust's projection by millimetres, so
// this adds two mounds. Each is centred on the body's own bust point (the most forward surface
// point 5-14 cm off the midline, 2-16 cm above the Chest joint), has a C1 profile (1 - r^2)^2 over
// an ellipse scaled to that point's distance from the midline (rounder below, longer above) and
// pushes forward with a little lift-and-fall and outward spread. Only the front of the torso
// moves: vertices skinned to the arms or the neck, or behind the Chest joint, fade out smoothly.
// Negative values push the same field back, more gently, to flatten the chest.
// kside is {left, right}, already clamped (side_girth).
void apply_bust(const Asset& A, std::array<float, 2> kside, std::vector<Vec3>& P, const std::array<Vec3, kLayoutJoints>& J) {
    if (kside[0] == 0.0f && kside[1] == 0.0f) return;
    const Vec3 chest = J[std::size_t(layout_index("Chest"))];
    const bool left_is_plus_x = J[std::size_t(layout_index("UpperArm.L"))].x > chest.x;
    const auto smooth = [](float x) {
        x = std::clamp(x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    };
    static const std::array<int, 6> kExclude = {layout_index("UpperArm.L"), layout_index("UpperArm.R"),
                                                layout_index("UpperArmTwist.L"), layout_index("UpperArmTwist.R"),
                                                layout_index("Neck"), layout_index("Head")};
    // Surfaces that face down or sideways (the underside of a fold) move less, so a mound never
    // pushes a fold's underside through the skin below it.
    std::vector<Vec3> n;
    position_normals(A, P, n);
    for (int side = 0; side < 2; ++side) {
        const float sx = side == 0 ? 1.0f : -1.0f;
        const float k = kside[std::size_t((sx > 0.0f) == left_is_plus_x ? 0 : 1)];
        if (k == 0.0f) continue;
        std::uint32_t ci = A.np;
        for (std::uint32_t p = 0; p < A.np; ++p) {
            const float ax = (P[p].x - chest.x) * sx;
            if (ax < 0.05f || ax > 0.14f || P[p].y < chest.y + 0.02f || P[p].y > chest.y + 0.16f) continue;
            if (ci == A.np || P[p].z > P[ci].z) ci = p;
        }
        if (ci == A.np) continue;
        const Vec3 c = P[ci];
        const float spread = std::clamp(std::fabs(c.x - chest.x) / 0.095f, 0.7f, 1.4f);
        const float rx = 0.09f * spread, r_up = 0.13f * spread, r_down = 0.095f * spread, rz = 0.2f * spread;
        // The profile uses the straight elliptical distance (smooth). A surface distance in the same
        // metric (Dijkstra on mesh edges, cut at 1.5) gates it: skin below a fold is reachable only
        // through the fold's depth, so its surface distance is much longer than its straight one
        // and the belly under a full bust stays put.
        std::vector<float> dist(A.np, 1.5f);
        using Item = std::pair<float, std::uint32_t>;
        std::priority_queue<Item, std::vector<Item>, std::greater<>> open;
        dist[ci] = 0.0f;
        open.emplace(0.0f, ci);
        while (!open.empty()) {
            const auto [d0, u] = open.top();
            open.pop();
            if (d0 > dist[u]) continue;
            for (std::uint32_t e = A.tri_start[u]; e < A.tri_start[u + 1]; ++e) {
                const std::uint32_t t = A.tri_of[e];
                for (std::size_t k3 = 0; k3 < 3; ++k3) {
                    const std::uint32_t v = A.map[A.tri[3 * t + k3]];
                    if (v == u) continue;
                    const Vec3 dv = P[v] - P[u];
                    const float ry = (P[v].y + P[u].y) * 0.5f > c.y ? r_up : r_down;
                    const float step = std::sqrt((dv.x / rx) * (dv.x / rx) + (dv.y / ry) * (dv.y / ry) + (dv.z / rz) * (dv.z / rz));
                    const float nd = d0 + step;
                    if (nd < dist[v]) {
                        dist[v] = nd;
                        open.emplace(nd, v);
                    }
                }
            }
        }
        for (std::uint32_t p = 0; p < A.np; ++p) {
            const Vec3 q = P[p];
            const float dx = (q.x - c.x) / rx, dy = (q.y - c.y) / (q.y > c.y ? r_up : r_down);
            const float dz = (q.z - c.z) / rz;
            const float r2 = dx * dx + dy * dy;
            if (r2 >= 1.0f) continue;
            const float gate = 1.0f - smooth((dist[p] - std::sqrt(r2 + dz * dz)) / 0.3f);
            if (gate <= 0.0f) continue;
            float w = 0;
            for (std::size_t s = 0; s < 4; ++s) {
                const int j = int(A.joints[p][s]);
                if (std::find(kExclude.begin(), kExclude.end(), j) != kExclude.end()) w += A.weights[p][s];
            }
            const float mask = (1.0f - smooth(w / 0.35f)) * smooth((q.z - chest.z) / 0.06f) * smooth((n[p].z + 0.1f) / 0.6f);
            if (mask <= 0.0f) continue;
            const float f = (1.0f - r2) * (1.0f - r2) * mask * gate;
            // 6 cm forward at the 0.5 clamp; flattening is gentler (1.8 cm back at -0.3).
            const float d = (k > 0.0f ? 0.12f : 0.06f) * k * f;
            P[p] = q + Vec3{sx * 0.15f * std::max(0.0f, d) * std::max(0.0f, dx), 0.0f, d};
        }
    }
}

} // namespace

Body generate(const Params& params) {
    const auto t0 = std::chrono::steady_clock::now();
    const Asset& A = asset();
    std::vector<Vec3> P = A.pos;
    for (std::size_t i = 0; i < kIdentityCount; ++i) {
        float c = params.identity[i];
        if (!std::isfinite(c) || c == 0.0f) continue;
        c = std::clamp(c, -5.0f, 5.0f);
        const Shape& sh = A.shapes[i];
        const float k = sh.scale * c;
        for (std::size_t n = 0; n < sh.idx.size(); ++n)
            P[sh.idx[n]] = P[sh.idx[n]] + Vec3{float(sh.d[n][0]), float(sh.d[n][1]), float(sh.d[n][2])} * k;
    }
    std::array<Vec3, kLayoutJoints> J{};
    for (int j = 0; j < kLayoutJoints; ++j) {
        const Regressor& g = A.reg[std::size_t(j)];
        Vec3 p{0, 0, 0};
        for (std::size_t n = 0; n < g.idx.size(); ++n) p = p + P[g.idx[n]] * g.w[n];
        J[std::size_t(j)] = p;
    }
    // Skeletal proportions (MHR model parameters 136..203): exact linear bases for bone
    // lengths, widths and finger phalanges, clamped to MHR's validated limits ...
    std::array<float, kProportionCount> pv{};
    for (std::size_t k = 0; k < kProportionCount; ++k) {
        const float v = params.proportions[k];
        const Proportion& pr = A.props[k];
        pv[k] = std::isfinite(v) ? std::clamp(v, pr.min, pr.max) : 0.0f;
        if (pv[k] == 0.0f) continue;
        const float c = pr.shape.scale * pv[k];
        for (std::size_t n = 0; n < pr.shape.idx.size(); ++n) {
            const auto& d = pr.shape.d[n];
            P[pr.shape.idx[n]] = P[pr.shape.idx[n]] + Vec3{float(d[0]), float(d[1]), float(d[2])} * c;
        }
        for (int j = 0; j < kLayoutJoints; ++j) J[std::size_t(j)] = J[std::size_t(j)] + pr.joint[std::size_t(j)] * pv[k];
    }
    // ... and the hand scale (2^s at each wrist) applied exactly: the hand's joints scale about
    // the wrist and each position by its wrist-subtree skin weight (plus the blend-band residual).
    static const int kHandScale[2] = {proportion_index("l_hands"), proportion_index("r_hands")};
    for (std::size_t side = 0; side < 2; ++side) {
        const float v = kHandScale[side] >= 0 ? pv[std::size_t(kHandScale[side])] : 0.0f;
        if (v == 0.0f) continue;
        const float k = std::exp2(v) - 1.0f;
        const std::string_view suffix = side == 0 ? ".L" : ".R";
        const Vec3 wrist = J[std::size_t(layout_index(side == 0 ? "Hand.L" : "Hand.R"))];
        const std::vector<float>& hw = A.hand_w[side];
        for (std::uint32_t i = 0; i < A.np; ++i)
            if (hw[i] > 0.0f) P[i] = P[i] + (P[i] - wrist) * (k * hw[i]);
        for (std::size_t n = 0; n < A.hand_e_idx[side].size(); ++n)
            P[A.hand_e_idx[side][n]] = P[A.hand_e_idx[side][n]] + A.hand_e[side][n] * k;
        for (int j = 0; j < kLayoutJoints; ++j) {
            const std::string_view jn = kLayout[j].name;
            if (!jn.ends_with(suffix)) continue;
            if (jn.starts_with("Thumb") || jn.starts_with("Index") || jn.starts_with("Middle") || jn.starts_with("Ring") ||
                jn.starts_with("Pinky"))
                J[std::size_t(j)] = wrist + (J[std::size_t(j)] - wrist) * (1.0f + k);
        }
    }
    apply_girths(A, params.girth, params.girth_side, P, J);
    apply_bust(A, {side_girth(params.girth, params.girth_side, std::size_t(Girth::Bust), 0),
                   side_girth(params.girth, params.girth_side, std::size_t(Girth::Bust), 1)},
               P, J);
    float ymin = kInf, ymax = -kInf;
    for (const Vec3& p : P) {
        ymin = std::min(ymin, p.y);
        ymax = std::max(ymax, p.y);
    }
    const float natural = ymax - ymin;
    const float target = params.height_cm > 0 && std::isfinite(params.height_cm)
                             ? std::clamp(params.height_cm, 50.0f, 250.0f) * 0.01f
                             : natural;
    const float s = natural > 1e-6f ? target / natural : 1.0f;
    const auto place = [&](Vec3 p) { return Vec3{p.x * s, (p.y - ymin) * s, p.z * s}; };
    for (Vec3& p : P) p = place(p);
    for (Vec3& p : J) p = place(p);

    Body body;
    body.model = Model::Mimic;
    body.model_scale = s;
    body.joints.resize(kLayoutJoints);
    for (int j = 0; j < kLayoutJoints; ++j) {
        const LayoutJoint& L = kLayout[j];
        Joint& o = body.joints[std::size_t(j)];
        o.name = L.name;
        o.parent = L.parent;
        o.rotation = Quat{L.r[0], L.r[1], L.r[2], L.r[3]};
        o.world_position = J[std::size_t(j)];
        if (L.parent < 0) {
            o.world_rotation = o.rotation;
            o.translation = o.world_position;
        } else {
            const Joint& p = body.joints[std::size_t(L.parent)];
            o.world_rotation = math::normalize(p.world_rotation * o.rotation);
            o.translation = p.world_rotation.conjugate().rotate(o.world_position - p.world_position);
        }
    }
    body.positions.resize(A.nr);
    body.skin_joints.resize(A.nr);
    body.skin_weights.resize(A.nr);
    for (std::uint32_t v = 0; v < A.nr; ++v) {
        const std::uint32_t p = A.map[v];
        body.positions[v] = P[p];
        body.skin_joints[v] = A.joints[p];
        body.skin_weights[v] = A.weights[p];
    }
    body.uvs = A.uv;
    body.indices = A.tri;
    std::vector<Vec3> pn;
    position_normals(A, P, pn);
    body.normals.resize(A.nr);
    for (std::uint32_t v = 0; v < A.nr; ++v) body.normals[v] = pn[A.map[v]];

    // Sockets: the mannequin's sockets carried onto this body. Rotations are the mannequin's
    // (the rest frames are identical); positions are refitted to this surface.
    const StarterRig& S = starter();
    const auto J_of = [&](std::string_view n) { return J[std::size_t(layout_index(n))]; };
    const auto S_of = [&](std::string_view n) { return S.p[std::size_t(layout_index(n))]; };
    const int chest = layout_index("Chest"), hips = layout_index("Hips");
    Vec3 crown{0, -kInf, 0};
    for (const Vec3& p : P)
        if (p.y > crown.y) crown = p;
    const Vec3 eyes = (J_of("Eye.L") + J_of("Eye.R")) * 0.5f;
    const Vec3 eyes_m = (S_of("Eye.L") + S_of("Eye.R")) * 0.5f;
    struct Spec {
        const char* name;
        const char* parent;
        Vec3 t_m;
        Quat r;
    };
    static constexpr float kHeadQ = 0.020750f, kHeadW = 0.999785f;
    const Spec specs[] = {
        {"Socket.Root", nullptr, {0, 0, 0}, {0, 0, 0, 1}},
        {"Socket.Head", "Head", {0, 0.141171f, 0.005862f}, {kHeadQ, 0, 0, kHeadW}},
        {"Socket.Face", "Head", {0, 0.034874f, 0.106517f}, {kHeadQ, 0, 0, kHeadW}},
        {"Socket.Back", "Chest", {0, 0.071664f, -0.075951f}, {-0.058168f, 0, 0, 0.998307f}},
        {"Socket.Hand.L", "Hand.L", {-0.019151f, 0.087266f, -0.016070f}, {0, -0.906308f, 0, 0.422618f}},
        {"Socket.Hand.R", "Hand.R", {0.019151f, 0.087266f, -0.016070f}, {0, 0.906308f, 0, 0.422618f}},
        {"Socket.Hip.L", "Hips", {0.179503f, -0.018789f, -0.006855f}, {0.174019f, 0, 0, 0.984742f}},
        {"Socket.Hip.R", "Hips", {-0.179503f, -0.018789f, -0.006855f}, {0.174019f, 0, 0, 0.984742f}},
    };
    const float k_head = (crown.y - eyes.y) / std::max(1e-3f, (S_of("Head").y + 0.141171f) - eyes_m.y);
    const float k_body = target / 1.80f;
    for (const Spec& sp : specs) {
        Socket so;
        so.name = sp.name;
        so.rotation = sp.r;
        if (!sp.parent) {
            body.sockets.push_back(std::move(so));
            continue;
        }
        const int pj = layout_index(sp.parent);
        so.parent = pj;
        const Joint& pjnt = body.joints[std::size_t(pj)];
        const Vec3 m_world = S.p[std::size_t(pj)] + S.q[std::size_t(pj)].rotate(sp.t_m);
        Vec3 w;
        const std::string_view n = sp.name;
        if (n == "Socket.Head") {
            w = Vec3{0, crown.y, crown.z};
        } else if (n == "Socket.Face") {
            w = eyes + (m_world - eyes_m) * k_head;
            w.x = 0;
        } else if (n == "Socket.Back") {
            // On the back surface at the mannequin's relative height.
            const float y = pjnt.world_position.y + (m_world.y - S.p[std::size_t(chest)].y) * k_body;
            float zmin = kInf;
            for (std::uint32_t p = 0; p < A.np; ++p)
                if (std::fabs(P[p].x) < 0.06f * s && std::fabs(P[p].y - y) < 0.02f * s) zmin = std::min(zmin, P[p].z);
            w = Vec3{0, y, std::isfinite(zmin) ? zmin : pjnt.world_position.z - 0.1f * s};
        } else if (n.starts_with("Socket.Hand")) {
            const std::string side = std::string(n.substr(n.size() - 2)); // ".L" / ".R"
            const float k = len(J_of("Middle1" + side) - J_of("Hand" + side)) /
                            std::max(1e-4f, len(S_of("Middle1" + side) - S_of("Hand" + side)));
            w = pjnt.world_position + pjnt.world_rotation.rotate(sp.t_m * k);
        } else { // hips: on the side of the pelvis
            const float side = sp.t_m.x > 0 ? 1.0f : -1.0f;
            const float y = pjnt.world_position.y + (m_world.y - S.p[std::size_t(hips)].y) * k_body;
            float xmax = 0;
            for (std::uint32_t p = 0; p < A.np; ++p) {
                const int j = A.joints[p][0];
                const std::string_view jn = kLayout[j].name;
                if (jn != "Hips" && !jn.starts_with("UpperLeg")) continue;
                if (std::fabs(P[p].y - y) < 0.02f * s && P[p].x * side > xmax) xmax = P[p].x * side;
            }
            w = Vec3{side * xmax, y, pjnt.world_position.z + (m_world.z - S.p[std::size_t(hips)].z) * k_body};
        }
        so.translation = pjnt.world_rotation.conjugate().rotate(w - pjnt.world_position);
        body.sockets.push_back(std::move(so));
    }

    body.height_m = target;
    body.params.height_cm = target * 100.0f;
    body.stats.vertices = A.nr;
    body.stats.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return body;
}

} // namespace mimic
} // namespace gamut::anatomy
