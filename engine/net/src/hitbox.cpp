// SPDX-License-Identifier: Apache-2.0
// Lag compensation (ADR-0271): ray tests against the hit volumes of networked entities, either at
// their current poses or rewound by the server to the time a client was looking at.
#include "victus/net/net.hpp"

#include "victus/physics/physics.hpp"

#include <algorithm>
#include <cmath>

namespace victus::net {

using math::Mat4;
using math::Vec3;
using scene::Scene;

namespace {

struct RayHit {
    float t{0};
    Vec3 normal;
};

float max_abs(float a, float b) { return std::max(std::fabs(a), std::fabs(b)); }

// Column lengths of the upper 3x3 (the scale a matrix applies along each local axis).
Vec3 axis_scale(const Mat4& m) { return {math::length(m.c[0].xyz()), math::length(m.c[1].xyz()), math::length(m.c[2].xyz())}; }
Vec3 transform_vector(const Mat4& m, Vec3 v) { return m.transform_vector(v); }

std::optional<RayHit> ray_sphere(Vec3 o, Vec3 d, Vec3 c, float r) {
    const Vec3 oc = o - c;
    const float b = math::dot(oc, d);
    const float cc = math::dot(oc, oc) - r * r;
    if (cc <= 0) return RayHit{0, math::length(oc) > 1e-6f ? math::normalize(oc) : Vec3{0, 1, 0}}; // starts inside
    const float h = b * b - cc;
    if (h < 0 || b > 0) return std::nullopt;
    const float t = -b - std::sqrt(h);
    return RayHit{t, math::normalize(o + d * t - c)};
}

// Capsule between segment ends a and b (iq's capsule intersection), `d` normalised.
std::optional<RayHit> ray_capsule(Vec3 o, Vec3 d, Vec3 a, Vec3 b, float r) {
    const Vec3 ba = b - a, oa = o - a;
    const float baba = math::dot(ba, ba);
    if (baba < 1e-10f) return ray_sphere(o, d, a, r);
    const float bard = math::dot(ba, d), baoa = math::dot(ba, oa), rdoa = math::dot(d, oa), oaoa = math::dot(oa, oa);
    // Inside test: distance from o to the segment.
    const float hseg = std::clamp(baoa / baba, 0.0f, 1.0f);
    const Vec3 closest = a + ba * hseg;
    if (math::length(o - closest) <= r) return RayHit{0, Vec3{0, 1, 0}};
    const float qa = baba - bard * bard;
    const float qb = baba * rdoa - baoa * bard;
    const float qc = baba * oaoa - baoa * baoa - r * r * baba;
    float t = -1;
    if (std::fabs(qa) > 1e-8f) {
        const float h = qb * qb - qa * qc;
        if (h >= 0) {
            const float tt = (-qb - std::sqrt(h)) / qa;
            const float y = baoa + tt * bard;
            if (y > 0 && y < baba && tt >= 0) t = tt; // body
        }
    }
    if (t < 0) { // caps
        std::optional<RayHit> best;
        for (const Vec3 c : {a, b})
            if (auto hh = ray_sphere(o, d, c, r); hh && (!best || hh->t < best->t)) best = hh;
        return best;
    }
    const Vec3 p = o + d * t;
    const float y = std::clamp(math::dot(p - a, ba) / baba, 0.0f, 1.0f);
    return RayHit{t, math::normalize(p - (a + ba * y))};
}

// Box of half extents `h` centred at `centre` in the local space of `m`.
std::optional<RayHit> ray_box(Vec3 o, Vec3 d, const Mat4& m, Vec3 centre, Vec3 h) {
    const Mat4 inv = math::inverse(m);
    const Vec3 lo = inv.transform_point(o) - centre;
    const Vec3 ld = transform_vector(inv, d); // not normalised: t stays in world units
    float tmin = -1e30f, tmax = 1e30f;
    int axis = -1;
    float sign = 1;
    const float oc[3] = {lo.x, lo.y, lo.z}, dc[3] = {ld.x, ld.y, ld.z}, hc[3] = {h.x, h.y, h.z};
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(dc[i]) < 1e-12f) {
            if (oc[i] < -hc[i] || oc[i] > hc[i]) return std::nullopt;
            continue;
        }
        float t1 = (-hc[i] - oc[i]) / dc[i], t2 = (hc[i] - oc[i]) / dc[i];
        float s = -1;
        if (t1 > t2) std::swap(t1, t2), s = 1;
        if (t1 > tmin) tmin = t1, axis = i, sign = s;
        tmax = std::min(tmax, t2);
        if (tmin > tmax) return std::nullopt;
    }
    if (tmax < 0) return std::nullopt;
    if (tmin < 0) return RayHit{0, Vec3{0, 1, 0}}; // starts inside
    Vec3 ln{};
    if (axis == 0) ln.x = sign;
    else if (axis == 1) ln.y = sign;
    else ln.z = sign;
    // Normals transform with the inverse transpose: row i of inv.
    const Vec3 wn = math::transpose(inv).transform_vector(ln);
    return RayHit{tmin, math::length(wn) > 1e-9f ? math::normalize(wn) : Vec3{0, 1, 0}};
}

