// SPDX-License-Identifier: Apache-2.0
// MIMIC face joints (ADR-1122): a joint face rig carved out of the Head and Jaw weights.
#include "gamut/anatomy/mimic.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

using namespace gamut;
using namespace gamut::anatomy;
using math::Quat;
using math::Vec3;

namespace {

int find(const Body& b, std::string_view n) {
    for (std::size_t i = 0; i < b.joints.size(); ++i)
        if (b.joints[i].name == n) return int(i);
    return -1;
}

// The rest pose with joint `j` turned by `q` about itself and moved by `move` (world).
Pose posed(const Body& b, int j = -1, Quat q = {}, Vec3 move = {}) {
    Pose p;
    const std::size_t n = b.joints.size();
    p.rotation.resize(n);
    p.translation.resize(n);
    p.world_position.resize(n);
    std::vector<Quat> wr(n);
    for (std::size_t i = 0; i < n; ++i) {
        const Joint& J = b.joints[i];
        p.rotation[i] = int(i) == j ? math::normalize(J.rotation * q) : J.rotation;
        p.translation[i] = J.translation;
        if (J.parent < 0) {
            wr[i] = p.rotation[i];
            p.world_position[i] = J.translation;
        } else {
            const auto par = std::size_t(J.parent);
            wr[i] = wr[par] * p.rotation[i];
            p.world_position[i] = p.world_position[par] + wr[par].rotate(J.translation);
        }
        if (int(i) == j) p.world_position[i] = p.world_position[i] + move;
    }
    // Children of a moved joint move with it.
    if (j >= 0 && (move.x != 0 || move.y != 0 || move.z != 0))
        for (std::size_t i = std::size_t(j) + 1; i < n; ++i)
            for (int a = b.joints[i].parent; a >= 0; a = b.joints[std::size_t(a)].parent)
                if (a == j) {
                    p.world_position[i] = p.world_position[i] + move;
                    break;
                }
    return p;
}

std::vector<Vec3> skinned(const Body& b, const Pose& p) {
    std::vector<Vec3> pos, nrm;
    skin(b, p, pos, nrm);
    return pos;
}

std::size_t nearest(const Body& b, Vec3 at, std::size_t limit) {
    std::size_t best = 0;
    float bd = 1e9f;
    for (std::size_t v = 0; v < limit; ++v) {
        const float d = math::length(b.positions[v] - at);
        if (d < bd) bd = d, best = v;
    }
    return best;
}

} // namespace

TEST_CASE("MIMIC face joints: 42 joints on the face's own landmarks (ADR-1122)") {
    const Body base = mimic::generate({});
    Body b = base;
    const auto r = mimic::add_face_joints(b);
    REQUIRE(r.ok());
    CHECK(r.joints == 42);
    CHECK(mimic::face_joint_names().size() == 42);
    CHECK(b.joints.size() == base.joints.size() + 42);
    CHECK(mimic::has_face_joints(b));
    CHECK_FALSE(mimic::has_face_joints(base));
    CHECK(validate(b).empty());
    CHECK(r.face_width > 0.07f);
    CHECK(r.face_width < 0.13f);
    MESSAGE("face width " << r.face_width * 1000 << " mm, vertices bound " << r.vertices << ", largest folded weight "
                          << r.folded_weight << ", dropped " << r.dropped_weight);
    CHECK(r.vertices > 1000);
    // Twice, on a mannequin, or with a strength of 0 changes nothing.
    Body again = b;
    CHECK_FALSE(mimic::add_face_joints(again).ok());
    CHECK(again.joints.size() == b.joints.size());
    Body man = generate(BodyParams{});
    CHECK_FALSE(mimic::add_face_joints(man).ok());

    // Sides mirror, and features stack in their anatomical order.
    const auto at = [&](std::string_view n) {
        const int j = find(b, n);
        REQUIRE(j >= 0);
        return b.joints[std::size_t(j)].world_position;
    };
    for (const std::string_view n : mimic::face_joint_names()) {
        if (!n.ends_with(".L")) continue;
        const std::string base_name(n.substr(0, n.size() - 2));
        const Vec3 l = at(n), rr = at(base_name + ".R");
        CHECK(l.x > 0.004f);
        CHECK(rr.x < -0.004f);
        CHECK(std::fabs(l.x + rr.x) < 0.004f);
        CHECK(std::fabs(l.y - rr.y) < 0.004f);
    }
    CHECK(at("BrowMid.L").y > at("UpperLid.L").y);
    CHECK(at("UpperLid.L").y > at("LowerLid.L").y);
    CHECK(at("LowerLid.L").y > at("Nostril.L").y);
    CHECK(at("Forehead").y > at("NoseBridge").y);
    CHECK(at("NoseBridge").y > at("NoseTip").y);
    CHECK(at("NoseTip").y > at("UpperLip").y);
    CHECK(at("UpperLip").y > at("LowerLip").y);
    CHECK(at("LowerLip").y > at("Chin").y);
    CHECK(at("NoseTip").z > at("UpperLip").z);
    CHECK(std::fabs(at("EyeOuter.L").x) > std::fabs(at("EyeInner.L").x));
    CHECK(std::fabs(at("LipCorner.L").x) > std::fabs(at("UpperLipSide.L").x));
    CHECK(b.joints[std::size_t(find(b, "LowerLip"))].parent == find(b, "Jaw"));
    CHECK(b.joints[std::size_t(find(b, "UpperLip"))].parent == find(b, "Head"));
}

