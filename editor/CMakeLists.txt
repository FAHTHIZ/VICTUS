# SPDX-License-Identifier: Apache-2.0
# Editor core is a library so tests and tools can drive it without a window.
add_library(victus_editor_core STATIC
    src/undo.cpp
    src/redraw.cpp
    src/code_editor.cpp
    src/code_editor_actions.cpp
    src/editor.cpp
    src/panels.cpp
    src/network_panel.cpp
    src/profiler_panel.cpp
    src/command_palette.cpp
    src/autosave.cpp
    src/selection.cpp
    src/component_clipboard.cpp
    src/material_panel.cpp
    src/graph_panel.cpp
    src/sprite_sheets.cpp
    src/model_import.cpp
    src/tilemaps.cpp
    src/terrain_tools.cpp
    src/ai_debugger.cpp
    src/animation_panel.cpp
    src/effect_preview.cpp src/ik_tools.cpp src/controller_editor.cpp
    src/sequencer_panel.cpp
    src/video_export.cpp
    src/editor_clients.cpp
    src/gizmo.cpp
    src/gizmo_tool.cpp
    src/thumbnails.cpp
    src/widgets.cpp
    src/widgets_v2.cpp
    src/studio_shell.cpp
    src/studio_place.cpp
    src/studio_systems.cpp
    src/studio_environment.cpp
    src/studio_audio.cpp
    src/studio_world.cpp
    src/studio_character.cpp
    src/hair_panel.cpp
    src/face_panel.cpp
    src/navigation_panel.cpp
    src/prefab_stage.cpp
    src/physics_panel.cpp
    src/gameplay_panel.cpp
    src/vcs_panel.cpp
    src/frame_debugger.cpp
    src/shortcuts.cpp
    src/shortcut_editor.cpp
    src/launcher.cpp
    src/workspace.cpp
    src/problems.cpp
    src/script_debugger.cpp
    src/camera_bookmarks.cpp
    src/scene_visibility.cpp
    src/string_tables_panel.cpp
    src/preferences_window.cpp
    src/hierarchy_search.cpp
    src/game_view.cpp
    src/console_commands.cpp
    src/export_dialog.cpp
    src/scene_versions.cpp
    src/lighting_bake.cpp
    src/diagnostics_dialog.cpp
    src/console.cpp
    src/assets_panel.cpp
    src/import_files.cpp
    src/import_queue_panel.cpp
    src/plugins_panel.cpp
    src/ui_editor.cpp
    src/add_component.cpp
    src/roles.cpp
    src/lessons.cpp
    src/demo_script.cpp
    src/guide.cpp
    src/ragdoll_tools.cpp
    src/foot_tools.cpp
    src/skeleton_tools.cpp
    src/vehicle_tools.cpp
    src/safe_mode.cpp
    src/asset_store.cpp
    src/asset_refs.cpp
    src/asset_selection.cpp
    src/asset_labels.cpp
    src/bt_document.cpp
    src/bt_editor.cpp)
add_library(VICTUS::EditorCore ALIAS victus_editor_core)

# Template preview pictures for the New Project page (captured with `victus run --screenshot`,
# see editor/data/template_previews/README.md), embedded like the starter characters (ADR-0069).
if(MSVC)
    set(_victus_preview_mode hex)
else()
    set(_victus_preview_mode incbin)
endif()
set(_victus_previews ${CMAKE_CURRENT_SOURCE_DIR}/data/template_previews)
foreach(_t 3d 2d nocode nocode3d hybrid simulation multiplayer horror firstperson bodycam)
    set(_out ${CMAKE_CURRENT_BINARY_DIR}/generated/template_preview_${_t}.cpp)
    add_custom_command(OUTPUT ${_out}
        COMMAND ${CMAKE_COMMAND} -DINPUT=${_victus_previews}/${_t}.jpg -DOUTPUT=${_out}
                -DSYMBOL=kPreview_${_t} -DNAMESPACE=victus::editor::embedded -DMODE=${_victus_preview_mode}
                -P ${PROJECT_SOURCE_DIR}/cmake/EmbedBinary.cmake
        DEPENDS ${_victus_previews}/${_t}.jpg ${PROJECT_SOURCE_DIR}/cmake/EmbedBinary.cmake
        COMMENT "Embedding template preview ${_t}.jpg"
        VERBATIM)
    set_source_files_properties(${_out} PROPERTIES OBJECT_DEPENDS ${_victus_previews}/${_t}.jpg)
    target_sources(victus_editor_core PRIVATE ${_out})
endforeach()
# The VICTUS mark beside the wordmark on the start screen (rendered from assets/brand/victus-mark.svg).
set(_victus_vix ${CMAKE_CURRENT_SOURCE_DIR}/data/brand/victus_mark.png)
set(_out ${CMAKE_CURRENT_BINARY_DIR}/generated/mascot_vix.cpp)
add_custom_command(OUTPUT ${_out}
    COMMAND ${CMAKE_COMMAND} -DINPUT=${_victus_vix} -DOUTPUT=${_out}
            -DSYMBOL=kMascot_vix -DNAMESPACE=victus::editor::embedded -DMODE=${_victus_preview_mode}
            -P ${PROJECT_SOURCE_DIR}/cmake/EmbedBinary.cmake
    DEPENDS ${_victus_vix} ${PROJECT_SOURCE_DIR}/cmake/EmbedBinary.cmake
    COMMENT "Embedding brand mark victus_mark.png"
    VERBATIM)
set_source_files_properties(${_out} PROPERTIES OBJECT_DEPENDS ${_victus_vix})
target_sources(victus_editor_core PRIVATE ${_out})
target_include_directories(victus_editor_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(victus_editor_core PUBLIC VICTUS::Scene VICTUS::Project VICTUS::Runtime VICTUS::Ui VICTUS::Gameplay VICTUS::Player VICTUS::Script VICTUS::Physics VICTUS::Audio VICTUS::Net VICTUS::Tilemap VICTUS::Library)
victus_configure_target(victus_editor_core)

add_executable(victus_editor app/main.cpp)
target_link_libraries(victus_editor PRIVATE victus_editor_core VICTUS::Platform)
# Development builds find the bundled samples in the source tree (VICTUS_SAMPLES_DIR overrides).
target_compile_definitions(victus_editor PRIVATE VICTUS_SOURCE_SAMPLES_DIR="${PROJECT_SOURCE_DIR}/samples")
victus_configure_target(victus_editor)
victus_windows_gui_app(victus_editor "VICTUS Studio")
