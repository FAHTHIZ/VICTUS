// SPDX-License-Identifier: Apache-2.0
// MIMIC body landmarks (ADR-0645). The mean of a scan population averages bony and muscular
// landmarks away (foundation defect D2). Each landmark here is a capsule stamped on the skin from one
// view direction: a segment between two anchors (joint plus an offset measured on the mean body,
// scaled with the body) with a Gaussian cross-section, pushed along the skin normal. A facing gate
// keeps it on the side it is stamped from, a skin-weight gate keeps it on the limb or torso it
// belongs to, and each region fades as the body's soft tissue there thickens.
#include "body_detail_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>

namespace gamut::anatomy::detail {
namespace {
#include "layout.inc"

using math::Vec3;

int joint(std::string_view name) {
    for (int j = 0; j < kLayoutJoints; ++j)
        if (name == kLayout[j].name) return j;
    return -1;
}

float smooth(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

// Scale groups: offsets are measured on the mean body and scale with the body's own lengths.
enum class Group : std::uint8_t { Torso, Arm, Leg };

enum class View : std::uint8_t { Front, Back, Medial, Lateral, NeckSide };

// Joint sets for the skin-weight gate ("L" names; the right side swaps them).
enum class Set : std::uint8_t { Trunk, Shoulder, Arm, Leg, Ankle };

struct Feature {
    const char* name;
    DetailRegion region;
    View view;
    Group group;
    Set set;
    const char* joint;  // anchor joint (".L" names; mirrored for the right side)
    Vec3 a, b;          // anchor offsets on the mean body, left side (x > 0); a == b gives a blob
    float amp_a, amp_b; // millimetres at a and b (positive raises), linear along the segment
    float sigma;        // millimetres, cross-section (and caps)
    int power;          // 1 Gaussian, 2 flat-topped (super-Gaussian)
    bool midline;       // one feature on x = 0 rather than one per side
};

// Positions measured on the mean MHR body (1.734 m) against its joints (Neck 1.450 m, Hips 0.932 m,
// LowerLeg.L 0.495 m, Foot.L 0.075 m), then checked by eye on the mean, male and female presets.
constexpr Feature kFeatures[] = {
    // Neck and collar (front).
    {"jugular notch",
     DetailRegion::Neck,
     View::Front,
     Group::Torso,
     Set::Trunk,
     "Neck",
     {0, -0.002f, 0},
     {0, 0.004f, 0},
     -6.0f,
     -6.0f,
     11,
     1,
     true},
    {"sternocleidomastoid",
     DetailRegion::Neck,
     View::NeckSide,
     Group::Torso,
     Set::Trunk,
     "Neck",
     {0.016f, 0.002f, 0},
     {0.048f, 0.075f, 0},
     3.2f,
     1.8f,
     9,
     1,
     false},
    {"supraclavicular fossa",
     DetailRegion::Neck,
     View::Front,
     Group::Torso,
     Set::Shoulder,
     "Neck",
     {0.070f, 0.016f, 0},
     {0.098f, 0.020f, 0},
     -5.0f,
     -4.0f,
     10,
     1,
     false},
    {"clavicle",
     DetailRegion::Chest,
     View::Front,
     Group::Torso,
     Set::Shoulder,
     "Neck",
     {0.030f, -0.010f, 0},
     {0.150f, 0.002f, 0},
     3.6f,
     2.8f,
     9,
     1,
     false},
    {"infraclavicular fossa",
     DetailRegion::Chest,
     View::Front,
     Group::Torso,
     Set::Shoulder,
     "Neck",
     {0.120f, -0.032f, 0},
     {0.130f, -0.026f, 0},
     -3.0f,
     -3.0f,
     11,
     1,
     false},
    // Back.
    {"spinal furrow",
     DetailRegion::Back,
     View::Back,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0, 0.060f, 0},
     {0, 0.465f, 0},
     -5.0f,
     -2.5f,
     10,
     1,
     true},
    {"vertebra prominens",
     DetailRegion::Back,
     View::Back,
     Group::Torso,
     Set::Trunk,
     "Neck",
     {0, -0.022f, 0},
     {0, -0.016f, 0},
     3.0f,
     3.0f,
     10,
     1,
     true},
    {"erector spinae",
     DetailRegion::Lumbar,
     View::Back,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0.030f, 0.075f, 0},
     {0.032f, 0.240f, 0},
     3.0f,
     2.0f,
     12,
     1,
     false},
    {"sacral dimple",
     DetailRegion::Lumbar,
     View::Back,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0.038f, 0.070f, 0},
     {0.038f, 0.076f, 0},
     -3.5f,
     -3.5f,
     9,
     1,
     false},
    {"scapula medial border",
     DetailRegion::Back,
     View::Back,
     Group::Torso,
     Set::Shoulder,
     "Neck",
     {0.068f, -0.055f, 0},
     {0.092f, -0.190f, 0},
     2.6f,
     2.6f,
     10,
     1,
     false},
    {"scapula inferior angle",
     DetailRegion::Back,
     View::Back,
     Group::Torso,
     Set::Shoulder,
     "Neck",
     {0.094f, -0.195f, 0},
     {0.094f, -0.190f, 0},
     2.6f,
     2.6f,
     11,
     1,
     false},
    {"rhomboid hollow",
     DetailRegion::Back,
     View::Back,
     Group::Torso,
     Set::Shoulder,
     "Neck",
     {0.045f, -0.070f, 0},
     {0.070f, -0.180f, 0},
     -2.0f,
     -1.6f,
     10,
     1,
     false},
    {"scapular spine",
     DetailRegion::Back,
     View::Back,
     Group::Torso,
     Set::Shoulder,
     "Neck",
     {0.075f, -0.062f, 0},
     {0.160f, -0.020f, 0},
     2.0f,
     2.0f,
     9,
     1,
     false},
    // Elbow (back of the arm in the rest A-pose).
    {"olecranon",
     DetailRegion::Elbow,
     View::Back,
     Group::Arm,
     Set::Arm,
     "LowerArm.L",
     {0, 0.004f, 0},
     {0, -0.004f, 0},
     4.5f,
     4.5f,
     11,
     1,
     false},
    // Knee (front).
    {"patella",
     DetailRegion::Knee,
     View::Front,
     Group::Leg,
     Set::Leg,
     "LowerLeg.L",
     {0, 0.012f, 0},
     {0, 0.032f, 0},
     5.0f,
     5.0f,
     17,
     2,
     false},
    {"patellar tendon",
     DetailRegion::Knee,
     View::Front,
     Group::Leg,
     Set::Leg,
     "LowerLeg.L",
     {0, -0.008f, 0},
     {0, -0.050f, 0},
     2.2f,
     1.2f,
     8,
     1,
     false},
    {"infrapatellar hollow, medial",
     DetailRegion::Knee,
     View::Front,
     Group::Leg,
     Set::Leg,
     "LowerLeg.L",
     {-0.024f, -0.012f, 0},
     {-0.024f, -0.008f, 0},
     -3.5f,
     -3.5f,
     9,
     1,
     false},
    {"infrapatellar hollow, lateral",
     DetailRegion::Knee,
     View::Front,
     Group::Leg,
     Set::Leg,
     "LowerLeg.L",
     {0.024f, -0.012f, 0},
     {0.024f, -0.008f, 0},
     -3.5f,
     -3.5f,
     9,
     1,
     false},
    {"vastus medialis",
     DetailRegion::Knee,
     View::Front,
     Group::Leg,
     Set::Leg,
     "LowerLeg.L",
     {-0.030f, 0.065f, 0},
     {-0.028f, 0.085f, 0},
     3.5f,
     3.0f,
     15,
     1,
     false},
    {"suprapatellar hollow",
     DetailRegion::Knee,
     View::Front,
     Group::Leg,
     Set::Leg,
     "LowerLeg.L",
     {0.028f, 0.060f, 0},
     {0.026f, 0.070f, 0},
     -2.5f,
     -2.5f,
     12,
     1,
     false},
    // Ankle.
    {"medial malleolus",
     DetailRegion::Ankle,
     View::Medial,
     Group::Leg,
     Set::Ankle,
     "Foot.L",
     {0, 0.010f, -0.002f},
     {0, 0.014f, -0.002f},
     4.5f,
     4.5f,
     10,
     1,
     false},
    {"lateral malleolus",
     DetailRegion::Ankle,
     View::Lateral,
     Group::Leg,
     Set::Ankle,
     "Foot.L",
     {0, -0.002f, -0.015f},
     {0, 0.004f, -0.015f},
     4.5f,
     4.5f,
     10,
     1,
     false},
    {"achilles hollow, medial",
     DetailRegion::Ankle,
     View::Medial,
     Group::Leg,
     Set::Ankle,
     "Foot.L",
     {0, 0.020f, -0.040f},
     {0, 0.040f, -0.040f},
     -3.5f,
     -3.5f,
     9,
     1,
     false},
    {"achilles hollow, lateral",
     DetailRegion::Ankle,
     View::Lateral,
     Group::Leg,
     Set::Ankle,
     "Foot.L",
     {0, 0.020f, -0.042f},
     {0, 0.040f, -0.042f},
     -3.5f,
     -3.5f,
     9,
     1,
     false},
};

