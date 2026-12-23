// SPDX-License-Identifier: Apache-2.0
// MIMIC facial hair (ADR-0638): moustache, goatee, chin strap and short, full and long beards as
// tapered alpha-cut cards on the skin's beard area (the region the skin painter uses for stubble:
// upper lip, chin, jaw, lower cheeks, sideburns and, for longer styles, the throat).
//
// Each card is grown in its root triangle's frame (tangent along an edge, the face normal, their
// cross product) and stored in that frame, so the expression rows simply re-place every card on
// the expressed triangle: the beard follows jawOpen, smiles and the lips without a simulation.
// The layout is a pure function of the rest skin and Body::beard / beard_style / beard_seed, so
// expressions() regrows exactly the cards add_beard() made.
//
// Comparable systems: MetaHuman ships beards as strand grooms (and card LODs) authored per
// asset; Humanoit (MIT, azakhary/humanoit, src/portrait/beard.js) paints follicle regions for
// moustache, chin and cheeks and grows short strands from them. This file uses the same idea
// (named follicle regions combined per style) with its own region functions and card mesher; no
// MetaHuman or Humanoit data is used.
#include "gamut/anatomy/mimic.hpp"
#include "hair_internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace gamut::anatomy::detail {
namespace {

using math::Vec3;

float frand(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return float(s >> 8) * (1.0f / 16777216.0f);
}
Vec3 unit_or(Vec3 v, Vec3 fb) {
    const float l = math::length(v);
    return l > 1e-9f ? v / l : fb;
}
float smooth(float e0, float e1, float x) {
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
float gauss(Vec3 d, float r) { return std::exp(-math::dot(d, d) / (r * r)); }

struct Style {
    float length;   // head mm
    int segments;
    float spacing;  // root spacing (head mm) at density 1
    float width;    // card width at the root (head mm)
    float lift;     // radians off the skin
    float gravity;  // bend per segment toward -Y
    float moustache, chin, jaw, strap, neck; // region weights
};

Style style_of(mimic::BeardStyle s) {
    using B = mimic::BeardStyle;
    switch (s) {
    case B::Moustache: return {13, 4, 1.5f, 2.2f, 0.30f, 0.06f, 1, 0, 0, 0, 0};
    case B::Goatee: return {18, 5, 1.6f, 2.4f, 0.32f, 0.08f, 1, 1, 0, 0, 0};
    case B::ChinStrap: return {6, 3, 1.6f, 2.0f, 0.30f, 0.02f, 0, 0, 0, 1, 0};
    case B::Short: return {7, 3, 1.7f, 2.2f, 0.32f, 0.02f, 1, 1, 1, 0, 0.3f};
    case B::Full: return {22, 6, 1.8f, 2.6f, 0.36f, 0.06f, 1, 1, 1, 0, 0.7f};
    case B::Long: return {80, 12, 1.9f, 3.0f, 0.40f, 0.12f, 1, 1, 1, 0, 1};
    case B::None: break;
    }
    return {};
}

// Follicle density at a rest skin point (0..1) for the style, in head millimetres from the eyes.
float density_at(const FacePoints& P, const Style& st, const BeardShape& g, Vec3 p, Vec3 n) {
    const float mm = P.mm;
    const Vec3 q = (p - P.eyes) / mm;
    const float ax = std::abs(q.x);
    const float my = (P.mouth_mid.y - P.eyes.y) / mm, ny = (P.nose_tip.y - P.eyes.y) / mm;
    const float ez = (P.ear_z - P.eyes.z) / mm, mh = P.mouth_half / mm;
    // The cheek line (as the skin painter's stubble): rises gently from the moustache to the
    // lower cheek, then to eye level at the sideburn in front of the ear.
    float cheek_line = ax < 22 ? std::lerp(ny - 9, ny - 14, ax / 22) : std::lerp(ny - 14, ny - 2, std::clamp((ax - 22) / 30, 0.0f, 1.0f));
    cheek_line += 10.0f * g.cheeks;
    const float near_ear = smooth(ez + 32, ez + 18, q.z);
    const float top = std::lerp(cheek_line, -4.0f, near_ear);
    const float neck_drop = 25.0f * g.neck + 30.0f * st.neck;
    // The back edge: just in front of the ear at the sideburn, then along the jaw's ramus
    // (no beard behind the jaw angle, under the ear).
    const float back_edge = ez + 2 + 14.0f * smooth(-15, -45, q.y);
    const float area = smooth(top + 3, top - 6, q.y) * smooth(my - 70 - neck_drop, my - 50 - neck_drop, q.y) *
                       smooth(back_edge, back_edge + 7, q.z) * (1.0f - gauss((p - P.nose_tip) / mm * 1.0f, 10.0f));
    // Never on the ear (its lobe and helix sit beside the sideburn).
    const float ear = smooth(P.ear_x / mm - 14, P.ear_x / mm - 6, ax) * smooth(ez + 20, ez + 8, q.z);
    if (area <= 0 || ear >= 1) return 0;
    // Lips are bare (the red of the lip, a little wider than the mouth).
    const float lip = (1.0f - smooth(mh + 1, mh + 4, ax)) * smooth(my - 10, my - 7, q.y) * smooth(my + 8, my + 5, q.y);
    // Named regions.
    const float front = smooth(ez + 38, ez + 50, q.z);
    const float moustache = (1.0f - smooth(mh + 6, mh + 12, ax)) * smooth(my + 3, my + 6, q.y) * front;
    const float chin = (1.0f - smooth(mh + 6, mh + 14, ax)) * smooth(my - 6, my - 9, q.y) * front;
    // Chin strap: the band along the jaw line (the beard's lowest 18 mm, plus the sideburn).
    const float jaw_low = smooth(my - 30, my - 38, q.y) + near_ear * smooth(top - 2, top - 6, q.y);
    const float strap = std::clamp(jaw_low, 0.0f, 1.0f) * (1.0f - smooth(my - 70, my - 80, q.y)) * (n.y < 0.55f ? 1.0f : 0.0f);
    const float rest = std::clamp(1.0f - moustache - chin, 0.0f, 1.0f);
    float w = st.moustache * g.moustache * moustache + st.chin * chin + st.jaw * rest + st.strap * strap;
    if (st.jaw > 0) w = std::max(w, 0.0f);
    // Beard skin faces forward, sideways or down; upward-facing skin here is under the ear lobe.
    const float up = (1.0f - moustache) * smooth(0.35f, 0.6f, n.y);
    return std::clamp(w, 0.0f, 1.5f) * area * (1.0f - lip) * (1.0f - ear) * (1.0f - up);
}

struct Card {
    std::uint32_t tri; // first index of the root triangle in body.indices
    float b1, b2;      // barycentrics of the root (vertex 1 and 2)
    std::vector<Vec3> local, local_n; // ribbon vertices (2 per row) in the triangle frame
    std::vector<float> v;             // atlas v per row
    int variant;
};

struct TriFrame {
    Vec3 o, t, n, b;
};
TriFrame frame(const std::vector<Vec3>& P, const std::vector<Vec3>& N, const std::uint32_t* ix, float b1, float b2) {
    const Vec3 a = P[ix[0]], b = P[ix[1]], c = P[ix[2]];
    TriFrame f;
    f.o = a + (b - a) * b1 + (c - a) * b2;
    f.t = unit_or(b - a, Vec3{1, 0, 0});
    f.n = unit_or(math::cross(b - a, c - a), Vec3{0, 0, 1});
    if (math::dot(f.n, N[ix[0]] + N[ix[1]] + N[ix[2]]) < 0) f.n = f.n * -1.0f;
    f.b = math::cross(f.n, f.t);
    return f;
}
Vec3 to_local(const TriFrame& f, Vec3 w) { return {math::dot(w, f.t), math::dot(w, f.n), math::dot(w, f.b)}; }
Vec3 to_world(const TriFrame& f, Vec3 l) { return f.t * l.x + f.n * l.y + f.b * l.z; }

struct Layout {
    std::vector<Card> cards;
    bool ok{false};
};

Layout layout(const Body& body, mimic::BeardStyle style, const BeardShape& shape, std::uint32_t seed) {
    Layout out;
    FacePoints P;
    if (style == mimic::BeardStyle::None || body.parts.empty() || !mimic_face_points(body, P)) return out;
    const BeardShape g = shape.clamped();
    const Style st = style_of(style);
    const float mm = P.mm;
    const BodyPart& skin = body.parts[0];
    const float my = (P.mouth_mid.y - P.eyes.y) / mm, ez = (P.ear_z - P.eyes.z) / mm;
    const float spacing = st.spacing / std::sqrt(std::max(g.density, 0.05f));
    const float length = st.length * g.length;
    const float curl = std::clamp(0.25f + 0.75f * g.curl, 0.0f, 1.0f); // beard hair is never dead straight
    std::uint32_t rs = 0xBEA5Du + seed * 7919u + std::uint32_t(style) * 104729u;
    for (std::uint32_t t = 0; t + 2 < skin.index_count; t += 3) {
        const std::uint32_t* ix = &body.indices[skin.first_index + t];
        const Vec3 a = body.positions[ix[0]], b = body.positions[ix[1]], c = body.positions[ix[2]];
        const Vec3 ctr = (a + b + c) / 3.0f, q = (ctr - P.eyes) / mm;
        // Cheap reject: the lower face and the throat only.
        if (q.y > 10 || q.y < my - 140 || q.z < ez - 12) continue;
        const Vec3 fn = unit_or(math::cross(b - a, c - a), Vec3{0, 0, 1});
        const Vec3 vn = unit_or(body.normals[ix[0]] + body.normals[ix[1]] + body.normals[ix[2]], fn);
        const float dens = density_at(P, st, g, ctr, vn);
        if (dens <= 0.02f) continue;
        const float area = 0.5f * math::length(math::cross(b - a, c - a)) / (mm * mm);
        const float expect = area * dens / (spacing * spacing);
        int count = int(expect);
        if (frand(rs) < expect - float(count)) ++count;
        for (int k = 0; k < count; ++k) {
            float u = frand(rs), w = frand(rs);
            if (u + w > 1) u = 1 - u, w = 1 - w;
            const Vec3 root = a + (b - a) * u + (c - a) * w;
            // Per-root density (the region edge is soft: thin out toward it, not a hard line).
            if (frand(rs) > density_at(P, st, g, root, vn) / std::max(dens, 1e-3f) * 0.9f + 0.1f) continue;
            const Vec3 rq = (root - P.eyes) / mm;
            const float side = rq.x >= 0 ? 1.0f : -1.0f;
            // Comb: down, a little out from the midline; the moustache sweeps out over the lip
            // corners; under the jaw the hair runs back toward the throat, then down.
            const bool on_lip = rq.y > my + 2 && rq.y < (P.nose_tip.y - P.eyes.y) / mm;
            Vec3 comb = on_lip ? Vec3{0.55f * side, -1, 0.15f} : Vec3{0.18f * side, -1, 0.12f};
            // Under the jaw: toward the throat at the chin, straight down at the jaw angle (combing
            // back there sent strands out behind the ear).
            if (vn.y < -0.45f) comb = Vec3{-0.25f * side, -1, -0.6f * smooth(ez + 40, ez + 80, rq.z)};
            // Facial hair is unruly: each strand's comb is jittered (about +-20 deg), which also
            // breaks up the shader's strand highlight into a sheen instead of one grey band.
            comb = comb + Vec3{(frand(rs) - 0.5f) * 0.7f, (frand(rs) - 0.5f) * 0.3f, (frand(rs) - 0.5f) * 0.7f};
            comb = comb - vn * math::dot(comb, vn);
            comb = unit_or(comb, unit_or(Vec3{0, 0, -1} - vn * vn.z, Vec3{1, 0, 0}));
            // Sideburn and cheek hair lies flatter (it stood out sideways like whiskers).
            const float flat = smooth(ez + 60, ez + 25, rq.z);
            const float lift = (st.lift * (0.7f + 0.6f * frand(rs)) + 0.25f * curl) * (1.0f - 0.6f * flat);
            Vec3 dir = unit_or(comb * std::cos(lift) + vn * std::sin(lift), comb);
            const float len = length * (0.75f + 0.35f * frand(rs)) * (0.6f + 0.4f * std::min(dens, 1.0f)) * mm;
            const int seg = st.segments + (len > 30 * mm ? 2 : 0);
            const float ds = len / float(seg);
            std::vector<Vec3> pts{root - vn * (0.5f * mm), root};
            Vec3 p = root;
            const Vec3 side_ax = unit_or(math::cross(comb, vn), Vec3{1, 0, 0});
            const float ph = 6.2832f * frand(rs), wave = (3.0f + 4.0f * frand(rs)) * mm;
            for (int i = 0; i < seg; ++i) {
                const float along = float(i) / float(seg);
                // Hug the face: bend back toward the skin's tangent plane, then let gravity take
                // over toward the tip (long beards hang off the chin).
                dir = unit_or(dir - vn * (math::dot(dir, vn) * (0.25f + 0.35f * flat) * (1 - along)) + Vec3{0, -1, 0} * (st.gravity * (0.4f + along)), dir);
                Vec3 nxt = p + dir * ds;
                // Never back into the skin plane at the root.
                // Only near the root: further out the strand rightly curves past the root's plane
                // (under the jaw), and pushing it back out along the normal made straight spikes.
                const float h = math::dot(nxt - root, vn);
                if (math::length(nxt - root) < 8.0f * mm && h < 0.6f * mm) nxt = nxt + vn * (0.6f * mm - h);
                if (curl > 0) nxt = nxt + side_ax * (curl * 1.6f * mm * std::sin(ph + 6.2832f * float(i + 1) * ds / wave) * smooth(0.0f, 0.3f, along));
                p = nxt;
                pts.push_back(p);
            }
            // Ribbon (same layout as the scalp cards so hair_card_lods works: 2 vertices per row).
            Card card;
            card.tri = skin.first_index + t;
            card.b1 = u, card.b2 = w;
            card.variant = int(frand(rs) * kStrandVariants) % kStrandVariants;
            const TriFrame F = frame(body.positions, body.normals, ix, u, w);
            const float width = st.width * g.width * (0.7f + 0.5f * frand(rs)) * mm;
            const float vmax = std::clamp(len / (60.0f * mm), 0.3f, 1.0f);
            const int rows = int(pts.size());
            for (int i = 0; i < rows; ++i) {
                const float tt = float(i) / float(rows - 1);
                const Vec3 tng = unit_or(pts[std::size_t(std::min(i + 1, rows - 1))] - pts[std::size_t(std::max(i - 1, 0))], comb);
                const Vec3 bs = unit_or(math::cross(tng, vn), side_ax);
                Vec3 nn = unit_or(math::cross(bs, tng), vn);
                if (math::dot(nn, vn) < 0) nn = nn * -1.0f;
                nn = unit_or(nn * 0.2f + vn * 0.8f, vn); // shade as one mass with the skin
                const float hw = 0.5f * width * (1.0f - 0.55f * tt);
                for (int s = 0; s < 2; ++s) {
                    card.local.push_back(to_local(F, pts[std::size_t(i)] + bs * (s == 0 ? -hw : hw) - F.o));
                    card.local_n.push_back(to_local(F, nn));
                }
                card.v.push_back(tt < 0.6f ? tt * vmax : 0.6f * vmax + (1.0f - 0.6f * vmax) * (tt - 0.6f) / 0.4f);
            }
            out.cards.push_back(std::move(card));
        }
    }
    out.ok = !out.cards.empty();
    return out;
}

// Weights of the root point: the triangle's three vertices blended by barycentrics, top four kept.
void root_weights(const Body& body, const std::uint32_t* ix, float b1, float b2, std::array<std::uint8_t, 4>& j, std::array<float, 4>& w) {
    std::array<float, 256> acc{};
    std::array<std::uint8_t, 12> seen{};
    int ns = 0;
    const float bw[3] = {1 - b1 - b2, b1, b2};
    for (int k = 0; k < 3; ++k)
        for (int s = 0; s < 4; ++s) {
            const std::uint8_t jj = body.skin_joints[ix[k]][std::size_t(s)];
            const float ww = body.skin_weights[ix[k]][std::size_t(s)] * bw[k];
            if (ww <= 0) continue;
            if (acc[jj] == 0.0f) seen[std::size_t(ns++)] = jj;
            acc[jj] += ww;
        }
    // Insertion sort by weight (at most 12 entries; std::sort trips -Warray-bounds here).
    for (int a = 1; a < ns; ++a)
        for (int b = a; b > 0; --b) {
            const std::uint8_t x = seen[std::size_t(b)], y = seen[std::size_t(b - 1)];
            if (acc[x] > acc[y] || (acc[x] == acc[y] && x < y)) std::swap(seen[std::size_t(b)], seen[std::size_t(b - 1)]);
            else break;
        }
    float sum = 0;
    j = {0, 0, 0, 0}, w = {0, 0, 0, 0};
    for (int s = 0; s < std::min(ns, 4); ++s) j[std::size_t(s)] = seen[std::size_t(s)], w[std::size_t(s)] = acc[seen[std::size_t(s)]], sum += w[std::size_t(s)];
    if (sum <= 0) return void(w = {1, 0, 0, 0});
    for (float& x : w) x /= sum;
}

const BodyPart* beard_part(const Body& body) {
    for (const BodyPart& p : body.parts)
        if (p.name == "hair_beard") return &p;
    return nullptr;
}

} // namespace

float mimic_beard_cover(const Body& body, const FacePoints& P, Vec3 p, Vec3 n) {
    if (body.beard_style == 0 || body.beard_style >= mimic::kBeardStyleCount) return 0;
    const Style st = style_of(mimic::BeardStyle(body.beard_style));
    return std::clamp(density_at(P, st, body.beard.clamped(), p, n) * std::min(body.beard.density, 1.0f), 0.0f, 1.0f);
}

void mimic_beard_expressions(const Body& body, std::vector<Expression>& out) {
    const BodyPart* part = beard_part(body);
    if (!part || !part->index_count || body.beard_style == 0) return;
    std::uint32_t v0 = std::numeric_limits<std::uint32_t>::max();
    for (std::uint32_t i = 0; i < part->index_count; ++i) v0 = std::min(v0, body.indices[part->first_index + i]);
    const Layout L = layout(body, mimic::BeardStyle(body.beard_style), body.beard, body.beard_seed);
    if (!L.ok) return;
    std::vector<std::uint32_t> used;
    for (const Card& c : L.cards)
        for (int k = 0; k < 3; ++k) used.push_back(body.indices[c.tri + std::uint32_t(k)]);
    std::sort(used.begin(), used.end());
    used.erase(std::unique(used.begin(), used.end()), used.end());
    std::vector<Vec3> P = body.positions;
    std::vector<char> moved(body.positions.size(), 0);
    for (Expression& x : out) {
        bool any = false;
        for (const std::uint32_t u : used) {
            const auto it = std::lower_bound(x.indices.begin(), x.indices.end(), u);
            if (it != x.indices.end() && *it == u) {
                P[u] = body.positions[u] + x.position_deltas[std::size_t(it - x.indices.begin())];
                moved[u] = 1, any = true;
            }
        }
        if (any) {
            std::uint32_t v = v0;
            for (const Card& c : L.cards) {
                const std::uint32_t* ix = &body.indices[c.tri];
                if (!moved[ix[0]] && !moved[ix[1]] && !moved[ix[2]]) {
                    v += std::uint32_t(c.local.size());
                    continue;
                }
                const TriFrame F = frame(P, body.normals, ix, c.b1, c.b2);
                for (std::size_t i = 0; i < c.local.size(); ++i, ++v) {
                    const Vec3 d = F.o + to_world(F, c.local[i]) - body.positions[v];
                    if (std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z) < 1e-7f) continue;
                    x.indices.push_back(v);
                    x.position_deltas.push_back(d);
                    if (!x.normal_deltas.empty()) x.normal_deltas.push_back(unit_or(to_world(F, c.local_n[i]), body.normals[v]) - body.normals[v]);
                }
            }
        }
        for (const std::uint32_t u : used) P[u] = body.positions[u], moved[u] = 0;
    }
}

} // namespace gamut::anatomy::detail

