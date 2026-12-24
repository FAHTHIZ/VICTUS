// SPDX-License-Identifier: Apache-2.0
// Shared between ik.cpp and foot_placement.cpp; not installed.
#pragma once
#include "gamut/core/math.hpp"
#include "gamut/scene/scene.hpp"

#include <vector>

namespace gamut::animation::detail {

// Runtime (not serialized): the joint list and the pose IK last read and wrote, so procedural
// chains that nothing re-animates solve from their own pose instead of IK's previous output.
struct IkRuntime {
    std::vector<scene::Entity> joints;
    std::vector<math::Quat> input, output;
};

// FullBodyIK runtime (ADR-0975): the pelvis position and spine rotations it read and wrote.
struct BodyIkRuntime {
    bool has_written{false};
    math::Vec3 pelvis_input, pelvis_written;
    std::vector<scene::Entity> spine;
    std::vector<math::Quat> spine_input, spine_written;
};
// Undoes last frame's FullBodyIK motion on joints still holding it. apply_ik calls it first; the
// animation system calls it before foot placement, which moves the same pelvis.
void restore_body_ik(scene::Scene& scene);

// Puts back the pose IK read last frame on joints still holding IK's output (nothing re-animated
// them), so code running before apply_ik sees the animated pose, as apply_ik itself will.
void restore_ik_input(scene::Scene& scene, scene::Entity end);
// Records `local` as IK's output for `joint` of the chain ending at `end` (a post-IK adjustment
// such as a foot tilt), so the next frame's restore still recognises it as IK-written.
void set_ik_output_rotation(scene::Scene& scene, scene::Entity end, scene::Entity joint, math::Quat local);

} // namespace gamut::animation::detail
