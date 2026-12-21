# SPDX-License-Identifier: Apache-2.0
# VICTUS MIMIC human generator: MakeHuman-compatible targets, macros and .mhm (ADR-0423).
victus_add_module(human
    SOURCES src/human.cpp src/gunzip.cpp src/rig.cpp src/proxy.cpp src/skin.cpp
    DEPS VICTUS::Core
    PRIVATE_DEPS victus_libdeflate)
