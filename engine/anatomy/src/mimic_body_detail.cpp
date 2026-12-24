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
enum class Set : std::uint8_t { Trunk, Shoulder, Arm, Leg, Ankle, Hip, Hand };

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
    bool masculine{false}; // scaled by BodyDetailInput::masculine (a breast covers it otherwise)
    bool soft{false};      // soft-tissue form (the buttock and its fold): fat does not hide it
};

// Positions measured on the mean MHR body (1.734 m) against its joints (Neck 1.450 m, Hips 0.932 m,
// LowerLeg.L 0.495 m, Foot.L 0.075 m), then checked by eye on the mean, male and female presets.
constexpr Feature kFeatures[] = {
    // Neck and collar (front).
    // Laryngeal prominence (ADR-0660): the thyroid cartilage's angle, 2-3.5 cm above the jugular notch
    // on MHR's short front neck (the chin's underside starts at about 4.5 cm), pronounced in men only.
    {"laryngeal prominence",
     DetailRegion::Neck,
     View::Front,
     Group::Torso,
     Set::Trunk,
     "Neck",
     {0, 0.020f, 0},
     {0, 0.034f, 0},
     5.5f,
     7.5f,
     9,
     1,
     true,
     true},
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
     -7.5f,
     -3.5f,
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
     4.5f,
     3.0f,
     12,
     1,
     false},
    // Male chest (ADR-0654): the pectoral mass, its lower border and the sternal furrow between
    // them (masculine only: on a feminine chest the breast covers the lower border).
    {"pectoral mass",
     DetailRegion::Chest,
     View::Front,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0.045f, 0.385f, 0},
     {0.100f, 0.375f, 0},
     3.5f,
     3.0f,
     32,
     2,
     false,
     true},
    {"lower pectoral border",
     DetailRegion::Chest,
     View::Front,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0.022f, 0.312f, 0},
     {0.135f, 0.368f, 0},
     -5.0f,
     -3.2f,
     10,
     1,
     false,
     true},
    {"sternal furrow",
     DetailRegion::Chest,
     View::Front,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0, 0.405f, 0},
     {0, 0.315f, 0},
     -3.0f,
     -2.2f,
     10,
     1,
     true,
     true},
    // Abdomen and pelvis (ADR-0654): the infrasternal angle and the costal margin, the linea alba,
    // the anterior superior iliac spines and the inguinal grooves, all faded by the torso's fat.
    {"epigastric hollow",
     DetailRegion::Chest,
     View::Front,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0, 0.272f, 0},
     {0, 0.272f, 0},
     -3.8f,
     -3.8f,
     18,
     1,
     true},
    {"linea alba",
     DetailRegion::Lumbar,
     View::Front,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0, 0.300f, 0},
     {0, 0.132f, 0},
     -3.0f,
     -1.8f,
     7,
     1,
     true},
    {"costal margin",
     DetailRegion::Chest,
     View::Front,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0.020f, 0.292f, 0},
     {0.102f, 0.172f, 0},
     3.0f,
     2.2f,
     11,
     1,
     false},
    // Rectus abdominis (ADR-0658): three tendinous intersections, the "six-pack" lines, at the
    // navel, halfway to the xiphoid and just below it; fat hides them on all but lean bodies.
    {"upper tendinous intersection",
     DetailRegion::Chest,
     View::Front,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0.010f, 0.262f, 0},
     {0.066f, 0.256f, 0},
     -3.5f,
     -2.2f,
     7,
     1,
     false},
    {"middle tendinous intersection",
     DetailRegion::Chest,
     View::Front,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0.010f, 0.200f, 0},
     {0.066f, 0.196f, 0},
     -3.5f,
     -2.2f,
     7,
     1,
     false},
    {"lower tendinous intersection",
     DetailRegion::Chest,
     View::Front,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0.010f, 0.140f, 0},
     {0.066f, 0.138f, 0},
     -3.5f,
     -2.2f,
     7,
     1,
     false},
    {"linea semilunaris",
     DetailRegion::Lumbar,
     View::Front,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0.074f, 0.250f, 0},
     {0.064f, 0.070f, 0},
     -2.0f,
     -1.4f,
     8,
     1,
     false},
    {"anterior superior iliac spine",
     DetailRegion::Lumbar,
     View::Front,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0.115f, 0.045f, 0},
     {0.115f, 0.045f, 0},
     3.2f,
     3.2f,
     12,
     1,
     false},
    {"inguinal groove",
     DetailRegion::Lumbar,
     View::Front,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0.110f, 0.028f, 0},
     {0.042f, -0.058f, 0},
     -3.5f,
     -2.0f,
     9,
     1,
     false},
    // Buttock form (ADR-0656): a rounded cheek above the fold, and the hollow behind the greater
    // trochanter where gluteus medius meets maximus on lean bodies.
    {"gluteal mass",
     DetailRegion::Lumbar,
     View::Back,
     Group::Torso,
     Set::Hip,
     "Hips",
     {0.060f, -0.060f, 0},
     {0.070f, -0.085f, 0},
     7.0f,
     9.0f,
     34,
     2,
     false,
     false,
     true},
    {"trochanteric hollow",
     DetailRegion::Lumbar,
     View::Lateral,
     Group::Torso,
     Set::Hip,
     "Hips",
     {0.140f, -0.020f, 0},
     {0.140f, -0.060f, 0},
     -3.5f,
     -2.5f,
     18,
     1,
     false},
    // Flank (ADR-0662): the external oblique's flank pad above the iliac crest, and the iliac
    // furrow under it. Seen from the side; fat fades them. The serratus digitations wait for the
    // normal bake: the flank's vertices sit 2-3 cm apart, too sparse for 6 mm bumps.
    {"external oblique flank pad",
     DetailRegion::Lumbar,
     View::Lateral,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0, 0.135f, -0.015f},
     {0, 0.105f, 0.035f},
     3.0f,
     3.5f,
     20,
     2,
     false,
     true,
     false},
    {"iliac furrow",
     DetailRegion::Lumbar,
     View::Lateral,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0, 0.088f, -0.030f},
     {0, 0.058f, 0.070f},
     -2.8f,
     -2.0f,
     12,
     1,
     false,
     false,
     false},
    // Buttocks (ADR-0654): the gluteal fold, deepest medially, and the intergluteal cleft.
    {"gluteal fold",
     DetailRegion::Lumbar,
     View::Back,
     Group::Torso,
     Set::Hip,
     "Hips",
     {0.025f, -0.125f, 0},
     {0.115f, -0.105f, 0},
     -7.0f,
     -2.0f,
     8,
     1,
     false,
     false,
     true},
    {"intergluteal cleft",
     DetailRegion::Lumbar,
     View::Back,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0, -0.010f, 0},
     {0, -0.100f, 0},
     -5.0f,
     -3.5f,
     8,
     1,
     true},
    {"sacral dimple",
     DetailRegion::Lumbar,
     View::Back,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0.038f, 0.070f, 0},
     {0.038f, 0.076f, 0},
     -5.0f,
     -5.0f,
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
     3.6f,
     3.2f,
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
     3.6f,
     3.6f,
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
    // Back muscles (ADR-0699): the upper trapezius slope from the neck to the acromion, the lower
    // trapezius beside the spine, infraspinatus on the scapula, teres major from the inferior angle
    // to the arm, and the latissimus dorsi wing down the side of the back.
    {"upper trapezius",
     DetailRegion::Back,
     View::Back,
     Group::Torso,
     Set::Shoulder,
     "Neck",
     {0.030f, 0.020f, 0},
     {0.130f, -0.030f, 0},
     5.2f,
     2.8f,
     20,
     1,
     false},
    {"lower trapezius",
     DetailRegion::Back,
     View::Back,
     Group::Torso,
     Set::Trunk,
     "Chest",
     {0.030f, 0.208f, 0},
     {0.016f, 0.028f, 0},
     3.4f,
     3.0f,
     16,
     1,
     false},
    {"infraspinatus",
     DetailRegion::Back,
     View::Back,
     Group::Torso,
     Set::Shoulder,
     "Neck",
     {0.095f, -0.095f, 0},
     {0.120f, -0.140f, 0},
     3.2f,
     2.8f,
     16,
     1,
     false},
    {"teres major",
     DetailRegion::Back,
     View::Back,
     Group::Torso,
     Set::Shoulder,
     "Chest",
     {0.108f, 0.128f, 0},
     {0.126f, 0.138f, 0},
     4.0f,
     3.6f,
     11,
     1,
     false},
    {"latissimus dorsi",
     DetailRegion::Lumbar,
     View::Back,
     Group::Torso,
     Set::Trunk,
     "Chest",
     {0.124f, 0.078f, 0},
     {0.110f, -0.012f, 0},
     6.0f,
     5.4f,
     22,
     1,
     false},
    {"latissimus dorsi, lower",
     DetailRegion::Lumbar,
     View::Back,
     Group::Torso,
     Set::Trunk,
     "Chest",
     {0.110f, -0.012f, 0},
     {0.098f, -0.072f, 0},
     5.4f,
     1.6f,
     20,
     1,
     false},
    {"latissimus edge",
     DetailRegion::Lumbar,
     View::Back,
     Group::Torso,
     Set::Trunk,
     "Chest",
     {0.098f, 0.063f, 0},
     {0.080f, -0.052f, 0},
     -2.0f,
     -1.8f,
     10,
     1,
     false},
    // Knuckles (ADR-0661): the metacarpal heads and the proximal interphalangeal joints on the back of
    // the hand, which faces outward in the rest A-pose. They fade with the arm's soft tissue.
    {"index knuckle",
     DetailRegion::Elbow,
     View::Lateral,
     Group::Arm,
     Set::Hand,
     "Index1.L",
     {0, 0, 0},
     {0, 0, 0},
     4.2f,
     4.2f,
     5,
     1,
     false,
     false,
     true},
    {"middle knuckle",
     DetailRegion::Elbow,
     View::Lateral,
     Group::Arm,
     Set::Hand,
     "Middle1.L",
     {0, 0, 0},
     {0, 0, 0},
     4.6f,
     4.6f,
     5,
     1,
     false,
     false,
     true},
    {"ring knuckle",
     DetailRegion::Elbow,
     View::Lateral,
     Group::Arm,
     Set::Hand,
     "Ring1.L",
     {0, 0, 0},
     {0, 0, 0},
     4.2f,
     4.2f,
     5,
     1,
     false,
     false,
     true},
    {"pinky knuckle",
     DetailRegion::Elbow,
     View::Lateral,
     Group::Arm,
     Set::Hand,
     "Pinky1.L",
     {0, 0, 0},
     {0, 0, 0},
     3.6f,
     3.6f,
     5,
     1,
     false,
     false,
     true},
    {"index finger joint",
     DetailRegion::Elbow,
     View::Lateral,
     Group::Arm,
     Set::Hand,
     "Index2.L",
     {0, 0, 0},
     {0, 0, 0},
     1.6f,
     1.6f,
     5,
     1,
     false,
     false,
     true},
    {"middle finger joint",
     DetailRegion::Elbow,
     View::Lateral,
     Group::Arm,
     Set::Hand,
     "Middle2.L",
     {0, 0, 0},
     {0, 0, 0},
     1.6f,
     1.6f,
     5,
     1,
     false,
     false,
     true},
    {"ring finger joint",
     DetailRegion::Elbow,
     View::Lateral,
     Group::Arm,
     Set::Hand,
     "Ring2.L",
     {0, 0, 0},
     {0, 0, 0},
     1.6f,
     1.6f,
     5,
     1,
     false,
     false,
     true},
    {"pinky finger joint",
     DetailRegion::Elbow,
     View::Lateral,
     Group::Arm,
     Set::Hand,
     "Pinky2.L",
     {0, 0, 0},
     {0, 0, 0},
     1.6f,
     1.6f,
     5,
     1,
     false,
     false,
     true},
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
    case Set::Hip: // the buttock: pelvis and thigh, where the gluteal fold crosses the skin weights
        add("Hips", false);
        add("UpperLeg.L", true);
        add("UpperLegTwist.L", true);
        break;
    case Set::Leg:
        for (const char* n : {"UpperLeg.L", "UpperLegTwist.L", "LowerLeg.L"})
            add(n, true);
        break;
    case Set::Ankle:
        for (const char* n : {"LowerLeg.L", "Foot.L"})
            add(n, true);
        break;
    case Set::Hand: // the back of the hand and the proximal finger segments
        for (const char* n : {"Hand.L", "Index1.L", "Middle1.L", "Ring1.L", "Pinky1.L", "Index2.L", "Middle2.L", "Ring2.L",
                              "Pinky2.L"})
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
    // Depths are against the body's stature (torso plus leg length, ADR-0699), not the torso length
    // alone: a 5 cm shorter torso read as 10 % deeper and faded every torso landmark to 0.17.
    const float body = (0.518f * ty + 0.839f * s.leg) / (0.518f + 0.839f);
    // The torso probes sit on this side of the midline (ADR-0646; before, both sides read the left).
    const float sx = at(la).x >= at(hips).x ? 1.0f : -1.0f;
    t[std::size_t(DetailRegion::Neck)] = probe(pos, at(neck) + Vec3{0, 0.03f * ty, 0}, {0, 0, 1}, 0.15f) / body;
    t[std::size_t(DetailRegion::Chest)] =
        probe(pos, Vec3{sx * 0.07f * s.torso_x, at(neck).y - 0.05f * ty, at(chest).z}, {0, 0, 1}, 0.3f, 0.035f) / body;
    t[std::size_t(DetailRegion::Back)] =
        probe(pos, Vec3{sx * 0.07f * s.torso_x, at(chest).y + 0.13f * ty, at(chest).z}, {0, 0, -1}, 0.25f, 0.035f) / body;
    t[std::size_t(DetailRegion::Lumbar)] =
        probe(pos, Vec3{sx * 0.035f * s.torso_x, at(spine).y, at(spine).z}, {0, 0, -1}, 0.25f, 0.035f) / body;
    t[std::size_t(DetailRegion::Elbow)] = probe(pos, at(la), {0, 0, -1}, 0.1f) / s.arm;
    t[std::size_t(DetailRegion::Knee)] = probe(pos, at(ll) + Vec3{0, 0.02f * s.leg, 0}, {0, 0, 1}, 0.12f) / s.leg;
    const Vec3 f = at(foot);
    const float side = f.x >= at(hips).x ? 1.0f : -1.0f;
    t[std::size_t(DetailRegion::Ankle)] = probe(pos, f + Vec3{0, 0.01f * s.leg, 0}, {-side, 0, 0}, 0.07f) / s.leg;
    return t;
}

