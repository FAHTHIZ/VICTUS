// SPDX-License-Identifier: Apache-2.0
// MIMIC skin creases, veins and moles (ADR-0697). See skin_creases_internal.hpp.
//
// Anatomy followed (standard surface-anatomy descriptions, not traced from any image): the wrist
// has two or three transverse flexion creases, the distal one at the wrist joint; the palm has the
// thenar crease arcing round the ball of the thumb, the proximal transverse crease from the radial
// edge (sharing the thenar crease's start) and the distal transverse crease from the ulnar edge
// towards the web between index and middle fingers; each finger has a crease at its base about a
// third of the way to the middle joint, a double crease at the middle joint and a single one at the
// end joint, the thumb one at each joint; the skin over the extended middle and end knuckles, the
// olecranon and the patella lies in loose transverse wrinkles; the inner elbow, the back of the knee
// and the front of the ankle carry one or two flexion creases; the front of the neck shows two
// horizontal lines. Veins: the dorsal venous network of the hand and foot and the superficial
// veins of the inner forearm and elbow show through thin skin as blue-green lines.
#include "skin_creases_internal.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace gamut::anatomy::detail {
namespace {

using math::Vec3;

float clamp01(float x) noexcept { return std::clamp(x, 0.0f, 1.0f); }
// Rounded vein cross-section from a noise zero crossing (no crest at the centre line).
float vein_line(float noise, float width) noexcept { return std::exp(-(noise * noise) / (width * width)); }
float smooth(float a, float b, float x) noexcept {
    const float t = clamp01((x - a) / (b - a));
    return t * t * (3 - 2 * t);
}
std::uint32_t hash3(int x, int y, int z, std::uint32_t s) noexcept {
    std::uint32_t h = std::uint32_t(x) * 73856093u ^ std::uint32_t(y) * 19349663u ^ std::uint32_t(z) * 83492791u ^ (s * 0x9E3779B1u);
    h ^= h >> 16, h *= 0x7FEB352Du, h ^= h >> 15, h *= 0x846CA68Bu, h ^= h >> 16;
    return h;
}
float h01(std::uint32_t& h) noexcept {
    h ^= h >> 13, h *= 0x5bd1e995u, h ^= h >> 15;
    return float(h & 0xFFFFFFu) / float(0xFFFFFF);
}
// Smooth value noise in [-1, 1], one unit per lattice cell.
float vnoise(Vec3 p, std::uint32_t s) noexcept {
    const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
    const int ix = int(fx), iy = int(fy), iz = int(fz);
    const float tx = p.x - fx, ty = p.y - fy, tz = p.z - fz;
    const float ux = tx * tx * (3 - 2 * tx), uy = ty * ty * (3 - 2 * ty), uz = tz * tz * (3 - 2 * tz);
    const auto v = [&](int dx, int dy, int dz) { return float(hash3(ix + dx, iy + dy, iz + dz, s) & 0xFFFFu) / 32767.5f - 1.0f; };
    const auto lx = [&](int dy, int dz) { return v(0, dy, dz) + (v(1, dy, dz) - v(0, dy, dz)) * ux; };
    const float a = lx(0, 0) + (lx(1, 0) - lx(0, 0)) * uy, b = lx(0, 1) + (lx(1, 1) - lx(0, 1)) * uy;
    return a + (b - a) * uz;
}
Vec3 ortho(Vec3 v, Vec3 axis) noexcept {
    const Vec3 o = v - axis * math::dot(v, axis);
    return math::length(o) > 1e-9f ? math::normalize(o) : Vec3{0, 0, 1};
}
float seg_dist(Vec3 p, Vec3 a, Vec3 b, float* t_out = nullptr) noexcept {
    const Vec3 ab = b - a;
    const float t = std::clamp(math::dot(p - a, ab) / std::max(math::dot(ab, ab), 1e-12f), 0.0f, 1.0f);
    if (t_out) *t_out = t;
    return math::length(p - (a + ab * t));
}

// One groove: depth (mm, positive = deeper) at `t` mm from its centre line.
struct Groove {
    float fp_mm;
    float operator()(float t, float width, float depth) const noexcept {
        const float w = std::max(width, 1.2f * fp_mm);
        return depth * (width / w) * std::exp(-(t * t) / (w * w));
    }
};

// Quadratic Bezier palm lines in the palm frame (u: 0 wrist joint .. 1 middle MCP; v: +1 index
// MCP .. -1 pinky MCP).
struct PalmLine {
    float u0, v0, u1, v1, u2, v2, depth;
};
constexpr PalmLine kPalm[] = {
    {0.80f, -1.40f, 0.86f, -0.35f, 0.99f, 0.40f, 0.65f}, // distal transverse ("heart")
    {0.69f, 1.40f, 0.60f, 0.20f, 0.56f, -0.95f, 0.50f},  // proximal transverse ("head")
    {0.69f, 1.40f, 0.36f, 0.62f, -0.05f, 0.60f, 0.60f},  // thenar ("life")
};

} // namespace

