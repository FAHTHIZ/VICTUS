// SPDX-License-Identifier: Apache-2.0
// Procedural trees (ADR-0243): meshes and the TreeComponent scene build.
#include "gamut/procgen/tree.hpp"

#include "gamut/procgen/city.hpp"
#include "gamut/scene/scene.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>

using namespace gamut;
using namespace gamut::procgen;
using math::Vec3;

namespace {

// Share of triangles whose winding (counter-clockwise front faces) agrees with their vertex normals.
float outward_share(const scene::ProceduralMesh& m) {
    std::size_t ok = 0;
    const std::size_t tris = m.indices.size() / 3;
    for (std::size_t t = 0; t < tris; ++t) {
        const auto a = m.indices[t * 3], b = m.indices[t * 3 + 1], c = m.indices[t * 3 + 2];
        const Vec3 face = math::cross(m.positions[b] - m.positions[a], m.positions[c] - m.positions[a]);
        const Vec3 n = m.normals[a] + m.normals[b] + m.normals[c];
        if (math::dot(face, n) > 0.0f) ++ok;
    }
    return tris ? static_cast<float>(ok) / static_cast<float>(tris) : 0.0f;
}

float max_y(const scene::ProceduralMesh& m) {
    float y = -1e9f;
    for (const Vec3& p : m.positions) y = std::max(y, p.y);
    return y;
}

float max_radius(const scene::ProceduralMesh& m) {
    float r = 0.0f;
    for (const Vec3& p : m.positions) r = std::max(r, std::sqrt(p.x * p.x + p.z * p.z));
    return r;
}

} // namespace

TEST_CASE("trees: broadleaf and conifer meshes are deterministic, outward-facing and within budget (ADR-0243)") {
    for (const TreeKind kind : {TreeKind::Broadleaf, TreeKind::Conifer}) {
        CAPTURE(static_cast<int>(kind));
        TreeSettings st;
        st.kind = kind;
        st.seed = 7;
        st.height = 8.0f;
        st.crown_radius = 2.5f;
        const TreeMeshes a = build_tree_meshes(st);
        const TreeMeshes b = build_tree_meshes(st);
        REQUIRE(!a.trunk.indices.empty());
        REQUIRE(!a.crown.indices.empty());
        CHECK(a.crown.positions == b.crown.positions);
        CHECK(a.trunk.indices == b.trunk.indices);
        st.seed = 8;
        CHECK(build_tree_meshes(st).crown.positions != a.crown.positions);
        for (const auto* m : {&a.trunk, &a.crown}) {
            CHECK(m->normals.size() == m->positions.size());
            CHECK(m->colors.size() == m->positions.size());
            CHECK(outward_share(*m) > 0.97f); // back-face culling keeps the outside
        }
        // Scale: the crown reaches about the requested height and radius.
        const float top = std::max(max_y(a.crown), max_y(a.trunk));
        CHECK(top > 0.85f * 8.0f);
        CHECK(top < 1.15f * 8.0f);
        CHECK(max_radius(a.crown) > 0.8f * 2.5f);
        CHECK(max_radius(a.crown) < 1.6f * 2.5f);
        // Cheap enough for dozens of trees: a few thousand triangles each.
        const std::size_t tris = (a.trunk.indices.size() + a.crown.indices.size()) / 3;
        MESSAGE("triangles: " << tris);
        CHECK(tris < 4000);
    }
}

