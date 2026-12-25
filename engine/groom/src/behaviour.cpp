// SPDX-License-Identifier: Apache-2.0
// Gamut MIMIC Groom hair behaviour (ADR-1109).
#include "gamut/groom/behaviour.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace gamut::groom {
namespace {

constexpr std::array<std::string_view, 8> kTypes{"fine_straight", "straight", "wavy", "curly", "coily", "beard", "brows", "lashes"};

float clamp01(float x) noexcept { return std::clamp(std::isfinite(x) ? x : 0.0f, 0.0f, 1.0f); }

} // namespace

std::string_view hair_type_name(HairType t) noexcept {
    const auto i = static_cast<std::size_t>(t);
    return i < kTypes.size() ? kTypes[i] : std::string_view{"?"};
}

bool parse_hair_type(std::string_view name, HairType& t) noexcept {
    for (std::size_t i = 0; i < kTypes.size(); ++i)
        if (kTypes[i] == name) {
            t = static_cast<HairType>(i);
            return true;
        }
    return false;
}

HairType classify(const Style& s) noexcept {
    if (!(s.curl_radius > 0) || !(s.curl_frequency > 0)) return s.root_width < 0.00007f ? HairType::FineStraight : HairType::Straight;
    // Curl diameter in millimetres (type 2 waves > 20 mm, type 3 curls 5-20 mm, type 4 coils < 5 mm).
    const float d = 2000.0f * s.curl_radius;
    if (d < 5.0f) return HairType::Coily;
    if (d < 20.0f) return HairType::Curly;
    return HairType::Wavy;
}

SimSettings behaviour_preset(HairType type, float length) {
    SimSettings s;
    length = std::clamp(std::isfinite(length) ? length : 0.1f, 0.005f, 1.5f);
    // 0 for a 5 cm crop, 1 for 50 cm hair.
    const float l = std::clamp((length - 0.05f) / 0.45f, 0.0f, 1.0f);
    switch (type) {
    case HairType::FineStraight:
        s.local_stiffness = 0.22f;
        s.global_stiffness = 0.012f;
        s.damping = 1.8f;
        s.drag = 2.6f;
        s.hair_friction = 0.03f;
        s.follow = 0.2f;
        break;
    case HairType::Straight: break;
    case HairType::Wavy:
        s.local_stiffness = 0.38f;
        s.hair_friction = 0.08f;
        s.damping = 2.8f;
        break;
    case HairType::Curly:
        // Ringlets are springs: stiff bends, strong friction between neighbours, more air drag.
        s.local_stiffness = 0.55f;
        s.global_stiffness = 0.03f;
        s.hair_friction = 0.16f;
        s.damping = 3.2f;
        s.drag = 2.8f;
        s.follow = 0.3f;
        break;
    case HairType::Coily:
        s.local_stiffness = 0.7f;
        s.global_stiffness = 0.06f;
        s.global_tip = 0.45f;
        s.hair_friction = 0.3f;
        s.damping = 4.0f;
        s.drag = 3.2f;
        s.follow = 0.45f;
        break;
    case HairType::Beard:
        s.local_stiffness = 0.6f;
        s.global_stiffness = 0.15f;
        s.global_tip = 0.5f;
        s.damping = 4.0f;
        s.follow = 0.6f;
        s.hair_friction = 0.1f;
        break;
    case HairType::Brows:
    case HairType::Lashes:
        s.kinematic = true;
        s.follow = 1.0f;
        return s;
    }
    // Length: long hair bends more per segment (the rest bend is spread over more length), swings
    // longer (less damping), is held less at the root and needs one more iteration to stay
    // inextensible; a crop barely moves.
    const float soft = 1.0f - 0.35f * l;
    s.local_stiffness = std::clamp(s.local_stiffness * soft + 0.25f * (1.0f - l) * (1.0f - s.local_stiffness), 0.0f, 1.0f);
    s.global_stiffness = std::clamp(s.global_stiffness * (1.0f + 2.0f * (1.0f - l)) * (1.0f - 0.4f * l), 0.0f, 1.0f);
    s.damping *= 1.0f - 0.25f * l;
    s.follow = std::clamp(s.follow + 0.25f * (1.0f - l), 0.0f, 1.0f);
    if (l > 0.5f) ++s.iterations;
    return s;
}

