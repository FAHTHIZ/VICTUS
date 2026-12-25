// SPDX-License-Identifier: Apache-2.0
//
// Gamut Studio design tokens: the single source of colour, spacing, radius and
// type-scale values for every editor and in-engine debug surface. UI code must
// use these (or `tone()`) instead of literal ImVec4 colours so the whole Studio
// stays visually consistent and contrast can be verified in one place.
#pragma once

#include <imgui.h>

#include <cmath>

namespace gamut::ui::tokens {

// Surfaces, darkest to lightest (Studio visual language v3, ADR-1141). Steps between surfaces
// are large enough that panels, wells and fields separate without borders.
inline constexpr ImVec4 kSurfaceBase{0.055f, 0.059f, 0.071f, 1.0f};   // #0E0F12 menu bar, title bars, tab strip, toolbar
inline constexpr ImVec4 kSurfaceSunken{0.067f, 0.071f, 0.086f, 1.0f}; // #111216 viewport letterbox, asset grid well, graph canvas
inline constexpr ImVec4 kSurfacePanel{0.090f, 0.098f, 0.114f, 1.0f};  // #17191D panel bodies
inline constexpr ImVec4 kSurfaceRaised{0.133f, 0.145f, 0.169f, 1.0f}; // #22252B inputs, buttons, cards
inline constexpr ImVec4 kSurfaceHover{0.173f, 0.188f, 0.220f, 1.0f};  // #2C3038
inline constexpr ImVec4 kSurfaceActive{0.212f, 0.231f, 0.271f, 1.0f}; // #363B45 pressed, active tool
inline constexpr ImVec4 kSurfacePopup{0.110f, 0.122f, 0.141f, 0.98f};
inline constexpr ImVec4 kBorder{0.180f, 0.196f, 0.227f, 1.0f};      // #2E323A decorative dividers
inline constexpr ImVec4 kBorderField{0.392f, 0.416f, 0.467f, 1.0f}; // #646A77 1 px field / checkbox outline, >= 3:1 on panels

// Text.
inline constexpr ImVec4 kText{0.910f, 0.918f, 0.933f, 1.0f};         // #E8EAEE body, >= 7:1 on every surface
inline constexpr ImVec4 kTextMuted{0.643f, 0.667f, 0.714f, 1.0f};    // #A4AAB6 labels, captions, >= 4.5:1 on every surface
inline constexpr ImVec4 kTextHint{0.549f, 0.573f, 0.620f, 1.0f};     // #8C929E placeholders, group captions, >= 4.5:1 on base, panel, fields
inline constexpr ImVec4 kTextDisabled{0.416f, 0.439f, 0.486f, 1.0f}; // #6A707C truly inactive controls only (WCAG-exempt)
inline constexpr ImVec4 kTextOnAccent{0.039f, 0.043f, 0.051f, 1.0f}; // #0A0B0D brand Ink, text on amber fills

// Brand accent: Gamut amber #F7A33A (docs/BRAND.md). Amber is reserved for the primary action of
// a panel, keyboard focus, the selection marker and the active workspace / tab overline. Check
// marks, slider grabs, toggles and the selected segment use kText on kSurfaceActive instead, so
// the accent keeps one meaning.
inline constexpr ImVec4 kAccent{0.969f, 0.639f, 0.227f, 1.0f};        // #F7A33A
inline constexpr ImVec4 kAccentHover{1.000f, 0.780f, 0.400f, 1.0f};   // #FFC766
inline constexpr ImVec4 kAccentPressed{0.851f, 0.400f, 0.102f, 1.0f}; // #D9661A
inline constexpr ImVec4 kAccentSoft{0.969f, 0.639f, 0.227f, 0.45f};
inline constexpr ImVec4 kAccentSubtle{0.969f, 0.639f, 0.227f, 0.22f};
inline constexpr ImVec4 kSelection{0.227f, 0.180f, 0.118f, 1.0f};         // #3A2E1E selected rows (amber over panel), with a kAccent bar
inline constexpr ImVec4 kSelectionInactive{0.165f, 0.176f, 0.200f, 1.0f}; // #2A2D33 selection in an unfocused window
inline constexpr ImVec4 kFocusRing{0.969f, 0.639f, 0.227f, 1.0f};
inline constexpr ImVec4 kSuccess{0.361f, 0.796f, 0.478f, 1.0f}; // #5CCB7A
inline constexpr ImVec4 kWarning{0.949f, 0.757f, 0.306f, 1.0f}; // #F2C14E
inline constexpr ImVec4 kDanger{0.957f, 0.451f, 0.416f, 1.0f};  // #F4736A
inline constexpr ImVec4 kInfo{0.435f, 0.682f, 0.961f, 1.0f};    // #6FAEF5
inline constexpr ImVec4 kInfoSoft{0.435f, 0.682f, 0.961f, 0.40f};
// Axis colours for X/Y/Z(/W) vector fields, matching the gizmo handles (Unreal, Godot and
// Blender all colour-code vector components the same way). Always paired with the axis letter.
inline constexpr ImVec4 kAxisX{0.898f, 0.325f, 0.294f, 1.0f}; // #E5534B
inline constexpr ImVec4 kAxisY{0.424f, 0.761f, 0.290f, 1.0f}; // #6CC24A
inline constexpr ImVec4 kAxisZ{0.298f, 0.553f, 0.965f, 1.0f}; // #4C8DF6
inline constexpr ImVec4 kAxisW{0.643f, 0.667f, 0.714f, 1.0f};

// Spacing scale in pixels at 100 % UI scale.
inline constexpr float kSpace1 = 2.0f;
inline constexpr float kSpace2 = 4.0f;
inline constexpr float kSpace3 = 8.0f;
inline constexpr float kSpace4 = 12.0f;
inline constexpr float kSpace5 = 16.0f;
inline constexpr float kSpace6 = 24.0f;
inline constexpr float kSpace7 = 32.0f;

// Corner radii.
inline constexpr float kRadiusSmall = 3.0f;
inline constexpr float kRadius = 5.0f;
inline constexpr float kRadiusLarge = 8.0f;

// Type scale as multipliers of the base font size.
inline constexpr float kTypeCaption = 0.87f;
inline constexpr float kTypeBody = 1.0f;
inline constexpr float kTypeHeading = 1.15f;
inline constexpr float kTypeTitle = 1.45f;
inline constexpr float kTypeDisplay = 2.1f;

// Base font size (px) used by the Studio at 100 % scale.
inline constexpr float kFontBase = 15.0f;

} // namespace gamut::ui::tokens

