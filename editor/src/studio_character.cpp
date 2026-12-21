// SPDX-License-Identifier: Apache-2.0
// Character Creator panel (ADR-0455): makes MIMIC humans (ADR-0423) inside the Studio. Body
// sliders are MakeHuman's macros (human::Phenotype) and the detail sliders are MakeHuman's own
// modelling modifiers, read from the vendored CC0 data. Saving writes a MakeHuman `.mhm` into the
// project's assets, which the asset database cooks into a rigged Humanoid (ADR-0431), so the
// same file opens in MakeHuman or MPFB2 and stays editable here.
#include "victus/editor/editor.hpp"
#include "widgets.hpp"

#include "victus/assets/database.hpp"
#include "victus/assets/human_model.hpp"
#include "victus/core/fs.hpp"
#include "victus/human/human.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <format>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace victus::editor {

using namespace scene;

namespace {

struct CreatorState {
    human::HumanSpec spec;
    std::string name{"Hero"};
    bool loaded_modifiers{false};
    std::string data_error;
    fs::Path data_dir;
    std::vector<human::Modifier> modifiers;
    std::vector<std::string> groups;
    int group{0};
    std::string filter;
    std::vector<std::string> files; // existing characters/*.mhm in the project
    bool files_scanned{false};
};

CreatorState& state() {
    static CreatorState s;
    return s;
}

void load_data(CreatorState& s) {
    if (s.loaded_modifiers) return;
    s.loaded_modifiers = true;
    s.data_dir = assets::default_makehuman_dir();
    if (s.data_dir.empty()) {
        s.data_error = "MakeHuman data not found (set VICTUS_MAKEHUMAN_DIR, or use a release that ships data/makehuman)";
        return;
    }
    auto text = human::read_text_maybe_gz(s.data_dir / "modeling_modifiers.json");
    if (!text) {
        s.data_error = text.error().message;
        return;
    }
    auto mods = human::parse_modifiers(*text);
    if (!mods) {
        s.data_error = mods.error().message;
        return;
    }
    s.modifiers = std::move(*mods);
    for (const auto& m : s.modifiers)
        if (std::find(s.groups.begin(), s.groups.end(), m.group) == s.groups.end()) s.groups.push_back(m.group);
}

struct Preset {
    const char* name;
    human::Phenotype p;
};

const Preset kPresets[] = {
    {"Average", {}},
    {"Athletic Man", {.gender = 1.0f, .age = 0.5f, .muscle = 0.85f, .weight = 0.45f, .height = 0.6f, .proportions = 0.8f}},
    {"Athletic Woman", {.gender = 0.0f, .age = 0.5f, .muscle = 0.75f, .weight = 0.4f, .height = 0.55f, .proportions = 0.8f}},
    {"Heavy", {.gender = 0.8f, .age = 0.55f, .muscle = 0.4f, .weight = 0.95f}},
    {"Elder", {.gender = 0.5f, .age = 0.92f, .muscle = 0.3f, .weight = 0.55f, .height = 0.4f}},
    {"Teen", {.gender = 0.5f, .age = 0.25f, .muscle = 0.45f, .weight = 0.4f}},
    {"Child", {.gender = 0.5f, .age = 0.12f, .muscle = 0.4f, .weight = 0.45f}},
};

std::string safe_name(std::string n) {
    for (char& c : n)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_')) c = '_';
    return n.empty() ? std::string("Character") : n;
}

std::string pretty_modifier(const human::Modifier& m) {
    // "nose/nose-trans-down|up" -> "Nose trans down / up"
    std::string t = m.name.substr(m.name.find('/') == std::string::npos ? 0 : m.name.find('/') + 1);
    std::replace(t.begin(), t.end(), '-', ' ');
    const auto bar = t.find('|');
    if (bar != std::string::npos) t.replace(bar, 1, " / ");
    if (!t.empty()) t[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(t[0])));
    return t;
}

} // namespace

