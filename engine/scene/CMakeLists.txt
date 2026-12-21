# SPDX-License-Identifier: Apache-2.0
victus_add_module(scene
    SOURCES
        src/merge.cpp
        src/prefab.cpp
        src/reflect.cpp
        src/scene.cpp
    DEPS VICTUS::Ecs)
