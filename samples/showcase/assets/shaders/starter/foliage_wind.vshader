// Foliage wind (used by materials/starter/leaves.vmat and bark.vmat, ADR-0243).
// params[0] = wind direction (xyz, world) + bend strength (w, m of sway at 10 m height in a 3 m/s breeze)
// params[1] = x gust speed, y leaf flutter (m), z flutter speed
// With a scene wind (Environment > Wind, ADR-0807) the plant leans with it instead, and bends and
// flutters in proportion to its speed (3 m/s = the strengths above); still air keeps params[0].
void vertex(VertexInput i, inout Vertex v) {
    float h = max(i.position.y, 0.0);
    float speed = length(i.wind.xz);
    float scale = speed > 0.01 ? min(speed / 3.0, 3.0) : 1.0;
    vec3 dir = speed > 0.01 ? vec3(i.wind.x, 0.0, i.wind.z) : i.params[0].xyz;
    dir = normalize(vec3(dir.x, 0.0, dir.z) + vec3(1e-4, 0.0, 0.0));
    float phase = dot(i.object_origin.xz, vec2(0.21, 0.17));
    float t = i.time * i.params[1].x + phase;
    // Slow gusts that never die out completely, plus a quicker back-and-forth sway.
    float gust = 0.55 + 0.45 * sin(t * 0.43 + 1.1) * sin(t * 0.17 + 2.3);
    float sway = 0.35 * sin(t * 1.9) + 0.15 * sin(t * 3.1 + 0.7);
    float bend = scale * i.params[0].w * (h * h) * 0.01 * (gust + sway * gust);
    v.world_position += dir * bend;
    v.world_position.y -= 0.15 * abs(bend) * bend / max(h, 0.5); // keep the length while bending
    // Leaf flutter: small, fast, varying across the crown, scaled up away from the trunk base.
    vec3 w = v.world_position;
    float f = sin(i.time * i.params[1].z + dot(w, vec3(1.7, 2.3, 1.3))) * sin(i.time * i.params[1].z * 0.63 + dot(w, vec3(-2.1, 0.9, 1.9)));
    v.world_position += v.normal * (f * scale * i.params[1].y * clamp(h * 0.3, 0.0, 1.0));
    // Characters and vehicles with a FoliageBender push the plant aside (ADR-0976).
    v.world_position += gamut_bend(v.world_position, h);
}
