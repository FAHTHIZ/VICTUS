// SPDX-License-Identifier: Apache-2.0
// MIMIC external genitalia and perineum (ADR-0790): the midline curve, refinement levels and the
// anatomical height field. See genitals_internal.hpp.
#include "genitals_internal.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace gamut::anatomy::detail {

namespace {

float smooth01(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}
// 1 between a and b, rising over ra before a and falling over rb after b.
float window(float x, float a, float b, float ra, float rb) {
    return smooth01((x - a) / ra + 1.0f) * (1.0f - smooth01((x - b) / rb));
}
float bell(float x, float c, float w) {
    const float t = (x - c) / w;
    return std::exp(-t * t);
}

// Where the posterior commissure sits in front of the crotch's lowest midline point (template mm).
constexpr float kCommissureFromLow = 8.0f;

} // namespace

PelvicCurve pelvic_curve(std::span<const math::Vec3> pos, std::span<const std::uint32_t> tri, math::Vec3 hips) {
    PelvicCurve c;
    c.mid_x = hips.x;
    const float X = hips.x;
    // Section of the skin with the plane x = X below the hip joint (the lower abdomen, the crotch and
    // the buttock cleft), as (y, z) points.
    std::vector<std::array<float, 2>> pts;
    for (std::size_t t = 0; t + 2 < tri.size(); t += 3) {
        for (int e = 0; e < 3; ++e) {
            const math::Vec3 a = pos[tri[t + std::size_t(e)]], b = pos[tri[t + std::size_t((e + 1) % 3)]];
            const float fa = a.x - X, fb = b.x - X;
            if ((fa < 0.0f) == (fb < 0.0f)) continue;
            const float k = fa / (fa - fb);
            const math::Vec3 p = a + (b - a) * k;
            if (p.y > hips.y - 0.02f || p.y < hips.y - 0.30f || std::fabs(p.z - hips.z) > 0.22f) continue;
            pts.push_back({p.y, p.z});
        }
    }
    if (pts.size() < 16) return c;
    // Order by the angle about a centre above the crotch: from the back (z < 0) under to the front.
    const float cy = hips.y - 0.02f, cz = hips.z;
    std::sort(pts.begin(), pts.end(), [&](const auto& p, const auto& q) {
        return std::atan2(p[1] - cz, cy - p[0]) < std::atan2(q[1] - cz, cy - q[0]);
    });
    // Drop the duplicates every shared edge gives, then smooth lightly (the section of a 15-50 mm
    // mesh has corners at every edge).
    std::vector<std::array<float, 2>> u;
    for (const auto& p : pts)
        if (u.empty() || std::hypot(p[0] - u.back()[0], p[1] - u.back()[1]) > 1e-4f) u.push_back(p);
    if (u.size() < 8) return c;
    for (int pass = 0; pass < 2; ++pass) {
        std::vector<std::array<float, 2>> v = u;
        for (std::size_t i = 1; i + 1 < u.size(); ++i)
            for (int k = 0; k < 2; ++k)
                v[i][std::size_t(k)] = 0.25f * u[i - 1][std::size_t(k)] + 0.5f * u[i][std::size_t(k)] + 0.25f * u[i + 1][std::size_t(k)];
        u = std::move(v);
    }
    // Resample every 1 mm of arc.
    std::vector<float> arc(u.size(), 0.0f);
    for (std::size_t i = 1; i < u.size(); ++i) arc[i] = arc[i - 1] + std::hypot(u[i][0] - u[i - 1][0], u[i][1] - u[i - 1][1]);
    const float total = arc.back();
    if (total < 0.1f) return c;
    std::size_t j = 0;
    float low = 1e9f, s_low = 0.0f;
    for (float s = 0.0f; s <= total; s += 0.001f) {
        while (j + 2 < arc.size() && arc[j + 1] < s) ++j;
        const float span = std::max(arc[j + 1] - arc[j], 1e-9f);
        const float k = std::clamp((s - arc[j]) / span, 0.0f, 1.0f);
        const std::array<float, 2> p{u[j][0] + (u[j + 1][0] - u[j][0]) * k, u[j][1] + (u[j + 1][1] - u[j][1]) * k};
        if (p[0] < low) low = p[0], s_low = s;
        c.yz.push_back(p);
    }
    c.s_origin = s_low + 0.001f * kCommissureFromLow;
    c.ok = c.yz.size() > 50;
    return c;
}

