// SPDX-License-Identifier: Apache-2.0
#include "victus/animation/spring_bone.hpp"

#include "victus/animation/ik.hpp"
#include "victus/scene/reflect.hpp"
#include "victus/scene/scene.hpp"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <numbers>

namespace victus::animation {

using namespace math;
using scene::Entity;
using scene::Scene;

namespace {
constexpr float kEps = 1e-6f;
constexpr float kStep = 1.0f / 60.0f; // fixed sub-step (VRM tunings assume ~60 Hz)
constexpr std::uint32_t kMaxSteps = 4; // per frame; longer frames drop time instead of spiralling

Vec3 safe_normalize(Vec3 v, Vec3 fallback) noexcept {
    const float l = length(v);
    return l > kEps ? v * (1.0f / l) : fallback;
}

Vec3 mul(Vec3 a, Vec3 b) noexcept { return {a.x * b.x, a.y * b.y, a.z * b.z}; }

Quat nlerp(Quat a, Quat b, float t) noexcept {
    if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0.0f) b = {-b.x, -b.y, -b.z, -b.w};
    return normalize(Quat{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t});
}

bool same(Quat a, Quat b) noexcept {
    return std::abs(a.x - b.x) < 1e-6f && std::abs(a.y - b.y) < 1e-6f && std::abs(a.z - b.z) < 1e-6f &&
           std::abs(a.w - b.w) < 1e-6f;
}

// Runtime state on the SpringBone entity; not serialized.
struct SpringRuntime {
    struct Node {
        Entity e;
        std::int32_t parent{-1}; // index into nodes (-1 = the chain root)
        std::int32_t tail{-1};   // first child's index; -1 = leaf (virtual tip or none)
        Vec3 tip_dir{0, 1, 0};   // leaf: local direction of the virtual tip
        Quat input, output;      // animated local rotation read, rotation written last frame
        Vec3 cur, prev;          // tail particle (world)
        std::uint32_t children{0}; // child count when collected (hierarchy change detection)
        bool has_tail{false};
    };
    std::vector<Node> nodes;
    std::uint32_t depth{0};
    float tip{0};
    float accumulator{0};
    Vec3 last_root;
    bool primed{false};
};

struct Pose {
    Vec3 pos, scale{1, 1, 1};
    Quat rot;
};

void collect(Scene& scene, Entity root, std::uint32_t max_depth, SpringRuntime& rt) {
    rt.nodes.clear();
    struct Item {
        Entity e;
        std::int32_t parent;
        std::uint32_t depth;
    };
    std::vector<Item> stack{{root, -1, 0}};
    while (!stack.empty()) {
        const Item it = stack.back();
        stack.pop_back();
        if (!scene.world().get<scene::Transform>(it.e)) continue;
        const auto index = static_cast<std::int32_t>(rt.nodes.size());
        std::vector<Entity> kids = scene.children(it.e);
        SpringRuntime::Node n;
        n.e = it.e;
        n.parent = it.parent;
        n.children = static_cast<std::uint32_t>(kids.size());
        rt.nodes.push_back(n);
        if (it.parent >= 0 && rt.nodes[static_cast<std::size_t>(it.parent)].tail < 0)
            rt.nodes[static_cast<std::size_t>(it.parent)].tail = index;
        if (it.depth >= max_depth) continue;
        // Reverse so the first child is visited (and becomes the tail) first.
        for (auto k = kids.rbegin(); k != kids.rend(); ++k) {
            if (scene.world().has<SpringBoneComponent>(*k)) continue; // a nested chain owns its subtree
            stack.push_back({*k, index, it.depth + 1});
        }
    }
    // Depth-first push order above already lists parents before children.
    for (SpringRuntime::Node& n : rt.nodes) {
        if (n.tail >= 0) continue;
        const auto* t = scene.world().get<scene::Transform>(n.e);
        n.tip_dir = t ? safe_normalize(t->position, {0, 1, 0}) : Vec3{0, 1, 0};
    }
}

// True while the collected joints still form the same hierarchy (no reparenting, deletion or new
// children since collect), checked in O(joints) every frame.
bool still_valid(Scene& scene, const SpringRuntime& rt) {
    for (const SpringRuntime::Node& n : rt.nodes) {
        if (!scene.world().alive(n.e)) return false;
        if (n.parent >= 0 && scene.parent(n.e) != rt.nodes[static_cast<std::size_t>(n.parent)].e) return false;
        if (scene.children(n.e).size() != n.children) return false;
    }
    return true;
}

Pose parent_pose(Scene& scene, Entity e) {
    Pose p;
    const Entity parent = scene.parent(e);
    if (!parent.is_null()) decompose(scene.world_matrix(parent), p.pos, p.rot, p.scale);
    return p;
}

struct Collider {
    SpringSphere sphere;
    std::uint32_t groups;
};

void gather_colliders(Scene& scene, std::vector<Collider>& out) {
    out.clear();
    scene.world().each<SpringColliderComponent>([&](Entity e, SpringColliderComponent& c) {
        Vec3 pos, scl;
        Quat rot;
        decompose(scene.world_matrix(e), pos, rot, scl);
        const float s = std::max({std::abs(scl.x), std::abs(scl.y), std::abs(scl.z)});
        SpringSphere shape{pos + rot.rotate(mul(c.offset, scl)), std::max(0.0f, c.radius) * s};
        if (c.capsule) {
            shape.capsule = true;
            shape.tail = pos + rot.rotate(mul(c.tail, scl));
        }
        out.push_back({shape, c.groups});
    });
}

// One pass over the chain: computes animated and simulated world poses parents first, optionally
// steps every tail particle, and writes local rotations blended by the component weight.
std::uint32_t solve(Scene& scene, const SpringBoneComponent& c, SpringRuntime& rt, std::span<const SpringSphere> spheres,
                    bool step, bool reset) {
    const std::size_t n = rt.nodes.size();
    std::vector<Pose> sim(n);
    const SpringParams params{std::max(0.0f, c.stiffness), std::clamp(c.drag, 0.0f, 1.0f), c.gravity,
                              safe_normalize(c.gravity_dir, {0, -1, 0}), c.wind, std::max(0.0f, c.radius)};
    const Pose root_parent = parent_pose(scene, rt.nodes[0].e);
    const float weight = std::clamp(c.weight, 0.0f, 1.0f);
    std::uint32_t rotated = 0;
    for (std::size_t k = 0; k < n; ++k) {
        SpringRuntime::Node& node = rt.nodes[k];
        auto* t = scene.world().get<scene::Transform>(node.e);
        if (!t) continue;
        const Pose& parent = node.parent < 0 ? root_parent : sim[static_cast<std::size_t>(node.parent)];
        Pose& me = sim[k];
        // Head: the root follows the animation; everything below hangs off the simulated parent.
        me.pos = parent.pos + parent.rot.rotate(mul(parent.scale, t->position));
        me.scale = mul(parent.scale, t->scale);
        const Quat animated_world = normalize(parent.rot * node.input);
        me.rot = animated_world;
        Vec3 local_tail;
        if (node.tail >= 0) {
            const auto* ct = scene.world().get<scene::Transform>(rt.nodes[static_cast<std::size_t>(node.tail)].e);
            local_tail = ct ? ct->position : Vec3{};
        } else if (rt.tip > 0.0f) {
            const float s = std::max({std::abs(me.scale.x), std::abs(me.scale.y), std::abs(me.scale.z), kEps});
            local_tail = node.tip_dir * (rt.tip / s);
        } else {
            continue; // leaf without a virtual tip: keeps its animated rotation
        }
        const Vec3 offset = animated_world.rotate(mul(me.scale, local_tail));
        const float len = length(offset);
        if (len < kEps) continue;
        const Vec3 animated_tail = me.pos + offset;
        if (reset || !node.has_tail) {
            node.cur = node.prev = animated_tail;
            node.has_tail = true;
        } else if (step) {
            const Vec3 next = step_spring_tail(me.pos, animated_tail, node.cur, node.prev, len, params, spheres, kStep);
            node.prev = node.cur;
            node.cur = next;
        }
        me.rot = normalize(rotation_between(offset, node.cur - me.pos) * animated_world);
        const Quat local_sim = normalize(parent.rot.conjugate() * me.rot);
        node.output = weight >= 1.0f ? local_sim : nlerp(node.input, local_sim, weight);
        t->rotation = node.output;
        ++rotated;
    }
    return rotated;
}
} // namespace

