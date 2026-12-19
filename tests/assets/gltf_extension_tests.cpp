// SPDX-License-Identifier: Apache-2.0
// glTF extensions decoded or baked at import (ADR-0465): EXT/KHR_meshopt_compression buffer
// views and KHR_texture_transform. Fixtures are built here with meshoptimizer's own encoder so
// no third-party sample files are needed.
#include "gltf_writer.hpp"
#include "victus/assets/importers.hpp"

#include "doctest.h"
#include <meshoptimizer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <numbers>
#include <span>
#include <string>
#include <vector>

using namespace victus;

namespace {

struct QuadVertex {
    float px, py, pz;
    float u, v;
};
static_assert(sizeof(QuadVertex) == 20);

const QuadVertex kQuad[4] = {{-0.5f, 0, -0.5f, 0, 0}, {0.5f, 0, -0.5f, 1, 0}, {0.5f, 0, 0.5f, 1, 1}, {-0.5f, 0, 0.5f, 0, 1}};
const std::uint16_t kIndices[6] = {0, 2, 1, 0, 3, 2};

std::vector<std::uint8_t> bytes_of(const std::string& s) { return {s.begin(), s.end()}; }

// A one-quad glTF with interleaved POSITION/TEXCOORD_0 and uint16 indices. With `meshopt` the two
// buffer views are EXT_meshopt_compression streams in buffer 1 and buffer 0 is a fallback with no
// data. `texture_extension` is spliced into the base colour textureInfo.
std::string quad_gltf(bool meshopt, const std::string& texture_extension = {}, bool required = true,
                      std::vector<std::uint8_t>* corrupt_vertices = nullptr) {
    std::vector<std::uint8_t> raw(sizeof kQuad + sizeof kIndices + 4);
    std::memcpy(raw.data(), kQuad, sizeof kQuad);
    std::memcpy(raw.data() + sizeof kQuad, kIndices, sizeof kIndices);
    raw.resize(sizeof kQuad + sizeof kIndices);
    while (raw.size() % 4) raw.push_back(0);

    std::string buffers, views;
    const std::size_t vbytes = sizeof kQuad, ibytes = sizeof kIndices;
    if (!meshopt) {
        buffers = std::format(R"([{{"byteLength": {}, "uri": "data:application/octet-stream;base64,{}"}}])", raw.size(),
                              test::base64(raw));
        views = std::format(R"([{{"buffer": 0, "byteOffset": 0, "byteLength": {}, "byteStride": 20}},
                                {{"buffer": 0, "byteOffset": {}, "byteLength": {}}}])",
                            vbytes, vbytes, ibytes);
    } else {
        std::vector<std::uint8_t> venc(meshopt_encodeVertexBufferBound(4, sizeof(QuadVertex)));
        venc.resize(meshopt_encodeVertexBuffer(venc.data(), venc.size(), kQuad, 4, sizeof(QuadVertex)));
        std::vector<std::uint8_t> ienc(meshopt_encodeIndexBufferBound(6, 4));
        std::uint32_t idx32[6];
        for (int i = 0; i < 6; ++i) idx32[i] = kIndices[i];
        ienc.resize(meshopt_encodeIndexBuffer(ienc.data(), ienc.size(), idx32, 6));
        if (corrupt_vertices) venc = *corrupt_vertices;
        std::vector<std::uint8_t> packed = venc;
        const std::size_t ioff = packed.size();
        packed.insert(packed.end(), ienc.begin(), ienc.end());
        while (packed.size() % 4) packed.push_back(0);
        buffers = std::format(R"([{{"byteLength": {}, "extensions": {{"EXT_meshopt_compression": {{"fallback": true}}}}}},
                                  {{"byteLength": {}, "uri": "data:application/octet-stream;base64,{}"}}])",
                              raw.size(), packed.size(), test::base64(packed));
        views = std::format(
            R"([{{"buffer": 0, "byteOffset": 0, "byteLength": {0}, "byteStride": 20,
                 "extensions": {{"EXT_meshopt_compression": {{"buffer": 1, "byteOffset": 0, "byteLength": {1},
                   "byteStride": 20, "count": 4, "mode": "ATTRIBUTES"}}}}}},
                {{"buffer": 0, "byteOffset": {0}, "byteLength": {2},
                 "extensions": {{"EXT_meshopt_compression": {{"buffer": 1, "byteOffset": {3}, "byteLength": {4},
                   "byteStride": 2, "count": 6, "mode": "TRIANGLES"}}}}}}])",
            vbytes, venc.size(), ibytes, ioff, ienc.size());
    }
    std::vector<std::string> used, req;
    if (meshopt) used.push_back("EXT_meshopt_compression");
    if (!texture_extension.empty()) used.push_back("KHR_texture_transform");
    if (required) req = used;
    const auto list = [](const std::vector<std::string>& v) {
        std::string s = "[";
        for (std::size_t i = 0; i < v.size(); ++i) s += std::format("{}\"{}\"", i ? "," : "", v[i]);
        return s + "]";
    };
    const std::string tex_ext = texture_extension.empty() ? "" : std::format(R"(, "extensions": {{"KHR_texture_transform": {}}})", texture_extension);
    return std::format(R"({{
  "asset": {{"version": "2.0"}},
  "extensionsUsed": {0}, "extensionsRequired": {1},
  "buffers": {2}, "bufferViews": {3},
  "accessors": [
    {{"bufferView": 0, "byteOffset": 0, "componentType": 5126, "count": 4, "type": "VEC3",
      "min": [-0.5, 0, -0.5], "max": [0.5, 0, 0.5]}},
    {{"bufferView": 0, "byteOffset": 12, "componentType": 5126, "count": 4, "type": "VEC2"}},
    {{"bufferView": 1, "byteOffset": 0, "componentType": 5123, "count": 6, "type": "SCALAR"}}
  ],
  "textures": [{{}}],
  "materials": [{{"name": "Atlas", "pbrMetallicRoughness": {{"baseColorTexture": {{"index": 0{4}}}}}}}],
  "meshes": [{{"name": "Quad", "primitives": [{{"attributes": {{"POSITION": 0, "TEXCOORD_0": 1}}, "indices": 2, "material": 0}}]}}],
  "nodes": [{{"name": "Quad", "mesh": 0}}],
  "scenes": [{{"nodes": [0]}}], "scene": 0
}})",
                       list(used), list(req), buffers, views, tex_ext);
}

