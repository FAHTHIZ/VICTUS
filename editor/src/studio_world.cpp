// SPDX-License-Identifier: Apache-2.0
// World panel (ADR-0455): a top-down map of the open scene with its streaming grid, the large-
// world tools (partition into streamed cells, the world the scene streams, streaming sources) and
// the procedural world systems (cities, traffic, trees, water, terrain). Partitioning uses
// world::partition_scene, the same code as `victus world`, so Studio and CLI worlds are identical.
#include "victus/editor/editor.hpp"
#include "widgets.hpp"

#include "victus/core/fs.hpp"
#include "victus/core/json.hpp"
#include "victus/world/world.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <vector>

namespace victus::editor {

using namespace scene;

namespace {

struct WorldUi {
    float cell_size{64.0f};
    float load_radius{0.0f};
    std::string directory{"worlds/main"};
    std::string name{"World"};
    std::optional<world::Partition> preview;
    std::string preview_error;
    std::string loaded_path; // .vworld shown in "Streamed world"
    std::optional<world::WorldDesc> loaded;
    std::string loaded_error;
    float zoom{1.0f};
};

WorldUi& ui_state() {
    static WorldUi s;
    return s;
}

} // namespace

void Editor::draw_world_panel() {
    if (!show_world_panel_) return;
    ImGui::SetNextWindowSize(ImVec2(520, 640), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title(Panel::World), &show_world_panel_)) {
        ImGui::End();
        return;
    }
    namespace tk = ui::tokens;
    WorldUi& st = ui_state();
    Scene& s = active_scene();
    ecs::World& w = s.world();
    const bool editing = play_state_ == PlayState::Editing;

    // Root positions (XZ) for the map.
    struct Dot {
        Entity e;
        float x, z;
    };
    std::vector<Dot> dots;
    float min_x = -32, max_x = 32, min_z = -32, max_z = 32;
    for (const Entity e : s.roots()) {
        const math::Vec3 p = s.world_matrix(e).transform_point({0, 0, 0});
        dots.push_back({e, p.x, p.z});
        min_x = std::min(min_x, p.x);
        max_x = std::max(max_x, p.x);
        min_z = std::min(min_z, p.z);
        max_z = std::max(max_z, p.z);
    }
    std::vector<Entity> sources;
    if (const ComponentSchema* ss = find_schema("StreamingSource"))
        for (const auto& a : w.archetypes())
            if (a->size() > 0 && a->column_index(ss->id) >= 0)
                for (const Entity e : a->entities()) sources.push_back(e);

