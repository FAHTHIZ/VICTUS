// SPDX-License-Identifier: Apache-2.0
// MIMIC photo-fit landmark table builder (ADR-0670), step 1 of tools/anatomy/fit/bake_landmarks.py.
//
//   landmark_rays ray  PIXELS.txt OUT.txt [preset=ID] [yaw=DEG] [pitch=DEG] [dist=M] [tx=M] [ty=M] [w=PX] [h=PX]
//   landmark_rays snap POINTS.txt OUT.txt
//   landmark_rays verts - OUT.txt [preset=ID]
//
// `ray` uses exactly the camera of tools/anatomy/review/mimic_look.cpp (24 degree vertical fov,
// orbiting the mean of the sclera vertices) and casts one ray per "x y" pixel line against the
// skin part only, so brows, lashes and eyes never occlude a landmark. Each output line is
// "hit a b c wa wb wc X Y Z" (render-vertex ids of the skin triangle, barycentric weights and the
// hit point in metres on the generated body) or "miss".
// `snap` reads "X Y Z" lines (points on the mean body) and writes the closest skin surface point of
// the mean body in the same format. Not part of the build; compile like mimic_look.
#include "gamut/anatomy/anatomy.hpp"
#include "gamut/anatomy/mimic.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace gamut;
using namespace gamut::anatomy;
using math::Vec3;

