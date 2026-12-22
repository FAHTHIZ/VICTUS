// SPDX-License-Identifier: Apache-2.0
// MIMIC Human (ADR-0610): Gamut's high-fidelity digital-human base model.
//
// One embedded asset (engine/anatomy/data/mimic_lod1.bin, baked by tools/anatomy/bake_mimic.py)
// holds an 18,439-vertex body derived from Meta's Momentum Human Rig (MHR v1.2.2, Apache-2.0):
// a watertight sculpted surface with mouth cavity, 45 identity components (20 body, 20 head,
// 5 hands), 72 FACS-style facial expressions, and skin weights remapped onto Gamut's 60-joint
// starter layout. The bake reposes MHR into the starter A-pose with elbow, knee and finger hinge
// axes matched to the starter clips, so every starter clip, controller, socket and ragdoll drives
// a MIMIC body unchanged. A regressor places the joints from the surface so the skeleton
// follows identity changes.
//
// The result is an ordinary anatomy::Body (model = Model::Mimic): skin(), pose(), measure(),
// validate(), expressions() and write_glb() all accept it. expressions() returns the same
// ARKit-named list as for the mannequin template, built from MHR's FACS shapes.
//
// Not yet included (tracked in docs/MIMIC_ROADMAP.md): separate eyeballs, teeth, gums, tongue
// and lashes (M3), pose correctives (M6) and LODs (M7). No MHR code runs in Gamut; MHR data is
// read only by the offline bake.
#pragma once
#include "gamut/anatomy/anatomy.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace gamut::anatomy::mimic {

inline constexpr std::size_t kIdentityCount = 45; // body 0..19, head 20..39, hands 40..44
inline constexpr std::size_t kFacsCount = 72;
// Skeletal proportions: MHR's 68 bone-length parameters (spine, neck, shoulder and hip width,
// upper/lower arm and leg, foot, hand scale, and every finger phalanx's length plus the knuckle
// offsets), in MHR order. See proportions() for names and ranges.
inline constexpr std::size_t kProportionCount = 68;

struct Params {
    // Raw identity coefficients (roughly unit variance; -3 .. 3 covers the population).
    std::array<float, kIdentityCount> identity{};
    // Skeletal proportions in MHR units (translation channels in centimetres per unit times
    // MHR's channel weight, hand scale as log2), clamped to proportions()[i].min .. max.
    std::array<float, kProportionCount> proportions{};
    // Standing height in centimetres after identity; 0 keeps the identity's natural height.
    float height_cm{0};

    [[nodiscard]] bool operator==(const Params&) const noexcept = default;
};

struct Info {
    std::uint32_t vertices{0};  // render vertices (split at UV seams)
    std::uint32_t positions{0}; // welded surface points
    std::uint32_t triangles{0};
    float rest_height_m{0};     // the mean identity's standing height
    std::string_view source;    // provenance line for UIs and exported metadata
};
[[nodiscard]] const Info& info();

// Names of the identity components ("body00" ...) and FACS shapes ("jawDrop" ...), in order.
[[nodiscard]] std::span<const std::string_view> identity_names() noexcept;
[[nodiscard]] std::span<const std::string_view> facs_names() noexcept;

// One skeletal proportion control: MHR's name without the "scale_" prefix (e.g. "uparms",
// "r_index2_length"; "l_"/"r_" are the character's left/right) and MHR's validated range.
// min == max == 0 means MHR fixes it (eye scale, hip height/depth, knee knock, ankle height).
struct ProportionInfo {
    std::string_view name;
    float min{0};
    float max{0};
};
[[nodiscard]] std::span<const ProportionInfo> proportions();
// Index into Params::proportions, or -1.
[[nodiscard]] int proportion_index(std::string_view name) noexcept;

// A MIMIC body: standing on Y = 0, facing +Z, character's left = +X, metres.
[[nodiscard]] Body generate(const Params& params = {});

// ---- MetaHuman-style measurement solve -------------------------------------------------
// Pin any subset of tape measurements (anatomy::measure(), centimetres) and solve for the most
// probable body that has them: the minimum-norm identity in MHR's statistical space plus the
// smallest skeletal proportion change (prior sigma = a quarter of MHR's range), by Gauss-Newton.
// Unpinned measurements follow their statistical correlation with the pinned ones, as in
// MetaHuman Creator's Body Params tool. A pinned height is met exactly by uniform scale.
enum class Measure : std::uint8_t {
    Height, Chest, Waist, Hips, Neck, ShoulderWidth, UpperArm, Wrist, Thigh, Calf, Ankle,
    ArmLength, InsideLeg, TorsoLength,
};
inline constexpr std::size_t kMeasureCount = 14;
// Same names and order as Measurements::rows() ("height", "chest", ...).
[[nodiscard]] std::string_view measure_name(Measure m) noexcept;
[[nodiscard]] float measurement(const Measurements& m, Measure which) noexcept;

struct Constraint {
    Measure measure{Measure::Height};
    float target_cm{0};
};

struct SolveOptions {
    int max_iterations{10};
    float tolerance_cm{0.25f};
    // Regularise toward the start parameters instead of the population mean (keeps edits made
    // elsewhere, e.g. raw components, at the cost of MetaHuman's "unpinned follow" behaviour).
    bool anchor_to_start{false};
    // Let the solve change skeletal proportions (bone lengths) as well as the identity.
    bool proportions{true};
};

struct SolveResult {
    Params params;
    Measurements achieved;
    int iterations{0};
    float worst_error_cm{0}; // over the pinned measurements
    bool converged{false};   // every pinned measurement within tolerance_cm
};
// Infeasible pins (outside the space MHR spans) return the closest body with converged = false.
[[nodiscard]] SolveResult solve(std::span<const Constraint> pinned, const Params& start = {}, const SolveOptions& options = {});

// The 72 FACS shapes for this body (sparse position and normal offsets at full weight).
[[nodiscard]] std::vector<Expression> facs(const Body& body);

// How each ARKit name of expression_names() is made from FACS shapes.
struct ArkitTerm {
    std::string_view facs;
    float weight;
};
[[nodiscard]] std::span<const ArkitTerm> arkit_recipe(std::string_view arkit_name) noexcept;

} // namespace gamut::anatomy::mimic
