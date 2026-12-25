// MIMIC anatomical-foundation inspection (docs/MIMIC_FOUNDATION.md).
//
//   mimic_inspect OUT_DIR [preset=ID | seed=N] [ss=2] [size=900]
//
// Builds the neutral reference body (no hair, clothing or accessories) and writes:
//   report.md / report.json  geometry, UV, normals, weights, skeleton, symmetry and deformation
//                            measurements, each with a pass / warn / fail verdict
//   view_*.ppm               full-body front, back, side and three-quarter (same light, same lens)
//   wire_*.ppm               the same views with the triangle wireframe
//   skel_*.ppm               shaded body with the skeleton drawn through it
//   close_*.ppm              hands, feet, face, shoulder, elbow, knee, torso and back close-ups
//   pose_*.ppm               each pose preset, front and three-quarter, with the rest body ghosted
//   regions_*.ppm            dominant-joint region masks
//   uv_layout.ppm            the skin UV layout (seams, flipped and overlapping triangles marked)
//   mimic_reference.glb      the exported asset (validate and re-import with check_glb.py)
//
// Build like mimic_look (README.md).
#include "gamut/anatomy/anatomy.hpp"
#include "gamut/anatomy/mimic.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <numeric>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

using namespace gamut;
using namespace gamut::anatomy;
using math::Vec3;

namespace {

Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 mul(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
using math::cross;
using math::dot;
float len(Vec3 a) { return std::sqrt(dot(a, a)); }
Vec3 unit(Vec3 a) {
    const float l = len(a);
    return l > 1e-20f ? mul(a, 1.0f / l) : Vec3{0, 1, 0};
}

// ---- Image -----------------------------------------------------------------------------------
struct Image {
    int w{0}, h{0};
    std::vector<float> rgb;
    Image(int W, int H, Vec3 bg = {0.16f, 0.17f, 0.19f}) : w(W), h(H), rgb(std::size_t(W * H) * 3) {
        for (int i = 0; i < W * H; ++i) rgb[std::size_t(i) * 3] = bg.x, rgb[std::size_t(i) * 3 + 1] = bg.y, rgb[std::size_t(i) * 3 + 2] = bg.z;
    }
    void put(int x, int y, Vec3 c, float a = 1) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        float* p = &rgb[(std::size_t(y) * std::size_t(w) + std::size_t(x)) * 3];
        p[0] = p[0] * (1 - a) + c.x * a, p[1] = p[1] * (1 - a) + c.y * a, p[2] = p[2] * (1 - a) + c.z * a;
    }
    void line(float x0, float y0, float x1, float y1, Vec3 c, float a = 1) {
        const int n = int(std::max(std::abs(x1 - x0), std::abs(y1 - y0))) + 1;
        for (int i = 0; i <= n; ++i) {
            const float t = float(i) / float(n);
            put(int(x0 + (x1 - x0) * t), int(y0 + (y1 - y0) * t), c, a);
        }
    }
    void disc(float cx, float cy, float r, Vec3 c) {
        for (int y = int(cy - r); y <= int(cy + r); ++y)
            for (int x = int(cx - r); x <= int(cx + r); ++x)
                if ((float(x) - cx) * (float(x) - cx) + (float(y) - cy) * (float(y) - cy) <= r * r) put(x, y, c);
    }
    [[nodiscard]] Image down(int ss) const {
        Image o(w / ss, h / ss);
        for (int y = 0; y < o.h; ++y)
            for (int x = 0; x < o.w; ++x)
                for (int c = 0; c < 3; ++c) {
                    float s = 0;
                    for (int j = 0; j < ss; ++j)
                        for (int i = 0; i < ss; ++i) s += rgb[(std::size_t(y * ss + j) * std::size_t(w) + std::size_t(x * ss + i)) * 3 + std::size_t(c)];
                    o.rgb[(std::size_t(y) * std::size_t(o.w) + std::size_t(x)) * 3 + std::size_t(c)] = s / float(ss * ss);
                }
        return o;
    }
    bool save(const std::string& path) const {
        std::FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) return false;
        std::fprintf(f, "P6\n%d %d\n255\n", w, h);
        std::vector<std::uint8_t> b(rgb.size());
        for (std::size_t i = 0; i < rgb.size(); ++i) {
            const float l = std::clamp(rgb[i], 0.0f, 1.0f);
            b[i] = std::uint8_t(std::lround(255.0f * (l <= 0.0031308f ? 12.92f * l : 1.055f * std::pow(l, 1 / 2.4f) - 0.055f)));
        }
        std::fwrite(b.data(), 1, b.size(), f);
        return std::fclose(f) == 0;
    }
};

// ---- Camera and rasteriser -------------------------------------------------------------------
struct Camera {
    Vec3 eye, fwd, right, up;
    float focal; // pixels
    float cx, cy;
    [[nodiscard]] Vec3 project(Vec3 p) const { // x, y in pixels, z = depth
        const Vec3 d = sub(p, eye);
        const float z = dot(d, fwd);
        return {cx + focal * dot(d, right) / z, cy - focal * dot(d, up) / z, z};
    }
};
Camera look(Vec3 target, float yaw_deg, float pitch_deg, float dist, float fov_deg, int W, int H) {
    const float yaw = yaw_deg * 3.14159265f / 180.0f, pitch = pitch_deg * 3.14159265f / 180.0f;
    // yaw 0 looks at the body's front (+Z faces the camera).
    const Vec3 dir{std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    Camera c;
    c.eye = add(target, mul(dir, dist));
    c.fwd = unit(sub(target, c.eye));
    c.right = unit(cross(c.fwd, Vec3{0, 1, 0}));
    c.up = cross(c.right, c.fwd);
    c.focal = 0.5f * float(H) / std::tan(0.5f * fov_deg * 3.14159265f / 180.0f);
    c.cx = 0.5f * float(W), c.cy = 0.5f * float(H);
    return c;
}

struct Raster {
    int w, h;
    std::vector<float> depth;
    std::vector<std::int32_t> tri;
    std::vector<std::array<float, 3>> bary;
    std::vector<float> edge_px; // distance to the nearest triangle edge in pixels
    Raster(int W, int H) : w(W), h(H), depth(std::size_t(W * H), 1e30f), tri(std::size_t(W * H), -1), bary(std::size_t(W * H)), edge_px(std::size_t(W * H), 1e9f) {}
};
// Per triangle: bit k hides the edge opposite vertex k in wireframes (the diagonal of a paired quad).
std::vector<std::uint8_t> g_hide_edge;

void rasterise(Raster& r, const Camera& cam, const std::vector<Vec3>& P, const std::vector<std::uint32_t>& I, std::uint32_t first, std::uint32_t count) {
    for (std::uint32_t t = first; t + 2 < first + count + 1 && t + 2 < I.size(); t += 3) {
        const Vec3 a = cam.project(P[I[t]]), b = cam.project(P[I[t + 1]]), c = cam.project(P[I[t + 2]]);
        if (a.z <= 0.01f || b.z <= 0.01f || c.z <= 0.01f) continue;
        const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (std::abs(area) < 1e-12f) continue;
        const int x0 = std::max(0, int(std::floor(std::min({a.x, b.x, c.x})))), x1 = std::min(r.w - 1, int(std::ceil(std::max({a.x, b.x, c.x}))));
        const int y0 = std::max(0, int(std::floor(std::min({a.y, b.y, c.y})))), y1 = std::min(r.h - 1, int(std::ceil(std::max({a.y, b.y, c.y}))));
        const float la = std::hypot(c.x - b.x, c.y - b.y), lb = std::hypot(a.x - c.x, a.y - c.y), lc = std::hypot(b.x - a.x, b.y - a.y);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const float px = float(x) + 0.5f, py = float(y) + 0.5f;
                const float w0 = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) / area;
                const float w1 = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) / area;
                const float w2 = 1 - w0 - w1;
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                // Perspective-correct depth is close enough for review at these distances.
                const float z = w0 * a.z + w1 * b.z + w2 * c.z;
                const std::size_t i = std::size_t(y) * std::size_t(r.w) + std::size_t(x);
                if (z >= r.depth[i]) continue;
                r.depth[i] = z, r.tri[i] = std::int32_t(t), r.bary[i] = {w0, w1, w2};
                const float A2 = std::abs(area);
                const std::uint8_t hide = t / 3 < g_hide_edge.size() ? g_hide_edge[t / 3] : 0;
                r.edge_px[i] = std::min({hide & 1 ? 1e9f : w0 * A2 / std::max(la, 1e-6f), hide & 2 ? 1e9f : w1 * A2 / std::max(lb, 1e-6f), hide & 4 ? 1e9f : w2 * A2 / std::max(lc, 1e-6f)});
            }
    }
}