DetailVisibility detail_visibility(const BodyDetailRef& ref, std::span<const Vec3> pos, std::span<const Vec3> J,
                                   std::array<float, 2>* torso_ratio) {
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
        if (torso_ratio) (*torso_ratio)[std::size_t(side)] = torso;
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
        if (f.masculine && in.masculine <= 0.0f) continue;
        for (int sidei = 0; sidei < (f.midline ? 1 : 2); ++sidei) {
            const bool right = sidei == 1;
            // Each half of a midline feature follows its own side (+x is the left), so a one-sided
            // girth leaves the other half put.
            const std::size_t r = std::size_t(f.region);
            const float v = f.midline ? std::max(vis[0][r], vis[1][r]) : vis[std::size_t(sidei)][r];
            if (v < 0.02f && !f.soft) continue; // under 0.1 mm everywhere: not worth the scan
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
                const float amp = (f.amp_a + (f.amp_b - f.amp_a) * t) * 0.001f * scale * (f.masculine ? in.masculine : 1.0f);
                const float vp = f.soft ? 1.0f : f.midline ? vis[pos[p].x > mid_x ? 0 : 1][r] : v;
                disp[p] += amp * prof * facing * gate * vp;
            }
        }
    }
    for (std::size_t p = 0; p < pos.size(); ++p)
        if (disp[p] != 0.0f) pos[p] = pos[p] + in.normals[p] * disp[p];
}


