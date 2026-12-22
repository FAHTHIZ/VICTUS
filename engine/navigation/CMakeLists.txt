# SPDX-License-Identifier: Apache-2.0
gamut_add_module(navigation
    SOURCES src/navigation.cpp src/grid2d.cpp src/avoidance2d.cpp
    DEPS GAMUT::Scene GAMUT::Gameplay GAMUT::Physics
    PRIVATE_DEPS gamut_recast)
