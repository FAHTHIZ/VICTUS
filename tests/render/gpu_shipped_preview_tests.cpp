// SPDX-License-Identifier: Apache-2.0
// Shipped-texture preview (ADR-0501): with AssetDatabase::set_shipped_preview the editor and
// `victus run` upload the textures an export ships, so GPU texture memory matches the game.
#include "gpu_fixture.hpp"
#include "victus/assets/database.hpp"
#include "victus/assets/material.hpp"
#include "victus/assets/shipped_textures.hpp"
#include "victus/render/image.hpp"
#include "victus/runtime/scene_rendering.hpp"

#include <filesystem>

using namespace victus;
using victus::test::gpu;
namespace sfs = std::filesystem;

namespace {
struct PreviewProject {
    sfs::path root;
    std::unique_ptr<assets::AssetDatabase> db;
    Uuid wall, sprite;
};

PreviewProject make_project() {
    PreviewProject p;
    p.root = sfs::temp_directory_path() / ("victus_preview_" + Uuid::generate().to_string().substr(0, 8));
    sfs::create_directories(p.root / "assets" / "textures");
    sfs::create_directories(p.root / "assets" / "materials");
    const auto img = render::make_checker(256, 16, 0xff2040c0u, 0xffc0a020u);
    REQUIRE(render::save_png(p.root / "assets" / "textures" / "wall.png", img).ok());   // a linear material's
    REQUIRE(render::save_png(p.root / "assets" / "textures" / "sprite.png", img).ok()); // no material: stays exact
    auto db = assets::AssetDatabase::open(p.root);
    REQUIRE(db.ok());
    p.db = std::move(*db);
    REQUIRE(p.db->import_all().failed == 0);
    p.wall = p.db->find_path("textures/wall.png")->uuid;
    p.sprite = p.db->find_path("textures/sprite.png")->uuid;
    assets::MaterialAsset m;
    m.base_color_texture = p.wall;
    REQUIRE(assets::save_material_file(p.root / "assets" / "materials" / "wall.vmat", m).ok());
    (void)p.db->refresh();
    return p;
}

// GPU texture bytes one texture adds when `cache` uploads it.
std::uint64_t upload_cost(runtime::GpuAssetCache& cache, const Uuid& id) {
    const std::uint64_t before = gpu().ctx->device().stats().texture_bytes;
    REQUIRE(cache.texture(id).ok());
    return gpu().ctx->device().stats().texture_bytes - before;
}
} // namespace

TEST_CASE("gpu shipped preview: Studio's texture memory matches the desktop export's (ADR-0501)") {
    VICTUS_REQUIRE_GPU_OR_SKIP();
    PreviewProject p = make_project();
    if (!gpu().ctx->device().capabilities().bc_compression) {
        MESSAGE("device samples no BC7: the preview's memory saving is not measurable here");
        return;
    }

    // The cooked (editor) form: a full RGBA8 mip chain.
    std::uint64_t cooked_wall = 0, cooked_sprite = 0;
    {
        runtime::GpuAssetCache cache(*gpu().ctx, p.db.get());
        cooked_wall = upload_cost(cache, p.wall);
        cooked_sprite = upload_cost(cache, p.sprite);
        CHECK(cache.compressed_texture_count() == 0);
    }
    CHECK(cooked_wall >= 256u * 256u * 4u);

    auto shipped = assets::ShippedTextures::create(*p.db, "desktop");
    REQUIRE(shipped.ok());
    p.db->set_shipped_preview(*shipped);
    std::uint64_t preview_wall = 0, preview_sprite = 0;
    {
        runtime::GpuAssetCache cache(*gpu().ctx, p.db.get());
        preview_wall = upload_cost(cache, p.wall);
        preview_sprite = upload_cost(cache, p.sprite);
        CHECK(cache.compressed_texture_count() == 1); // the 3D-surface texture uploads BC7
    }
    MESSAGE("wall: cooked " << cooked_wall << " B, as shipped for desktop " << preview_wall << " B");
    CHECK(preview_wall * 3 < cooked_wall); // BC7 is 1 byte per texel against RGBA8's 4
    CHECK(preview_sprite == cooked_sprite); // sprites and UI ship exact
    const auto stats = (*shipped)->stats();
    CHECK(stats.encoded == 1);
    CHECK(stats.changed == 1);

    // What the exported game uploads: the exporter's bytes (ShippedTextures::ship, from the cache
    // the preview filled) cost exactly what the preview cost.
    const assets::AssetRecord* rec = p.db->find(p.wall);
    REQUIRE(rec);
    auto cooked = fs::read_binary(p.db->cooked_path(p.wall));
    REQUIRE(cooked.ok());
    bool from_cache = false;
    auto exported = (*shipped)->ship(*rec, *cooked, nullptr, &from_cache);
    REQUIRE(exported.ok());
    CHECK(from_cache);
    auto texture = assets::deserialize_texture(*exported);
    REQUIRE(texture.ok());
    const std::uint64_t before = gpu().ctx->device().stats().texture_bytes;
    auto handle = runtime::upload_cooked_texture(*gpu().ctx, *texture);
    REQUIRE(handle.ok());
    CHECK(gpu().ctx->device().stats().texture_bytes - before == preview_wall);
    gpu().ctx->device().destroy(*handle);

    // Off again: the cooked data.
    p.db->set_shipped_preview(nullptr);
    runtime::GpuAssetCache cache(*gpu().ctx, p.db.get());
    CHECK(upload_cost(cache, p.wall) == cooked_wall);
    std::error_code ec;
    sfs::remove_all(p.root, ec);
}