SkinCreases skin_creases(const Body& b, float mm, std::uint64_t seed) {
    SkinCreases c;
    c.mm = mm;
    c.seed = std::uint32_t(seed * 2654435761ull) ^ 0x5EEDu;
    const auto J = [&](std::string_view n, Vec3& out) {
        for (const Joint& j : b.joints)
            if (j.name == n) return out = j.world_position, true;
        return false;
    };
    Vec3 jaw;
    if (!J("Neck", c.neck) || !J("Jaw", jaw)) return c;
    c.chin = jaw;
    bool any = false;
    for (int k = 0; k < 2; ++k) {
        SkinCreases::Side& S = c.side[std::size_t(k)];
        const std::string sfx = k == 0 ? ".L" : ".R";
        const auto j = [&](const char* n, Vec3& out) { return J(std::string(n) + sfx, out); };
        Vec3 i1, p1, m1;
        if (!j("UpperArm", S.shoulder) || !j("LowerArm", S.elbow) || !j("Hand", S.wrist) || !j("UpperLeg", S.hip) ||
            !j("LowerLeg", S.knee) || !j("Foot", S.ankle) || !j("Toe", S.toe) || !j("Index1", i1) || !j("Pinky1", p1) ||
            !j("Middle1", m1))
            continue;
        // The palm: normal from the knuckle row and the hand axis; it faces the thigh in the A-pose.
        S.hand_o = S.wrist;
        S.hand_a = math::normalize(m1 - S.wrist);
        S.hand_l = ortho(i1 - p1, S.hand_a);
        S.hand_len = math::length(m1 - S.wrist);
        S.hand_half = 0.5f * std::abs(math::dot(i1 - p1, S.hand_l));
        Vec3 dorsal = math::normalize(math::cross(S.hand_l, S.hand_a));
        const float sx = k == 0 ? 1.0f : -1.0f;
        if (dorsal.x * sx < 0) dorsal = dorsal * -1.0f; // the back of the hand faces outwards at rest
        S.palm_n = dorsal * -1.0f;
        const char* names[5] = {"Thumb", "Index", "Middle", "Ring", "Pinky"};
        bool fingers = true;
        for (int f = 0; f < 5; ++f) {
            SkinCreases::Finger& F = S.fingers[std::size_t(f)];
            F.thumb = f == 0;
            for (int q = 0; q < 3; ++q)
                fingers &= j((std::string(names[f]) + char('1' + q)).c_str(), F.j[std::size_t(q)]);
            F.j[3] = F.j[2] + (F.j[2] - F.j[1]) * 0.95f;
            const Vec3 axis = math::normalize(F.j[2] - F.j[0]);
            // The thumb's pad faces across the palm towards the fingers.
            F.pad = F.thumb ? ortho(S.palm_n * 0.4f + math::normalize(i1 - F.j[2]), axis) : ortho(S.palm_n, axis);
        }
        if (!fingers) continue;
        const Vec3 ua = math::normalize(S.shoulder - S.elbow), fa = math::normalize(S.wrist - S.elbow);
        const Vec3 bend = (ua + fa) * -1.0f;
        S.elbow_back = math::length(bend) > 0.15f ? math::normalize(bend) : Vec3{0, 0, -1};
        if (S.elbow_back.z > 0) S.elbow_back = S.elbow_back * -1.0f;
        S.elbow_back = ortho(S.elbow_back, math::normalize(fa - ua));
        S.ok = true;
        any = true;
    }
    c.ok = any;
    return c;
}