std::string mirrored(std::string_view n, bool right) {
    std::string s(n);
    if (right && s.size() > 2 && s.ends_with(".L")) s.back() = 'R';
    return s;
}

// Joint sets as bit masks over the layout.
std::uint64_t set_mask(Set set, bool right) {
    std::uint64_t m = 0;
    const auto add = [&](std::string_view n, bool sided) {
        const int j = joint(sided ? mirrored(n, right) : std::string(n));
        if (j >= 0) m |= std::uint64_t(1) << j;
    };
    switch (set) {
    case Set::Trunk:
        for (const char* n : {"Hips", "Spine", "Chest", "Neck", "Shoulder.L", "Shoulder.R"})
            add(n, false);
        break;
    case Set::Shoulder:
        for (const char* n : {"Spine", "Chest", "Neck"})
            add(n, false);
        add("Shoulder.L", true);
        add("UpperArm.L", true);
        break;
    case Set::Arm:
        for (const char* n : {"UpperArm.L", "UpperArmTwist.L", "LowerArm.L", "LowerArmTwist.L"})
            add(n, true);
        break;
    case Set::Leg:
        for (const char* n : {"UpperLeg.L", "UpperLegTwist.L", "LowerLeg.L"})
            add(n, true);
        break;
    case Set::Ankle:
        for (const char* n : {"LowerLeg.L", "Foot.L"})
            add(n, true);
        break;
    }
    return m;
}

