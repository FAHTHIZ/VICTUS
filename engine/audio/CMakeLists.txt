# SPDX-License-Identifier: Apache-2.0
victus_add_module(audio
    SOURCES src/audio.cpp src/mix.cpp src/acoustics.cpp src/reverb.cpp src/voice_fx.cpp src/binaural.cpp src/microphone.cpp
    DEPS VICTUS::Scene VICTUS::Gameplay
    PRIVATE_DEPS victus_miniaudio)
