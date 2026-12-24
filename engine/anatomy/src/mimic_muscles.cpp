// SPDX-License-Identifier: Apache-2.0
// MIMIC limb muscle definition (ADR-0698). The scan-population mean (and MHR's identity space)
// leaves the arms and legs as smooth tubes even on muscular bodies: no deltoid cap, no biceps or
// triceps, no forearm masses, no quadriceps, hamstring or calf heads. Each muscle here is a belly
// laid out along one bone: a span of the bone (fractions from its joint to the next), an angle
// around it (0 the front, +90 the outer side, 180 the back, -90 the inner side; it may turn along
// the span, as the sartorius does) and a height in millimetres (negative for the grooves between
// muscles), pushed along the skin normal. Skin weights keep it on its limb; it fades with the
// limb's soft tissue like the landmarks (ADR-0645) and scales with SkinDetail::muscle.
#include "body_detail_internal.hpp"

#include <algorithm>
#include <cmath>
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

std::string side_name(std::string_view n, bool right) {
    std::string s(n);
    if (right && s.ends_with(".L")) s.back() = 'R';
    return s;
}

enum class Bone : std::uint8_t { UpperArm, Forearm, Thigh, Shin, Count };

struct BoneDef {
    const char *from, *to;
    std::array<const char*, 4> gate; // joints whose skin weights carry the bone's muscles
    DetailRegion region;             // soft-tissue fade
};
constexpr BoneDef kBones[] = {
    {"UpperArm.L", "LowerArm.L", {"Shoulder.L", "UpperArm.L", "UpperArmTwist.L", nullptr}, DetailRegion::Elbow},
    {"LowerArm.L", "Hand.L", {"LowerArm.L", "LowerArmTwist.L", nullptr, nullptr}, DetailRegion::Elbow},
    {"UpperLeg.L", "LowerLeg.L", {"UpperLeg.L", "UpperLegTwist.L", nullptr, nullptr}, DetailRegion::Knee},
    {"LowerLeg.L", "Foot.L", {"LowerLeg.L", nullptr, nullptr, nullptr}, DetailRegion::Knee},
};

struct Belly {
    const char* name;
    Bone bone;
    float t0, t1, peak;  // span along the bone (0 its joint .. 1 the next) and where it is fullest (also in t)
    float ang0, ang1;    // degrees around the bone at t0 and t1
    float width;         // degrees (Gaussian), around the bone
    float amp;           // millimetres at full definition (negative: a groove)
};

