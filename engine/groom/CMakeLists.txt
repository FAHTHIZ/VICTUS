# SPDX-License-Identifier: Apache-2.0
gamut_add_module(groom
    SOURCES src/groom.cpp src/simulation.cpp src/binding.cpp src/component.cpp
    DEPS GAMUT::Core GAMUT::Scene)
