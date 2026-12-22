// SPDX-License-Identifier: Apache-2.0
// Character Creator panel: shapes Gamut Anatomy bodies (ADR-0600) inside the Studio. The layout
// follows Humanoit's body panel: grouped sliders (Body, Torso, Legs, Arms, Head) with a filter,
// a reset arrow on every edited slider, presets and a random button. Saving writes the
// parameters as `characters/<name>.gbody` (plain "id value" text) next to the generated, rigged
// `characters/<name>.glb`, which carries the starter clips, so the result animates at once.
// MakeHuman `.mhm` files still import through the asset database (ADR-0431) and `gamut human`.
#include "gamut/editor/editor.hpp"
#include "widgets.hpp"

#include "gamut/anatomy/anatomy.hpp"
#include "gamut/assets/database.hpp"
#include "gamut/core/fs.hpp"
#include "gamut/gameplay/gameplay.hpp"
#include "gamut/project/characters.hpp"
#include "gamut/runtime/scene_view.hpp"
#include "gamut/ui/ui.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cstdlib>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <format>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace gamut::editor {

using namespace scene;

namespace {

struct Swatch {
    const char* name;
    math::Vec3 color; // linear
};

// Skin tones from light to deep, plus the neutral mannequin grey.
const Swatch kSwatches[] = {
    {"Mannequin", {0.62f, 0.60f, 0.58f}}, {"Porcelain", {0.80f, 0.62f, 0.52f}}, {"Light", {0.72f, 0.50f, 0.38f}},
    {"Medium", {0.56f, 0.36f, 0.24f}},    {"Tan", {0.42f, 0.25f, 0.15f}},       {"Brown", {0.26f, 0.14f, 0.08f}},
    {"Deep", {0.13f, 0.07f, 0.045f}},
};

constexpr const char* kGroups[] = {"Body", "Torso", "Legs", "Arms", "Head", "Face"};

struct CreatorState {
    anatomy::BodyParams params;
    std::string name{"Hero"};
    std::string filter;
    math::Vec3 color{kSwatches[0].color};
    std::vector<std::string> files; // existing characters/*.gbody in the project
    bool files_scanned{false};
    bool auto_update{false};
    int pose{0}; // index into anatomy::poses(); shown in the saved file's joint nodes
    std::string last_saved; // asset path of the last save (for auto-update)
    // Cached preview statistics, refreshed when the parameters change.
    std::optional<anatomy::BodyParams> measured_for;
    float height_m{0};
    double generate_ms{0};
    anatomy::Measurements measurements;
    std::size_t issues{0};
};

CreatorState& state() {
    static CreatorState s;
    return s;
}

std::string safe_name(std::string n) {
    for (char& c : n)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_')) c = '_';
    return n.empty() ? std::string("Character") : n;
}

ImVec4 display(math::Vec3 c) {
    return ImVec4(std::pow(c.x, 1 / 2.2f), std::pow(c.y, 1 / 2.2f), std::pow(c.z, 1 / 2.2f), 1);
}

// One slider row; returns true when an edit finished (mouse released or reset).
bool param_row(anatomy::BodyParams& p, const anatomy::ParamInfo& info) {
    float& v = p.*info.field;
    bool done = false;
    const bool edited = std::abs(v - info.neutral) > 1e-4f;
    ImGui::PushID(info.id.data(), info.id.data() + info.id.size());
    const std::string label(info.label);
    const char* fmt = "%.2f";
    std::string sex_fmt;
    if (info.id == "height") fmt = "%.0f cm";
    else if (info.id == "sex") {
        sex_fmt = v < 0.35f ? "Female %.2f" : v > 0.65f ? "Male %.2f" : "%.2f";
        fmt = sex_fmt.c_str();
    }
    ImGui::SliderFloat(kit::prop(label.c_str()), &v, info.min, info.max, fmt);
    done |= ImGui::IsItemDeactivatedAfterEdit();
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) v = info.neutral, done = true;
    if (edited) {
        ImGui::SameLine(0, 2);
        if (ImGui::SmallButton("<")) v = info.neutral, done = true;
        kit::tooltip("Reset to average");
    }
    ImGui::PopID();
    return done;
}

