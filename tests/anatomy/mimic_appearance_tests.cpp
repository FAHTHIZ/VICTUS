// MIMIC appearance in the Creator (M8): look / hair lines in .gbody, dressed bodies, preview colours.
#include "gamut/anatomy/mimic.hpp"
#include <doctest.h>
#include <algorithm>
#include <cmath>
#include <string>

using namespace gamut::anatomy;

namespace {
const BodyPart* part(const Body& b, std::string_view n) {
    for (const BodyPart& p : b.parts)
        if (p.name == n) return &p;
    return nullptr;
}
} // namespace

TEST_CASE("MIMIC look: .gbody look and hair lines round-trip next to the design") {
    CHECK(mimic::write_look({}).empty());
    mimic::Look l;
    l.skin.tone = 0.72f;
    l.skin.warmth = 0.31f;
    l.skin.freckles = 0.4f;
    l.skin.stubble = 0.6f;
    l.skin.seed = 77;
    l.skin.iris_color = {0.1f, 0.2f, 0.3f};
    l.skin.hair_color = {0.3f, 0.2f, 0.1f};
    l.flat_color = {0.5f, 0.4f, 0.3f};
    l.texture_size = 1024;
    l.hair_style = mimic::HairStyle::Bob;
    l.hair_length = 1.3f;
    l.hair_density = 0.8f;
    l.hair_seed = 9;
    mimic::Design d = mimic::random(5, 1.0f);
    const std::string text = mimic::write_text(d) + mimic::write_look(l);
    const auto back = mimic::parse_look(text);
    CHECK(back.any);
    CHECK(back.warnings.empty());
    CHECK(back.look == l);
    // The design parser skips the look lines without complaint.
    const auto design = mimic::parse_text(text);
    CHECK(design.warnings.empty());
    CHECK(design.design == d);
    CHECK_FALSE(mimic::parse_look(mimic::write_text(d)).any);

    const auto bad = mimic::parse_look("look.tone 3\nlook.textures 300\nhair.style afro\nlook.iris 1 2\nlook.glow 1\n");
    CHECK(bad.warnings.size() == 5);
    CHECK(bad.look.skin.tone == 1.0f); // clamped
    CHECK(bad.look.texture_size == 0); // rejected
    CHECK(bad.look.hair_style == mimic::HairStyle::None);
    CHECK(bad.warnings[0].find("line 1") != std::string::npos);
}

TEST_CASE("MIMIC look: dressed bodies and preview colours") {
    mimic::Look l;
    l.flat_color = {0.5f, 0.3f, 0.2f};
    l.skin.hair_color = {0.4f, 0.1f, 0.05f};
    l.hair_style = mimic::HairStyle::Crop;
    const Body b = mimic::generate(mimic::Design{}, l);
    REQUIRE(part(b, "skin"));
    REQUIRE(part(b, "hair_scalp"));
    CHECK(part(b, "skin")->base_color[0] == 0.5f);
    CHECK(part(b, "eye_brows")->base_color[0] == doctest::Approx(0.4f));
    CHECK(b.textures.size() == 1); // the strand atlas only
    CHECK(validate(b).empty());

    const auto colors = mimic::preview_colors(b);
    REQUIRE(colors.size() == b.positions.size());
    const BodyPart& skin = *part(b, "skin");
    const std::uint32_t sv = b.indices[skin.first_index];
    CHECK(colors[sv][0] == doctest::Approx(0.5f));
    CHECK(colors[sv][2] == doctest::Approx(0.2f));
    const auto all = mimic::preview_indices(b);
    const auto no_hair = mimic::preview_indices(b, false);
    const BodyPart& cornea = *part(b, "eye_cornea");
    CHECK(all.size() % 3 == 0);
    CHECK(all.size() < b.indices.size());                                     // blended parts left out
    CHECK(all.size() - no_hair.size() == part(b, "hair_scalp")->index_count); // masked hair optional
    CHECK(std::find(all.begin(), all.end(), b.indices[cornea.first_index]) == all.end());

    // Textured: maps bound, preview colours follow the skin map (darker for a deeper tone).
    l.texture_size = 256;
    l.hair_style = mimic::HairStyle::None;
    l.skin.tone = 0.1f;
    const Body light = mimic::generate(mimic::Design{}, l);
    l.skin.tone = 0.9f;
    const Body deep = mimic::generate(mimic::Design{}, l);
    REQUIRE(part(light, "skin")->base_color_texture >= 0);
    const auto lc = mimic::preview_colors(light), dc = mimic::preview_colors(deep);
    double lsum = 0, dsum = 0;
    const BodyPart& ls = *part(light, "skin");
    for (std::uint32_t i = ls.first_index; i < ls.first_index + ls.index_count; i += 30) {
        const std::uint32_t v = light.indices[i];
        lsum += lc[v][0] + lc[v][1] + lc[v][2];
        dsum += dc[v][0] + dc[v][1] + dc[v][2];
    }
    MESSAGE("mean skin preview: light " << lsum << ", deep " << dsum);
    CHECK(dsum < 0.5 * lsum);
    // Without textures the bake is skipped whatever the look says.
    const Body quick = mimic::generate(mimic::Design{}, l, false);
    CHECK(part(quick, "skin")->base_color_texture < 0);
}