std::vector<CreaseGate> crease_gates(const Body& b) {
    std::vector<CreaseGate> g(b.positions.size());
    if (b.skin_joints.size() < b.positions.size() || b.skin_weights.size() < b.positions.size()) return g;
    // Joint index -> (region, side).
    enum R : std::uint8_t { None, Hand, Fore, Upper, Thigh, Shin, Foot, Neck };
    std::vector<std::pair<R, int>> role(b.joints.size(), {None, 0});
    for (std::size_t i = 0; i < b.joints.size(); ++i) {
        const std::string& n = b.joints[i].name;
        const int side = n.ends_with(".R") ? 1 : 0;
        const auto is = [&](std::string_view p) { return n.starts_with(p); };
        R r = None;
        if (is("Hand") || is("Thumb") || is("Index") || is("Middle") || is("Ring") || is("Pinky")) r = Hand;
        else if (is("LowerArm")) r = Fore;
        else if (is("UpperArm")) r = Upper;
        else if (is("UpperLeg")) r = Thigh;
        else if (is("LowerLeg")) r = Shin;
        else if (is("Foot") || is("Toe")) r = Foot;
        else if (n == "Neck") r = Neck;
        role[i] = {r, side};
    }
    for (std::size_t v = 0; v < b.positions.size(); ++v)
        for (std::size_t q = 0; q < kSkinInfluences; ++q) {
            const std::size_t ji = b.skin_joints[v][q];
            const float w = b.skin_weights[v][q];
            if (ji >= role.size() || w <= 0) continue;
            const auto [r, s] = role[ji];
            CreaseGate& G = g[v];
            const std::size_t k = std::size_t(s);
            switch (r) {
            case Hand: G.hand[k] += w; break;
            case Fore: G.forearm[k] += w; break;
            case Upper: G.upper[k] += w; break;
            case Thigh: G.thigh[k] += w; break;
            case Shin: G.shin[k] += w; break;
            case Foot: G.foot[k] += w; break;
            case Neck: G.neck += w; break;
            default: break;
            }
        }
    return g;
}