// ---- Fine relief in the normal map (ADR-0662) --------------------------------------------------
// Landmarks narrower than the skin's vertex spacing (2-3 cm on the flank, 1 cm on the hand) cannot
// be geometry. These are evaluated per texel by the skin bake and only bend the normal: the
// serratus anterior and external oblique slips on the ribs, and the extensor tendons on the back of
// the hand. Same capsules, gates and fades as kFeatures.

namespace {

constexpr Feature kFineFeatures[] = {
    // Serratus anterior: four slips on ribs 5-8, down and forward from the latissimus edge to
    // under the pectoral, about 2.5-3 cm apart; then three external oblique slips that
    // interdigitate with the lowest of them, further forward.
    {"serratus slip 1",
     DetailRegion::Chest,
     View::Lateral,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0, 0.345f, -0.008f},
     {0, 0.325f, 0.045f},
     1.28f,
     0.80f,
     7,
     1,
     false,
     true},
    {"serratus slip 2",
     DetailRegion::Chest,
     View::Lateral,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0, 0.318f, -0.010f},
     {0, 0.296f, 0.048f},
     1.44f,
     0.88f,
     7,
     1,
     false,
     true},
    {"serratus slip 3",
     DetailRegion::Chest,
     View::Lateral,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0, 0.290f, -0.012f},
     {0, 0.266f, 0.050f},
     1.44f,
     0.88f,
     7,
     1,
     false,
     true},
    {"serratus slip 4",
     DetailRegion::Chest,
     View::Lateral,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0, 0.262f, -0.012f},
     {0, 0.240f, 0.046f},
     1.20f,
     0.72f,
     7,
     1,
     false,
     true},
    {"oblique slip 1",
     DetailRegion::Lumbar,
     View::Lateral,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0, 0.250f, 0.040f},
     {0, 0.226f, 0.078f},
     0.96f,
     0.48f,
     6,
     1,
     false,
     true},
    {"oblique slip 2",
     DetailRegion::Lumbar,
     View::Lateral,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0, 0.222f, 0.036f},
     {0, 0.196f, 0.080f},
     0.96f,
     0.48f,
     6,
     1,
     false,
     true},
    {"oblique slip 3",
     DetailRegion::Lumbar,
     View::Lateral,
     Group::Torso,
     Set::Trunk,
     "Hips",
     {0, 0.196f, 0.030f},
     {0, 0.170f, 0.078f},
     0.80f,
     0.40f,
     6,
     1,
     false,
     true},
    // Extensor digitorum tendons fanning from the wrist to each knuckle.
    {"index extensor",
     DetailRegion::Elbow,
     View::Lateral,
     Group::Arm,
     Set::Hand,
     "Hand.L",
     {0, -0.010f, 0.004f},
     {0, -0.062f, 0.020f},
     1.2f,
     1.4f,
     2.2f,
     1,
     false,
     false,
     true},
    {"middle extensor",
     DetailRegion::Elbow,
     View::Lateral,
     Group::Arm,
     Set::Hand,
     "Hand.L",
     {0, -0.010f, -0.002f},
     {0, -0.057f, 0.000f},
     1.2f,
     1.4f,
     2.2f,
     1,
     false,
     false,
     true},
    {"ring extensor",
     DetailRegion::Elbow,
     View::Lateral,
     Group::Arm,
     Set::Hand,
     "Hand.L",
     {0, -0.010f, -0.008f},
     {0, -0.054f, -0.018f},
     1.1f,
     1.3f,
     2.2f,
     1,
     false,
     false,
     true},
    {"pinky extensor",
     DetailRegion::Elbow,
     View::Lateral,
     Group::Arm,
     Set::Hand,
     "Hand.L",
     {0, -0.010f, -0.013f},
     {0, -0.050f, -0.034f},
     1.0f,
     1.2f,
     2.0f,
     1,
     false,
     false,
     true},
};

} // namespace

