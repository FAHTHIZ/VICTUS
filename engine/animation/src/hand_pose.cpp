// SPDX-License-Identifier: Apache-2.0
#include "victus/animation/hand_pose.hpp"

#include "victus/animation/animation.hpp"
#include "victus/scene/reflect.hpp"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <numbers>

namespace victus::animation {

using math::Quat;
using math::Vec3;

namespace {

constexpr const char* kFingers[kFingerCount] = {"Thumb", "Index", "Middle", "Ring", "Pinky"};

struct Preset {
    const char* name;
    HandShape shape;
};

// thumb, index, middle, ring, pinky; spread
const Preset kPresets[] = {
    {"relaxed", {{0.22f, 0.14f, 0.20f, 0.26f, 0.32f}, 0.10f}},
    {"open", {{0.0f, 0.0f, 0.0f, 0.0f, 0.0f}, 0.0f}},
    {"spread", {{0.0f, 0.0f, 0.0f, 0.0f, 0.0f}, 1.0f}},
    {"fist", {{0.85f, 1.0f, 1.0f, 1.0f, 1.0f}, -0.2f}},
    {"point", {{0.80f, 0.0f, 1.0f, 1.0f, 1.0f}, 0.0f}},
    {"grip", {{0.55f, 0.72f, 0.78f, 0.82f, 0.86f}, -0.1f}},
    {"pinch", {{0.55f, 0.55f, 0.18f, 0.24f, 0.30f}, 0.2f}},
    {"thumbs_up", {{0.0f, 1.0f, 1.0f, 1.0f, 1.0f}, -0.2f}},
    {"peace", {{0.80f, 0.0f, 0.0f, 1.0f, 1.0f}, 0.8f}},
    {"rock", {{0.80f, 0.0f, 1.0f, 1.0f, 0.0f}, 0.6f}},
    {"claw", {{0.40f, 0.50f, 0.50f, 0.50f, 0.50f}, 0.6f}},
    {"ok", {{0.60f, 0.62f, 0.05f, 0.10f, 0.15f}, 0.4f}},
};

constexpr const char* kPresetNames[] = {"relaxed", "open",    "spread", "fist", "point", "grip",
                                        "pinch",   "thumbs_up", "peace", "rock", "claw",  "ok"};
static_assert(std::size(kPresetNames) == std::size(kPresets));

// Full-curl angles (degrees) per phalanx: fingers close to a fist, the thumb folds across.
constexpr float kFingerCurl[3] = {78.0f, 100.0f, 68.0f};
constexpr float kThumbCurl[3] = {22.0f, 42.0f, 58.0f};
// Full-spread angle (degrees) at the knuckle, per finger (the middle finger stays put).
constexpr float kSpread[kFingerCount] = {0.0f, 11.0f, 0.0f, 8.0f, 15.0f};

constexpr float kDeg = std::numbers::pi_v<float> / 180.0f;

Vec3 safe_normalize(Vec3 v, Vec3 fallback) {
    const float l = math::length(v);
    return l > 1e-8f ? v * (1.0f / l) : fallback;
}

} // namespace

HandShape blend(const HandShape& a, const HandShape& b, float t) noexcept {
    HandShape out;
    for (std::size_t i = 0; i < kFingerCount; ++i) out.curl[i] = a.curl[i] + (b.curl[i] - a.curl[i]) * t;
    out.spread = a.spread + (b.spread - a.spread) * t;
    return out;
}

std::optional<HandShape> hand_preset(std::string_view name) noexcept {
    for (const Preset& p : kPresets)
        if (name == p.name) return p.shape;
    return std::nullopt;
}

std::span<const char* const> hand_preset_names() noexcept { return kPresetNames; }

HandShape custom_hand_shape(const HandPoseComponent& c) noexcept {
    return {{c.thumb, c.index, c.middle, c.ring, c.pinky}, c.spread};
}

HandRig build_hand_rig(const AnimationSet& set) {
    HandRig rig;
    const std::size_t n = set.nodes.size();
    // Rest pose in model space.
    std::vector<Vec3> pos(n), scl(n);
    std::vector<Quat> rot(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto& node = set.nodes[i];
        const NodePose& r = node.rest;
        if (node.parent >= 0 && static_cast<std::size_t>(node.parent) < i) {
            const auto p = static_cast<std::size_t>(node.parent);
            pos[i] = pos[p] + rot[p].rotate(scl[p] * r.translation);
            rot[i] = math::normalize(rot[p] * r.rotation);
            scl[i] = scl[p] * r.scale;
        } else {
            pos[i] = r.translation;
            rot[i] = math::normalize(r.rotation);
            scl[i] = r.scale;
        }
    }
    auto find = [&](const std::string& name) -> std::int32_t {
        for (std::size_t i = 0; i < n; ++i)
            if (set.nodes[i].name == name && !set.nodes[i].is_morph()) return static_cast<std::int32_t>(i);
        return -1;
    };
    for (int side = 0; side < 2; ++side) {
        const std::string suffix = side == 0 ? ".L" : ".R";
        HandRig::Hand& hand = rig.hands[static_cast<std::size_t>(side)];
        std::int32_t idx[kFingerCount][3];
        bool ok = find("Hand" + suffix) >= 0;
        for (std::size_t f = 0; f < kFingerCount && ok; ++f)
            for (int j = 0; j < 3; ++j) {
                idx[f][j] = find(std::string(kFingers[f]) + std::to_string(j + 1) + suffix);
                ok = ok && idx[f][j] >= 0;
            }
        if (!ok) continue;
        const std::int32_t hand_node = find("Hand" + suffix);
        auto P = [&](std::int32_t i) { return pos[static_cast<std::size_t>(i)]; };
        // Palm frame: the middle finger's direction and the line across the knuckles.
        const Vec3 along = safe_normalize(P(idx[2][1]) - P(idx[2][0]), {0, -1, 0});
        const Vec3 across = safe_normalize(P(idx[1][0]) - P(idx[4][0]), {1, 0, 0}); // toward the thumb
        Vec3 palm = safe_normalize(math::cross(along, across), {0, 0, 1});
        // The palm side is where the thumb sits and toward which the fingers' rest bend curves.
        const Vec3 bend = (P(idx[2][2]) - P(idx[2][1])) - (P(idx[2][1]) - P(idx[2][0])) +
                          (P(idx[1][2]) - P(idx[1][1])) - (P(idx[1][1]) - P(idx[1][0]));
        const float score = math::dot(P(idx[0][2]) - P(hand_node), palm) * 0.5f + math::dot(bend, palm) * 4.0f;
        if (score < 0.0f) palm = palm * -1.0f;
        // The thumb folds across the palm toward the little finger.
        const Vec3 thumb_palm = safe_normalize(palm + across * -0.8f, palm);
        const Vec3 knuckle_mid = P(idx[2][0]);
        for (std::size_t f = 0; f < kFingerCount; ++f) {
            const Vec3 pn = f == 0 ? thumb_palm : palm;
            for (int j = 0; j < 3; ++j) {
                const std::int32_t node = idx[f][j];
                const Vec3 d = j < 2 ? safe_normalize(P(idx[f][j + 1]) - P(node), along)
                                     : safe_normalize(P(node) - P(idx[f][1]), along);
                // + rotation about cross(d, n) swings d toward n (the palm).
                const Vec3 world_curl = safe_normalize(math::cross(d, pn), across);
                const Quat inv = rot[static_cast<std::size_t>(node)].conjugate();
                HandRig::Joint& jt = hand.joints[f][static_cast<std::size_t>(j)];
                jt.node = node;
                jt.curl_axis = safe_normalize(inv.rotate(world_curl), {1, 0, 0});
                // Spread: about the palm normal, signed to swing away from the middle finger.
                Vec3 away = P(idx[f][0]) - knuckle_mid;
                away = away - along * math::dot(away, along);
                Vec3 sa = palm;
                if (math::dot(math::cross(palm, d), away) < 0.0f) sa = palm * -1.0f;
                jt.spread_axis = safe_normalize(inv.rotate(sa), {0, 0, 1});
            }
        }
        hand.valid = true;
    }
    return rig;
}

std::uint32_t apply_hand_shape(const HandRig& rig, const AnimationSet& set, int side, const HandShape& shape,
                               float weight, std::span<NodePose> pose, std::vector<std::uint8_t>* animated) {
    if (side < 0 || side > 1 || weight <= 0.0f) return 0;
    const HandRig::Hand& hand = rig.hands[static_cast<std::size_t>(side)];
    if (!hand.valid) return 0;
    weight = std::min(weight, 1.0f);
    std::uint32_t written = 0;
    const float spread = std::clamp(shape.spread, -1.0f, 1.0f);
    for (std::size_t f = 0; f < kFingerCount; ++f) {
        const float c = std::clamp(shape.curl[f], -0.25f, 1.25f);
        for (std::size_t j = 0; j < 3; ++j) {
            const HandRig::Joint& jt = hand.joints[f][j];
            const auto node = static_cast<std::size_t>(jt.node);
            if (jt.node < 0 || node >= pose.size() || node >= set.nodes.size()) continue;
            const float angle = c * (f == 0 ? kThumbCurl[j] : kFingerCurl[j]) * kDeg;
            Quat delta = Quat::axis_angle(jt.curl_axis, angle);
            if (j == 0 && kSpread[f] > 0.0f) delta = Quat::axis_angle(jt.spread_axis, spread * kSpread[f] * kDeg) * delta;
            const Quat target = math::normalize(set.nodes[node].rest.rotation * delta);
            pose[node].rotation = weight >= 1.0f ? target : math::slerp(pose[node].rotation, target, weight);
            if (animated && node < animated->size()) (*animated)[node] = 1;
            ++written;
        }
    }
    return written;
}

void register_hand_pose_components() {
    static std::once_flag once;
    std::call_once(once, [] {
        static const std::string presets = [] {
            std::string s = "none, custom";
            for (const char* p : kPresetNames) s += std::string(", ") + p;
            return s;
        }();
        scene::Schema<HandPoseComponent>("HandPose", "Animation")
            .field(&HandPoseComponent::enabled, "enabled")
            .field(&HandPoseComponent::left, "left", {.tooltip = presets.c_str()})
            .field(&HandPoseComponent::right, "right", {.tooltip = presets.c_str()})
            .field(&HandPoseComponent::left_weight, "left_weight", {.min = 0, .max = 1, .speed = 0.01f})
            .field(&HandPoseComponent::right_weight, "right_weight", {.min = 0, .max = 1, .speed = 0.01f})
            .field(&HandPoseComponent::transition, "transition",
                   {.min = 0, .max = 5, .speed = 0.01f, .tooltip = "Seconds to ease into a new preset"})
            .field(&HandPoseComponent::thumb, "thumb", {.min = -0.25f, .max = 1.25f, .speed = 0.01f, .tooltip = "Custom curl"})
            .field(&HandPoseComponent::index, "index", {.min = -0.25f, .max = 1.25f, .speed = 0.01f, .tooltip = "Custom curl"})
            .field(&HandPoseComponent::middle, "middle", {.min = -0.25f, .max = 1.25f, .speed = 0.01f, .tooltip = "Custom curl"})
            .field(&HandPoseComponent::ring, "ring", {.min = -0.25f, .max = 1.25f, .speed = 0.01f, .tooltip = "Custom curl"})
            .field(&HandPoseComponent::pinky, "pinky", {.min = -0.25f, .max = 1.25f, .speed = 0.01f, .tooltip = "Custom curl"})
            .field(&HandPoseComponent::spread, "spread", {.min = -1, .max = 1, .speed = 0.01f, .tooltip = "Custom knuckle spread"})
            .commit();
    });
}

} // namespace victus::animation
