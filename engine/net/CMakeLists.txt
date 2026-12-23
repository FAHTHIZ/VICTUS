# SPDX-License-Identifier: Apache-2.0
gamut_add_module(net
    SOURCES src/transport.cpp src/secure.cpp src/session.cpp src/hitbox.cpp src/profile_link.cpp
    DEPS GAMUT::Scene GAMUT::Gameplay GAMUT::Physics
    PRIVATE_DEPS gamut_enet gamut_monocypher gamut_noise_c)
