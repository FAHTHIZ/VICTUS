// SPDX-License-Identifier: Apache-2.0
// Hand poses: finger curl and spread presets layered over any animation.
//
// A `HandPose` component on an Animator entity bends the fingers of each hand toward a preset
// (fist, point, grip, pinch ...) or a custom curl per finger, blended over the animated pose by a
// per-hand weight and eased in over `transition` seconds when the preset changes. It works on any
// rig whose finger joints are named <Finger><1-3>.<L|R> (Thumb, Index, Middle, Ring, Pinky; the
// VICTUS humanoid layout, docs/CHARACTERS.md#skeleton). Curl and spread axes come from the rest
// pose: fingers bend toward the palm about the axis across each bone, and spread fans the
// knuckles about the palm normal, so the same preset reads right on every character.
//
// The pose is applied inside the Animator, after the controller and layers and before skeleton
// LOD and IK, so a hand IK target or a grip socket sees the final finger pose.
#pragma once
#include "victus/core/math.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace victus::animation {

struct AnimationSet;
struct NodePose;

inline constexpr std::size_t kFingerCount = 5; // thumb, index, middle, ring, pinky

// Curl per finger (0 = straight, 1 = fully closed; up to 1.25 overcurls) and knuckle spread
// (-1 together ... 0 rest ... 1 fanned out).
struct HandShape {
    std::array<float, kFingerCount> curl{};
    float spread{0};
};

[[nodiscard]] HandShape blend(const HandShape& a, const HandShape& b, float t) noexcept;

// Named presets: "relaxed", "open", "spread", "fist", "point", "grip", "pinch", "thumbs_up",
// "peace", "rock", "claw", "ok". nullopt for unknown names, "none" and "custom".
[[nodiscard]] std::optional<HandShape> hand_preset(std::string_view name) noexcept;
[[nodiscard]] std::span<const char* const> hand_preset_names() noexcept;

struct HandPoseComponent {
    bool enabled{true};
    // Preset per hand: a hand_preset_names() entry, "custom" (the curl values below) or "none"
    // (the hand keeps its animated pose).
    std::string left{"relaxed"}, right{"relaxed"};
    float left_weight{1.0f}, right_weight{1.0f}; // 0 = animated pose, 1 = the preset
    float transition{0.15f};                     // seconds to ease into a new preset (0 = at once)
    // "custom" shape, used by either hand set to "custom".
    float thumb{0}, index{0}, middle{0}, ring{0}, pinky{0}, spread{0};
};

[[nodiscard]] HandShape custom_hand_shape(const HandPoseComponent& c) noexcept;

// Finger joints of one rig and their bend axes in each joint's rest frame.
struct HandRig {
    struct Joint {
        std::int32_t node{-1};
        math::Vec3 curl_axis{1, 0, 0};  // local; + bends toward the palm
        math::Vec3 spread_axis{0, 0, 1}; // local; + fans the finger away from the middle finger
    };
    struct Hand {
        bool valid{false};
        std::array<std::array<Joint, 3>, kFingerCount> joints{}; // [finger][phalanx]
    };
    std::array<Hand, 2> hands{}; // 0 = left (.L), 1 = right (.R)
    [[nodiscard]] bool valid() const noexcept { return hands[0].valid || hands[1].valid; }
};

// Resolves the finger joints of `set` by name and derives their axes from its rest pose. Hands
// with a missing joint are left invalid.
[[nodiscard]] HandRig build_hand_rig(const AnimationSet& set);

// Bends the fingers of hand `side` (0 left, 1 right) in `pose` toward `shape` by `weight`.
// `animated`, when given, is set for every node written. Returns the joints written.
std::uint32_t apply_hand_shape(const HandRig& rig, const AnimationSet& set, int side, const HandShape& shape,
                               float weight, std::span<NodePose> pose, std::vector<std::uint8_t>* animated = nullptr);

// Registers HandPose (reflection: serialization, inspector, scripts). Idempotent; also called by
// animation::register_components().
void register_hand_pose_components();

} // namespace victus::animation
