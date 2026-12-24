// SPDX-License-Identifier: Apache-2.0
// Material Editor preview (audit R5, ADR-1060): the open material on a sphere, cube, plane or
// cylinder under a studio, daylight or night lighting preset, in a private scene and view, like
// the material preview of Unity's Inspector or Unreal's Material Editor viewport. Drag turns the
// camera. It re-renders only when the material is saved (every committed edit) or the shape,
// light or camera changes, so an idle editor costs nothing.
#include "gamut/editor/editor.hpp"
#include "widgets.hpp"

#include "gamut/gameplay/gameplay.hpp"
#include "gamut/runtime/scene_view.hpp"
#include "gamut/ui/ui.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace gamut::editor {

using namespace scene;

namespace {

constexpr std::uint32_t kMaterialPreviewSize = 256;
constexpr const char* kShapeNames[] = {"Sphere", "Cube", "Plane", "Cylinder"};
constexpr const char* kShapePrimitives[] = {"sphere", "cube", "plane", "cylinder"};
constexpr const char* kLightNames[] = {"Studio", "Daylight", "Night"};

} // namespace

struct Editor::MaterialPreview {
    render::GpuContext* gpu{nullptr};
    std::unique_ptr<runtime::SceneView> view;
    rhi::TextureHandle target;
    bool failed{false};
    float yaw{35.0f}, pitch{-25.0f};
    // What the last render showed; any difference re-renders.
    Uuid material;
    std::uint64_t revision{~std::uint64_t{0}};
    MaterialPreviewShape shape{MaterialPreviewShape::Count};
    MaterialPreviewLight light{MaterialPreviewLight::Count};
    float shown_yaw{0}, shown_pitch{0};
    std::uint64_t renders{0};
};

void Editor::MaterialPreviewDeleter::operator()(MaterialPreview* p) const noexcept {
    if (!p) return;
    if (p->target && p->gpu) p->gpu->device().destroy(p->target);
    delete p;
}

void Editor::set_material_preview(MaterialPreviewShape shape, MaterialPreviewLight light) {
    shape = shape < MaterialPreviewShape::Count ? shape : MaterialPreviewShape::Sphere;
    light = light < MaterialPreviewLight::Count ? light : MaterialPreviewLight::Studio;
    if (shape == material_preview_shape_ && light == material_preview_light_) return;
    material_preview_shape_ = shape;
    material_preview_light_ = light;
    save_preferences();
}

void Editor::orbit_material_preview(float yaw_degrees, float pitch_degrees) {
    if (!material_preview_) {
        material_preview_.reset(new MaterialPreview());
        material_preview_->gpu = &gpu_;
    }
    MaterialPreview& pv = *material_preview_;
    pv.yaw = std::fmod(pv.yaw + yaw_degrees, 360.0f);
    pv.pitch = std::clamp(pv.pitch + pitch_degrees, -80.0f, 80.0f);
}

std::uint64_t Editor::material_preview_renders() const noexcept { return material_preview_ ? material_preview_->renders : 0; }

rhi::TextureHandle Editor::material_preview_texture() const noexcept {
    return material_preview_ && material_preview_->renders > 0 ? material_preview_->target : rhi::TextureHandle{};
}

