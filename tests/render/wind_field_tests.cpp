// SPDX-License-Identifier: Apache-2.0
// Gusts, local wind zones and foliage benders (ADR-0976): uniform packing and the vertex template.
#include "gamut/render/scene_renderer.hpp"
#include "gamut/shadercompiler/shader_compiler.hpp"

#include "doctest.h"

#include <limits>
#include <string>

using namespace gamut;
namespace sc = gamut::shadercompiler;

TEST_CASE("wind field: uniforms match the std140 block and carry zones, gusts and benders") {
    // 32 vec4s: time, params[4], wind, gust, counts, zone_pos[4], zone_wind[4], benders[16].
    static_assert(sizeof(render::VertexMaterialUniforms) == 32 * 16);
    render::Environment env;
    env.wind = {3, 0, 0};
    env.wind_gust = 0.6f;
    env.wind_gust_frequency = 0.2f;
    env.wind_gust_size = 40.0f;
    env.wind_zone_count = 1;
    env.wind_zones[0] = {{1, 2, 3}, 15.0f, 4.0f, 0.5f, 0.25f, 0.5f};
    env.foliage_bender_count = 2;
    env.foliage_benders[0] = {{5, 0, 5}, 0.7f};
    env.foliage_benders[1] = {{-5, 0, 5}, 0.3f};
    const std::array<math::Vec4, 4> params{};
    const auto u = render::vertex_material_uniforms(env, 2.0f, 1.9f, params, true);
    CHECK(u.time.x == 2.0f);
    CHECK(u.time.y == 1.0f);
    CHECK(u.time.z == doctest::Approx(1.9f));
    CHECK(u.wind.x == 3.0f);
    CHECK(u.gust.x == doctest::Approx(0.6f));
    CHECK(u.gust.y == doctest::Approx(0.2f));
    CHECK(u.gust.z == doctest::Approx(40.0f));
    CHECK(u.gust.w == doctest::Approx(1.0f)); // default bend strength
    CHECK(u.counts.x == 1.0f);
    CHECK(u.counts.y == 2.0f);
    CHECK(u.zone_pos[0].y == 2.0f);
    CHECK(u.zone_pos[0].w == 15.0f);
    CHECK(u.zone_wind[0].x == 4.0f);
    CHECK(u.zone_wind[0].w == doctest::Approx(0.5f));
    CHECK(u.benders[1].x == -5.0f);
    CHECK(u.benders[1].w == doctest::Approx(0.3f));
}

TEST_CASE("wind field: counts are capped and bad values cannot reach the shader") {
    render::Environment env;
    env.wind_zone_count = 99;
    env.foliage_bender_count = 99;
    env.wind_gust = std::numeric_limits<float>::quiet_NaN();
    env.wind_gust_size = 0.0f;
    env.wind_zones[0].radius = -3.0f;
    env.wind_zones[0].pulse_magnitude = 7.0f;
    env.foliage_benders[0].radius = std::numeric_limits<float>::infinity();
    const auto u = render::vertex_material_uniforms(env, 0, 0, {}, false);
    CHECK(u.counts.x == static_cast<float>(render::kMaxWindZones));
    CHECK(u.counts.y == static_cast<float>(render::kMaxFoliageBenders));
    CHECK(u.gust.x == 0.0f);
    CHECK(u.gust.z == 1.0f);
    CHECK(u.zone_pos[0].w > 0.0f);
    CHECK(u.zone_wind[0].z == 1.0f);
    CHECK(u.benders[0].w == doctest::Approx(0.6f));
    // A default environment adds nothing: old scenes render as before.
    const auto still = render::vertex_material_uniforms(render::Environment{}, 0, 0, {}, false);
    CHECK(still.gust.x == 0.0f);
    CHECK(still.counts.x == 0.0f);
    CHECK(still.counts.y == 0.0f);
}

TEST_CASE("wind field: vertex functions can call gamut_bend and gamut_wind_at in every variant") {
    const std::string code = "void vertex(VertexInput i, inout Vertex v) {\n"
                             "    float h = max(i.position.y, 0.0);\n"
                             "    v.world_position += normalize(i.wind + vec3(1e-4, 0.0, 0.0)) * h * 0.1;\n"
                             "    v.world_position += gamut_bend(v.world_position, h);\n"
                             "    v.world_position += gamut_wind_at(v.world_position, i.time) * 0.0;\n"
                             "}\n";
    for (int k = 0; k < static_cast<int>(render::kSurfaceVertexVariants); ++k) {
        CAPTURE(k);
        sc::CompileOptions o;
        o.name = "bend.vshader";
        auto r = sc::compile_glsl(render::surface_vertex_source(code, static_cast<render::SurfaceVertexVariant>(k)), sc::Stage::Vertex, o);
        REQUIRE_MESSAGE(r.ok(), (r.ok() ? "" : r.error().message));
    }
}