FineRelief fine_relief(std::span<const Vec3> J, const DetailVisibility& vis, float masculine) {
    FineRelief r;
    if (J.size() < std::size_t(kLayoutJoints)) return r;
    const Scales s = scales(J);
    r.mid_x = J[std::size_t(joint("Hips"))].x;
    for (const Feature& f : kFineFeatures) {
        if (f.masculine && masculine <= 0.0f) continue;
        for (int sidei = 0; sidei < 2; ++sidei) {
            const bool right = sidei == 1;
            const float v = f.soft ? 1.0f : vis[std::size_t(sidei)][std::size_t(f.region)];
            const float amp_scale = v * (f.masculine ? masculine : 1.0f);
            if (amp_scale < 0.02f) continue;
            const int j = joint(mirrored(f.joint, right));
            if (j < 0) continue;
            const float side = right ? -1.0f : 1.0f;
            FineRelief::Seg g;
            g.view = f.view == View::Lateral ? Vec3{side, 0, 0} : f.view == View::Medial ? Vec3{-side, 0, 0}
                     : f.view == View::Back ? Vec3{0, 0, -1} : Vec3{0, 0, 1};
            const Vec3 base = J[std::size_t(j)];
            const Vec3 pa = base + scaled(f.a, f.group, s, side), pb = base + scaled(f.b, f.group, s, side);
            g.a = pa - g.view * math::dot(pa, g.view);
            g.ab = (pb - g.view * math::dot(pb, g.view)) - g.a;
            const float scale = f.group == Group::Torso ? s.torso_y : (f.group == Group::Arm ? s.arm : s.leg);
            g.sigma = f.sigma * 0.001f * scale;
            g.amp_a = f.amp_a * 0.001f * scale * amp_scale;
            g.amp_b = f.amp_b * 0.001f * scale * amp_scale;
            g.side = side;
            g.mask = set_mask(f.set, right);
            const float reach = 3.0f * g.sigma;
            g.y0 = std::min(pa.y, pb.y) - reach, g.y1 = std::max(pa.y, pb.y) + reach;
            r.segs.push_back(g);
        }
    }
    return r;
}

