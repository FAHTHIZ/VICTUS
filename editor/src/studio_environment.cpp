// SPDX-License-Identifier: Apache-2.0
// Environment panel (ADR-0454): sky, light, camera look, fog, clouds and weather for the open
// scene in one place, with one-click looks (presets), the render quality tier, Bake Lighting and
// the scene's lighting volumes. Every value is the scene's Environment component, so the panel
// and the Inspector always agree and scenes stay compatible.
#include "victus/editor/editor.hpp"
#include "widgets.hpp"

#include "victus/gameplay/gameplay.hpp"

#include <imgui.h>

#include <algorithm>
#include <format>
#include <string>
#include <string_view>

namespace victus::editor {

using namespace scene;
using Env = gameplay::EnvironmentComponent;

namespace {

struct Look {
    const char* name;
    const char* caption;
    kit::Icon icon;
    void (*apply)(Env&);
};

void base(Env& e) {
    e.fog = Env::Fog::None;
    e.clouds = false;
    e.precipitation = Env::Precipitation::None;
    e.wetness = 0;
    e.puddles = 0;
    e.coverage_amount = 0;
    e.volumetric_fog = false;
    e.exposure_compensation = 0;
    e.saturation = 1;
    e.contrast = 1;
    e.white_balance = 6500;
}

constexpr Look kLooks[] = {
    {"Clear Day", "Blue sky, crisp light", kit::Icon::Globe,
     [](Env& e) {
         base(e);
         e.physical_sky = true;
         e.sky_zenith = {0.18f, 0.36f, 0.75f, 1};
         e.sky_horizon = {0.62f, 0.72f, 0.85f, 1};
         e.ambient_intensity = 0.6f;
         e.clouds = true;
         e.cloud_coverage = 0.3f;
     }},
    {"Golden Hour", "Warm low sun", kit::Icon::Light,
     [](Env& e) {
         base(e);
         e.physical_sky = true;
         e.sky_zenith = {0.30f, 0.38f, 0.62f, 1};
         e.sky_horizon = {0.98f, 0.62f, 0.36f, 1};
         e.ambient_intensity = 0.45f;
         e.white_balance = 5200;
         e.saturation = 1.1f;
         e.fog = Env::Fog::Exponential;
         e.fog_color = {0.95f, 0.70f, 0.50f, 1};
         e.fog_density = 0.002f;
     }},
    {"Overcast", "Soft grey light", kit::Icon::Globe,
     [](Env& e) {
         base(e);
         e.sky_zenith = {0.55f, 0.58f, 0.62f, 1};
         e.sky_horizon = {0.72f, 0.74f, 0.76f, 1};
         e.ambient_intensity = 0.9f;
         e.clouds = true;
         e.cloud_coverage = 0.9f;
         e.saturation = 0.9f;
     }},
    {"Night", "Moonlit, dark blue", kit::Icon::Camera,
     [](Env& e) {
         base(e);
         e.physical_sky = false;
         e.sky_zenith = {0.01f, 0.015f, 0.04f, 1};
         e.sky_horizon = {0.04f, 0.06f, 0.12f, 1};
         e.ground = {0.02f, 0.02f, 0.02f, 1};
         e.ambient_intensity = 0.15f;
         e.white_balance = 7800;
         e.exposure_compensation = 0.5f;
     }},
    {"Foggy", "Thick volumetric fog", kit::Icon::Globe,
     [](Env& e) {
         base(e);
         e.ambient_intensity = 0.7f;
         e.fog = Env::Fog::ExponentialSquared;
         e.fog_color = {0.70f, 0.74f, 0.78f, 1};
         e.fog_density = 0.02f;
         e.volumetric_fog = true;
         e.volumetric_density = 0.04f;
     }},
    {"Rain", "Wet streets and puddles", kit::Icon::Globe,
     [](Env& e) {
         base(e);
         e.sky_zenith = {0.32f, 0.35f, 0.40f, 1};
         e.sky_horizon = {0.50f, 0.53f, 0.58f, 1};
         e.clouds = true;
         e.cloud_coverage = 0.95f;
         e.precipitation = Env::Precipitation::Rain;
         e.wetness = 0.9f;
         e.puddles = 0.5f;
         e.fog = Env::Fog::Exponential;
         e.fog_density = 0.006f;
     }},
    {"Snow", "Falling snow, white ground", kit::Icon::Globe,
     [](Env& e) {
         base(e);
         e.sky_zenith = {0.60f, 0.66f, 0.74f, 1};
         e.sky_horizon = {0.85f, 0.88f, 0.92f, 1};
         e.ambient_intensity = 0.85f;
         e.clouds = true;
         e.cloud_coverage = 0.8f;
         e.precipitation = Env::Precipitation::Snow;
         e.coverage_amount = 0.8f;
         e.white_balance = 7000;
     }},
    {"Neutral Studio", "Flat grey, for checking models", kit::Icon::Cube,
     [](Env& e) {
         base(e);
         e.physical_sky = false;
         e.clouds = false;
         e.sky_zenith = {0.42f, 0.42f, 0.44f, 1};
         e.sky_horizon = {0.50f, 0.50f, 0.52f, 1};
         e.ground = {0.30f, 0.30f, 0.30f, 1};
         e.ambient_intensity = 1.0f;
         e.vignette = 0;
     }},
};

bool starts(std::string_view f, std::string_view p) { return f.substr(0, p.size()) == p; }

struct Section {
    const char* title;
    const char* hint;
    kit::Icon icon;
    bool guided; // shown in the Guided experience
    bool open;
    bool (*keep)(std::string_view);
};

constexpr Section kSections[] = {
    {"Sky & Ambient Light", "Sky colours, image-based lighting and the physical atmosphere", kit::Icon::Globe, true, true,
     [](std::string_view f) {
         return starts(f, "sky") || f == "ground" || f == "ambient_intensity" || f == "draw_sky" || f == "clear_color" || starts(f, "environment") ||
                f == "physical_sky" || starts(f, "atmosphere");
     }},
    {"Camera & Colour", "Exposure, tone mapping and colour grading", kit::Icon::Camera, true, false,
     [](std::string_view f) {
         return f == "tonemapper" || starts(f, "exposure") || starts(f, "auto_exposure") || f == "saturation" || f == "contrast" ||
                starts(f, "white_balance");
     }},
    {"Lens Effects", "Bloom, vignette, grain and lens imperfections", kit::Icon::Camera, false, false,
     [](std::string_view f) {
         return starts(f, "bloom") || f == "vignette" || f == "lens_distortion" || f == "chromatic_aberration" || f == "film_grain";
     }},
    {"Shadows & Occlusion", "Shadow distance, ambient occlusion and contact shadows", kit::Icon::Light, false, false,
     [](std::string_view f) { return starts(f, "ao_") || starts(f, "contact_shadow") || f == "shadow_distance"; }},
    {"Fog", "Distance fog and lit volumetric fog", kit::Icon::Globe, true, false,
     [](std::string_view f) { return starts(f, "fog") || starts(f, "volumetric"); }},
    {"Clouds", "Ray-marched cloud layer and its shadows", kit::Icon::Globe, false, false,
     [](std::string_view f) { return starts(f, "cloud"); }},
    {"Weather", "Rain, snow, wet surfaces, puddles and snow cover", kit::Icon::Globe, true, false,
     [](std::string_view f) {
         return starts(f, "precipitation") || f == "wetness" || starts(f, "puddle") || starts(f, "coverage");
     }},
};

} // namespace

void Editor::draw_environment_panel() {
    if (!show_environment_) return;
    ImGui::SetNextWindowSize(ImVec2(380, 640), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title(Panel::Environment), &show_environment_)) {
        ImGui::End();
        return;
    }
    namespace tk = ui::tokens;
    Scene& s = active_scene();
    ecs::World& w = s.world();
    const bool editing = play_state_ == PlayState::Editing;

