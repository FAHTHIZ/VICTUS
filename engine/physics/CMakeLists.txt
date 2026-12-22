# SPDX-License-Identifier: Apache-2.0
gamut_add_module(physics
    SOURCES src/components.cpp src/physics.cpp src/polygon.cpp src/jolt_world.cpp src/box2d_world.cpp src/ragdoll.cpp src/destruction.cpp src/vehicle_setup.cpp src/cloth.cpp src/convex_decomposition.cpp
    DEPS GAMUT::Scene GAMUT::Gameplay
    PRIVATE_DEPS Jolt box2d gamut_vhacd)