    // --- Map ---
    kit::section_label("Map (top-down, X right, Z down)");
    {
        const float size = std::min(ImGui::GetContentRegionAvail().x, 360.0f);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##map", ImVec2(size, size));
        const bool hovered = ImGui::IsItemHovered();
        if (hovered && ImGui::GetIO().MouseWheel != 0) st.zoom = std::clamp(st.zoom * (ImGui::GetIO().MouseWheel > 0 ? 1.2f : 1 / 1.2f), 0.1f, 20.0f);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p0, ImVec2(p0.x + size, p0.y + size), ImGui::GetColorU32(tk::kSurfaceBase), 6.0f);
        const float cx = (min_x + max_x) * 0.5f, cz = (min_z + max_z) * 0.5f;
        const float extent = std::max(max_x - min_x, max_z - min_z) * 0.55f + 1.0f;
        const float scale = size * 0.5f / extent * st.zoom;
        const auto to_screen = [&](float x, float z) { return ImVec2(p0.x + size * 0.5f + (x - cx) * scale, p0.y + size * 0.5f + (z - cz) * scale); };
        dl->PushClipRect(p0, ImVec2(p0.x + size, p0.y + size), true);
        // Grid at the cell size.
        if (st.cell_size * scale > 4.0f) {
            const float half = size * 0.5f / scale;
            const float gx0 = std::floor((cx - half) / st.cell_size) * st.cell_size, gz0 = std::floor((cz - half) / st.cell_size) * st.cell_size;
            const ImU32 gc = ImGui::GetColorU32(ui::with_alpha(tk::kTextMuted, 0.18f));
            for (float x = gx0; x <= cx + half; x += st.cell_size) dl->AddLine(to_screen(x, cz - half), to_screen(x, cz + half), gc);
            for (float z = gz0; z <= cz + half; z += st.cell_size) dl->AddLine(to_screen(cx - half, z), to_screen(cx + half, z), gc);
        }
        // Preview or loaded cells.
        const auto draw_cells = [&](const world::WorldDesc& wd, ImVec4 col) {
            for (const world::CellDesc& c : wd.cells) {
                if (!c.bounds.valid()) continue;
                dl->AddRect(to_screen(c.bounds.min.x, c.bounds.min.z), to_screen(c.bounds.max.x, c.bounds.max.z), ImGui::GetColorU32(col), 2.0f, 1.5f);
            }
        };
        if (st.preview) draw_cells(st.preview->world, tk::kAccent);
        if (st.loaded) draw_cells(*st.loaded, tk::kSuccess);
        const Entity sel = selected();
        for (const Dot& d : dots)
            dl->AddCircleFilled(to_screen(d.x, d.z), d.e == sel ? 4.5f : 2.5f, ImGui::GetColorU32(d.e == sel ? tk::kAccent : tk::kTextMuted));
        for (const Entity e : sources) {
            const math::Vec3 p = s.world_matrix(e).transform_point({0, 0, 0});
            const ImVec2 c = to_screen(p.x, p.z);
            dl->AddTriangleFilled(ImVec2(c.x, c.y - 6), ImVec2(c.x - 5, c.y + 4), ImVec2(c.x + 5, c.y + 4), ImGui::GetColorU32(tk::kWarning));
        }
        dl->PopClipRect();
        // Click selects the nearest root.
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            const ImVec2 m = ImGui::GetMousePos();
            float best = 100.0f;
            Entity pick;
            for (const Dot& d : dots) {
                const ImVec2 q = to_screen(d.x, d.z);
                const float dd = (q.x - m.x) * (q.x - m.x) + (q.y - m.y) * (q.y - m.y);
                if (dd < best) best = dd, pick = d.e;
            }
            if (!pick.is_null()) select(pick);
        }
        if (hovered) ImGui::SetTooltip("%zu top-level objects. Scroll to zoom, click to select.", dots.size());
    }
    ImGui::TextDisabled("Dots: objects   Triangles: streaming sources   Blue: preview cells   Green: streamed world");

    // --- Streamed world ---
    std::string streams;
    w.each<world::WorldStreamingComponent>([&](const world::WorldStreamingComponent& c) {
        if (streams.empty()) streams = c.world;
    });
    if (kit::component_card("Streamed World", kit::Icon::Globe, tk::kSuccess, nullptr, {}, !streams.empty())) {
        if (streams.empty()) {
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(tk::kTextMuted, "This scene does not stream a world. Large open worlds are split into cells that load around the player; "
                                               "use Create World below.");
            ImGui::PopTextWrapPos();
        } else {
            ImGui::Text("Streams %s", streams.c_str());
            if ((st.loaded_path != streams || ImGui::SmallButton("Reload")) && project()) {
                st.loaded_path = streams;
                st.loaded.reset();
                st.loaded_error.clear();
                auto wd = world::load_world_file(project()->root() / streams);
                if (wd) st.loaded = std::move(*wd);
                else st.loaded_error = wd.error().message;
            }
            if (!st.loaded_error.empty()) ImGui::TextColored(tk::kDanger, "%s", st.loaded_error.c_str());
            if (st.loaded) {
                ImGui::Text("%zu cells  |  load radius %.0f  |  unload margin %.0f", st.loaded->cells.size(), st.loaded->load_radius,
                            st.loaded->unload_margin);
                if (ImGui::BeginTable("##cells", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, 120))) {
                    for (const world::CellDesc& c : st.loaded->cells) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(c.name.c_str());
                        ImGui::TableNextColumn();
                        ImGui::TextDisabled("%s", c.scene.c_str());
                    }
                    ImGui::EndTable();
                }
            }
        }
    }

    // --- Partition ---
    if (kit::component_card("Create World (split into cells)", kit::Icon::Layout, tk::kAccent, nullptr, {}, streams.empty())) {
        kit::begin_props();
        ImGui::DragFloat(kit::prop("Cell Size"), &st.cell_size, 1.0f, 8.0f, 2048.0f, "%.0f m");
        ImGui::DragFloat(kit::prop("Load Radius"), &st.load_radius, 1.0f, 0.0f, 8192.0f, st.load_radius <= 0 ? "auto" : "%.0f m");
        ImGui::InputText(kit::prop("Folder"), &st.directory);
        ImGui::InputText(kit::prop("Name"), &st.name);
        kit::end_props();
        world::PartitionSettings ps;
        ps.cell_size = std::max(1.0f, st.cell_size);
        ps.load_radius = st.load_radius;
        ps.directory = st.directory;
        ps.name = st.name;
        const std::string world_rel = st.directory + std::string(world::kWorldExtension);
        if (ImGui::Button("Preview")) {
            st.preview.reset();
            st.preview_error.clear();
            auto part = world::partition_scene(s, ps, world_rel);
            if (part) st.preview = std::move(*part);
            else st.preview_error = part.error().message;
        }
        ImGui::SameLine();
        const bool can_write = editing && project() && !scene_path_.empty() && !st.directory.empty();
        ImGui::BeginDisabled(!can_write);
        if (kit::icon_text_button("Create World", kit::Icon::Globe, true)) ImGui::OpenPopup("Create World?");
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", can_write ? "Writes the cells and the world file, and turns this scene into the persistent scene"
                                              : "Save the scene first, and stop Play");
        if (ImGui::BeginPopupModal("Create World?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted(std::format("This moves objects out of {} into cell scenes under {}.", scene_path_, st.directory).c_str());
            ImGui::TextUnformatted("The scene is saved first. Large objects, cameras, lights, scripts and players stay in it.");
            if (ImGui::Button("Create World")) {
                ImGui::CloseCurrentPopup();
                const auto run = [&]() -> std::string {
                    if (auto sv = save_scene(); !sv.ok()) return sv.error().message;
                    auto part = world::partition_scene(active_scene(), ps, world_rel);
                    if (!part) return part.error().message;
                    const fs::Path root = project()->root();
                    for (const auto& [cell_rel, doc] : part->cells) {
                        const fs::Path out = root / cell_rel;
                        std::error_code ec;
                        std::filesystem::create_directories(out.parent_path(), ec);
                        if (auto r = fs::write_text_atomic(out, json::stringify(doc)); !r.ok()) return r.error().message;
                    }
                    if (auto r = world::save_world_file(part->world, root / world_rel); !r.ok()) return r.error().message;
                    auto scene_file = project()->resolve(scene_path_);
                    if (!scene_file) return scene_file.error().message;
                    if (auto r = fs::write_text_atomic(*scene_file, json::stringify(part->persistent)); !r.ok()) return r.error().message;
                    const std::string path = scene_path_;
                    if (auto r = open_scene(path); !r.ok()) return r.error().message;
                    notify(std::format("Created world {}: {} cells, {} objects moved", world_rel, part->world.cells.size(), part->moved_entities));
                    return {};
                };
                if (const std::string err = run(); !err.empty()) notify("Create World: " + err, true);
                st.preview.reset();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        if (!st.preview_error.empty()) ImGui::TextColored(tk::kDanger, "%s", st.preview_error.c_str());
        if (st.preview)
            ImGui::Text("Preview: %zu cells, %zu objects would move into them", st.preview->world.cells.size(), st.preview->moved_entities);
    }

    // --- Streaming sources and procedural systems ---
    if (kit::component_card("World Systems in this Scene", kit::Icon::Tree, tk::kSuccess, nullptr, {}, true)) {
        struct Kind {
            const char* component;
            const char* label;
        };
        static constexpr Kind kKinds[] = {{"StreamingSource", "Streaming Source"}, {"City", "City"},   {"TrafficNetwork", "Traffic Network"},
                                          {"Tree", "Tree"},                       {"Water", "Water"}, {"NavMeshSurface", "Nav Mesh Surface"}};
        int row = 0;
        for (const Kind& k : kKinds) {
            const ComponentSchema* ks = find_schema(k.component);
            if (!ks) continue;
            ImGui::PushID(k.component);
            std::vector<Entity> found;
            for (const auto& a : w.archetypes())
                if (a->size() > 0 && a->column_index(ks->id) >= 0)
                    for (const Entity e : a->entities()) found.push_back(e);
            ImGui::Text("%s", k.label);
            ImGui::SameLine();
            ImGui::TextDisabled("(%zu)", found.size());
            ImGui::SameLine();
            ImGui::BeginDisabled(!editing);
            if (ImGui::SmallButton("+ Add")) {
                const Entity e = create_entity(Primitive::Empty);
                if (!e.is_null()) {
                    if (auto* n = w.get<Name>(e)) n->value = k.label;
                    select(e);
                    if (!add_component(e, k.component)) notify(std::string("Could not add ") + k.label, true);
                }
            }
            ImGui::EndDisabled();
            for (const Entity e : found) {
                ImGui::PushID(row++);
                const Name* n = w.get<Name>(e);
                ImGui::Indent();
                if (ImGui::Selectable(n ? n->value.c_str() : "Unnamed", selected() == e)) select(e);
                ImGui::Unindent();
                ImGui::PopID();
            }
            ImGui::PopID();
        }
        ImGui::TextDisabled("Terrain has its own Terrain Tools panel.");
    }
    ImGui::End();
}

} // namespace victus::editor