struct Scales {
    float torso_x{1}, torso_y{1}, arm{1}, leg{1};
};

Scales scales(std::span<const Vec3> J) {
    static const int hips = joint("Hips"), neck = joint("Neck"), ua = joint("UpperArm.L"), la = joint("LowerArm.L"),
                     ul = joint("UpperLeg.L"), foot = joint("Foot.L");
    Scales s;
    s.torso_x = std::fabs(J[std::size_t(ua)].x - J[std::size_t(neck)].x) / 0.176f;
    s.torso_y = (J[std::size_t(neck)].y - J[std::size_t(hips)].y) / 0.518f;
    s.arm = math::length(J[std::size_t(la)] - J[std::size_t(ua)]) / 0.256f;
    s.leg = (J[std::size_t(ul)].y - J[std::size_t(foot)].y) / 0.839f;
    return s;
}

Vec3 scaled(Vec3 o, Group g, const Scales& s, float side) {
    switch (g) {
    case Group::Torso:
        return {o.x * s.torso_x * side, o.y * s.torso_y, o.z * s.torso_y};
    case Group::Arm:
        return {o.x * s.arm * side, o.y * s.arm, o.z * s.arm};
    case Group::Leg:
        return {o.x * s.leg * side, o.y * s.leg, o.z * s.leg};
    }
    return o;
}

// Farthest skin point from `a` along `dir`, within `radius` of the ray (the back's vertices can sit
// 23 mm apart) and `t_max` of `a` (so a ray does not run on into the other limb).
float probe(std::span<const Vec3> pos, Vec3 a, Vec3 dir, float t_max, float radius = 0.02f) {
    float best = 0;
    for (const Vec3& p : pos) {
        if (std::fabs(p.y - a.y) >= radius) continue; // every probe is horizontal
        const Vec3 d = p - a;
        const float t = math::dot(d, dir);
        if (t <= best || t > t_max) continue;
        const Vec3 off = d - dir * t;
        if (math::dot(off, off) < radius * radius) best = t;
    }
    return best;
}

} // namespace