// The hit volume of one entity (world matrix `m`), if it has one.
std::optional<RayHit> ray_entity(Scene& s, Entity e, const Mat4& m, Vec3 o, Vec3 d, std::uint32_t mask) {
    auto& w = s.world();
    const Vec3 sc = axis_scale(m);
    if (const auto* cc = w.get<physics::CharacterControllerComponent>(e); cc && (cc->layer < 32 ? (mask >> cc->layer) & 1u : true)) {
        // Capsule standing on the entity origin (physics.hpp).
        const float r = cc->radius * max_abs(sc.x, sc.z);
        const float half = std::max(0.0f, cc->height * 0.5f * std::fabs(sc.y) - r);
        const Vec3 centre = m.transform_point({0, cc->height * 0.5f, 0});
        const Vec3 up = math::normalize(transform_vector(m, {0, 1, 0}));
        return ray_capsule(o, d, centre - up * half, centre + up * half, r);
    }
    const auto* c = w.get<physics::ColliderComponent>(e);
    if (!c || c->is_trigger || (c->layer < 32 && !((mask >> c->layer) & 1u))) return std::nullopt;
    using Shape = physics::ColliderComponent::Shape;
    switch (c->shape) {
    case Shape::Sphere: return ray_sphere(o, d, m.transform_point(c->offset), c->radius * std::max({std::fabs(sc.x), std::fabs(sc.y), std::fabs(sc.z)}));
    case Shape::Capsule:
    case Shape::Cylinder: { // cylinders are tested as capsules of the same height
        const float r = c->radius * max_abs(sc.x, sc.z);
        const float half = std::max(0.0f, c->height * 0.5f * std::fabs(sc.y) - r);
        const Vec3 centre = m.transform_point(c->offset);
        const Vec3 up = math::normalize(transform_vector(m, {0, 1, 0}));
        return ray_capsule(o, d, centre - up * half, centre + up * half, r);
    }
    case Shape::Box: return ray_box(o, d, m, c->offset, c->size * 0.5f);
    case Shape::Convex:
    case Shape::Mesh: return std::nullopt; // not hit volumes: give characters primitive colliders
    }
    return std::nullopt;
}

// Nearest tracked ancestor-or-self of `e` (the entity whose pose history the server keeps).
Entity tracked_root(Scene& s, Entity e) {
    for (Entity x = e; !x.is_null() && s.world().alive(x); x = s.parent(x))
        if (const auto* st = s.world().get<NetState>(x); st && st->net_id) return x;
    return {};
}

void collect(Scene& s, Entity e, std::vector<Entity>& out) {
    out.push_back(e);
    for (const Entity c : s.children(e)) collect(s, c, out);
}

} // namespace

namespace detail {

// Shared by raycast_hitboxes and the server's rewind: `delta(root)` maps a networked root's
// current world pose to the pose to test (identity when not rewinding).
std::optional<HitboxHit> raycast_networked(Scene& s, const RewindQuery& q, const std::function<std::optional<Mat4>(Entity)>& delta) {
    if (math::length(q.direction) < 1e-9f || !(q.max_distance > 0)) return std::nullopt;
    const Vec3 d = math::normalize(q.direction);
    const Entity ignore = q.shooter.is_null() ? Entity{} : tracked_root(s, q.shooter);
    float limit = q.max_distance;
    // Static geometry (anything without a networked ancestor) blocks the shot at its current pose.
    if (q.world)
        for (const auto& h : q.world->raycast_all(q.origin, d, limit, q.mask, 32)) {
            if (!s.world().alive(h.entity) || !tracked_root(s, h.entity).is_null() || h.entity == q.shooter) continue;
            limit = std::min(limit, h.distance);
            break;
        }
    std::vector<Entity> roots;
    s.world().each<NetState>([&](Entity e, NetState& st) {
        if (st.net_id && e != ignore && tracked_root(s, s.parent(e)).is_null()) roots.push_back(e);
    });
    std::sort(roots.begin(), roots.end(), [](Entity a, Entity b) { return a.index < b.index; });
    std::optional<HitboxHit> best;
    std::vector<Entity> members;
    for (const Entity root : roots) {
        const auto dm = delta(root);
        members.clear();
        collect(s, root, members);
        for (const Entity e : members) {
            if (e != root && !s.world().get<physics::ColliderComponent>(e) && !s.world().get<physics::CharacterControllerComponent>(e)) continue;
            Mat4 m = s.world_matrix(e);
            if (dm) m = *dm * m;
            const auto hit = ray_entity(s, e, m, q.origin, d, q.mask);
            if (!hit || hit->t > limit || (best && hit->t >= best->distance)) continue;
            HitboxHit out;
            out.entity = e;
            out.root = root;
            out.distance = hit->t;
            out.point = q.origin + d * hit->t;
            out.normal = hit->normal;
            best = out;
        }
    }
    return best;
}

} // namespace detail

std::optional<HitboxHit> raycast_hitboxes(Scene& scene, const RewindQuery& query) {
    return detail::raycast_networked(scene, query, [](Entity) { return std::optional<Mat4>{}; });
}

std::optional<HitboxHit> rewind_raycast(Scene& scene, const RewindQuery& query) {
    NetContext* ctx = context_of(scene);
    if (!ctx || ctx->role() != Role::Server) return raycast_hitboxes(scene, query);
    const LagView view = ctx->lag_view(query.shooter);
    auto hit = detail::raycast_networked(scene, query, [&](Entity root) { return ctx->rewind_delta(root, view.time); });
    if (hit) {
        hit->rewind_ms = view.rewind_ms;
        hit->clamped = view.clamped;
    }
    return hit;
}

} // namespace victus::net
