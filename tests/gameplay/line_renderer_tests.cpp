// SPDX-License-Identifier: Apache-2.0
// Line renderer ribbons (ADR-0421): points, space, loop, width and colour along the length.
#include "victus/gameplay/gameplay.hpp"
#include "victus/scene/reflect.hpp"

#include <doctest.h>

#include <cfloat>
#include <cmath>

using namespace victus;
using namespace victus::gameplay;

namespace {
math::Aabb empty_box() { return {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}}; }
} // namespace

TEST_CASE("line renderer: points follow the entity, width and colour run along the length") {
    LineRendererComponent l;
    l.points = {{0, 0, 0}, {1, 0, 0}, {4, 0, 0}}; // uneven spacing: t is by length (0, 0.25, 1)
    l.width_start = 0.2f;
    l.width_end = 1.0f;
    l.color_start = {1, 0, 0, 1};
    l.color_end = {0, 0, 1, 0.5f};
    l.intensity = 2.0f;
    const math::Mat4 m = math::Mat4::translation({10, 5, 0});
    std::vector<LinePoint> out;
    math::Aabb box = empty_box();
    REQUIRE(line_points(l, m, out, box) == 3);
    CHECK(out[0].position.x == doctest::Approx(10));
    CHECK(out[2].position.x == doctest::Approx(14));
    CHECK(out[2].position.y == doctest::Approx(5));
    CHECK(out[1].v == doctest::Approx(0.25f));
    CHECK(out[1].width == doctest::Approx(0.4f));
    CHECK(out[0].color.r == doctest::Approx(2.0f)); // intensity scales rgb, not alpha
    CHECK(out[2].color.b == doctest::Approx(2.0f));
    CHECK(out[2].color.a == doctest::Approx(0.5f));
    // Bounds include the half width at each point.
    CHECK(box.min.x == doctest::Approx(9.9f));
    CHECK(box.max.x == doctest::Approx(14.5f));
    CHECK(box.max.y == doctest::Approx(5.5f));
    CHECK(line_length(l, m) == doctest::Approx(4));

    // World space ignores the transform.
    l.world_space = true;
    out.clear();
    box = empty_box();
    REQUIRE(line_points(l, m, out, box) == 3);
    CHECK(out[2].position.x == doctest::Approx(4));
}

TEST_CASE("line renderer: loop closes the line; degenerate and invisible lines draw nothing") {
    LineRendererComponent l;
    l.points = {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}};
    l.loop = true;
    std::vector<LinePoint> out;
    math::Aabb box = empty_box();
    REQUIRE(line_points(l, math::Mat4{}, out, box) == 5);
    CHECK(out.back().position.x == doctest::Approx(0));
    CHECK(out.back().position.z == doctest::Approx(0));
    CHECK(out.back().v == doctest::Approx(1));
    CHECK(line_length(l, math::Mat4{}) == doctest::Approx(4));

    // Loop needs three points; two stay an open segment.
    l.points = {{0, 0, 0}, {1, 0, 0}};
    out.clear();
    CHECK(line_points(l, math::Mat4{}, out, box) == 2);

    // Non-finite points are skipped; fewer than two left draws nothing.
    l.points = {{0, 0, 0}, {NAN, 0, 0}};
    out.clear();
    CHECK(line_points(l, math::Mat4{}, out, box) == 0);
    CHECK(out.empty());

    l.points = {{0, 0, 0}, {1, 0, 0}};
    l.enabled = false;
    CHECK(line_points(l, math::Mat4{}, out, box) == 0);
    l.enabled = true;
    l.width_start = l.width_end = 0;
    CHECK(line_points(l, math::Mat4{}, out, box) == 0);
    l.width_start = 0.1f;
    l.color_start.a = l.color_end.a = 0;
    CHECK(line_points(l, math::Mat4{}, out, box) == 0);

    // Coincident points: t falls back to the index so the ends still differ.
    l.color_start.a = l.color_end.a = 1;
    l.width_end = 0.3f;
    l.points = {{2, 2, 2}, {2, 2, 2}};
    out.clear();
    REQUIRE(line_points(l, math::Mat4{}, out, box) == 2);
    CHECK(out[1].width == doctest::Approx(0.3f));
}

TEST_CASE("line renderer: points round-trip through the scene file reflection") {
    register_components();
    const scene::ComponentSerializer* lr = scene::SerializerRegistry::instance().by_name("LineRenderer");
    REQUIRE(lr);
    LineRendererComponent a;
    a.points = {{1, 2, 3}, {4, 5, 6}, {-1, 0, 0.5f}};
    a.loop = true;
    const json::Value v = lr->save(&a);
    REQUIRE(v["points"].is_array());
    CHECK(v["points"].size() == 3);
    LineRendererComponent b;
    REQUIRE(lr->load(&b, v).ok());
    REQUIRE(b.points.size() == 3);
    CHECK(b.points[2].z == doctest::Approx(0.5f));
    CHECK(b.loop);
    // A malformed list is rejected with a message.
    json::Value bad = v;
    json::Value pts = json::Value::array();
    pts.push(json::Value("nope"));
    bad.set("points", pts);
    CHECK_FALSE(lr->load(&b, bad).ok());
}

TEST_CASE("text render: fields round-trip through the scene file reflection (ADR-0424)") {
    register_components();
    const scene::ComponentSerializer* tr = scene::SerializerRegistry::instance().by_name("TextRender");
    REQUIRE(tr);
    TextRenderComponent a;
    a.text = "Exit \xE2\x86\x92";
    a.size = 0.25f;
    a.align = TextRenderComponent::Align::Right;
    a.billboard = TextRenderComponent::Billboard::Upright;
    a.max_width = 3.0f;
    a.bold = true;
    const json::Value v = tr->save(&a);
    CHECK(v["align"].as_string() == "right");
    CHECK(v["billboard"].as_string() == "upright");
    TextRenderComponent b;
    REQUIRE(tr->load(&b, v).ok());
    CHECK(b.text == a.text);
    CHECK(b.size == doctest::Approx(0.25f));
    CHECK(b.align == TextRenderComponent::Align::Right);
    CHECK(b.billboard == TextRenderComponent::Billboard::Upright);
    CHECK(b.max_width == doctest::Approx(3.0f));
    CHECK(b.bold);
    // Defaults: centred, facing its own +Z, unlit.
    const TextRenderComponent d;
    CHECK(d.align == TextRenderComponent::Align::Center);
    CHECK(d.billboard == TextRenderComponent::Billboard::None);
    CHECK(d.unlit);
}