std::array<float, kDetailRegions> detail_thickness(std::span<const Vec3> pos, std::span<const Vec3> J, bool right) {
    static const int hips = joint("Hips"), spine = joint("Spine"), chest = joint("Chest"), neck = joint("Neck");
    static const int la_l = joint("LowerArm.L"), ll_l = joint("LowerLeg.L"), foot_l = joint("Foot.L");
    static const int la_r = joint("LowerArm.R"), ll_r = joint("LowerLeg.R"), foot_r = joint("Foot.R");
    const int la = right ? la_r : la_l, ll = right ? ll_r : ll_l, foot = right ? foot_r : foot_l;
    const Scales s = scales(J);
    const auto at = [&](int j) { return J[std::size_t(j)]; };
    std::array<float, kDetailRegions> t{};
    const float ty = s.torso_y;
    t[std::size_t(DetailRegion::Neck)] = probe(pos, at(neck) + Vec3{0, 0.03f * ty, 0}, {0, 0, 1}, 0.15f) / ty;
    t[std::size_t(DetailRegion::Chest)] =
        probe(pos, Vec3{0.07f * s.torso_x, at(neck).y - 0.05f * ty, at(chest).z}, {0, 0, 1}, 0.3f, 0.035f) / ty;
    t[std::size_t(DetailRegion::Back)] =
        probe(pos, Vec3{0.07f * s.torso_x, at(chest).y + 0.13f * ty, at(chest).z}, {0, 0, -1}, 0.25f, 0.035f) / ty;
    t[std::size_t(DetailRegion::Lumbar)] =
        probe(pos, Vec3{0.035f * s.torso_x, at(spine).y, at(spine).z}, {0, 0, -1}, 0.25f, 0.035f) / ty;
    t[std::size_t(DetailRegion::Elbow)] = probe(pos, at(la), {0, 0, -1}, 0.1f) / s.arm;
    t[std::size_t(DetailRegion::Knee)] = probe(pos, at(ll) + Vec3{0, 0.02f * s.leg, 0}, {0, 0, 1}, 0.12f) / s.leg;
    const Vec3 f = at(foot);
    const float side = f.x >= at(hips).x ? 1.0f : -1.0f;
    t[std::size_t(DetailRegion::Ankle)] = probe(pos, f + Vec3{0, 0.01f * s.leg, 0}, {-side, 0, 0}, 0.07f) / s.leg;
    return t;
}

DetailVisibility detail_visibility(const BodyDetailRef& ref, std::span<const Vec3> pos, std::span<const Vec3> J) {
    DetailVisibility v{};
    if (!ref.ok) return v;
    for (int side = 0; side < 2; ++side) {
        const auto t = detail_thickness(pos, J, side == 1);
        const auto ratio = [&](DetailRegion r) {
            const std::size_t i = std::size_t(r);
            return ref.thickness[i] > 1e-4f ? t[i] / ref.thickness[i] : 1.0f;
        };
        // The neck and back probes mostly measure muscle and the rib cage (an athletic neck is
        // thicker, a heavy back barely deeper), so the whole torso fades with the larger of the chest
        // and lumbar depths, which carry the fat. Limbs fade with their own depth or half the
        // torso's, whichever is more.
        const float torso = std::max(ratio(DetailRegion::Chest), ratio(DetailRegion::Lumbar));
        const float limb_floor = 1.0f + 0.5f * (torso - 1.0f);
        for (std::size_t r = 0; r < kDetailRegions; ++r) {
            const auto region = DetailRegion(r);
            const bool limb =
                region == DetailRegion::Elbow || region == DetailRegion::Knee || region == DetailRegion::Ankle;
            const float k = limb ? std::max(ratio(region), limb_floor) : torso;
            v[std::size_t(side)][r] = smooth((1.25f - k) / 0.3f);
        }
    }
    return v;
}