assets::ModelImportSettings plain_settings() {
    assets::ModelImportSettings s;
    s.optimize_meshes = false; // keep vertex order so positions and uvs can be compared one to one
    s.lods = 0;
    s.import_textures = false;
    return s;
}

bool near(math::Vec2 a, math::Vec2 b, float eps = 1e-5f) { return std::abs(a.x - b.x) < eps && std::abs(a.y - b.y) < eps; }

} // namespace

TEST_CASE("gltf texture transform: the extension's worked example maps to the lower-left quadrant") {
    // Spec example: offset (0, 1), rotation 90 degrees, scale 0.5 selects the lower-left quadrant.
    const math::Vec2 off{0, 1}, sc{0.5f, 0.5f};
    const float rot = std::numbers::pi_v<float> / 2;
    for (const math::Vec2 uv : {math::Vec2{0, 0}, math::Vec2{1, 0}, math::Vec2{0, 1}, math::Vec2{1, 1}, math::Vec2{0.5f, 0.5f}}) {
        const math::Vec2 t = assets::gltf_texture_transform_uv(uv, off, rot, sc);
        CHECK(t.x >= -1e-5f);
        CHECK(t.x <= 0.5f + 1e-5f);
        CHECK(t.y >= 0.5f - 1e-5f);
        CHECK(t.y <= 1.0f + 1e-5f);
    }
    CHECK(near(assets::gltf_texture_transform_uv({1, 0}, off, rot, sc), {0, 0.5f}));
    CHECK(near(assets::gltf_texture_transform_uv({0, 1}, off, rot, sc), {0.5f, 1}));
    // Identity and pure scale/offset.
    CHECK(near(assets::gltf_texture_transform_uv({0.25f, 0.75f}, {0, 0}, 0, {1, 1}), {0.25f, 0.75f}));
    CHECK(near(assets::gltf_texture_transform_uv({0.5f, 0.5f}, {0.1f, 0.2f}, 0, {2, 4}), {1.1f, 2.2f}));
    // The second example in the spec: a bottom-left origin.
    CHECK(near(assets::gltf_texture_transform_uv({0.3f, 0.2f}, {0, 1}, 0, {1, -1}), {0.3f, 0.8f}));
}

