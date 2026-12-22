// SPDX-License-Identifier: Apache-2.0
// MIMIC Human (ADR-0610): the MHR-derived base model on the starter layout.
#include "gamut/anatomy/anatomy.hpp"
#include "gamut/anatomy/mimic.hpp"
#include "gamut/core/json.hpp"

#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>

using namespace gamut;

// Sanitizer builds run 10-50x slower; their timing budgets only guard against regressions in kind.
#if defined(__SANITIZE_THREAD__) || defined(__SANITIZE_ADDRESS__)
#define GAMUT_TEST_SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer) || __has_feature(address_sanitizer) || __has_feature(memory_sanitizer)
#define GAMUT_TEST_SANITIZED 1
#endif
#endif
#ifndef GAMUT_TEST_SANITIZED
#define GAMUT_TEST_SANITIZED 0
#endif
using namespace gamut::anatomy;
using math::Vec3;

namespace {

float dist(Vec3 a, Vec3 b) {
    const Vec3 d = a - b;
    return std::sqrt(math::dot(d, d));
}
int joint(const Body& b, std::string_view name) {
    for (std::size_t i = 0; i < b.joints.size(); ++i)
        if (b.joints[i].name == name) return int(i);
    return -1;
}
float yextent(const Body& b, bool top) {
    float m = top ? -1e9f : 1e9f;
    for (const Vec3& p : b.positions) m = top ? std::max(m, p.y) : std::min(m, p.y);
    return m;
}
// Ray-parity inside test along +X with a small skew to avoid edge hits.
bool inside(const Body& b, Vec3 o) {
    const Vec3 d = math::normalize(Vec3{1.0f, 0.0123f, 0.0071f});
    int hits = 0;
    for (std::size_t t = 0; t + 2 < b.indices.size(); t += 3) {
        const Vec3 a = b.positions[b.indices[t]], e1 = b.positions[b.indices[t + 1]] - a, e2 = b.positions[b.indices[t + 2]] - a;
        const Vec3 p = math::cross(d, e2);
        const float det = math::dot(e1, p);
        if (std::fabs(det) < 1e-12f) continue;
        const float inv = 1.0f / det;
        const Vec3 s = o - a;
        const float u = math::dot(s, p) * inv;
        if (u < 0 || u > 1) continue;
        const Vec3 q = math::cross(s, e1);
        const float v = math::dot(d, q) * inv;
        if (v < 0 || u + v > 1) continue;
        if (math::dot(e2, q) * inv > 0) ++hits;
    }
    return hits % 2 == 1;
}
json::Value glb_json(const std::vector<std::uint8_t>& glb) {
    std::uint32_t jl = 0;
    std::memcpy(&jl, glb.data() + 12, 4);
    return json::parse(std::string_view(reinterpret_cast<const char*>(glb.data() + 20), jl)).value();
}

// Float accessor of a GLB (the anatomy writer only emits float animation data).
std::vector<float> accessor_floats(const std::vector<std::uint8_t>& glb, const json::Value& doc, std::int64_t index,
                                   int& components) {
    std::uint32_t jl = 0;
    std::memcpy(&jl, glb.data() + 12, 4);
    const std::uint8_t* bin = glb.data() + 20 + jl + 8;
    const json::Value& acc = doc["accessors"][std::size_t(index)];
    const json::Value& view = doc["bufferViews"][std::size_t(acc["bufferView"].as_int())];
    const std::string type = acc["type"].as_string_or("");
    components = type == "SCALAR" ? 1 : type == "VEC3" ? 3 : type == "VEC4" ? 4 : 0;
    REQUIRE(components > 0);
    REQUIRE(acc["componentType"].as_int() == 5126);
    const std::size_t count = std::size_t(acc["count"].as_int());
    const std::size_t stride = std::size_t(view["byteStride"].as_int(0)) ? std::size_t(view["byteStride"].as_int(0))
                                                                         : std::size_t(components) * 4;
    const std::uint8_t* base = bin + view["byteOffset"].as_int(0) + acc["byteOffset"].as_int(0);
    std::vector<float> out(count * std::size_t(components));
    for (std::size_t i = 0; i < count; ++i) std::memcpy(&out[i * std::size_t(components)], base + i * stride, std::size_t(components) * 4);
    return out;
}

// Closest distance from p to triangle abc (Ericson, Real-Time Collision Detection 5.1.5).
float point_triangle(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = math::dot(ab, ap), d2 = math::dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return dist(p, a);
    const Vec3 bp = p - b;
    const float d3 = math::dot(ab, bp), d4 = math::dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return dist(p, b);
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return dist(p, a + ab * (d1 / (d1 - d3)));
    const Vec3 cp = p - c;
    const float d5 = math::dot(ab, cp), d6 = math::dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return dist(p, c);
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return dist(p, a + ac * (d2 / (d2 - d6)));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return dist(p, b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6))));
    const float den = 1.0f / (va + vb + vc);
    return dist(p, a + ab * (vb * den) + ac * (vc * den));
}
float surface_distance(const Body& b, Vec3 p) {
    float best = 1e9f;
    for (std::size_t t = 0; t + 2 < b.indices.size(); t += 3)
        best = std::min(best, point_triangle(p, b.positions[b.indices[t]], b.positions[b.indices[t + 1]], b.positions[b.indices[t + 2]]));
    return best;
}

} // namespace

