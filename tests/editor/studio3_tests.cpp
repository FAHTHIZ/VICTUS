// SPDX-License-Identifier: Apache-2.0
// Gamut Studio 3: workspaces with depth. Each workspace focuses the Hierarchy and Assets on what
// it works on, empty panels list what already exists instead of being dead ends, and the status
// bar's frame rate is measured rather than derived from the host's `dt`.
#include "../render/gpu_fixture.hpp"
#include "gamut/editor/editor.hpp"
#include "gamut/scene/reflect.hpp"
#include "gamut/scene/scene.hpp"
#include "gamut/script/behaviours.hpp"
#include "gamut/ui/ui.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <filesystem>

using namespace gamut;
using gamut::test::gpu;
namespace sfs = std::filesystem;

namespace {

struct Studio3 {
    std::unique_ptr<ui::UiContext> ui;
    std::unique_ptr<editor::Editor> ed;
    sfs::path dir;
    static constexpr std::uint32_t W = 1600, H = 900;

    bool init() {
        auto& ctx = *gpu().ctx;
        dir = sfs::temp_directory_path() / ("gamut_s3_" + Uuid::generate().to_string().substr(0, 8));
        sfs::create_directories(dir);
        auto u = ui::UiContext::create(ctx, rhi::Format::RGBA8_UNORM, nullptr, nullptr);
        if (!u) return false;
        ui = std::move(u).value();
        editor::EditorOptions o;
        o.recent_file = dir / "recent.json";
        o.default_project_dir = dir;
        o.diagnostics_dir = dir / "diagnostics";
        auto e = editor::Editor::create(ctx, *ui, nullptr, nullptr, o);
        if (!e) return false;
        ed = std::move(e).value();
        ed->set_viewport_size_override(320, 180);
        return true;
    }
    void frames(int n) {
        auto& dev = gpu().ctx->device();
        for (int i = 0; i < n; ++i) {
            ui->new_frame(1.0f / 60.0f, {static_cast<float>(W), static_cast<float>(H)});
            ed->frame(1.0f / 60.0f);
            auto cmd = dev.begin_commands();
            REQUIRE(ed->render(cmd).ok());
            REQUIRE(ui->prepare(cmd).ok());
            cmd.submit_and_wait();
        }
    }
    ~Studio3() {
        ed.reset();
        ui.reset();
        std::error_code ec;
        sfs::remove_all(dir, ec);
    }
};

} // namespace

TEST_CASE("studio 3: workspaces focus the Hierarchy and Assets, and Show all clears the focus") {
    GAMUT_REQUIRE_GPU_OR_SKIP();
    Studio3 h;
    REQUIRE(h.init());
    REQUIRE(h.ed->create_project(h.dir / "Proj", "Proj", "3d").ok());
    ImGui::SetCurrentContext(h.ui->imgui());
    h.frames(2);

    // A sound in a scene of plain cubes.
    for (int i = 0; i < 5; ++i) (void)h.ed->create_entity(editor::Primitive::Cube);
    const scene::Entity speaker = h.ed->create_entity(editor::Primitive::Empty);
    REQUIRE(h.ed->add_component(speaker, "AudioSource"));

    h.ed->apply_layout(editor::Layout::Audio);
    CHECK(h.ed->hierarchy_scope() == "t:audio");
    CHECK(h.ed->asset_kind_filter() == assets::AssetKind::Audio);
    h.frames(2);
    CHECK(h.ed->hierarchy_scope() == "t:audio"); // kept: something matches
    CHECK(h.ed->hierarchy_entity_matches(speaker));
    CHECK(h.ed->hierarchy_matches() >= 1);

    // The user's own search narrows inside the focus.
    h.ed->set_hierarchy_filter("nothing-is-called-this");
    CHECK(h.ed->hierarchy_query() == "t:audio nothing-is-called-this");
    CHECK_FALSE(h.ed->hierarchy_entity_matches(speaker));
    h.ed->set_hierarchy_filter("");

    // Show all (what the chip's button does) brings back the whole tree.
    h.ed->set_hierarchy_scope({}, {});
    CHECK(h.ed->hierarchy_query().empty());

    // Build leaves both unfiltered.
    h.ed->apply_layout(editor::Layout::Default);
    CHECK(h.ed->hierarchy_scope().empty());
    CHECK_FALSE(h.ed->asset_kind_filter().has_value());

    h.ed->apply_layout(editor::Layout::Scripting);
    CHECK(h.ed->asset_kind_filter() == assets::AssetKind::Script);
    CHECK(h.ed->hierarchy_scope() == "t:script");
    h.ed->apply_layout(editor::Layout::Interface);
    CHECK(h.ed->hierarchy_scope() == "t:ui");
    // A "t:ui" focus finds UI elements only: none of the cubes or the speaker.
    CHECK_FALSE(h.ed->hierarchy_entity_matches(speaker));
}

