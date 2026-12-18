// SPDX-License-Identifier: Apache-2.0
#include "victus/runtime/physics_ground_probe.hpp"

#include "victus/physics/physics.hpp"

namespace victus::runtime {

animation::GroundProbe physics_ground_probe(const physics::PhysicsWorld& world) {
    const physics::PhysicsWorld* w = &world;
    return [w](math::Vec3 origin, math::Vec3 direction, float max_distance, std::uint32_t mask,
               scene::Entity ignore) -> std::optional<animation::GroundHit> {
        const auto hit = w->raycast(origin, direction, max_distance, mask, ignore);
        if (!hit) return std::nullopt;
        return animation::GroundHit{hit->point, hit->normal};
    };
}

particles::ParticleCollider physics_particle_collider(const physics::PhysicsWorld& world, std::uint32_t mask) {
    const physics::PhysicsWorld* w = &world;
    return [w, mask](const math::Vec3& from, const math::Vec3& to, particles::ParticleHit& out) {
        const math::Vec3 d = to - from;
        const float len = math::length(d);
        if (!(len > 1e-7f)) return false;
        const auto hit = w->raycast(from, d * (1.0f / len), len, mask);
        if (!hit) return false;
        out.point = hit->point;
        out.normal = hit->normal;
        return true;
    };
}

} // namespace victus::runtime
