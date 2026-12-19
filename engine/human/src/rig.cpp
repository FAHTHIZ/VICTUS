// SPDX-License-Identifier: Apache-2.0
// MakeHuman reference rig -> VICTUS Humanoid (ADR-0425). A C++ port of the fitting steps of
// tools/characters/fit.py and the skeleton frames of tools/characters/build_characters.py, so a
// generated human has exactly the joints, rest pose and frames of the shipped characters.
#include "victus/core/json.hpp"
#include "victus/human/human.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>

namespace victus::human {

using math::Quat;
using math::Vec3;

namespace {

constexpr float kArmFromVertical = 40.0f; // degrees, the original starter rig's A-pose

// Shortest-arc rotation taking direction a onto direction b (180 degrees about a perpendicular
// axis when they are opposite), matching fit.rot_between.
Quat rot_between(Vec3 a, Vec3 b) {
    a = math::normalize(a);
    b = math::normalize(b);
    const float c = math::dot(a, b);
    const Vec3 v = math::cross(a, b);
    if (math::length(v) < 1e-7f) {
        if (c > 0) return {};
        const Vec3 p = std::abs(a.x) < 0.9f ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
        return Quat::axis_angle(math::cross(a, p), std::numbers::pi_v<float>);
    }
    return math::normalize(Quat{v.x, v.y, v.z, 1.0f + c});
}

struct Xform {
    Quat r;    // world rotation
    Vec3 t, h; // posed head, rest head
    [[nodiscard]] Vec3 apply(Vec3 p) const { return r.rotate(p - h) + t; }
};

std::vector<Xform> bone_transforms(std::span<const Vec3> rest, const Rig& rig, std::span<const Quat> rots) {
    std::vector<Xform> out(rig.bones.size());
    for (std::size_t b = 0; b < rig.bones.size(); ++b) {
        const Vec3 h = rig.joint_position(rest, rig.bones[b].head);
        const Quat r = b < rots.size() ? rots[b] : Quat{};
        const std::int32_t p = rig.bones[b].parent;
        if (p < 0) {
            out[b] = {r, h, h};
        } else {
            const Xform& x = out[static_cast<std::size_t>(p)];
            out[b] = {math::normalize(x.r * r), x.t + x.r.rotate(h - x.h), h};
        }
    }
    return out;
}

Result<const json::Value*> member(const json::Value& v, std::string_view key, std::string_view what) {
    const json::Value* m = v.find(key);
    if (!m) return make_error(ErrorCode::ParseError, std::string(what) + ": missing \"" + std::string(key) + "\"");
    return m;
}

} // namespace

// ---- Rig ---------------------------------------------------------------------------------------

std::int32_t Rig::find(std::string_view bone) const noexcept {
    for (std::size_t i = 0; i < bones.size(); ++i)
        if (bones[i].name == bone) return static_cast<std::int32_t>(i);
    return -1;
}

Vec3 Rig::joint_position(std::span<const Vec3> v, std::string_view joint) const noexcept {
    const auto it = joints.find(joint);
    if (it == joints.end() || it->second.empty()) return {};
    Vec3 s{};
    for (std::uint32_t i : it->second)
        if (i < v.size()) s = s + v[i];
    return s / static_cast<float>(it->second.size());
}

Result<Rig> parse_rig(std::string_view mhskel_json, std::string_view mhw_json) {
    auto sk = json::parse(mhskel_json);
    if (!sk) return make_error(ErrorCode::ParseError, "mhskel: " + sk.error().message);
    auto wt = json::parse(mhw_json);
    if (!wt) return make_error(ErrorCode::ParseError, "mhw: " + wt.error().message);
    auto bones = member(sk.value(), "bones", "mhskel");
    if (!bones) return std::move(bones).error();
    auto joints = member(sk.value(), "joints", "mhskel");
    if (!joints) return std::move(joints).error();
    auto weights = member(wt.value(), "weights", "mhw");
    if (!weights) return std::move(weights).error();
    if (!bones.value()->is_object() || !joints.value()->is_object() || !weights.value()->is_object())
        return make_error(ErrorCode::ParseError, "mhskel/mhw: bones, joints and weights must be objects");

    Rig rig;
    for (const auto& [name, idx] : joints.value()->as_object()) {
        std::vector<std::uint32_t> list;
        for (const json::Value& i : idx.as_array()) {
            const double d = i.as_number(-1);
            if (!(d >= 0 && d < 4294967295.0)) return make_error(ErrorCode::ParseError, "mhskel: bad vertex in joint " + name);
            list.push_back(static_cast<std::uint32_t>(d));
        }
        rig.joints.emplace(name, std::move(list));
    }
    // Topological order (parents first), visiting bones by name for determinism.
    const auto& bo = bones.value()->as_object();
    std::vector<std::string> names;
    for (const auto& [n, _] : bo) names.push_back(n);
    std::sort(names.begin(), names.end());
    std::unordered_map<std::string, const json::Value*> by_name;
    for (const auto& [n, v] : bo) by_name[n] = &v;
    std::unordered_map<std::string, int> state; // 1 visiting, 2 done
    std::string error;
    const auto visit = [&](auto& self, const std::string& n) -> void {
        if (!error.empty() || state[n] == 2) return;
        if (state[n] == 1) {
            error = "mhskel: bone hierarchy has a cycle at " + n;
            return;
        }
        state[n] = 1;
        const json::Value& b = *by_name.at(n);
        const std::string parent = b["parent"].as_string_or("");
        if (!parent.empty()) {
            if (!by_name.contains(parent)) {
                error = "mhskel: bone " + n + " has unknown parent " + parent;
                return;
            }
            self(self, parent);
        }
        Rig::Bone bone{n, b["head"].as_string_or(""), b["tail"].as_string_or(""), parent.empty() ? -1 : rig.find(parent)};
        if (!rig.joints.contains(bone.head) || !rig.joints.contains(bone.tail)) {
            error = "mhskel: bone " + n + " uses an unknown joint";
            return;
        }
        rig.bones.push_back(std::move(bone));
        state[n] = 2;
    };
    for (const auto& n : names) visit(visit, n);
    if (!error.empty()) return make_error(ErrorCode::ParseError, error);

    rig.weights.resize(rig.bones.size());
    for (const auto& [bone, list] : weights.value()->as_object()) {
        const std::int32_t b = rig.find(bone);
        if (b < 0) continue; // weights for bones of other skeletons are ignored
        for (const json::Value& pair : list.as_array()) {
            const double vi = pair[0].as_number(-1);
            const float w = pair[1].as_float(std::nanf(""));
            if (!(vi >= 0 && vi < 4294967295.0) || !std::isfinite(w) || w < 0)
                return make_error(ErrorCode::ParseError, "mhw: bad weight for bone " + bone);
            rig.weights[static_cast<std::size_t>(b)].push_back({static_cast<std::uint32_t>(vi), w});
        }
    }
    return rig;
}

Result<Rig> read_rig(const fs::Path& dir) {
    auto sk = read_text_maybe_gz(dir / "default.mhskel");
    if (!sk) return std::move(sk).error();
    auto wt = read_text_maybe_gz(dir / "default_weights.mhw");
    if (!wt) return std::move(wt).error();
    return parse_rig(sk.value(), wt.value());
}

std::vector<Vec3> pose_mesh(std::span<const Vec3> rest, const Rig& rig, std::span<const Quat> rotations) {
    const auto T = bone_transforms(rest, rig, rotations);
    std::vector<Vec3> acc(rest.size(), Vec3{});
    std::vector<float> total(rest.size(), 0.0f);
    for (std::size_t b = 0; b < rig.weights.size(); ++b)
        for (const auto& [vi, w] : rig.weights[b]) {
            if (vi >= rest.size()) continue;
            acc[vi] = acc[vi] + T[b].apply(rest[vi]) * w;
            total[vi] += w;
        }
    std::vector<Vec3> out(rest.begin(), rest.end());
    for (std::size_t i = 0; i < out.size(); ++i)
        if (total[i] > 1e-9f) out[i] = acc[i] / total[i];
    return out;
}

// ---- Humanoid ----------------------------------------------------------------------------------

namespace {

constexpr const char* kFingers[5] = {"Thumb", "Index", "Middle", "Ring", "Pinky"};

std::string side(std::string_view base, char t) { return std::string(base) + "." + t; }

} // namespace

std::vector<std::pair<std::string, std::int32_t>> humanoid_layout() {
    std::vector<std::pair<std::string, std::int32_t>> out;
    std::unordered_map<std::string, std::int32_t> idx;
    const auto add = [&](std::string n, std::string_view parent) {
        idx[n] = static_cast<std::int32_t>(out.size());
        out.emplace_back(std::move(n), parent.empty() ? -1 : idx.at(std::string(parent)));
    };
    add("Hips", "");
    add("Spine", "Hips");
    add("Chest", "Spine");
    add("Neck", "Chest");
    add("Head", "Neck");
    for (char t : {'L', 'R'}) {
        add(side("Shoulder", t), "Chest");
        add(side("UpperArm", t), side("Shoulder", t));
        add(side("LowerArm", t), side("UpperArm", t));
        add(side("Hand", t), side("LowerArm", t));
    }
    for (char t : {'L', 'R'}) {
        add(side("UpperLeg", t), "Hips");
        add(side("LowerLeg", t), side("UpperLeg", t));
        add(side("Foot", t), side("LowerLeg", t));
        add(side("Toe", t), side("Foot", t));
    }
    for (char t : {'L', 'R'}) {
        add(side("UpperArmTwist", t), side("UpperArm", t));
        add(side("LowerArmTwist", t), side("LowerArm", t));
        add(side("UpperLegTwist", t), side("UpperLeg", t));
        for (const char* f : kFingers) {
            add(side(std::string(f) + "1", t), side("Hand", t));
            add(side(std::string(f) + "2", t), side(std::string(f) + "1", t));
            add(side(std::string(f) + "3", t), side(std::string(f) + "2", t));
        }
    }
    add("Jaw", "Head");
    add("Eye.L", "Head");
    add("Eye.R", "Head");
    return out;
}

namespace {

// Reference bone -> humanoid joint (fit.bone_map): unlisted face bones go to Head, the jaw
// subtree to Jaw.
std::vector<std::string> bone_map(const Rig& rig) {
    std::unordered_map<std::string, std::string> m = {
        {"root", "Hips"},      {"spine05", "Hips"},  {"pelvis.L", "Hips"},  {"pelvis.R", "Hips"},
        {"spine04", "Spine"},  {"spine03", "Spine"}, {"spine02", "Chest"},  {"spine01", "Chest"},
        {"breast.L", "Chest"}, {"breast.R", "Chest"}, {"neck01", "Neck"},   {"neck02", "Neck"},
        {"neck03", "Neck"},    {"head", "Head"},     {"eye.L", "Eye.L"},    {"eye.R", "Eye.R"}};
    for (char t : {'L', 'R'}) {
        const auto s = [t](std::string_view b) { return side(b, t); };
        m[s("clavicle")] = s("Shoulder");
        m[s("shoulder01")] = s("Shoulder");
        m[s("upperarm01")] = s("UpperArm");
        m[s("upperarm02")] = s("UpperArm");
        m[s("lowerarm01")] = s("LowerArm");
        m[s("lowerarm02")] = s("LowerArmTwist");
        m[s("wrist")] = s("Hand");
        m[s("upperleg01")] = s("UpperLeg");
        m[s("upperleg02")] = s("UpperLeg");
        m[s("lowerleg01")] = s("LowerLeg");
        m[s("lowerleg02")] = s("LowerLeg");
        m[s("foot")] = s("Foot");
        for (int i = 1; i <= 4; ++i) m[s("metacarpal" + std::to_string(i))] = s("Hand");
        for (int f = 0; f < 5; ++f)
            for (int j = 1; j <= 3; ++j)
                m[s("finger" + std::to_string(f + 1) + "-" + std::to_string(j))] =
                    s(std::string(kFingers[f]) + std::to_string(j));
        const std::string suffix = std::string(".") + t;
        for (const auto& b : rig.bones)
            if (b.name.starts_with("toe") && b.name.ends_with(suffix)) m[b.name] = s("Toe");
    }
    std::vector<bool> jaw(rig.bones.size(), false);
    std::vector<std::string> out(rig.bones.size());
    for (std::size_t i = 0; i < rig.bones.size(); ++i) {
        const auto& b = rig.bones[i];
        jaw[i] = b.name == "jaw" || (b.parent >= 0 && jaw[static_cast<std::size_t>(b.parent)]);
        const auto it = m.find(b.name);
        out[i] = it != m.end() ? it->second : (jaw[i] ? "Jaw" : "Head");
    }
    return out;
}

// World-aligned rotations straightening each arm into the A-pose and closing the stance
// (fit.arm_rest_rotations).
Result<std::vector<Quat>> arm_rest_rotations(std::span<const Vec3> v, const Rig& rig) {
    std::vector<Quat> rots(rig.bones.size());
    std::string missing;
    const auto bone = [&](const std::string& n) {
        const std::int32_t b = rig.find(n);
        if (b < 0 && missing.empty()) missing = n;
        return b;
    };
    const auto head = [&](const std::string& n) {
        const std::int32_t b = bone(n);
        return b < 0 ? Vec3{} : rig.joint_position(v, rig.bones[static_cast<std::size_t>(b)].head);
    };
    const auto set = [&](const std::string& n, Quat q) {
        if (const std::int32_t b = bone(n); b >= 0) rots[static_cast<std::size_t>(b)] = q;
    };
    for (char t : {'L', 'R'}) {
        const float sd = t == 'L' ? 1.0f : -1.0f;
        const auto s = [t](std::string_view b) { return side(b, t); };
        const Vec3 sh = head(s("upperarm01")), el = head(s("lowerarm01")), wr = head(s("wrist"));
        const float a = kArmFromVertical * std::numbers::pi_v<float> / 180.0f;
        const Vec3 target{sd * std::sin(a), -std::cos(a), 0.0f};
        const Quat r_up = rot_between(el - sh, target);
        set(s("upperarm01"), r_up);
        const Vec3 fore = r_up.rotate(wr - el);
        const Quat r_lo = rot_between(fore, target);
        set(s("lowerarm01"), math::normalize(r_up.conjugate() * r_lo * r_up));
        const Quat w1 = math::normalize(r_lo * r_up);
        const Vec3 k3 = head(s("finger3-1")), k2 = head(s("finger2-1")), k5 = head(s("finger5-1"));
        const Quat r_h = rot_between(w1.rotate(k3 - wr), target);
        Vec3 thumb = (r_h * w1).rotate(k2 - k5);
        thumb = thumb - target * math::dot(thumb, target);
        const Vec3 fwd{0, 0, 1};
        const float ang = std::atan2(math::dot(math::cross(thumb, fwd), target), math::dot(thumb, fwd));
        const Quat r_roll = Quat::axis_angle(target, ang);
        set(s("wrist"), math::normalize(w1.conjugate() * r_roll * r_h * w1));
        const Vec3 hip = head(s("upperleg01")), ankle = head(s("foot"));
        const Vec3 leg = ankle - hip;
        Vec3 want{sd * 0.3f, leg.y, leg.z};
        want = want * (math::length(leg) / math::length(want));
        const Quat r_leg = rot_between(leg, want);
        set(s("upperleg01"), r_leg);
        set(s("foot"), r_leg.conjugate());
    }
    if (!missing.empty()) return make_error(ErrorCode::InvalidArgument, "rig has no bone " + missing);
    return rots;
}

// Rest orientation with local +Y along the bone and zero roll in VICTUS authoring axes (Z up,
// -Y forward), mapped to glTF (build_characters.bone_rotation, then C).
Quat bone_rest(Vec3 head_gl, Vec3 tail_gl) {
    const Vec3 d = tail_gl - head_gl;
    const Vec3 n = math::normalize(Vec3{d.x, -d.z, d.y}); // glTF -> authoring
    const Vec3 y{0, 1, 0};
    Quat r;
    if (math::dot(n, y) < -0.9999f) {
        r = rot_between(-y, n) * Quat::axis_angle({0, 0, 1}, std::numbers::pi_v<float>);
    } else {
        r = rot_between(y, n);
    }
    const Quat c = Quat::axis_angle({1, 0, 0}, -std::numbers::pi_v<float> * 0.5f); // authoring -> glTF
    return math::normalize(c * r);
}

} // namespace

Result<RiggedHuman> rig_human(std::span<const Vec3> shaped, const BaseMesh& mesh, const Rig& rig, const RigOptions& options) {
    if (shaped.size() != mesh.positions.size())
        return make_error(ErrorCode::InvalidArgument, "rig_human: shaped vertex count does not match the base mesh");
    if (!(options.height >= 0) || !std::isfinite(options.height))
        return make_error(ErrorCode::InvalidArgument, "rig_human: height must be finite and >= 0");
    for (const auto& [name, list] : rig.joints)
        for (std::uint32_t i : list)
            if (i >= shaped.size()) return make_error(ErrorCode::InvalidArgument, "rig_human: joint " + name + " indexes past the mesh");
    const std::vector<std::uint32_t> body = face_vertices(mesh, mesh.faces_in("body"));
    if (body.empty()) return make_error(ErrorCode::InvalidArgument, "rig_human: mesh has no \"body\" group");

    std::vector<Quat> rots(rig.bones.size());
    if (options.a_pose) {
        auto r = arm_rest_rotations(shaped, rig);
        if (!r) return std::move(r).error();
        rots = std::move(r.value());
    }
    const std::vector<Vec3> v1 = pose_mesh(shaped, rig, rots);
    const auto T = bone_transforms(shaped, rig, rots);

    float ground = 1e30f, top = -1e30f;
    for (auto i : body) {
        ground = std::min(ground, v1[i].y);
        top = std::max(top, v1[i].y);
    }
    const float scale = options.height > 0 ? options.height / (top - ground) : 0.1f;
    const auto conv = [&](Vec3 p) { return Vec3{p.x, p.y - ground, p.z} * scale; };

    RiggedHuman out;
    out.scale = scale;
    out.positions.reserve(v1.size());
    for (const Vec3& p : v1) out.positions.push_back(conv(p));

    std::string missing;
    const auto bone_xf = [&](const std::string& n) -> std::int32_t {
        const std::int32_t b = rig.find(n);
        if (b < 0 && missing.empty()) missing = n;
        return b;
    };
    const auto head = [&](const std::string& n) {
        const std::int32_t b = bone_xf(n);
        if (b < 0) return Vec3{};
        const auto& bn = rig.bones[static_cast<std::size_t>(b)];
        return conv(T[static_cast<std::size_t>(b)].apply(rig.joint_position(shaped, bn.head)));
    };
    const auto tail = [&](const std::string& n) {
        const std::int32_t b = bone_xf(n);
        if (b < 0) return Vec3{};
        const auto& bn = rig.bones[static_cast<std::size_t>(b)];
        return conv(T[static_cast<std::size_t>(b)].apply(rig.joint_position(shaped, bn.tail)));
    };

    std::unordered_map<std::string, std::pair<Vec3, Vec3>> P;
    P["Hips"] = {head("spine05"), head("spine04")};
    P["Spine"] = {head("spine04"), head("spine02")};
    P["Chest"] = {head("spine02"), head("neck01")};
    P["Neck"] = {head("neck01"), head("head")};
    P["Head"] = {head("head"), tail("head")};
    P["Jaw"] = {head("jaw"), tail("jaw")};
    for (char t : {'L', 'R'}) {
        const auto s = [t](std::string_view b) { return side(b, t); };
        const Vec3 sh = head(s("upperarm01")), el = head(s("lowerarm01")), wr = head(s("wrist"));
        P[s("Shoulder")] = {head(s("clavicle")), sh};
        P[s("UpperArm")] = {sh, el};
        P[s("UpperArmTwist")] = {sh + (el - sh) * 0.5f, el};
        P[s("LowerArm")] = {el, wr};
        P[s("LowerArmTwist")] = {head(s("lowerarm02")), wr};
        P[s("Hand")] = {wr, head(s("finger3-1"))};
        for (int f = 0; f < 5; ++f)
            for (int j = 1; j <= 3; ++j) {
                const std::string b = s("finger" + std::to_string(f + 1) + "-" + std::to_string(j));
                P[s(std::string(kFingers[f]) + std::to_string(j))] = {head(b), tail(b)};
            }
        const Vec3 hip = head(s("upperleg01")), knee = head(s("lowerleg01")), ankle = head(s("foot"));
        P[s("UpperLeg")] = {hip, knee};
        P[s("UpperLegTwist")] = {hip + (knee - hip) * 0.5f, knee};
        P[s("LowerLeg")] = {knee, ankle};
        Vec3 ball = (head(s("toe2-1")) + head(s("toe3-1")) + head(s("toe4-1"))) / 3.0f;
        ball.y = std::max(ball.y, 0.02f);
        P[s("Foot")] = {ankle, ball};
        // Toe tip: the farthest-forward low foot vertex on this side.
        const float sd = t == 'L' ? 1.0f : -1.0f;
        float tip_z = ball.z;
        for (auto i : body) {
            const Vec3 p = out.positions[i];
            if (p.x * sd > 0 && p.y < 0.06f) tip_z = std::max(tip_z, p.z);
        }
        P[s("Toe")] = {ball, {ball.x, ball.y, tip_z}};
        const Vec3 e = head(s("eye"));
        P[s("Eye")] = {e, e + Vec3{0, 0, 0.02f}};
    }
    if (!missing.empty()) return make_error(ErrorCode::InvalidArgument, "rig has no bone " + missing);

    const auto layout = humanoid_layout();
    std::unordered_map<std::string, std::size_t> jidx;
    for (const auto& [name, parent] : layout) {
        const auto& [h, tl] = P.at(name);
        jidx[name] = out.joints.size();
        out.joints.push_back({name, parent, h, tl, bone_rest(h, tl)});
    }

    // Skin weights: each humanoid joint sums the reference bones it absorbs.
    const auto bmap = bone_map(rig);
    const std::size_t J = layout.size(), N = out.positions.size();
    std::vector<float> W(N * J, 0.0f);
    for (std::size_t b = 0; b < rig.weights.size(); ++b) {
        const std::size_t j = jidx.at(bmap[b]);
        for (const auto& [vi, w] : rig.weights[b])
            if (vi < N) W[vi * J + j] += w;
    }
    // Upper-arm and thigh twist: the lower half of the limb follows the twist joint, ramping in
    // from the middle so a roll of the twist joint spreads along the skin.
    for (char t : {'L', 'R'})
        for (const auto& [limb, tw] : {std::pair{side("UpperArm", t), side("UpperArmTwist", t)},
                                       std::pair{side("UpperLeg", t), side("UpperLegTwist", t)}}) {
            const auto& [a, b] = P.at(limb);
            const Vec3 ax = b - a;
            const float len2 = math::dot(ax, ax);
            const std::size_t j0 = jidx.at(limb), j1 = jidx.at(tw);
            for (std::size_t i = 0; i < N; ++i) {
                const float u = std::clamp(math::dot(out.positions[i] - a, ax) / len2, 0.0f, 1.0f);
                float f = std::clamp((u - 0.25f) / 0.6f, 0.0f, 1.0f);
                f = f * f * (3 - 2 * f) * 0.85f;
                const float moved = W[i * J + j0] * f;
                W[i * J + j0] -= moved;
                W[i * J + j1] += moved;
            }
        }
    // Keep the four largest influences and renormalise (unweighted vertices follow Hips).
    out.skin_joints.resize(N);
    out.skin_weights.resize(N);
    std::vector<std::uint16_t> order(J);
    for (std::size_t i = 0; i < N; ++i) {
        for (std::size_t j = 0; j < J; ++j) order[j] = static_cast<std::uint16_t>(j);
        const float* row = &W[i * J];
        std::partial_sort(order.begin(), order.begin() + 4, order.end(), [&](std::uint16_t x, std::uint16_t y) {
            return row[x] != row[y] ? row[x] > row[y] : x < y;
        });
        float sum = 0;
        for (int k = 0; k < 4; ++k) sum += row[order[static_cast<std::size_t>(k)]];
        for (int k = 0; k < 4; ++k) {
            out.skin_joints[i][static_cast<std::size_t>(k)] = order[static_cast<std::size_t>(k)];
            out.skin_weights[i][static_cast<std::size_t>(k)] =
                sum > 1e-9f ? row[order[static_cast<std::size_t>(k)]] / sum : (k == 0 ? 1.0f : 0.0f);
        }
        if (sum <= 1e-9f) out.skin_joints[i] = {0, 0, 0, 0};
    }
    return out;
}

} // namespace victus::human
