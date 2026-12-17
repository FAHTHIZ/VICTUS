// SPDX-License-Identifier: Apache-2.0
// Critically damped springs and pose inertialization (ADR-0262).
//
// The spring is the exact solution of a critically damped spring-damper with its goal at zero,
// parameterised by half-life: after `halflife` seconds an offset at rest has decayed to roughly
// half (Holden, "Spring-It-On", 2021). It is unconditionally stable for any time step, so it is
// safe at low frame rates and under frame spikes.
//
// Inertialization (Bollo, "Inertialization: High-Performance Animation Transitions in Gears of
// War", GDC 2018) replaces a cross-fade: at the switch, the difference between the pose that was
// on screen and the new state's first pose is stored as an offset per node together with its
// velocity, and only that offset is decayed afterwards. The new state is the only one sampled, so
// a transition costs one pose instead of two, and the motion keeps its momentum through the switch.
#pragma once
#include "victus/animation/animation.hpp"
#include "victus/core/math.hpp"

#include <span>
#include <vector>

namespace victus::animation {

// Damping coefficient for a half-life in seconds (half-life <= 0 is treated as tiny).
[[nodiscard]] float halflife_to_damping(float halflife) noexcept;

// Advances a critically damped spring whose goal is zero by `dt` seconds, in place.
void decay_spring(float& x, float& v, float halflife, float dt) noexcept;
void decay_spring(math::Vec3& x, math::Vec3& v, float halflife, float dt) noexcept;

// Moves `x` toward `goal` with a critically damped spring (velocity `v` updated in place).
void spring_toward(math::Vec3& x, math::Vec3& v, math::Vec3 goal, float halflife, float dt) noexcept;

// Rotation <-> scaled angle-axis vector (axis * angle, radians). Takes the shortest arc.
[[nodiscard]] math::Vec3 quat_to_scaled_axis(math::Quat q) noexcept;
[[nodiscard]] math::Quat scaled_axis_to_quat(math::Vec3 v) noexcept;

// Angular velocity (radians per second, world-or-parent space of the rotations) that carries `a`
// to `b` in `dt` seconds.
[[nodiscard]] math::Vec3 angular_velocity(math::Quat a, math::Quat b, float dt) noexcept;

// Per-node offsets of an inertialized transition.
class Inertializer {
public:
    // Starts a transition. `previous` is the pose output one frame before `current_out`, `dt` the
    // time between them (velocity estimate; 0 = start at rest), `target` the destination state's
    // first pose. Offsets are `current_out - target`. Poses of different sizes reset.
    void begin(std::span<const NodePose> previous, std::span<const NodePose> current_out, float dt,
               std::span<const NodePose> target, float duration);

    // Decays the offsets by `dt` and adds them to `pose` (the destination state's sampled pose).
    // Returns false once the transition has settled (offsets cleared, pose unchanged).
    bool apply(std::span<NodePose> pose, float dt);

    [[nodiscard]] bool active() const noexcept { return active_; }
    void reset() noexcept;
    // 0..1 progress through the nominal duration (1 when inactive).
    [[nodiscard]] float progress() const noexcept;
    // Largest remaining translation offset (metres) and rotation offset (radians).
    [[nodiscard]] float max_translation_offset() const noexcept;
    [[nodiscard]] float max_rotation_offset() const noexcept;

private:
    struct Offset {
        math::Vec3 t, tv; // translation offset and velocity
        math::Vec3 r, rv; // rotation offset (scaled axis) and angular velocity
        math::Vec3 s, sv; // scale offset and velocity
    };
    std::vector<Offset> offsets_;
    float duration_{0}, elapsed_{0};
    bool active_{false};
};

} // namespace victus::animation
