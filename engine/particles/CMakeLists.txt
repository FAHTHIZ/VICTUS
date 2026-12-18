# SPDX-License-Identifier: Apache-2.0
victus_add_module(particles
    SOURCES src/particles.cpp src/effects.cpp
    DEPS VICTUS::Scene VICTUS::Gameplay)
