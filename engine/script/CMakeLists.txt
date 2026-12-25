# SPDX-License-Identifier: Apache-2.0
gamut_add_module(script
    SOURCES
        src/script.cpp
        src/analysis.cpp
        src/navigation.cpp
        src/api.cpp
        src/script_lua.cpp
        src/debugger.cpp
        src/dap.cpp
        src/bind_scene.cpp
        src/bind_physics.cpp
        src/bind_render.cpp
        src/bind_cvar.cpp
        src/bind_mesh.cpp
        src/bind_net.cpp
        src/bind_world.cpp
        src/bind_audio.cpp
        src/bind_save.cpp
        src/bind_bridge.cpp
        src/bind_gameplay.cpp
        src/behaviours.cpp
        src/test_harness.cpp
    DEPS GAMUT::Graph GAMUT::Scene GAMUT::Gameplay GAMUT::Physics GAMUT::Audio GAMUT::Animation GAMUT::Particles GAMUT::Gameui GAMUT::Navigation GAMUT::Ai GAMUT::Sequencer GAMUT::Net GAMUT::Tilemap GAMUT::Terrain GAMUT::World GAMUT::Traffic
    PRIVATE_DEPS Luau.VM Luau.Compiler Luau.Ast)