CreaseSample crease_sample(const SkinCreases& c, const CreaseGate& g, Vec3 p, Vec3 n, float footprint) {
    CreaseSample out;
    if (!c.ok) return out;
    const float mm = c.mm, inv = 1.0f / mm;
    const Groove groove{footprint * inv};
    float depth = 0, raise = 0, mole_raise = 0; // mm
    const auto add = [&](float d) { depth += d; };
    bool palmar_skin = false;
    for (std::size_t k = 0; k < 2; ++k) {
        const SkinCreases::Side& S = c.side[k];
        if (!S.ok) continue;
        const float hand = clamp01(g.hand[k] * 1.5f), fore = clamp01(g.forearm[k] * 1.5f), upper = g.upper[k];
        const float wrist_gate = clamp01(hand + fore), elbow_gate = clamp01(1.5f * (upper + g.forearm[k]));
        const float knee_gate = clamp01(1.5f * (g.thigh[k] + g.shin[k])), ankle_gate = clamp01(1.5f * (g.shin[k] + g.foot[k]));
        const float palm_side = math::dot(n, S.palm_n);
        // ---- Hand: palm lines, finger creases, knuckle wrinkles, wrist creases, dorsal veins.
        if (wrist_gate > 0.01f && math::length(p - S.wrist) < 0.25f) {
            const Vec3 d = p - S.hand_o;
            const float u = math::dot(d, S.hand_a) / S.hand_len, v = math::dot(d, S.hand_l) / S.hand_half;
            // The nearest finger, if within its skin.
            int fi = -1;
            float fd = 1e9f;
            for (int f = 0; f < 5; ++f) {
                const SkinCreases::Finger& F = S.fingers[std::size_t(f)];
                for (int q = 0; q < 3; ++q) {
                    const float dd = seg_dist(p, F.j[std::size_t(q)], F.j[std::size_t(q + 1)]);
                    if (dd < fd) fd = dd, fi = f;
                }
            }
            const bool on_finger = fi >= 0 && fd * inv < 13.0f && hand > 0.3f && (fi == 0 || u > 0.92f);
            if (on_finger) {
                const SkinCreases::Finger& F = S.fingers[std::size_t(fi)];
                const float pad = math::dot(n, F.pad);
                const float palm = smooth(0.05f, 0.45f, pad), back = smooth(0.05f, 0.45f, -pad);
                palmar_skin = pad > 0.2f;
                const auto at_joint = [&](int q, Vec3& axis) {
                    axis = math::normalize(F.j[std::size_t(std::min(q + 1, 3))] - F.j[std::size_t(std::max(q - 1, 0))]);
                    return math::dot(p - F.j[std::size_t(q)], axis) * inv;
                };
                Vec3 ax;
                // Palmar creases: finger base (a third of the way to the middle joint; the
                // thumb's at its base joint), double at the middle joint, single at the end joint.
                if (palm > 0) {
                    float t;
                    if (!F.thumb) {
                        const Vec3 base = F.j[0] + (F.j[1] - F.j[0]) * 0.36f;
                        ax = math::normalize(F.j[1] - F.j[0]);
                        t = math::dot(p - base, ax) * inv;
                        add(palm * groove(t, 0.55f, 0.42f));
                    } else {
                        t = at_joint(1, ax);
                        add(palm * groove(t + 0.5f, 0.55f, 0.40f));
                    }
                    t = at_joint(F.thumb ? 2 : 1, ax);
                    add(palm * (groove(t + 1.4f, 0.45f, 0.38f) + (F.thumb ? 0.0f : groove(t - 0.9f, 0.4f, 0.30f))));
                    if (!F.thumb) {
                        t = at_joint(2, ax);
                        add(palm * groove(t + 0.4f, 0.45f, 0.34f));
                    }
                }
                // Dorsal wrinkles over the middle and end knuckles: short curved transverse lines.
                if (back > 0) {
                    for (int q = F.thumb ? 2 : 1; q <= 2; ++q) {
                        const float t = at_joint(q, ax);
                        const Vec3 lat_dir = math::normalize(math::cross(ax, F.pad));
                        const float lat = math::dot(p - F.j[std::size_t(q)], lat_dir) * inv;
                        const float reach = q == 1 ? 6.5f : 4.5f;
                        if (std::abs(t) > reach + 2.0f) continue;
                        const float bow = t - 0.05f * lat * lat + 0.6f * vnoise(Vec3{lat * 0.4f, t * 0.2f, float(q + 7 * fi)}, c.seed);
                        const float spacing = q == 1 ? 1.7f : 1.4f;
                        const float ph = bow / spacing, line = std::round(ph);
                        const float s = (ph - line) * spacing;
                        std::uint32_t hh = hash3(int(line), q, fi + 9 * int(k), c.seed);
                        const float len = 0.5f + 0.5f * h01(hh);
                        const float fade = (1.0f - smooth(reach - 2.0f, reach + 1.0f, std::abs(t))) *
                                           (1.0f - smooth(3.5f * len, 6.0f * len, std::abs(lat)));
                        add(back * fade * groove(s, 0.32f, (q == 1 ? 0.20f : 0.13f) * (0.6f + 0.4f * h01(hh))));
                    }
                }
            } else if (hand > 0.2f && u > -0.25f && u < 1.08f && std::abs(v) < 1.7f) {
                const float palm = smooth(0.15f, 0.55f, palm_side);
                palmar_skin = palm_side > 0.3f;
                if (palm > 0) {
                    // Palm lines: distance in mm to each curve.
                    for (const PalmLine& L : kPalm) {
                        float best = 1e9f, along = 0;
                        Vec3 prev{};
                        for (int s = 0; s <= 20; ++s) {
                            const float t = float(s) / 20.0f, a = (1 - t) * (1 - t), bb = 2 * (1 - t) * t, cc = t * t;
                            const float cu = a * L.u0 + bb * L.u1 + cc * L.u2, cv = a * L.v0 + bb * L.v1 + cc * L.v2;
                            const Vec3 q{cu * S.hand_len * inv, cv * S.hand_half * inv, 0};
                            if (s > 0) {
                                float tt;
                                const float dd = seg_dist(Vec3{u * S.hand_len * inv, v * S.hand_half * inv, 0}, prev, q, &tt);
                                if (dd < best) best = dd, along = (float(s - 1) + tt) / 20.0f;
                            }
                            prev = q;
                        }
                        // Deeper mid-line, fading at the ends, with a little breakup.
                        const float ends = smooth(0.0f, 0.12f, along) * smooth(1.0f, 0.85f, along);
                        const float vary = 0.75f + 0.25f * vnoise(Vec3{along * 9.0f, float(&L - kPalm), 0.5f}, c.seed);
                        add(palm * ends * vary * groove(best, 0.6f, L.depth));
                    }
                    // The fine crease network between them.
                    const Vec3 q = p * (inv / 2.6f);
                    const float net = std::abs(vnoise(q, c.seed + 11));
                    add(palm * 0.09f * (1.0f - smooth(0.0f, 0.12f, net)));
                }
                // Dorsal hand veins.
                const float back = smooth(0.15f, 0.5f, -palm_side) * (1.0f - smooth(0.85f, 1.0f, u));
                if (back > 0) {
                    const Vec3 q = p * inv;
                    const float along = math::dot(q, S.hand_a);
                    const Vec3 crossc = q - S.hand_a * along;
                    const Vec3 st = crossc * (1.0f / 9.0f) + S.hand_a * (along / 26.0f);
                    const float line = vein_line(vnoise(st, c.seed + 21), 0.055f);
                    const float keep = smooth(-0.2f, 0.25f, vnoise(q * (1.0f / 22.0f), c.seed + 22));
                    const float vein = back * line * keep;
                    out.vein = std::max(out.vein, vein);
                    raise += 0.16f * vein;
                }
            }
            // Wrist creases across the forearm axis, on the palmar side (a faint pair on the back).
            const Vec3 wa = math::normalize(S.wrist - S.elbow);
            const float t = math::dot(p - S.wrist, wa) * inv;
            if (t > -30.0f && t < 10.0f && math::length((p - S.wrist) - wa * (t * mm)) * inv < 45.0f) {
                const Vec3 rel = (p - S.wrist) - wa * (t * mm);
                const float lat = math::dot(rel, ortho(S.hand_l, wa)) * inv;
                const float bow = t - 0.004f * lat * lat;
                const float ps = smooth(0.0f, 0.45f, math::dot(n, S.palm_n)), ds = smooth(0.1f, 0.5f, -math::dot(n, S.palm_n));
                const float w = wrist_gate * (1.0f - smooth(16.0f, 27.0f, std::abs(lat)));
                add(w * ps * (groove(bow + 1.0f, 0.5f, 0.45f) + groove(bow + 8.5f, 0.45f, 0.32f) + groove(bow + 17.0f, 0.5f, 0.16f)));
                add(w * ds * (groove(bow + 3.0f, 0.6f, 0.10f) + groove(bow + 8.0f, 0.6f, 0.08f)));
            }
            // Inner-forearm veins (palmar side above the wrist).
            if (fore > 0.2f && t < -25.0f) {
                const float front = smooth(0.1f, 0.6f, math::dot(n, S.palm_n));
                const Vec3 q = p * inv;
                const float along = math::dot(q, wa);
                const Vec3 st = (q - wa * along) * (1.0f / 7.0f) + wa * (along / 45.0f);
                const float line = vein_line(vnoise(st, c.seed + 31), 0.045f);
                const float vein = 0.7f * front * fore * line * smooth(-0.3f, 0.2f, vnoise(q * (1.0f / 40.0f), c.seed + 32));
                out.vein = std::max(out.vein, vein);
                raise += 0.06f * vein;
            }
        }
        // ---- Elbow: inner-elbow flexion crease; loose wrinkles over the olecranon.
        if (elbow_gate > 0.01f && math::length(p - S.elbow) < 0.09f) {
            const Vec3 ua = math::normalize(S.shoulder - S.elbow), fa = math::normalize(S.wrist - S.elbow);
            const Vec3 ax = math::normalize(fa - ua);
            const Vec3 d = p - S.elbow;
            const float t = math::dot(d, ax) * inv;
            const Vec3 lat_dir = math::normalize(math::cross(ax, S.elbow_back));
            const float lat = math::dot(d, lat_dir) * inv;
            const float facing = math::dot(n, S.elbow_back);
            const float front = smooth(0.2f, 0.6f, -facing), back = smooth(0.15f, 0.55f, facing);
            if (front > 0) {
                const float bow = t + 0.006f * lat * lat;
                add(elbow_gate * front * (groove(bow, 0.8f, 0.35f) + groove(bow - 8.0f, 0.7f, 0.14f)) * (1.0f - smooth(25.0f, 40.0f, std::abs(lat))));
                // Cubital-fossa veins.
                const Vec3 q = p * inv;
                const float along = math::dot(q, ax);
                const Vec3 st = (q - ax * along) * (1.0f / 8.0f) + ax * (along / 40.0f);
                const float line = vein_line(vnoise(st, c.seed + 41), 0.045f);
                const float vein = 0.6f * elbow_gate * front * line * (1.0f - smooth(20.0f, 45.0f, std::abs(t)));
                out.vein = std::max(out.vein, vein);
            }
            if (back > 0) {
                const float r = std::sqrt(t * t + 0.8f * lat * lat);
                const float reach = 1.0f - smooth(14.0f, 26.0f, r);
                if (reach > 0) {
                    const float warp = 1.8f * vnoise(Vec3{lat * 0.12f, t * 0.05f, float(k) * 5.0f}, c.seed + 51);
                    const float spacing = 3.2f, ph = (t + warp + 0.02f * lat * lat) / spacing, line = std::round(ph);
                    const float s = (ph - line) * spacing;
                    std::uint32_t hh = hash3(int(line), int(k), 3, c.seed);
                    const float seg = smooth(-0.35f, 0.25f, vnoise(Vec3{lat / 9.0f, line * 1.7f, 2.0f}, c.seed + 52));
                    add(elbow_gate * back * reach * seg * groove(s, 0.55f, 0.24f * (0.6f + 0.4f * h01(hh))));
                }
            }
        }
        // ---- Knee: loose folds over and above the patella; flexion crease behind.
        if (knee_gate > 0.01f && math::length(p - S.knee) < 0.12f) {
            const Vec3 la = math::normalize(S.ankle - S.knee);
            const Vec3 front = ortho(Vec3{0, 0, 1}, la);
            const Vec3 d = p - S.knee;
            const float t = math::dot(d, la) * inv; // + towards the ankle
            const float lat = math::dot(d, math::normalize(math::cross(la, front))) * inv;
            const float facing = math::dot(n, front);
            const float fr = smooth(0.25f, 0.65f, facing), bk = smooth(0.3f, 0.7f, -facing);
            if (fr > 0 && t > -60.0f && t < 5.0f) {
                const float warp = 2.0f * vnoise(Vec3{lat * 0.08f, t * 0.04f, 11.0f + float(k)}, c.seed + 61);
                const float spacing = 5.5f, ph = (t + warp - 0.01f * lat * lat) / spacing, line = std::round(ph);
                const float s = (ph - line) * spacing;
                const float zone = smooth(-58.0f, -42.0f, t) * (1.0f - smooth(-8.0f, 4.0f, t)) * (1.0f - smooth(22.0f, 34.0f, std::abs(lat)));
                const float seg = smooth(-0.4f, 0.2f, vnoise(Vec3{lat / 12.0f, line * 2.3f, 4.0f}, c.seed + 62));
                add(knee_gate * fr * zone * seg * groove(s, 0.9f, 0.16f));
            }
            if (bk > 0) {
                const float bow = t + 0.004f * lat * lat;
                const float seg = 0.55f + 0.45f * smooth(-0.5f, 0.3f, vnoise(Vec3{lat / 10.0f, 7.0f, float(k)}, c.seed + 63));
                add(knee_gate * bk * seg * (groove(bow + 4.0f, 5.0f, 0.16f) + groove(bow - 8.0f, 3.5f, 0.05f)) * (1.0f - smooth(30.0f, 50.0f, std::abs(lat))));
            }
        }
        // ---- Ankle: flexion creases across the front; dorsal foot veins.
        if (ankle_gate > 0.01f && math::length(p - S.ankle) < 0.16f) {
            const Vec3 sa = math::normalize(S.ankle - S.knee);
            const Vec3 d = p - S.ankle;
            const float t = math::dot(d, sa) * inv;
            const float front = smooth(0.3f, 0.7f, n.z);
            const float lat = (p.x - S.ankle.x) * inv;
            if (front > 0 && t > -40.0f && t < 30.0f) {
                const float bow = t - 0.008f * lat * lat;
                add(ankle_gate * front * (groove(bow + 4.0f, 0.7f, 0.26f) + groove(bow - 4.0f, 0.6f, 0.16f)) * (1.0f - smooth(22.0f, 32.0f, std::abs(lat))));
            }
            const float top = smooth(0.25f, 0.6f, n.y) * clamp01(g.foot[k] * 1.5f);
            if (top > 0 && p.z > S.ankle.z) {
                const Vec3 fa = math::normalize(S.toe - S.ankle);
                const Vec3 q = p * inv;
                const float along = math::dot(q, fa);
                const Vec3 st = (q - fa * along) * (1.0f / 8.0f) + fa * (along / 24.0f);
                const float line = vein_line(vnoise(st, c.seed + 71), 0.05f);
                const float vein = 0.8f * top * line * smooth(-0.2f, 0.25f, vnoise(q * (1.0f / 25.0f), c.seed + 72));
                out.vein = std::max(out.vein, vein);
                raise += 0.22f * vein;
            }
        }
    }
    // ---- Neck: two horizontal lines across the front, curving up at the sides.
    if (g.neck > 0.05f) {
        const float x = (p.x - c.neck.x) * inv;
        const float span = (c.chin.y - c.neck.y) * inv;
        const float front = smooth(0.0f, 0.5f, n.z);
        if (front > 0 && std::abs(x) < 70.0f) {
            const float y = (p.y - c.neck.y) * inv - 0.0035f * x * x;
            const float fade = 1.0f - smooth(40.0f, 65.0f, std::abs(x));
            const float seg = smooth(-0.55f, 0.35f, vnoise(Vec3{x / 11.0f, 3.0f, 1.0f}, c.seed + 81));
            add(clamp01(g.neck * 2.0f) * front * fade * seg *
                (groove(y - 0.30f * span, 1.9f, 0.12f) + groove(y - 0.52f * span, 1.7f, 0.08f)));
        }
    }
    // ---- Moles: sparse pigmented spots, 0.5-1.8 mm, the larger ones slightly raised.
    if (!palmar_skin) {
        constexpr float kCell = 20.0f; // mm
        const Vec3 q = p * (inv / kCell);
        const int bx = int(std::floor(q.x)), by = int(std::floor(q.y)), bz = int(std::floor(q.z));
        // Centres sit at least 3 mm inside their cell, so only the texel's own cell can reach it.
        std::uint32_t h = hash3(bx, by, bz, c.seed + 91);
        if (h01(h) <= 0.03f * c.mole_density) {
            const auto in = [&](float r01) { return 0.15f + 0.7f * r01; };
            const Vec3 at{float(bx) + in(h01(h)), float(by) + in(h01(h)), float(bz) + in(h01(h))};
            const float r = 0.5f + 1.3f * std::pow(h01(h), 2.0f); // mm
            const float dist = math::length(q - at) * kCell;
            if (dist < r * 1.4f + 1.0f) {
                const float edge = std::max(0.25f, footprint * inv);
                const float cover = 1.0f - smooth(r - edge, r + edge, dist);
                out.mole = std::max(out.mole, cover);
                if (r > 1.1f) mole_raise += 0.12f * cover * std::sqrt(std::max(0.0f, 1.0f - (dist / r) * (dist / r)));
            }
        }
    }
    // Moles are pigment: their (small) rise is not scaled with the crease strength.
    out.groove = clamp01(c.strength * depth / 0.35f);
    out.vein *= std::min(1.0f, c.strength);
    out.height = (c.strength * (raise - depth) + mole_raise) * mm;
    return out;
}

} // namespace gamut::anatomy::detail
