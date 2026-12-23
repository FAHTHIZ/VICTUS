// SPDX-License-Identifier: Apache-2.0
// Writes a MIMIC relic (ADR-0674) as a skinned GLB for the Gamut Library: the recipe's body,
// look and outfit, the expression morph targets, one clip per pose preset and a single-key
// "Pose_Display" clip holding the relic's display pose (the bind pose stays the A-pose).
//
//   make_relic ID OUT.glb [texture_size=1024]
//
// Build (tools/library/build_relics.py does this):
//   g++ -std=c++23 -O2 -pthread -Iengine/anatomy/include -Iengine/core/include
//       tools/anatomy/relics/make_relic.cpp <build>/engine/anatomy/libgamut_anatomy.a <build>/engine/core/*.a
#include "gamut/anatomy/mimic.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace gamut;
using namespace gamut::anatomy;

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: make_relic ID OUT.glb [texture_size]\nrelics:");
        for (const mimic::RelicInfo& r : mimic::relics()) std::fprintf(stderr, " %.*s", int(r.id.size()), r.id.data());
        std::fprintf(stderr, "\n");
        return 2;
    }
    const std::string id = argv[1];
    const std::uint32_t size = argc > 3 ? std::uint32_t(std::strtoul(argv[3], nullptr, 10)) : 1024u;
    std::optional<Body> body = mimic::make_relic(id, size);
    if (!body) return std::fprintf(stderr, "unknown relic %s\n", id.c_str()), 2;
    std::vector<MotionClip> clips;
    if (const std::optional<Pose> P = mimic::relic_pose(*body, id)) {
        MotionClip c;
        c.name = "Pose_Display";
        c.times = {0.0f};
        c.rotations = P->rotation;
        c.root_translation = {P->translation[0]};
        clips.push_back(std::move(c));
    }
    std::string label = id;
    for (const mimic::RelicInfo& r : mimic::relics())
        if (r.id == id) label = std::string(r.label);
    const std::vector<std::uint8_t> glb = write_glb(*body, label, {}, {0.62f, 0.60f, 0.58f}, true, {}, true, {}, clips);
    FILE* f = std::fopen(argv[2], "wb");
    if (!f) return std::fprintf(stderr, "cannot write %s\n", argv[2]), 1;
    std::fwrite(glb.data(), 1, glb.size(), f);
    std::fclose(f);
    std::size_t tris = 0;
    for (const BodyPart& p : body->parts) tris += p.index_count / 3;
    std::printf("{\"id\":\"%s\",\"bytes\":%zu,\"triangles\":%zu,\"vertices\":%zu,\"parts\":%zu,\"textures\":%zu}\n", id.c_str(), glb.size(), tris,
                body->positions.size(), body->parts.size(), body->textures.size());
    return 0;
}
