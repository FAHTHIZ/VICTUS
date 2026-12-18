// SPDX-License-Identifier: Apache-2.0
// Eye shading (ADR-0412): a built-in surface shader for eyeballs. Skinned model meshes whose
// vertices weighted to eye joints form spheres get it automatically. Per pixel it
//   - refracts the view ray through the cornea (IOR 1.376) onto an iris plane recessed behind the
//     limbus and samples the iris texture there, so the iris shifts with the viewing angle and
//     keeps its depth instead of looking painted on the ball,
//   - shades the iris with the concave iris-plane normal while the clear coat (the cornea) keeps
//     the convex vertex normal, so the highlight sits on the cornea and the light pools on the
//     side of the iris away from the light,
//   - darkens the limbal ring (more at grazing angles, where the ring looks thicker) and the
//     sclera towards the corners of the eye.
// The material's own textures and clear coat stay as they are; a material asset assigned to the
// mesh renderer replaces the built-in eye shading.
#pragma once
#include "victus/core/math.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace victus::assets {
struct CookedModel;
}

namespace victus::runtime {

struct EyeSetup {
    // Eyeball centres and radii in mesh (bind) space; one or two eyes.
    std::array<math::Vec3, 2> centre{};
    std::array<float, 2> radius{};
    std::size_t count{0};
    math::Vec3 forward{0, 0, 1}; // rest gaze direction, unit (the model's front)
};

// Defaults of the eye model (fractions of the eyeball radius unless noted).
inline constexpr float kEyeIrisAngleDeg = 30.0f; // half-angle of the iris seen from the centre (~11.7 mm on 24 mm)
inline constexpr float kEyeIrisDepth = 0.12f;    // iris plane below the limbus plane
inline constexpr float kEyeCorneaIor = 1.376f;
inline constexpr float kEyeLimbalRing = 0.55f;

// True for joint names that move an eyeball: "Eye.L", "Eye.R", "Eye", "LeftEye", "eye_r",
// "mixamorig:RightEye", ... (case-insensitive "eye" not followed by lid, lash or brow).
[[nodiscard]] bool is_eye_joint_name(std::string_view name) noexcept;

// The eyes of mesh `mesh_index`: for each eye joint (at most two) the vertices weighted mostly to
// it must lie on a sphere 5-40 mm across (90 % within 0.8-1.25 of its radius) around the joint's
// bind position (or their bounds' centre). The gaze axis is the model's +Z, the glTF and VICTUS
// humanoid front (the farthest vertex is no guide: eye proxies carry tissue behind the ball).
// nullopt for unskinned meshes and meshes with no eyeball.
[[nodiscard]] std::optional<EyeSetup> find_eyes(const assets::CookedModel& model, std::size_t mesh_index);

// The eye shader's four parameter rows for a mesh drawn with per-axis `scale` (the entity's
// world scale; object-space positions in the shader include it):
//   [0] left centre xyz, radius   [1] right centre xyz, radius (a copy of [0] for one eye)
//   [2] forward xyz, cos(iris half-angle)   [3] iris depth, cornea IOR, limbal ring, 1 (on)
[[nodiscard]] std::array<math::Vec4, 4> eye_shader_params(const EyeSetup& eyes, math::Vec3 scale) noexcept;

// GLSL of the built-in eye surface shader (a `surface()` function, see USER_GUIDE "Surface shaders").
[[nodiscard]] std::string_view eye_surface_code() noexcept;

} // namespace victus::runtime