// Positions and spans judged against anatomy references and the mean, athletic and bodybuilder
// presets in the A-pose (palms facing the thighs, so the forearm is mid-pronated: its radial,
// thumb side faces forward).
constexpr Belly kBellies[] = {
    // Upper arm. The deltoid starts above the shoulder joint (negative t) and inserts at 45 %.
    {"deltoid, anterior", Bone::UpperArm, -0.12f, 0.46f, 0.12f, 20, 35, 32, 6.0f},
    {"deltoid, lateral", Bone::UpperArm, -0.14f, 0.50f, 0.12f, 88, 88, 34, 7.2f},
    {"deltoid, posterior", Bone::UpperArm, -0.10f, 0.46f, 0.14f, 150, 140, 30, 5.2f},
    {"deltopectoral groove", Bone::UpperArm, -0.05f, 0.30f, 0.15f, -5, 5, 15, -1.9f},
    {"biceps", Bone::UpperArm, 0.24f, 0.94f, 0.62f, 0, 0, 38, 8.4f},
    {"brachialis", Bone::UpperArm, 0.50f, 0.92f, 0.74f, 62, 58, 18, 2.8f},
    {"triceps, long and medial heads", Bone::UpperArm, 0.14f, 0.82f, 0.42f, 182, 182, 42, 6.8f},
    {"triceps, lateral head", Bone::UpperArm, 0.16f, 0.62f, 0.36f, 128, 128, 24, 4.4f},
    {"triceps tendon flat", Bone::UpperArm, 0.72f, 0.98f, 0.86f, 180, 180, 22, -1.6f},
    {"lateral intermuscular groove", Bone::UpperArm, 0.42f, 0.92f, 0.7f, 100, 96, 15, -2.1f},
    {"medial bicipital groove", Bone::UpperArm, 0.25f, 0.92f, 0.6f, -80, -85, 15, -2.2f},
    // Forearm: the muscle bellies fill its upper half and turn to tendon below.
    {"brachioradialis", Bone::Forearm, -0.06f, 0.62f, 0.18f, 40, 25, 26, 6.8f},
    {"wrist extensors", Bone::Forearm, 0.00f, 0.58f, 0.22f, 112, 120, 30, 4.8f},
    {"wrist flexors", Bone::Forearm, 0.00f, 0.60f, 0.24f, -48, -40, 40, 5.6f},
    {"ulnar groove", Bone::Forearm, 0.08f, 0.88f, 0.5f, -150, -150, 15, -1.8f},
    {"forearm taper", Bone::Forearm, 0.55f, 1.00f, 0.82f, 0, 0, 180, -1.3f},
    // Thigh.
    {"rectus femoris", Bone::Thigh, 0.10f, 0.86f, 0.45f, 4, 0, 26, 5.2f},
    {"vastus lateralis", Bone::Thigh, 0.18f, 0.92f, 0.56f, 62, 70, 30, 6.0f},
    {"sartorius groove", Bone::Thigh, 0.04f, 0.92f, 0.5f, 40, -105, 15, -1.9f},
    {"iliotibial band", Bone::Thigh, 0.28f, 0.96f, 0.65f, 100, 104, 15, -1.8f},
    {"hamstrings", Bone::Thigh, 0.18f, 0.86f, 0.45f, 180, 180, 48, 4.0f},
    {"hamstring split", Bone::Thigh, 0.56f, 0.97f, 0.82f, 182, 182, 15, -1.6f},
    {"adductors", Bone::Thigh, 0.04f, 0.50f, 0.2f, -92, -92, 34, 2.8f},
    // Lower leg.
    {"gastrocnemius, medial head", Bone::Shin, 0.06f, 0.52f, 0.28f, -152, -152, 30, 10.0f},
    {"gastrocnemius, lateral head", Bone::Shin, 0.06f, 0.46f, 0.25f, 150, 150, 26, 8.0f},
    {"gastrocnemius split", Bone::Shin, 0.12f, 0.50f, 0.3f, 180, 180, 15, -2.2f},
    {"soleus, medial", Bone::Shin, 0.36f, 0.76f, 0.52f, -118, -118, 20, 3.0f},
    {"soleus, lateral", Bone::Shin, 0.34f, 0.72f, 0.5f, 116, 116, 18, 2.4f},
    {"tibialis anterior", Bone::Shin, 0.06f, 0.66f, 0.26f, 34, 26, 22, 4.8f},
    {"tibial crest", Bone::Shin, 0.10f, 0.86f, 0.5f, -8, -10, 8, 1.6f},
    {"peroneals", Bone::Shin, 0.10f, 0.60f, 0.3f, 98, 100, 18, 2.4f},
};

float smooth01(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

// 0 at both ends, 1 at `peak` (a fraction of the span), smooth at the ends.
float along(float s, float peak) {
    if (s <= 0.0f || s >= 1.0f) return 0.0f;
    const float u = s < peak ? 0.5f * s / peak : 0.5f + 0.5f * (s - peak) / (1.0f - peak);
    const float v = std::sin(3.14159265f * u);
    return v * v;
}

float wrap_deg(float a) {
    while (a > 180.0f) a -= 360.0f;
    while (a < -180.0f) a += 360.0f;
    return a;
}
} // namespace

float muscle_definition(float muscle) noexcept {
    // -1 .. 1 -> 0.1 .. 1 (0.45 at the mean): a lean average body shows a little, a muscular one all.
    const float m = std::isfinite(muscle) ? std::clamp(muscle, -1.0f, 1.0f) : 0.0f;
    return m >= 0.0f ? 0.45f + 0.55f * m : 0.45f + 0.35f * m;
}