TEST_CASE("MIMIC: the embedded model loads with the baked topology") {
    // First MIMIC call in this binary (tests run in file order): it parses the embedded asset.
    const auto t0 = std::chrono::steady_clock::now();
    const mimic::Info& i = mimic::info();
    const double load_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    MESSAGE("MIMIC asset load " << load_ms << " ms");
#if defined(NDEBUG) && !GAMUT_TEST_SANITIZED
    CHECK(load_ms < 50.0);
#endif
    CHECK(i.vertices == 19455);
    CHECK(i.positions == 18439);
    CHECK(i.triangles == 36874);
    CHECK(i.rest_height_m == doctest::Approx(1.7342).epsilon(0.001));
    CHECK(mimic::identity_names().size() == mimic::kIdentityCount);
    CHECK(mimic::facs_names().size() == mimic::kFacsCount);
    CHECK(mimic::facs_names()[24] == "jawDrop");
}

TEST_CASE("MIMIC: the default body is valid, closed and on the starter layout") {
    const Body b = mimic::generate();
    CHECK(b.model == Model::Mimic);
    const auto issues = validate(b);
    for (const auto& s : issues) MESSAGE(s);
    CHECK(issues.empty());
    CHECK(yextent(b, false) == doctest::Approx(0.0f).epsilon(1e-6));
    CHECK(b.height_m == doctest::Approx(mimic::info().rest_height_m).epsilon(1e-5));
    // Same joint names, parents and rest rotations as every other Gamut body, so the starter
    // clips, controllers and ragdolls apply unchanged.
    const auto ref = skeleton(BodyParams{});
    REQUIRE(b.joints.size() == ref.size());
    for (std::size_t j = 0; j < ref.size(); ++j) {
        CHECK(b.joints[j].name == ref[j].name);
        CHECK(b.joints[j].parent == ref[j].parent);
        const math::Quat a = b.joints[j].rotation, c = ref[j].rotation;
        CHECK(std::fabs(a.x * c.x + a.y * c.y + a.z * c.z + a.w * c.w) == doctest::Approx(1.0f).epsilon(1e-5));
    }
    // Local translations reproduce the world positions.
    for (const Joint& j : b.joints) {
        if (j.parent < 0) continue;
        const Joint& p = b.joints[std::size_t(j.parent)];
        CHECK(dist(p.world_position + p.world_rotation.rotate(j.translation), j.world_position) < 1e-5f);
    }
    CHECK(b.sockets.size() == 8);
    // Anatomical landmarks (metres): eyes in the head, hands at the hip, feet under the hips.
    const Vec3 eye = b.joints[std::size_t(joint(b, "Eye.L"))].world_position;
    CHECK(eye.x > 0.025f);
    CHECK(eye.x < 0.04f);
    CHECK(eye.y > 1.55f);
    const Vec3 hand = b.joints[std::size_t(joint(b, "Hand.L"))].world_position;
    CHECK(hand.y > 0.9f);
    CHECK(hand.y < 1.1f);
}

