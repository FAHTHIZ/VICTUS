// SPDX-License-Identifier: Apache-2.0
// MIMIC Capture foot contacts (ADR-1142, toe pins ADR-1164): planted feet found in a clip and
// pinned with two-bone leg IK. See capture.hpp. Original Gamut code; the analytic two-bone solve is the textbook
// law-of-cosines construction.
#include "gamut/anatomy/capture.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace gamut::anatomy::capture {
using math::Quat;
using math::Vec3;

namespace {

struct Leg {
    int upper{-1}, lower{-1}, foot{-1};
    int toe{-1}; // ball of the foot (ADR-1164); -1 when the body has no toe joint under the foot
};

int joint_index(const Body& body, std::string_view name) {
    for (std::size_t j = 0; j < body.joints.size(); ++j)
        if (body.joints[j].name == name) return int(j);
    return -1;
}

bool find_legs(const Body& body, std::array<Leg, 2>& legs, int& hips) {
    hips = joint_index(body, "Hips");
    const char* sides[2] = {"L", "R"};
    for (int s = 0; s < 2; ++s) {
        Leg& l = legs[std::size_t(s)];
        l.upper = joint_index(body, std::string("UpperLeg.") + sides[s]);
        l.lower = joint_index(body, std::string("LowerLeg.") + sides[s]);
        l.foot = joint_index(body, std::string("Foot.") + sides[s]);
        if (l.upper < 0 || l.lower < 0 || l.foot < 0) return false;
        // The solve assumes the chain is direct: thigh -> shin -> foot.
        if (body.joints[std::size_t(l.lower)].parent != l.upper || body.joints[std::size_t(l.foot)].parent != l.lower)
            return false;
        l.toe = joint_index(body, std::string("Toe.") + sides[s]);
        if (l.toe >= 0 && body.joints[std::size_t(l.toe)].parent != l.foot) l.toe = -1;
    }
    return hips >= 0 && body.joints[std::size_t(hips)].parent < 0;
}

bool clip_has_joints(const Body& body, const Clip& clip) {
    const std::size_t F = clip.times.size();
    return F > 0 && clip.rotations.size() == F * body.joints.size() &&
           (clip.root_translation.empty() || clip.root_translation.size() == F);
}

// World rotations and positions of every joint at a frame, from the clip's local rotations.
void world_pose(const Body& body, const Clip& clip, std::size_t f, std::vector<Quat>& wr, std::vector<Vec3>& wp) {
    const std::size_t J = body.joints.size();
    wr.resize(J);
    wp.resize(J);
    for (std::size_t j = 0; j < J; ++j) {
        const Joint& bj = body.joints[j];
        const Quat r = clip.rotations[f * J + j];
        if (bj.parent < 0) {
            // root_world applies the trajectory (ADR-1161) and the implicit rest root translation.
            root_world(body, clip, f, wr[j], wp[j]);
        } else {
            const std::size_t p = std::size_t(bj.parent);
            wr[j] = math::normalize(wr[p] * r);
            wp[j] = wp[p] + wr[p].rotate(bj.translation);
        }
    }
}

float horizontal(Vec3 v) { return std::sqrt(v.x * v.x + v.z * v.z); }

float smoothstep(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float safe_acos(float c) { return std::acos(std::clamp(c, -1.0f, 1.0f)); }

// Turns thigh and shin (world rotations wu, wk at positions pu, pk, ankle pf) so the ankle reaches
// `target`. The knee stays in its current bend plane; `pole` picks the plane of a straight leg.
void two_bone(Vec3 pu, Vec3 pk, Vec3 pf, Vec3 target, Vec3 pole, Quat& wu, Quat& wk) {
    const float a = math::length(pk - pu);
    const float b = math::length(pf - pk);
    if (a < 1e-6f || b < 1e-6f) return;
    const float eps = 1e-4f;
    const float c = std::clamp(math::length(target - pu), std::abs(a - b) + eps, a + b - eps);
    const Vec3 ac = pf - pu, ab = pk - pu, ba = pu - pk, bc = pf - pk, at = target - pu;
    if (math::length(ac) < 1e-6f || math::length(at) < 1e-6f) return;
    const float ac_ab_0 = safe_acos(math::dot(math::normalize(ac), math::normalize(ab)));
    const float ba_bc_0 = safe_acos(math::dot(math::normalize(ba), math::normalize(bc)));
    const float ac_at_0 = safe_acos(math::dot(math::normalize(ac), math::normalize(at)));
    const float ac_ab_1 = safe_acos((b * b - a * a - c * c) / (-2.0f * a * c));
    const float ba_bc_1 = safe_acos((c * c - a * a - b * b) / (-2.0f * a * b));
    Vec3 bend = math::cross(ac, ab);
    if (math::length(bend) < 1e-5f * math::length(ac) * math::length(ab)) bend = math::cross(ac, pole);
    if (math::length(bend) < 1e-9f) return;
    bend = math::normalize(bend);
    const Quat r0 = Quat::axis_angle(bend, ac_ab_1 - ac_ab_0);
    const Quat r1 = Quat::axis_angle(bend, ba_bc_1 - ba_bc_0);
    Quat r2{};
    const Vec3 aim = math::cross(ac, at);
    if (math::length(aim) > 1e-9f) r2 = Quat::axis_angle(aim, ac_at_0);
    wk = math::normalize(r2 * r0 * r1 * wk);
    wu = math::normalize(r2 * r0 * wu);
}

// Largest horizontal distance of the ankle (or the ball, for toe contacts) from its contact's
// first frame, over every contact.
float max_slide(const Body& body, const Clip& clip, const std::array<Leg, 2>& legs, const std::vector<FootContact>& cs,
                bool toes = false) {
    std::vector<Quat> wr;
    std::vector<Vec3> wp;
    float worst = 0;
    for (const FootContact& c : cs) {
        const int fj = toes ? legs[std::size_t(c.foot)].toe : legs[std::size_t(c.foot)].foot;
        if (fj < 0) continue;
        world_pose(body, clip, c.first, wr, wp);
        const Vec3 start = wp[std::size_t(fj)];
        for (std::size_t f = c.first + 1; f <= c.last; ++f) {
            world_pose(body, clip, f, wr, wp);
            worst = std::max(worst, horizontal(wp[std::size_t(fj)] - start));
        }
    }
    return worst;
}

} // namespace

namespace {

// Planted spans of the ankles (toes = false) or the balls of the feet (toes = true).
std::vector<FootContact> detect(const Body& body, const Clip& clip, const ContactOptions& options, bool toes) {
    std::vector<FootContact> out;
    std::array<Leg, 2> legs;
    int hips = -1;
    if (!find_legs(body, legs, hips) || !clip_has_joints(body, clip)) return out;
    if (toes && (legs[0].toe < 0 || legs[1].toe < 0)) return out;
    const std::size_t F = clip.frames();
    std::array<std::vector<Vec3>, 2> point;
    for (auto& a : point) a.resize(F);
    std::vector<Quat> wr;
    std::vector<Vec3> wp;
    for (std::size_t f = 0; f < F; ++f) {
        world_pose(body, clip, f, wr, wp);
        for (std::size_t s = 0; s < 2; ++s) point[s][f] = wp[std::size_t(toes ? legs[s].toe : legs[s].foot)];
    }
    const float release = std::max(1.0f, options.release);
    for (int s = 0; s < 2; ++s) {
        const std::vector<Vec3>& p = point[std::size_t(s)];
        float ground = p[0].y;
        for (const Vec3& v : p) ground = std::min(ground, v.y);
        bool planted = false;
        std::size_t first = 0;
        const auto close = [&](std::size_t last) {
            if (last + 1 - first < std::max<std::uint32_t>(1, options.min_frames)) return;
            FootContact c;
            c.foot = s;
            c.first = first;
            c.last = last;
            Vec3 sum{};
            for (std::size_t f = first; f <= last; ++f) sum = sum + p[f];
            c.pin = sum * (1.0f / float(last + 1 - first));
            out.push_back(c);
        };
        for (std::size_t f = 0; f < F; ++f) {
            // Central difference, one-sided at the ends.
            const std::size_t f0 = f > 0 ? f - 1 : f, f1 = f + 1 < F ? f + 1 : f;
            const float dt = clip.times[f1] - clip.times[f0];
            const float speed = dt > 0 ? horizontal(p[f1] - p[f0]) / dt : 0.0f;
            const float h = p[f].y - ground;
            const bool in = planted ? (h <= options.height * release && speed <= options.speed * release)
                                    : (h <= options.height && speed <= options.speed);
            if (in && !planted) first = f;
            if (!in && planted) close(f - 1);
            planted = in;
        }
        if (planted) close(F - 1);
    }
    return out;
}

// Per foot and frame: pin weight (eased over `blend` frames either side of each contact) and the
// pin itself (the strongest contact nearby wins).
void pin_weights(const std::vector<FootContact>& contacts, std::size_t F, float blend,
                 std::array<std::vector<float>, 2>& weight, std::array<std::vector<Vec3>, 2>& pin) {
    for (std::size_t s = 0; s < 2; ++s) {
        weight[s].assign(F, 0.0f);
        pin[s].assign(F, Vec3{});
    }
    for (const FootContact& c : contacts) {
        const std::size_t s = std::size_t(c.foot);
        const std::size_t lo = c.first > std::size_t(std::ceil(blend)) ? c.first - std::size_t(std::ceil(blend)) : 0;
        const std::size_t hi = std::min(F - 1, c.last + std::size_t(std::ceil(blend)));
        for (std::size_t f = lo; f <= hi; ++f) {
            float w = 1.0f;
            if (f < c.first) w = blend > 0 ? smoothstep(1.0f - float(c.first - f) / (blend + 1.0f)) : 0.0f;
            if (f > c.last) w = blend > 0 ? smoothstep(1.0f - float(f - c.last) / (blend + 1.0f)) : 0.0f;
            if (w > weight[s][f]) {
                weight[s][f] = w;
                pin[s][f] = c.pin;
            }
        }
    }
}

} // namespace

std::vector<FootContact> detect_foot_contacts(const Body& body, const Clip& clip, const ContactOptions& options) {
    return detect(body, clip, options, false);
}

std::vector<FootContact> detect_toe_contacts(const Body& body, const Clip& clip, const ContactOptions& options) {
    return detect(body, clip, options, true);
}

ContactReport fix_foot_contacts(const Body& body, Clip& clip, const ContactOptions& options) {
    ContactReport rep;
    std::array<Leg, 2> legs;
    int hips = -1;
    if (!find_legs(body, legs, hips) || !clip_has_joints(body, clip)) return rep;
    const std::vector<FootContact> contacts = detect_foot_contacts(body, clip, options);
    rep.contacts = contacts.size();
    if (contacts.empty()) return rep;
    rep.slide_before = max_slide(body, clip, legs, contacts);

    const std::size_t F = clip.frames();
    const std::size_t J = body.joints.size();
    const float duration = clip.times.back() - clip.times.front();
    const float frame_dt = F > 1 && duration > 0 ? duration / float(F - 1) : 1.0f / 30.0f;
    const float blend = std::max(0.0f, options.blend_seconds) / frame_dt; // in frames

    std::array<std::vector<float>, 2> weight, toe_weight;
    std::array<std::vector<Vec3>, 2> pin, toe_pin;
    pin_weights(contacts, F, blend, weight, pin);
    const std::array<std::vector<float>, 2> ankle_weight = weight; // weight[] also gains the toes' below
    // Balls of the feet (ADR-1164): while one is planted the ankle is aimed so that it stays on its
    // pin, so a heel lifting off pivots the foot about the ball instead of dragging it.
    std::vector<FootContact> toe_contacts;
    if (options.toes) toe_contacts = detect_toe_contacts(body, clip, options);
    rep.toe_contacts = toe_contacts.size();
    rep.toe_slide_before = max_slide(body, clip, legs, toe_contacts, true);
    pin_weights(toe_contacts, F, blend, toe_weight, toe_pin);
    for (std::size_t s = 0; s < 2; ++s)
        for (std::size_t f = 0; f < F; ++f) weight[s][f] = std::max(weight[s][f], toe_weight[s][f]);

    // Leg reach on this body (rest lengths; the solve keeps bone lengths).
    std::array<float, 2> reach{};
    for (std::size_t s = 0; s < 2; ++s)
        reach[s] = 0.999f * (math::length(body.joints[std::size_t(legs[s].lower)].translation) +
                             math::length(body.joints[std::size_t(legs[s].foot)].translation));

    // Targets on the animated pose, and the hips drop each frame needs to reach them.
    std::vector<Quat> wr;
    std::vector<Vec3> wp;
    std::array<std::vector<Vec3>, 2> target;
    for (auto& t : target) t.resize(F);
    std::vector<float> drop(F, 0.0f);
    for (std::size_t f = 0; f < F; ++f) {
        world_pose(body, clip, f, wr, wp);
        for (std::size_t s = 0; s < 2; ++s) {
            const Vec3 anim = wp[std::size_t(legs[s].foot)];
            const float w = weight[s][f];
            Vec3 t = anim + (pin[s][f] - anim) * ankle_weight[s][f];
            const float tw = toe_weight[s][f];
            if (tw > 0) {
                // The foot keeps its animated world rotation, so the ball lands on its pin when the
                // ankle sits at the pin minus the foot's toe offset.
                const Vec3 from_ball = toe_pin[s][f] - wr[std::size_t(legs[s].foot)].rotate(body.joints[std::size_t(legs[s].toe)].translation);
                t = t + (from_ball - t) * tw;
            }
            target[s][f] = t;
            if (!options.adjust_hips || w <= 0) continue;
            const Vec3 d = target[s][f] - wp[std::size_t(legs[s].upper)];
            const float h2 = d.x * d.x + d.z * d.z;
            const float r2 = reach[s] * reach[s];
            if (h2 >= r2) {
                drop[f] = std::max(drop[f], -d.y); // cannot reach even straight down; drop to the pin's level
                continue;
            }
            const float need = -d.y - std::sqrt(r2 - h2); // > 0: the hip is too high by this much
            drop[f] = std::max(drop[f], need);
        }
    }
    // A drop that switches on in one frame pops; spread each one over the blend window.
    if (options.adjust_hips) {
        const int k = std::max(1, int(std::lround(blend)));
        std::vector<float> spread(F, 0.0f);
        for (std::size_t f = 0; f < F; ++f) {
            if (drop[f] <= 0) continue;
            for (int o = -k; o <= k; ++o) {
                const long g = long(f) + o;
                if (g < 0 || g >= long(F)) continue;
                const float w = smoothstep(1.0f - float(std::abs(o)) / float(k + 1));
                spread[std::size_t(g)] = std::max(spread[std::size_t(g)], drop[f] * w);
            }
        }
        const bool has_drop = std::any_of(spread.begin(), spread.end(), [](float v) { return v > 0.0f; });
        if (has_drop) {
            // Materialize the implicit rest root only when hip adjustment actually changes it.
            if (clip.root_translation.empty()) clip.root_translation.assign(F, body.joints[std::size_t(hips)].translation);
            for (std::size_t f = 0; f < F; ++f) {
                clip.root_translation[f].y -= spread[f];
                rep.hips_drop = std::max(rep.hips_drop, spread[f]);
            }
        }
    }

    // Solve each leg on the (possibly lowered) pose.
    for (std::size_t f = 0; f < F; ++f) {
        if (weight[0][f] <= 0 && weight[1][f] <= 0) continue;
        world_pose(body, clip, f, wr, wp);
        const Vec3 forward = wr[std::size_t(hips)].rotate(body.joints[std::size_t(hips)].world_rotation.conjugate().rotate({0, 0, 1}));
        for (std::size_t s = 0; s < 2; ++s) {
            if (weight[s][f] <= 0) continue;
            const Leg& l = legs[s];
            const std::size_t u = std::size_t(l.upper), k = std::size_t(l.lower), ft = std::size_t(l.foot);
            const Quat foot_world = wr[ft];
            Quat wu = wr[u], wk = wr[k];
            two_bone(wp[u], wp[k], wp[ft], target[s][f], forward, wu, wk);
            const std::size_t parent = std::size_t(body.joints[u].parent);
            clip.rotations[f * J + u] = math::normalize(wr[parent].conjugate() * wu);
            clip.rotations[f * J + k] = math::normalize(wu.conjugate() * wk);
            clip.rotations[f * J + ft] = math::normalize(wk.conjugate() * foot_world);
        }
        if (weight[0][f] >= 1 || weight[1][f] >= 1) {
            world_pose(body, clip, f, wr, wp);
            for (std::size_t s = 0; s < 2; ++s)
                if (weight[s][f] >= 1)
                    rep.reach_miss = std::max(rep.reach_miss, math::length(wp[std::size_t(legs[s].foot)] - target[s][f]));
        }
    }
    rep.slide_after = max_slide(body, clip, legs, contacts);
    rep.toe_slide_after = max_slide(body, clip, legs, toe_contacts, true);
    return rep;
}

} // namespace gamut::anatomy::capture
