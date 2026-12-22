# SPDX-License-Identifier: Apache-2.0
gamut_add_module(ai
    SOURCES src/behavior_tree.cpp src/ai.cpp src/query.cpp
    DEPS GAMUT::Scene GAMUT::Gameplay GAMUT::Physics GAMUT::Navigation)
