// SPDX-License-Identifier: Apache-2.0
// MIMIC wardrobe (ADR-0770): garments cut from the body's own surface.
#include "gamut/anatomy/mimic.hpp"
#include <doctest.h>
#include <string>
#include <vector>

using namespace gamut;
using namespace gamut::anatomy;

namespace {
const BodyPart* part(const Body& b, std::string_view n) {
    for (const BodyPart& p : b.parts)
        if (p.name == n) return &p;
    return nullptr;
}
} // namespace

TEST_CASE("MIMIC wardrobe: an outfit adds one shell per garment outside the skin and hides the covered skin (ADR-0770)") {
    Body b = mimic::generate();
    mimic::Outfit o = mimic::outfit_preset("casual");
    o.texture_size = 0;
    REQUIRE(o.items.size() == 5);
    mimic::DressStats st;
    REQUIRE(mimic::dress(b, o, &st));
    CHECK(st.garments == 5);
    for (const char* n : {"cloth_t_shirt", "cloth_jeans", "cloth_socks", "cloth_sneakers", "cloth_briefs"}) {
        const BodyPart* p = part(b, n);
        REQUIRE_MESSAGE(p != nullptr, n);
        CHECK(p->open);
        CHECK(p->index_count > 300);
    }
    const BodyPart* hidden = part(b, "skin_hidden");
    REQUIRE(hidden != nullptr);
    CHECK(hidden->hidden);
    CHECK(st.hidden_skin > 1000);
    // Shell vertices end inside the skin only in deep folds (armpit, crotch).
    CHECK(st.checked > 10000);
    CHECK(double(st.inside) < 0.01 * double(st.checked));
    CHECK(anatomy::validate(b).empty());
    CHECK_FALSE(mimic::dress(b, o)); // already dressed
}

TEST_CASE("MIMIC wardrobe: wear lines round-trip through the look text and dress the generated body (ADR-0770)") {
    mimic::Look l;
    std::vector<std::string_view> f{"t_shirt", "color", "0.5", "0.1", "0.1", "fabric", "rib", "fit", "1.5", "length", "0.8"};
    CHECK(mimic::parse_outfit_line(l.outfit, "wear", f).empty());
    CHECK_FALSE(mimic::parse_outfit_line(l.outfit, "wear", std::vector<std::string_view>{"cape"}).empty());
    CHECK(l.outfit.items.size() == 1);
    l.outfit.texture_size = 0;
    const std::string text = mimic::write_look(l);
    CHECK(text.find("wear t_shirt color 0.5 ") != std::string::npos);
    CHECK(text.find(" fabric rib fit 1.5 length ") != std::string::npos);
    const mimic::LookResult r = mimic::parse_look(text);
    CHECK(r.warnings.empty());
    CHECK(r.look.outfit == l.outfit);
    const Body b = mimic::generate(mimic::Design{}, r.look, false);
    CHECK(part(b, "cloth_t_shirt") != nullptr);
}
