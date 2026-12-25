// SPDX-License-Identifier: Apache-2.0
// Gamut MIMIC Groom editing brushes (ADR-1108): sculpt a layer's guide rest shapes in place, the
// way groomers work in XGen interactive, Ornatrix or Houdini's groom tools: comb, cut, grow or
// shorten, lift, smooth, puff, clump, curl, straighten, frizz and relax, plus a density brush
// that paints the surface mask. Every brush keeps each guide's point count, keeps its root fixed
// and (except cut and length) keeps its segment lengths, so render strands built on the layer
// stay valid and the edit is visible through deform_strands without rebuilding.
#pragma once
#include "gamut/groom/field.hpp"
#include "gamut/groom/groom.hpp"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace gamut::groom {

enum class BrushOp : std::uint8_t {
    Comb,       // bend guides toward `direction`, more toward the tip
    Cut,        // shorten guides to at most `value` metres (a hard cut, not a scale)
    Length,     // grow (strength > 0) or shorten (< 0) guides proportionally
    Lift,       // raise the roots off the scalp toward the surface normal
    Smooth,     // remove kinks and noise along each guide (keeps the overall flow)
    Puff,       // volume: push the inner half of each guide out from the scalp
    Clump,      // pull the guides in the brush toward their weighted mean shape
    Curl,       // add a helix of radius `value` metres and `frequency` turns per metre
    Straighten, // blend guides toward the straight line from root to tip
    Frizz,      // seeded random displacement toward the tips (fraction of length)
    Relax,      // spread guides apart where they cross or bunch (keeps them outside each other)
    Density,    // paint the surface mask: strength > 0 adds hair, < 0 removes it
};

[[nodiscard]] std::string_view brush_name(BrushOp op) noexcept;
// "comb", "cut", ... (the brush_name spellings); false when unknown.
[[nodiscard]] bool parse_brush(std::string_view name, BrushOp& op) noexcept;

enum class Falloff : std::uint8_t { Smooth, Linear, Constant, Sphere };

struct Brush {
    BrushOp op{BrushOp::Comb};
    math::Vec3 centre;              // brush centre (on or near the scalp)
    float radius{0.03f};            // metres
    float strength{0.5f};           // 0..1 per dab (sign matters for Length and Density)
    Falloff falloff{Falloff::Smooth};
    math::Vec3 direction{0, -1, 0}; // comb direction (stroke direction for strokes)
    float value{0.05f};             // cut length or curl radius (metres)
    float frequency{60.0f};         // curl turns per metre
    std::uint32_t seed{1};          // frizz
    bool mirror_x{false};           // also apply mirrored across x = 0 (left-right symmetry)
    bool affect_tips{false};        // weight by the nearest guide point, not the root
};

struct EditStats {
    std::uint32_t guides{0};  // guides changed
    float max_move{0};        // largest point displacement (metres)
};

// Weight of the brush at distance `d` from its centre (0 outside the radius, `strength` at the centre).
[[nodiscard]] float brush_weight(const Brush& brush, float d) noexcept;

// Optional collision while editing: guide points are pushed outside the field (if not empty) or
// the sphere (if radius > 0), plus `offset`.
struct EditCollider {
    const DistanceField* field{nullptr};
    Sphere sphere{};
    float offset{0.001f};
};

// One dab at `brush.centre`. Density paints `surface.mask` (sized to the surface, 1 where empty)
// and leaves the guides alone; every other op edits `layer.guides` and ignores `surface`.
EditStats apply_brush(Layer& layer, const Brush& brush, const EditCollider& collider = {}, Surface* surface = nullptr);

// A stroke along `path`: dabs every `spacing` x radius along the polyline; for Comb the brush
// direction follows the stroke. Returns the summed stats.
EditStats apply_stroke(Layer& layer, Brush brush, std::span<const math::Vec3> path, float spacing = 0.25f,
                       const EditCollider& collider = {}, Surface* surface = nullptr);

// Restores each guide's segment lengths to `lengths` (per guide, per segment) keeping each
// segment's direction: the inextensibility pass every bending brush ends with.
void restore_lengths(Guide& guide, std::span<const float> lengths);
[[nodiscard]] std::vector<float> segment_lengths(const Guide& guide);
[[nodiscard]] float guide_length(const Guide& guide) noexcept;

// Snapshot for undo: the guides' points only.
struct GuideSnapshot {
    std::vector<std::vector<math::Vec3>> points;
};
[[nodiscard]] GuideSnapshot snapshot(const Layer& layer);
void restore(Layer& layer, const GuideSnapshot& snap);

} // namespace gamut::groom