namespace gamut::anatomy::mimic {
namespace {
constexpr std::array<std::string_view, kBeardStyleCount> kBeardNames{"none", "moustache", "goatee", "chin_strap", "short", "full", "long"};
constexpr std::array<std::string_view, kBeardStyleCount> kBeardLabels{"None", "Moustache", "Goatee", "Chin strap", "Short beard", "Full beard", "Long beard"};
const std::array<BeardControlInfo, 8> kBeardControls{{
    {"length", "Length", 0.3f, 3.0f, 1.0f, &BeardShape::length},
    {"density", "Density", 0.2f, 2.0f, 1.0f, &BeardShape::density},
    {"moustache", "Moustache", 0.0f, 1.5f, 1.0f, &BeardShape::moustache},
    {"cheeks", "Cheek line", -1.0f, 1.0f, 0.0f, &BeardShape::cheeks},
    {"neck", "Neckline", -1.0f, 1.0f, 0.0f, &BeardShape::neck},
    {"curl", "Curl", 0.0f, 1.0f, 0.0f, &BeardShape::curl},
    {"width", "Clump width", 0.5f, 2.0f, 1.0f, &BeardShape::width},
    {"grey", "Grey", 0.0f, 1.0f, 0.0f, &BeardShape::grey},
}};
} // namespace

std::span<const std::string_view> beard_style_names() noexcept { return kBeardNames; }
std::span<const std::string_view> beard_style_labels() noexcept { return kBeardLabels; }
std::span<const BeardControlInfo> beard_controls() noexcept { return kBeardControls; }
int beard_control_index(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kBeardControls.size(); ++i)
        if (kBeardControls[i].name == name) return int(i);
    return -1;
}