constexpr std::uint32_t kPreviewW = 384, kPreviewH = 512;

} // namespace

// Live preview: the current body, CPU-skinned into the chosen pose, drawn into a private scene
// with a studio light and a floor. It re-renders only when the body, pose, colour, shading or
// camera change, so an idle Creator costs nothing.
struct Editor::CharacterPreview {
    render::GpuContext* gpu{nullptr};
    std::unique_ptr<runtime::SceneView> view;
    rhi::TextureHandle target;
    Scene scene;
    Entity body;
    bool dirty{true}, rendered{false}, failed{false};
    // What is shown.
    std::optional<anatomy::BodyParams> params;
    int pose{-1};
    math::Vec3 color{};
    bool clay{false};
    float yaw{20.0f}, pitch{-8.0f}, zoom{1.0f};
    float height{1.75f};
    int expression{0}; // index into anatomy::expression_presets()
    anatomy::Body cached;
    anatomy::Body faced;                    // `cached` wearing the expression (when one is shown)
    std::vector<anatomy::Expression> shapes; // made on demand for `cached`
    bool shapes_stale{true};
    std::vector<math::Vec3> positions, normals;
};

void Editor::CharacterPreviewDeleter::operator()(CharacterPreview* p) const noexcept {
    if (!p) return;
    if (p->target && p->gpu) p->gpu->device().destroy(p->target);
    delete p;
}

