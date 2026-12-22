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
#include "gamut/project/characters.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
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

constexpr const char* kGroups[] = {"Body", "Torso", "Legs", "Arms", "Head"};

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

} // namespace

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
    if (!s.measured_for || !(*s.measured_for == p)) {
        const anatomy::Body body = anatomy::generate(p);
        s.height_m = body.height_m;
        s.generate_ms = body.stats.milliseconds;
        s.issues = anatomy::validate(body).size();
        s.measurements = anatomy::measure(body);
        s.measured_for = p;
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
