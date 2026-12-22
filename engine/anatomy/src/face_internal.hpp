// SPDX-License-Identifier: Apache-2.0
// Gamut Anatomy face (ADR-0606), shared between generate() and the expression shapes.
#pragma once
#include "gamut/anatomy/anatomy.hpp"

#include <cstdint>
#include <vector>

namespace gamut::anatomy::detail {

// Face coordinates of the template's head-front vertices: u = x / face height (+ = the
// character's left), v = height above the face's chin / face height, mask = how much of the face
// fields the vertex takes (fades out over the sides of the head and into the neck).
struct FaceVertex {
    std::uint32_t index;
    float u, v, mask;
};
struct FaceFrame {
    std::vector<FaceVertex> verts; // ascending index
    std::uint32_t crown{0}, chin{0}; // anchor vertices (top of the head, lowest front head vertex)
};
[[nodiscard]] const FaceFrame& face_frame();
// Welded twin of each vertex (UV seams); shared normal accumulation.
[[nodiscard]] const std::vector<std::uint32_t>& weld_map();
// Index count of the template's surface triangles that take part in normals (the caps after it do not).
[[nodiscard]] std::size_t normal_index_count();

// Per-body frame from the anchors: face height (metres), chin height and the head centre.
struct BodyFace {
    float h{0}, chin_y{0};
    math::Vec3 centre;
};
[[nodiscard]] BodyFace body_face(const std::vector<math::Vec3>& positions);

// Moves the face vertices of `positions` by the feature sliders (before normals are built).
void sculpt_face(std::vector<math::Vec3>& positions, const BodyParams& p);
// Area-weighted normals shared across UV seams.
void build_normals(const std::vector<math::Vec3>& positions, const std::vector<std::uint32_t>& indices,
                   std::vector<math::Vec3>& normals);

// ARKit-named expressions of a MIMIC body (mimic.cpp), in expression_names() order.
[[nodiscard]] std::vector<Expression> mimic_expressions(const Body& body);

} // namespace gamut::anatomy::detail