TEST_CASE("trees: TreeComponent builds transient trunk and crown meshes and rebuilds on change (ADR-0243)") {
    procgen::register_components();
    scene::Scene s;
    const scene::Entity tree = s.create("Tree");
    auto& tc = s.world().add<TreeComponent>(tree);
    Uuid leaves, bark;
    REQUIRE(Uuid::parse("a3e1f0c2-6b7d-4e58-9c14-2f8b5d7e0a32", leaves));
    REQUIRE(Uuid::parse("a3e1f0c2-6b7d-4e58-9c14-2f8b5d7e0a33", bark));
    tc.leaf_material = leaves;
    tc.bark_material = bark;
    tc.cast_shadows = false;

    const auto parts = [&] {
        std::vector<scene::Entity> out;
        for (const scene::Entity c : s.children(tree))
            if (s.world().get<scene::TransientComponent>(c) && s.world().get<scene::ProceduralMeshComponent>(c)) out.push_back(c);
        return out;
    };
    CHECK(build_trees(s) == 1);
    auto kids = parts();
    REQUIRE(kids.size() == 2);
    bool saw_leaves = false, saw_bark = false;
    for (const scene::Entity k : kids) {
        const auto* mr = s.world().get<scene::MeshRendererComponent>(k);
        REQUIRE(mr);
        CHECK_FALSE(mr->cast_shadows);
        saw_leaves |= mr->material_asset == leaves;
        saw_bark |= mr->material_asset == bark;
        CHECK(s.world().get<scene::ProceduralMeshComponent>(k)->mesh);
    }
    CHECK(saw_leaves);
    CHECK(saw_bark);
    CHECK(build_trees(s) == 0); // unchanged: no rebuild

    s.world().get<TreeComponent>(tree)->kind = TreeKind::Conifer;
    CHECK(build_trees(s) == 1);
    CHECK(parts().size() == 2); // old meshes replaced, not duplicated

    // Saved scenes keep the component but not the generated meshes; loading rebuilds them.
    const auto saved = s.save();
    scene::Scene copy;
    REQUIRE(copy.load(saved).ok());
    scene::Entity loaded{};
    copy.world().each<TreeComponent>([&](scene::Entity e, TreeComponent& c) {
        loaded = e;
        CHECK(c.kind == TreeKind::Conifer);
        CHECK(c.leaf_material == leaves);
    });
    REQUIRE(loaded != scene::Entity{});
    CHECK(copy.children(loaded).empty());
    CHECK(build_trees(copy) == 1);
    CHECK(copy.children(loaded).size() == 2);
}

TEST_CASE("trees: branched kind grows a branch hierarchy with double-sided leaves (ADR-0959)") {
    TreeSettings st;
    st.kind = TreeKind::Branched;
    st.seed = 7;
    st.height = 8.0f;
    st.crown_radius = 2.5f;
    const TreeMeshes a = build_tree_meshes(st);
    const TreeMeshes b = build_tree_meshes(st);
    REQUIRE(!a.trunk.indices.empty());
    REQUIRE(!a.crown.indices.empty());
    CHECK(a.crown.positions == b.crown.positions);
    CHECK(a.trunk.positions == b.trunk.positions);
    st.seed = 8;
    CHECK(build_tree_meshes(st).trunk.positions != a.trunk.positions);
    for (const auto* m : {&a.trunk, &a.crown}) {
        CHECK(m->normals.size() == m->positions.size());
        CHECK(m->colors.size() == m->positions.size());
        for (const auto& p : m->positions) CHECK(std::isfinite(p.x + p.y + p.z));
    }
    CHECK(outward_share(a.trunk) > 0.97f);
    // Leaves are quads drawn on both sides: 4 triangles and 8 vertices each.
    CHECK(a.crown.indices.size() % 12 == 0);
    const std::size_t leaves = a.crown.indices.size() / 12;
    MESSAGE("leaves " << leaves << ", bark triangles " << a.trunk.indices.size() / 3);
    CHECK(leaves > 400);
    const float top = std::max(max_y(a.crown), max_y(a.trunk));
    CHECK(top > 0.8f * 8.0f);
    CHECK(top < 1.25f * 8.0f);
    CHECK(max_radius(a.crown) > 0.8f * 2.5f);
    CHECK(max_radius(a.crown) < 1.8f * 2.5f);
    const std::size_t tris = (a.trunk.indices.size() + a.crown.indices.size()) / 3;
    MESSAGE("triangles: " << tris);
    CHECK(tris < 30000);
}

