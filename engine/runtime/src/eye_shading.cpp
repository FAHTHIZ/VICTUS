// SPDX-License-Identifier: Apache-2.0
#include "victus/runtime/eye_shading.hpp"

#include "victus/assets/cooked.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace victus::runtime {

bool is_eye_joint_name(std::string_view name) noexcept {
    std::string n;
    n.reserve(name.size());
    for (char ch : name) n.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    for (std::size_t at = n.find("eye"); at != std::string::npos; at = n.find("eye", at + 1)) {
        const std::string_view rest = std::string_view(n).substr(at + 3);
        auto starts = [&](std::string_view w) {
            std::size_t k = 0;
            while (k < rest.size() && (rest[k] == '_' || rest[k] == '.' || rest[k] == '-' || rest[k] == ' ')) ++k;
            return rest.substr(k).starts_with(w);
        };
        if (starts("lid") || starts("lash") || starts("brow") || starts("socket") || starts("target") || starts("look"))
            continue;
        return true;
    }
    return false;
}

namespace {

// Node index of the skin used by mesh `mesh_index`, or -1.
std::int32_t skin_of_mesh(const assets::CookedModel& model, std::size_t mesh_index) {
    for (const assets::ModelNode& n : model.nodes)
        if (n.skin >= 0 && std::find(n.meshes.begin(), n.meshes.end(), static_cast<std::uint32_t>(mesh_index)) != n.meshes.end())
            return n.skin;
    return model.skins.size() == 1 ? 0 : -1;
}

} // namespace

std::optional<EyeSetup> find_eyes(const assets::CookedModel& model, std::size_t mesh_index) {
    if (mesh_index >= model.meshes.size()) return std::nullopt;
    const render::MeshData& data = model.meshes[mesh_index].data;
    if (!data.skinned() || data.vertices.empty()) return std::nullopt;
    const std::int32_t skin_index = skin_of_mesh(model, mesh_index);
    if (skin_index < 0 || static_cast<std::size_t>(skin_index) >= model.skins.size()) return std::nullopt;
    const assets::ModelSkin& skin = model.skins[static_cast<std::size_t>(skin_index)];

    std::vector<std::uint16_t> eye_joints;
    for (std::size_t j = 0; j < skin.joints.size() && eye_joints.size() < 2; ++j) {
        const std::uint32_t node = skin.joints[j];
        if (node < model.nodes.size() && is_eye_joint_name(model.nodes[node].name)) eye_joints.push_back(static_cast<std::uint16_t>(j));
    }
    if (eye_joints.empty()) return std::nullopt;

    EyeSetup out;
    std::vector<math::Vec3> pts;
    std::vector<float> dist;
    for (const std::uint16_t j : eye_joints) {
        pts.clear();
        for (std::size_t v = 0; v < data.skin.size() && v < data.vertices.size(); ++v) {
            const render::SkinVertex& sv = data.skin[v];
            float w = 0.0f;
            for (int k = 0; k < 4; ++k)
                if (sv.joints[k] == j) w += sv.weights[k];
            if (w >= 0.5f) pts.push_back(data.vertices[v].position);
        }
        if (pts.size() < 24) continue;
        math::Aabb box;
        for (const math::Vec3& p : pts) box.expand(p);
        // The joint's bind position is the eyeball's pivot; rigs that put it elsewhere fall back
        // to the bounds' centre.
        math::Vec3 centre = box.center();
        if (j < skin.inverse_bind.size()) {
            const math::Vec3 pivot = math::inverse(skin.inverse_bind[j]).transform_point({0, 0, 0});
            const math::Vec3 half = (box.max - box.min) * 0.5f;
            const math::Vec3 off = pivot - centre;
            if (std::abs(off.x) < half.x * 0.5f && std::abs(off.y) < half.y * 0.5f && std::abs(off.z) < half.z * 0.5f) centre = pivot;
        }
        dist.clear();
        for (const math::Vec3& p : pts) dist.push_back(math::length(p - centre));
        std::vector<float> sorted = dist;
        std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2), sorted.end());
        const float radius = sorted[sorted.size() / 2];
        if (!(radius >= 0.0025f && radius <= 0.02f)) continue; // 5-40 mm across
        std::size_t on_sphere = 0;
        for (const float d : dist)
            if (d >= radius * 0.8f && d <= radius * 1.25f) ++on_sphere;
        if (on_sphere * 10 < dist.size() * 9) continue; // a lid or a face, not a ball
        out.centre[out.count] = centre;
        out.radius[out.count] = radius;
        ++out.count;
    }
    if (out.count == 0) return std::nullopt;
    return out;
}

std::array<math::Vec4, 4> eye_shader_params(const EyeSetup& eyes, math::Vec3 scale) noexcept {
    const float s = (std::abs(scale.x) + std::abs(scale.y) + std::abs(scale.z)) / 3.0f;
    auto at = [&](std::size_t k) {
        const math::Vec3 c = eyes.centre[k];
        return math::Vec4({c.x * scale.x, c.y * scale.y, c.z * scale.z}, eyes.radius[k] * s);
    };
    const math::Vec4 e0 = at(0);
    const math::Vec4 e1 = eyes.count > 1 ? at(1) : e0;
    math::Vec3 f{eyes.forward.x * (scale.x < 0 ? -1.0f : 1.0f), eyes.forward.y * (scale.y < 0 ? -1.0f : 1.0f),
                 eyes.forward.z * (scale.z < 0 ? -1.0f : 1.0f)};
    return {e0, e1, math::Vec4(f, std::cos(kEyeIrisAngleDeg * 3.14159265f / 180.0f)),
            math::Vec4(kEyeIrisDepth, kEyeCorneaIor, kEyeLimbalRing, 1.0f)};
}