void Editor::draw_character_creator() {
    if (!show_character_creator_) return;
    ImGui::SetNextWindowSize(ImVec2(420, 680), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title(Panel::CharacterCreator), &show_character_creator_)) {
        ImGui::End();
        return;
    }
    namespace tk = ui::tokens;
    CreatorState& s = state();
    load_data(s);
    human::Phenotype& p = s.spec.phenotype;

    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(tk::kTextMuted, "Shape a realistic human, then save it as a rigged character that plays every Humanoid animation.");
    ImGui::PopTextWrapPos();

    // Name and existing characters.
    kit::begin_props();
    ImGui::InputText(kit::prop("Name"), &s.name);
    if (db_) {
        if (!s.files_scanned) {
            s.files_scanned = true;
            s.files.clear();
            for (const auto& r : db_->records())
                if (r.path.size() > 4 && r.path.ends_with(".mhm")) s.files.push_back(r.path);
        }
        if (ImGui::BeginCombo(kit::prop("Open"), "Saved characters...")) {
            if (s.files.empty()) ImGui::TextDisabled("No .mhm characters in this project yet");
            for (const std::string& f : s.files)
                if (ImGui::Selectable(f.c_str())) {
                    auto text = fs::read_text(db_->assets_dir() / f);
                    auto spec = text ? human::parse_mhm(*text) : Result<human::HumanSpec>(text.error());
                    if (spec) {
                        s.spec = std::move(*spec);
                        s.name = std::filesystem::path(f).stem().string();
                    } else {
                        notify("Open character: " + spec.error().message, true);
                    }
                }
            if (ImGui::Selectable("Rescan")) s.files_scanned = false;
            ImGui::EndCombo();
        }
    }
    kit::end_props();

    // Presets.
    kit::section_label("Start from");
    const float right_edge = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    for (std::size_t i = 0; i < std::size(kPresets); ++i) {
        // Wrap: stay on the line only while the next button fits before the panel's right edge.
        const ImGuiStyle& style = ImGui::GetStyle();
        const float bw = ImGui::CalcTextSize(kPresets[i].name).x + style.FramePadding.x * 2;
        if (i > 0) {
            const float line_end = ImGui::GetItemRectMax().x + style.ItemSpacing.x + bw;
            if (line_end <= right_edge) ImGui::SameLine();
        }
        if (ImGui::Button(kPresets[i].name)) {
            const auto eth = std::array{p.african, p.asian, p.caucasian};
            p = kPresets[i].p;
            p.african = eth[0], p.asian = eth[1], p.caucasian = eth[2];
        }
    }
    if (ImGui::Button("Randomize")) {
        static std::mt19937 rng{std::random_device{}()};
        std::uniform_real_distribution<float> u(0.0f, 1.0f), mid(0.25f, 0.75f);
        p.gender = u(rng) < 0.5f ? mid(rng) * 0.4f : 0.6f + mid(rng) * 0.4f;
        p.age = 0.35f + u(rng) * 0.4f;
        p.muscle = mid(rng);
        p.weight = mid(rng);
        p.height = mid(rng);
        p.proportions = 0.4f + u(rng) * 0.5f;
        p.african = u(rng), p.asian = u(rng), p.caucasian = u(rng);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset details")) s.spec.modifiers.clear();

    // Body.
    if (kit::component_card("Body", kit::Icon::Entity, tk::kAccent, nullptr, {}, true)) {
        kit::begin_props();
        ImGui::SliderFloat(kit::prop("Gender"), &p.gender, 0.0f, 1.0f, p.gender < 0.35f ? "Female %.2f" : p.gender > 0.65f ? "Male %.2f" : "%.2f");
        float years = human::age_years(p.age);
        if (ImGui::SliderFloat(kit::prop("Age"), &years, 1.0f, 90.0f, "%.0f years")) p.age = human::age_from_years(years);
        ImGui::SliderFloat(kit::prop("Muscle"), &p.muscle, 0.0f, 1.0f);
        ImGui::SliderFloat(kit::prop("Weight"), &p.weight, 0.0f, 1.0f);
        ImGui::SliderFloat(kit::prop("Height"), &p.height, 0.0f, 1.0f);
        ImGui::SliderFloat(kit::prop("Proportions"), &p.proportions, 0.0f, 1.0f);
        if (p.gender < 0.65f) {
            ImGui::SliderFloat(kit::prop("Breast Size"), &p.breast_size, 0.0f, 1.0f);
            ImGui::SliderFloat(kit::prop("Breast Firmness"), &p.breast_firmness, 0.0f, 1.0f);
        }
        kit::end_props();
    }
    if (kit::component_card("Ancestry", kit::Icon::Globe, tk::kSuccess, nullptr, {}, false)) {
        ImGui::TextDisabled("Mixed and normalised; also sets the skin tone.");
        kit::begin_props();
        ImGui::SliderFloat(kit::prop("African"), &p.african, 0.0f, 1.0f);
        ImGui::SliderFloat(kit::prop("Asian"), &p.asian, 0.0f, 1.0f);
        ImGui::SliderFloat(kit::prop("Caucasian"), &p.caucasian, 0.0f, 1.0f);
        kit::end_props();
        const math::Color skin = assets::human_skin_color(p);
        ImGui::ColorButton("##skin", ImVec4(std::pow(skin.r, 1 / 2.2f), std::pow(skin.g, 1 / 2.2f), std::pow(skin.b, 1 / 2.2f), 1),
                           ImGuiColorEditFlags_NoTooltip, ImVec2(48, 18));
        ImGui::SameLine();
        ImGui::TextDisabled("Base tone");
    }

    // Spectral complexion (ADR-0584): pigment and blood on top of the ancestry tone.
    human::SkinComplexion& c = s.spec.skin;
    const bool skin_edited = c != human::SkinComplexion{};
    if (kit::component_card("Skin", kit::Icon::Material, tk::kAccent, nullptr, skin_edited ? std::string_view("edited") : std::string_view{},
                            false)) {
        ImGui::TextDisabled("Colour from melanin and blood, relative to the base tone.");
        kit::begin_props();
        ImGui::SliderFloat(kit::prop("Melanin"), &c.melanin, -1.0f, 1.0f, "%.2f");
        kit::tooltip("Lighter or deeper pigment in the outer skin layer.");
        ImGui::SliderFloat(kit::prop("Pheomelanin"), &c.pheomelanin, 0.0f, 1.0f, "%.2f");
        kit::tooltip("Shifts the pigment from brown-black toward red-yellow.");
        ImGui::SliderFloat(kit::prop("Epidermis"), &c.epidermis_mm, 0.035f, 0.16f, "%.3f mm");
        kit::tooltip("Thickness of the pigment layer.");
        ImGui::SliderFloat(kit::prop("Blood"), &c.blood, 0.0f, 1.0f, "%.2f");
        kit::tooltip("Hemoglobin in the skin: pale at 0, flushed toward 1.");
        ImGui::SliderFloat(kit::prop("Oxygenation"), &c.oxygenation, 0.0f, 1.0f, "%.2f");
        kit::tooltip("Bluish (venous) at 0, rosy at 1.");
        ImGui::SliderFloat(kit::prop("Warmth"), &c.warmth, -1.0f, 1.0f, "%.2f");
        ImGui::SliderFloat(kit::prop("Olive"), &c.olive, -1.0f, 1.0f, "%.2f");
        kit::end_props();
        c = human::clamp_complexion(c);
        const math::Color final_skin = assets::human_skin_color(s.spec);
        ImGui::ColorButton("##skinfinal",
                           ImVec4(std::pow(final_skin.r, 1 / 2.2f), std::pow(final_skin.g, 1 / 2.2f), std::pow(final_skin.b, 1 / 2.2f), 1),
                           ImGuiColorEditFlags_NoTooltip, ImVec2(48, 18));
        ImGui::SameLine();
        ImGui::TextDisabled("Skin colour");
        ImGui::SameLine();
        if (ImGui::SmallButton("Reset skin")) c = {};
    }

    // Face and body detail (MakeHuman modifiers).
    if (kit::component_card("Face & Detail", kit::Icon::Model, tk::kWarning, nullptr,
                            s.spec.modifiers.empty() ? std::string_view{} : std::string_view("edited"), experience_ != Experience::Guided)) {
        if (!s.data_error.empty()) {
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(tk::kWarning, "%s", s.data_error.c_str());
            ImGui::PopTextWrapPos();
        } else {
            ImGui::SetNextItemWidth(150);
            if (ImGui::BeginCombo("##group", s.groups.empty() ? "" : s.groups[static_cast<std::size_t>(s.group)].c_str())) {
                for (int i = 0; i < static_cast<int>(s.groups.size()); ++i)
                    if (ImGui::Selectable(s.groups[static_cast<std::size_t>(i)].c_str(), i == s.group)) s.group = i;
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            (void)kit::search_input("##modsearch", "Search all details", s.filter, -1);
            ImGui::BeginChild("##mods", ImVec2(0, 260), ImGuiChildFlags_Borders);
            kit::begin_props();
            int shown = 0;
            for (const human::Modifier& m : s.modifiers) {
                const bool match = s.filter.empty() ? (!s.groups.empty() && m.group == s.groups[static_cast<std::size_t>(s.group)])
                                                    : kit::contains_icase(m.name, s.filter);
                if (!match) continue;
                ++shown;
                float v = 0.0f;
                if (const auto it = s.spec.modifiers.find(m.name); it != s.spec.modifiers.end()) v = it->second;
                const std::string label = pretty_modifier(m) + "###" + m.name;
                if (ImGui::SliderFloat(kit::prop(label.c_str()), &v, m.bipolar() ? -1.0f : 0.0f, 1.0f, "%.2f")) {
                    if (std::abs(v) < 1e-4f) s.spec.modifiers.erase(m.name);
                    else s.spec.modifiers[m.name] = v;
                }
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) s.spec.modifiers.erase(m.name);
            }
            kit::end_props();
            if (shown == 0) ImGui::TextDisabled("No matching details");
            ImGui::EndChild();
            ImGui::TextDisabled("%zu details changed. Double-click a slider to reset it.", s.spec.modifiers.size());
        }
    }

    // Save.
    ImGui::Separator();
    const bool can_save = db_ && play_state_ == PlayState::Editing && s.data_error.empty();
    const std::string rel = "characters/" + safe_name(s.name) + ".mhm";
    const auto save = [&](bool place) {
        s.spec.name = s.name;
        const fs::Path out = db_->assets_dir() / rel;
        std::error_code ec;
        std::filesystem::create_directories(out.parent_path(), ec);
        if (auto st = fs::write_text_atomic(out, human::write_mhm(s.spec)); !st.ok()) {
            notify("Save character: " + st.error().message, true);
            return;
        }
        (void)db_->refresh();
        s.files_scanned = false;
        const assets::AssetRecord* r = db_->find_path(rel);
        if (!r) {
            notify("Saved " + rel + ", but the asset database did not pick it up", true);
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
        notify(std::format("Saved {} as a rigged character{}", rel, place ? " and placed it in the scene" : ""));
    };
    ImGui::BeginDisabled(!can_save);
    if (kit::icon_text_button("Save & Place", kit::Icon::Plus, true)) save(true);
    ImGui::SameLine();
    if (kit::icon_text_button("Save", kit::Icon::Save)) save(false);
    ImGui::EndDisabled();
    ImGui::TextDisabled("Saves assets/%s (opens in MakeHuman and MPFB2 too)", rel.c_str());
    if (experience_ != Experience::Guided)
        ImGui::TextDisabled("To animate it, set its Animator's clip source to a starter character (Orion or Nova).");
    ImGui::End();
}

} // namespace victus::editor
