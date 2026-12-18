// SPDX-License-Identifier: Apache-2.0
// Ready-made particle effects (ADR-0348): one call builds a tuned, layered effect (flames +
// smoke + embers + light, explosions, weather, magic) from plain components, so beginners get a
// production-looking effect from the Create menu or a script and can then edit every setting.
#pragma once

#include "victus/core/result.hpp"
#include "victus/scene/scene.hpp"

#include <span>
#include <string_view>

namespace victus::particles {

struct EffectPreset {
    std::string_view id;          // stable key: "fire", "explosion", ...
    std::string_view name;        // entity / menu name
    std::string_view category;    // Fire, Smoke, Weather, Magic, Ambient, Impact
    std::string_view description; // one-line tooltip
    bool one_shot{false};         // plays once (explosion, impact); others loop
};

// Every preset, in menu order.
[[nodiscard]] std::span<const EffectPreset> effect_presets() noexcept;
[[nodiscard]] const EffectPreset* find_effect_preset(std::string_view id) noexcept;

// Creates the effect named `id` under `parent` at local `position`: a root entity named after
// the preset plus child emitters, force fields and lights. One-shot effects play immediately.
// NotFound for an unknown id.
[[nodiscard]] Result<scene::Entity> create_effect(scene::Scene& scene, std::string_view id, scene::Entity parent = scene::kNullEntity,
                                                  math::Vec3 position = {});

// Seconds until every particle of a one-shot effect under `root` has died (the longest
// start_delay + duration + lifetime of its non-looping emitters); 0 when any emitter loops.
[[nodiscard]] float effect_duration(scene::Scene& scene, scene::Entity root);

} // namespace victus::particles