namespace gamut::ui {

enum class Tone { Neutral, Muted, Disabled, Accent, Success, Warning, Danger, Info };

[[nodiscard]] constexpr ImVec4 tone(Tone t) noexcept {
    switch (t) {
    case Tone::Muted:
        return tokens::kTextMuted;
    case Tone::Disabled:
        return tokens::kTextDisabled;
    case Tone::Accent:
        return tokens::kAccent;
    case Tone::Success:
        return tokens::kSuccess;
    case Tone::Warning:
        return tokens::kWarning;
    case Tone::Danger:
        return tokens::kDanger;
    case Tone::Info:
        return tokens::kInfo;
    case Tone::Neutral:
        break;
    }
    return tokens::kText;
}

[[nodiscard]] constexpr ImVec4 with_alpha(ImVec4 c, float a) noexcept { return ImVec4(c.x, c.y, c.z, a); }

/// WCAG 2.x relative luminance of an sRGB colour (alpha ignored).
[[nodiscard]] inline float relative_luminance(const ImVec4& c) noexcept {
    const auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * lin(c.x) + 0.7152f * lin(c.y) + 0.0722f * lin(c.z);
}

/// WCAG contrast ratio between two opaque colours, in [1, 21].
[[nodiscard]] inline float contrast_ratio(const ImVec4& a, const ImVec4& b) noexcept {
    const float la = relative_luminance(a);
    const float lb = relative_luminance(b);
    const float hi = la > lb ? la : lb;
    const float lo = la > lb ? lb : la;
    return (hi + 0.05f) / (lo + 0.05f);
}

} // namespace gamut::ui
