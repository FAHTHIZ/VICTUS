# SPDX-License-Identifier: Apache-2.0
gamut_add_module(rhi
    SOURCES src/rhi_sdl.cpp src/rhi_gles.cpp
    DEPS GAMUT::Core GAMUT::Platform
    PRIVATE_DEPS SDL3::SDL3)
