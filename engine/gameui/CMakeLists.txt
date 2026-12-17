# SPDX-License-Identifier: Apache-2.0
victus_add_module(gameui
    SOURCES src/gameui.cpp src/localization.cpp src/plural.cpp
    DEPS VICTUS::Scene VICTUS::Gameplay)
