// SPDX-License-Identifier: Apache-2.0
// Face channels: one place where the layers that write blend shape weights after the Animator
// (Expression, Eyes, LipSync) meet, with deterministic composition (ADR-0363).
//
// Each frame the first layer to touch a weight resolves the Animator's value: the weight as the
// Animator left it, or, when nothing rewrote it since the layers' output last frame, the base
// recorded then. Layers then compose in a fixed order on top (Expression adds, Eyes replaces the
// animated blink, LipSync blends the mouth), so nothing compounds frame to frame. A weight no
// layer touches this frame goes back to its base. Expression also leaves a "keep" value on mouth
// weights: the share of its shape LipSync keeps while speaking (a smile through a sentence).
#pragma once
#include "victus/animation/animation.hpp"
#include "victus/ecs/world.hpp"

#include <cstdint>
#include <vector>

namespace victus::animation {

// On the entity holding MorphWeightsComponent; runtime only.
struct FaceChannelsState {
    std::vector<float> base, out, keep;
    std::vector<std::uint32_t> stamp; // face frame of the last touch (0 = never)
};

struct FaceChannel {
    float* weight{nullptr}; // the weight to compose on (already the value of earlier layers)
    float base{0};          // the Animator's value this frame
    float* keep{nullptr};   // mouth share kept under speech (written by Expression)
    explicit operator bool() const noexcept { return weight != nullptr; }
};

// A new face frame (AnimationSystem::update).
std::uint32_t begin_face_frame() noexcept;
// Weight `index` of `holder` for this frame; empty without MorphWeightsComponent or the state.
FaceChannel face_channel(ecs::World& world, scene::Entity holder, std::uint32_t index, std::uint32_t frame);
// After every layer: records outputs, returns untouched weights to their base.
void finish_face_channels(ecs::World& world, std::uint32_t frame);
// Adds FaceChannelsState where missing (structural; call before iterating).
void ensure_face_channels(ecs::World& world, scene::Entity holder);

} // namespace victus::animation