std::string_view eye_surface_code() noexcept {
    return R"glsl(
// Built-in eye surface (ADR-0412, engine/runtime eye_shading). params[0] and [1]: eyeball centre
// (object metres) and radius; [2]: rest gaze axis and cos(iris half-angle); [3]: iris depth below
// the limbus (fraction of the radius), cornea IOR, limbal ring strength, on (1).
void surface(SurfaceInput i, inout Surface s) {
    // Screen derivatives first: everything below may branch per pixel.
    vec3 p = i.object_position;
    vec3 ox = dFdx(p), oy = dFdy(p);
    vec3 wx = dFdx(i.world_position), wy = dFdy(i.world_position);
    vec2 uvx = dFdx(i.uv), uvy = dFdy(i.uv);
    if (i.params[3].w < 0.5) return;
    vec4 e0 = i.params[0], e1 = i.params[1];
    float d0 = length(p - e0.xyz) / max(e0.w, 1e-6);
    float d1 = length(p - e1.xyz) / max(e1.w, 1e-6);
    bool first = abs(d0 - 1.0) <= abs(d1 - 1.0);
    vec3 c = first ? e0.xyz : e1.xyz;
    float r = first ? e0.w : e1.w;
    float rel = first ? d0 : d1;
    if (rel < 0.75 || rel > 1.3) return; // teeth, tongue and other parts sharing the material
    vec3 fwd = normalize(i.params[2].xyz);
    float cos_iris = i.params[2].w;
    vec3 dir = (p - c) / max(rel * r, 1e-9);
    float ct = dot(dir, fwd);

    // Object <-> world frame of the pixel from the derivatives (as ADR-0246 object mapping).
    float kx = 1.0 / max(length(ox), 1e-12), ky = 1.0 / max(length(oy), 1e-12);
    vec3 oz = cross(ox * kx, oy * ky), wz = cross(wx * kx, wy * ky);
    oz *= 1.0 / max(length(oz), 1e-12);
    wz *= 1.0 / max(length(wz), 1e-12);
    if ((dot(oz, dir) < 0.0) != (dot(wz, i.vertex_normal) < 0.0)) wz = -wz;
    mat3 om = mat3(ox * kx, oy * ky, oz), wm = mat3(wx * kx, wy * ky, wz);
    if (abs(determinant(om)) < 1e-6 || abs(determinant(wm)) < 1e-6) return; // edge-on
    mat3 to_object = om * inverse(wm), to_world = wm * inverse(om);
    vec3 V = normalize(to_object * i.view_dir);

    // Refraction through the cornea onto the recessed iris plane.
    float iris = smoothstep(cos_iris - 0.012, cos_iris + 0.006, ct);
    if (iris > 0.0) {
        vec3 T = refract(-V, dir, 1.0 / max(i.params[3].y, 1.0));
        float plane = r * (cos_iris - i.params[3].x);
        float tn = dot(T, fwd);
        vec3 delta = vec3(0.0);
        if (tn < -1e-3) delta = T * ((plane - dot(p - c, fwd)) / tn);
        delta -= dir * dot(delta, dir);
        float lim = r * 0.3;
        float dl = length(delta);
        if (dl > lim) delta *= lim / dl;
        // Object-space offset -> texture offset (least squares on the derivative frame).
        float a11 = dot(ox, ox), a12 = dot(ox, oy), a22 = dot(oy, oy);
        float det = a11 * a22 - a12 * a12;
        vec2 ab = det > 1e-24 ? vec2(a22 * dot(delta, ox) - a12 * dot(delta, oy), a11 * dot(delta, oy) - a12 * dot(delta, ox)) / det
                              : vec2(0.0);
        vec2 duv = ab.x * uvx + ab.y * uvy;
        vec3 refracted = textureGrad(u_base_color, i.uv + duv, uvx, uvy).rgb * material.base_color.rgb * i.vertex_color.rgb;
        s.base_color = mix(s.base_color, refracted, iris);
        // The iris is a shallow bowl under the cornea: its normal leans towards the gaze axis, so
        // light pools on the side away from the light. The clear coat keeps the cornea's normal.
        vec3 n_iris = normalize(fwd - (dir - fwd * ct) * 0.5);
        s.normal = normalize(mix(s.normal, normalize(to_world * n_iris), iris * 0.85));
        s.roughness = mix(s.roughness, 0.55, iris); // the gloss is the cornea's, not the iris's
    }
    // Limbal ring: thicker and darker at grazing angles.
    float ring = exp(-pow((ct - cos_iris) / 0.035, 2.0));
    float grazing = 1.0 - clamp(dot(dir, V), 0.0, 1.0);
    s.base_color *= 1.0 - i.params[3].z * ring * mix(0.35, 1.0, grazing);
    // The socket and lids shade the sclera towards the corners.
    s.occlusion *= mix(1.0, 0.72, smoothstep(0.55, 0.05, ct));
}
)glsl";
}

} // namespace victus::runtime