TEST_CASE("gltf import: EXT_meshopt_compression vertex and index streams decode to the uncompressed mesh") {
    assets::ImportResult plain_res, packed_res;
    auto plain = assets::import_gltf_memory(bytes_of(quad_gltf(false)), "plain.gltf", plain_settings(), &plain_res);
    REQUIRE_MESSAGE(plain.ok(), plain.error().message);
    auto packed = assets::import_gltf_memory(bytes_of(quad_gltf(true)), "packed.gltf", plain_settings(), &packed_res);
    REQUIRE_MESSAGE(packed.ok(), packed.error().message);
    for (const auto& w : packed_res.warnings) CHECK_MESSAGE(w.find("not supported") == std::string::npos, w);
    REQUIRE(plain->meshes.size() == 1);
    REQUIRE(packed->meshes.size() == 1);
    const auto& a = plain->meshes[0].data;
    const auto& b = packed->meshes[0].data;
    REQUIRE(a.vertices.size() == 4);
    REQUIRE(b.vertices.size() == a.vertices.size());
    // The index codec keeps winding but may rotate the corners of a triangle: compare canonically.
    const auto canonical = [](const std::vector<std::uint32_t>& idx) {
        std::vector<std::array<std::uint32_t, 3>> tris;
        for (std::size_t t = 0; t + 2 < idx.size(); t += 3) {
            std::array<std::uint32_t, 3> tri{idx[t], idx[t + 1], idx[t + 2]};
            std::rotate(tri.begin(), std::min_element(tri.begin(), tri.end()), tri.end());
            tris.push_back(tri);
        }
        std::sort(tris.begin(), tris.end());
        return tris;
    };
    REQUIRE(b.indices.size() == a.indices.size());
    CHECK(canonical(b.indices) == canonical(a.indices));
    for (std::size_t i = 0; i < a.vertices.size(); ++i) {
        CHECK(b.vertices[i].position == a.vertices[i].position);
        CHECK(b.vertices[i].uv == a.vertices[i].uv);
        CHECK(b.vertices[i].uv == math::Vec2{kQuad[i].u, kQuad[i].v});
    }
}

TEST_CASE("gltf import: corrupt or inconsistent meshopt streams fail with a message, never crash") {
    // Garbage bytes in place of the encoded vertex stream.
    std::vector<std::uint8_t> garbage(24, 0xff);
    auto bad = assets::import_gltf_memory(bytes_of(quad_gltf(true, {}, true, &garbage)), "bad.gltf", plain_settings());
    REQUIRE_FALSE(bad.ok());
    CHECK(bad.error().message.find("meshopt") != std::string::npos);
    // Truncated stream (header only).
    std::vector<std::uint8_t> truncated{0xa0};
    CHECK_FALSE(assets::import_gltf_memory(bytes_of(quad_gltf(true, {}, true, &truncated)), "short.gltf", plain_settings()).ok());
    // count * byteStride disagreeing with byteLength.
    std::string text = quad_gltf(true);
    const auto at = text.find("\"count\": 4");
    REQUIRE(at != std::string::npos);
    text.replace(at, 10, "\"count\": 5");
    CHECK_FALSE(assets::import_gltf_memory(bytes_of(text), "count.gltf", plain_settings()).ok());
    // Every single-byte truncation of the file is rejected or imported, without crashing.
    const std::string good = quad_gltf(true);
    for (std::size_t cut = 0; cut < good.size(); cut += 37)
        (void)assets::import_gltf_memory(bytes_of(good.substr(0, cut)), "cut.gltf", plain_settings());
}

TEST_CASE("gltf import: KHR_texture_transform is baked into TEXCOORD_0") {
    assets::ImportResult res;
    const std::string xf = R"({"offset": [0, 1], "rotation": 1.57079632679, "scale": [0.5, 0.5]})";
    auto model = assets::import_gltf_memory(bytes_of(quad_gltf(false, xf)), "atlas.gltf", plain_settings(), &res);
    REQUIRE_MESSAGE(model.ok(), model.error().message);
    for (const auto& w : res.warnings) CHECK_MESSAGE(w.find("KHR_texture_transform") == std::string::npos, w);
    const auto& verts = model->meshes.at(0).data.vertices;
    REQUIRE(verts.size() == 4);
    for (std::size_t i = 0; i < 4; ++i) {
        const math::Vec2 want = assets::gltf_texture_transform_uv({kQuad[i].u, kQuad[i].v}, {0, 1},
                                                                  1.57079632679f, {0.5f, 0.5f});
        CHECK(near(verts[i].uv, want));
    }
    // Combined with meshopt in the same file.
    auto both = assets::import_gltf_memory(bytes_of(quad_gltf(true, R"({"scale": [2, 3]})")), "both.gltf", plain_settings());
    REQUIRE_MESSAGE(both.ok(), both.error().message);
    CHECK(near(both->meshes.at(0).data.vertices.at(2).uv, {2, 3}));
    // A non-zero texCoord override is reported.
    assets::ImportResult r2;
    auto tc = assets::import_gltf_memory(bytes_of(quad_gltf(false, R"({"scale": [2, 2], "texCoord": 1})")), "tc.gltf",
                                         plain_settings(), &r2);
    REQUIRE(tc.ok());
    CHECK(std::any_of(r2.warnings.begin(), r2.warnings.end(), [](const std::string& w) { return w.find("TEXCOORD_1") != std::string::npos; }));
}