Vec3 spring_collider_closest(const SpringSphere& s, Vec3 p) noexcept {
    if (!s.capsule) return s.center;
    const Vec3 seg = s.tail - s.center;
    const float l2 = dot(seg, seg);
    if (l2 < kEps * kEps) return s.center;
    return s.center + seg * std::clamp(dot(p - s.center, seg) / l2, 0.0f, 1.0f);
}

Vec3 step_spring_tail(Vec3 head, Vec3 animated_tail, Vec3 current, Vec3 previous, float len, const SpringParams& p,
                      std::span<const SpringSphere> colliders, float dt) noexcept {
    if (len < kEps) return animated_tail;
    const Vec3 rest_dir = safe_normalize(animated_tail - head, {0, 1, 0});
    Vec3 next = current + (current - previous) * (1.0f - std::clamp(p.drag, 0.0f, 1.0f)) +
                rest_dir * (p.stiffness * dt) + (p.gravity_dir * p.gravity + p.wind) * dt;
    auto constrain = [&](Vec3 v) { return head + safe_normalize(v - head, rest_dir) * len; };
    next = constrain(next);
    for (const SpringSphere& s : colliders) {
        const float r = s.radius + p.radius;
        // A capsule acts as the sphere around the point of its segment nearest the tail.
        const Vec3 centre = spring_collider_closest(s, next);
        const Vec3 d = next - centre;
        const float dl = length(d);
        if (dl >= r) continue;
        next = constrain(centre + safe_normalize(d, rest_dir) * r);
        if (length(next - spring_collider_closest(s, next)) >= r - 1e-5f) continue;
        // Keeping the bone length pulled the tail back inside: put it on the circle where the
        // bone's sphere (head, len) meets the collider's (centre, r), on the side it came from.
        const Vec3 c = centre - head;
        const float dc = length(c);
        if (dc < kEps || dc + r <= len || dc - r >= len) continue; // no intersection circle
        const Vec3 axis = c * (1.0f / dc);
        const float along = (len * len - r * r + dc * dc) / (2.0f * dc);
        const float ring = std::sqrt(std::max(0.0f, len * len - along * along));
        Vec3 side = (next - head) - axis * dot(next - head, axis);
        if (length(side) < kEps) side = (current - head) - axis * dot(current - head, axis);
        if (length(side) < kEps) side = cross(axis, std::abs(axis.x) < 0.9f ? Vec3{1, 0, 0} : Vec3{0, 1, 0});
        next = head + axis * along + normalize(side) * ring;
    }
    return next;
}

