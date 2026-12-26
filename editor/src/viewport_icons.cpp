// SPDX-License-Identifier: Apache-2.0
// Viewport icons (ADR-1146, ADR-1209): lights, cameras, sound sources, particle emitters,
// reflection probes, and triggers, decals, fog volumes and splines without a mesh have nothing
// to see or click in the 3D edit viewport, so each gets a screen-space icon (as in Unreal, Unity
// and O3DE) that shrinks with distance and selects its entity on click.
#include "gamut/editor/editor.hpp"
#include "widgets.hpp"

#include "gamut/audio/audio.hpp"
#include "gamut/gameplay/gameplay.hpp"
#include "gamut/gameplay/spline.hpp"
#include "gamut/particles/particles.hpp"
#include "gamut/script/behaviours.hpp"
#include "gamut/runtime/scene_view.hpp"
#include "gamut/ui/style.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace gamut::editor {

using namespace scene;
namespace tk = ui::tokens;

namespace {

constexpr float kIconMax = 26.0f; // pixels up close
constexpr float kIconMin = 14.0f; // pixels far away
constexpr float kFullSizeDistance = 8.0f; // metres at which an icon starts to shrink
constexpr float kMaxDistance = 400.0f;    // farther icons are not drawn

kit::Icon glyph(Editor::ViewportIconKind k) {
    switch (k) {
    case Editor::ViewportIconKind::Light: return kit::Icon::Light;
    case Editor::ViewportIconKind::Camera: return kit::Icon::Camera;
    case Editor::ViewportIconKind::Audio: return kit::Icon::Audio;
    case Editor::ViewportIconKind::Particles: return kit::Icon::Particles;
    case Editor::ViewportIconKind::ReflectionProbe: return kit::Icon::Globe;
    case Editor::ViewportIconKind::Trigger: return kit::Icon::Focus;
    case Editor::ViewportIconKind::Decal: return kit::Icon::Texture;
    case Editor::ViewportIconKind::FogVolume: return kit::Icon::Fog;
    case Editor::ViewportIconKind::Spline: return kit::Icon::Graph;
    }
    return kit::Icon::Entity;
}

ImVec4 tint(Editor::ViewportIconKind k) {
    switch (k) {
    case Editor::ViewportIconKind::Light: return tk::kWarning; // as in the Hierarchy
    case Editor::ViewportIconKind::Camera: return tk::kInfo;
    case Editor::ViewportIconKind::Trigger: return tk::kSuccess;
    default: return tk::kText;
    }
}

} // namespace

std::vector<Editor::ViewportIcon> Editor::viewport_icons(math::Vec2 size) {
    std::vector<ViewportIcon> out;
    if (!show_icons_ || play_state_ != PlayState::Editing || size.x <= 0 || size.y <= 0) return out;
    Scene& s = active_scene();
    if (runtime::scene_view_mode(s) == runtime::ViewMode::TwoD) return out;
    const render::Camera3D cam = camera_.camera3d();
    const gizmo::View view(cam.projection(size.x / size.y) * cam.view, size);
    auto& w = s.world();
    w.each<WorldTransform>([&](Entity e, const WorldTransform& wt) {
        ViewportIconKind kind{};
        if (w.has<LightComponent>(e)) kind = ViewportIconKind::Light;
        else if (w.has<CameraComponent>(e)) kind = ViewportIconKind::Camera;
        else if (w.has<audio::AudioSourceComponent>(e)) kind = ViewportIconKind::Audio;
        else if (w.has<particles::ParticleEmitterComponent>(e)) kind = ViewportIconKind::Particles;
        else if (w.has<gameplay::ReflectionProbeComponent>(e)) kind = ViewportIconKind::ReflectionProbe;
        else if (w.has<MeshRendererComponent>(e) || w.has<SpriteComponent>(e)) return; // clickable already
        else if (w.has<script::TriggerComponent>(e)) kind = ViewportIconKind::Trigger;
        else if (w.has<gameplay::DecalComponent>(e)) kind = ViewportIconKind::Decal;
        else if (w.has<gameplay::FogVolumeComponent>(e)) kind = ViewportIconKind::FogVolume;
        else if (w.has<gameplay::SplineComponent>(e)) kind = ViewportIconKind::Spline;
        else return;
        if (is_editor_hidden(e)) return;
        const math::Vec3 p = wt.matrix.transform_point({});
        const float dist = cam.ortho_height > 0.0f ? kFullSizeDistance : math::length(p - cam.position);
        if (dist > kMaxDistance || dist < cam.z_near) return;
        const auto px = view.project(p);
        if (!px || px->x < -kIconMax || px->y < -kIconMax || px->x > size.x + kIconMax || px->y > size.y + kIconMax) return;
        const Uuid id = s.uuid(e);
        if (id.is_nil()) return;
        const float scale = std::clamp(kFullSizeDistance / std::max(dist, 1e-3f), 0.0f, 1.0f);
        out.push_back({id, kind, *px, kIconMin + (kIconMax - kIconMin) * scale, dist});
    });
    std::ranges::sort(out, [](const ViewportIcon& a, const ViewportIcon& b) { return a.distance > b.distance; });
    return out;
}

Entity Editor::pick_viewport_icon(math::Vec2 pixel, math::Vec2 size) {
    const auto icons = viewport_icons(size);
    // Nearest first: the last icons are drawn on top.
    for (auto it = icons.rbegin(); it != icons.rend(); ++it) {
        const float h = it->size * 0.5f;
        if (std::abs(pixel.x - it->pixel.x) > h || std::abs(pixel.y - it->pixel.y) > h) continue;
        const Entity e = active_scene().find(it->entity);
        if (!e.is_null() && !is_editor_unpickable(e)) return e;
    }
    return kNullEntity;
}

void Editor::draw_viewport_icons(math::Vec2 origin, math::Vec2 size) {
    const auto icons = viewport_icons(size);
    if (icons.empty()) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(ImVec2(origin.x, origin.y), ImVec2(origin.x + size.x, origin.y + size.y), true);
    for (const ViewportIcon& ic : icons) {
        const bool selected = std::ranges::find(selection_, ic.entity) != selection_.end();
        const ImVec2 c(origin.x + ic.pixel.x, origin.y + ic.pixel.y);
        const float r = ic.size * 0.5f;
        dl->AddCircleFilled(c, r, ImGui::GetColorU32(ui::with_alpha(tk::kSurfaceBase, 0.72f)));
        dl->AddCircle(c, r, ImGui::GetColorU32(selected ? tk::kAccent : ui::with_alpha(tk::kBorderField, 0.9f)), 0, selected ? 2.0f : 1.0f);
        const float g = ic.size * 0.62f;
        kit::draw_icon(dl, glyph(ic.kind), ImVec2(c.x - g * 0.5f, c.y - g * 0.5f), g,
                       ImGui::GetColorU32(selected ? tk::kAccent : tint(ic.kind)));
    }
    dl->PopClipRect();
}

} // namespace gamut::editor
