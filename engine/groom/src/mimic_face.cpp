// SPDX-License-Identifier: Apache-2.0
// MIMIC face hair to strand layers (ADR-1128): brow hairs, lashes and beard cards.
#include "gamut/groom/curves.hpp"
#include "gamut/groom/mimic.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <string>

namespace gamut::groom {

using math::Vec3;

namespace {

std::uint32_t find(std::vector<std::uint32_t>& up, std::uint32_t a) {
    while (up[a] != a) a = up[a] = up[up[a]];
    return a;
}

const anatomy::BodyPart* part_named(const anatomy::Body& body, std::string_view name) {
    for (const anatomy::BodyPart& p : body.parts)
        if (p.name == name && p.index_count >= 3) return &p;
    return nullptr;
}

std::uint64_t mix(std::uint64_t& state) {
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// Skin triangles whose vertices all lie within `reach` of the roots' bounding box.
Result<SurfaceSelection> skin_around(const anatomy::Body& body, const CardCurves& cards, float reach) {
    Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    for (std::size_t c = 0; c < cards.cards(); ++c) {
        const Vec3 r = cards.points[cards.first[c]];
        lo = {std::min(lo.x, r.x), std::min(lo.y, r.y), std::min(lo.z, r.z)};
        hi = {std::max(hi.x, r.x), std::max(hi.y, r.y), std::max(hi.z, r.z)};
    }
    std::vector<float> w(body.positions.size(), 0.0f);
    for (std::size_t v = 0; v < w.size(); ++v) {
        const Vec3 p = body.positions[v];
        w[v] = p.x >= lo.x - reach && p.x <= hi.x + reach && p.y >= lo.y - reach && p.y <= hi.y + reach && p.z >= lo.z - reach &&
                       p.z <= hi.z + reach
                   ? 1.0f
                   : 0.0f;
    }
    const anatomy::BodyPart* skin = part_named(body, "skin");
    const std::span<const std::uint32_t> idx = skin ? std::span<const std::uint32_t>(body.indices.data() + skin->first_index, skin->index_count)
                                                    : std::span<const std::uint32_t>(body.indices);
    return select_surface(body.positions, body.normals, idx, w, 0.5f);
}

double area_m2(const Surface& s) {
    double a = 0;
    for (std::size_t i = 0; i + 2 < s.indices.size(); i += 3) {
        const Vec3 p = s.positions[s.indices[i]];
        a += 0.5 * double(math::length(math::cross(s.positions[s.indices[i + 1]] - p, s.positions[s.indices[i + 2]] - p)));
    }
    return a;
}

} // namespace

CardCurves card_curves(const anatomy::Body& body, std::string_view name) {
    CardCurves out;
    const anatomy::BodyPart* part = part_named(body, name);
    if (!part || std::size_t(part->first_index) + part->index_count > body.indices.size()) return out;
    const std::span<const std::uint32_t> idx(body.indices.data() + part->first_index, part->index_count);
    std::uint32_t v0 = std::numeric_limits<std::uint32_t>::max(), v1 = 0;
    for (const std::uint32_t v : idx) v0 = std::min(v0, v), v1 = std::max(v1, v);
    if (v1 >= body.positions.size()) return out;
    // Cards: connected components of the part's triangles (each card is one vertex range).
    std::vector<std::uint32_t> up(v1 - v0 + 1);
    std::iota(up.begin(), up.end(), 0u);
    for (std::size_t t = 0; t + 2 < idx.size(); t += 3)
        for (std::size_t k = 1; k < 3; ++k) {
            const std::uint32_t a = find(up, idx[t] - v0), b = find(up, idx[t + k] - v0);
            if (a != b) up[std::max(a, b)] = std::min(a, b);
        }
    std::vector<bool> used(up.size(), false);
    for (const std::uint32_t v : idx) used[v - v0] = true;
    std::vector<std::uint32_t> verts;
    const auto flush = [&]() {
        if (verts.size() >= 4 && verts.size() % 2 == 0) {
            for (std::size_t r = 0; r + 1 < verts.size(); r += 2)
                out.points.push_back((body.positions[verts[r]] + body.positions[verts[r + 1]]) * 0.5f);
            out.first.push_back(static_cast<std::uint32_t>(out.points.size()));
            out.width.push_back(math::length(body.positions[verts[1]] - body.positions[verts[0]]));
        }
        verts.clear();
    };
    std::uint32_t current = ~0u;
    for (std::uint32_t i = 0; i < up.size(); ++i) {
        if (!used[i]) continue;
        const std::uint32_t root = find(up, i);
        if (root != current) flush(), current = root;
        verts.push_back(v0 + i);
    }
    flush();
    return out;
}

Result<MimicFaceGroom> mimic_face_groom(const anatomy::Body& body, const MimicFaceGroomOptions& o) {
    MimicFaceGroom out;
    out.groom.name = "mimic_face_hair";
    struct Want {
        bool on;
        const char* part;
        Region region;
        const char* name;
    };
    const Want wants[] = {{o.brows, "eye_brows", Region::Eyebrows, "brows"},
                          {o.lashes, "eye_lashes", Region::Eyelashes, "lashes"},
                          {o.beard, "hair_beard", Region::Beard, "beard"}};
    std::uint32_t seed = o.seed;
    for (const Want& w : wants) {
        if (!w.on) continue;
        const CardCurves cards = card_curves(body, w.part);
        if (cards.cards() == 0) continue;
        auto sel = skin_around(body, cards, 0.008f);
        if (!sel) continue;
        const anatomy::BodyPart* part = part_named(body, w.part);
        const bool single = w.region != Region::Beard; // one hair per card
        Style st = region_style(w.region);
        std::uint32_t rows = 0;
        for (std::size_t c = 0; c < cards.cards(); ++c) rows = std::max(rows, cards.first[c + 1] - cards.first[c]);
        st.segments = std::clamp(std::max(rows - 1, o.min_segments), 1u, kMaxGuideSegments);
        st.length_variation = 0;
        st.lift = 0, st.droop = 0; // the cards carry the authored shape
        const Vec3 c{part->base_color[0], part->base_color[1], part->base_color[2]};
        st.root_color = c, st.tip_color = c * 1.15f;
        double total_mm = 0;
        for (const float wd : cards.width) total_mm += double(wd) * 1000.0;
        std::uint32_t strands = single ? static_cast<std::uint32_t>(cards.cards())
                                       : static_cast<std::uint32_t>(std::clamp(total_mm * double(std::max(o.beard_strands_per_mm, 0.1f)), 1.0,
                                                                               double(std::max(o.max_beard_strands, 1u))));
        st.max_strands = strands;
        st.density = static_cast<float>(double(strands) / std::max(area_m2(sel.value().surface) * 1e4, 1e-4)) * 4.0f;
        if (single) {
            st.clump = 0, st.sub_clump = 0, st.frizz = 0.0f;
        } else {
            st.clump = 0.25f + 0.15f * std::clamp(body.beard.curl, 0.0f, 1.0f);
            st.sub_clump = 0.3f + 0.4f * std::clamp(body.beard.curl, 0.0f, 1.0f);
            st.sub_clump_size = 0.0008f;
            st.frizz = 0.03f + 0.05f * std::clamp(body.beard.curl, 0.0f, 1.0f);
            st.color_variation = 0.1f + 0.3f * std::clamp(body.beard.grey, 0.0f, 1.0f);
        }
        std::vector<float> widths = cards.width;
        if (single) std::fill(widths.begin(), widths.end(), 1.0f); // dealt evenly; the offsets are replaced below
        auto layer = layer_from_curves(sel.value().surface, CurveSet{cards.points, cards.first, {}, widths}, st, seed++, w.name);
        if (!layer) continue;
        Layer l = std::move(layer).value();
        l.region = w.region;
        if (single) {
            // Exactly one strand on each authored hair.
            std::uint64_t state = (std::uint64_t(l.seed) << 24) ^ 0xFACEull;
            l.strands.assign(l.guides.size(), Strand{});
            for (std::uint32_t g = 0; g < l.guides.size(); ++g) {
                Strand& s = l.strands[g];
                s.guides = {g, g, g};
                s.weights = {1.0f, 0.0f, 0.0f};
                s.clump = g;
                s.width = 0.85f + 0.3f * float(mix(state) >> 40) / 16777216.0f;
                s.phase = 6.2831853f * float(mix(state) >> 40) / 16777216.0f;
                s.seed = static_cast<std::uint32_t>(mix(state));
                s.color = Vec3{1, 1, 1} * (0.92f + 0.16f * float(mix(state) >> 40) / 16777216.0f);
            }
            l.style.max_strands = static_cast<std::uint32_t>(l.strands.size());
        }
        out.layers.push_back(MimicFaceLayer{w.region, cards.cards(), std::move(sel).value()});
        out.groom.layers.push_back(std::move(l));
    }
    if (out.groom.layers.empty())
        return make_error(ErrorCode::InvalidArgument, "mimic_face_groom: the body has no MIMIC brows, lashes or beard");
    return out;
}

} // namespace gamut::groom