TEST_CASE("MIMIC face joints: rest is unchanged, body poses match and joints move only their region (ADR-1122)") {
    const Body base = mimic::generate({});
    Body b = base;
    REQUIRE(mimic::add_face_joints(b).ok());
    const std::size_t nv = b.positions.size();
    // Rest pose: no vertex moves.
    const std::vector<Vec3> rest = skinned(b, posed(b));
    float worst = 0;
    for (std::size_t v = 0; v < nv; ++v) worst = std::max(worst, math::length(rest[v] - b.positions[v]));
    CHECK(worst < 1e-4f); // float rounding of the skin transforms
    // Opening the jaw and turning the head: the face joints follow, so the skin matches the body
    // without them up to the four-influence limit.
    for (const std::string_view jn : {std::string_view("Jaw"), std::string_view("Head"), std::string_view("Neck")}) {
        const Quat q = Quat::axis_angle(Vec3{1, 0, 0}, 0.3f);
        const std::vector<Vec3> a = skinned(base, posed(base, find(base, jn), q));
        const std::vector<Vec3> c = skinned(b, posed(b, find(b, jn), q));
        float d = 0;
        for (std::size_t v = 0; v < nv; ++v) d = std::max(d, math::length(a[v] - c[v]));
        MESSAGE(jn << ": worst difference " << d * 1000 << " mm");
        CHECK(d < 1e-4f);
    }
    // Raising the left mid brow 5 mm lifts the skin over it and leaves the other side, the nose and
    // the teeth alone.
    const std::size_t skin_end = b.parts.empty() ? nv : std::size_t(*std::max_element(
        b.indices.begin(), b.indices.begin() + std::ptrdiff_t(b.parts[0].index_count))) + 1;
    const int brow = find(b, "BrowMid.L");
    const std::vector<Vec3> up = skinned(b, posed(b, brow, {}, Vec3{0, 0.005f, 0}));
    const auto moved = [&](const std::vector<Vec3>& p, Vec3 near) {
        const std::size_t v = nearest(b, near, skin_end);
        return math::length(p[v] - b.positions[v]);
    };
    const Vec3 bl = b.joints[std::size_t(brow)].world_position;
    CHECK(moved(up, bl) > 0.003f);
    CHECK(moved(up, Vec3{-bl.x, bl.y, bl.z}) < 1e-4f);
    CHECK(moved(up, b.joints[std::size_t(find(b, "NoseTip"))].world_position) < 1e-4f);
    float most = 0;
    for (std::size_t v = 0; v < nv; ++v) most = std::max(most, math::length(up[v] - b.positions[v]));
    CHECK(most < 0.0051f);
    // Pulling the lips apart moves the lips but not the teeth.
    const std::vector<Vec3> lip = skinned(b, posed(b, find(b, "LowerLip"), {}, Vec3{0, -0.004f, 0}));
    CHECK(moved(lip, b.joints[std::size_t(find(b, "LowerLip"))].world_position) > 0.002f);
    float teeth = 0;
    for (const BodyPart& part : b.parts) {
        if (!part.name.starts_with("teeth") && !part.name.starts_with("gum")) continue;
        for (std::uint32_t i = part.first_index; i < part.first_index + part.index_count; ++i)
            teeth = std::max(teeth, math::length(lip[b.indices[i]] - b.positions[b.indices[i]]));
    }
    CHECK(teeth < 1e-5f);
    // Neighbouring skin moves smoothly: no edge stretches by more than 2 mm under a 5 mm brow lift.
    float stretch = 0;
    for (std::uint32_t i = 0; i + 2 < b.parts[0].index_count; i += 3)
        for (int e = 0; e < 3; ++e) {
            const std::uint32_t p = b.indices[i + std::uint32_t(e)], q = b.indices[i + std::uint32_t((e + 1) % 3)];
            stretch = std::max(stretch, std::fabs(math::length(up[p] - up[q]) - math::length(b.positions[p] - b.positions[q])));
        }
    MESSAGE("largest edge change under a 5 mm brow lift: " << stretch * 1000 << " mm");
    CHECK(stretch < 0.002f);
}