struct ShadeOptions {
    bool wire{false};
    const std::vector<Vec3>* tint{nullptr}; // per vertex colour (region masks)
    Vec3 base{0.72f, 0.70f, 0.68f};
};
// Clay shading: key light from the upper front left, cool fill, rim from behind, soft ambient.
void shade(Image& img, const Raster& r, const Camera& cam, const std::vector<Vec3>& N, const std::vector<std::uint32_t>& I, const ShadeOptions& o) {
    const Vec3 key = unit({-0.45f, 0.65f, 0.6f}), fill = unit({0.6f, 0.1f, 0.5f}), rim = unit({0.2f, 0.4f, -0.9f});
    for (int y = 0; y < r.h; ++y)
        for (int x = 0; x < r.w; ++x) {
            const std::size_t i = std::size_t(y) * std::size_t(r.w) + std::size_t(x);
            const std::int32_t t = r.tri[i];
            if (t < 0) continue;
            const auto& b = r.bary[i];
            const std::uint32_t ia = I[std::size_t(t)], ib = I[std::size_t(t) + 1], ic = I[std::size_t(t) + 2];
            Vec3 n = unit(add(add(mul(N[ia], b[0]), mul(N[ib], b[1])), mul(N[ic], b[2])));
            // View-space light: the rig turns with the camera so every view is lit alike.
            const Vec3 nv{dot(n, cam.right), dot(n, cam.up), -dot(n, cam.fwd)};
            Vec3 base = o.base;
            if (o.tint) base = add(add(mul((*o.tint)[ia], b[0]), mul((*o.tint)[ib], b[1])), mul((*o.tint)[ic], b[2]));
            const float lk = std::max(0.0f, dot(nv, key)), lf = std::max(0.0f, dot(nv, fill)), lr = std::pow(std::max(0.0f, 1.0f - nv.z), 3.0f) * std::max(0.0f, dot(nv, rim) + 0.6f);
            const Vec3 h = unit(add(key, Vec3{0, 0, 1}));
            const float spec = 0.08f * std::pow(std::max(0.0f, dot(nv, h)), 24.0f);
            const float l = 0.09f + 0.85f * lk + 0.22f * lf + 0.35f * lr;
            Vec3 c{base.x * l + spec, base.y * l + spec, base.z * l + spec * 1.05f};
            if (o.wire) {
                const float e = r.edge_px[i];
                if (e < 1.1f) {
                    const float a = std::clamp(1.1f - e, 0.0f, 1.0f) * 0.85f;
                    c = add(mul(c, 1 - a), mul(Vec3{0.05f, 0.16f, 0.28f}, a));
                }
            }
            img.put(x, y, c);
        }
}

// ---- Mesh analysis ---------------------------------------------------------------------------
struct Weld {
    std::vector<std::uint32_t> id; // vertex -> welded id
    std::uint32_t count{0};
};
Weld weld(const std::vector<Vec3>& P, float eps = 1e-6f) {
    Weld w;
    w.id.resize(P.size());
    std::unordered_map<std::int64_t, std::vector<std::uint32_t>> grid;
    const float cell = 1e-4f;
    const auto key = [&](int x, int y, int z) { return (std::int64_t(x) * 73856093) ^ (std::int64_t(y) * 19349663) ^ (std::int64_t(z) * 83492791); };
    std::vector<std::uint32_t> rep;
    for (std::size_t v = 0; v < P.size(); ++v) {
        const int x = int(std::floor(P[v].x / cell)), y = int(std::floor(P[v].y / cell)), z = int(std::floor(P[v].z / cell));
        std::int64_t found = -1;
        for (int dx = -1; dx <= 1 && found < 0; ++dx)
            for (int dy = -1; dy <= 1 && found < 0; ++dy)
                for (int dz = -1; dz <= 1 && found < 0; ++dz) {
                    const auto it = grid.find(key(x + dx, y + dy, z + dz));
                    if (it == grid.end()) continue;
                    for (const std::uint32_t o : it->second)
                        if (len(sub(P[o], P[v])) <= eps) {
                            found = w.id[o];
                            break;
                        }
                }
        if (found >= 0) w.id[v] = std::uint32_t(found);
        else {
            w.id[v] = w.count++;
            grid[key(x, y, z)].push_back(std::uint32_t(v));
        }
    }
    return w;
}

// Triangle-triangle intersection (Möller 1997 plane rejection, then edge crossings).
bool tri_tri(const Vec3 a[3], const Vec3 b[3]) {
    const auto plane_side = [](const Vec3 p[3], const Vec3 q[3], float d[3]) {
        const Vec3 n = cross(sub(p[1], p[0]), sub(p[2], p[0]));
        for (int i = 0; i < 3; ++i)
            d[i] = dot(n, sub(q[i], p[0])); // from p[0]: from the origin, rounding flips it
        const float s = len(n) * 1e-7f;
        for (int i = 0; i < 3; ++i)
            if (std::abs(d[i]) < s) d[i] = 0;
        return n;
    };
    float db[3], da[3];
    const Vec3 na = plane_side(a, b, db);
    if ((db[0] > 0 && db[1] > 0 && db[2] > 0) || (db[0] < 0 && db[1] < 0 && db[2] < 0)) return false;
    const Vec3 nb = plane_side(b, a, da);
    if ((da[0] > 0 && da[1] > 0 && da[2] > 0) || (da[0] < 0 && da[1] < 0 && da[2] < 0)) return false;
    if (da[0] == 0 && da[1] == 0 && da[2] == 0) return false; // coplanar: ignored (touching skin)
    // Edge crossings, not Moller's projection onto the planes' line, which is noise when the
    // triangles are nearly parallel (false hits on the refined navel and nipples, ADR-0646).
    (void)na, (void)nb;
    const auto crosses = [](Vec3 p, Vec3 q, const Vec3 t[3]) {
        const Vec3 e1 = sub(t[1], t[0]), e2 = sub(t[2], t[0]), d = sub(q, p), h = cross(d, e2);
        const float det = dot(e1, h);
        if (std::abs(det) < 1e-20f) return false;
        const Vec3 s = sub(p, t[0]);
        const float u = dot(s, h) / det;
        if (u <= 0 || u >= 1) return false;
        const Vec3 qv = cross(s, e1);
        const float v = dot(d, qv) / det;
        if (v <= 0 || u + v >= 1) return false;
        const float w = dot(e2, qv) / det;
        return w > 0 && w < 1;
    };
    for (int i = 0; i < 3; ++i)
        if (crosses(a[i], a[(i + 1) % 3], b) || crosses(b[i], b[(i + 1) % 3], a)) return true;
    return false;
}

