// SPDX-License-Identifier: Apache-2.0
// Shared helpers of the Studio 2 panels (ADR-0450): the reflected-field editor the Inspector uses,
// so other panels (Environment, World, Audio Mixer) edit components exactly the same way.
#pragma once

#include "victus/assets/database.hpp"
#include "victus/scene/reflect.hpp"
#include "victus/scene/scene.hpp"
#include "widgets.hpp"

namespace victus::editor {

/// Draws the editor widgets for one reflected field (the Inspector's field editor). Returns true
/// when the value changed. Honours kit::begin_props() label-left rows.
bool edit_reflected_field(const scene::FieldInfo& field, void* component, assets::AssetDatabase* db, const scene::Scene* scene);

/// The icon and tint the Hierarchy shows for an entity.
kit::Icon studio_entity_icon(scene::Scene& scene, scene::Entity e, ImVec4& tint);

} // namespace victus::editor
