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

struct Params {
    // Raw identity coefficients (roughly unit variance; -3 .. 3 covers the population).
    std::array<float, kIdentityCount> identity{};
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

// A MIMIC body: standing on Y = 0, facing +Z, character's left = +X, metres.
[[nodiscard]] Body generate(const Params& params = {});

// The 72 FACS shapes for this body (sparse position and normal offsets at full weight).
[[nodiscard]] std::vector<Expression> facs(const Body& body);

// How each ARKit name of expression_names() is made from FACS shapes.
struct ArkitTerm {
    std::string_view facs;
    float weight;
};
[[nodiscard]] std::span<const ArkitTerm> arkit_recipe(std::string_view arkit_name) noexcept;

} // namespace gamut::anatomy::mimic
