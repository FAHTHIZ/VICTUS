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
    {"Forehead", 151, 151, Pool::Head, 30, 4},
    {"NoseBridge", 6, 6, Pool::Head, 12, 3},
    {"NoseTip", 1, 1, Pool::Head, 10, 4},
    {"UpperLip", 0, 0, Pool::Head, 9, 3},
    {"UpperLipInner", 13, 13, Pool::Head, 5, 2},
    {"LowerLip", 17, 17, Pool::Jaw, 9, 3},
    {"LowerLipInner", 14, 14, Pool::Jaw, 5, 2},
    {"Chin", 199, 199, Pool::Jaw, 16, 6},
    {"ForeheadSide", 299, 69, Pool::Head, 22, 4},
    {"BrowInner", 336, 107, Pool::Head, 18, 4},
    {"BrowMid", 334, 105, Pool::Head, 18, 4},
    {"BrowOuter", 300, 70, Pool::Head, 18, 4},
    {"UpperLid", 386, 159, Pool::Head, 7, 1.5f},
    {"LowerLid", 374, 145, Pool::Head, 7, 1.5f},
    {"EyeInner", 362, 133, Pool::Head, 5, 2},
    {"EyeOuter", 263, 33, Pool::Head, 6, 2},
    {"Cheek", 330, 101, Pool::Head, 20, 6},
    {"CheekPuff", 425, 205, Pool::Head, 20, 8},
    {"Nostril", 294, 64, Pool::Head, 7, 3},
    {"Nasolabial", 410, 186, Pool::Head, 10, 4},
    {"UpperLipSide", 267, 37, Pool::Head, 8, 3},
    {"LipCorner", 291, 61, Pool::Head, 7, 3},
    {"LowerLipSide", 314, 84, Pool::Jaw, 8, 3},
    {"ChinSide", 377, 148, Pool::Jaw, 14, 5},
    {"Jawline", 397, 172, Pool::Jaw, 25, 8},
};

struct Placed {
    std::string name;
    Pool pool;
    Vec3 at;
    float radius;
};

std::vector<Placed> layout(const Body& body, float radius_scale, float* face_width) {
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
    for (const FaceJointDef& d : kDefs) {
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
    static const std::vector<std::string> owned = [] {
        std::vector<std::string> v;
        for (const FaceJointDef& d : kDefs) {
            if (d.left == d.right) {
                v.emplace_back(d.name);
            } else {
                v.push_back(std::string(d.name) + ".L");
                v.push_back(std::string(d.name) + ".R");
            }
        }
        return v;
    }();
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
    const auto names = face_joint_names();
    if (body.joints.size() + names.size() > kMaxBodyJoints) return r.error = "too many joints", r;

    const float radius_scale = std::clamp(std::isfinite(options.radius) ? options.radius : 1.0f, 0.25f, 3.0f);
    const float strength = std::clamp(std::isfinite(options.strength) ? options.strength : 1.0f, 0.0f, 1.0f);
    const std::vector<Placed> placed = layout(body, radius_scale, &r.face_width);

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
        for (int s = 0; s < 4; ++s) {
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
        for (int s = 0; s < 4; ++s) {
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
        // Over four influences, the lightest face joint folds back into its parent (Head or Jaw),
        // which keeps the Head:Jaw split, so body and jaw poses skin exactly as without the rig;
        // only when no face joint is left is the lightest influence dropped.
        const auto parent_of = [&](std::uint16_t j) { return std::uint16_t(body.joints[j].parent); };
        while (inf.size() > 4) {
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
        std::array<float, 4> ws{};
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

} // namespace gamut::anatomy::mimic
