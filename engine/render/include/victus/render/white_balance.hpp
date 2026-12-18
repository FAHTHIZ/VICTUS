// SPDX-License-Identifier: Apache-2.0
// Camera white balance (ADR-0403): the colour temperature that is rendered as neutral white.
// A scene lit by 2700 K bulbs and shown with a 6500 K (daylight) balance is a uniform orange;
// a camera, a film stock or an eye adapted to the room balances part of that cast away, so warm
// light still reads warm and cold light reads blue. This is a Bradford (von Kries in sharpened
// cone space) chromatic adaptation from the white of a Planckian radiator at `kelvin`, moved
// off the locus by `tint`, to the sRGB white (D65), expressed as a 3x3 matrix in linear Rec.709.
#pragma once

#include <array>

namespace victus::render {

// Row-major 3x3 matrix in linear Rec.709 / sRGB primaries: out = m * in.
using WhiteBalanceMatrix = std::array<float, 9>;

// kelvin: the temperature shown as white, clamped to [1667, 25000]; 6500 is exactly the identity
// (the renderer's old path). tint: -1..1, positive removes green (the image goes magenta), as in
// photo editors; 1 is a Duv shift of 0.02 on the CIE 1960 diagram.
[[nodiscard]] WhiteBalanceMatrix white_balance_matrix(float kelvin, float tint) noexcept;

// True when the matrix is the identity (white_balance 6500 and tint 0): the pass skips it.
[[nodiscard]] bool white_balance_is_identity(float kelvin, float tint) noexcept;

// CIE 1931 xy chromaticity of a Planckian radiator (Kim et al. 2002 cubic fit, 1667-25000 K).
[[nodiscard]] std::array<float, 2> planckian_xy(float kelvin) noexcept;

} // namespace victus::render
