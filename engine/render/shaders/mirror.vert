#version 450
// SPDX-License-Identifier: Apache-2.0
// Mirror quad (ADR-0282): two triangles from gl_VertexIndex around the mirror's centre, spanned
// by its right and up half-extent vectors. No vertex buffer.
layout(set = 1, binding = 0) uniform Frame {
    mat4 view_proj; // jittered, matches the depth buffer
    vec4 center;    // xyz
    vec4 right;     // xyz, scaled by the half width
    vec4 up;        // xyz, scaled by the half height
} frame;
layout(location = 0) out vec3 v_world;
void main() {
    const vec2 corners[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
    vec2 c = corners[gl_VertexIndex];
    vec3 p = frame.center.xyz + frame.right.xyz * c.x + frame.up.xyz * c.y;
    v_world = p;
    gl_Position = frame.view_proj * vec4(p, 1.0);
}