    Entity env_e;
    w.each<Env>([&](Entity e, const Env&) {
        if (env_e.is_null()) env_e = e;
    });

    // Render quality applies to the whole Studio and is saved with the project settings.
    kit::section_label("Quality");
    int q = static_cast<int>(quality());
    static constexpr const char* kTiers[] = {"Low", "Medium", "High", "Ultra"};
    if (kit::segmented("##env_quality", &q, kTiers, 4)) {
        if (auto st = set_quality(static_cast<render::QualityTier>(q)); !st.ok()) notify("Quality: " + st.error().message, true);
    }
    kit::tooltip("Low suits older laptops and phones; Ultra turns on every effect at full resolution");

    if (env_e.is_null()) {
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(tk::kTextMuted, "This scene uses the default sky. Add an Environment to choose the sky, light, fog and weather.");
        ImGui::PopTextWrapPos();
        ImGui::BeginDisabled(!editing);
        if (kit::icon_text_button("Add Environment", kit::Icon::Plus, true)) {
            const Entity e = create_entity(Primitive::Empty);
            if (!e.is_null()) {
                if (auto* n = w.get<Name>(e)) n->value = "Environment";
                if (!add_component(e, "Environment")) notify("Could not add an Environment", true);
            }
        }
        ImGui::EndDisabled();
        ImGui::End();
        return;
    }
    Env* env = w.get<Env>(env_e);
    const Uuid env_id = s.uuid(env_e);

