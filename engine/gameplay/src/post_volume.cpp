// SPDX-License-Identifier: Apache-2.0
// Post-process volumes (ADR-0418): blend environment overrides by camera position.
#include "gamut/gameplay/gameplay.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace gamut::gameplay {

float post_volume_factor(const PostProcessVolumeComponent& v, const math::Mat4& world, math::Vec3 eye) {
    if (!v.enabled) return 0.0f;
    const float weight = std::clamp(v.weight, 0.0f, 1.0f);
    if (v.global || weight <= 0.0f) return weight;
    // Closest point of the (oriented, scaled) shape in local space, measured back in world units.
    const math::Vec3 local = math::inverse(world).transform_point(eye);
    math::Vec3 closest = local;
    if (v.shape == PostVolumeShape::Sphere) {
        const float r = std::max(v.radius, 0.0f);
        const float len = math::length(local);
        if (len > r) closest = len > 1e-6f ? local * (r / len) : math::Vec3{};
    } else {
        const math::Vec3 half = v.size * 0.5f;
        closest = {std::clamp(local.x, -half.x, half.x), std::clamp(local.y, -half.y, half.y), std::clamp(local.z, -half.z, half.z)};
    }
    const float d = math::length(world.transform_point(closest) - eye);
    if (d <= 1e-5f) return weight;
    if (v.blend_distance <= 0.0f || d >= v.blend_distance) return 0.0f;
    return weight * (1.0f - d / v.blend_distance);
}

namespace {
float mix(float a, float b, float t) { return a + (b - a) * t; }
math::Color mix(math::Color a, math::Color b, float t) {
    return {mix(a.r, b.r, t), mix(a.g, b.g, t), mix(a.b, b.b, t), mix(a.a, b.a, t)};
}
} // namespace

EnvironmentComponent blend_post_volumes(scene::Scene& scene, const EnvironmentComponent& base, math::Vec3 eye) {
    struct Applied {
        const PostProcessVolumeComponent* v;
        float f;
        std::int32_t priority;
        std::size_t order;
    };
    std::vector<Applied> applied;
    scene.world().each<PostProcessVolumeComponent>([&](scene::Entity e, const PostProcessVolumeComponent& v) {
        const float f = post_volume_factor(v, scene.world_matrix(e), eye);
        if (f > 0.0f) applied.push_back({&v, f, v.priority, applied.size()});
    });
    if (applied.empty()) return base;
    std::stable_sort(applied.begin(), applied.end(), [](const Applied& a, const Applied& b) { return a.priority < b.priority; });
    EnvironmentComponent env = base;
    for (const Applied& a : applied) {
        const PostProcessVolumeComponent& v = *a.v;
        const float f = a.f;
        if (v.override_exposure) env.exposure_compensation = mix(env.exposure_compensation, v.exposure_compensation, f);
        if (v.override_color) {
            env.saturation = mix(env.saturation, v.saturation, f);
            env.contrast = mix(env.contrast, v.contrast, f);
            env.white_balance = mix(env.white_balance, v.white_balance, f);
            env.white_balance_tint = mix(env.white_balance_tint, v.white_balance_tint, f);
        }
        if (v.override_vignette) env.vignette = mix(env.vignette, v.vignette, f);
        if (v.override_bloom) {
            env.bloom_intensity = mix(env.bloom_intensity, v.bloom_intensity, f);
            env.bloom_threshold = mix(env.bloom_threshold, v.bloom_threshold, f);
        }
        if (v.override_lens) {
            env.lens_distortion = mix(env.lens_distortion, v.lens_distortion, f);
            env.chromatic_aberration = mix(env.chromatic_aberration, v.chromatic_aberration, f);
            env.film_grain = mix(env.film_grain, v.film_grain, f);
        }
        if (v.override_fog) {
            env.fog_color = mix(env.fog_color, v.fog_color, f);
            env.fog_start = mix(env.fog_start, v.fog_start, f);
            env.fog_end = mix(env.fog_end, v.fog_end, f);
            env.fog_density = mix(env.fog_density, v.fog_density, f);
        }
        if (v.override_ao) env.ao_intensity = mix(env.ao_intensity, v.ao_intensity, f);
    }
    return env;
}

} // namespace gamut::gameplay
