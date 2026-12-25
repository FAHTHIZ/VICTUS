# SPDX-License-Identifier: Apache-2.0
gamut_add_module(gameplay
    SOURCES src/gameplay.cpp src/input_map.cpp src/save.cpp src/capture.cpp src/framework.cpp src/water.cpp src/queries.cpp src/sim_lod.cpp src/dialogue.cpp src/post_volume.cpp src/line_renderer.cpp src/spline.cpp src/data_table.cpp src/curve.cpp
    DEPS GAMUT::Scene)