float fine_gate(const FineRelief::Seg& g, const std::array<std::uint8_t, 4>& joints, const std::array<float, 4>& weights) {
    float w = 0;
    for (std::size_t k = 0; k < 4; ++k)
        if (g.mask >> joints[k] & 1u) w += weights[k];
    return smooth((w - 0.3f) / 0.5f);
}

float fine_height(const FineRelief& r, std::span<const std::uint32_t> segs, std::span<const float> gates, Vec3 p, Vec3 n) {
    float h = 0;
    for (std::size_t i = 0; i < segs.size(); ++i) {
        const FineRelief::Seg& g = r.segs[segs[i]];
        if (p.y < g.y0 || p.y > g.y1 || (p.x - r.mid_x) * g.side < 0.0f) continue;
        const float facing = smooth((math::dot(n, g.view) - 0.15f) / 0.4f);
        if (facing <= 0.0f) continue;
        const Vec3 q = p - g.view * math::dot(p, g.view);
        const float len2 = math::dot(g.ab, g.ab);
        const float t = len2 > 1e-10f ? std::clamp(math::dot(q - g.a, g.ab) / len2, 0.0f, 1.0f) : 0.0f;
        const Vec3 d = q - (g.a + g.ab * t);
        const float x = math::dot(d, d) / (g.sigma * g.sigma);
        if (x >= 9.0f) continue;
        h += (g.amp_a + (g.amp_b - g.amp_a) * t) * std::exp(-x) * facing * gates[i];
    }
    return h;
}

