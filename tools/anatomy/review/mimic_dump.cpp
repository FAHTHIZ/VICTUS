// MIMIC review dump (developer tool, not built by CMake; see README.md).
// Each argument is NAME=SPEC, where SPEC is a .gbody file path, "seed:N", "preset:ID" or
// slider settings "frame=0.5,waist=-4". Writes OUT_DIR/NAME.bin: u32 vertex count, u32 index
// count, float32 xyz positions, u32 triangle indices.
#include "gamut/anatomy/mimic.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

using namespace gamut::anatomy;
namespace mm = gamut::anatomy::mimic;

static bool dump(const Body& b, const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const auto nv = std::uint32_t(b.positions.size()), ni = std::uint32_t(b.indices.size());
    std::fwrite(&nv, 4, 1, f);
    std::fwrite(&ni, 4, 1, f);
    std::fwrite(b.positions.data(), 12, nv, f);
    std::fwrite(b.indices.data(), 4, ni, f);
    return std::fclose(f) == 0;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: mimic_dump OUT_DIR NAME=SPEC...\n");
        return 2;
    }
    const std::string out = argv[1];
    mm::prepare_sliders();
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        const auto eq = arg.find('=');
        if (eq == std::string::npos) return std::fprintf(stderr, "bad argument '%s'\n", argv[i]), 2;
        const std::string name = arg.substr(0, eq), spec = arg.substr(eq + 1);
        mm::Design d;
        if (spec.starts_with("seed:")) {
            d = mm::random(std::strtoull(spec.c_str() + 5, nullptr, 10));
        } else if (spec.starts_with("preset:")) {
            const mm::Preset* p = mm::find_preset(spec.substr(7));
            if (!p) return std::fprintf(stderr, "unknown preset '%s'\n", spec.c_str() + 7), 2;
            d = p->design;
        } else if (spec.ends_with(".gbody")) {
            std::ifstream in(spec);
            const std::string text{std::istreambuf_iterator<char>(in), {}};
            const auto r = mm::parse_text(text);
            for (const auto& w : r.warnings) std::fprintf(stderr, "%s: %s\n", spec.c_str(), w.c_str());
            d = r.design;
        } else {
            std::size_t at = 0;
            while (at < spec.size()) {
                const std::size_t comma = std::min(spec.find(',', at), spec.size());
                const std::string kv = spec.substr(at, comma - at);
                const auto e = kv.find('=');
                const int si = e == std::string::npos ? -1 : mm::slider_index(kv.substr(0, e));
                if (si < 0) return std::fprintf(stderr, "unknown slider in '%s'\n", kv.c_str()), 2;
                d.sliders.value[std::size_t(si)] = std::strtof(kv.c_str() + e + 1, nullptr);
                at = comma + 1;
            }
        }
        if (!dump(mm::generate(d.resolve()), out + "/" + name + ".bin")) return std::fprintf(stderr, "cannot write %s\n", name.c_str()), 1;
    }
    return 0;
}
