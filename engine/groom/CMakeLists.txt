# SPDX-License-Identifier: Apache-2.0
victus_add_module(groom
    SOURCES src/groom.cpp src/simulation.cpp src/component.cpp
    DEPS VICTUS::Core VICTUS::Scene)