// ---- Micro-detail: navel and nipple-areola complex (ADR-0646) --------------------------------

namespace {

// Mean-body anchors (1.734 m; Hips 0.932 m, Neck 1.450 m). The navel sits about 1 cm below the
// iliac crests, at about 0.6 of stature; the nipples about 10 cm off the midline (inter-nipple
// distance 19-25 cm) and 15.6 cm below the jugular notch (notch to nipple about 18.5 cm).
constexpr float kNavelAboveHips = 0.108f, kNippleOut = 0.100f, kNippleBelowNeck = 0.156f;

// The front-surface position nearest (x, y) in the frontal plane: the most forward of the
// positions within 3 cm, then the one nearest in x and y among those within 2 cm of its depth.
Vec3 front_point(std::span<const Vec3> pos, float x, float y) {
    float front = -1.0f;
    for (const Vec3& p : pos)
        if (std::fabs(p.x - x) < 0.03f && std::fabs(p.y - y) < 0.03f) front = std::max(front, p.z);
    Vec3 best{x, y, -1.0f};
    float bd = 1e9f;
    for (const Vec3& p : pos) {
        const float d = (p.x - x) * (p.x - x) + (p.y - y) * (p.y - y);
        if (p.z > front - 0.02f && d < bd) bd = d, best = p;
    }
    return best;
}

} // namespace

MicroAnchors micro_anchors(std::span<const Vec3> pos, std::span<const Vec3> J) {
    const float hips = J[std::size_t(joint("Hips"))].y, neck = J[std::size_t(joint("Neck"))].y;
    MicroAnchors m;
    m.navel = front_point(pos, 0.0f, hips + kNavelAboveHips);
    m.nipple_l = front_point(pos, kNippleOut, neck - kNippleBelowNeck);
    m.nipple_r = front_point(pos, -kNippleOut, neck - kNippleBelowNeck);
    return m;
}

int micro_refine_level(const MicroAnchors& m, Vec3 c) {
    const auto lvl = [&](Vec3 a, float r1, float r2, float r3) {
        const Vec3 d = c - a;
        const float d2 = math::dot(d, d);
        return d2 < r3 * r3 ? 3 : d2 < r2 * r2 ? 2 : d2 < r1 * r1 ? 1 : 0;
    };
    return std::max({lvl(m.navel, 0.045f, 0.028f, 0.017f), lvl(m.nipple_l, 0.04f, 0.026f, 0.011f),
                     lvl(m.nipple_r, 0.04f, 0.026f, 0.011f)});
}