TEST_CASE("studio 3: a workspace focus with nothing to show turns itself off") {
    GAMUT_REQUIRE_GPU_OR_SKIP();
    Studio3 h;
    REQUIRE(h.init());
    REQUIRE(h.ed->create_project(h.dir / "Proj", "Proj", "3d").ok());
    ImGui::SetCurrentContext(h.ui->imgui());
    h.frames(2);
    h.ed->set_hierarchy_scope("t:no-such-component-anywhere", "nothing");
    h.frames(2);
    CHECK(h.ed->hierarchy_scope().empty());
}

TEST_CASE("studio 3: empty Animation, Graph Editor and Sequencer panels draw their start lists") {
    GAMUT_REQUIRE_GPU_OR_SKIP();
    Studio3 h;
    REQUIRE(h.init());
    REQUIRE(h.ed->create_project(h.dir / "Proj", "Proj", "3d").ok());
    ImGui::SetCurrentContext(h.ui->imgui());
    h.ed->clear_selection();
    for (const editor::Panel p : {editor::Panel::Animation, editor::Panel::GraphEditor, editor::Panel::Sequencer}) {
        CAPTURE(editor::panel_title(p));
        h.ed->show_panel(p);
        h.frames(3);
        CHECK(h.ed->panel_open(p));
    }
}

TEST_CASE("studio 3: every glossary tool opens through the command search, by any engine's word") {
    GAMUT_REQUIRE_GPU_OR_SKIP();
    Studio3 h;
    REQUIRE(h.init());
    REQUIRE(h.ed->create_project(h.dir / "Proj", "Proj", "3d").ok());
    ImGui::SetCurrentContext(h.ui->imgui());
    h.frames(1);
    const auto all = h.ed->commands();
    const auto has = [&](std::string_view name) {
        return std::any_of(all.begin(), all.end(), [&](const editor::EditorCommand& c) { return c.name == name; });
    };
    for (const editor::GlossaryEntry& g : editor::glossary()) {
        if (!g.command) continue;
        CAPTURE(g.command);
        CHECK(has(g.command));
    }
    // The word an Unreal user types finds the Inspector first.
    const auto found = h.ed->find_commands("details", 5);
    REQUIRE_FALSE(found.empty());
    CHECK(found.front().name == "Coming from Unreal: Details is the Inspector");
    // An empty search does not list the glossary.
    for (const auto& c : h.ed->find_commands("", 500)) CHECK_FALSE(c.name.starts_with("Coming from "));
    // Running it opens the panel.
    h.ed->set_panel_open(editor::Panel::Inspector, false);
    CHECK(h.ed->run_command("Coming from Unreal: Details is the Inspector"));
    CHECK(h.ed->panel_open(editor::Panel::Inspector));
}

TEST_CASE("studio 3: Coming from adds the other engine's word to panel tooltips and is saved") {
    GAMUT_REQUIRE_GPU_OR_SKIP();
    Studio3 h;
    REQUIRE(h.init());
    CHECK(h.ed->panel_hint_for_user(editor::Panel::Inspector).find("called") == std::string::npos);
    h.ed->set_other_engine(editor::OtherEngine::Unreal);
    CHECK(h.ed->panel_hint_for_user(editor::Panel::Inspector).ends_with("(called Details in Unreal)"));
    CHECK(h.ed->panel_hint_for_user(editor::Panel::Hierarchy).ends_with("(called Outliner in Unreal)"));
    h.ed->set_other_engine(editor::OtherEngine::Godot);
    CHECK(h.ed->panel_hint_for_user(editor::Panel::Assets).ends_with("(called FileSystem in Godot)"));
    // Same word in both engines: no note.
    CHECK(h.ed->panel_hint_for_user(editor::Panel::Viewport).find("called") == std::string::npos);
}

TEST_CASE("studio 3: glossary lookups") {
    editor::OtherEngine e{};
    CHECK(editor::parse_other_engine("unreal", e));
    CHECK(e == editor::OtherEngine::Unreal);
    CHECK_FALSE(editor::parse_other_engine("cryengine", e));
    CHECK(std::string_view(editor::glossary_term("Prefab", editor::OtherEngine::Godot)) == "PackedScene");
    CHECK(std::string_view(editor::glossary_term("entity", editor::OtherEngine::Unity)) == "GameObject");
    CHECK(editor::glossary_term("Behaviour Tree Editor", editor::OtherEngine::Unity) == nullptr);
    CHECK(editor::glossary_term("Nope", editor::OtherEngine::Unreal) == nullptr);
}

TEST_CASE("studio 3: fine-tuning fields are marked advanced so the Inspector can fold them") {
    script::register_behaviour_components();
    const scene::ComponentSchema* pm = scene::find_schema("PlatformerMovement");
    REQUIRE(pm != nullptr);
    REQUIRE(pm->field("coyote_time") != nullptr);
    CHECK(pm->field("coyote_time")->advanced);
    CHECK(pm->field("jump_buffer")->advanced);
    CHECK_FALSE(pm->field("speed")->advanced); // everyday fields stay in view
    // Input actions are folded by name (`*_action`), not by the flag.
    CHECK_FALSE(pm->field("jump_action")->advanced);
}
