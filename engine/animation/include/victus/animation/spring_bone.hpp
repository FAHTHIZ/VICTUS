// SPDX-License-Identifier: Apache-2.0
// Spring bones: secondary motion for hair, tails, ears, cloth strips and antennae (ADR-0263).
//
// A `SpringBone` component on a joint makes that joint and every descendant follow the animated
// pose loosely: each bone's tail is a Verlet particle pulled back toward its animated direction by
// `stiffness`, slowed by `drag`, pushed by gravity and wind, kept at its bone length and pushed out
// of `SpringCollider` spheres and capsules. Bones are rotated toward their simulated tails afterwards, so bone
// lengths never change and skinning stays rigid. The model follows the VRM 1.0 SpringBone
// constraint (vrm-c/vrm-specification, `VRMC_springBone`), with a fixed 60 Hz sub-step, a
// teleport reset and an animated-pose blend weight added.
//
// Spring bones run after the controller, IK and foot placement, every frame (AnimationSystem).
#pragma once
#include "victus/core/math.hpp"

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace victus::scene {
class Scene;
}

namespace victus::animation {

// ---- pure solver ----------------------------------------------------------------------------

struct SpringParams {
    float stiffness{1.0f};           // pull back toward the animated direction (VRM stiffnessForce), >= 0
    float drag{0.4f};                // 0 = keeps all velocity, 1 = none (VRM dragForce)
    float gravity{0.0f};             // gravity strength (VRM gravityPower), m/s per step unit
    math::Vec3 gravity_dir{0, -1, 0};
    math::Vec3 wind{};               // constant world-space force, same units as gravity
    float radius{0.02f};             // collision radius of each tail, metres
};

// A sphere, or a capsule when `capsule` is set: every point within `radius` of the segment from
// `center` to `tail` (VRM `shape.capsule`).
struct SpringSphere {
    math::Vec3 center;
    float radius{0};
    math::Vec3 tail{};
    bool capsule{false};
};

// The point of a collider's core (its centre, or the closest point on a capsule's segment)
// nearest to `p`.
[[nodiscard]] math::Vec3 spring_collider_closest(const SpringSphere& s, math::Vec3 p) noexcept;

// One Verlet step of a bone tail. `head` is the bone's (already simulated) start, `animated_tail`
// where the animated pose puts its end, `current`/`previous` the tail particle, `length` the bone
// length. Returns the new tail position (length kept exactly, outside every sphere when possible).
[[nodiscard]] math::Vec3 step_spring_tail(math::Vec3 head, math::Vec3 animated_tail, math::Vec3 current,
                                          math::Vec3 previous, float length, const SpringParams& params,
                                          std::span<const SpringSphere> colliders, float dt) noexcept;

// ---- components -----------------------------------------------------------------------------

struct SpringBoneComponent {
    bool enabled{true};
    float weight{1.0f};            // 0 = animated pose, 1 = fully simulated
    float stiffness{1.0f};
    float drag{0.4f};
    float gravity{0.0f};
    math::Vec3 gravity_dir{0, -1, 0};
    math::Vec3 wind{};
    float radius{0.02f};           // tail collision radius, metres
    std::uint32_t collider_mask{0xffffffffu}; // SpringCollider groups this chain collides with
    std::uint32_t max_depth{32};   // descendants simulated below this joint
    float tip_length{0.07f};       // virtual tail after leaf joints, metres (0 = leaves do not swing)
    float reset_distance{1.0f};    // root jumps farther than this in one frame (teleport) reset the chain
};

struct SpringColliderComponent {
    float radius{0.1f};
    math::Vec3 offset{};           // sphere centre in the entity's local space
    bool capsule{false};           // a capsule from `offset` to `tail` instead of a sphere
    math::Vec3 tail{};             // capsule's other end in the entity's local space
    std::uint32_t groups{1};       // bit mask matched against SpringBone::collider_mask
};

struct SpringBoneStats {
    std::uint32_t chains{0};    // enabled SpringBone components simulated
    std::uint32_t joints{0};    // bones rotated
    std::uint32_t colliders{0}; // collider spheres in the scene
    std::uint32_t steps{0};     // 60 Hz sub-steps taken (summed over chains)
    std::uint32_t resets{0};    // chains reset by a teleport or a hierarchy change
};

// Registers SpringBone and SpringCollider (reflection: serialization, inspector, scripts).
// Idempotent; also called by animation::register_components().
void register_spring_bone_components();

// Simulates every enabled SpringBone in the scene by `dt` seconds and writes local rotations.
// Call after the animated pose (and IK) is written; AnimationSystem::update does.
SpringBoneStats apply_spring_bones(scene::Scene& scene, float dt);

// Drops all simulation state so every chain restarts from its animated pose (after a scene load,
// a cut or an editor stop).
void reset_spring_bones(scene::Scene& scene);

// Debug lines: simulated bones and colliders (three circles per sphere or capsule end).
void spring_bone_lines(scene::Scene& scene, const std::function<void(math::Vec3, math::Vec3)>& emit);

} // namespace victus::animation
