#version 450
// SPDX-License-Identifier: Apache-2.0
// 2D shadow geometry (ADR-0255): caster edges extruded away from one light on the CPU, and the
// caster interiors that must stay lit, in world space. `z` is the distance from the light to the
// caster edge the vertex was extruded from, over the light's radius (ADR-0422: soft shadows).
layout(location = 0) in vec3 in_pos;
layout(set = 1, binding = 0) uniform Frame { mat4 view_proj; } frame;
layout(location = 0) out float v_occluder;
void main() {
    v_occluder = in_pos.z;
    gl_Position = frame.view_proj * vec4(in_pos.xy, 0.0, 1.0);
}
