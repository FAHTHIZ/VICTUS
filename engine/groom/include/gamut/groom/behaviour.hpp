// SPDX-License-Identifier: Apache-2.0
// Gamut MIMIC Groom hair behaviour (ADR-1109): physical presets per hair type and length, and a
// wetness model that changes how hair moves (heavier, clinging, clumped, less springy), how it is
// shaped (clumps from the root, curls loosen and lengthen, no frizz) and how it looks (darker,
// glossier: the water film smooths the cuticle). One value drives all three, so a character can
// walk out of the rain and dry over time.
#pragma once
#include "gamut/groom/fibre_bsdf.hpp"
#include "gamut/groom/groom.hpp"
#include "gamut/groom/simulation.hpp"

#include <cstdint>
#include <string_view>

namespace gamut::groom {

enum class HairType : std::uint8_t {
    FineStraight, // fine East Asian or Nordic straight hair: light, flowing, little friction
    Straight,
    Wavy,
    Curly,        // springy ringlets: stiffer bends, more hair-hair friction
    Coily,        // tight coils: holds its shape as a mass, high friction, little swing
    Beard,
    Brows,        // short and stiff: kinematic
    Lashes,
};

[[nodiscard]] std::string_view hair_type_name(HairType t) noexcept;
[[nodiscard]] bool parse_hair_type(std::string_view name, HairType& t) noexcept;
// The type a Style's curl suggests (no curl: Straight; loose waves: Wavy; tight: Curly or Coily).
[[nodiscard]] HairType classify(const Style& style) noexcept;

// Simulation settings for a hair type at a typical guide length (metres). Longer hair is softer
// per segment, swings more and gets an extra iteration; short hair is stiffer and follows the head
// more. The values are starting points that read like the reference type on a head shake.
[[nodiscard]] SimSettings behaviour_preset(HairType type, float length);

// Measured curl (ADR-1119). The eight hair shape types of De La Mettrie et al. (2007, Human
// Biology 79(3)), classified from 1 442 people in 18 countries without reference to ethnicity, by
// curve diameter CD (the tightest curve of a 6 cm hair, laid free) and curl index i (its stretched
// length over the length it spans at rest). Types I-IV are told apart by CD (I > 10.8 cm,
// II 5.7-10.8, III 3.1-5.7, IV 1.2-3.1 cm); V-VIII all curl tighter than 1.2 cm and are told apart
// by i and the wave count (V and VI below i = 5.9).
enum class CurlType : std::uint8_t { I, II, III, IV, V, VI, VII, VIII };
struct CurlMeasure {
    float curve_diameter{0}; // metres; 0 = straight
    float curl_index{1};     // >= 1
};
[[nodiscard]] std::string_view curl_type_name(CurlType t) noexcept; // "I" .. "VIII"
[[nodiscard]] bool parse_curl_type(std::string_view name, CurlType& t) noexcept;
// A representative measure inside each type's published range (the CD bounds above; i chosen
// within the V-VI / VII-VIII split, not a published mean).
[[nodiscard]] CurlMeasure curl_measure(CurlType t) noexcept;
// The type of a measure, by the published CD cuts and, below 1.2 cm, the i split.
[[nodiscard]] CurlType curl_type_of(CurlMeasure m) noexcept;
// The groom's curl is a helix of radius R and axial pitch p about each strand's path. Its
// curvature diameter is 2 (R^2 + c^2) / R with c = p / 2 pi, and its arc length per unit of path
// sqrt((2 pi R)^2 + p^2) / p, so a measure maps to R = CD (i^2 - 1) / (2 i^2) and
// c = CD sqrt(i^2 - 1) / (2 i^2). Writes curl_radius and curl_frequency (turns per metre of path)
// and raises the render strands' segments (`render_segments`, ADR-1120) so a turn gets at least
// `points_per_turn` points, up to kMaxRenderSegments; the guides keep `segments`. Returns the points
// per turn the strands get: below about 6 a curl is undersampled (the tightest types past about
// 2-5 cm; shorten the hair or accept a looser look).
float apply_curl(Style& style, CurlMeasure m, float points_per_turn = 8.0f);
inline float apply_curl(Style& style, CurlType t, float points_per_turn = 8.0f) { return apply_curl(style, curl_measure(t), points_per_turn); }
// Typical flatness of each type's curl (ADR-1124; Style::curl_flatness): waves (II-IV) are mostly
// planar S-shapes and coils (V-VIII) round. Estimates for a natural look, not measurements; the
// measure apply_curl matches is the helix's, so set the flatness after it.
[[nodiscard]] float natural_flatness(CurlType t) noexcept;
// The measure a style's curl produces (the inverse of apply_curl).
[[nodiscard]] CurlMeasure curl_measure(const Style& style) noexcept;

// Wetness in 0..1 (0 dry, 1 soaked). Water roughly doubles hair mass at saturation (hair takes up
// about 30 % of its weight and holds about as much again on the surface), capillary bridges bind
// strands into clumps, and the film smooths the cuticle.
[[nodiscard]] SimSettings wet(SimSettings settings, float wetness);
[[nodiscard]] Style wet(Style style, float wetness);
[[nodiscard]] fibre::Params wet(fibre::Params params, float wetness);
// Linear albedo of wet hair: water fills the gaps between fibres and raises internal scattering
// paths, so it darkens (about 0.6x at mid albedo when soaked) more than it changes hue.
[[nodiscard]] math::Vec3 wet_color(math::Vec3 linear, float wetness) noexcept;

// Drying: wetness after `seconds` (exponential, time constant `tau` seconds; 0 dries at once).
[[nodiscard]] float dry(float wetness, float seconds, float tau = 600.0f) noexcept;

} // namespace gamut::groom
