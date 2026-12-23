# SPDX-License-Identifier: Apache-2.0
# Shared target configuration for Gamut-owned code (never applied to third-party code).
function(gamut_configure_target target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
        # Portable C APIs (fopen/getenv) are used deliberately; silence MSVC's *_s deprecation.
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
        if(GAMUT_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wno-missing-field-initializers)
        if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            target_compile_options(${target} PRIVATE -Wshadow=local)
        endif()
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(${target} PRIVATE -Wno-shadow-field-in-constructor -Wno-gnu-zero-variadic-macro-arguments)
        endif()
        if(GAMUT_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
    if(GAMUT_SANITIZE AND NOT MSVC)
        target_compile_options(${target} PRIVATE -fsanitize=${GAMUT_SANITIZE} -fno-omit-frame-pointer)
        target_link_options(${target} PRIVATE -fsanitize=${GAMUT_SANITIZE})
    endif()
    if(GAMUT_PCH)
        # The standard headers most Gamut files include (counted over engine/, editor/, tests/).
        # Only system headers: editing Gamut's own headers never invalidates the PCH.
        target_precompile_headers(${target} PRIVATE
            "$<$<COMPILE_LANGUAGE:CXX>:<algorithm>>" "$<$<COMPILE_LANGUAGE:CXX>:<array>>"
            "$<$<COMPILE_LANGUAGE:CXX>:<atomic>>" "$<$<COMPILE_LANGUAGE:CXX>:<chrono>>"
            "$<$<COMPILE_LANGUAGE:CXX>:<cmath>>" "$<$<COMPILE_LANGUAGE:CXX>:<cstdint>>"
            "$<$<COMPILE_LANGUAGE:CXX>:<cstring>>" "$<$<COMPILE_LANGUAGE:CXX>:<filesystem>>"
            "$<$<COMPILE_LANGUAGE:CXX>:<format>>" "$<$<COMPILE_LANGUAGE:CXX>:<functional>>"
            "$<$<COMPILE_LANGUAGE:CXX>:<map>>" "$<$<COMPILE_LANGUAGE:CXX>:<memory>>"
            "$<$<COMPILE_LANGUAGE:CXX>:<mutex>>" "$<$<COMPILE_LANGUAGE:CXX>:<optional>>"
            "$<$<COMPILE_LANGUAGE:CXX>:<span>>" "$<$<COMPILE_LANGUAGE:CXX>:<string>>"
            "$<$<COMPILE_LANGUAGE:CXX>:<string_view>>" "$<$<COMPILE_LANGUAGE:CXX>:<unordered_map>>"
            "$<$<COMPILE_LANGUAGE:CXX>:<variant>>" "$<$<COMPILE_LANGUAGE:CXX>:<vector>>")
    endif()
    if(GAMUT_LTO AND GAMUT_LTO_SUPPORTED)
        set_target_properties(${target} PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE ON
                                                   INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO ON)
    endif()
endfunction()

# Engine module layers (docs/ARCHITECTURE.md, "Module map"). A module may link only modules on a
# strictly lower layer, so dependencies always point down and cycles cannot form. Adding a module
# means adding it here; gamut_add_module fails the configure for an unknown module or an upward
# or sideways dependency.
set(GAMUT_MODULE_LAYERS
    core=0
    platform=1 ecs=1 shadercompiler=1 graph=1 text=1 human=1 anatomy=1 compute=1
    rhi=2 scene=2
    render=3 gameplay=3 world=3
    ui=4 physics=4 plugin=4 animation=4 particles=4 audio=4 gameui=4 groom=4
    navigation=5 traffic=5 tilemap=5 terrain=5 sequencer=5 net=5
    ai=6 assets=6 procgen=6
    script=7 library=7
    runtime=8 project=8
    player=9)

function(gamut_module_layer name out)
    foreach(entry ${GAMUT_MODULE_LAYERS})
        string(REPLACE "=" ";" kv "${entry}")
        list(GET kv 0 key)
        if(key STREQUAL "${name}")
            list(GET kv 1 value)
            set(${out} ${value} PARENT_SCOPE)
            return()
        endif()
    endforeach()
    set(${out} "" PARENT_SCOPE)
endfunction()

function(gamut_check_module_deps name)
    gamut_module_layer(${name} own)
    if(own STREQUAL "")
        message(FATAL_ERROR "engine module '${name}' has no layer in GAMUT_MODULE_LAYERS (cmake/GamutTargets.cmake)")
    endif()
    foreach(dep ${ARGN})
        if(dep MATCHES "^GAMUT::(.+)$")
            string(TOLOWER "${CMAKE_MATCH_1}" dep_name)
            gamut_module_layer(${dep_name} dep_layer)
            if(dep_layer STREQUAL "")
                message(FATAL_ERROR "engine module '${name}' links unknown module ${dep}")
            elseif(NOT dep_layer LESS own)
                message(FATAL_ERROR "engine module '${name}' (layer ${own}) must not link ${dep} (layer ${dep_layer}): "
                    "dependencies must point to a lower layer (docs/ARCHITECTURE.md, Module map)")
            endif()
        endif()
    endforeach()
endfunction()

# gamut_add_module(<name> SOURCES ... [DEPS ...] [PRIVATE_DEPS ...])
# Creates gamut_<name> with alias GAMUT::<Name>, public include dir engine/<name>/include.
function(gamut_add_module name)
    cmake_parse_arguments(ARG "" "" "SOURCES;DEPS;PRIVATE_DEPS" ${ARGN})
    gamut_check_module_deps(${name} ${ARG_DEPS} ${ARG_PRIVATE_DEPS})
    add_library(gamut_${name} STATIC ${ARG_SOURCES})
    string(SUBSTRING ${name} 0 1 first)
    string(TOUPPER ${first} first)
    string(SUBSTRING ${name} 1 -1 rest)
    add_library(GAMUT::${first}${rest} ALIAS gamut_${name})
    target_include_directories(gamut_${name} PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>)
    target_compile_features(gamut_${name} PUBLIC cxx_std_20)
    if(ARG_DEPS)
        target_link_libraries(gamut_${name} PUBLIC ${ARG_DEPS})
    endif()
    if(ARG_PRIVATE_DEPS)
        target_link_libraries(gamut_${name} PRIVATE ${ARG_PRIVATE_DEPS})
    endif()
    gamut_configure_target(gamut_${name})
endfunction()

# gamut_add_test(<name> SOURCES ... DEPS ... [NO_TEST])
# NO_TEST builds the executable without registering a CTest test (the caller registers filtered
# runs of it itself).
function(gamut_add_test name)
    cmake_parse_arguments(ARG "NO_TEST" "" "SOURCES;DEPS;LABELS" ${ARGN})
    add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE gamut_doctest_main ${ARG_DEPS})
    gamut_configure_target(${name})
    if(ARG_NO_TEST)
        return()
    endif()
    add_test(NAME ${name} COMMAND ${name})
    if(ARG_LABELS)
        set_tests_properties(${name} PROPERTIES LABELS "${ARG_LABELS}")
    endif()
endfunction()

# Windows: a GUI-subsystem executable (no console window when double-clicked; the console is
# re-attached when started from a terminal) with the Gamut icon (ADR-0433).
function(gamut_windows_gui_app target description)
    if(NOT WIN32)
        return()
    endif()
    set(_rc "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc")
    file(TO_CMAKE_PATH "${PROJECT_SOURCE_DIR}/assets/brand/gamut.ico" _ico)
    file(WRITE "${_rc}" "1 ICON \"${_ico}\"\n1 VERSIONINFO\nFILEVERSION ${PROJECT_VERSION_MAJOR},${PROJECT_VERSION_MINOR},${PROJECT_VERSION_PATCH},0\nPRODUCTVERSION ${PROJECT_VERSION_MAJOR},${PROJECT_VERSION_MINOR},${PROJECT_VERSION_PATCH},0\nBEGIN\n BLOCK \"StringFileInfo\"\n BEGIN\n  BLOCK \"040904B0\"\n  BEGIN\n   VALUE \"FileDescription\", \"${description}\"\n   VALUE \"ProductName\", \"Gamut\"\n   VALUE \"ProductVersion\", \"${PROJECT_VERSION}\"\n  END\n END\n BLOCK \"VarFileInfo\"\n BEGIN\n  VALUE \"Translation\", 0x409, 1200\n END\nEND\n")
    target_sources(${target} PRIVATE "${_rc}")
    set_target_properties(${target} PROPERTIES WIN32_EXECUTABLE ON)
    if(MSVC)
        target_link_options(${target} PRIVATE /ENTRY:mainCRTStartup) # keep int main()
    endif()
endfunction()