void apply_body_detail(std::vector<Vec3>& pos, const BodyDetailInput& in, const DetailVisibility& vis) {
    if (in.J.size() < std::size_t(kLayoutJoints) || in.normals.size() < pos.size()) return;
    const Scales s = scales(in.J);
    const float mid_x = in.J[std::size_t(joint("Hips"))].x;
    std::vector<float> disp(pos.size(), 0.0f);
    // Every view direction is horizontal, so a feature's reach is bounded in y: bucket the
    // positions by height (1 cm rows) and scan only the rows a feature can touch.
    float y0 = pos.empty() ? 0.0f : pos[0].y, y1 = y0;
    for (const Vec3& p : pos) {
        y0 = std::min(y0, p.y);
        y1 = std::max(y1, p.y);
    }
    constexpr float kRow = 0.01f;
    const int rows = int((y1 - y0) / kRow) + 1;
    const auto row_of = [&](float y) { return std::clamp(int((y - y0) / kRow), 0, rows - 1); };
    std::vector<std::uint32_t> start(std::size_t(rows) + 1, 0), order(pos.size());
    for (const Vec3& p : pos)
        ++start[std::size_t(row_of(p.y)) + 1];
    for (int r = 0; r < rows; ++r)
        start[std::size_t(r) + 1] += start[std::size_t(r)];
    {
        std::vector<std::uint32_t> fill(start.begin(), start.end() - 1);
        for (std::size_t p = 0; p < pos.size(); ++p)
            order[fill[std::size_t(row_of(pos[p].y))]++] = std::uint32_t(p);
    }
    for (const Feature& f : kFeatures) {
        for (int sidei = 0; sidei < (f.midline ? 1 : 2); ++sidei) {
            const bool right = sidei == 1;
            const float v = vis[std::size_t(sidei)][std::size_t(f.region)];
            if (v < 0.02f) continue; // under 0.1 mm everywhere: not worth the scan
            const float side = right ? -1.0f : 1.0f;
            const int j = joint(mirrored(f.joint, right));
            if (j < 0) continue;
            const std::uint64_t mask = set_mask(f.set, right);
            Vec3 view{0, 0, 1};
            switch (f.view) {
            case View::Front:
                view = {0, 0, 1};
                break;
            case View::Back:
                view = {0, 0, -1};
                break;
            case View::Medial:
                view = {-side, 0, 0};
                break;
            case View::Lateral:
                view = {side, 0, 0};
                break;
            case View::NeckSide:
                view = math::normalize(Vec3{0.6f * side, 0, 0.8f});
                break;
            }
            const Vec3 base = in.J[std::size_t(j)];
            const Vec3 pa = base + scaled(f.a, f.group, s, side), pb = base + scaled(f.b, f.group, s, side);
            // Project onto the plane across the view direction.
            const auto flat = [&](Vec3 p) { return p - view * math::dot(p, view); };
            const Vec3 a2 = flat(pa), ab = flat(pb) - a2;
            const float len2 = math::dot(ab, ab);
            const float scale = f.group == Group::Torso ? s.torso_y : (f.group == Group::Arm ? s.arm : s.leg);
            const float sigma = f.sigma * 0.001f * scale;
            const float reach2 = 9.0f * sigma * sigma;
            const float reach = 3.0f * sigma;
            const std::uint32_t first = start[std::size_t(row_of(std::min(pa.y, pb.y) - reach))];
            const std::uint32_t last = start[std::size_t(row_of(std::max(pa.y, pb.y) + reach)) + 1];
            for (std::uint32_t o = first; o < last; ++o) {
                const std::size_t p = order[o];
                const Vec3 q = flat(pos[p]);
                const float t = len2 > 1e-10f ? std::clamp(math::dot(q - a2, ab) / len2, 0.0f, 1.0f) : 0.0f;
                const Vec3 d = q - (a2 + ab * t);
                const float d2 = math::dot(d, d);
                if (d2 >= reach2) continue;
                if (f.midline == false && (pos[p].x - mid_x) * side < 0.0f) continue;
                const float facing = smooth((math::dot(in.normals[p], view) - 0.15f) / 0.4f);
                if (facing <= 0.0f) continue;
                float w = 0;
                for (std::size_t k = 0; k < 4; ++k)
                    if (mask >> in.joints[p][k] & 1u) w += in.weights[p][k];
                const float gate = smooth((w - 0.3f) / 0.5f);
                if (gate <= 0.0f) continue;
                const float x = d2 / (sigma * sigma);
                const float prof = std::exp(-(f.power == 2 ? x * x : x));
                const float amp = (f.amp_a + (f.amp_b - f.amp_a) * t) * 0.001f * scale;
                disp[p] += amp * prof * facing * gate * v;
            }
        }
    }
    for (std::size_t p = 0; p < pos.size(); ++p)
        if (disp[p] != 0.0f) pos[p] = pos[p] + in.normals[p] * disp[p];
}

} // namespace gamut::anatomy::detail