void register_spring_bone_components() {
    static std::once_flag once;
    std::call_once(once, [] {
        scene::Schema<SpringBoneComponent>("SpringBone", "Animation")
            .field(&SpringBoneComponent::enabled, "enabled")
            .field(&SpringBoneComponent::weight, "weight", {.min = 0, .max = 1, .speed = 0.01f})
            .field(&SpringBoneComponent::stiffness, "stiffness",
                   {.min = 0, .max = 16, .speed = 0.01f, .tooltip = "Pull back toward the animated pose"})
            .field(&SpringBoneComponent::drag, "drag", {.min = 0, .max = 1, .speed = 0.01f, .tooltip = "0 swings freely, 1 stops at once"})
            .field(&SpringBoneComponent::gravity, "gravity", {.min = 0, .max = 16, .speed = 0.01f})
            .field(&SpringBoneComponent::gravity_dir, "gravity_dir", {.speed = 0.01f})
            .field(&SpringBoneComponent::wind, "wind", {.speed = 0.01f, .tooltip = "World-space force"})
            .field(&SpringBoneComponent::radius, "radius", {.min = 0, .max = 1, .speed = 0.001f, .tooltip = "Tail collision radius, metres"})
            .field(&SpringBoneComponent::collider_mask, "collider_mask", {.tooltip = "SpringCollider groups (bit mask)"})
            .field(&SpringBoneComponent::max_depth, "max_depth", {.min = 1, .max = 256, .tooltip = "Descendant levels simulated"})
            .field(&SpringBoneComponent::tip_length, "tip_length",
                   {.min = 0, .max = 2, .speed = 0.001f, .tooltip = "Virtual tail after leaf joints, metres"})
            .field(&SpringBoneComponent::reset_distance, "reset_distance",
                   {.min = 0, .max = 1000, .speed = 0.01f, .tooltip = "Root jumps beyond this reset the chain (0 = never)"})
            .commit();
        scene::Schema<SpringColliderComponent>("SpringCollider", "Animation")
            .field(&SpringColliderComponent::radius, "radius", {.min = 0, .max = 100, .speed = 0.001f})
            .field(&SpringColliderComponent::offset, "offset", {.speed = 0.001f})
            .field(&SpringColliderComponent::capsule, "capsule", {.tooltip = "Capsule from offset to tail"})
            .field(&SpringColliderComponent::tail, "tail", {.speed = 0.001f, .tooltip = "Capsule end (local space)"})
            .field(&SpringColliderComponent::groups, "groups", {.tooltip = "Bit mask matched by SpringBone.collider_mask"})
            .commit();
    });
}

