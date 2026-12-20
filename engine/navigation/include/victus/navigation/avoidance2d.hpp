// SPDX-License-Identifier: Apache-2.0
// Reciprocal collision avoidance for 2D agents (ADR-0495), after "Reciprocal n-Body Collision
// Avoidance" (van den Berg, Guy, Lin and Manocha, ISRR 2011; the ORCA method also used by RVO2,
// Detour's crowd and Godot's avoidance). Each agent turns every neighbour into a half-plane of
// velocities that keep the pair apart for `horizon` seconds, taking half of the effort when the
// neighbour also avoids and all of it when the neighbour does not (idle, arrived, or avoidance
// off). A small linear program then picks the velocity closest to the preferred one inside every
// half-plane and the speed limit; when the half-planes leave nothing (a dense crowd), it picks
// the velocity that violates them least.
//
// Pure functions over plain data: the Navigator2D gathers agents, calls solve, and moves them.
#pragma once
#include "victus/core/math.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace victus::navigation {

struct Avoidance2DAgent {
    math::Vec2 position;
    math::Vec2 velocity;  // current (last step's) velocity
    math::Vec2 preferred; // where the agent wants to go this step
    float radius{0.3f};
    float max_speed{3.0f};
    bool avoids{true};    // false: does not move aside (others take all the effort)
    // Makes room: reacts to neighbours' preferred velocity rather than their current one, so a
    // walker waiting in front (velocity ~0) still pushes it aside. For parked/arrived agents.
    bool yields{false};
};

struct Avoidance2DSettings {
    float horizon{1.0f};            // seconds ahead that neighbours are avoided
    float neighbor_distance{3.0f};  // only neighbours closer than this (centre to centre) count
    std::uint32_t max_neighbors{10}; // the closest ones
    float side_bias{0.1f};           // radians: constrained agents lean clockwise (pass on the right)
};

struct Avoidance2DStats {
    std::uint32_t agents{0};
    std::uint32_t pairs{0};      // half-planes built
    std::uint32_t infeasible{0}; // agents that needed the least-violation fallback
};

// One half-plane of allowed velocities: those on the left of `direction` through `point`.
struct VelocityLine {
    math::Vec2 point;
    math::Vec2 direction; // unit length
};

// The ORCA half-plane for `a` against `b` (the pair is separate or overlapping). `responsibility`
// is the share of the avoidance `a` takes (0.5 reciprocal, 1 when b does not avoid). `dt` is the
// step, used to push overlapping agents apart within one step.
[[nodiscard]] VelocityLine orca_line(const Avoidance2DAgent& a, const Avoidance2DAgent& b, float horizon, float dt,
                                     float responsibility) noexcept;

// The velocity closest to `preferred` within `max_speed` on the allowed side of every line; when
// none exists, the one that minimises the largest violation. `infeasible` reports the fallback.
[[nodiscard]] math::Vec2 solve_velocity(std::span<const VelocityLine> lines, float max_speed, math::Vec2 preferred,
                                        bool* infeasible = nullptr);

// New velocities for every agent that avoids (agents with avoids = false keep their preferred
// velocity). Neighbours come from a uniform hash of cell size `neighbor_distance`, so cost is
// linear in the agent count for evenly spread crowds. Deterministic for the same input order.
void solve_avoidance_2d(std::span<const Avoidance2DAgent> agents, const Avoidance2DSettings& settings, float dt,
                        std::vector<math::Vec2>& out, Avoidance2DStats* stats = nullptr);

} // namespace victus::navigation
