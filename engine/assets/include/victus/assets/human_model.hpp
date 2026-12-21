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
#include <string_view>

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

// Where the MakeHuman CC0 data lives (ADR-0431): `env` (VICTUS_MAKEHUMAN_DIR) when set, else the
// release layout beside the executable (`<exe_dir>/../data/makehuman`), else `source_dir` (the
// vendored third_party/makehuman of the source tree the build came from). The first candidate
// holding base.obj(.gz) wins; empty when none does.
[[nodiscard]] fs::Path find_makehuman_dir(const fs::Path& exe_dir, std::string_view env, const fs::Path& source_dir);
// find_makehuman_dir for this process (environment, executable folder, build's source tree).
[[nodiscard]] fs::Path default_makehuman_dir();

// A MakeHuman / MPFB2 `.mhm` character file as a model asset (ADR-0431): the asset database cooks
// `.mhm` files in a project through this, so a saved character becomes a rigged, skinned Humanoid
// with eyes and ARKit face shapes that can be placed like any model. The model is named after the
// file and keeps the size MakeHuman's sliders give. Clips are not shared at import: point an
// Animator's clip source at a starter character to animate it.
[[nodiscard]] Result<CookedModel> import_mhm(const fs::Path& mhm, const fs::Path& makehuman_dir);

// Linear base colour of the skin for an ethnicity mix (MakeHuman's litsphere tones, averaged).
[[nodiscard]] math::Color human_skin_color(const human::Phenotype& phenotype) noexcept;
// The ancestry tone with the spec's spectral complexion applied (ADR-0584); the skin material's base colour.
[[nodiscard]] math::Color human_skin_color(const human::HumanSpec& spec) noexcept;

} // namespace victus::assets
