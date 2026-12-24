// SPDX-License-Identifier: Apache-2.0
// Gamut MIMIC Groom skin binding (ADR-0974).
#include "gamut/groom/binding.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace gamut::groom {

using namespace math;

namespace {

// Orthonormal frame of a triangle (first edge, face normal, their cross) as a rotation. Returns
// false for a degenerate triangle.
bool triangle_frame(Vec3 a, Vec3 b, Vec3 c, Quat& out) noexcept {
    const Vec3 e = b - a, f = c - a;
    const Vec3 n = cross(e, f);
    const float el = length(e), nl = length(n);
    if (!(el > 1e-10f) || !(nl > 1e-14f) || !std::isfinite(el) || !std::isfinite(nl)) return false;
    const Vec3 t = e * (1.0f / el);
    const Vec3 z = n * (1.0f / nl);
    const Vec3 y = cross(z, t);
    // Columns t, y, z form a proper rotation matrix; convert (Shepperd's method).
    const float m00 = t.x, m10 = t.y, m20 = t.z;
    const float m01 = y.x, m11 = y.y, m21 = y.z;
    const float m02 = z.x, m12 = z.y, m22 = z.z;
    const float tr = m00 + m11 + m22;
    Quat q;
    if (tr > 0) {
        const float s = std::sqrt(tr + 1.0f) * 2.0f;
        q = {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25f * s};
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q = {0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
    } else if (m11 > m22) {
        const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q = {(m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s};
    } else {
        const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q = {(m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s};
    }
    out = normalize(q);
    return true;
}

Error err(std::string_view what) { return make_error(ErrorCode::InvalidArgument, std::format("groom binding: {}", what)); }

} // namespace

Result<SurfaceSelection> select_surface(std::span<const Vec3> positions, std::span<const Vec3> normals,
                                        std::span<const std::uint32_t> indices, std::span<const float> vertex_weight,
                                        float threshold) {
    const std::size_t nv = positions.size();
    if (indices.size() < 3) return err("the mesh has no triangles");
    const bool weighted = !vertex_weight.empty();
    if (weighted && vertex_weight.size() != nv) return err("the vertex weights do not match the vertex count");
    const bool has_normals = normals.size() == nv;
    SurfaceSelection out;
    std::vector<std::uint32_t> remap(nv, std::numeric_limits<std::uint32_t>::max());
    for (std::size_t t = 0; t + 2 < indices.size(); t += 3) {
        const std::uint32_t i[3] = {indices[t], indices[t + 1], indices[t + 2]};
        if (i[0] >= nv || i[1] >= nv || i[2] >= nv) return err(std::format("index {} is out of range", t));
        if (weighted && (vertex_weight[i[0]] < threshold || vertex_weight[i[1]] < threshold || vertex_weight[i[2]] < threshold))
            continue;
        for (const std::uint32_t v : i) {
            if (remap[v] == std::numeric_limits<std::uint32_t>::max()) {
                remap[v] = static_cast<std::uint32_t>(out.source_vertices.size());
                out.source_vertices.push_back(v);
                out.surface.positions.push_back(positions[v]);
                if (has_normals) out.surface.normals.push_back(normals[v]);
            }
            out.surface.indices.push_back(remap[v]);
        }
    }
    if (out.surface.indices.empty()) return err("no triangle has every vertex above the weight threshold");
    return out;
}

Result<Binding> bind_layer(const Layer& layer, const Surface& surface) {
    const std::size_t nv = surface.positions.size();
    const std::size_t tris = surface.indices.size() / 3;
    if (tris == 0) return err(std::format("layer '{}': the surface has no triangles", layer.name));
    Binding b;
    const std::size_t n = layer.guides.size();
    b.corners.resize(n);
    b.bary.resize(n);
    b.rest_inverse.resize(n);
    b.rest_root.resize(n);
    b.offset.resize(n);
    // Usable triangles, for guides whose own triangle is missing or degenerate.
    std::vector<std::uint32_t> usable;
    std::vector<Vec3> centres;
    for (std::size_t t = 0; t < tris; ++t) {
        const std::uint32_t i0 = surface.indices[t * 3], i1 = surface.indices[t * 3 + 1], i2 = surface.indices[t * 3 + 2];
        if (i0 >= nv || i1 >= nv || i2 >= nv) return err(std::format("layer '{}': index out of range", layer.name));
        Quat q;
        if (!triangle_frame(surface.positions[i0], surface.positions[i1], surface.positions[i2], q)) continue;
        usable.push_back(static_cast<std::uint32_t>(t));
        centres.push_back((surface.positions[i0] + surface.positions[i1] + surface.positions[i2]) * (1.0f / 3.0f));
    }
    if (usable.empty()) return err(std::format("layer '{}': every triangle of the surface is degenerate", layer.name));
    std::vector<std::uint32_t> verts;
    verts.reserve(n * 3);
    for (std::size_t g = 0; g < n; ++g) {
        const Guide& guide = layer.guides[g];
        std::uint32_t t = guide.triangle;
        Vec3 bary = guide.bary;
        Quat frame;
        bool ok = t < tris;
        if (ok) {
            const std::uint32_t i0 = surface.indices[t * 3], i1 = surface.indices[t * 3 + 1], i2 = surface.indices[t * 3 + 2];
            ok = triangle_frame(surface.positions[i0], surface.positions[i1], surface.positions[i2], frame);
            // A guide authored or loaded elsewhere may carry a stale triangle: its root must lie on it.
            if (ok) {
                const Vec3 p = surface.positions[i0] * bary.x + surface.positions[i1] * bary.y + surface.positions[i2] * bary.z;
                const Vec3 e = surface.positions[i1] - surface.positions[i0];
                ok = length(p - guide.root) <= std::max(length(e), 1e-4f) * 0.5f + 1e-5f;
            }
        }
        if (!ok) {
            // Nearest usable triangle centre, then the root projected into it (clamped barycentrics).
            float best = std::numeric_limits<float>::max();
            for (std::size_t k = 0; k < usable.size(); ++k) {
                const Vec3 d = centres[k] - guide.root;
                const float d2 = dot(d, d);
                if (d2 < best) best = d2, t = usable[k];
            }
            const Vec3 a = surface.positions[surface.indices[t * 3]], bb = surface.positions[surface.indices[t * 3 + 1]],
                       c = surface.positions[surface.indices[t * 3 + 2]];
            const Vec3 v0 = bb - a, v1 = c - a, v2 = guide.root - a;
            const float d00 = dot(v0, v0), d01 = dot(v0, v1), d11 = dot(v1, v1), d20 = dot(v2, v0), d21 = dot(v2, v1);
            const float den = d00 * d11 - d01 * d01;
            float v = den != 0 ? (d11 * d20 - d01 * d21) / den : 0.0f, w = den != 0 ? (d00 * d21 - d01 * d20) / den : 0.0f;
            v = std::clamp(v, 0.0f, 1.0f), w = std::clamp(w, 0.0f, 1.0f - v);
            bary = {1.0f - v - w, v, w};
            (void)triangle_frame(a, bb, c, frame);
        }
        const std::array<std::uint32_t, 3> corner{surface.indices[t * 3], surface.indices[t * 3 + 1], surface.indices[t * 3 + 2]};
        b.corners[g] = corner;
        b.bary[g] = bary;
        b.rest_inverse[g] = frame.conjugate();
        // The rest root is the guide's own first point: the binding then reproduces the rest pose
        // exactly when the surface has not moved, even if the root sits a hair off the triangle.
        b.rest_root[g] = guide.points.empty() ? guide.root : guide.points[0];
        const Vec3 on_tri = surface.positions[corner[0]] * bary.x + surface.positions[corner[1]] * bary.y +
                            surface.positions[corner[2]] * bary.z;
        b.offset[g] = frame.conjugate().rotate(b.rest_root[g] - on_tri);
        verts.insert(verts.end(), corner.begin(), corner.end());
    }
    std::sort(verts.begin(), verts.end());
    verts.erase(std::unique(verts.begin(), verts.end()), verts.end());
    b.vertices = std::move(verts);
    return b;
}

void bound_roots(const Binding& b, std::span<const Vec3> deformed, float scale, std::vector<Attachment>& out) {
    const std::size_t n = b.size();
    out.resize(n);
    const float s = std::isfinite(scale) && scale > 0 ? scale : 1.0f;
    for (std::size_t g = 0; g < n; ++g) {
        const auto& c = b.corners[g];
        if (c[0] >= deformed.size() || c[1] >= deformed.size() || c[2] >= deformed.size()) {
            out[g] = {b.rest_root[g] * (1.0f - s), {}, s}; // missing data: stay at rest
            continue;
        }
        const Vec3 p0 = deformed[c[0]], p1 = deformed[c[1]], p2 = deformed[c[2]];
        const Vec3 bary = b.bary[g];
        const Vec3 root = p0 * bary.x + p1 * bary.y + p2 * bary.z;
        Quat now;
        Quat rot{};
        if (triangle_frame(p0, p1, p2, now)) rot = normalize(now * b.rest_inverse[g]);
        // Attachment maps a rest point p to position + rot * (p * s); choose position so the rest
        // root lands on the deformed triangle point plus its rest offset, carried by the triangle.
        const Vec3 off = g < b.offset.size() ? b.offset[g] : Vec3{};
        const Vec3 lifted = root + normalize(rot * b.rest_inverse[g].conjugate()).rotate(off * s);
        out[g] = {lifted - rot.rotate(b.rest_root[g] * s), rot, s};
    }
}

SurfaceMorphs select_morphs(const SurfaceSelection& selection, std::span<const std::uint32_t> needed,
                            std::span<const MorphTargetView> targets) {
    SurfaceMorphs out;
    // Source vertex -> surface vertex for the needed vertices, sorted by source index so each
    // target's ascending vertex list is merged in one pass.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> wanted;
    wanted.reserve(needed.size());
    for (const std::uint32_t v : needed)
        if (v < selection.source_vertices.size()) wanted.emplace_back(selection.source_vertices[v], v);
    std::sort(wanted.begin(), wanted.end());
    for (std::size_t t = 0; t < targets.size(); ++t) {
        const MorphTargetView& mt = targets[t];
        const std::size_t n = std::min(mt.vertices.size(), mt.positions.size());
        SurfaceMorphs::Target kept;
        kept.target = static_cast<std::uint32_t>(t);
        std::size_t a = 0, b = 0;
        while (a < n && b < wanted.size()) {
            if (mt.vertices[a] < wanted[b].first) {
                ++a;
            } else if (wanted[b].first < mt.vertices[a]) {
                ++b;
            } else {
                const Vec3 d = mt.positions[a];
                if ((d.x != 0 || d.y != 0 || d.z != 0) && std::isfinite(d.x + d.y + d.z)) {
                    kept.vertices.push_back(wanted[b].second);
                    kept.deltas.push_back(d);
                }
                ++b; // a source vertex can only be selected once; keep `a` for safety
            }
        }
        if (!kept.vertices.empty()) out.targets.push_back(std::move(kept));
    }
    return out;
}

bool morph_surface(const SurfaceMorphs& morphs, std::span<const float> weights, std::span<const Vec3> rest,
                   std::span<const std::uint32_t> needed, std::vector<Vec3>& out) {
    if (out.size() < rest.size()) out.resize(rest.size());
    for (const std::uint32_t v : needed)
        if (v < rest.size()) out[v] = rest[v];
    bool any = false;
    for (const SurfaceMorphs::Target& t : morphs.targets) {
        const float w = t.target < weights.size() ? weights[t.target] : 0.0f;
        if (w == 0 || !std::isfinite(w)) continue;
        any = true;
        for (std::size_t k = 0; k < t.vertices.size(); ++k)
            if (t.vertices[k] < out.size()) out[t.vertices[k]] = out[t.vertices[k]] + t.deltas[k] * w;
    }
    return any;
}

void place_guides(const Layer& layer, std::span<const Attachment> roots, std::vector<Vec3>& out) {
    out.clear();
    const std::size_t per = layer.style.segments + 1;
    out.reserve(layer.guides.size() * per);
    for (std::size_t g = 0; g < layer.guides.size(); ++g) {
        const Attachment& a = roots.empty() ? Attachment{} : roots[roots.size() == 1 ? 0 : std::min(g, roots.size() - 1)];
        for (const Vec3 p : layer.guides[g].points) out.push_back(a.position + a.rotation.rotate(p * a.scale));
    }
}

} // namespace gamut::groom