Status Editor::render_material_preview(rhi::CommandBuffer& cmd) {
    if (!show_material_editor_ || !cache_ || !db_ || material_editing_.is_nil()) return {};
    const assets::AssetRecord* rec = db_->find(material_editing_);
    if (!rec || rec->kind != assets::AssetKind::Material) return {};
    if (!material_preview_) {
        material_preview_.reset(new MaterialPreview());
        material_preview_->gpu = &gpu_;
    }
    MaterialPreview& pv = *material_preview_;
    if (pv.failed) return {};
    if (pv.material == material_editing_ && pv.revision == material_revision_ && pv.shape == material_preview_shape_ &&
        pv.light == material_preview_light_ && pv.shown_yaw == pv.yaw && pv.shown_pitch == pv.pitch)
        return {};
    GAMUT_PROFILE_SCOPE("editor.material_preview");
    if (!pv.view) {
        auto v = runtime::SceneView::create(gpu_, rhi::Format::RGBA8_UNORM);
        if (!v) {
            pv.failed = true;
            notify("material preview unavailable: " + v.error().message, true);
            return {};
        }
        pv.view = std::move(v).value();
        // One-shot renders: nothing temporal (TAA, eye adaptation) that needs frames to settle.
        render::RenderSettings rs = render::RenderSettings::preset(render::QualityTier::Medium);
        rs.taa = false;
        rs.auto_exposure = false;
        rs.ssao = false;
        rs.contact_shadows = false;
        rs.bloom = false;
        rs.fxaa = true;
        rs.shadow_cascades = 1;
        rs.shadow_resolution = 1024;
        pv.view->renderer().set_settings(rs);
    }
    if (!pv.target) {
        rhi::TextureDesc d;
        d.name = "material_preview";
        d.format = rhi::Format::RGBA8_UNORM;
        d.width = kMaterialPreviewSize;
        d.height = kMaterialPreviewSize;
        d.usage = rhi::TextureUsageSampled | rhi::TextureUsageColorTarget;
        auto t = gpu_.device().create_texture(d);
        if (!t) {
            pv.failed = true;
            notify("material preview unavailable: " + t.error().message, true);
            return {};
        }
        pv.target = *t;
    }
    pv.material = material_editing_;
    pv.revision = material_revision_;
    pv.shape = material_preview_shape_;
    pv.light = material_preview_light_;
    pv.shown_yaw = pv.yaw;
    pv.shown_pitch = pv.pitch;

    // A fresh scene each render: a handful of entities, cheaper than keeping one in sync.
    Scene s;
    const Entity obj = s.create("Material Preview");
    auto& mr = s.world().add<MeshRendererComponent>(obj);
    mr.primitive = kShapePrimitives[static_cast<int>(pv.shape)];
    mr.material_asset = material_editing_;
    if (pv.shape == MaterialPreviewShape::Plane) { // the 1 m floor card stood up towards the camera (+Z)
        math::Quat q = math::Quat::euler(math::radians(60.0f), 0.0f, 0.0f);
        if (q.rotate({0, 1, 0}).z < 0.0f) q = math::Quat::euler(math::radians(-60.0f), 0.0f, 0.0f);
        s.world().get<Transform>(obj)->rotation = q;
    }
    const Entity sun = s.create("Preview Light");
    auto& l = s.world().add<LightComponent>(sun);
    l.type = LightComponent::Type::Directional;
    l.shadows = false;
    auto& env = s.world().add<gameplay::EnvironmentComponent>(s.create("Preview Environment"));
    env.bloom_intensity = 0.0f;
    env.vignette = 0.0f;
    env.ao_intensity = 0.0f;
    env.auto_exposure = false;
    switch (pv.light) {
    case MaterialPreviewLight::Daylight: // high warm sun under a blue sky
        s.world().get<Transform>(sun)->rotation = math::Quat::euler(math::radians(-60.0f), math::radians(-30.0f), 0.0f);
        l.color = {1.0f, 0.95f, 0.85f, 1};
        l.intensity = 4.0f;
        env.sky_zenith = {0.25f, 0.45f, 0.85f, 1};
        env.sky_horizon = {0.65f, 0.75f, 0.9f, 1};
        env.ground = {0.3f, 0.27f, 0.22f, 1};
        env.ambient_intensity = 1.0f;
        break;
    case MaterialPreviewLight::Night: // low cool rim light, dark surroundings: shows emission
        s.world().get<Transform>(sun)->rotation = math::Quat::euler(math::radians(-15.0f), math::radians(150.0f), 0.0f);
        l.color = {0.55f, 0.65f, 1.0f, 1};
        l.intensity = 1.2f;
        env.sky_zenith = {0.01f, 0.012f, 0.03f, 1};
        env.sky_horizon = {0.03f, 0.035f, 0.06f, 1};
        env.ground = {0.01f, 0.01f, 0.012f, 1};
        env.ambient_intensity = 0.25f;
        break;
    default: // Studio: the neutral look of asset thumbnails
        s.world().get<Transform>(sun)->rotation = math::Quat::euler(math::radians(-50.0f), math::radians(35.0f), 0.0f);
        l.color = {1.0f, 0.97f, 0.92f, 1};
        l.intensity = 3.0f;
        env.sky_zenith = {0.32f, 0.34f, 0.38f, 1};
        env.sky_horizon = {0.5f, 0.52f, 0.56f, 1};
        env.ground = {0.16f, 0.16f, 0.17f, 1};
        env.ambient_intensity = 0.8f;
        break;
    }
    s.update_transforms();

    // Orbit camera round the unit shape at the origin.
    const float yaw = math::radians(pv.yaw), pitch = math::radians(pv.pitch);
    const math::Vec3 back{std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const float dist = 2.6f;
    render::Camera3D cam = render::Camera3D::look_at(back * dist, {0, 0, 0});
    cam.fov_y = math::radians(35.0f);
    cam.z_near = 0.05f;
    cam.z_far = 20.0f;
    runtime::SceneViewOptions opt;
    opt.draw_ui = false;
    opt.mode = runtime::ViewMode::ThreeD;
    opt.camera_3d = &cam;
    opt.settings.fallback_camera = cam;
    pv.view->renderer().reset_adaptation();
    pv.view->renderer().reset_history();
    // Reflection probe captures in the cache belong to the edited scene; leave them alone.
    const bool was_capturing = cache_->capturing_probes();
    cache_->set_capturing_probes(true);
    auto stats = pv.view->render(cmd, s, *cache_, pv.target, kMaterialPreviewSize, kMaterialPreviewSize, opt);
    cache_->set_capturing_probes(was_capturing);
    if (!stats) {
        pv.failed = true;
        notify("material preview failed: " + stats.error().message, true);
        return {};
    }
    ++pv.renders;
    return {};
}

void Editor::draw_material_preview() {
    const float avail = ImGui::GetContentRegionAvail().x;
    const float w = std::min(avail, 220.0f);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - w) * 0.5f);
    const rhi::TextureHandle tex = material_preview_texture();
    if (tex) {
        ImGui::Image(ImTextureRef(ui::UiContext::texture_id(tex)), ImVec2(w, w));
    } else {
        ImGui::Dummy(ImVec2(w, w));
        ImGui::GetWindowDrawList()->AddText(ImGui::GetItemRectMin(), ImGui::GetColorU32(ImGuiCol_TextDisabled),
                                            material_preview_ && material_preview_->failed ? "Preview unavailable" : "Rendering...");
    }
    if (ImGui::IsItemHovered()) {
        const ImGuiIO& io = ImGui::GetIO();
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f) && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0))
            orbit_material_preview(-io.MouseDelta.x * 0.5f, -io.MouseDelta.y * 0.4f);
        ImGui::SetTooltip("Drag to turn the preview");
    }
    int shape = static_cast<int>(material_preview_shape_);
    int light = static_cast<int>(material_preview_light_);
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    ImGui::SetNextItemWidth(half);
    bool ch = ImGui::Combo("##preview_shape", &shape, kShapeNames, IM_ARRAYSIZE(kShapeNames));
    ImGui::SetItemTooltip("Shape the material is shown on");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(half);
    ch |= ImGui::Combo("##preview_light", &light, kLightNames, IM_ARRAYSIZE(kLightNames));
    ImGui::SetItemTooltip("Lighting of the preview: Night shows emission and rim reflections");
    if (ch) set_material_preview(static_cast<MaterialPreviewShape>(shape), static_cast<MaterialPreviewLight>(light));
}

} // namespace gamut::editor