struct Intersections {
    std::size_t pairs{0};
    std::vector<std::uint32_t> tris; // triangles involved (first index into I)
};
// Intersecting triangle pairs of one part, ignoring pairs that share a welded vertex.
Intersections self_intersections(const std::vector<Vec3>& P, const std::vector<std::uint32_t>& I, std::uint32_t first, std::uint32_t count, const Weld& W) {
    Intersections out;
    const std::uint32_t n = count / 3;
    Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    for (std::uint32_t i = first; i < first + count; ++i) lo = math::min(lo, P[I[i]]), hi = math::max(hi, P[I[i]]);
    const float cell = 0.012f;
    const auto cid = [&](float v, float o) { return int(std::floor((v - o) / cell)); };
    std::unordered_map<std::int64_t, std::vector<std::uint32_t>> grid;
    const auto key = [](int x, int y, int z) { return (std::int64_t(x) << 42) ^ (std::int64_t(y) << 21) ^ std::int64_t(z); };
    for (std::uint32_t t = 0; t < n; ++t) {
        const std::uint32_t b = first + 3 * t;
        Vec3 l = P[I[b]], h = P[I[b]];
        for (int k = 1; k < 3; ++k) l = math::min(l, P[I[b + std::uint32_t(k)]]), h = math::max(h, P[I[b + std::uint32_t(k)]]);
        for (int x = cid(l.x, lo.x); x <= cid(h.x, lo.x); ++x)
            for (int y = cid(l.y, lo.y); y <= cid(h.y, lo.y); ++y)
                for (int z = cid(l.z, lo.z); z <= cid(h.z, lo.z); ++z) grid[key(x, y, z)].push_back(t);
    }
    std::vector<char> hit(n, 0);
    std::unordered_map<std::uint64_t, char> tested;
    for (const auto& [k, list] : grid)
        for (std::size_t i = 0; i < list.size(); ++i)
            for (std::size_t j = i + 1; j < list.size(); ++j) {
                const std::uint32_t ta = std::min(list[i], list[j]), tb = std::max(list[i], list[j]);
                const std::uint64_t pk = (std::uint64_t(ta) << 32) | tb;
                if (!tested.emplace(pk, 1).second) continue;
                const std::uint32_t ba = first + 3 * ta, bb = first + 3 * tb;
                bool share = false;
                for (int u = 0; u < 3 && !share; ++u)
                    for (int v = 0; v < 3; ++v)
                        if (W.id[I[ba + std::uint32_t(u)]] == W.id[I[bb + std::uint32_t(v)]]) share = true;
                if (share) continue;
                const Vec3 A[3] = {P[I[ba]], P[I[ba + 1]], P[I[ba + 2]]}, B[3] = {P[I[bb]], P[I[bb + 1]], P[I[bb + 2]]};
                if (tri_tri(A, B)) {
                    ++out.pairs, hit[ta] = hit[tb] = 1;
                    if (std::getenv("MIMIC_DIAG_PAIRS") && out.pairs < 6)
                        std::fprintf(stderr, "pair A (%.4f %.4f %.4f)(%.4f %.4f %.4f)(%.4f %.4f %.4f)  B (%.4f %.4f %.4f)(%.4f %.4f %.4f)(%.4f %.4f %.4f)\n", double(A[0].x), double(A[0].y), double(A[0].z), double(A[1].x), double(A[1].y), double(A[1].z), double(A[2].x), double(A[2].y), double(A[2].z), double(B[0].x), double(B[0].y), double(B[0].z), double(B[1].x), double(B[1].y), double(B[1].z), double(B[2].x), double(B[2].y), double(B[2].z));
                }
            }
    for (std::uint32_t t = 0; t < n; ++t)
        if (hit[t]) out.tris.push_back(first + 3 * t);
    return out;
}

double signed_volume(const std::vector<Vec3>& P, const std::vector<std::uint32_t>& I, std::uint32_t first, std::uint32_t count) {
    double v = 0;
    for (std::uint32_t t = first; t + 2 < first + count + 1; t += 3) v += double(dot(P[I[t]], cross(P[I[t + 1]], P[I[t + 2]]))) / 6.0;
    return v;
}

// Area-weighted face normals over [first, first + count) only (the skin), welded across UV seams:
// the cavity and socket parts fold back at the lip and lid margins and are not the skin's surface.
std::vector<Vec3> face_normals_to_vertex(const std::vector<Vec3>& P, const std::vector<std::uint32_t>& I, const Weld& W,
                                         std::size_t first, std::size_t count) {
    std::vector<Vec3> acc(W.count, Vec3{0, 0, 0}), out(P.size());
    for (std::size_t t = first; t + 2 < first + count; t += 3) {
        const Vec3 n = cross(sub(P[I[t + 1]], P[I[t]]), sub(P[I[t + 2]], P[I[t]]));
        for (int k = 0; k < 3; ++k) acc[W.id[I[t + std::size_t(k)]]] = add(acc[W.id[I[t + std::size_t(k)]]], n);
    }
    for (std::size_t v = 0; v < P.size(); ++v) out[v] = unit(acc[W.id[v]]);
    return out;
}

const char* verdict(bool pass, bool warn = false) { return pass ? "pass" : (warn ? "warn" : "FAIL"); }

