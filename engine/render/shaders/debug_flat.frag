#version 450
// SPDX-License-Identifier: Apache-2.0
// Wireframe and LOD view modes (ADR-0806): one colour per draw, drawn over the pre-pass vertex
// path (depth.vert / depth_skinned.vert). With shade.x > 0 the colour is faceted by the
// screen-space face normal, rebuilt from the pixel position and view depth (1 / gl_FragCoord.w),
// so filled LOD colouring keeps the shape readable without a lighting pass.
layout(set = 3, binding = 0) uniform Flat {
    vec4 color; // linear RGB, alpha blends
    vec4 shade; // x: faceting amount 0..1, y: focal length in pixels, zw: image centre in pixels
} u;
layout(location = 0) out vec4 out_color;

void main() {
    vec3 c = u.color.rgb;
    if (u.shade.x > 0.0) {
        float z = 1.0 / gl_FragCoord.w;
        vec3 p = vec3((gl_FragCoord.xy - u.shade.zw) * z / u.shade.y, z);
        vec3 n = cross(dFdx(p), dFdy(p));
        float len = length(n);
        float facing = len > 0.0 ? abs(n.z) / len : 1.0;
        c *= mix(1.0, 0.3 + 0.7 * facing, u.shade.x);
    }
    out_color = vec4(c, u.color.a);
}
