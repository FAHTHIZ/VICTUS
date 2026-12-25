# SPDX-License-Identifier: Apache-2.0
# A game that embeds Gamut with add_subdirectory (docs/BUILDING.md, "Using Gamut from your own
# CMake project"). CI configures and builds it to keep that path working:
#   cmake -S tests/embed -B build-embed -DGAMUT_DIR=$PWD -DGAMUT_MODULES=physics
cmake_minimum_required(VERSION 3.24)
project(GamutEmbedExample LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)

set(GAMUT_DIR "${CMAKE_CURRENT_LIST_DIR}/../.." CACHE PATH "Gamut source tree")
add_subdirectory("${GAMUT_DIR}" gamut)

# As a subproject Gamut builds its libraries only: no tests, samples, benchmarks or tools.
foreach(t gamut_core_tests gamut_physics_tests gamut_cli gamut_editor)
    if(TARGET ${t})
        message(FATAL_ERROR "embedded Gamut defined ${t}; tests and tools must default to OFF in a subproject")
    endif()
endforeach()

add_executable(embed_game main.cpp)
target_link_libraries(embed_game PRIVATE GAMUT::Physics)
