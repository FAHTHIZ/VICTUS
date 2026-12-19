// SPDX-License-Identifier: Apache-2.0
// A saved audio mix (ADR-0458): every bus's volume, mute, low-pass, reverb send and ducking plus
// the shared reverb, as the Studio's Audio Mixer shows them. Projects keep one in the "audio"
// section of victus.project; the player applies it at start and after every scene change (where
// AudioEngine::stop_all clears the bus effects), and the Studio applies it on open and after Play.
#pragma once
#include "victus/audio/audio.hpp"
#include "victus/core/json.hpp"

#include <array>

namespace victus::audio {

struct BusMix {
    float volume{1.0f};
    bool muted{false};
    float lowpass{0.0f};     // Hz, 0 = off
    float reverb_send{0.0f}; // ignored for Master
    DuckSettings duck{};
};

struct Mix {
    std::array<BusMix, kBusCount> buses{};
    float reverb_decay{0.7f};
    float reverb_damping{0.25f};
};

[[nodiscard]] Mix capture_mix(const AudioEngine& engine);
void apply_mix(AudioEngine& engine, const Mix& mix);
// {"buses": {"music": {"volume": 0.8, "duck": {"trigger": "voice", "depth": 0.5}}, ...},
//  "reverb": {"decay": 0.7, "damping": 0.25}}. Only values that differ from the defaults are
// written; missing keys read as defaults, so an empty object is the default mix.
[[nodiscard]] json::Value mix_to_json(const Mix& mix);
[[nodiscard]] Result<Mix> mix_from_json(const json::Value& v);

} // namespace victus::audio