TEST_CASE("trees: grass kind builds a small double-sided tuft with darker roots (ADR-0969)") {
    TreeSettings st;
    st.kind = TreeKind::Grass;
    st.seed = 3;
    st.height = 0.5f;
    st.crown_radius = 0.2f;
    const TreeMeshes a = build_tree_meshes(st);
    CHECK(a.trunk.indices.empty());
    REQUIRE(!a.crown.indices.empty());
    CHECK(a.crown.positions == build_tree_meshes(st).crown.positions);
    st.seed = 4;
    CHECK(build_tree_meshes(st).crown.positions != a.crown.positions);
    CHECK(a.crown.normals.size() == a.crown.positions.size());
    CHECK(a.crown.colors.size() == a.crown.positions.size());
    float lo = 1e9f;
    std::uint32_t root_g = 0, tip_g = 0;
    for (std::size_t i = 0; i < a.crown.positions.size(); ++i) {
        const Vec3 p = a.crown.positions[i];
        CHECK(std::isfinite(p.x + p.y + p.z));
        lo = std::min(lo, p.y);
        CHECK(a.crown.normals[i].y > 0.0f); // both sides lean up: soft clump shading
        const std::uint32_t g = (a.crown.colors[i] >> 8) & 0xffu;
        if (p.y < 0.02f) root_g = std::max(root_g, g);
        if (p.y > 0.3f) tip_g = std::max(tip_g, g);
    }
    CHECK(lo == doctest::Approx(0.0f).epsilon(1e-4)); // rooted at the owner's origin
    CHECK(max_y(a.crown) > 0.4f);
    CHECK(max_y(a.crown) <= 0.5f + 1e-4f);
    CHECK(max_radius(a.crown) > 0.1f);
    CHECK(max_radius(a.crown) < 0.45f);
    CHECK(root_g < tip_g);
    // Cheap enough to scatter by the ten thousand.
    const std::size_t tris = a.crown.indices.size() / 3;
    MESSAGE("grass triangles: " << tris);
    CHECK(tris <= 256);
    // Every blade triangle is drawn from both sides, with opposite winding.
    CHECK(tris % 2 == 0);
}

TEST_CASE("trees: single_mesh builds one merged mesh on the tree entity for foliage species (ADR-0962)") {
    procgen::register_components();
    scene::Scene s;
    const scene::Entity tree = s.create("Tree");
    auto& tc = s.world().add<TreeComponent>(tree);
    tc.kind = TreeKind::Branched;
    tc.single_mesh = true;
    Uuid leaves;
    REQUIRE(Uuid::parse("a3e1f0c2-6b7d-4e58-9c14-2f8b5d7e0a32", leaves));
    tc.leaf_material = leaves;
    CHECK(build_trees(s) == 1);
    CHECK(s.children(tree).empty());
    const auto* pm = s.world().get<scene::ProceduralMeshComponent>(tree);
    const auto* mr = s.world().get<scene::MeshRendererComponent>(tree);
    REQUIRE(pm);
    REQUIRE(pm->mesh);
    REQUIRE(mr);
    CHECK(mr->material_asset == leaves);
    CHECK(mr->primitive.empty());
    // Same triangles as the trunk and crown together, every index in range, colours per vertex.
    const TreeMeshes parts = build_tree_meshes(s.world().get<TreeComponent>(tree)->settings());
    CHECK(pm->mesh->indices.size() == parts.trunk.indices.size() + parts.crown.indices.size());
    CHECK(pm->mesh->positions.size() == parts.trunk.positions.size() + parts.crown.positions.size());
    CHECK(pm->mesh->colors.size() == pm->mesh->positions.size());
    CHECK(*std::max_element(pm->mesh->indices.begin(), pm->mesh->indices.end()) < pm->mesh->positions.size());
    CHECK(pm->mesh->bounds.max.y > 3.0f);
    CHECK(build_trees(s) == 0);

    // Turning it off goes back to the two child parts and drops the merged mesh.
    s.world().get<TreeComponent>(tree)->single_mesh = false;
    CHECK(build_trees(s) == 1);
    CHECK(s.children(tree).size() == 2);
    CHECK_FALSE(s.world().has<scene::ProceduralMeshComponent>(tree));
    // And on again: the children go.
    s.world().get<TreeComponent>(tree)->single_mesh = true;
    CHECK(build_trees(s) == 1);
    CHECK(s.children(tree).empty());
    CHECK(s.world().has<scene::ProceduralMeshComponent>(tree));
}
