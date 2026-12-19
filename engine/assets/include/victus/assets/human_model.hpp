// SPDX-License-Identifier: Apache-2.0
// MIMIC generated humans as cooked models (ADR-0425): a HumanSpec (MakeHuman sliders or a .mhm
// file) becomes a skinned VICTUS Humanoid with eyes, sockets and materials, ready for the scene,
// the character controller and glTF export.
#pragma once
#include "victus/assets/cooked.hpp"
#include "victus/core/fs.hpp"
#include "victus/core/result.hpp"
#include "victus/human/human.hpp"

#include <string>

namespace victus::assets {

struct HumanModelOptions {
    std::string name{"Human"};
    // Metres from soles to the top of the head; 0 keeps the size MakeHuman's sliders give.
    float height{0.0f};
    bool eyes{true};       // fit MakeHuman's CC0 high-poly eye proxy
    bool face_units{true}; // the 52 ARKit blend shapes of Faceunits 01 on the body (ADR-0427)
    // Clips to share, matched by joint name: the starter characters use the same skeleton, so
    // their clip library plays on a generated human. Hips translation is scaled by hip height and
    // face clips' blend-shape weights are mapped onto the face units by ARKit name.
    const CookedModel* clips_from{nullptr};
};

// Builds the model from the MakeHuman assets in `makehuman_dir` (the vendored
// third_party/makehuman layout: base.obj, targets/, modeling_modifiers.json, default.mhskel,
// default_weights.mhw, high-poly.obj, high-poly.mhclo and faceunits/; each may be gzip-compressed).
[[nodiscard]] Result<CookedModel> build_human_model(const human::HumanSpec& spec, const fs::Path& makehuman_dir,
                                                    const HumanModelOptions& options = {});

// Linear base colour of the skin for an ethnicity mix (MakeHuman's litsphere tones, averaged).
[[nodiscard]] math::Color human_skin_color(const human::Phenotype& phenotype) noexcept;

} // namespace victus::assets