void apply_muscles(std::vector<Vec3>& pos, const BodyDetailInput& in, const DetailVisibility& vis, float definition) {
    if (definition <= 0.0f || in.J.size() < std::size_t(kLayoutJoints) || in.normals.size() < pos.size()) return;
    std::vector<float> disp(pos.size(), 0.0f);
    const float mid_x = in.J[std::size_t(joint("Hips"))].x;
    // Every gate joint on both sides: only vertices with real limb weight are visited per bone.
    std::uint64_t all = 0;
    for (const BoneDef& B : kBones)
        for (const char* g : B.gate)
            if (g)
                for (bool right : {false, true}) {
                    const int j = joint(side_name(g, right));
                    if (j >= 0 && j < 64) all |= std::uint64_t(1) << j;
                }
    const auto J_of = [&](const char* n) { return in.J[std::size_t(joint(n))]; };
    const float body_scale = std::clamp(
        (math::length(J_of("LowerLeg.L") - J_of("UpperLeg.L")) + math::length(J_of("Foot.L") - J_of("LowerLeg.L"))) / 0.84f,
        0.6f, 1.5f);
    std::vector<std::uint32_t> limb;
    for (std::size_t p = 0; p < pos.size(); ++p) {
        float w = 0;
        for (std::size_t q = 0; q < 4; ++q)
            if (in.joints[p][q] < 64 && (all >> in.joints[p][q] & 1u)) w += in.weights[p][q];
        if (w > 0.25f) limb.push_back(std::uint32_t(p));
    }
    for (int sidei = 0; sidei < 2; ++sidei) {
        const bool right = sidei == 1;
        const float side = right ? -1.0f : 1.0f;
        for (std::size_t bi = 0; bi < std::size_t(Bone::Count); ++bi) {
            const BoneDef& B = kBones[bi];
            const int j0 = joint(side_name(B.from, right)), j1 = joint(side_name(B.to, right));
            if (j0 < 0 || j1 < 0) continue;
            const float v = vis[std::size_t(sidei)][std::size_t(B.region)];
            if (v < 0.02f) continue;
            std::uint64_t mask = 0;
            for (const char* g : B.gate)
                if (g) {
                    const int j = joint(side_name(g, right));
                    if (j >= 0 && j < 64) mask |= std::uint64_t(1) << j;
                }
            const Vec3 a = in.J[std::size_t(j0)], b = in.J[std::size_t(j1)];
            const float len = math::length(b - a);
            if (len < 1e-4f) continue;
            const Vec3 ax = (b - a) * (1.0f / len);
            // Frame around the bone: front (+z) and outer side (+x on the left), made orthogonal.
            Vec3 fr = Vec3{0, 0, 1} - ax * ax.z;
            fr = math::normalize(fr);
            Vec3 lat = Vec3{side, 0, 0} - ax * (ax.x * side);
            lat = math::normalize(lat - fr * math::dot(lat, fr));
            // Millimetres scale with the body (its leg length against the mean body's 0.84 m), not
            // with each bone: shoulder width moves the upper arm joint, and the tape measurements
            // must not follow it.
            const float k = 0.001f * body_scale* definition * v;
            for (const std::uint32_t p : limb) {
                if ((pos[p].x - mid_x) * side < 0.0f) continue;
                float w = 0;
                for (std::size_t q = 0; q < 4; ++q)
                    if (in.joints[p][q] < 64 && (mask >> in.joints[p][q] & 1u)) w += in.weights[p][q];
                const float gate = smooth01((w - 0.25f) / 0.5f);
                if (gate <= 0.0f) continue;
                const Vec3 d = pos[p] - a;
                const float t = math::dot(d, ax) / len;
                if (t < -0.2f || t > 1.05f) continue;
                const Vec3 r = d - ax * (t * len);
                const float ang = std::atan2(math::dot(r, lat), math::dot(r, fr)) * (180.0f / 3.14159265f);
                float h = 0;
                for (const Belly& m : kBellies) {
                    if (std::size_t(m.bone) != bi || t <= m.t0 || t >= m.t1) continue;
                    const float s = (t - m.t0) / (m.t1 - m.t0);
                    const float centre = m.ang0 + (m.ang1 - m.ang0) * s;
                    const float da = wrap_deg(ang - centre) / m.width;
                    h += m.amp * along(s, (m.peak - m.t0) / (m.t1 - m.t0)) * std::exp(-da * da);
                }
                // Skin facing the body (the inner arm against the chest, the inner thigh against the
                // other) is left alone: bulging it only feeds the rest-contact pass (ADR-0641).
                float facing = 1.0f;
                if (bi == std::size_t(Bone::UpperArm) || bi == std::size_t(Bone::Thigh))
                    facing = smooth01((in.normals[p].x * side + 0.6f) / 0.4f);
                disp[p] += h * k * gate * facing;
            }
        }
    }
    for (std::size_t p = 0; p < pos.size(); ++p)
        if (disp[p] != 0.0f) pos[p] = pos[p] + in.normals[p] * disp[p];
}

} // namespace gamut::anatomy::detail
