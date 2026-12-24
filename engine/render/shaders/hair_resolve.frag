#version 450
// SPDX-License-Identifier: Apache-2.0
// Anti-aliased strand hair (ADR-0988): blends the weighted mean colour of the blended strand
// fragments over the scene by the hair's total coverage (hair_blend.frag, pbr.frag mode 2).
// Premultiplied output: scene * transmittance + hair * (1 - transmittance).
layout(location = 0) in vec2 v_uv;
layout(set = 2, binding = 0) uniform sampler2D u_accum;        // rgb sum of colour * weight, a sum of weights
layout(set = 2, binding = 1) uniform sampler2D u_transmittance; // product of (1 - alpha)
layout(location = 0) out vec4 o_color;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec4 acc = texelFetch(u_accum, p, 0);
    float coverage = clamp(1.0 - texelFetch(u_transmittance, p, 0).r, 0.0, 1.0);
    if (acc.a <= 1e-8 || coverage <= 0.0) discard;
    o_color = vec4(acc.rgb / acc.a * coverage, coverage);
}
