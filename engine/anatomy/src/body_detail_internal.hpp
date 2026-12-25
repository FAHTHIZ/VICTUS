// SPDX-License-Identifier: Apache-2.0
// MIMIC body landmarks (ADR-0645): bony and muscular surface detail that the scan-population mean
// averages away (foundation defect D2). Used by generate() in mimic.cpp.
#pragma once
#include "gamut/anatomy/anatomy.hpp"
#include "gamut/core/math.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace gamut::anatomy::detail {

using Vec3 = math::Vec3;

// Soft-tissue thickness at each landmark region of the mean body, measured once from the template's
// rest positions and joints, so a body's own thickness can be compared against it.
enum class DetailRegion : std::uint8_t { Neck, Chest, Back, Lumbar, Elbow, Knee, Ankle, Count };
inline constexpr std::size_t kDetailRegions = std::size_t(DetailRegion::Count);

struct BodyDetailRef {
    bool ok{false};
    std::array<float, kDetailRegions> thickness{}; // metres, divided by the region's scale
};

// Per-position skin data the field needs (welded positions).
struct BodyDetailInput {
    std::span<const math::Vec3> normals;
    std::span<const SkinJoints> joints;
    std::span<const std::array<float, 4>> weights;
    std::span<const math::Vec3> J; // the 60 layout joints of this body, layout order
    float masculine{0}; // 0 feminine .. 1 masculine (SkinDetail::form): scales the masculine-only features
};

// Thickness of every region on a body (the same measure as BodyDetailRef::thickness). The torso
// regions are probed on the left; the limb regions on the side asked for, so a one-sided girth
// slider only changes that side's landmarks.
[[nodiscard]] std::array<float, kDetailRegions> detail_thickness(std::span<const math::Vec3> pos,
                                                                 std::span<const math::Vec3> J, bool right = false);

// Visibility per side: [0] the body's left (x > 0), [1] its right.
using DetailVisibility = std::array<std::array<float, kDetailRegions>, 2>;

// How strongly each region's landmarks show on this body: about 0.93 at the mean body's thickness,
// 1 when thinner, fading to 0 at 1.25 times the mean.
[[nodiscard]] DetailVisibility detail_visibility(const BodyDetailRef& ref, std::span<const math::Vec3> pos,
                                                 std::span<const math::Vec3> J,
                                                 std::array<float, 2>* torso_ratio = nullptr);

// Moves `pos` along the input normals by the landmark field, scaled per region by `vis`.
void apply_body_detail(std::vector<math::Vec3>& pos, const BodyDetailInput& in, const DetailVisibility& vis);

// Limb muscle bellies and the grooves between them (ADR-0698, mimic_muscles.cpp), scaled by
// `definition` (muscle_definition of SkinDetail::muscle) and the limb regions of `vis`.
[[nodiscard]] float muscle_definition(float muscle) noexcept;
void apply_muscles(std::vector<math::Vec3>& pos, const BodyDetailInput& in, const DetailVisibility& vis, float definition);

// Fine relief (ADR-0662): landmarks narrower than the skin's vertex spacing, for the normal map.
// Each segment is resolved for one body and side; the skin bake gates it per texel by the skin
// weights (fine_gate at the triangle's corners, interpolated) and takes the slope of fine_height.
struct FineRelief {
    struct Seg {
        Vec3 view, a, ab;
        float sigma{0}, amp_a{0}, amp_b{0}, side{1}, y0{0}, y1{0};
        std::uint64_t mask{0};
    };
    std::vector<Seg> segs;
    float mid_x{0};
};
[[nodiscard]] FineRelief fine_relief(std::span<const math::Vec3> J, const DetailVisibility& vis, float masculine);
[[nodiscard]] float fine_gate(const FineRelief::Seg& g, const SkinJoints& joints,
                              const std::array<float, 4>& weights);
// Height in metres at `p` (normal `n`) from the segments listed, each with its interpolated gate.
[[nodiscard]] float fine_height(const FineRelief& r, std::span<const std::uint32_t> segs, std::span<const float> gates,
                                math::Vec3 p, math::Vec3 n);

// Micro-detail sites (ADR-0646): the navel and the two nipple-areola complexes. Each is a template
// position (the anchor) refined to about 2 mm around it at load, the positions it may move and the
// triangles (welded indices) whose normal sets its frame.
enum class MicroKind : std::uint8_t { Navel, Nipple };
struct MicroSite {
    bool ok{false};
    MicroKind kind{MicroKind::Navel};
    std::uint32_t anchor{0};
    std::vector<std::uint32_t> region;
    std::vector<std::array<std::uint32_t, 3>> frame_tris;
};

struct MicroShape {
    float feminine{0.5f};                 // 0 masculine .. 1 feminine form
    float areola{1}, nipple{1}, navel{1}; // size and depth multipliers
    std::array<float, 2> softness{1, 1}; // torso soft-tissue depth against the mean body, left and right (1 = the mean)
    float scale{1};                      // body size against the mean (torso length)
};

// Template anchors on the mean body's rest positions and joints: navel on the front midline at the
// iliac crest, nipples on the nipple line. Returns the welded positions nearest each, or -1.
struct MicroAnchors {
    Vec3 navel, nipple_l, nipple_r;
};
[[nodiscard]] MicroAnchors micro_anchors(std::span<const math::Vec3> pos, std::span<const math::Vec3> J);
// Refinement level a triangle centroid needs (0 none .. 3).
[[nodiscard]] int micro_refine_level(const MicroAnchors& m, math::Vec3 c);

// Moves the site's positions along its frame normal by the navel or nipple-areola profile.
void sculpt_micro(std::vector<math::Vec3>& pos, const MicroSite& site, const MicroShape& shape);

} // namespace gamut::anatomy::detail