namespace {

Vec3 closest_on_tri(Vec3 p, Vec3 a, Vec3 b, Vec3 c, float& wa, float& wb, float& wc) {
    // Ericson, Real-Time Collision Detection 5.1.5, returning barycentric weights.
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = math::dot(ab, ap), d2 = math::dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return wa = 1, wb = 0, wc = 0, a;
    const Vec3 bp = p - b;
    const float d3 = math::dot(ab, bp), d4 = math::dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return wa = 0, wb = 1, wc = 0, b;
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) {
        const float v = d1 / (d1 - d3);
        return wa = 1 - v, wb = v, wc = 0, a + ab * v;
    }
    const Vec3 cp = p - c;
    const float d5 = math::dot(ab, cp), d6 = math::dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return wa = 0, wb = 0, wc = 1, c;
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) {
        const float w = d2 / (d2 - d6);
        return wa = 1 - w, wb = 0, wc = w, a + ac * w;
    }
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) {
        const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return wa = 0, wb = 1 - w, wc = w, b + (c - b) * w;
    }
    const float den = 1.0f / (va + vb + vc);
    wb = vb * den, wc = vc * den, wa = 1 - wb - wc;
    return a + ab * wb + ac * wc;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 4) return std::fprintf(stderr, "usage: landmark_rays ray|snap IN.txt OUT.txt [camera keys]\n"), 2;
    const std::string mode = argv[1];
    float yaw = 0, dist = 0.55f, pitch = 0, target_dy = -0.03f, target_dx = 0;
    int W = 640, H = 800;
    std::string preset_id;
    for (int i = 4; i < argc; ++i) {
        const std::string a = argv[i];
        const auto e = a.find('=');
        const std::string k = a.substr(0, e), v = e == std::string::npos ? "" : a.substr(e + 1);
        const float f = std::strtof(v.c_str(), nullptr);
        if (k == "yaw") yaw = f;
        else if (k == "pitch") pitch = f;
        else if (k == "dist") dist = f;
        else if (k == "tx") target_dx = f;
        else if (k == "ty") target_dy = f;
        else if (k == "w") W = int(f);
        else if (k == "h") H = int(f);
        else if (k == "preset") preset_id = v;
        else return std::fprintf(stderr, "unknown option %s\n", k.c_str()), 2;
    }
    mimic::Design d;
    if (!preset_id.empty()) {
        const mimic::Preset* pr = mimic::find_preset(preset_id);
        if (!pr) return std::fprintf(stderr, "unknown preset %s\n", preset_id.c_str()), 2;
        d = pr->design;
    }
    const Body body = mimic::generate(d.resolve());
    const BodyPart* skin = nullptr;
    Vec3 eyes{};
    int ne = 0;
    for (const BodyPart& p : body.parts) {
        if (p.name == "skin") skin = &p;
        if (p.name == "eye_sclera")
            for (std::uint32_t i = 0; i < p.index_count; ++i) eyes = eyes + body.positions[body.indices[p.first_index + i]], ++ne;
    }
    if (!skin) return std::fprintf(stderr, "no skin part\n"), 1;
    FILE* in = std::fopen(mode == "verts" ? "/dev/null" : argv[2], "r");
    FILE* out = std::fopen(argv[3], "w");
    if (!in || !out) return std::fprintf(stderr, "cannot open files\n"), 1;
    const auto tri = [&](std::uint32_t t, int k) { return body.indices[skin->first_index + t * 3 + std::uint32_t(k)]; };
    const std::uint32_t nt = skin->index_count / 3;
    if (mode == "ray") {
        const Vec3 target = eyes / float(std::max(ne, 1)) + Vec3{target_dx, target_dy, 0};
        const float ya = yaw * 3.14159265f / 180.0f, pa = pitch * 3.14159265f / 180.0f;
        const Vec3 fwd = math::normalize(Vec3{-std::sin(ya) * std::cos(pa), -std::sin(pa), -std::cos(ya) * std::cos(pa)});
        const Vec3 eye = target - fwd * dist;
        const Vec3 right = math::normalize(math::cross(fwd, Vec3{0, 1, 0})), up = math::cross(right, fwd);
        const float focal = 1.0f / std::tan(0.5f * 24.0f * 3.14159265f / 180.0f);
        float px = 0, py = 0;
        while (std::fscanf(in, "%f %f", &px, &py) == 2) {
            const float nx = (px - float(W) * 0.5f) / (float(H) * 0.5f) / focal, ny = (float(H) * 0.5f - py) / (float(H) * 0.5f) / focal;
            const Vec3 dir = math::normalize(fwd + right * nx + up * ny);
            float best = 1e9f, ba = 0, bb = 0;
            std::uint32_t bt = ~0u;
            for (std::uint32_t t = 0; t < nt; ++t) { // Moller-Trumbore, both faces
                const Vec3 p0 = body.positions[tri(t, 0)], e1 = body.positions[tri(t, 1)] - p0, e2 = body.positions[tri(t, 2)] - p0;
                const Vec3 pv = math::cross(dir, e2);
                const float det = math::dot(e1, pv);
                if (std::abs(det) < 1e-12f) continue;
                const Vec3 tv = eye - p0;
                const float u = math::dot(tv, pv) / det;
                if (u < 0 || u > 1) continue;
                const Vec3 qv = math::cross(tv, e1);
                const float v = math::dot(dir, qv) / det;
                if (v < 0 || u + v > 1) continue;
                const float s = math::dot(e2, qv) / det;
                if (s > 0 && s < best) best = s, bt = t, ba = u, bb = v;
            }
            if (bt == ~0u) {
                std::fprintf(out, "miss\n");
                continue;
            }
            Vec3 h = eye + dir * best;
            // The eye openings are holes in the skin: a lid landmark ray that meets the eyeball
            // first belongs on the nearest lid margin, not on skin behind the eye.
            float eye_t = 1e9f;
            for (const BodyPart& p : body.parts) {
                if (p.name != "eye_sclera" && p.name != "eye_cornea" && p.name != "eye_iris") continue;
                for (std::uint32_t t = 0; t + 2 < p.index_count; t += 3) {
                    const Vec3 p0 = body.positions[body.indices[p.first_index + t]];
                    const Vec3 e1 = body.positions[body.indices[p.first_index + t + 1]] - p0, e2 = body.positions[body.indices[p.first_index + t + 2]] - p0;
                    const Vec3 pv = math::cross(dir, e2);
                    const float det = math::dot(e1, pv);
                    if (std::abs(det) < 1e-12f) continue;
                    const Vec3 tv = eye - p0;
                    const float u = math::dot(tv, pv) / det;
                    if (u < 0 || u > 1) continue;
                    const Vec3 qv = math::cross(tv, e1);
                    const float v = math::dot(dir, qv) / det;
                    if (v < 0 || u + v > 1) continue;
                    const float s = math::dot(e2, qv) / det;
                    if (s > 0) eye_t = std::min(eye_t, s);
                }
            }
            if (eye_t < best) {
                const Vec3 q = eye + dir * eye_t;
                float bd = 1e9f;
                for (std::uint32_t t = 0; t < nt; ++t) {
                    float a = 0, b = 0, c = 0;
                    const Vec3 r = closest_on_tri(q, body.positions[tri(t, 0)], body.positions[tri(t, 1)], body.positions[tri(t, 2)], a, b, c);
                    const float dd = math::dot(r - q, r - q);
                    if (dd < bd) bd = dd, bt = t, ba = b, bb = c, h = r;
                }
            }
            std::fprintf(out, "hit %u %u %u %.6f %.6f %.6f %.6f %.6f %.6f\n", tri(bt, 0), tri(bt, 1), tri(bt, 2), 1 - ba - bb, ba, bb, h.x, h.y, h.z);
        }
    } else if (mode == "snap") {
        float x = 0, y = 0, z = 0;
        while (std::fscanf(in, "%f %f %f", &x, &y, &z) == 3) {
            const Vec3 p{x, y, z};
            float best = 1e9f, wa = 0, wb = 0, wc = 0;
            std::uint32_t bt = 0;
            Vec3 bh{};
            for (std::uint32_t t = 0; t < nt; ++t) {
                float a = 0, b = 0, c = 0;
                const Vec3 q = closest_on_tri(p, body.positions[tri(t, 0)], body.positions[tri(t, 1)], body.positions[tri(t, 2)], a, b, c);
                const float dd = math::dot(q - p, q - p);
                if (dd < best) best = dd, bt = t, wa = a, wb = b, wc = c, bh = q;
            }
            std::fprintf(out, "hit %u %u %u %.6f %.6f %.6f %.6f %.6f %.6f\n", tri(bt, 0), tri(bt, 1), tri(bt, 2), wa, wb, wc, bh.x, bh.y, bh.z);
        }
    } else if (mode == "verts") { // every render-vertex position of the body, "X Y Z" per line
        for (const Vec3& v : body.positions) std::fprintf(out, "%.6f %.6f %.6f\n", v.x, v.y, v.z);
    } else return std::fprintf(stderr, "unknown mode %s\n", mode.c_str()), 2;
    std::fclose(in);
    std::fclose(out);
    return 0;
}