CurveCoord curve_coord(const PelvicCurve& c, float y, float z) {
    CurveCoord out{0.0f, 1e9f};
    if (!c.ok) return out;
    // Nearest sample, then the nearest point on its two segments.
    std::size_t best = 0;
    float bd = 1e18f;
    for (std::size_t i = 0; i < c.yz.size(); i += 4) {
        const float dy = c.yz[i][0] - y, dz = c.yz[i][1] - z, d = dy * dy + dz * dz;
        if (d < bd) bd = d, best = i;
    }
    const std::size_t lo = best >= 4 ? best - 4 : 0, hi = std::min(c.yz.size() - 1, best + 4);
    for (std::size_t i = lo; i <= hi; ++i) {
        const float dy = c.yz[i][0] - y, dz = c.yz[i][1] - z, d = dy * dy + dz * dz;
        if (d < bd) bd = d, best = i;
    }
    float s = float(best) * 0.001f, d = std::sqrt(bd);
    for (int side = -1; side <= 1; side += 2) {
        const std::ptrdiff_t k = std::ptrdiff_t(best) + side;
        if (k < 0 || k >= std::ptrdiff_t(c.yz.size())) continue;
        const auto& a = c.yz[best];
        const auto& b = c.yz[std::size_t(k)];
        const float ey = b[0] - a[0], ez = b[1] - a[1], ee = ey * ey + ez * ez;
        if (ee <= 0.0f) continue;
        const float t = std::clamp(((y - a[0]) * ey + (z - a[1]) * ez) / ee, 0.0f, 1.0f);
        const float py = a[0] + ey * t, pz = a[1] + ez * t, dd = std::hypot(y - py, z - pz);
        if (dd < d) d = dd, s = (float(best) + float(side) * t) * 0.001f;
    }
    out.s = (s - c.s_origin) * 1000.0f;
    out.d = d * 1000.0f;
    return out;
}

int genital_refine_level(float s, float u, float d) {
    u = std::fabs(u);
    const float anus = std::hypot(s + 34.0f, u);
    // Level 5 (about 0.6 mm) only where the labia minora and the glans are (1-2 mm features);
    // level 4 (about 1.2 mm) over the cleft and the anal verge; level 3 (2.5 mm) over the labia
    // majora. Each finer level adds vertices to every body, so the bands are kept tight.
    if (d < 6.0f && s > 3.0f && s < 58.0f && u < 3.6f) return 5;
    if (d < 9.0f && ((s > -4.0f && s < 80.0f && u < 7.0f) || anus < 9.0f)) return 4;
    if (d < 16.0f && s > -44.0f && s < 90.0f && u < 22.0f) return 3;
    if (d < 24.0f && s > -54.0f && s < 112.0f && u < 34.0f) return 2;
    if (d < 32.0f && s > -64.0f && s < 140.0f && u < 46.0f) return 1;
    return 0;
}

float genital_region_weight(float s, float u, float d) {
    u = std::fabs(u);
    return (1.0f - smooth01((d - 32.0f) / 14.0f)) * (1.0f - smooth01((u - 48.0f) / 12.0f)) *
           smooth01((s + 72.0f) / 12.0f) * (1.0f - smooth01((s - 152.0f) / 16.0f));
}

namespace {

// Half-width of the pudendal cleft at the labia majora's crests (mm): about 8 mm along the middle,
// narrowing to the anterior and posterior commissures where the labia join.
float majora_crest(float s) {
    return 8.0f * (0.45f + 0.55f * window(s, 2.0f, 74.0f, 12.0f, 14.0f)) + 1.5f * bell(s, 38.0f, 26.0f);
}

} // namespace

