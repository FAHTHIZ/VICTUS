#version 450
// SPDX-License-Identifier: Apache-2.0
// 2D point/spot light accumulated additively into the light target (ADR-0065). Falloff is a
// smooth window (1 - (d/r)^2)^2 raised to `falloff`, so light reaches exactly zero at the radius.
// Normal-mapped sprites (ADR-0255) take N.L from the screen-space normal buffer, with the light
// `height` above the sprite plane; shadow casters darken the pixels in this light's shadow mask.
// Soft shadows (ADR-0422) treat the light as a disc: a blocker search over the mask finds the
// average occluder distance, the penumbra widens with the distance behind it (contact hardening,
// as in PCSS), and a filtered lookup of that width gives the shadow amount.
layout(location = 0) in vec2 v_offset;
layout(set = 2, binding = 0) uniform sampler2D u_normals; // rgb normal * 0.5 + 0.5, a 1 = normal-mapped
layout(set = 2, binding = 1) uniform sampler2D u_shadow;  // r 1 = in this light's shadow, g occluder distance / radius
layout(set = 3, binding = 0) uniform Params {
    vec4 color;     // linear rgb * intensity
    vec4 direction; // xy spot direction (unit), z cos(outer), w cos(inner); z <= -1: point light
    vec4 params;    // x radius, y falloff exponent, z height above the sprite plane, w shadow strength (0 = none)
    vec4 screen;    // xy 1 / target size, z 1 = normal buffer bound, w light source radius in pixels (0 = hard)
    vec4 shadow;    // x source radius / light radius, y widest penumbra in pixels
} u;
layout(location = 0) out vec4 out_color;

// Golden-angle spiral: well spread taps on the unit disc for any count.
vec2 disc_tap(int i, int n) {
    float r = sqrt((float(i) + 0.5) / float(n));
    float a = float(i) * 2.39996323;
    return r * vec2(cos(a), sin(a));
}

// Fraction of this light blocked at `suv`, for a receiver `d` (distance / radius) from the light.
float shadow_amount(vec2 suv, float d) {
    if (u.screen.w <= 0.0) return textureLod(u_shadow, suv, 0.0).r;
    const int kSearch = 16;
    const int kFilter = 24;
    vec2 px = u.screen.xy;
    // Blocker search: the region that can shadow this pixel grows with the source size.
    float search = min(u.screen.w * 3.0, u.shadow.y);
    float blockers = 0.0, occluder = 0.0;
    for (int i = 0; i < kSearch; ++i) {
        vec2 s = textureLod(u_shadow, suv + disc_tap(i, kSearch) * search * px, 0.0).rg;
        if (s.r > 0.5) {
            blockers += 1.0;
            occluder += s.g;
        }
    }
    vec2 centre = textureLod(u_shadow, suv, 0.0).rg;
    if (centre.r > 0.5) {
        blockers += 1.0;
        occluder += centre.g;
    }
    if (blockers == 0.0) return 0.0;
    occluder /= blockers;
    // Similar triangles: penumbra = source size * (receiver - occluder) / occluder.
    float penumbra = u.screen.w * max(d - occluder, 0.0) / max(occluder, 1e-3);
    penumbra = clamp(penumbra, 0.5, u.shadow.y);
    float sum = 0.0;
    for (int i = 0; i < kFilter; ++i) sum += textureLod(u_shadow, suv + disc_tap(i, kFilter) * penumbra * px, 0.0).r;
    return sum / float(kFilter);
}

void main() {
    float d = length(v_offset) / u.params.x;
    if (d >= 1.0) discard;
    float w = 1.0 - d * d;
    float att = pow(w * w, u.params.y);
    if (u.direction.z > -1.0) {
        vec2 l = length(v_offset) > 1e-5 ? normalize(v_offset) : u.direction.xy;
        att *= smoothstep(u.direction.z, max(u.direction.w, u.direction.z + 1e-4), dot(l, u.direction.xy));
    }
    vec2 suv = gl_FragCoord.xy * u.screen.xy;
    if (u.screen.z > 0.5) {
        vec4 n = textureLod(u_normals, suv, 0.0);
        if (n.a > 0.5) {
            vec3 N = normalize(n.xyz * 2.0 - 1.0);
            vec3 L = normalize(vec3(-v_offset, max(u.params.z, 1e-3)));
            att *= max(dot(N, L), 0.0);
        }
    }
    if (u.params.w > 0.0) att *= 1.0 - u.params.w * shadow_amount(suv, d);
    out_color = vec4(u.color.rgb * att, 1.0);
}
