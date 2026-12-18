// SPDX-License-Identifier: Apache-2.0
// Adapts a PhysicsWorld to the animation ground probe used by FootPlacement (ADR-0163).
// Animation and physics are peers (layer 4), so the bridge lives here; so does the particle
// collider (ADR-0306).
#pragma once
#include "victus/animation/foot_placement.hpp"
#include "victus/particles/particles.hpp"

namespace victus::physics {
class PhysicsWorld;
}

namespace victus::runtime {

// Raycasts against `world` (which must outlive the probe), ignoring the character root's own
// bodies (its CharacterController capsule, rigid body and ragdoll bones) and triggers.
[[nodiscard]] animation::GroundProbe physics_ground_probe(const physics::PhysicsWorld& world);

// CPU particle collision (ADR-0306): segment raycasts against `world` (which must outlive the
// collider), triggers excluded. Safe from the particle system's jobs while physics is not stepping.
[[nodiscard]] particles::ParticleCollider physics_particle_collider(const physics::PhysicsWorld& world,
                                                                    std::uint32_t mask = 0xFFFFu); // physics::kAllLayers

} // namespace victus::runtime