void sculpt_micro(std::vector<Vec3>& pos, const MicroSite& site, const MicroShape& sh) {
    if (!site.ok || site.anchor >= pos.size()) return;
    // One normal for the whole site (from the triangles around the anchor), so the profile is a
    // height field over the site's tangent plane and cannot fold.
    Vec3 n{0, 0, 0};
    for (const auto& t : site.frame_tris)
        n = n + math::cross(pos[t[1]] - pos[t[0]], pos[t[2]] - pos[t[0]]);
    if (math::dot(n, n) < 1e-14f) return;
    n = math::normalize(n);
    Vec3 up = Vec3{0, 1, 0} - n * n.y;
    if (math::dot(up, up) < 1e-6f) return;
    up = math::normalize(up);
    const Vec3 side = math::cross(up, n);
    const Vec3 c = pos[site.anchor];
    const float f = std::clamp(sh.feminine, 0.0f, 1.0f);
    const auto mix = [f](float male, float female) { return male + (female - male) * f; };
    const float k = 0.001f * sh.scale; // millimetres on the mean body to metres on this one
    std::vector<float> h(site.region.size(), 0.0f);
    for (std::size_t i = 0; i < site.region.size(); ++i) {
        const Vec3 d = pos[site.region[i]] - c;
        const float a = math::dot(d, side) / k, b = math::dot(d, up) / k; // mm across, mm up
        if (site.kind == MicroKind::Navel) {
            // Navel 2.3 cm wide and 2.1 cm high on average, about 15 mm deep (deeper with BMI):
            // a horizontal oval with a lower hood on the masculine side, a vertical oval with an
            // upper hood on the feminine side, in a shallow periumbilical dish 5 cm across.
            const float ha = mix(11.5f, 8.0f), hb = mix(8.0f, 11.0f);
            const float e = std::sqrt((a / ha) * (a / ha) + (b / hb) * (b / hb));
            // Each half follows its own side's soft-tissue depth (+x is the left).
            const float soft = sh.softness[pos[site.region[i]].x > c.x ? 0 : 1];
            const float depth = std::clamp(9.0f * sh.navel * (1.0f + 1.5f * std::max(0.0f, soft - 1.0f)), 2.0f, 20.0f);
            // A funnel rather than a crater: the wall steepens towards the bottom and the rim rolls
            // into the dish.
            float z = -depth * (1.0f - smooth((e - 0.15f) / 0.95f));
            z += -1.6f * (1.0f - smooth(e / 2.4f));
            // The hood: a fold over the upper rim (feminine) or the lower rim (masculine) that
            // narrows the opening on that side.
            const float hood_side = f > 0.5f ? 1.0f : -1.0f;
            const float toward = smooth((hood_side * b / hb - 0.3f) / 0.6f);
            const float ring = (e - 0.9f) / 0.3f;
            z += 1.8f * std::exp(-ring * ring) * toward;
            h[i] = z;
        } else {
            // Nipple-areola complex: areola 4.0 cm round on the feminine side, 2.7 x 1.9 cm oval
            // on the masculine side, a low dome; nipple 1.3 cm wide and up to 9 mm tall (feminine),
            // 6.9 mm wide and 2.7 mm tall (masculine), flat-topped.
            const float ra = mix(13.5f, 20.0f) * sh.areola, rb = mix(9.6f, 20.0f) * sh.areola;
            const float e = std::sqrt((a / ra) * (a / ra) + (b / rb) * (b / rb));
            float z = mix(0.5f, 1.4f) * (1.0f - smooth((e - 0.7f) / 0.4f));
            const float rn = mix(3.5f, 6.5f), hn = mix(2.7f, 7.0f) * sh.nipple;
            const float r = std::sqrt(a * a + b * b) / rn;
            z += hn * std::exp(-r * r * r * r);
            h[i] = z;
        }
    }
    for (std::size_t i = 0; i < site.region.size(); ++i)
        pos[site.region[i]] = pos[site.region[i]] + n * (h[i] * k);
}

} // namespace gamut::anatomy::detail