SimSettings wet(SimSettings s, float wetness) {
    const float w = clamp01(wetness);
    if (w == 0.0f) return s;
    // Mass up to about 2x would halve air drag (an acceleration), but the same drag term is the
    // groom's air damping, and halving it lets soaked hair keep swinging; it drops by a quarter,
    // so wind moves wet hair less, and the viscous damping below takes over.
    s.drag /= 1.0f + 0.3f * w;
    // Heavier hair is held less at the root relative to its weight, so it hangs lower. The bend
    // (local) stiffness is left alone: at 0.6x the tips keep moving for over a second after a
    // head move (ADR-1109).
    s.global_stiffness = std::clamp(s.global_stiffness * (1.0f - 0.5f * w), 0.0f, 1.0f);
    // Water films between strands are viscous: wet hair swings sluggishly and does not bounce.
    s.damping *= 1.0f + 1.5f * w;
    // Capillary bridges bind neighbours: the strands move together as wet locks.
    s.hair_friction = std::clamp(s.hair_friction + std::max(0.0f, 0.15f - s.hair_friction) * w, 0.0f, 1.0f);
    s.wind_turbulence *= 1.0f - 0.5f * w;
    return s;
}

Style wet(Style s, float wetness) {
    const float w = clamp01(wetness);
    if (w == 0.0f) return s;
    // Capillary bridges bind strands into a few thick clumps that start near the root.
    s.clump = s.clump + (0.92f - s.clump) * w;
    s.clump_shape = s.clump_shape + (0.6f - s.clump_shape) * w;
    s.frizz *= 1.0f - 0.85f * w;
    // Heavier hair lies flat and hangs: less lift, more droop.
    s.lift *= 1.0f - 0.7f * w;
    s.droop += 0.45f * w;
    // Curls stretch out under the water's weight (loosen and lengthen), but keep their pattern.
    s.curl_radius *= 1.0f - 0.35f * w;
    s.curl_frequency *= 1.0f - 0.25f * w;
    s.root_color = wet_color(s.root_color, w);
    s.tip_color = wet_color(s.tip_color, w);
    return s;
}

fibre::Params wet(fibre::Params p, float wetness) {
    const float w = clamp01(wetness);
    if (w == 0.0f) return p;
    // The film is smooth: sharper highlights, the cuticle tilt hidden, a narrower azimuthal spread.
    p.beta_m = std::max(0.05f, p.beta_m * (1.0f - 0.45f * w));
    p.beta_n = std::max(0.1f, p.beta_n * (1.0f - 0.3f * w));
    p.alpha *= 1.0f - 0.6f * w;
    // Water (n 1.33) between air and keratin lowers the keratin interface contrast.
    p.eta = p.eta + (1.42f - p.eta) * w;
    return p;
}

math::Vec3 wet_color(math::Vec3 c, float wetness) noexcept {
    const float w = clamp01(wetness);
    const auto one = [&](float x) {
        x = std::clamp(x, 0.0f, 1.0f);
        // Albedo raised to a power above 1 (dark hair barely changes, light hair darkens most),
        // then a small overall loss to the film.
        return std::pow(x, 1.0f + 0.6f * w) * (1.0f - 0.12f * w);
    };
    return {one(c.x), one(c.y), one(c.z)};
}

float dry(float wetness, float seconds, float tau) noexcept {
    const float w = clamp01(wetness);
    if (!(tau > 0)) return 0.0f;
    if (!(seconds > 0)) return w;
    return w * std::exp(-seconds / tau);
}