float vulva_height(float s, float u, const VulvaShape& sh) {
    const float au = std::fabs(u);
    float h = 0.0f;
    // Mons pubis: the fat pad over the pubic symphysis, a broad low mound that runs down into the
    // labia majora (about 6 mm proud of the lower abdomen on an average adult).
    h += 6.0f * sh.mons * bell(s, 112.0f, 34.0f) * std::exp(-std::pow(au / 46.0f, 4.0f));
    // Labia majora: two rounded folds about 80 mm long (Kreklau 2018: 80 +/- 15 mm) and 20-25 mm
    // wide, apposed at the midline. The inner face falls steeply into the cleft, the outer one runs
    // out over 10-12 mm to the genitocrural fold.
    // They flatten out at the posterior commissure into the perineum (full height only from about
    // 6 mm in front of it, gone 8 mm behind it).
    const float em = window(s, 6.0f, 88.0f, 14.0f, 16.0f);
    const float crest = majora_crest(s);
    const float r = au - crest;
    const float sig = r < 0.0f ? 3.2f : 11.0f;
    h += 6.5f * sh.majora * em * std::exp(-(r / sig) * (r / sig));
    // Genitocrural fold between each labium majus and the thigh.
    h -= 1.8f * em * bell(au, crest + 20.0f, 4.5f);
    // Pudendal cleft (rima pudendi): the line where the labia majora meet.
    const float ec = window(s, -1.0f, 84.0f, 5.0f, 7.0f);
    h -= 2.5f * ec * std::exp(-(au / 1.8f) * (au / 1.8f));
    // Labia minora: thin folds inside the cleft, about 45 mm long (42 +/- 16 mm) from the posterior
    // fourchette to the frenulum of the clitoris. Their free edges sit 1-2 mm off the midline; how far
    // they rise relative to the majora (hidden in the cleft, level, or past them) varies widely
    // between women (width 13 +/- 8 mm).
    const float el = window(s, 5.0f, 54.0f, 7.0f, 9.0f);
    const float hl = 4.6f + 3.4f * std::clamp(sh.minora, -1.0f, 1.0f);
    h += hl * el * bell(au, 1.7f, 1.0f);
    // Vestibule between the minora, with the introitus (about 28 mm long) at its back and the
    // urethral meatus about 22 mm below the clitoris.
    const float ev = window(s, 3.0f, 46.0f, 4.0f, 6.0f);
    h -= 1.4f * ev * std::exp(-(au / 0.8f) * (au / 0.8f));
    h -= 2.6f * bell(s, 15.0f, 10.0f) * std::exp(-(au / 2.0f) * (au / 2.0f));
    h -= 0.7f * bell(s, 29.0f, 1.2f) * std::exp(-(au / 0.7f) * (au / 0.7f));
    // Clitoral hood (prepuce), about 24 mm long, where the labia minora meet in front, and the glans
    // (about 5 mm wide, Kreklau 2018: 4.6 +/- 2.5 mm) just under its lower edge.
    h += 3.4f * sh.hood * window(s, 52.0f, 74.0f, 6.0f, 9.0f) * std::exp(-(au / 2.6f) * (au / 2.6f));
    h += 2.0f * sh.clitoris * std::exp(-((s - 51.0f) / 2.0f) * ((s - 51.0f) / 2.0f) - (au / 2.0f) * (au / 2.0f));
    // Perineum (about 22-31 mm from the fourchette to the anal margin) with its median raphe.
    h += 0.35f * window(s, -24.0f, -3.0f, 4.0f, 4.0f) * std::exp(-(au / 0.9f) * (au / 0.9f));
    // Anal verge: a puckered funnel about 12 mm across with radial folds.
    const float ds = s + 34.0f, ra = std::hypot(ds, au);
    if (ra < 18.0f) {
        const float theta = std::atan2(u, ds);
        h -= 4.5f * sh.anus * std::exp(-(ra / 4.2f) * (ra / 4.2f));
        h += sh.anus * (0.55f * bell(ra, 7.0f, 2.6f) + 0.45f * std::cos(11.0f * theta) * bell(ra, 5.0f, 2.4f));
    }
    return h;
}

VulvaTissue vulva_tissue(float s, float u, const VulvaShape& sh) {
    const float au = std::fabs(u);
    VulvaTissue t;
    const float crest = majora_crest(s);
    const float em = window(s, -4.0f, 86.0f, 10.0f, 14.0f);
    // Hyperpigmentation: strongest on the inner faces of the majora and fading out over their outer
    // slopes; the perineum and the anal verge are darker as well.
    t.pigment = em * (1.0f - smooth01((au - crest) / 14.0f));
    t.pigment = std::max(t.pigment, window(s, -46.0f, 0.0f, 6.0f, 4.0f) * (1.0f - smooth01((au - 9.0f) / 10.0f)) * 0.8f);
    // Labia minora and hood.
    const float el = window(s, 4.0f, 76.0f, 6.0f, 8.0f);
    t.minora = el * (1.0f - smooth01((au - (2.2f + 1.2f * std::max(0.0f, sh.minora))) / 1.6f));
    // Mucosa: the vestibule between the minora, the introitus and the glans.
    const float ev = window(s, 3.0f, 46.0f, 4.0f, 6.0f) * (1.0f - smooth01((au - 0.9f) / 0.9f));
    const float glans = std::exp(-((s - 51.0f) / 2.2f) * ((s - 51.0f) / 2.2f) - (au / 2.2f) * (au / 2.2f));
    t.mucosa = std::max(ev, glans);
    // Rugae: the minora's crinkled free edges and the anal folds.
    const float ra = std::hypot(s + 34.0f, au);
    t.rugae = std::max(t.minora * bell(au, 1.7f, 1.2f), bell(ra, 5.5f, 3.0f));
    return t;
}

} // namespace gamut::anatomy::detail