SpringBoneStats apply_spring_bones(Scene& scene, float dt) {
    SpringBoneStats stats;
    ecs::World& world = scene.world();
    std::vector<Entity> roots;
    world.each<SpringBoneComponent>([&](Entity e, SpringBoneComponent& c) {
        if (c.enabled && c.weight > 0.0f) roots.push_back(e);
    });
    if (roots.empty()) return stats;
    for (const Entity e : roots)
        if (!world.has<SpringRuntime>(e)) world.add<SpringRuntime>(e);
    std::vector<Collider> colliders;
    gather_colliders(scene, colliders);
    stats.colliders = static_cast<std::uint32_t>(colliders.size());
    std::vector<SpringSphere> spheres;
    const float step_dt = std::max(0.0f, dt);
    for (const Entity e : roots) {
        auto* c = world.get<SpringBoneComponent>(e);
        auto* rt = world.get<SpringRuntime>(e);
        if (!c || !rt) continue;
        bool reset = !rt->primed;
        if (rt->nodes.empty() || rt->depth != c->max_depth || rt->tip != c->tip_length || !still_valid(scene, *rt)) {
            collect(scene, e, std::max<std::uint32_t>(1, c->max_depth), *rt);
            rt->depth = c->max_depth;
            rt->tip = c->tip_length;
            for (SpringRuntime::Node& n : rt->nodes) {
                const auto* t = world.get<scene::Transform>(n.e);
                n.input = n.output = t ? t->rotation : Quat{};
            }
            reset = true;
        }
        if (rt->nodes.empty()) continue;
        // Animated input: a joint still holding last frame's output was not re-animated
        // (a procedural rig), so it keeps the input read then instead of drifting.
        for (SpringRuntime::Node& n : rt->nodes) {
            const auto* t = world.get<scene::Transform>(n.e);
            if (!t) continue;
            if (!rt->primed || !same(t->rotation, n.output)) n.input = t->rotation;
        }
        Vec3 root_pos, rs;
        Quat rr;
        decompose(scene.world_matrix(e), root_pos, rr, rs);
        if (rt->primed && c->reset_distance > 0.0f && length(root_pos - rt->last_root) > c->reset_distance) reset = true;
        rt->last_root = root_pos;
        spheres.clear();
        for (const Collider& col : colliders)
            if (col.groups & c->collider_mask) spheres.push_back(col.sphere);

        if (reset) {
            ++stats.resets;
            rt->accumulator = 0;
            stats.joints += solve(scene, *c, *rt, spheres, false, true);
        } else {
            rt->accumulator = std::min(rt->accumulator + step_dt, kStep * static_cast<float>(kMaxSteps));
            std::uint32_t steps = 0;
            std::uint32_t rotated = 0;
            while (rt->accumulator >= kStep && steps < kMaxSteps) {
                rt->accumulator -= kStep;
                ++steps;
                rotated = solve(scene, *c, *rt, spheres, true, false);
            }
            if (steps == 0) rotated = solve(scene, *c, *rt, spheres, false, false); // re-orient only
            stats.steps += steps;
            stats.joints += rotated;
        }
        rt->primed = true;
        ++stats.chains;
    }
    return stats;
}

void reset_spring_bones(Scene& scene) {
    std::vector<Entity> with;
    scene.world().each<SpringRuntime>([&](Entity e, SpringRuntime&) { with.push_back(e); });
    for (const Entity e : with) scene.world().remove<SpringRuntime>(e);
}

void spring_bone_lines(Scene& scene, const std::function<void(Vec3, Vec3)>& emit) {
    scene.world().each<SpringRuntime>([&](Entity, SpringRuntime& rt) {
        for (const SpringRuntime::Node& n : rt.nodes) {
            if (!n.has_tail) continue;
            Vec3 head, s;
            Quat r;
            decompose(scene.world_matrix(n.e), head, r, s);
            emit(head, n.cur);
        }
    });
    std::vector<Collider> colliders;
    gather_colliders(scene, colliders);
    constexpr int kSegments = 16;
    auto ring = [&](Vec3 o, float r) {
        for (int axis = 0; axis < 3; ++axis) {
            for (int i = 0; i < kSegments; ++i) {
                const float a0 = 2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / kSegments;
                const float a1 = 2.0f * std::numbers::pi_v<float> * static_cast<float>(i + 1) / kSegments;
                auto at = [&](float a) {
                    const float u = std::cos(a) * r, v = std::sin(a) * r;
                    return axis == 0 ? o + Vec3{0, u, v} : axis == 1 ? o + Vec3{u, 0, v} : o + Vec3{u, v, 0};
                };
                emit(at(a0), at(a1));
            }
        }
    };
    for (const Collider& c : colliders) {
        ring(c.sphere.center, c.sphere.radius);
        if (!c.sphere.capsule) continue;
        ring(c.sphere.tail, c.sphere.radius);
        const float r = c.sphere.radius;
        for (const Vec3 o : {Vec3{r, 0, 0}, Vec3{-r, 0, 0}, Vec3{0, 0, r}, Vec3{0, 0, -r}})
            emit(c.sphere.center + o, c.sphere.tail + o);
    }
}

} // namespace victus::animation
