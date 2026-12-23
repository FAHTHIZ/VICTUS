// SPDX-License-Identifier: Apache-2.0
// MIMIC photo face fit (ADR-0670): solve a MIMIC head's identity, regional face shapes and
// expression from 2D face landmarks detected on a reference photo or render.
#pragma once
#include "gamut/anatomy/mimic.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace gamut::anatomy::mimic {

// MediaPipe Face Landmarker's 478 canonical points (468 face mesh + 10 iris) located on the MIMIC
// skin template: three render vertices, barycentric weights and the bake's view/identity spread.
// Built by tools/anatomy/fit/bake_landmarks.py; the detector itself never ships with Gamut.
struct LandmarkAnchor {
    std::array<std::uint32_t, 3> vertex{};
    std::array<float, 3> weight{};
    float spread_mm{0}; // median disagreement between bake views; large = less reliable
};
inline constexpr std::size_t kPhotoLandmarkCount = 478;
[[nodiscard]] std::span<const LandmarkAnchor> photo_landmarks() noexcept;
// Default per-landmark weight: 1 for eyes, lids, lips and nose, 0.7 for brows, 0.5 for the face
// oval (a silhouette, not a surface point), 0.35 for interpolated cheek and forehead points, 0 for
// the iris (gaze dependent).
[[nodiscard]] float photo_landmark_weight(std::size_t index) noexcept;

// Landmarks seen in one image, in pixels (x right, y down), in MediaPipe order.
struct PhotoLandmarks {
    std::vector<std::array<float, 2>> points; // kPhotoLandmarkCount entries
    std::vector<float> weights;               // optional, multiplies photo_landmark_weight (0 = occluded)
    // Optional ARKit weights observed in the photo (expression_names() order, for example
    // MediaPipe's blendshape scores). The fit starts from them and is pulled toward them.
    std::vector<float> expression;
};

struct PhotoFitOptions {
    int iterations{8};              // outer iterations (each regenerates the body and its Jacobian)
    bool identity{true};            // solve head identity components 20..39
    bool face_shapes{true};         // solve the regional face shapes (ADR-0629, ADR-0631, ADR-0636)
    bool expression{true};          // solve the expression channels that change the landmarks
    float identity_prior{0.02f};    // Tikhonov weight per identity component, toward the start value
    float face_prior{0.01f};        // per face shape (range -1..1), toward the start value
    float expression_prior{0.05f};  // pull toward PhotoLandmarks::expression (or 0)
    float face_limit{1.0f};         // |face shape| bound
    float identity_limit{2.5f};     // |identity| bound
    // Expression channels the fit may change (empty = the 29 lid, brow, mouth and jaw channels).
    // Restrict it when a stylised face makes the detector read proportions as an expression, for
    // example a small mouth as mouthPucker.
    std::vector<std::string_view> channels;
    bool sliding_contour{true};     // face-oval points follow the silhouette after the first iteration
};

struct PhotoFitResult {
    Params params;                       // start params with the solved head identity and face shapes
    std::vector<float> expression;       // expression_names() order
    float rms_start{0}, rms{0};          // weighted landmark error, % of the photo's eye spacing
    math::Quat rotation;                 // head rotation seen by the camera (scaled orthographic)
    float scale{0};                      // pixels per metre
    std::array<float, 2> offset{};       // pixels
    int iterations{0};
    std::vector<std::array<float, 2>> projected; // fitted landmarks in the photo, for overlays
};

// Gauss-Newton with a scaled-orthographic camera. About 0.4 s per iteration on 2 cores.
[[nodiscard]] PhotoFitResult fit_photo(const PhotoLandmarks& photo, const Params& start = {},
                                       const PhotoFitOptions& options = {});

} // namespace gamut::anatomy::mimic