Status Editor::render_character_preview(rhi::CommandBuffer& cmd) {
    CharacterPreview* pv = character_preview_.get();
    if (!pv || !show_character_creator_ || !cache_ || !pv->dirty || pv->failed || !pv->params) return {};
    GAMUT_PROFILE_SCOPE("editor.character_preview");
    pv->dirty = false;
    if (!pv->view) {
        auto v = runtime::SceneView::create(gpu_, rhi::Format::RGBA8_UNORM);
        if (!v) {
            pv->failed = true;
            return {};
        }
        pv->view = std::move(v).value();
        render::RenderSettings rs = render::RenderSettings::preset(render::QualityTier::Medium);
        rs.taa = false;
        rs.auto_exposure = false;
        rs.bloom = false;
        rs.fxaa = true;
        rs.shadow_cascades = 1;
        rs.shadow_resolution = 1024;
        pv->view->renderer().set_settings(rs);
        // Studio: key light with shadows, soft sky, a floor disc.
        Scene& s = pv->scene;
        const Entity sun = s.create("Key Light");
        s.world().get<Transform>(sun)->rotation = math::Quat::euler(math::radians(-50.0f), math::radians(35.0f), 0.0f);
        auto& l = s.world().add<LightComponent>(sun);
        l.type = LightComponent::Type::Directional;
        l.color = {1.0f, 0.97f, 0.92f, 1};
        l.intensity = 2.4f;
        l.shadows = true;
        auto& env = s.world().add<gameplay::EnvironmentComponent>(s.create("Environment"));
        env.sky_zenith = {0.30f, 0.32f, 0.36f, 1};
        env.sky_horizon = {0.46f, 0.48f, 0.52f, 1};
        env.ground = {0.16f, 0.16f, 0.17f, 1};
        env.ambient_intensity = 0.4f;
        env.bloom_intensity = 0.0f;
        env.vignette = 0.0f;
        env.auto_exposure = false;
        const Entity floor = s.create("Floor");
        s.world().get<Transform>(floor)->scale = {3.0f, 0.02f, 3.0f};
        s.world().get<Transform>(floor)->position = {0, -0.01f, 0};
        auto& fm = s.world().add<MeshRendererComponent>(floor);
        fm.primitive = "cylinder";
        fm.base_color = {0.22f, 0.22f, 0.24f, 1};
        fm.roughness = 0.9f;
        pv->body = s.create("Body");
        s.world().add<MeshRendererComponent>(pv->body);
    }
    if (!pv->target) {
        rhi::TextureDesc d;
        d.name = "character_preview";
        d.format = rhi::Format::RGBA8_UNORM;
        d.width = kPreviewW;
        d.height = kPreviewH;
        d.usage = rhi::TextureUsageSampled | rhi::TextureUsageColorTarget;
        auto t = gpu_.device().create_texture(d);
        if (!t) {
            pv->failed = true;
            return {};
        }
        pv->target = *t;
    }
    // Mesh (the body itself is regenerated by the panel when the sliders change).
    const auto list = anatomy::poses();
    const auto P = anatomy::pose(pv->cached.joints, list[std::size_t(std::clamp(pv->pose, 0, int(list.size()) - 1))].id);
    if (!P || pv->cached.positions.empty()) return {};
    const anatomy::Body* shown = &pv->cached;
    if (pv->expression > 0) {
        // Expression shapes cost about 10 ms, so they are made only while one is shown.
        if (pv->shapes_stale) {
            pv->shapes = anatomy::expressions(pv->cached);
            pv->shapes_stale = false;
        }
        const auto presets = anatomy::expression_presets();
        const auto w = anatomy::expression_weights(presets[std::size_t(std::clamp(pv->expression, 0, int(presets.size()) - 1))].id);
        pv->faced.joints = pv->cached.joints;
        pv->faced.skin_joints = pv->cached.skin_joints;
        pv->faced.skin_weights = pv->cached.skin_weights;
        anatomy::apply_expressions(pv->cached, pv->shapes, w, pv->faced.positions, pv->faced.normals);
        shown = &pv->faced;
    }
    anatomy::skin(*shown, *P, pv->positions, pv->normals);
    ProceduralMesh mesh;
    mesh.positions = pv->positions;
    mesh.normals = pv->normals;
    mesh.uvs.reserve(pv->cached.uvs.size());
    for (const auto& uv : pv->cached.uvs) mesh.uvs.push_back({uv[0], uv[1]});
    mesh.indices = pv->cached.indices;
    auto published = publish_mesh(std::move(mesh));
    if (!published) return std::move(published).error();
    Scene& s = pv->scene;
    s.world().add<ProceduralMeshComponent>(pv->body).mesh = *published;
    auto* mr = s.world().get<MeshRendererComponent>(pv->body);
    mr->base_color = pv->clay ? math::Color{0.72f, 0.70f, 0.67f, 1} : math::Color{pv->color.x, pv->color.y, pv->color.z, 1};
    mr->roughness = pv->clay ? 0.95f : 0.55f;
    s.update_transforms();
    // Orbit camera round the body's middle.
    const float h = std::max(pv->height, 0.5f);
    // Zooming in moves the aim from the body's middle up to the face.
    const float zoom = std::clamp(pv->zoom, 0.4f, 6.0f);
    const float to_face = std::clamp((zoom - 1.5f) / 2.5f, 0.0f, 1.0f);
    const math::Vec3 target{0, h * (0.49f + (0.925f - 0.49f) * to_face * to_face * (3.0f - 2.0f * to_face)), 0};
    const float yaw = math::radians(pv->yaw), pitch = math::radians(pv->pitch);
    const float fov = math::radians(30.0f);
    const float dist = h * 0.68f / std::tan(fov * 0.5f) / zoom;
    const math::Vec3 back{std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    render::Camera3D cam = render::Camera3D::look_at(target + back * dist, target);
    cam.fov_y = fov;
    cam.z_near = 0.05f;
    cam.z_far = dist + 10.0f;
    runtime::SceneViewOptions opt;
    opt.draw_ui = false;
    opt.mode = runtime::ViewMode::ThreeD;
    opt.camera_3d = &cam;
    opt.settings.fallback_camera = cam;
    pv->view->renderer().reset_adaptation();
    pv->view->renderer().reset_history();
    const bool was_capturing = cache_->capturing_probes();
    cache_->set_capturing_probes(true);
    auto stats = pv->view->render(cmd, s, *cache_, pv->target, kPreviewW, kPreviewH, opt);
    cache_->set_capturing_probes(was_capturing);
    if (!stats) return std::move(stats).error();
    pv->rendered = true;
    return {};
}

void Editor::draw_character_creator() {
    if (!show_character_creator_) return;
    ImGui::SetNextWindowSize(ImVec2(420, 720), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title(Panel::CharacterCreator), &show_character_creator_)) {
        ImGui::End();
        return;
    }
    namespace tk = ui::tokens;
    CreatorState& s = state();
    anatomy::BodyParams& p = s.params;

    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(tk::kTextMuted,
                       "Shape a body with Gamut Anatomy, then save it as a rigged character that plays every starter clip.");
    ImGui::PopTextWrapPos();

    // Name and existing bodies.
    kit::begin_props();
    ImGui::InputText(kit::prop("Name"), &s.name);
    if (db_) {
        if (!s.files_scanned) {
            s.files_scanned = true;
            s.files.clear();
            for (const auto& r : db_->records())
                if (r.path.ends_with(".gbody")) s.files.push_back(r.path);
            // .gbody is not a cooked asset type; also look on disk.
            std::error_code ec;
            const fs::Path dir = db_->assets_dir() / "characters";
            for (const auto& e : std::filesystem::directory_iterator(dir, ec))
                if (e.path().extension() == ".gbody") {
                    const std::string rel = "characters/" + e.path().filename().string();
                    if (std::find(s.files.begin(), s.files.end(), rel) == s.files.end()) s.files.push_back(rel);
                }
            std::sort(s.files.begin(), s.files.end());
        }
        if (ImGui::BeginCombo(kit::prop("Open"), "Saved bodies...")) {
            if (s.files.empty()) ImGui::TextDisabled("No .gbody files in this project yet");
            for (const std::string& f : s.files)
                if (ImGui::Selectable(f.c_str())) {
                    auto text = fs::read_text(db_->assets_dir() / f);
                    if (text) {
                        auto parsed = anatomy::parse_params(*text);
                        p = parsed.params;
                        s.name = std::filesystem::path(f).stem().string();
                        for (const auto& w : parsed.warnings) notify("Open body: " + w, true);
                    } else {
                        notify("Open body: " + text.error().message, true);
                    }
                }
            if (ImGui::Selectable("Rescan")) s.files_scanned = false;
            ImGui::EndCombo();
        }
    }
    kit::end_props();

    // Live preview: drag to turn, wheel to zoom; Clay shows the form without skin colour.
    if (CharacterPreview* pv = character_preview_.get();
        pv && kit::component_card("Preview", kit::Icon::Model, tk::kAccent, nullptr, {}, true)) {
        const float avail = ImGui::GetContentRegionAvail().x;
        const float w = std::min(avail, 300.0f), hgt = w * float(kPreviewH) / float(kPreviewW);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - w) * 0.5f);
        if (pv->rendered && pv->target) {
            ImGui::Image(ImTextureRef(ui::UiContext::texture_id(pv->target)), ImVec2(w, hgt));
        } else {
            ImGui::Dummy(ImVec2(w, hgt));
            ImGui::GetWindowDrawList()->AddText(ImGui::GetItemRectMin(), ImGui::GetColorU32(ImGuiCol_TextDisabled),
                                                pv->failed ? "Preview unavailable" : "Rendering...");
        }
        if (ImGui::IsItemHovered()) {
            const ImGuiIO& io = ImGui::GetIO();
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f) && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) {
                pv->yaw -= io.MouseDelta.x * 0.5f;
                pv->pitch = std::clamp(pv->pitch - io.MouseDelta.y * 0.3f, -60.0f, 30.0f);
                pv->dirty = true;
            }
            if (io.MouseWheel != 0) {
                pv->zoom = std::clamp(pv->zoom * (io.MouseWheel > 0 ? 1.15f : 1.0f / 1.15f), 0.4f, 6.0f);
                pv->dirty = true;
            }
            kit::tooltip("Drag to turn, scroll to zoom");
        }
        constexpr const char* kViews[] = {"Front", "Side", "Back", "3/4", "Face"};
        constexpr float kYaw[] = {0.0f, 90.0f, 180.0f, 35.0f, 15.0f};
        for (int i = 0; i < 5; ++i) {
            if (i) ImGui::SameLine(0, 4);
            if (ImGui::SmallButton(kViews[i]))
                pv->yaw = kYaw[i], pv->pitch = i == 4 ? -2.0f : -6.0f, pv->zoom = i == 4 ? 5.5f : 1.0f, pv->dirty = true;
        }
        const auto presets = anatomy::expression_presets();
        ImGui::SetNextItemWidth(std::min(avail * 0.5f, 160.0f));
        if (ImGui::BeginCombo("Expression", std::string(presets[std::size_t(pv->expression)].label).c_str())) {
            for (int i = 0; i < int(presets.size()); ++i)
                if (ImGui::Selectable(std::string(presets[std::size_t(i)].label).c_str(), i == pv->expression)) {
                    pv->expression = i;
                    pv->dirty = true;
                }
            ImGui::EndCombo();
        }
        kit::tooltip("Previews the face shapes saved with the body (ARKit names, so the Face, Eyes and lip-sync layers can drive them)");
        ImGui::SameLine();
        if (ImGui::Checkbox("Clay", &pv->clay)) pv->dirty = true;
        kit::tooltip("Matte grey shading that shows the form without skin colour");
    }

    bool committed = false; // an edit finished this frame (drives auto-update)

    // Presets.
    kit::section_label("Start from");
    const float right_edge = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    const ImGuiStyle& style = ImGui::GetStyle();
    const auto wrap = [&](const char* text, bool first) {
        const float bw = ImGui::CalcTextSize(text).x + style.FramePadding.x * 2;
        if (!first && ImGui::GetItemRectMax().x + style.ItemSpacing.x + bw <= right_edge) ImGui::SameLine();
    };
    bool first = true;
    for (const anatomy::Preset& pr : anatomy::presets()) {
        const std::string label(pr.label);
        wrap(label.c_str(), first);
        first = false;
        if (ImGui::Button(label.c_str())) p = pr.params, committed = true;
    }
    wrap("Randomize", false);
    if (ImGui::Button("Randomize")) {
        static std::mt19937 rng{std::random_device{}()};
        std::normal_distribution<float> n(0.0f, 0.35f);
        std::uniform_real_distribution<float> u(0.0f, 1.0f);
        const float sex = u(rng) < 0.5f ? 0.0f : 1.0f;
        anatomy::BodyParams r;
        for (const anatomy::ParamInfo& info : anatomy::parameters()) {
            float& v = r.*info.field;
            if (info.id == "height") v = (sex > 0.5f ? 176.0f : 163.0f) + n(rng) * 20.0f;
            else if (info.id == "sex") v = sex;
            else v = n(rng);
            v = std::clamp(v, info.min, info.max);
        }
        p = r;
        committed = true;
    }
    wrap("Reset", false);
    if (ImGui::Button("Reset")) p = {}, committed = true;

    // Sliders, grouped like Humanoit's body panel.
    (void)kit::search_input("##bodyfilter", "Filter controls", s.filter, -1);
    for (const char* group : kGroups) {
        int edited = 0, shown = 0;
        for (const anatomy::ParamInfo& info : anatomy::parameters()) {
            if (info.group != group) continue;
            if (!s.filter.empty() && !kit::contains_icase(info.label, s.filter) && !kit::contains_icase(info.id, s.filter)) continue;
            ++shown;
            edited += std::abs(p.*info.field - info.neutral) > 1e-4f && info.id != "height" && info.id != "sex";
        }
        if (shown == 0) continue;
        const std::string badge = edited ? std::format("{} edited", edited) : std::string{};
        if (!kit::component_card(group, kit::Icon::Entity, tk::kAccent, nullptr, badge, !s.filter.empty() || group == kGroups[0]))
            continue;
        kit::begin_props();
        for (const anatomy::ParamInfo& info : anatomy::parameters()) {
            if (info.group != group) continue;
            if (!s.filter.empty() && !kit::contains_icase(info.label, s.filter) && !kit::contains_icase(info.id, s.filter)) continue;
            committed |= param_row(p, info);
        }
        kit::end_props();
    }
    p = anatomy::clamp(p);

    // Skin.
    if (kit::component_card("Skin", kit::Icon::Material, tk::kSuccess, nullptr, {}, false)) {
        for (std::size_t i = 0; i < std::size(kSwatches); ++i) {
            if (i > 0) ImGui::SameLine(0, 4);
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::ColorButton(kSwatches[i].name, display(kSwatches[i].color), ImGuiColorEditFlags_NoAlpha, ImVec2(26, 26)))
                s.color = kSwatches[i].color, committed = true;
            ImGui::PopID();
        }
        kit::begin_props();
        float rgb[3] = {s.color.x, s.color.y, s.color.z};
        if (ImGui::ColorEdit3(kit::prop("Colour"), rgb, ImGuiColorEditFlags_Float)) s.color = {rgb[0], rgb[1], rgb[2]};
        committed |= ImGui::IsItemDeactivatedAfterEdit();
        kit::end_props();
    }

    // Pose: every saved character carries all presets as Pose_* clips; this one is also written
    // into the joint nodes so the file shows it in any viewer.
    if (kit::component_card("Pose", kit::Icon::Entity, tk::kAccent, nullptr, {}, false)) {
        const auto list = anatomy::poses();
        s.pose = std::clamp(s.pose, 0, int(list.size()) - 1);
        kit::begin_props();
        const std::string current(list[std::size_t(s.pose)].label);
        if (ImGui::BeginCombo(kit::prop("Shown pose"), current.c_str())) {
            for (std::size_t i = 0; i < list.size(); ++i) {
                const std::string label(list[i].label);
                if (ImGui::Selectable(label.c_str(), int(i) == s.pose)) s.pose = int(i), committed = true;
                if (ImGui::IsItemHovered()) kit::tooltip(std::string(list[i].description).c_str());
            }
            ImGui::EndCombo();
        }
        kit::end_props();
        ImGui::TextDisabled("Clips Pose_APose ... Pose_Reach are added to every saved character.");
    }

    // Measurements: regenerate when the parameters change (a body takes a few milliseconds).
    const bool body_changed = !s.measured_for || !(*s.measured_for == p);
    if (body_changed) {
        anatomy::Body body = anatomy::generate(p);
        s.height_m = body.height_m;
        s.generate_ms = body.stats.milliseconds;
        s.issues = anatomy::validate(body).size();
        s.measurements = anatomy::measure(body);
        s.measured_for = p;
        if (!character_preview_) {
            character_preview_.reset(new CharacterPreview());
            character_preview_->gpu = &gpu_;
            // GAMUT_CREATOR_PREVIEW=face,smile opens on a view and an expression (screenshots, QA).
            if (const char* env = std::getenv("GAMUT_CREATOR_PREVIEW")) {
                CharacterPreview& pv0 = *character_preview_;
                const std::string_view spec(env);
                if (spec.find("face") != std::string_view::npos) pv0.yaw = 15.0f, pv0.pitch = -2.0f, pv0.zoom = 5.5f;
                const auto presets = anatomy::expression_presets();
                for (int i = 1; i < int(presets.size()); ++i)
                    if (spec.find(presets[std::size_t(i)].id) != std::string_view::npos) pv0.expression = i;
            }
        }
        character_preview_->cached = std::move(body);
        character_preview_->shapes_stale = true;
    }
    if (CharacterPreview* pv = character_preview_.get()) {
        // The card at the top shows it from the next frame on.
        if (body_changed || pv->pose != s.pose || !(pv->color == s.color)) pv->dirty = true;
        pv->params = p;
        pv->pose = s.pose;
        pv->color = s.color;
        pv->height = s.height_m;
    }

    if (kit::component_card("Measure", kit::Icon::Model, tk::kWarning, nullptr, {}, false)) {
        ImGui::TextDisabled("Tape measurements; circumferences are taken like a tape pulled round the body.");
        if (ImGui::BeginTable("##measure", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            for (const auto& [id, cm] : s.measurements.rows()) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                std::string label(id);
                std::replace(label.begin(), label.end(), '_', ' ');
                label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
                ImGui::TextUnformatted(label.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%.1f cm", cm);
            }
            ImGui::EndTable();
        }
        ImGui::BeginDisabled(!db_);
        if (ImGui::SmallButton("Export CSV")) {
            const std::string rel = "characters/" + safe_name(s.name) + "_measurements.csv";
            std::error_code ec;
            std::filesystem::create_directories(db_->assets_dir() / "characters", ec);
            if (auto st = fs::write_text_atomic(db_->assets_dir() / rel, anatomy::measurements_csv(s.measurements)); !st.ok())
                notify("Export measurements: " + st.error().message, true);
            else
                notify("Wrote assets/" + rel);
        }
        ImGui::EndDisabled();
    }
    ImGui::TextDisabled("Height %.1f cm  |  %u vertices  |  built in %.1f ms%s", s.height_m * 100.0f, anatomy::template_vertex_count(),
                        s.generate_ms, s.issues ? "  |  check failed" : "");

    // Save.
    ImGui::Separator();
    const bool can_save = db_ && play_state_ == PlayState::Editing;
    const std::string base = "characters/" + safe_name(s.name);
    const auto save = [&](bool place) {
        const fs::Path dir = db_->assets_dir() / "characters";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        const anatomy::Body body = anatomy::generate(p);
        std::span<const std::uint8_t> clips;
        if (const project::StarterCharacter* c = project::find_starter_character(p.sex >= 0.5f ? "mannequin_m" : "mannequin_f"))
            clips = project::starter_character_glb(*c);
        const auto glb = anatomy::write_glb(body, safe_name(s.name), clips, s.color, true,
                                             anatomy::poses()[std::size_t(std::clamp(s.pose, 0, int(anatomy::poses().size()) - 1))].id);
        if (auto st = fs::write_text_atomic(db_->assets_dir() / (base + ".gbody"), anatomy::write_params(p)); !st.ok()) {
            notify("Save body: " + st.error().message, true);
            return;
        }
        if (auto st = fs::write_atomic(db_->assets_dir() / (base + ".glb"), glb); !st.ok()) {
            notify("Save body: " + st.error().message, true);
            return;
        }
        (void)db_->refresh();
        s.files_scanned = false;
        s.last_saved = base;
        const assets::AssetRecord* r = db_->find_path(base + ".glb");
        if (!r) {
            notify("Saved " + base + ".glb, but the asset database did not pick it up", true);
            return;
        }
        const Uuid id = r->uuid;
        if (auto imp = db_->import(id); !imp) {
            notify("Build character: " + imp.error().message, true);
            return;
        }
        if (place) {
            const Entity e = instantiate_asset(id);
            if (!e.is_null()) select(e);
        }
        if (!(s.auto_update && !place))
            notify(std::format("Saved {}.glb ({:.1f} cm){}", base, body.height_m * 100.0f, place ? " and placed it in the scene" : ""));
    };
    ImGui::BeginDisabled(!can_save);
    if (kit::icon_text_button("Save & Place", kit::Icon::Plus, true)) save(true);
    ImGui::SameLine();
    if (kit::icon_text_button("Save", kit::Icon::Save)) save(false);
    ImGui::SameLine();
    ImGui::Checkbox("Live update", &s.auto_update);
    kit::tooltip("Rebuild the saved character whenever a slider is released, so placed copies follow the edit.");
    ImGui::EndDisabled();
    if (can_save && s.auto_update && committed && s.last_saved == base) save(false);
    ImGui::TextDisabled("Saves assets/%s.gbody and .glb", base.c_str());
    ImGui::End();
}

} // namespace gamut::editor