TEST_CASE("MIMIC: the C++ generator matches the float64 bake reference") {
    // Produced by tools/anatomy/bake_mimic.py's own reposed arrays (float64, before int16
    // quantisation) for this identity; see docs/MIMIC.md "Parity fixture".
    mimic::Params p;
    p.identity[0] = 1.5f;
    p.identity[3] = -1.0f;
    p.identity[20] = 2.0f;
    p.identity[41] = 1.0f;
    const Body b = mimic::generate(p);
    struct Ref {
        std::uint32_t i;
        Vec3 p;
    };
    const Ref verts[] = {
        {0, {0.079998f, 1.582272f, 0.037062f}},     {1234, {0.055534f, 1.653334f, 0.112773f}},
        {5000, {-0.007976f, 1.612775f, 0.147258f}}, {9876, {0.571251f, 0.949483f, -0.045932f}},
        {12000, {0.147796f, 0.563330f, -0.024415f}}, {15555, {-0.532351f, 0.967391f, -0.034461f}},
        {19000, {-0.136482f, 0.008122f, 0.158348f}},
    };
    for (const Ref& r : verts) CHECK(dist(b.positions[r.i], r.p) < 2e-5f);
    const Ref joints[] = {
        {0, {-0.000039f, 0.928875f, 0.001288f}}, {4, {0.0f, 1.539144f, 0.033622f}},
        {8, {0.514647f, 1.024047f, -0.032292f}}, {58, {0.034657f, 1.634341f, 0.104305f}},
    };
    for (const Ref& r : joints) CHECK(dist(b.joints[r.i].world_position, r.p) < 2e-5f);
    CHECK(b.height_m == doctest::Approx(1.743988f).epsilon(1e-4));
}

TEST_CASE("MIMIC: height scaling is exact and identities stay valid with joints inside") {
    for (const float h : {150.0f, 172.0f, 195.0f}) {
        mimic::Params p;
        p.height_cm = h;
        const Body b = mimic::generate(p);
        CHECK(yextent(b, true) == doctest::Approx(h * 0.01f).epsilon(1e-4));
        CHECK(b.model_scale == doctest::Approx(h * 0.01f / mimic::info().rest_height_m).epsilon(1e-4));
    }
    // A deterministic spread of identities two standard deviations out.
    std::uint32_t seed = 12345;
    const auto rnd = [&] {
        seed = seed * 1664525u + 1013904223u;
        return float(seed >> 8) / float(1u << 24) * 2.0f - 1.0f;
    };
    for (int k = 0; k < 4; ++k) {
        mimic::Params p;
        for (float& c : p.identity) c = 2.0f * rnd();
        const Body b = mimic::generate(p);
        const auto issues = validate(b);
        for (const auto& s : issues) MESSAGE(s);
        CHECK(issues.empty());
        for (const Joint& j : b.joints) {
            // Joints near the skin surface (eyes sit under the sculpted lids) are allowed to
            // touch it; the trunk, limb and finger joints must be inside the body.
            if (j.name.starts_with("Eye")) continue;
            INFO("identity " << k << " joint " << j.name);
            CHECK(inside(b, j.world_position));
        }
    }
}

TEST_CASE("MIMIC: identity components change the body they name") {
    const Body base = mimic::generate();
    mimic::Params p;
    p.identity[20] = 2.5f; // first head component
    const Body head = mimic::generate(p);
    float head_move = 0, foot_move = 0;
    const int head_j = joint(base, "Head");
    for (std::size_t v = 0; v < base.positions.size(); ++v) {
        const float d = dist(base.positions[v], head.positions[v]);
        if (base.joints[base.skin_joints[v][0]].name == base.joints[std::size_t(head_j)].name) head_move = std::max(head_move, d);
        if (base.positions[v].y < 0.1f) foot_move = std::max(foot_move, d);
    }
    CHECK(head_move > 0.004f);
    CHECK(foot_move < 0.002f);
}

