// SPDX-License-Identifier: Apache-2.0
// MIMIC face joints (ADR-1122): a joint-based face rig on top of the 60-joint layout.
//
// Each joint sits under one MediaPipe canonical landmark of this face (mimic_fit.hpp), pushed into
// the skin along its normal, oriented like the Head joint and parented to Head or Jaw. Its skin
// weight is a C1 bump (1 - t^2)^2 of the distance to the joint, scaled by the face's width, carved
// out of the weight of its parent, Head (upper face, upper lip, lip corners) or Jaw (lower lip, chin,
// jaw line), so the rest pose is unchanged and the body, head and jaw pose as before.
#include "gamut/anatomy/mimic.hpp"
#include "gamut/anatomy/mimic_fit.hpp"
#include "mesh_build_internal.hpp"

#include <algorithm>
#include <cmath>

namespace gamut::anatomy::mimic {
namespace {

using math::Quat;
using math::Vec3;

enum class Pool : std::uint8_t { Head, Jaw };

struct FaceJointDef {
    std::string_view name;
    std::uint16_t left, right; // MediaPipe canonical landmarks (subject's left, right); right == left: centre
    Pool pool;
    float radius_mm, depth_mm;
};

// Radii are for a face 96 mm across the outer eye corners and scale with it.
constexpr FaceJointDef kDefs[] = {
    {"Forehead", 151, 151, Pool::Head, 60, 4},
    {"NoseBridge", 6, 6, Pool::Head, 24, 3},
    {"NoseTip", 1, 1, Pool::Head, 20, 4},
    {"UpperLip", 0, 0, Pool::Head, 18, 3},
    {"UpperLipInner", 13, 13, Pool::Head, 10, 2},
    {"LowerLip", 17, 17, Pool::Jaw, 18, 3},
    {"LowerLipInner", 14, 14, Pool::Jaw, 10, 2},
    {"Chin", 199, 199, Pool::Jaw, 32, 6},
    {"ForeheadSide", 299, 69, Pool::Head, 44, 4},
    {"BrowInner", 336, 107, Pool::Head, 36, 4},
    {"BrowMid", 334, 105, Pool::Head, 36, 4},
    {"BrowOuter", 300, 70, Pool::Head, 36, 4},
    {"UpperLid", 386, 159, Pool::Head, 14, 1.5f},
    {"LowerLid", 374, 145, Pool::Head, 14, 1.5f},
    {"UpperLidInner", 384, 157, Pool::Head, 12, 1.5f},
    {"UpperLidOuter", 388, 161, Pool::Head, 12, 1.5f},
    {"LowerLidInner", 381, 154, Pool::Head, 12, 1.5f},
    {"LowerLidOuter", 390, 163, Pool::Head, 12, 1.5f},
    {"EyeInner", 362, 133, Pool::Head, 10, 2},
    {"EyeOuter", 263, 33, Pool::Head, 12, 2},
    {"Cheek", 330, 101, Pool::Head, 40, 6},
    {"CheekPuff", 425, 205, Pool::Head, 40, 8},
    {"Nostril", 294, 64, Pool::Head, 14, 3},
    {"Nasolabial", 410, 186, Pool::Head, 20, 4},
    {"UpperLipSide", 267, 37, Pool::Head, 16, 3},
    {"LipCorner", 291, 61, Pool::Head, 14, 3},
    {"MouthSide", 432, 212, Pool::Head, 22, 5},
    {"LowerLipSide", 314, 84, Pool::Jaw, 16, 3},
    {"ChinSide", 377, 148, Pool::Jaw, 28, 5},
    {"Jawline", 397, 172, Pool::Jaw, 50, 8},
};

// The detail tier (ADR-1135, FaceJointOptions::detail): a second lip ring (outer and inner lip
// between the existing joints), the inner lip corners, cheekbone, lower cheek, temple, nose wing,
// lid crease, under-eye, glabella, philtrum, chin tip and jaw angle.
constexpr FaceJointDef kDetailDefs[] = {
    {"Glabella", 9, 9, Pool::Head, 22, 3},
    {"Philtrum", 164, 164, Pool::Head, 12, 2},
    {"ChinTip", 152, 152, Pool::Jaw, 24, 5},
    {"UpperLipOuter", 270, 40, Pool::Head, 12, 2.5f},
    {"LowerLipOuter", 321, 91, Pool::Jaw, 12, 2.5f},
    {"UpperLipInnerSide", 311, 81, Pool::Head, 9, 1.5f},
    {"LowerLipInnerSide", 402, 178, Pool::Jaw, 9, 1.5f},
    {"LipCornerInner", 308, 78, Pool::Head, 9, 2},
    {"CheekBone", 352, 123, Pool::Head, 30, 5},
    {"CheekLow", 367, 138, Pool::Head, 30, 6},
    {"Temple", 389, 162, Pool::Head, 30, 4},
    {"NoseSide", 456, 236, Pool::Head, 12, 2},
    {"LidCrease", 257, 27, Pool::Head, 12, 1.5f},
    {"UnderEye", 450, 230, Pool::Head, 16, 2.5f},
    {"JawAngle", 365, 136, Pool::Jaw, 34, 7},
};

std::vector<std::string> def_names(std::span<const FaceJointDef> defs) {
    std::vector<std::string> v;
    for (const FaceJointDef& d : defs) {
        if (d.left == d.right) {
            v.emplace_back(d.name);
        } else {
            v.push_back(std::string(d.name) + ".L");
            v.push_back(std::string(d.name) + ".R");
        }
    }
    return v;
}

struct Placed {
    std::string name;
    Pool pool;
    Vec3 at;
    float radius;
};

std::vector<Placed> layout(const Body& body, float radius_scale, bool detail, float* face_width) {
    const auto anchors = photo_landmarks();
    const std::size_t nr = body.positions.size();
    const auto surface = [&](std::uint16_t k, Vec3& n) {
        const LandmarkAnchor& a = anchors[k];
        Vec3 p{};
        n = {};
        for (int i = 0; i < 3; ++i) {
            const std::uint32_t v = a.vertex[std::size_t(i)];
            if (v >= nr) continue;
            p = p + body.positions[v] * a.weight[std::size_t(i)];
            if (v < body.normals.size()) n = n + body.normals[v] * a.weight[std::size_t(i)];
        }
        const float l = math::length(n);
        n = l > 1e-6f ? n * (1.0f / l) : Vec3{0, 0, 1};
        return p;
    };
    Vec3 n;
    const float width = math::length(surface(263, n) - surface(33, n));
    if (face_width) *face_width = width;
    const float s = std::clamp(width / 0.096f, 0.6f, 1.6f) * 0.001f;
    std::vector<Placed> out;
    std::vector<FaceJointDef> defs(std::begin(kDefs), std::end(kDefs));
    if (detail) defs.insert(defs.end(), std::begin(kDetailDefs), std::end(kDetailDefs));
    for (const FaceJointDef& d : defs) {
        const bool centre = d.left == d.right;
        for (int side = 0; side < (centre ? 1 : 2); ++side) {
            const Vec3 p = surface(side ? d.right : d.left, n);
            std::string name(d.name);
            if (!centre) name += side ? ".R" : ".L";
            out.push_back({std::move(name), d.pool, p - n * (d.depth_mm * s), d.radius_mm * s * radius_scale});
        }
    }
    return out;
}

} // namespace

std::span<const std::string_view> face_joint_names() noexcept {
    static const std::vector<std::string> owned = def_names(kDefs);
    static const std::vector<std::string_view> names(owned.begin(), owned.end());
    return names;
}

std::span<const std::string_view> detail_face_joint_names() noexcept {
    static const std::vector<std::string> owned = def_names(kDetailDefs);
    static const std::vector<std::string_view> names(owned.begin(), owned.end());
    return names;
}

bool has_face_joints(const Body& body) { return build::joint_index(body, face_joint_names().front()) >= 0; }

FaceJointResult add_face_joints(Body& body, const FaceJointOptions& options) {
    FaceJointResult r;
    if (body.model != Model::Mimic) return r.error = "face joints need a MIMIC body", r;
    if (body.subdivision != 0) return r.error = "add face joints on the cage, before subdivide()", r;
    if (has_face_joints(body)) return r.error = "the body already has face joints", r;
    const int head = build::joint_index(body, "Head"), jaw = build::joint_index(body, "Jaw");
    if (head < 0 || jaw < 0) return r.error = "the body has no Head or Jaw joint", r;
    const std::size_t nv = body.positions.size();
    if (body.skin_joints.size() != nv || body.skin_weights.size() != nv || body.normals.size() != nv)
        return r.error = "the body's vertex streams differ in length", r;
    const std::size_t count = face_joint_names().size() + (options.detail ? detail_face_joint_names().size() : 0);
    if (body.joints.size() + count > kMaxBodyJoints) return r.error = "too many joints", r;

    const float radius_scale = std::clamp(std::isfinite(options.radius) ? options.radius : 1.0f, 0.25f, 3.0f);
    const float strength = std::clamp(std::isfinite(options.strength) ? options.strength : 1.0f, 0.0f, 1.0f);
    const std::vector<Placed> placed = layout(body, radius_scale, options.detail, &r.face_width);

    // Joints: oriented like the Head joint, children of Head or Jaw.
    const std::size_t first = body.joints.size();
    const Quat head_rot = body.joints[std::size_t(head)].world_rotation;
    for (const Placed& p : placed) {
        Joint j;
        j.name = p.name;
        j.parent = p.pool == Pool::Jaw ? jaw : head;
        const Joint& par = body.joints[std::size_t(j.parent)];
        j.world_position = p.at;
        j.world_rotation = head_rot;
        j.rotation = math::normalize(par.world_rotation.conjugate() * head_rot);
        j.translation = par.world_rotation.conjugate().rotate(p.at - par.world_position);
        body.joints.push_back(std::move(j));
    }

    // Vertices that must stay rigid on their joints: teeth, gums, tongue, the mouth bag and the
    // eyeball (the eyeball already follows the eye joints; teeth behind the lips must not).
    std::vector<char> rigid(nv, 0);
    for (const BodyPart& part : body.parts) {
        const std::string_view n = part.name;
        if (!(n.starts_with("teeth") || n.starts_with("gum") || n == "tongue" || n == "mouth_bag" || n == "eye_sclera" ||
              n == "eye_iris" || n == "eye_pupil" || n == "eye_cornea"))
            continue;
        const std::size_t a = std::min<std::size_t>(part.first_index, body.indices.size());
        const std::size_t b = std::min<std::size_t>(a + part.index_count, body.indices.size());
        for (std::size_t i = a; i < b; ++i)
            if (body.indices[i] < nv) rigid[body.indices[i]] = 1;
    }

    Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    for (const Placed& p : placed) {
        lo = {std::min(lo.x, p.at.x - p.radius), std::min(lo.y, p.at.y - p.radius), std::min(lo.z, p.at.z - p.radius)};
        hi = {std::max(hi.x, p.at.x + p.radius), std::max(hi.y, p.at.y + p.radius), std::max(hi.z, p.at.z + p.radius)};
    }
    std::vector<float> k(placed.size());
    for (std::size_t v = 0; v < nv; ++v) {
        if (rigid[v]) continue;
        const Vec3 P = body.positions[v];
        if (P.x < lo.x || P.y < lo.y || P.z < lo.z || P.x > hi.x || P.y > hi.y || P.z > hi.z) continue;
        float wh = 0, wj = 0;
        for (int s = 0; s < kSkinInfluences; ++s) {
            const int j = body.skin_joints[v][std::size_t(s)];
            const float w = body.skin_weights[v][std::size_t(s)];
            if (j == head) wh += w;
            if (j == jaw) wj += w;
        }
        if (wh + wj <= 1e-5f) continue;
        float dh = 0, dj = 0;
        bool any = false;
        for (std::size_t i = 0; i < placed.size(); ++i) {
            const float t2 = math::dot(P - placed[i].at, P - placed[i].at) / (placed[i].radius * placed[i].radius);
            k[i] = t2 < 1.0f ? (1.0f - t2) * (1.0f - t2) : 0.0f;
            if (k[i] <= 0) continue;
            any = true;
            const Pool pool = placed[i].pool;
            if (pool == Pool::Head) dh += k[i];
            if (pool == Pool::Jaw) dj += k[i];
        }
        if (!any) continue;
        const float take_h = wh * std::min(dh, 1.0f) * strength, take_j = wj * std::min(dj, 1.0f) * strength;
        // Every influence on this vertex, then the heaviest four, renormalised.
        std::vector<std::pair<float, std::uint16_t>> inf;
        for (int s = 0; s < kSkinInfluences; ++s) {
            const int j = body.skin_joints[v][std::size_t(s)];
            const float w = body.skin_weights[v][std::size_t(s)];
            if (w > 0 && j != head && j != jaw) inf.emplace_back(w, std::uint16_t(j));
        }
        if (wh - take_h > 0) inf.emplace_back(wh - take_h, std::uint16_t(head));
        if (wj - take_j > 0) inf.emplace_back(wj - take_j, std::uint16_t(jaw));
        for (std::size_t i = 0; i < placed.size(); ++i) {
            if (k[i] <= 0) continue;
            float w = 0;
            const Pool pool = placed[i].pool;
            if (pool == Pool::Head && dh > 0) w = take_h * k[i] / dh;
            if (pool == Pool::Jaw && dj > 0) w = take_j * k[i] / dj;
            if (w > 0) inf.emplace_back(w, std::uint16_t(first + i));
        }
        // Over kSkinInfluences (8, ADR-1132), the lightest face joint folds back into its parent (Head or Jaw),
        // which keeps the Head:Jaw split, so body and jaw poses skin exactly as without the rig;
        // only when no face joint is left is the lightest influence dropped.
        const auto parent_of = [&](std::uint16_t j) { return std::uint16_t(body.joints[j].parent); };
        while (inf.size() > std::size_t(kSkinInfluences)) {
            std::sort(inf.begin(), inf.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            std::size_t fold = inf.size();
            for (std::size_t i = inf.size(); i-- > 0;)
                if (inf[i].second >= first) {
                    fold = i;
                    break;
                }
            if (fold == inf.size()) {
                r.dropped_weight = std::max(r.dropped_weight, inf.back().first);
                inf.pop_back();
                continue;
            }
            const std::uint16_t par = parent_of(inf[fold].second);
            const float w = inf[fold].first;
            inf.erase(inf.begin() + std::ptrdiff_t(fold));
            auto it = std::find_if(inf.begin(), inf.end(), [&](const auto& e) { return e.second == par; });
            if (it != inf.end()) it->first += w;
            else inf.emplace_back(w, par);
            r.folded_weight = std::max(r.folded_weight, w);
        }
        std::sort(inf.begin(), inf.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        float sum = 0;
        for (const auto& e : inf) sum += e.first;
        if (sum <= 0) continue;
        SkinJoints js{};
        SkinWeights ws{};
        for (std::size_t i = 0; i < inf.size(); ++i) js[i] = inf[i].second, ws[i] = inf[i].first / sum;
        body.skin_joints[v] = js;
        body.skin_weights[v] = ws;
        bool bound = false;
        for (const auto& e : inf) bound |= e.second >= first;
        r.vertices += bound ? 1u : 0u;
    }
    r.joints = std::uint32_t(placed.size());
    return r;
}

namespace {

// Dense symmetric positive definite solve (Cholesky), in double.
struct Cholesky {
    std::size_t n{0};
    std::vector<double> L;
    bool factor(std::vector<double> A, std::size_t size) {
        n = size;
        L.assign(n * n, 0.0);
        for (std::size_t j = 0; j < n; ++j) {
            double d = A[j * n + j];
            for (std::size_t k = 0; k < j; ++k) d -= L[j * n + k] * L[j * n + k];
            if (d <= 0) return false;
            L[j * n + j] = std::sqrt(d);
            for (std::size_t i = j + 1; i < n; ++i) {
                double v = A[i * n + j];
                for (std::size_t k = 0; k < j; ++k) v -= L[i * n + k] * L[j * n + k];
                L[i * n + j] = v / L[j * n + j];
            }
        }
        return true;
    }
    void solve(std::vector<double>& b) const {
        for (std::size_t i = 0; i < n; ++i) {
            double v = b[i];
            for (std::size_t k = 0; k < i; ++k) v -= L[i * n + k] * b[k];
            b[i] = v / L[i * n + i];
        }
        for (std::size_t i = n; i-- > 0;) {
            double v = b[i];
            for (std::size_t k = i + 1; k < n; ++k) v -= L[k * n + i] * b[k];
            b[i] = v / L[i * n + i];
        }
    }
};

// The linear model of a face pose: per bone (the face joints, then Jaw, Eye.L, Eye.R) a world
// translation (face joints only) and a small world rotation vector about its rest position; a
// vertex moves by sum_b w_vb (t_b + omega_b x (p_v - c_b)). Jaw's weight includes its face
// children's, so a jaw turn carries the lower lip joints as skinning does.
struct FaceModel {
    std::vector<int> bones;                // joint indices
    std::vector<int> col;                  // first unknown of each bone
    std::vector<char> moves;               // bone has translation unknowns
    std::vector<Vec3> pivot;
    std::size_t unknowns{0}, face{0};      // face = number of face joints (bones [0, face))
    std::size_t tongue_first{0}, tongue{0}; // tongue joints (ADR-1134): bones [tongue_first, +tongue)
    std::vector<char> jaw_child;           // bone hangs under Jaw: its motion is on top of the jaw's
    std::vector<std::uint32_t> vertices;   // vertices any bone moves
    std::vector<std::uint32_t> start;      // CSR into (bone, weight) per vertex
    std::vector<std::pair<std::uint16_t, float>> entries;
};

FaceModel face_model(const Body& body) {
    FaceModel m;
    std::vector<int> bone_of(body.joints.size(), -1);
    const auto add_bone = [&](int j, bool moves) {
        bone_of[std::size_t(j)] = int(m.bones.size());
        m.bones.push_back(j);
        m.col.push_back(int(m.unknowns));
        m.moves.push_back(moves ? 1 : 0);
        m.pivot.push_back(body.joints[std::size_t(j)].world_position);
        m.unknowns += moves ? 6 : 3;
    };
    for (const std::string_view n : face_joint_names()) {
        const int j = build::joint_index(body, n);
        if (j < 0) return {};
        add_bone(j, true);
    }
    if (build::joint_index(body, detail_face_joint_names().front()) >= 0)
        for (const std::string_view n : detail_face_joint_names()) {
            const int j = build::joint_index(body, n);
            if (j < 0) return {};
            add_bone(j, true);
        }
    m.face = m.bones.size();
    const int jaw = build::joint_index(body, "Jaw");
    if (jaw < 0) return {};
    add_bone(jaw, true); // a turn about the TMJ is a turn about Jaw plus a move
    for (const char* e : {"Eye.L", "Eye.R"})
        if (const int j = build::joint_index(body, e); j >= 0) add_bone(j, false);
    // The tongue chain (ADR-1131), when rigged: each joint moves and turns on top of the jaw.
    m.tongue_first = m.bones.size();
    if (build::joint_index(body, "TongueRoot") >= 0)
        for (const std::string_view n : tongue_joint_names())
            if (const int j = build::joint_index(body, n); j >= 0) add_bone(j, true);
    m.tongue = m.bones.size() - m.tongue_first;
    const int jaw_bone = bone_of[std::size_t(jaw)];
    m.jaw_child.assign(m.bones.size(), 0);
    for (std::size_t bb = 0; bb < m.bones.size(); ++bb) {
        if (int(bb) == jaw_bone) continue;
        for (int a = body.joints[std::size_t(m.bones[bb])].parent; a >= 0; a = body.joints[std::size_t(a)].parent)
            if (a == jaw) {
                m.jaw_child[bb] = 1;
                break;
            }
    }
    m.start.push_back(0);
    for (std::size_t v = 0; v < body.positions.size(); ++v) {
        const std::size_t before = m.entries.size();
        float jw = 0;
        for (std::size_t k = 0; k < kSkinInfluences; ++k) {
            const int j = body.skin_joints[v][k];
            const float w = body.skin_weights[v][k];
            if (w <= 0) continue;
            const int bb = bone_of[std::size_t(j)];
            if (bb >= 0 && bb != jaw_bone) m.entries.emplace_back(std::uint16_t(bb), w);
            if (j == jaw || (bb >= 0 && m.jaw_child[std::size_t(bb)])) jw += w;
        }
        if (jw > 0) m.entries.emplace_back(std::uint16_t(jaw_bone), jw);
        if (m.entries.size() == before) continue;
        m.vertices.push_back(std::uint32_t(v));
        m.start.push_back(std::uint32_t(m.entries.size()));
    }
    return m;
}

// The sparse Jacobian row of axis a at vertex q: (unknown, value) pairs.
std::size_t jacobian_row(const FaceModel& m, const Body& body, std::size_t q, int a, std::array<std::pair<std::size_t, double>, 64>& row) {
    std::size_t cnt = 0;
    const Vec3 p = body.positions[m.vertices[q]];
    for (std::uint32_t e = m.start[q]; e < m.start[q + 1] && cnt + 3 <= row.size(); ++e) {
        const auto [bone, w] = m.entries[e];
        std::size_t c = std::size_t(m.col[bone]);
        if (m.moves[bone]) row[cnt++] = {c + std::size_t(a), double(w)}, c += 3;
        const Vec3 r = p - m.pivot[bone];
        // omega x r = -[r]x omega.
        const double rx[3][3] = {{0, r.z, -r.y}, {-r.z, 0, r.x}, {r.y, -r.x, 0}};
        for (int bcol = 0; bcol < 3; ++bcol)
            if (rx[a][bcol] != 0) row[cnt++] = {c + std::size_t(bcol), double(w) * rx[a][bcol]};
    }
    return cnt;
}

} // namespace

std::vector<FaceJointShape> face_joint_shapes(const Body& body, std::span<const Expression> shapes, float smoothing) {
    std::vector<FaceJointShape> out;
    if (!has_face_joints(body)) return out;
    const FaceModel m = face_model(body);
    if (m.bones.empty()) return out;
    const std::size_t n = m.unknowns;
    // Normal matrix over every vertex a bone moves (vertices that should stay still count too).
    std::vector<double> A(n * n, 0.0);
    std::array<std::pair<std::size_t, double>, 64> row{};
    for (std::size_t q = 0; q < m.vertices.size(); ++q)
        for (int a = 0; a < 3; ++a) {
            const std::size_t cnt = jacobian_row(m, body, q, a, row);
            for (std::size_t i = 0; i < cnt; ++i)
                for (std::size_t k = 0; k < cnt; ++k) A[row[i].first * n + row[k].first] += row[i].second * row[k].second;
        }
    // Scale-free ridge: each unknown is damped by `smoothing` times its own diagonal.
    const double lam = std::clamp(double(std::isfinite(smoothing) ? smoothing : 1e-3f), 0.0, 1.0);
    double mean_diag = 0;
    for (std::size_t i = 0; i < n; ++i) mean_diag += A[i * n + i] / double(n);
    for (std::size_t i = 0; i < n; ++i) A[i * n + i] += lam * A[i * n + i] + 1e-12 * mean_diag + 1e-18;
    Cholesky ch;
    if (!ch.factor(A, n)) return out;
    std::vector<std::int32_t> local(body.positions.size(), -1);
    for (std::size_t q = 0; q < m.vertices.size(); ++q) local[m.vertices[q]] = std::int32_t(q);
    const int jaw_bone = int(m.face);
    for (const Expression& e : shapes) {
        std::vector<Vec3> delta(m.vertices.size(), Vec3{});
        double total = 0, outside = 0;
        for (std::size_t i = 0; i < e.indices.size() && i < e.position_deltas.size(); ++i) {
            const Vec3 d = e.position_deltas[i];
            total += double(math::dot(d, d));
            const std::int32_t q = e.indices[i] < local.size() ? local[e.indices[i]] : -1;
            if (q < 0) outside += double(math::dot(d, d));
            else delta[std::size_t(q)] = d;
        }
        std::vector<double> b(n, 0.0);
        for (std::size_t q = 0; q < m.vertices.size(); ++q) {
            const double da[3] = {delta[q].x, delta[q].y, delta[q].z};
            if (da[0] == 0 && da[1] == 0 && da[2] == 0) continue;
            for (int a = 0; a < 3; ++a) {
                const std::size_t cnt = jacobian_row(m, body, q, a, row);
                for (std::size_t i = 0; i < cnt; ++i) b[row[i].first] += row[i].second * da[a];
            }
        }
        ch.solve(b);
        FaceJointShape s;
        s.name = std::string(e.name);
        s.translation.resize(m.face);
        s.rotation.resize(m.face);
        for (std::size_t i = 0; i < m.face; ++i) {
            const std::size_t c = std::size_t(m.col[i]);
            s.translation[i] = Vec3{float(b[c]), float(b[c + 1]), float(b[c + 2])};
            s.rotation[i] = Vec3{float(b[c + 3]), float(b[c + 4]), float(b[c + 5])};
        }
        const auto rot_of = [&](std::size_t bone) {
            const std::size_t c = std::size_t(m.col[bone]) + (m.moves[bone] ? 3u : 0u);
            return Vec3{float(b[c]), float(b[c + 1]), float(b[c + 2])};
        };
        s.jaw_rotation = rot_of(std::size_t(jaw_bone));
        {
            const std::size_t c = std::size_t(m.col[std::size_t(jaw_bone)]);
            s.jaw_translation = Vec3{float(b[c]), float(b[c + 1]), float(b[c + 2])};
        }
        if (m.face + 1 < m.tongue_first) s.eye_rotation[0] = rot_of(m.face + 1);
        if (m.face + 2 < m.tongue_first) s.eye_rotation[1] = rot_of(m.face + 2);
        for (std::size_t i = 0; i < m.tongue; ++i) {
            const std::size_t c = std::size_t(m.col[m.tongue_first + i]);
            s.tongue_translation.push_back(Vec3{float(b[c]), float(b[c + 1]), float(b[c + 2])});
            s.tongue_rotation.push_back(Vec3{float(b[c + 3]), float(b[c + 4]), float(b[c + 5])});
        }
        // Fit error over every vertex either side moves.
        double err = outside;
        float worst = 0;
        for (std::size_t i = 0; i < e.indices.size() && i < e.position_deltas.size(); ++i)
            if (e.indices[i] >= local.size() || local[e.indices[i]] < 0) worst = std::max(worst, math::length(e.position_deltas[i]));
        for (std::size_t q = 0; q < m.vertices.size(); ++q) {
            double f[3] = {0, 0, 0};
            for (int a = 0; a < 3; ++a) {
                const std::size_t cnt = jacobian_row(m, body, q, a, row);
                for (std::size_t i = 0; i < cnt; ++i) f[a] += row[i].second * b[row[i].first];
            }
            const Vec3 d = Vec3{float(f[0]), float(f[1]), float(f[2])} - delta[q];
            err += double(math::dot(d, d));
            worst = std::max(worst, math::length(d));
        }
        s.max_error = worst;
        s.captured = total > 0 ? float(std::max(0.0, 1.0 - std::sqrt(err / total))) : 1.0f;
        out.push_back(std::move(s));
    }
    return out;
}

Pose face_joint_pose(const Body& body, std::span<const FaceJointShape> shapes, std::span<const float> weights) {
    Pose p;
    const std::size_t nj = body.joints.size();
    p.rotation.resize(nj);
    p.translation.resize(nj);
    p.world_position.resize(nj);
    for (std::size_t j = 0; j < nj; ++j) p.rotation[j] = body.joints[j].rotation, p.translation[j] = body.joints[j].translation;
    const FaceModel m = face_model(body);
    // World motion per bone (move t, turn omega about its rest position), summed over the shapes.
    std::vector<Vec3> t(m.bones.size(), Vec3{}), om(m.bones.size(), Vec3{});
    for (std::size_t s = 0; s < shapes.size() && s < weights.size(); ++s) {
        const float w = std::isfinite(weights[s]) ? weights[s] : 0.0f;
        const FaceJointShape& sh = shapes[s];
        if (w == 0 || sh.translation.size() != m.face || sh.rotation.size() != m.face) continue;
        for (std::size_t i = 0; i < m.face; ++i) t[i] = t[i] + sh.translation[i] * w, om[i] = om[i] + sh.rotation[i] * w;
        if (m.bones.size() > m.face) om[m.face] = om[m.face] + sh.jaw_rotation * w, t[m.face] = t[m.face] + sh.jaw_translation * w;
        for (std::size_t e = 0; e < 2 && m.face + 1 + e < m.tongue_first; ++e) om[m.face + 1 + e] = om[m.face + 1 + e] + sh.eye_rotation[e] * w;
        for (std::size_t i = 0; i < m.tongue && i < sh.tongue_translation.size() && i < sh.tongue_rotation.size(); ++i) {
            t[m.tongue_first + i] = t[m.tongue_first + i] + sh.tongue_translation[i] * w;
            om[m.tongue_first + i] = om[m.tongue_first + i] + sh.tongue_rotation[i] * w;
        }
    }
    const auto turn = [](Vec3 w) {
        const float ang = math::length(w);
        return ang > 1e-9f ? Quat::axis_angle(w, ang) : Quat{};
    };
    // Target world transforms: own motion about the rest position, then the jaw's for bones under
    // it (the linear model's frame); then local transforms by forward kinematics.
    std::vector<int> bone_of(nj, -1);
    for (std::size_t bb = 0; bb < m.bones.size(); ++bb) bone_of[std::size_t(m.bones[bb])] = int(bb);
    const bool has_jaw = m.bones.size() > m.face;
    const Quat jaw_turn = has_jaw ? turn(om[m.face]) : Quat{};
    const Vec3 jaw_c = has_jaw ? m.pivot[m.face] : Vec3{}, jaw_t = has_jaw ? t[m.face] : Vec3{};
    std::vector<Quat> wr(nj);
    for (std::size_t j = 0; j < nj; ++j) {
        const int par = body.joints[j].parent;
        const Quat pr = par < 0 ? Quat{} : wr[std::size_t(par)];
        const Vec3 pp = par < 0 ? Vec3{} : p.world_position[std::size_t(par)];
        const int bb = bone_of[j];
        if (bb < 0) {
            wr[j] = par < 0 ? p.rotation[j] : pr * p.rotation[j];
            p.world_position[j] = par < 0 ? p.translation[j] : pp + pr.rotate(p.translation[j]);
            continue;
        }
        const Joint& J = body.joints[j];
        Quat R = turn(om[std::size_t(bb)]) * J.world_rotation;
        Vec3 P = J.world_position + t[std::size_t(bb)];
        if (m.jaw_child[std::size_t(bb)]) R = jaw_turn * R, P = jaw_c + jaw_t + jaw_turn.rotate(P - jaw_c);
        p.rotation[j] = math::normalize(pr.conjugate() * R);
        p.translation[j] = pr.conjugate().rotate(P - pp);
        wr[j] = par < 0 ? p.rotation[j] : pr * p.rotation[j];
        p.world_position[j] = par < 0 ? p.translation[j] : pp + pr.rotate(p.translation[j]);
    }
    p.name = "face";
    return p;
}

std::span<const std::string_view> tongue_joint_names() noexcept {
    static constexpr std::string_view kNames[] = {"TongueRoot", "Tongue1", "Tongue2", "TongueTip"};
    return kNames;
}

TongueJointResult add_tongue_joints(Body& body) {
    TongueJointResult r;
    if (body.model != Model::Mimic) return r.error = "tongue joints need a MIMIC body", r;
    if (body.subdivision != 0) return r.error = "add tongue joints on the cage, before subdivide()", r;
    if (build::joint_index(body, "TongueRoot") >= 0) return r.error = "the body already has tongue joints", r;
    const int jaw = build::joint_index(body, "Jaw"), head = build::joint_index(body, "Head");
    if (jaw < 0 || head < 0) return r.error = "the body has no Jaw or Head joint", r;
    const std::size_t nv = body.positions.size();
    if (body.skin_joints.size() != nv || body.skin_weights.size() != nv) return r.error = "the body's vertex streams differ in length", r;
    if (body.joints.size() + 4 > kMaxBodyJoints) return r.error = "too many joints", r;
    std::vector<std::uint32_t> verts;
    for (const BodyPart& part : body.parts) {
        if (part.name != "tongue") continue;
        const std::size_t a = std::min<std::size_t>(part.first_index, body.indices.size());
        const std::size_t b = std::min<std::size_t>(a + part.index_count, body.indices.size());
        for (std::size_t i = a; i < b; ++i)
            if (body.indices[i] < nv) verts.push_back(body.indices[i]);
    }
    std::sort(verts.begin(), verts.end());
    verts.erase(std::unique(verts.begin(), verts.end()), verts.end());
    if (verts.size() < 8) return r.error = "the body has no tongue", r;
    // The tongue's axis: front to back along the face's forward direction (+Z, glTF), in its
    // midline (x of the centroid), at mid height of each cross-section.
    const Vec3 fwd{0, 0, 1};
    float z0 = 1e9f, z1 = -1e9f;
    Vec3 c{};
    for (const std::uint32_t v : verts) {
        const float z = math::dot(body.positions[v], fwd);
        z0 = std::min(z0, z), z1 = std::max(z1, z);
        c = c + body.positions[v];
    }
    c = c * (1.0f / float(verts.size()));
    const float L = z1 - z0;
    if (!(L > 1e-3f)) return r.error = "the tongue is degenerate", r;
    constexpr float kAt[4] = {0.12f, 0.42f, 0.70f, 0.92f}; // back to tip, fraction of the length
    std::array<Vec3, 4> at{};
    for (int k = 0; k < 4; ++k) {
        // Mid height of the vertices within 4 % of the length of this station.
        const float z = z0 + L * kAt[k];
        float lo = 1e9f, hi = -1e9f;
        for (const std::uint32_t v : verts)
            if (std::abs(body.positions[v].z - z) < 0.04f * L + 1e-4f) lo = std::min(lo, body.positions[v].y), hi = std::max(hi, body.positions[v].y);
        at[std::size_t(k)] = {c.x, lo <= hi ? 0.5f * (lo + hi) : c.y, z};
    }
    const std::size_t first = body.joints.size();
    const Quat head_rot = body.joints[std::size_t(head)].world_rotation;
    for (int k = 0; k < 4; ++k) {
        Joint j;
        j.name = std::string(tongue_joint_names()[std::size_t(k)]);
        j.parent = k == 0 ? jaw : int(first) + k - 1;
        const Joint& par = body.joints[std::size_t(j.parent)];
        j.world_position = at[std::size_t(k)];
        j.world_rotation = head_rot;
        j.rotation = math::normalize(par.world_rotation.conjugate() * head_rot);
        j.translation = par.world_rotation.conjugate().rotate(j.world_position - par.world_position);
        body.joints.push_back(std::move(j));
    }
    for (const std::uint32_t v : verts) {
        float wj = 0;
        std::vector<std::pair<float, std::uint16_t>> inf;
        for (int s = 0; s < kSkinInfluences; ++s) {
            const int j = body.skin_joints[v][std::size_t(s)];
            const float w = body.skin_weights[v][std::size_t(s)];
            if (w <= 0) continue;
            if (j == jaw) wj += w;
            else inf.emplace_back(w, std::uint16_t(j));
        }
        if (wj <= 0) continue;
        // Hat functions over the stations: all root behind the first, all tip past the last.
        const float u = (body.positions[v].z - z0) / L;
        int a = 0;
        while (a < 2 && u > kAt[a + 1]) ++a;
        const float f = std::clamp((u - kAt[a]) / (kAt[a + 1] - kAt[a]), 0.0f, 1.0f);
        if (1 - f > 0) inf.emplace_back(wj * (1 - f), std::uint16_t(first + std::size_t(a)));
        if (f > 0) inf.emplace_back(wj * f, std::uint16_t(first + std::size_t(a) + 1));
        std::sort(inf.begin(), inf.end(), [](const auto& x, const auto& y) { return x.first > y.first; });
        if (inf.size() > std::size_t(kSkinInfluences)) inf.resize(std::size_t(kSkinInfluences));
        float sum = 0;
        for (const auto& e : inf) sum += e.first;
        SkinJoints js{};
        SkinWeights ws{};
        for (std::size_t i = 0; i < inf.size(); ++i) js[i] = inf[i].second, ws[i] = inf[i].first / sum;
        body.skin_joints[v] = js;
        body.skin_weights[v] = ws;
        ++r.vertices;
    }
    r.joints = 4;
    r.length = math::length(at[3] - at[0]);
    return r;
}

} // namespace gamut::anatomy::mimic
