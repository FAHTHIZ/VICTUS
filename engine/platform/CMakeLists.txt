# SPDX-License-Identifier: Apache-2.0
gamut_add_module(platform
    SOURCES src/platform.cpp src/gpu_capture.cpp
    DEPS GAMUT::Core
    PRIVATE_DEPS SDL3::SDL3)
# RenderDoc's in-application API header (MIT, header only; ADR-0979). RenderDoc itself is found
# at run time, never linked.
target_include_directories(gamut_platform SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/renderdoc)
target_link_libraries(gamut_platform PRIVATE ${CMAKE_DL_LIBS})
