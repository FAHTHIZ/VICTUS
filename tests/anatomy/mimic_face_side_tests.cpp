// MIMIC per-side face shapes (ADR-0723): Params::face_side, like girth_side for the face.
#include "gamut/anatomy/anatomy.hpp"
#include "gamut/anatomy/mimic.hpp"
#include <doctest.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

using namespace gamut;
using namespace gamut::anatomy;
using math::Vec3;

namespace {
Vec3 at(const Body& b, std::string_view name) {
    for (const auto& j : b.joints)
        if (j.name == name) return j.world_position;
    FAIL("missing joint");
    return {};
}
std::size_t shape(std::string_view name) {
    const int i = mimic::face_shape_index(name);
    REQUIRE(i >= 0);
    return std::size_t(i);
}
// Largest outward (left, +x) and inward (right, also +x) move of a nose-height vertex against `base`.
std::pair<float, float> nose_moves(const Body& base, const Body& b) {
    const Vec3 e = at(base, "Eye.L"), r = at(base, "Eye.R");
    const float cx = 0.5f * (e.x + r.x), ey = 0.5f * (e.y + r.y);
    float out_l = 0, in_r = 0;
    for (std::size_t v = 0; v < base.positions.size(); ++v) {
        const Vec3 q = base.positions[v];
        if (q.y < ey - 0.065f || q.y > ey - 0.020f || std::fabs(q.x - cx) > 0.030f || q.z < e.z) continue;
        const float dx = b.positions[v].x - q.x;
        if (q.x > cx) out_l = std::max(out_l, dx);
        else in_r = std::max(in_r, dx);
    }
    return {out_l, in_r};
}
} // namespace

TEST_CASE("MIMIC face_side: zero is symmetric; a side value shapes each half (ADR-0723)") {
    const Body base = mimic::generate();
    mimic::Params zero;
    zero.face_side.fill(0.0f);
    CHECK(mimic::generate(zero).positions == base.positions);

    // The eyes: face_side.eye_height 0.5 raises the left eye and lowers the right one.
    mimic::Params eh;
    eh.face_side[shape("eye_height")] = 0.5f;
    const Body b = mimic::generate(eh);
    const float dy = (at(b, "Eye.L").y - at(b, "Eye.R").y) * 1000.0f;
    MESSAGE("eye height difference ", dy, " mm");
    CHECK(dy > 1.5f);
    CHECK(dy < 5.0f);
    CHECK(validate(b).empty());

    // The nose: the left nostril widens, the right one narrows.
    mimic::Params nw;
    nw.face_side[shape("nose_width")] = 0.5f;
    const auto [out_l, in_r] = nose_moves(base, mimic::generate(nw));
    MESSAGE("nose: left side out ", 1000 * out_l, " mm, right side in ", 1000 * in_r, " mm");
    CHECK(out_l > 0.0005f);
    CHECK(in_r > 0.0005f);

    // Clamped to 0.5; the negative value mirrors the positive one.
    mimic::Params big = eh;
    big.face_side[shape("eye_height")] = 5.0f;
    CHECK(mimic::generate(big).positions == b.positions);
    mimic::Params neg;
    neg.face_side[shape("eye_height")] = -0.5f;
    const Body m = mimic::generate(neg);
    CHECK((at(m, "Eye.R").y - at(m, "Eye.L").y) * 1000.0f == doctest::Approx(dy).epsilon(0.05));
}

TEST_CASE("MIMIC face_side: round-trips through .gbody text and adds to natural asymmetry") {
    mimic::Design d;
    d.raw.face_side[shape("mouth_width")] = -0.25f;
    d.raw.face_side[shape("cheekbones")] = 0.125f;
    const std::string text = mimic::write_text(d);
    CHECK(text.find("face_side.mouth_width -0.25") != std::string::npos);
    const mimic::TextResult r = mimic::parse_text(text);
    CHECK(r.warnings.empty());
    CHECK(r.design.raw.face_side == d.raw.face_side);
    CHECK(mimic::write_text(mimic::Design{}).find("face_side") == std::string::npos);
    // With natural asymmetry on, face_side still moves the face.
    mimic::Params a;
    a.asymmetry = 1.0f;
    mimic::Params s = a;
    s.face_side[shape("eye_height")] = 0.3f;
    CHECK(!(mimic::generate(a).positions == mimic::generate(s).positions));
}