TEST_CASE("MIMIC: ARKit expressions come from the FACS shapes and keep the surface closed") {
    const Body b = mimic::generate();
    const auto shapes = expressions(b);
    REQUIRE(shapes.size() == expression_names().size());
    for (std::size_t i = 0; i < shapes.size(); ++i) {
        CHECK(shapes[i].name == expression_names()[i]);
        CHECK(!mimic::arkit_recipe(shapes[i].name).empty());
        CHECK(!shapes[i].indices.empty());
        CHECK(std::is_sorted(shapes[i].indices.begin(), shapes[i].indices.end()));
        CHECK(shapes[i].position_deltas.size() == shapes[i].indices.size());
        CHECK(shapes[i].normal_deltas.size() == shapes[i].indices.size());
    }
    const auto find = [&](std::string_view n) -> const Expression& {
        for (const auto& e : shapes)
            if (e.name == n) return e;
        FAIL("missing shape");
        return shapes[0];
    };
    const auto peak = [](const Expression& e) {
        float m = 0;
        for (const Vec3& d : e.position_deltas) m = std::max(m, std::sqrt(math::dot(d, d)));
        return m;
    };
    const auto centroid_x = [&](const Expression& e) {
        double s = 0, w = 0;
        for (std::size_t k = 0; k < e.indices.size(); ++k) {
            const float m = std::sqrt(math::dot(e.position_deltas[k], e.position_deltas[k]));
            s += double(b.positions[e.indices[k]].x) * m;
            w += m;
        }
        return w > 0 ? float(s / w) : 0.0f;
    };
    CHECK(peak(find("jawOpen")) > 0.03f);       // MHR's jaw drop opens the mouth ~4 cm
    CHECK(peak(find("eyeBlinkLeft")) > 0.006f); // the upper lid travels most of the eye
    CHECK(centroid_x(find("eyeBlinkLeft")) > 0.02f);
    CHECK(centroid_x(find("eyeBlinkRight")) < -0.02f);
    CHECK(centroid_x(find("mouthSmileLeft")) > 0.015f);
    // Shapes stay on the head.
    for (const auto& e : shapes)
        for (std::size_t k = 0; k < e.indices.size(); ++k)
            if (dist(e.position_deltas[k], Vec3{0, 0, 0}) > 1e-4f) CHECK(b.positions[e.indices[k]].y > 1.35f);

    // A full-weight mix keeps a closed, finite surface.
    std::vector<float> w(shapes.size(), 0.0f);
    for (std::size_t i = 0; i < shapes.size(); ++i)
        if (shapes[i].name == "jawOpen" || shapes[i].name == "mouthSmileLeft" || shapes[i].name == "eyeBlinkRight") w[i] = 1.0f;
    Body expressed = b;
    apply_expressions(b, shapes, w, expressed.positions, expressed.normals);
    CHECK(validate(expressed).empty());

    // FACS shapes scale with the body.
    mimic::Params tall;
    tall.height_cm = 200;
    const Body t = mimic::generate(tall);
    const auto f = mimic::facs(t);
    REQUIRE(f.size() == mimic::kFacsCount);
    const auto fb = mimic::facs(b);
    CHECK(peak(f[24]) == doctest::Approx(peak(fb[24]) * t.model_scale).epsilon(1e-3));
}

TEST_CASE("MIMIC: starter poses skin cleanly") {
    const Body b = mimic::generate();
    for (const PoseInfo& pi : poses()) {
        const auto P = pose(b.joints, pi.id);
        REQUIRE(P.has_value());
        std::vector<Vec3> pos, nrm;
        skin(b, *P, pos, nrm);
        REQUIRE(pos.size() == b.positions.size());
        float ymin = 1e9f;
        for (const Vec3& q : pos) {
            CHECK(std::isfinite(q.x + q.y + q.z));
            ymin = std::min(ymin, q.y);
        }
        INFO("pose " << pi.id);
        CHECK(ymin > -0.06f);
    }
    // T-pose lifts the hands to shoulder height.
    const auto T = pose(b.joints, "t_pose");
    REQUIRE(T.has_value());
    const float hand_y = T->world_position[std::size_t(joint(b, "Hand.L"))].y;
    const float arm_y = T->world_position[std::size_t(joint(b, "UpperArm.L"))].y;
    CHECK(std::fabs(hand_y - arm_y) < 0.08f);
}

