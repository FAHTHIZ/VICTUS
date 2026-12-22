# SPDX-License-Identifier: Apache-2.0
gamut_add_module(platform
    SOURCES src/platform.cpp
    DEPS GAMUT::Core
    PRIVATE_DEPS SDL3::SDL3)