    // One-click looks: each is one undo step.
    kit::section_label("Looks");
    const float avail = ImGui::GetContentRegionAvail().x;
    const float tile_w = 108.0f;
    const int cols = std::max(1, static_cast<int>((avail + ImGui::GetStyle().ItemSpacing.x) / (tile_w + ImGui::GetStyle().ItemSpacing.x)));
    ImGui::BeginDisabled(!editing);
    int i = 0;
    for (const Look& l : kLooks) {
        if (i % cols != 0) ImGui::SameLine();
        if (kit::tile(l.name, l.icon, l.name, l.caption, ImVec2(tile_w, 74), tk::kAccent, false)) {
            auto before = capture(s, {env_id});
            l.apply(*env);
            record_edit(std::string("Look: ") + l.name, std::move(before));
        }
        ++i;
    }
    ImGui::EndDisabled();

    const ComponentSchema* schema = find_schema("Environment");
    if (schema) {
        ImGui::Spacing();
        panel_edit_begin(environment_edit_, env_e);
        bool changed = false;
        for (const Section& sec : kSections) {
            if (experience_ == Experience::Guided && !sec.guided) continue;
            if (!kit::component_card(sec.title, sec.icon, tk::kSuccess, nullptr, {}, sec.open)) continue;
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(tk::kTextMuted, "%s", sec.hint);
            ImGui::PopTextWrapPos();
            ImGui::PushID(sec.title);
            kit::begin_props();
            changed |= edit_schema_fields(env_e, *schema, sec.keep);
            kit::end_props();
            ImGui::PopID();
        }
        panel_edit_end(environment_edit_, changed, "Environment");
    }

    // Baked lighting.
    if (kit::component_card("Baked Lighting", kit::Icon::Light, tk::kWarning, nullptr, {}, true)) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(tk::kTextMuted, "Traces bounce light for static meshes into a lightmap and the scene's light probe volumes.");
        ImGui::PopTextWrapPos();
        if (baking_lighting()) {
            ImGui::TextColored(tk::kWarning, "Baking...");
        } else {
            ImGui::BeginDisabled(!editing);
            if (kit::icon_text_button("Bake Lighting", kit::Icon::Light, true))
                if (auto st = start_lighting_bake(); !st.ok()) notify("Bake Lighting: " + st.error().message, true);
            ImGui::EndDisabled();
        }
        if (!env->lightmap.empty()) ImGui::TextDisabled("Lightmap: %s", env->lightmap.c_str());
        if (!lighting_bake_error().empty()) ImGui::TextColored(tk::kDanger, "%s", lighting_bake_error().c_str());
        if (const auto& b = last_lighting_bake(); b && experience_ != Experience::Guided)
            ImGui::TextDisabled("Last bake: %u objects, %u lights, %zu warnings", b->receivers, b->lights, b->warnings.size());
    }

    // Lighting and look volumes in the scene.
    if (kit::component_card("Volumes & Probes", kit::Icon::Cube, tk::kAccent, nullptr, {}, experience_ != Experience::Guided)) {
        struct Kind {
            const char* component;
            const char* label;
        };
        static constexpr Kind kKinds[] = {{"PostProcessVolume", "Post-Process Volume"},
                                          {"FogVolume", "Fog Volume"},
                                          {"ReflectionProbe", "Reflection Probe"},
                                          {"IrradianceVolume", "Light Probe Volume"}};
        int row = 0;
        for (const Kind& k : kKinds) {
            const ComponentSchema* ks = find_schema(k.component);
            if (!ks) continue;
            ImGui::PushID(k.component);
            int count = 0;
            for (const auto& a : w.archetypes()) {
                if (a->size() == 0 || a->column_index(ks->id) < 0) continue;
                for (const Entity e : a->entities()) {
                    ImGui::PushID(row++);
                    const Name* n = w.get<Name>(e);
                    const std::string label = std::format("{}  ({})", n ? n->value : std::string("Unnamed"), k.label);
                    if (ImGui::Selectable(label.c_str(), selected() == e)) select(e);
                    ImGui::PopID();
                    ++count;
                }
            }
            ImGui::BeginDisabled(!editing);
            if (ImGui::SmallButton(std::format("+ {}", k.label).c_str())) {
                const Entity e = create_entity(Primitive::Empty);
                if (!e.is_null()) {
                    if (auto* n = w.get<Name>(e)) n->value = k.label;
                    select(e);
                    if (!add_component(e, k.component)) notify(std::string("Could not add ") + k.label, true);
                }
            }
            ImGui::EndDisabled();
            ImGui::PopID();
        }
        if (row == 0) ImGui::TextDisabled("No volumes yet. Volumes change the look or fog inside an area.");
    }
    ImGui::End();
}

} // namespace victus::editor
