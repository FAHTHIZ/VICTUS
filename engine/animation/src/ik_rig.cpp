// SPDX-License-Identifier: Apache-2.0
// One-step humanoid IK rig (ADR-0487): TwoBone constraints with target and pole entities on the
// hands and feet, a LookAt on the head, all targets under an "IK Rig" child of the character.
#include "gamut/animation/ik.hpp"
#include "ik_internal.hpp"

#include "gamut/scene/scene.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string>

namespace gamut::animation {

using namespace math;
using scene::Entity;
using scene::Scene;

namespace {

std::string lower(std::string_view v) {
    std::string out(v);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool contains_any(const std::string& s, std::initializer_list<std::string_view> words) {
    return std::any_of(words.begin(), words.end(), [&](std::string_view w) { return s.find(w) != std::string::npos; });
}

enum class Kind { None, Hand, Foot, Head };

Kind classify(const std::string& n) {
    if (contains_any(n, {"end", "top", "nub", "tip", "socket", "twist", "jaw", "eye"})) return Kind::None;
    if (contains_any(n, {"hand", "wrist"}) &&
        !contains_any(n, {"thumb", "index", "middle", "ring", "pinky", "little", "finger", "handle", "carpal"}))
        return Kind::Hand;
    if (contains_any(n, {"foot", "ankle"}) && !contains_any(n, {"toe", "ball"})) return Kind::Foot;
    if (n.find("head") != std::string::npos) return Kind::Head;
    return Kind::None;
}

void walk(const Scene& s, Entity e, Entity group, std::vector<Entity>& out, int depth) {
    if (depth > 128 || e == group) return;
    out.push_back(e);
    for (const Entity c : s.children(e)) walk(s, c, group, out, depth + 1);
}

bool has_ancestors(const Scene& s, Entity e, Entity root, int count) {
    for (int i = 0; i < count; ++i) {
        e = s.parent(e);
        if (e.is_null() || e == root || !s.world().get<scene::Transform>(e)) return false;
    }
    return true;
}

void world_of(const Scene& s, Entity e, Vec3& pos, Quat& rot) {
    Vec3 sc;
    decompose(s.world_matrix(e), pos, rot, sc);
}

// A new entity under `group` placed at world `pos`/`rot`.
Entity make_marker(Scene& s, Entity group, std::string name, Vec3 pos, Quat rot) {
    const Entity m = s.create(name);
    auto* t = s.world().get<scene::Transform>(m);
    t->position = pos;
    t->rotation = rot;
    s.set_parent(m, group, true);
    return m;
}

} // namespace

Entity ik_rig_group(const Scene& scene, Entity root) {
    if (!scene.world().alive(root)) return {};
    for (const Entity c : scene.children(root))
        if (const auto* n = scene.world().get<scene::Name>(c); n && n->value == kIkRigGroupName) return c;
    return {};
}

IkRigReport make_humanoid_ik_rig(Scene& scene, Entity root, const IkRigOptions& options) {
    IkRigReport report;
    ecs::World& world = scene.world();
    if (!world.alive(root)) return report;
    scene.update_transforms();
    Entity group = ik_rig_group(scene, root);
    std::vector<Entity> all;
    walk(scene, root, group, all, 0);

    struct Found {
        Entity e;
        Kind kind;
    };
    std::vector<Found> found;
    for (const Entity e : all) {
        if (e == root) continue;
        const auto* n = world.get<scene::Name>(e);
        if (!n) continue;
        const Kind k = classify(lower(n->value));
        if (k == Kind::None) continue;
        if ((k == Kind::Hand && !options.hands) || (k == Kind::Foot && !options.feet) || (k == Kind::Head && !options.head)) continue;
        if (!has_ancestors(scene, e, root, k == Kind::Head ? 1 : 2)) continue;
        found.push_back({e, k});
    }
    // A joint inside another found joint of the same kind (Hand.L > HandEnd.L, Head > HeadTop) is
    // not a separate limb; only the first head counts.
    std::erase_if(found, [&](const Found& f) {
        for (Entity p = scene.parent(f.e); !p.is_null() && p != root; p = scene.parent(p))
            if (std::any_of(found.begin(), found.end(), [&](const Found& o) { return o.e == p && o.kind == f.kind; })) return true;
        return false;
    });
    bool head_done = false;
    std::erase_if(found, [&](const Found& f) {
        if (f.kind != Kind::Head) return false;
        if (head_done) return true;
        head_done = true;
        return false;
    });
    if (found.empty()) return report;

    Vec3 root_pos;
    Quat root_rot;
    world_of(scene, root, root_pos, root_rot);
    const Vec3 forward = normalize(root_rot.rotate({0, 0, 1}));

    for (const Found& f : found) {
        if (world.has<IkConstraintComponent>(f.e)) {
            ++report.skipped;
            continue;
        }
        if (group.is_null()) {
            group = scene.create(std::string(kIkRigGroupName), root);
            ++report.targets; // counted with the markers: one more entity the rig owns
        }
        const std::string bone = world.get<scene::Name>(f.e)->value;
        Vec3 pos;
        Quat rot;
        world_of(scene, f.e, pos, rot);
        IkConstraintComponent ik;
        ik.weight = std::clamp(options.weight, 0.0f, 1.0f);
        if (f.kind == Kind::Head) {
            ik.solver = IkSolver::LookAt;
            ik.chain_length = 1;
            ik.max_angle = 70.0f;
            // The head's local axis that points where the character faces.
            ik.aim_axis = normalize(rot.conjugate().rotate(forward));
            const Entity t = make_marker(scene, group, "IK Look " + bone, pos + forward * 1.5f, {});
            ik.target = scene.uuid(t);
            ++report.targets;
        } else {
            ik.solver = IkSolver::TwoBone;
            ik.match_rotation = true;
            if (f.kind == Kind::Hand) { // the forearm takes half the wrist's twist (ADR-0975)
                ik.twist_share = 0.5f;
                ik.max_twist = 120.0f;
            }
            const Entity t = make_marker(scene, group, "IK Target " + bone, pos, rot);
            ik.target = scene.uuid(t);
            ++report.targets;
            if (options.poles) {
                const Entity mid = scene.parent(f.e);
                const Entity top = scene.parent(mid);
                Vec3 mid_pos, top_pos;
                Quat ignored;
                world_of(scene, mid, mid_pos, ignored);
                world_of(scene, top, top_pos, ignored);
                const float reach = length(mid_pos - top_pos) + length(pos - mid_pos);
                // The current bend direction, or (straight limb) forward for knees, back for elbows.
                const Vec3 along = top_pos + (pos - top_pos) * 0.5f;
                Vec3 bend = mid_pos - along;
                if (length(bend) < 1e-3f * std::max(reach, 1e-3f)) bend = f.kind == Kind::Foot ? forward : forward * -1.0f;
                const Entity pole = make_marker(scene, group, "IK Pole " + bone, mid_pos + normalize(bend) * std::max(reach * 0.5f, 0.05f), {});
                ik.pole = scene.uuid(pole);
                ++report.targets;
            }
        }
        world.add<IkConstraintComponent>(f.e, ik);
        ++report.constraints;
    }
    // Full-body IK on the joint every limb hangs from (the hips): the lowest common ancestor of the
    // limbs' top joints, when there is at least one hand and one foot.
    if (options.full_body) {
        std::vector<Entity> tops;
        bool hand = false, foot = false;
        for (const Found& f : found) {
            if (f.kind == Kind::Head) continue;
            hand = hand || f.kind == Kind::Hand;
            foot = foot || f.kind == Kind::Foot;
            tops.push_back(scene.parent(scene.parent(f.e)));
        }
        Entity hips = hand && foot ? scene.parent(tops.front()) : Entity{};
        for (const Entity t : tops)
            while (!hips.is_null() && hips != root && !scene.is_descendant(t, hips)) hips = scene.parent(hips);
        if (!hips.is_null() && hips != root && scene.is_descendant(hips, root) && !world.has<FullBodyIkComponent>(hips)) {
            FullBodyIkComponent body;
            body.weight = std::clamp(options.weight, 0.0f, 1.0f);
            world.add<FullBodyIkComponent>(hips, body);
            report.full_body = true;
        }
    }
    scene.update_transforms();
    return report;
}

std::size_t remove_ik_rig(Scene& scene, Entity root) {
    const Entity group = ik_rig_group(scene, root);
    if (group.is_null()) return 0;
    std::vector<Entity> all;
    walk(scene, root, group, all, 0);
    const auto in_group = [&](const Uuid& id) {
        if (id == Uuid{}) return false;
        const Entity e = scene.find(id);
        return !e.is_null() && (e == group || scene.is_descendant(e, group));
    };
    std::size_t removed = 0;
    for (const Entity e : all)
        if (const auto* ik = scene.world().get<IkConstraintComponent>(e); ik && (in_group(ik->target) || in_group(ik->pole))) {
            detail::restore_ik_input(scene, e); // the animated pose, not the last solve
            if (scene.world().get<detail::IkRuntime>(e)) scene.world().remove<detail::IkRuntime>(e);
            scene.world().remove<IkConstraintComponent>(e);
            ++removed;
        }
    detail::restore_body_ik(scene);
    for (const Entity e : all)
        if (scene.world().has<FullBodyIkComponent>(e)) {
            if (scene.world().has<detail::BodyIkRuntime>(e)) scene.world().remove<detail::BodyIkRuntime>(e);
            scene.world().remove<FullBodyIkComponent>(e);
        }
    scene.destroy(group);
    return removed;
}

} // namespace gamut::animation
