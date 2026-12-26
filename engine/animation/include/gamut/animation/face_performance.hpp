// SPDX-License-Identifier: Apache-2.0
// Face performance: captured face weights played on a character (ADR-1165).
//
// Put a `FacePerformance` component on a character root (the Animator entity) and feed it named
// blend shape weights each time a frame arrives, from a live phone (the Live Link Face receiver,
// ADR-1162), a recorded take or any other tracker:
//
//     set_face_performance(scene, character, names, weights);
//
// Names are ARKit's lowerCamel names ("eyeBlinkLeft", "jawOpen", ...). Each answers to the mesh's
// target of that name, its capitalised form and, for the Left/Right shapes, the `_L`/`_R` forms
// ("eyeBlink_L"), so the same feed drives MIMIC, the mannequins and ARKit-named imports. The
// layer runs after Expression and Eyes and before LipSync on the shared face channels (ADR-0363):
// it blends each weight it drives towards the performance by `weight`, so a full-weight
// performance owns the face (blinks included) while lip sync can still take the mouth of a
// speaking character. When frames stop for `hold` seconds (tracking lost, phone gone) the face
// eases back to its animated pose over a tenth of a second, and back again when they resume.
#pragma once
#include "gamut/scene/scene.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gamut::animation {

class AnimationSystem;

struct FacePerformanceComponent {
    bool enabled{true};
    float weight{1.0f}; // blend over the animated face, 0..1
    float hold{0.5f};   // seconds a frame is kept before the face eases back (0 = forever)
    bool mouth{true};   // drive mouth, jaw, cheek-puff and tongue shapes (off: leave them to animation and lip sync)
};

struct FacePerformanceStats {
    std::uint32_t characters{0}; // performances applied this update
    std::uint32_t weights{0};    // blend shape weights written
};

struct FacePerformanceStatus {
    bool active{false};       // has a component and a frame younger than `hold`
    float age{0};             // seconds since the last frame (0 before any)
    std::uint64_t frames{0};  // frames received
    std::uint32_t meshes{0};  // face meshes driven
    std::uint32_t targets{0}; // blend shapes driven over all meshes
    float fade{0};            // 0..1 how far the face is into the performance
};

void register_face_performance_components();

// Hands the character a new frame. `names` and `weights` pair up (extra entries of the longer
// span are ignored); non-finite weights count as 0 and all are clamped to 0..1. Adds the
// component when missing. False for a dead entity.
bool set_face_performance(scene::Scene& scene, scene::Entity character, std::span<const std::string_view> names,
                          std::span<const float> weights);
[[nodiscard]] FacePerformanceStatus face_performance_status(scene::Scene& scene, scene::Entity character);

// The mesh target names one performance name answers to, best first (for tools and tests).
[[nodiscard]] std::vector<std::string> face_performance_targets(std::string_view name);

// Called by AnimationSystem::update after Eyes, before LipSync.
FacePerformanceStats apply_face_performance(scene::Scene& scene, AnimationSystem& sys, float dt, std::uint32_t frame);

} // namespace gamut::animation