std::string fmt(const char* f, double a) {
    char b[64];
    std::snprintf(b, sizeof b, f, a);
    return b;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return std::fprintf(stderr, "usage: mimic_inspect OUT_DIR [preset=ID|seed=N] [ss=2] [size=900]\n"), 2;
    const std::string out = argv[1];
    std::string preset;
    std::uint64_t seed = 0;
    int ss = 2, size = 900;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        const auto eq = a.find('=');
        const std::string k = a.substr(0, eq), v = eq == std::string::npos ? "" : a.substr(eq + 1);
        if (k == "preset") preset = v;
        else if (k == "seed") seed = std::strtoull(v.c_str(), nullptr, 10);
        else if (k == "ss") ss = std::max(1, std::atoi(v.c_str()));
        else if (k == "size") size = std::max(200, std::atoi(v.c_str()));
        else return std::fprintf(stderr, "unknown option %s\n", k.c_str()), 2;
    }
    mimic::Design d = seed ? mimic::random(seed) : mimic::Design{};
    if (!preset.empty()) {
        const mimic::Preset* p = mimic::find_preset(preset);
        if (!p) return std::fprintf(stderr, "unknown preset %s\n", preset.c_str()), 2;
        d = p->design;
    }
    const Body body = mimic::generate(d.resolve());
    const BodyPart& skin = body.parts[0];
    const auto& P = body.positions;
    const auto& I = body.indices;
    const Weld W = weld(P);

    std::ostringstream md, js;
    md << "# MIMIC anatomical foundation inspection\n\n";
    md << "Body: " << (preset.empty() ? (seed ? "seed " + std::to_string(seed) : std::string("mean (MHR average)")) : "preset " + preset) << ".\n\n";
    js << "{";
    int fails = 0, warns = 0;
    const auto row = [&](const std::string& what, const std::string& value, const char* v) {
        md << "| " << what << " | " << value << " | " << v << " |\n";
        if (v[0] == 'F') ++fails;
        if (v[0] == 'w') ++warns;
    };

    // ---- Parts and counts ----
    md << "## Parts\n\n| Part | Triangles | Vertices |\n|---|---|---|\n";
    for (const BodyPart& p : body.parts) {
        std::vector<char> used(P.size(), 0);
        std::size_t nv = 0;
        for (std::uint32_t i = 0; i < p.index_count; ++i)
            if (!used[I[p.first_index + i]]) used[I[p.first_index + i]] = 1, ++nv;
        md << "| " << p.name << " | " << p.index_count / 3 << " | " << nv << " |\n";
    }
    md << "\n## Checks\n\n| Check | Value | Verdict |\n|---|---|---|\n";

    // ---- Scale and orientation ----
    Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    for (std::uint32_t i = 0; i < skin.index_count; ++i) lo = math::min(lo, P[I[skin.first_index + i]]), hi = math::max(hi, P[I[skin.first_index + i]]);
    const auto jpos = [&](const char* n) {
        for (const Joint& j : body.joints)
            if (j.name == n) return j.world_position;
        return Vec3{0, 0, 0};
    };
    const int head_j = [&] {
        for (std::size_t j = 0; j < body.joints.size(); ++j)
            if (body.joints[j].name == "Head") return int(j);
        return -1;
    }();
    const Vec3 nose_dir = sub(jpos("Head"), jpos("Hips"));
    row("Units and height", fmt("%.3f m tall (metres, feet at y = ", double(hi.y - lo.y)) + fmt("%.3f)", double(lo.y)), verdict(hi.y - lo.y > 1.4f && hi.y - lo.y < 2.2f && std::abs(lo.y) < 0.03f));
    {
        // Facing +Z: the toes are in front of the heels.
        const Vec3 toe = jpos("Toe.L"), foot = jpos("Foot.L");
        const bool fwd = toe.z > foot.z, up = nose_dir.y > 0;
        row("Orientation", std::string("+Y up ") + (up ? "yes" : "no") + ", faces +Z " + (fwd ? "yes" : "no") + ", character's left at +X " + (jpos("Shoulder.L").x > 0 ? "yes" : "no"), verdict(fwd && up && jpos("Shoulder.L").x > 0));
    }
    row("Bounding box", fmt("x %.3f", double(lo.x)) + fmt("..%.3f", double(hi.x)) + fmt(", z %.3f", double(lo.z)) + fmt("..%.3f m", double(hi.z)), "pass");

    // ---- Topology on the skin ----
    std::map<std::pair<std::uint32_t, std::uint32_t>, int> edges;
    std::size_t degenerate = 0, slivers = 0;
    double min_angle_sum = 0;
    for (std::uint32_t t = skin.first_index; t < skin.first_index + skin.index_count; t += 3) {
        for (int k = 0; k < 3; ++k) {
            std::uint32_t a = W.id[I[t + std::uint32_t(k)]], b = W.id[I[t + std::uint32_t((k + 1) % 3)]];
            if (a > b) std::swap(a, b);
            ++edges[{a, b}];
        }
        const Vec3 A = P[I[t]], B = P[I[t + 1]], C = P[I[t + 2]];
        const float area = 0.5f * len(cross(sub(B, A), sub(C, A)));
        if (area < 1e-10f) ++degenerate;
        float mn = 180;
        const Vec3 V[3] = {A, B, C};
        for (int k = 0; k < 3; ++k) {
            const Vec3 e1 = unit(sub(V[(k + 1) % 3], V[k])), e2 = unit(sub(V[(k + 2) % 3], V[k]));
            mn = std::min(mn, std::acos(std::clamp(dot(e1, e2), -1.0f, 1.0f)) * 57.2958f);
        }
        if (mn < 5.0f) ++slivers;
        min_angle_sum += mn;
    }
    std::size_t boundary = 0, nonmanifold = 0;
    for (const auto& [e, c] : edges) {
        if (c == 1) ++boundary;
        if (c > 2) ++nonmanifold;
    }
    const std::size_t skin_tris = skin.index_count / 3;
    row("Skin boundary edges (holes)", std::to_string(boundary) + " (the mouth and eye openings are closed by the cavity and sockets)", verdict(boundary == 0, true));
    row("Non-manifold edges", std::to_string(nonmanifold), verdict(nonmanifold == 0));
    row("Degenerate triangles", std::to_string(degenerate), verdict(degenerate == 0));
    row("Sliver triangles (min angle < 5 deg)", std::to_string(slivers) + fmt(" of %.0f", double(skin_tris)) + fmt(", mean min angle %.1f deg", min_angle_sum / double(skin_tris)), verdict(slivers == 0, slivers < skin_tris / 200));
    // Euler characteristic of the welded skin: V - E + F.
    {
        std::vector<char> used(W.count, 0);
        long nv = 0;
        for (std::uint32_t i = skin.first_index; i < skin.first_index + skin.index_count; ++i)
            if (!used[W.id[I[i]]]) used[W.id[I[i]]] = 1, ++nv;
        const long chi = nv - long(edges.size()) + long(skin_tris);
        row("Euler characteristic (welded skin)", std::to_string(chi) + " (2 = one closed surface of genus 0)", verdict(chi == 2, true));
    }
    // Quad pairing: neighbouring triangles that form a near-planar, near-rectangular quad.
    {
        std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<std::uint32_t>> et;
        for (std::uint32_t t = skin.first_index; t < skin.first_index + skin.index_count; t += 3)
            for (int k = 0; k < 3; ++k) {
                std::uint32_t a = W.id[I[t + std::uint32_t(k)]], b = W.id[I[t + std::uint32_t((k + 1) % 3)]];
                if (a > b) std::swap(a, b);
                et[{a, b}].push_back(t);
            }
        std::vector<char> paired(I.size() / 3, 0);
        std::set<std::pair<std::uint32_t, std::uint32_t>> diagonal;
        std::size_t quads = 0;
        for (const auto& [e, ts] : et) {
            if (ts.size() != 2 || paired[ts[0] / 3] || paired[ts[1] / 3]) continue;
            const Vec3 n0 = unit(cross(sub(P[I[ts[0] + 1]], P[I[ts[0]]]), sub(P[I[ts[0] + 2]], P[I[ts[0]]])));
            const Vec3 n1 = unit(cross(sub(P[I[ts[1] + 1]], P[I[ts[1]]]), sub(P[I[ts[1] + 2]], P[I[ts[1]]])));
            // The shared edge is the diagonal when it is the longest edge of both triangles.
            const auto longest = [&](std::uint32_t t) {
                float best = 0;
                std::pair<std::uint32_t, std::uint32_t> be;
                for (int k = 0; k < 3; ++k) {
                    std::uint32_t a = W.id[I[t + std::uint32_t(k)]], b = W.id[I[t + std::uint32_t((k + 1) % 3)]];
                    const float l = len(sub(P[I[t + std::uint32_t(k)]], P[I[t + std::uint32_t((k + 1) % 3)]]));
                    if (a > b) std::swap(a, b);
                    if (l > best) best = l, be = {a, b};
                }
                return be;
            };
            if (dot(n0, n1) > 0.9f && longest(ts[0]) == e && longest(ts[1]) == e) {
                paired[ts[0] / 3] = paired[ts[1] / 3] = 1, ++quads, diagonal.insert(e);
                g_hide_edge.resize(I.size() / 3, 0);
                for (const std::uint32_t t : {ts[0], ts[1]})
                    for (int k = 0; k < 3; ++k)
                        if (W.id[I[t + std::uint32_t(k)]] != e.first && W.id[I[t + std::uint32_t(k)]] != e.second) g_hide_edge[t / 3] |= std::uint8_t(1 << k);
            }
        }
        const double frac = double(2 * quads) / double(skin_tris);
        row("Triangles pairable into quads (shared longest edge, flat)", fmt("%.1f %% of skin triangles", 100 * frac), verdict(frac > 0.85, frac > 0.6));
        // Edge flow: after removing the pairing diagonals, a clean quad mesh has valence 4 almost
        // everywhere (poles of 3 and 5 are few). A triangulation that merely pairs well does not.
        std::unordered_map<std::uint32_t, int> valence;
        for (const auto& [e, ts] : et)
            if (!diagonal.count(e)) ++valence[e.first], ++valence[e.second];
        std::size_t regular = 0;
        for (const auto& [v, n] : valence) regular += n == 4;
        const double rf = double(regular) / double(std::max<std::size_t>(valence.size(), 1));
        row("Quad edge flow (valence-4 vertices after pairing)", fmt("%.1f %% of skin vertices", 100 * rf), verdict(rf > 0.8, rf > 0.6));
    }

    // ---- Normals ----
    {
        const double vol = signed_volume(P, I, skin.first_index, skin.index_count);
        row("Winding (signed volume of the skin)", fmt("%.4f m^3 (positive = outward, counter-clockwise)", vol), verdict(vol > 0.03 && vol < 0.2));
        const std::vector<Vec3> fn = face_normals_to_vertex(P, I, W, skin.first_index, skin.index_count);
        std::size_t bad = 0, n = 0;
        std::vector<char> seen(P.size(), 0);
        for (std::uint32_t i = skin.first_index; i < skin.first_index + skin.index_count; ++i) {
            const std::uint32_t v = I[i];
            if (seen[v]) continue;
            seen[v] = 1, ++n;
            if (dot(fn[v], body.normals[v]) < 0.5f) {
                ++bad;
                if (std::getenv("MIMIC_DIAG")) std::fprintf(stderr, "badnormal v%u (%.3f %.3f %.3f) dot %.2f joint %s\n", v, double(P[v].x), double(P[v].y), double(P[v].z), double(dot(fn[v], body.normals[v])), body.joints[body.skin_joints[v][0]].name.c_str());
            }
        }
        row("Vertex normals agree with the surface (within 60 deg)", std::to_string(n - bad) + " of " + std::to_string(n), verdict(bad == 0, bad < n / 1000));
        // Seam normals: duplicates at UV seams share a normal (no lighting crease).
        std::unordered_map<std::uint32_t, Vec3> first_n;
        float worst = 0;
        for (std::uint32_t i = skin.first_index; i < skin.first_index + skin.index_count; ++i) {
            const std::uint32_t v = I[i];
            const auto [it, fresh] = first_n.emplace(W.id[v], body.normals[v]);
            if (!fresh) worst = std::max(worst, len(sub(it->second, body.normals[v])));
        }
        row("UV-seam normal continuity (largest difference)", fmt("%.4f", double(worst)), verdict(worst < 0.01f, worst < 0.1f));
    }

    // ---- UVs ----
    std::vector<char> uv_flip(I.size() / 3, 0), uv_over(I.size() / 3, 0);
    {
        std::size_t out_of = 0, flipped = 0, zero = 0;
        double area3 = 0, areauv = 0;
        std::vector<double> density;
        // Per surface area and per region (by the first corner's dominant joint): refined patches
        // (toes, nails, nipples) carry many small triangles, so a per-triangle percentile
        // over-counts them; the area-weighted spread is what a texture actually shows.
        std::vector<std::pair<double, double>> density_area;
        const auto region_of = [&](std::uint32_t v) -> int {
            const auto& w = body.skin_weights[v];
            int best = 0;
            for (int k = 1; k < 4; ++k)
                if (w[std::size_t(k)] > w[std::size_t(best)]) best = k;
            const std::string& nm = body.joints[body.skin_joints[v][std::size_t(best)]].name;
            if (nm == "Head" || nm == "Jaw" || nm.starts_with("Eye") || nm == "Neck") return 0;
            if (nm.starts_with("Hand") || nm.starts_with("Thumb") || nm.starts_with("Index") || nm.starts_with("Middle") || nm.starts_with("Ring") || nm.starts_with("Pinky")) return 1;
            if (nm.starts_with("Foot") || nm.starts_with("Toe")) return 2;
            if (nm.find("Arm") != std::string::npos) return 3;
            if (nm.find("Leg") != std::string::npos) return 4;
            return 5; // hips, spine, chest, shoulders
        };
        static const char* kRegion[6] = {"head and neck", "hands", "feet", "arms", "legs", "torso"};
        std::array<std::vector<std::pair<double, double>>, 6> region_density;
        // UV islands (vertices are split at UV seams, so shared indices connect an island). A
        // mirrored island is legitimate (tangent.w carries the handedness, render::compute_tangents);
        // a fold is a triangle whose orientation disagrees with its own island's majority.
        std::vector<std::uint32_t> uf(P.size());
        for (std::uint32_t v = 0; v < uf.size(); ++v) uf[v] = v;
        const auto root = [&](std::uint32_t v) {
            while (uf[v] != v) v = uf[v] = uf[uf[v]];
            return v;
        };
        for (std::uint32_t t = skin.first_index; t < skin.first_index + skin.index_count; t += 3)
            for (int k = 1; k < 3; ++k) uf[root(I[t + std::uint32_t(k)])] = root(I[t]);
        std::unordered_map<std::uint32_t, int> island_major;
        for (std::uint32_t t = skin.first_index; t < skin.first_index + skin.index_count; t += 3) {
            const auto& a = body.uvs[I[t]], &b = body.uvs[I[t + 1]], &c = body.uvs[I[t + 2]];
            const float s = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
            island_major[root(I[t])] += s > 0 ? 1 : -1;
        }
        int global = 0;
        for (const auto& [k, m] : island_major) global += m;
        std::size_t mirrored = 0;
        for (const auto& [k, m] : island_major) mirrored += (m > 0) != (global > 0);
        const int G = 2048;
        std::vector<std::uint16_t> cover(std::size_t(G * G), 0);
        std::vector<std::int32_t> owner(std::size_t(G * G), -1);
        for (std::uint32_t t = skin.first_index; t < skin.first_index + skin.index_count; t += 3) {
            const auto& a = body.uvs[I[t]], &b = body.uvs[I[t + 1]], &c = body.uvs[I[t + 2]];
            for (const auto* u : {&a, &b, &c})
                if ((*u)[0] < 0 || (*u)[0] > 1 || (*u)[1] < 0 || (*u)[1] > 1) ++out_of;
            const float s = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
            if (std::abs(s) < 1e-12f) ++zero;
            else if ((s > 0) != (island_major[root(I[t])] > 0)) ++flipped, uv_flip[t / 3] = 1;
            const double a3 = 0.5 * double(len(cross(sub(P[I[t + 1]], P[I[t]]), sub(P[I[t + 2]], P[I[t]]))));
            area3 += a3, areauv += 0.5 * std::abs(double(s));
            if (s != 0) {
                const double dt = std::sqrt(0.5 * std::abs(double(s)) / std::max(a3, 1e-12));
                density.push_back(dt);
                density_area.push_back({dt, a3});
                region_density[std::size_t(region_of(I[t]))].push_back({dt, a3});
            }
            // Rasterise at texel centres; a texel covered by two triangles is an overlap.
            const float ax = a[0] * G, ay = a[1] * G, bx = b[0] * G, by = b[1] * G, cx = c[0] * G, cy = c[1] * G;
            const float ar = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
            if (std::abs(ar) < 1e-9f) continue;
            for (int y = std::max(0, int(std::min({ay, by, cy}))); y <= std::min(G - 1, int(std::max({ay, by, cy}))); ++y)
                for (int x = std::max(0, int(std::min({ax, bx, cx}))); x <= std::min(G - 1, int(std::max({ax, bx, cx}))); ++x) {
                    const float px = float(x) + 0.5f, py = float(y) + 0.5f;
                    const float w0 = ((bx - px) * (cy - py) - (by - py) * (cx - px)) / ar, w1 = ((cx - px) * (ay - py) - (cy - py) * (ax - px)) / ar;
                    if (w0 < 0 || w1 < 0 || w0 + w1 > 1) continue;
                    const std::size_t i = std::size_t(y) * G + std::size_t(x);
                    if (cover[i]++ && owner[i] >= 0) uv_over[std::size_t(owner[i])] = 1, uv_over[t / 3] = 1;
                    owner[i] = std::int32_t(t / 3);
                }
        }
        std::size_t over_texels = 0, used = 0;
        for (const auto c : cover) over_texels += c > 1, used += c > 0;
        std::sort(density.begin(), density.end());
        const double p10 = density[density.size() / 10], p90 = density[density.size() * 9 / 10];
        row("UVs inside 0..1", std::to_string(out_of) + " corners outside", verdict(out_of == 0));
        row("UV islands", std::to_string(island_major.size()) + " (" + std::to_string(mirrored) + " laid out mirrored; tangent.w carries the handedness)", "pass");
        row("Folded UV triangles (against their island's orientation)", std::to_string(flipped) + fmt(" (%.2f %%)", 100.0 * double(flipped) / double(skin_tris)), verdict(flipped == 0, flipped < skin_tris / 100));
        row("Zero-area UV triangles", std::to_string(zero), verdict(zero == 0, zero < 50));
        row("Overlapping UV texels at 2048^2", std::to_string(over_texels) + fmt(" (%.3f %% of used texels)", 100.0 * double(over_texels) / double(std::max<std::size_t>(used, 1))), verdict(over_texels == 0, over_texels * 1000 < used));
        row("UV space used", fmt("%.1f %%", 100.0 * double(used) / double(G * G)), verdict(double(used) / double(G * G) > 0.6, double(used) / double(G * G) > 0.45));
        row("Texel density spread (90th / 10th percentile)", fmt("%.2f", p90 / p10) + fmt(" (%.0f px/m at 4096 median)", density[density.size() / 2] * 4096), "informational (ADR-0664)");
        // Area-weighted percentiles.
        const auto weighted = [](std::vector<std::pair<double, double>> v, double q) {
            std::sort(v.begin(), v.end());
            double total = 0, acc = 0;
            for (const auto& e : v) total += e.second;
            for (const auto& e : v)
                if ((acc += e.second) >= q * total) return e.first;
            return v.empty() ? 0.0 : v.back().first;
        };
        const double w10 = weighted(density_area, 0.1), w50 = weighted(density_area, 0.5), w90 = weighted(density_area, 0.9);
        row("Texel density spread by area (90th / 10th percentile of surface)", fmt("%.2f", w90 / w10) + fmt(" (%.0f px/m at 4096 area median)", w50 * 4096), verdict(w90 / w10 < 2.0, w90 / w10 < 3.5));
        std::string per;
        double rmin = 1e30, rmax = 0;
        for (std::size_t r = 0; r < 6; ++r) {
            if (region_density[r].empty()) continue;
            const double m = weighted(region_density[r], 0.5);
            const double spread = weighted(region_density[r], 0.9) / std::max(weighted(region_density[r], 0.1), 1e-12);
            per += std::string(per.empty() ? "" : ", ") + kRegion[r] + fmt(" %.0f px/m", m * 4096) + fmt(" (spread %.2f)", spread);
            if (r != 0 && r != 1) rmin = std::min(rmin, m), rmax = std::max(rmax, m); // the face and hands are favoured by design
        }
        row("Texel density per region (area median at 4096; head and hands favoured by design)", per, verdict(rmax / rmin < 1.5, rmax / rmin < 2.0));
    }

    // ---- Skin weights ----
    std::vector<int> dominant(P.size(), 0);
    {
        std::size_t bad_sum = 0, cross_side = 0, many = 0, n = 0;
        for (std::size_t v = 0; v < P.size(); ++v) {
            const auto& w = body.skin_weights[v];
            const auto& j = body.skin_joints[v];
            float s = 0;
            for (const float x : w) s += x;
            if (std::abs(s - 1) > 1e-3f) ++bad_sum;
            int best = 0, used = 0;
            for (int k = 0; k < 4; ++k) {
                if (w[std::size_t(k)] > w[std::size_t(best)]) best = k;
                if (w[std::size_t(k)] > 0.01f) ++used;
            }
            many += used == 4;
            dominant[v] = j[std::size_t(best)];
            ++n;
            // A vertex well off the midline weighted to the other side's limb joints.
            for (int k = 0; k < 4; ++k) {
                if (w[std::size_t(k)] < 0.05f) continue;
                const std::string& nm = body.joints[j[std::size_t(k)]].name;
                const bool L = nm.ends_with(".L"), R = nm.ends_with(".R");
                if ((L && P[v].x < -0.04f) || (R && P[v].x > 0.04f)) {
                    if (std::getenv("MIMIC_DIAG")) std::fprintf(stderr, "crossside v%zu (%.3f %.3f %.3f) %s %.2f\n", v, double(P[v].x), double(P[v].y), double(P[v].z), nm.c_str(), double(w[std::size_t(k)]));
                    ++cross_side;
                    break;
                }
            }
        }
        row("Skin weights sum to 1", std::to_string(bad_sum) + " vertices off", verdict(bad_sum == 0));
        row("Weights on the opposite side's joints (> 4 cm off the midline)", std::to_string(cross_side) + " vertices", verdict(cross_side == 0, cross_side < 20));
        row("Vertices using all four influences", std::to_string(many) + " of " + std::to_string(n), "pass");
    }

    // ---- Skeleton ----
    {
        float worst = 0;
        std::string worst_name;
        for (const Joint& j : body.joints) {
            if (!j.name.ends_with(".L")) continue;
            const std::string other = j.name.substr(0, j.name.size() - 2) + ".R";
            const Vec3 o = jpos(other.c_str());
            const float e = len(sub(j.world_position, Vec3{-o.x, o.y, o.z}));
            if (e > worst) worst = e, worst_name = j.name;
        }
        row("Skeleton left/right mirror error", fmt("%.1f mm", 1000.0 * double(worst)) + " (largest: " + worst_name + ")", verdict(worst < 0.004f, worst < 0.012f));
        // Joints inside the skin: odd ray crossings along +X and +Z.
        std::size_t outside = 0;
        std::string outside_names;
        for (const Joint& j : body.joints) {
            if (j.name.starts_with("Eye") || j.name.find("Null") != std::string::npos) continue;
            int votes = 0;
            for (const Vec3 dir : {Vec3{1, 0.013f, 0.007f}, Vec3{0.011f, 0.017f, 1}, Vec3{-0.009f, 1, 0.013f}}) {
                int hits = 0;
                for (std::uint32_t t = skin.first_index; t < skin.first_index + skin.index_count; t += 3) {
                    const Vec3 a = P[I[t]], b = P[I[t + 1]], c = P[I[t + 2]];
                    const Vec3 e1 = sub(b, a), e2 = sub(c, a), pv = cross(dir, e2);
                    const float det = dot(e1, pv);
                    if (std::abs(det) < 1e-12f) continue;
                    const Vec3 tv = sub(j.world_position, a);
                    const float u = dot(tv, pv) / det;
                    if (u < 0 || u > 1) continue;
                    const Vec3 qv = cross(tv, e1);
                    const float v = dot(dir, qv) / det;
                    if (v < 0 || u + v > 1) continue;
                    if (dot(e2, qv) / det > 0) ++hits;
                }
                votes += hits % 2;
            }
            if (votes < 2) ++outside, outside_names += (outside_names.empty() ? "" : ", ") + j.name;
        }
        row("Joints inside the skin", std::to_string(body.joints.size() - outside) + " of " + std::to_string(body.joints.size()) + (outside ? " (outside: " + outside_names + ")" : std::string{}), verdict(outside == 0, outside <= 3));
    }

    // ---- Symmetry of the surface ----
    {
        // For skin vertices, distance from the mirrored position to the nearest skin vertex.
        std::vector<std::uint32_t> sv;
        std::vector<char> used(P.size(), 0);
        for (std::uint32_t i = skin.first_index; i < skin.first_index + skin.index_count; ++i)
            if (!used[I[i]]) used[I[i]] = 1, sv.push_back(I[i]);
        const float cell = 0.01f;
        std::unordered_map<std::int64_t, std::vector<std::uint32_t>> grid;
        const auto key = [&](Vec3 p) { return (std::int64_t(std::floor(p.x / cell)) * 73856093) ^ (std::int64_t(std::floor(p.y / cell)) * 19349663) ^ (std::int64_t(std::floor(p.z / cell)) * 83492791); };
        for (const auto v : sv) grid[key(P[v])].push_back(v);
        double sum = 0;
        float worst = 0;
        std::vector<float> errs;
        for (const auto v : sv) {
            const Vec3 m{-P[v].x, P[v].y, P[v].z};
            float best = 1;
            for (int dx = -1; dx <= 1; ++dx)
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dz = -1; dz <= 1; ++dz) {
                        const auto it = grid.find(key(add(m, Vec3{float(dx) * cell, float(dy) * cell, float(dz) * cell})));
                        if (it == grid.end()) continue;
                        for (const auto o : it->second) best = std::min(best, len(sub(P[o], m)));
                    }
            errs.push_back(best), sum += best, worst = std::max(worst, best);
        }
        std::sort(errs.begin(), errs.end());
        row("Surface left/right asymmetry (mirrored point to nearest vertex)", fmt("mean %.2f mm", 1000 * sum / double(errs.size())) + fmt(", 99th %.1f mm", 1000.0 * double(errs[errs.size() * 99 / 100])) + " (mirror-symmetric: the MHR identity space is symmetric and only Params::girth_side breaks it; natural asymmetry is missing)", "warn");
    }

    {
        const auto issues = validate(body);
        row("anatomy::validate", issues.empty() ? std::string("no issues") : issues.front(), verdict(issues.empty()));
    }
    // ---- Rest self-intersections ----
    const Intersections rest_x = self_intersections(P, I, skin.first_index, skin.index_count, W);
    if (std::getenv("MIMIC_DIAG"))
        for (const std::uint32_t t : rest_x.tris) {
            const Vec3 c = (P[I[t]] + P[I[t + 1]] + P[I[t + 2]]) * (1.0f / 3);
            std::fprintf(stderr, "restx t%u (%.3f %.3f %.3f)\n", t / 3, double(c.x), double(c.y), double(c.z));
        }
    row("Skin self-intersections at rest", std::to_string(rest_x.pairs) + " triangle pairs", verdict(rest_x.pairs == 0, rest_x.pairs < 20));
    // Between parts: eyes, teeth and the cavity against the skin are expected to stay apart.
    md << "\n";

    // ---- Renders ----
    const int H = size * ss, Wd = size * ss * 3 / 4;
    const Vec3 mid{0, 0.5f * (lo.y + hi.y), 0.5f * (lo.z + hi.z)};
    const float h_m = hi.y - lo.y;
    std::vector<std::string> files;
    const auto render = [&](const std::string& name, const std::vector<Vec3>& PP, const std::vector<Vec3>& NN, Vec3 target, float yaw, float pitch, float dist, float fov, int w, int h,
                            ShadeOptions so, bool skeleton, const std::vector<Vec3>* ghost = nullptr) {
        Image img(w, h);
        const Camera cam = look(target, yaw, pitch, dist, fov, w, h);
        if (ghost) {
            Raster gr(w, h);
            rasterise(gr, cam, *ghost, I, skin.first_index, skin.index_count);
            ShadeOptions go;
            go.base = {0.25f, 0.26f, 0.30f};
            shade(img, gr, cam, NN, I, go);
        }
        Raster r(w, h);
        // Skin plus the eyes and mouth parts that show (eyes are opaque parts).
        for (const BodyPart& p : body.parts) {
            if (p.base_color[3] < 0.99f || p.name.starts_with("hair")) continue;
            rasterise(r, cam, PP, I, p.first_index, p.index_count);
        }
        if (ghost) { // ghost shows through where the posed body is not drawn
            for (int i = 0; i < w * h; ++i)
                if (r.tri[std::size_t(i)] >= 0) img.put(i % w, i / w, {0.16f, 0.17f, 0.19f});
        }
        shade(img, r, cam, NN, I, so);
        if (skeleton) {
            for (std::size_t j = 0; j < body.joints.size(); ++j) {
                const Joint& J = body.joints[j];
                if (J.parent < 0) continue;
                const Vec3 a = cam.project(J.world_position), b = cam.project(body.joints[std::size_t(J.parent)].world_position);
                for (int k = -1; k <= 1; ++k) img.line(a.x + float(k), a.y, b.x + float(k), b.y, {1.0f, 0.55f, 0.1f}, 0.9f);
            }
            for (const Joint& J : body.joints) {
                const Vec3 a = cam.project(J.world_position);
                img.disc(a.x, a.y, 2.2f * float(ss), {0.95f, 0.95f, 0.3f});
            }
        }
        const Image o = img.down(ss);
        o.save(out + "/" + name + ".ppm");
        files.push_back(name);
    };
    const float body_dist = h_m * 2.6f;
    struct View {
        const char* name;
        float yaw;
    };
    const View views[] = {{"front", 0}, {"back", 180}, {"side", 90}, {"three_quarter", 35}};
    for (const auto& v : views) {
        render(std::string("view_") + v.name, P, body.normals, mid, v.yaw, 0, body_dist, 24, Wd, H, {}, false);
        ShadeOptions wire;
        wire.wire = true;
        render(std::string("wire_") + v.name, P, body.normals, mid, v.yaw, 0, body_dist, 24, Wd, H, wire, false);
    }
    render("skel_front", P, body.normals, mid, 0, 0, body_dist, 24, Wd, H, {{}, nullptr, {0.55f, 0.56f, 0.6f}}, true);
    render("skel_side", P, body.normals, mid, 90, 0, body_dist, 24, Wd, H, {{}, nullptr, {0.55f, 0.56f, 0.6f}}, true);
    // Region masks: a stable colour per dominant joint.
    {
        std::vector<Vec3> tint(P.size());
        for (std::size_t v = 0; v < P.size(); ++v) {
            std::uint32_t hsh = std::uint32_t(dominant[v]) * 2654435761u;
            hsh ^= hsh >> 13;
            tint[v] = {0.25f + 0.7f * float(hsh & 255) / 255.0f, 0.25f + 0.7f * float((hsh >> 8) & 255) / 255.0f, 0.25f + 0.7f * float((hsh >> 16) & 255) / 255.0f};
        }
        ShadeOptions so;
        so.tint = &tint;
        render("regions_front", P, body.normals, mid, 0, 0, body_dist, 24, Wd, H, so, false);
        render("regions_back", P, body.normals, mid, 180, 0, body_dist, 24, Wd, H, so, false);
    }
    // Close-ups framed on the skin a group of joints dominates (or a sphere around a joint), with
    // wireframe twins for topology review.
    struct Close {
        const char* name;
        const char* joints; // space-separated: frame the skin these dominate
        float yaw, pitch;
        float radius; // > 0: frame a sphere of this radius around the first joint instead
    };
    const Close closes[] = {
        {"face", "Head Jaw Eye.L Eye.R", 0, 0, 0},
        {"face_side", "Head Jaw Eye.L Eye.R", 90, 0, 0},
        {"hand_back", "Hand.L Thumb1.L Thumb2.L Thumb3.L Index1.L Index2.L Index3.L Middle1.L Middle2.L Middle3.L Ring1.L Ring2.L Ring3.L Pinky1.L Pinky2.L Pinky3.L", 75, 10, 0},
        {"hand_palm", "Hand.L Thumb1.L Thumb2.L Thumb3.L Index1.L Index2.L Index3.L Middle1.L Middle2.L Middle3.L Ring1.L Ring2.L Ring3.L Pinky1.L Pinky2.L Pinky3.L", -20, -35, 0},
        {"fingers", "Index2.L Index3.L Middle2.L Middle3.L Ring2.L Ring3.L Pinky2.L Pinky3.L Thumb2.L Thumb3.L", 60, -10, 0},
        {"foot", "Foot.L Toe.L", 25, 30, 0},
        {"toes", "Toe.L", 10, 35, 0},
        {"foot_sole", "Foot.L Toe.L", 15, -75, 0},
        {"shoulder", "Shoulder.L", 55, 15, 0.16f},
        {"armpit", "UpperArm.L", 20, -30, 0.15f},
        {"elbow", "LowerArm.L", 160, 0, 0.11f},
        {"knee", "LowerLeg.L", 15, 5, 0.14f},
        {"torso", "Spine Chest", 0, 0, 0},
        {"back", "Spine Chest", 180, 0, 0},
        {"pelvis", "Hips UpperLeg.L UpperLeg.R", 10, 0, 0},
        {"buttocks", "Hips UpperLeg.L UpperLeg.R", 180, 0, 0},
    };
    for (const auto& c : closes) {
        std::vector<int> js;
        {
            std::istringstream in(c.joints);
            std::string n;
            while (in >> n)
                for (std::size_t j = 0; j < body.joints.size(); ++j)
                    if (body.joints[j].name == n) js.push_back(int(j));
        }
        if (js.empty()) {
            std::fprintf(stderr, "close-up %s: no joints\n", c.name);
            continue;
        }
        Vec3 t{0, 0, 0};
        float radius = c.radius;
        if (radius > 0) {
            t = body.joints[std::size_t(js[0])].world_position;
        } else {
            Vec3 l{1e9f, 1e9f, 1e9f}, h{-1e9f, -1e9f, -1e9f};
            for (std::uint32_t i = skin.first_index; i < skin.first_index + skin.index_count; ++i) {
                const std::uint32_t v = I[i];
                if (std::find(js.begin(), js.end(), dominant[v]) == js.end()) continue;
                l = math::min(l, P[v]), h = math::max(h, P[v]);
            }
            t = mul(add(l, h), 0.5f);
            radius = 0.5f * len(sub(h, l));
        }
        const float fov = 24, dist = radius * 1.08f / std::sin(0.5f * fov * 3.14159265f / 180.0f);
        const int px = size * ss * 3 / 4;
        render(std::string("close_") + c.name, P, body.normals, t, c.yaw, c.pitch, dist, fov, px, px, {}, false);
        ShadeOptions wire;
        wire.wire = true;
        render(std::string("closewire_") + c.name, P, body.normals, t, c.yaw, c.pitch, dist, fov, px, px, wire, false);
    }

    // Rest self-intersections marked red (none: the mouth from the front, plain).
    {
        std::vector<Vec3> tint(P.size(), Vec3{0.8f, 0.8f, 0.8f});
        Vec3 c{0, 0, 0};
        for (const std::uint32_t t : rest_x.tris)
            for (int k = 0; k < 3; ++k) tint[I[t + std::uint32_t(k)]] = {0.95f, 0.15f, 0.1f}, c = add(c, P[I[t + std::uint32_t(k)]]);
        const Vec3 target = rest_x.tris.empty() ? add(jpos("Jaw"), Vec3{0, 0.0f, 0.09f}) : mul(c, 1.0f / float(3 * rest_x.tris.size()));
        ShadeOptions so;
        so.tint = &tint;
        render("close_contacts", P, body.normals, target, 25, 10, 0.16f, 24, size * ss * 3 / 4, size * ss * 3 / 4, so, false);
        so.wire = true;
        render("closewire_contacts", P, body.normals, target, 25, 10, 0.16f, 24, size * ss * 3 / 4, size * ss * 3 / 4, so, false);
    }

    // ---- UV layout ----
    {
        const int G = 1600;
        Image uv(G, G, {0.1f, 0.1f, 0.12f});
        for (std::uint32_t t = skin.first_index; t < skin.first_index + skin.index_count; t += 3) {
            const Vec3 col = uv_flip[t / 3] ? Vec3{0.95f, 0.2f, 0.2f} : (uv_over[t / 3] ? Vec3{1.0f, 0.7f, 0.1f} : Vec3{0.55f, 0.75f, 0.9f});
            for (int k = 0; k < 3; ++k) {
                const auto& a = body.uvs[I[t + std::uint32_t(k)]], &b = body.uvs[I[t + std::uint32_t((k + 1) % 3)]];
                // Row 0 = v 0 (as the textures); drawn with v up.
                uv.line(a[0] * G, (1 - a[1]) * G, b[0] * G, (1 - b[1]) * G, col, 0.55f);
            }
        }
        uv.save(out + "/uv_layout.ppm");
        files.push_back("uv_layout");
    }

    // ---- Deformation: every pose preset ----
    md << "## Deformation (pose presets, pose correctives applied)\n\n";
    md << "| Pose | Volume change | Max edge stretch | Max edge squash | Self-intersecting pairs | Worst regions | Verdict |\n|---|---|---|---|---|---|---|\n";
    const double rest_vol = signed_volume(P, I, skin.first_index, skin.index_count);
    for (const PoseInfo& pi : poses()) {
        const auto pose = anatomy::pose(body, pi.id);
        if (!pose) continue;
        std::vector<Vec3> PP, NN;
        mimic::skin_corrected(body, *pose, PP, NN);
        const double vol = signed_volume(PP, I, skin.first_index, skin.index_count);
        float stretch = 1, squash = 1;
        for (std::uint32_t t = skin.first_index; t < skin.first_index + skin.index_count; t += 3)
            for (int k = 0; k < 3; ++k) {
                const std::uint32_t a = I[t + std::uint32_t(k)], b = I[t + std::uint32_t((k + 1) % 3)];
                const float l0 = len(sub(P[a], P[b]));
                if (l0 < 1e-5f) continue;
                const float r = len(sub(PP[a], PP[b])) / l0;
                stretch = std::max(stretch, r), squash = std::min(squash, r);
            }
        const Intersections x = self_intersections(PP, I, skin.first_index, skin.index_count, W);
        std::map<std::string, int> regions;
        for (const auto t : x.tris) ++regions[body.joints[std::size_t(dominant[I[t]])].name];
        std::vector<std::pair<int, std::string>> rs;
        for (const auto& [n, c] : regions) rs.push_back({c, n});
        std::sort(rs.rbegin(), rs.rend());
        std::string worst;
        for (std::size_t i = 0; i < std::min<std::size_t>(rs.size(), 4); ++i) worst += (i ? ", " : "") + rs[i].second + " " + std::to_string(rs[i].first);
        const double dv = 100.0 * (vol / rest_vol - 1.0);
        const bool pass = std::abs(dv) < 3 && x.pairs < 20 && stretch < 2.0f && squash > 0.35f;
        const bool warn = std::abs(dv) < 6 && x.pairs < 400;
        md << "| " << pi.label << " | " << fmt("%+.1f %%", dv) << " | " << fmt("%.2fx", double(stretch)) << " | " << fmt("%.2fx", double(squash)) << " | " << x.pairs << " | " << (worst.empty() ? "-" : worst) << " | " << verdict(pass, warn) << " |\n";
        if (!pass) (warn ? ++warns : ++fails);
        const std::string id(pi.id);
        Vec3 pmid = mid;
        render("pose_" + id + "_front", PP, NN, pmid, 0, 0, body_dist * 1.05f, 24, Wd, H, {}, false, &P);
        render("pose_" + id + "_three_quarter", PP, NN, pmid, 35, 0, body_dist * 1.05f, 24, Wd, H, {}, false);
        if (id == "squat" || id == "reach" || id == "stride") {
            ShadeOptions wire;
            wire.wire = true;
            render("posewire_" + id, PP, NN, pmid, 35, 0, body_dist * 1.05f, 24, Wd, H, wire, false);
        }
    }

    // ---- Export ----
    {
        const std::vector<std::uint8_t> glb = write_glb(body, "MIMIC_Reference");
        std::ofstream f(out + "/mimic_reference.glb", std::ios::binary);
        f.write(reinterpret_cast<const char*>(glb.data()), std::streamsize(glb.size()));
        md << "\n## Export\n\n`mimic_reference.glb`: " << glb.size() / 1024 << " KiB, " << P.size() << " vertices, " << I.size() / 3
           << " triangles, " << body.joints.size() << " joints. Validate and re-import with `python3 tools/anatomy/review/check_glb.py`.\n";
        const auto v3 = [](Vec3 v) {
            char b[96];
            std::snprintf(b, sizeof b, "[%.6f,%.6f,%.6f]", double(v.x), double(v.y), double(v.z));
            return std::string(b);
        };
        // The source facts check_glb.py compares the re-imported file against.
        Vec3 l{1e9f, 1e9f, 1e9f}, h{-1e9f, -1e9f, -1e9f};
        for (const Vec3& p : P) l = math::min(l, p), h = math::max(h, p);
        js << "\"source\":{\"vertices\":" << P.size() << ",\"triangles\":" << I.size() / 3 << ",\"parts\":" << body.parts.size()
           << ",\"min\":" << v3(l) << ",\"max\":" << v3(h) << ",\"joints\":[";
        for (std::size_t j = 0; j < body.joints.size(); ++j) {
            const Vec3 w = body.joints[j].world_position;
            js << (j ? "," : "") << "{\"name\":\"" << body.joints[j].name << "\",\"parent\":" << body.joints[j].parent << ",\"world\":" << v3(w) << "}";
        }
        js << "]},";
    }
    md << "\nSummary: " << fails << " failing, " << warns << " warning checks.\n";
    {
        std::ofstream f(out + "/report.md");
        f << md.str();
    }
    {
        std::ofstream f(out + "/files.txt");
        for (const auto& n : files) f << n << "\n";
    }
    js << "\"fails\":" << fails << ",\"warns\":" << warns << "}";
    {
        std::ofstream f(out + "/report.json");
        f << js.str();
    }
    std::printf("%s", md.str().c_str());
    (void)head_j;
    return 0;
}