namespace {
constexpr std::array<std::string_view, 8> kCurl{"I", "II", "III", "IV", "V", "VI", "VII", "VIII"};
constexpr float kTau = 6.28318530718f;
} // namespace

std::string_view curl_type_name(CurlType t) noexcept {
    const auto i = static_cast<std::size_t>(t);
    return i < kCurl.size() ? kCurl[i] : std::string_view{"?"};
}

bool parse_curl_type(std::string_view name, CurlType& t) noexcept {
    for (std::size_t i = 0; i < kCurl.size(); ++i)
        if (kCurl[i] == name) {
            t = static_cast<CurlType>(i);
            return true;
        }
    return false;
}

CurlMeasure curl_measure(CurlType t) noexcept {
    switch (t) {
    case CurlType::I: return {0.0f, 1.0f};
    case CurlType::II: return {0.080f, 1.04f};
    case CurlType::III: return {0.042f, 1.12f};
    case CurlType::IV: return {0.020f, 1.35f};
    case CurlType::V: return {0.009f, 2.2f};
    case CurlType::VI: return {0.005f, 3.6f};
    case CurlType::VII: return {0.0035f, 6.5f};
    case CurlType::VIII: return {0.0022f, 9.0f};
    }
    return {};
}

CurlType curl_type_of(CurlMeasure m) noexcept {
    const float cd = m.curve_diameter;
    if (!(cd > 0) || cd > 0.108f || !(m.curl_index > 1.0f)) return CurlType::I;
    if (cd > 0.057f) return CurlType::II;
    if (cd > 0.031f) return CurlType::III;
    if (cd > 0.012f) return CurlType::IV;
    // Below 1.2 cm the published tree splits on i, then on the wave count, which the groom's
    // regular helix does not carry; tighter curves stand in for more waves.
    if (m.curl_index < 5.9f) return cd > 0.0065f ? CurlType::V : CurlType::VI;
    return cd > 0.0028f ? CurlType::VII : CurlType::VIII;
}

float apply_curl(Style& style, CurlMeasure m, float points_per_turn) {
    const float cd = std::isfinite(m.curve_diameter) ? m.curve_diameter : 0.0f;
    const float i = std::isfinite(m.curl_index) ? std::max(m.curl_index, 1.0f) : 1.0f;
    if (!(cd > 0) || !(i > 1.0f + 1e-5f)) {
        style.curl_radius = 0, style.curl_frequency = 0;
        return 0.0f;
    }
    const float q = i * i - 1.0f;
    const float r = cd * q / (2.0f * i * i), c = cd * std::sqrt(q) / (2.0f * i * i);
    style.curl_radius = r;
    style.curl_frequency = 1.0f / (kTau * c);
    const float turns = style.curl_frequency * std::max(style.length, 0.0f);
    const float want = std::ceil(turns * std::clamp(std::isfinite(points_per_turn) ? points_per_turn : 8.0f, 3.0f, 64.0f));
    // Render strands carry the curl (ADR-1120); guides keep their resolution for the simulation.
    const std::uint32_t segs = std::max(strand_segments(style), static_cast<std::uint32_t>(std::clamp(want, 1.0f, static_cast<float>(kMaxRenderSegments))));
    style.render_segments = segs > style.segments ? segs : 0;
    return turns > 0 ? static_cast<float>(strand_segments(style)) / turns : 0.0f;
}

float natural_flatness(CurlType t) noexcept {
    switch (t) {
    case CurlType::II: return 0.85f;
    case CurlType::III: return 0.65f;
    case CurlType::IV: return 0.35f;
    default: return 0.0f;
    }
}

CurlMeasure curl_measure(const Style& style) noexcept {
    const float r = style.curl_radius, f = style.curl_frequency;
    if (!(r > 0) || !(f > 0)) return {};
    const float c = 1.0f / (kTau * f);
    return {2.0f * (r * r + c * c) / r, std::sqrt(r * r + c * c) / c};
}

} // namespace gamut::groom
