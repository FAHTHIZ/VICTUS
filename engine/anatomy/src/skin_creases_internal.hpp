// SPDX-License-Identifier: Apache-2.0
// MIMIC skin creases, veins and moles (ADR-0697): the fine body detail a skin scan shows that the
// vertex spacing cannot carry. Flexion creases (wrist, palm, fingers, inner elbow, back of the knee,
// front of the ankle), loose-skin wrinkles over the extended joints (finger knuckles, elbow, knee),
// neck lines, superficial veins (back of the hand, inner forearm and elbow, top of the foot) and
// moles. Everything is placed from the body's own joints and gated per texel by its skin weights,
// so a hand resting by the thigh never paints onto the leg. Used by the skin bake (mimic_skin.cpp).
#pragma once
#include "gamut/anatomy/anatomy.hpp"
#include "gamut/core/math.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace gamut::anatomy::detail {

// Skin-weight sums per region, per vertex (interpolated across a triangle in the bake).
struct CreaseGate {
    std::array<float, 2> hand{}, forearm{}, upper{}, thigh{}, shin{}, foot{}; // [0] the body's left (+x)
    float neck{0};
};

struct SkinCreases {
    struct Finger {
        std::array<math::Vec3, 4> j{}; // base knuckle (MCP), middle (PIP), end (DIP) joints and the tip
        math::Vec3 pad{};              // the palmar direction (towards the finger pad)
        bool thumb{false};
    };
    struct Side {
        bool ok{false};
        math::Vec3 shoulder{}, elbow{}, wrist{}, hip{}, knee{}, ankle{}, toe{};
        math::Vec3 elbow_back{}, palm_n{};               // olecranon direction; palm normal (palmar side)
        math::Vec3 hand_o{}, hand_a{}, hand_l{};         // palm frame: wrist joint, towards the fingers, towards the index
        float hand_len{0}, hand_half{0};                 // wrist to middle MCP; half the index-to-pinky MCP spacing
        std::array<Finger, 5> fingers{};                 // thumb, index, middle, ring, pinky
    };
    bool ok{false};
    float mm{0.001f};
    std::uint32_t seed{1};
    float strength{1};     // SkinLook::creases: crease and vein depth
    float mole_density{1}; // SkinLook::moles
    std::array<Side, 2> side{};
    math::Vec3 neck{}, chin{};
};

[[nodiscard]] SkinCreases skin_creases(const Body& b, float mm, std::uint64_t seed);
[[nodiscard]] std::vector<CreaseGate> crease_gates(const Body& b);

struct CreaseSample {
    float height{0}; // metres, negative in a groove
    float groove{0}; // 0..1: how deep in a crease (darkening)
    float vein{0};   // 0..1 superficial vein cover
    float mole{0};   // 0..1 mole cover
};
// `footprint`: metres per texel (grooves narrower than ~1.2 texels widen and get shallower).
[[nodiscard]] CreaseSample crease_sample(const SkinCreases& c, const CreaseGate& g, math::Vec3 p, math::Vec3 n,
                                         float footprint);

} // namespace gamut::anatomy::detail