TEST_CASE("MIMIC: the GLB carries the model, its expressions and the starter clips") {
    const Body b = mimic::generate();
    std::vector<std::uint8_t> clips;
    {
        std::ifstream f(GAMUT_SOURCE_DIR "/engine/project/data/characters/gamut_mannequin_m.glb", std::ios::binary);
        clips.assign(std::istreambuf_iterator<char>(f), {});
    }
    REQUIRE(!clips.empty());
    const auto glb = write_glb(b, "MIMIC Human", clips);
    REQUIRE(glb.size() > 1000);
    const json::Value doc = glb_json(glb);
    const json::Value& prim = (*doc.find("meshes")).as_array()[0].find("primitives")->as_array()[0];
    const std::size_t pos = std::size_t(prim.find("attributes")->find("POSITION")->as_number());
    CHECK(doc.find("accessors")->as_array()[pos].find("count")->as_number() == 19455);
    REQUIRE(prim.find("targets"));
    CHECK(prim.find("targets")->as_array().size() == expression_names().size());
    CHECK(doc.find("skins")->as_array()[0].find("joints")->as_array().size() == 60);
    REQUIRE(doc.find("animations"));
    CHECK(doc.find("animations")->as_array().size() > 10);
}

TEST_CASE("MIMIC: every exported clip frame skins without exploding and sockets sit on the body") {
    const Body b = mimic::generate();
    std::vector<std::uint8_t> clips;
    {
        std::ifstream f(GAMUT_SOURCE_DIR "/engine/project/data/characters/gamut_mannequin_m.glb", std::ios::binary);
        clips.assign(std::istreambuf_iterator<char>(f), {});
    }
    REQUIRE(!clips.empty());
    // Sockets: inside the body or within 5 mm of its surface (none float in the air); see Back below.
    for (const Socket& s : b.sockets) {
        Vec3 w = s.translation;
        if (s.parent >= 0) {
            const Joint& J = b.joints[std::size_t(s.parent)];
            w = J.world_position + J.world_rotation.rotate(s.translation);
        }
        if (s.name == "Socket.Root") continue; // the character origin, on the floor between the feet
        const bool in = inside(b, w);
        const float d = surface_distance(b, w);
        INFO("socket " << s.name << " inside " << in << " surface distance " << d * 1000 << " mm");
        // Socket.Back rests on the plane across the shoulder blades, which stand proud of the spine
        // groove it faces at the midline (the mannequin's sits 2 cm behind its back plate).
        CHECK((in || d < (s.name == "Socket.Back" ? 0.025f : 0.005f)));
    }

    const auto glb = write_glb(b, "MIMIC Human", clips);
    const json::Value doc = glb_json(glb);
    const json::Value& nodes = doc["nodes"];
    std::vector<int> node_joint(nodes.size(), -1);
    for (std::size_t n = 0; n < nodes.size(); ++n) {
        const std::string nm = nodes[n]["name"].as_string_or("");
        node_joint[n] = joint(b, nm);
    }
    const std::size_t nj = b.joints.size();
    // Dominant joint per vertex, for the "no exploded vertices" bound.
    std::vector<std::uint8_t> dom(b.positions.size());
    for (std::size_t v = 0; v < b.positions.size(); ++v) {
        int k = 0;
        for (int i = 1; i < 4; ++i)
            if (b.skin_weights[v][std::size_t(i)] > b.skin_weights[v][std::size_t(k)]) k = i;
        dom[v] = b.skin_joints[v][std::size_t(k)];
    }
    const json::Value& anims = doc["animations"];
    REQUIRE(anims.size() >= 41);
    const int step = GAMUT_TEST_SANITIZED ? 6 : 1;
    std::size_t frames = 0;
    float worst = 0;
    std::vector<Vec3> pos, nrm;
    for (std::size_t a = 0; a < anims.size(); ++a) {
        const json::Value& A = anims[a];
        struct Track {
            int joint;
            bool rot;
            std::string interp;
            std::vector<float> t, v;
            int comps;
        };
        std::vector<Track> tracks;
        float end = 0;
        for (std::size_t c = 0; c < A["channels"].size(); ++c) {
            const json::Value& C = A["channels"][c];
            const int j = node_joint[std::size_t(C["target"]["node"].as_int())];
            if (j < 0) continue;
            const json::Value& S = A["samplers"][std::size_t(C["sampler"].as_int())];
            Track tr;
            tr.joint = j;
            tr.rot = C["target"]["path"].as_string_or("") == "rotation";
            tr.interp = S["interpolation"].as_string_or("LINEAR");
            int one = 0;
            tr.t = accessor_floats(glb, doc, S["input"].as_int(), one);
            tr.v = accessor_floats(glb, doc, S["output"].as_int(), tr.comps);
            REQUIRE(tr.interp != "CUBICSPLINE");
            REQUIRE(tr.v.size() == tr.t.size() * std::size_t(tr.comps));
            end = std::max(end, tr.t.empty() ? 0.0f : tr.t.back());
            tracks.push_back(std::move(tr));
        }
        const std::string clip = A["name"].as_string_or("");
        const int n_frames = int(std::floor(end * 30.0f)) + 1;
        for (int f = 0; f < n_frames; f += step) {
            const float time = float(f) / 30.0f;
            Pose P;
            P.rotation.resize(nj);
            P.translation.resize(nj);
            for (std::size_t j = 0; j < nj; ++j) {
                P.rotation[j] = b.joints[j].rotation;
                P.translation[j] = b.joints[j].translation;
            }
            for (const Track& tr : tracks) {
                std::size_t k = 0;
                while (k + 1 < tr.t.size() && tr.t[k + 1] <= time) ++k;
                const std::size_t k1 = std::min(k + 1, tr.t.size() - 1);
                float u = 0;
                if (k1 != k && tr.interp == "LINEAR") u = std::clamp((time - tr.t[k]) / (tr.t[k1] - tr.t[k]), 0.0f, 1.0f);
                const float* x0 = &tr.v[k * std::size_t(tr.comps)];
                const float* x1 = &tr.v[k1 * std::size_t(tr.comps)];
                if (tr.rot)
                    P.rotation[std::size_t(tr.joint)] = math::slerp(math::Quat{x0[0], x0[1], x0[2], x0[3]},
                                                                    math::Quat{x1[0], x1[1], x1[2], x1[3]}, u);
                else
                    P.translation[std::size_t(tr.joint)] = Vec3{x0[0], x0[1], x0[2]} * (1 - u) + Vec3{x1[0], x1[1], x1[2]} * u;
            }
            std::vector<math::Quat> wr(nj);
            P.world_position.resize(nj);
            for (std::size_t j = 0; j < nj; ++j) {
                const int pj = b.joints[j].parent;
                if (pj < 0) {
                    wr[j] = P.rotation[j];
                    P.world_position[j] = P.translation[j];
                } else {
                    wr[j] = wr[std::size_t(pj)] * P.rotation[j];
                    P.world_position[j] = P.world_position[std::size_t(pj)] + wr[std::size_t(pj)].rotate(P.translation[j]);
                }
            }
            skin(b, P, pos, nrm);
            ++frames;
            for (std::size_t v = 0; v < pos.size(); ++v) {
                const std::size_t j = dom[v];
                const math::Quat d = math::normalize(wr[j] * b.joints[j].world_rotation.conjugate());
                const Vec3 rigid = P.world_position[j] + d.rotate(b.positions[v] - b.joints[j].world_position);
                const float e = dist(pos[v], rigid);
                if (!std::isfinite(e) || e > worst) {
                    worst = std::isfinite(e) ? e : 1e9f;
                    if (e > 0.25f || !std::isfinite(e)) FAIL_CHECK("clip " << clip << " frame " << f << " vertex " << v << " off by " << e);
                }
            }
        }
    }
    MESSAGE(anims.size() << " clips, " << frames << " frames, worst deviation from the dominant bone " << worst * 100 << " cm");
    CHECK(frames > 500 / step);
    CHECK(worst < 0.25f);
}

TEST_CASE("MIMIC: generation and expressions fit the interactive budget") {
    using clock = std::chrono::steady_clock;
    (void)mimic::generate(); // first call parses the embedded asset
    mimic::Params p;
    p.identity[0] = 1.0f;
    p.identity[25] = -1.0f;
    const auto t0 = clock::now();
    const Body b = mimic::generate(p);
    const double gen_ms = std::chrono::duration<double, std::milli>(clock::now() - t0).count();
    const auto t1 = clock::now();
    const auto e = expressions(b);
    const double expr_ms = std::chrono::duration<double, std::milli>(clock::now() - t1).count();
    MESSAGE("MIMIC generate " << gen_ms << " ms, 43 ARKit expressions " << expr_ms << " ms");
    CHECK(!e.empty());
#if defined(NDEBUG) && !GAMUT_TEST_SANITIZED
    CHECK(gen_ms < 50.0);
    CHECK(expr_ms < 400.0);
#endif
}
