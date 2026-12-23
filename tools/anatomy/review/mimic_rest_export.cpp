// SPDX-License-Identifier: Apache-2.0
// Writes the MIMIC rest template before the baked MakeHuman forefoot (ADR-0647), the input of
// tools/anatomy/bake_mimic_mh_feet.py:
//   OUT.bin  u32 positions, u32 triangles, float32 xyz per position, u32 welded triangle indices
//   OUT.json the two toe fields and foot joints
// Build: see the tool link line in docs/MIMIC.md; run: mimic_rest_export OUT
#include "mimic_internal.hpp"

#include <cstdio>
#include <string>
#include <vector>

using namespace gamut::anatomy;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: mimic_rest_export OUT\n");
        return 2;
    }
    const std::string out = argv[1];
    detail::mimic_skip_makehuman_feet();
    const detail::MimicRest r = detail::mimic_rest();
    std::vector<std::uint32_t> welded(r.tri.size());
    for (std::size_t i = 0; i < r.tri.size(); ++i)
        welded[i] = r.map[r.tri[i]];
    std::FILE* f = std::fopen((out + ".bin").c_str(), "wb");
    if (!f) return 1;
    const auto np = std::uint32_t(r.pos.size()), nt = std::uint32_t(welded.size() / 3);
    std::fwrite(&np, 4, 1, f);
    std::fwrite(&nt, 4, 1, f);
    for (const auto& p : r.pos) {
        const float v[3] = {p.x, p.y, p.z};
        std::fwrite(v, 4, 3, f);
    }
    std::fwrite(welded.data(), 4, welded.size(), f);
    std::fclose(f);
    std::FILE* j = std::fopen((out + ".json").c_str(), "w");
    if (!j) return 1;
    std::fprintf(j, "{\"positions\":%u,\"toes\":[", np);
    for (std::size_t s = 0; s < 2; ++s) {
        const detail::ToeField& F = r.toes[s];
        const auto& fj = r.foot_joint[s];
        std::fprintf(j,
                     "%s{\"ok\":%d,\"foot\":[%.7g,%.7g,%.7g],\"mtp\":[%.7g,%.7g,%.7g],\"f\":[%.7g,%.7g,%.7g],\"l\":[%."
                     "7g,%.7g,%.7g],\"edge\":[",
                     s ? "," : "", int(F.ok), fj.x, fj.y, fj.z, F.mtp.x, F.mtp.y, F.mtp.z, F.f.x, F.f.y, F.f.z, F.l.x,
                     F.l.y, F.l.z);
        for (std::size_t k = 0; k < 6; ++k)
            std::fprintf(j, "%s%.7g", k ? "," : "", F.edge[k]);
        std::fprintf(j, "],\"tip\":[");
        for (std::size_t k = 0; k < 5; ++k)
            std::fprintf(j, "%s%.7g", k ? "," : "", F.tip_at(0.5f * (F.edge[k] + F.edge[k + 1])));
        std::fprintf(j, "],\"web\":[");
        for (std::size_t k = 0; k < 4; ++k)
            std::fprintf(j, "%s%.7g", k ? "," : "", F.web_at(F.edge[k + 1]));
        std::fprintf(j, "]}");
    }
    std::fprintf(j, "]}\n");
    std::fclose(j);
    return 0;
}
