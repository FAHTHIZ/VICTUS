// SPDX-License-Identifier: Apache-2.0
// MIMIC relics (ADR-0674): Nova's recipe parses, her outfit is skinned shells off the skin, and
// her display pose puts a hand at the side of her head.
#include "gamut/anatomy/mimic.hpp"
#include <doctest.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>

using namespace gamut;
using namespace gamut::anatomy;

namespace {
const BodyPart* part(const Body& b, std::string_view n) {
    for (const BodyPart& p : b.parts)
        if (p.name == n) return &p;
    return nullptr;
}
int joint_id(const Body& b, std::string_view n) {
    for (std::size_t i = 0; i < b.joints.size(); ++i)
        if (b.joints[i].name == n) return int(i);
    return -1;
}
} // namespace

TEST_CASE("mimic relics: Nova's recipe is a complete design and look") {
    REQUIRE(!mimic::relics().empty());
    CHECK(mimic::relics()[0].id == "nova");
    const std::string_view text = mimic::relic_recipe("nova");
    REQUIRE(!text.empty());
    CHECK(mimic::is_mimic_text(text));
    const mimic::TextResult d = mimic::parse_text(text);
    CHECK(d.warnings.empty());
    const mimic::LookResult l = mimic::parse_look(text);
    CHECK(l.warnings.empty());
    CHECK(l.look.hair_style != mimic::HairStyle::None);
    CHECK(l.look.accessories.glasses);
    CHECK(l.look.accessories.choker);
    CHECK(mimic::relic_recipe("nobody").empty());
    CHECK(!mimic::make_relic("nobody", 0));
}

TEST_CASE("mimic relics: Nova's outfit is skinned shells outside her skin") {
    const std::optional<Body> nova = mimic::make_relic("nova", 0);
    REQUIRE(nova);
    const Body& b = *nova;
    for (const char* n : {"relic_jacket", "relic_lapels", "relic_top", "relic_top_straps", "relic_pants", "relic_belt", "relic_gloves", "relic_jacket_patch",
                          "relic_jacket_strap", "relic_buckle_belt"}) {
        INFO(n);
        const BodyPart* p = part(b, n);
        REQUIRE(p);
        CHECK(p->index_count > 30);
    }
    CHECK(part(b, "relic_jacket")->index_count / 3 > 5000);
    CHECK(part(b, "relic_lapels")->index_count / 3 > 300); // notched lapels lie over the open front (ADR-0675)
    // Every outfit vertex is weighted like a body vertex (weights sum to 1, valid joints).
    const BodyPart& skin = b.parts[0];
    std::vector<char> is_skin(b.positions.size(), 0);
    for (std::uint32_t i = 0; i < skin.index_count; ++i) is_skin[b.indices[skin.first_index + i]] = 1;
    std::size_t checked = 0;
    for (const BodyPart& p : b.parts) {
        if (!p.name.starts_with("relic_")) continue;
        for (std::uint32_t i = 0; i < p.index_count; i += 5) {
            const std::uint32_t v = b.indices[p.first_index + i];
            float s = 0;
            for (int k = 0; k < 4; ++k) {
                s += b.skin_weights[v][std::size_t(k)];
                CHECK(b.skin_joints[v][std::size_t(k)] < b.joints.size());
            }
            CHECK(std::abs(s - 1.0f) < 1e-3f);
            CHECK(std::isfinite(b.positions[v].x));
            ++checked;
        }
    }
    CHECK(checked > 5000);
    // The garments sit off the skin: the jacket and pants shells are at least ~2 mm above the
    // nearest skin vertex for almost all of their vertices (hem walls reach back towards it).
    std::unordered_map<std::int64_t, std::vector<std::uint32_t>> grid;
    const float cell = 0.01f;
    const auto key = [&](int x, int y, int z) { return (std::int64_t(x) * 73856093) ^ (std::int64_t(y) * 19349663) ^ (std::int64_t(z) * 83492791); };
    for (std::size_t v = 0; v < b.positions.size(); ++v)
        if (is_skin[v])
            grid[key(int(std::floor(b.positions[v].x / cell)), int(std::floor(b.positions[v].y / cell)), int(std::floor(b.positions[v].z / cell)))]
                .push_back(std::uint32_t(v));
    for (const char* n : {"relic_jacket", "relic_pants", "relic_top"}) {
        const BodyPart& p = *part(b, n);
        std::size_t close = 0, total = 0;
        for (std::uint32_t i = 0; i < p.index_count; i += 7) {
            const math::Vec3 q = b.positions[b.indices[p.first_index + i]];
            float best = 1e9f;
            const int cx = int(std::floor(q.x / cell)), cy = int(std::floor(q.y / cell)), cz = int(std::floor(q.z / cell));
            for (int dx = -1; dx <= 1; ++dx)
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dz = -1; dz <= 1; ++dz)
                        if (const auto it = grid.find(key(cx + dx, cy + dy, cz + dz)); it != grid.end())
                            for (const std::uint32_t s : it->second) best = std::min(best, math::length(b.positions[s] - q));
            close += best < 0.0012f;
            ++total;
        }
        INFO(n << " " << close << " of " << total);
        CHECK(double(close) < 0.08 * double(total));
    }
    // Garment shells are open surfaces by design (cut along hems), so the only finding validate()
    // may add over the un-dressed look is boundary edges; nothing becomes non-manifold.
    const std::string_view text = mimic::relic_recipe("nova");
    const auto bare = mimic::generate(mimic::parse_text(text).design, mimic::parse_look(text).look, false);
    auto findings = validate(b);
    std::erase_if(findings, [](const std::string& f) { return f.find("boundary edges") != std::string::npos; });
    CHECK(findings == validate(bare));
}

TEST_CASE("mimic relics: Nova's display pose raises her right hand beside her head") {
    const std::optional<Body> nova = mimic::make_relic("nova", 0);
    REQUIRE(nova);
    const std::optional<Pose> P = mimic::relic_pose(*nova, "nova");
    REQUIRE(P);
    CHECK(P->rotation.size() == nova->joints.size());
    const int hand = joint_id(*nova, "Hand.R"), head = joint_id(*nova, "Head"), shoulder = joint_id(*nova, "UpperArm.R");
    REQUIRE(hand >= 0);
    const math::Vec3 h = P->world_position[std::size_t(hand)], hd = P->world_position[std::size_t(head)];
    CHECK(h.y > P->world_position[std::size_t(shoulder)].y); // raised above the shoulder
    CHECK(math::length(h - hd) < 0.2f);                       // at the side of the head
    CHECK(h.x < hd.x);                                         // on her right
    std::vector<math::Vec3> pos, nrm;
    skin(*nova, *P, pos, nrm);
    for (std::size_t i = 0; i < pos.size(); i += 97) CHECK(std::isfinite(pos[i].y));
    CHECK(!mimic::relic_pose(*nova, "nobody"));
}
