# SPDX-License-Identifier: Apache-2.0
victus_add_module(terrain
    SOURCES src/heightfield.cpp src/heightmap_io.cpp src/terrain.cpp src/brush.cpp src/foliage.cpp src/runtime_edit.cpp
    DEPS VICTUS::Scene VICTUS::Gameplay VICTUS::Physics)
# heightmap_io.cpp keeps file-local (static) stb_image/stb_image_write copies.
target_include_directories(victus_terrain PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb)
