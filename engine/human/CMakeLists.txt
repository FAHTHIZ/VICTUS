# SPDX-License-Identifier: Apache-2.0
# Gamut MIMIC human generator: MakeHuman-compatible targets, macros and .mhm (ADR-0423).
gamut_add_module(human
    SOURCES src/human.cpp src/gunzip.cpp src/rig.cpp src/proxy.cpp src/skin.cpp
    DEPS GAMUT::Core
    PRIVATE_DEPS gamut_libdeflate)