bool add_beard(Body& body, const BeardOptions& options) {
    if (body.model != Model::Mimic || options.style == BeardStyle::None || body.parts.empty()) return false;
    if (detail::beard_part(body)) return false;
    const BeardShape g = options.shape.clamped();
    const detail::Layout L = detail::layout(body, options.style, g, options.seed);
    if (!L.ok) return false;
    BodyPart part;
    part.name = "hair_beard";
    part.first_index = std::uint32_t(body.indices.size());
    part.base_color = {1, 1, 1, 1}; // colour is in the atlas
    part.roughness = 0.78f; // coarse beard hair; glossier reads grey under the anisotropic lobe
    part.double_sided = true;
    part.alpha_cutoff = 0.35f;
    for (const detail::Card& c : L.cards) {
        const std::uint32_t* ix = &body.indices[c.tri];
        const detail::TriFrame F = detail::frame(body.positions, body.normals, ix, c.b1, c.b2);
        std::array<std::uint8_t, 4> j{};
        std::array<float, 4> w{};
        detail::root_weights(body, ix, c.b1, c.b2, j, w);
        const auto first = std::uint32_t(body.positions.size());
        const float u0 = (float(c.variant) + 0.04f) / float(detail::kStrandVariants), u1 = (float(c.variant) + 0.96f) / float(detail::kStrandVariants);
        for (std::size_t i = 0; i < c.local.size(); ++i) {
            body.positions.push_back(F.o + detail::to_world(F, c.local[i]));
            body.normals.push_back(detail::unit_or(detail::to_world(F, c.local_n[i]), F.n));
            body.uvs.push_back({i % 2 == 0 ? u0 : u1, c.v[i / 2]});
            body.skin_joints.push_back(j);
            body.skin_weights.push_back(w);
        }
        const auto rows = std::uint32_t(c.local.size() / 2);
        for (std::uint32_t i = 0; i + 1 < rows; ++i) {
            const std::uint32_t a = first + 2 * i, b = a + 1, c2 = a + 2, d = a + 3;
            body.indices.insert(body.indices.end(), {a, b, c2, b, d, c2});
        }
    }
    part.index_count = std::uint32_t(body.indices.size()) - part.first_index;
    const std::uint32_t ts = std::clamp<std::uint32_t>(options.texture_size, 256, 4096);
    detail::StrandLook sl;
    sl.color = math::Vec3{options.color[0], options.color[1], options.color[2]};
    sl.grey = g.grey, sl.wave = 0.6f * g.curl, sl.frizz = 0.3f + 0.4f * g.curl, sl.roots = 0.2f;
    body.textures.push_back({"BeardCards", ts, ts, detail::mimic_strand_atlas(ts, options.seed + 17u, sl)});
    part.base_color_texture = int(body.textures.size() - 1);
    body.parts.push_back(std::move(part));
    body.beard = g;
    body.beard_style = std::uint8_t(options.style);
    body.beard_seed = options.seed;
    return true;
}

} // namespace gamut::anatomy::mimic

namespace gamut::anatomy {
BeardShape BeardShape::clamped() const noexcept {
    BeardShape r = *this;
    for (const mimic::BeardControlInfo& c : mimic::beard_controls()) {
        float& v = r.*c.field;
        v = std::isfinite(v) ? std::clamp(v, c.min, c.max) : c.neutral;
    }
    return r;
}
} // namespace gamut::anatomy
