// SPDX-License-Identifier: Apache-2.0
// VICTUS MIMIC human generator (ADR-0423): MakeHuman-compatible parametric humans.
//
// MakeHuman builds every character from one base mesh (hm08) plus weighted *targets*: sparse
// per-vertex offsets authored by artists. Macro sliders (gender, age, muscle, weight, ethnicity)
// blend a family of whole-body targets with MakeHuman's documented weighting, and detail
// modifiers (nose, ears, lips, eyes, chin, cheeks, head shape ...) add one of two targets
// depending on the slider's sign. This module re-implements that model in C++ under Apache-2.0
// and reads MakeHuman's own CC0 asset formats, so characters saved by MakeHuman or MPFB2
// (`.mhm`), targets made with MakeTarget (`.target`) and the vendored CC0 library in
// third_party/makehuman all work. No MakeHuman program code (AGPL-3.0) is used.
//
// Unlike BodyShape (ADR-0352), which rescales joints at run time on any humanoid rig, this
// changes the actual surface: muscle definition, belly, cheekbones, nose bridge, lips. It works
// on meshes with the hm08 vertex order (the MakeHuman base mesh and anything exported from it
// without re-topology).
#pragma once
#include "victus/core/fs.hpp"
#include "victus/core/math.hpp"
#include "victus/core/result.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace victus::human {

// ---- targets -----------------------------------------------------------------------------------

// A sparse vertex offset set (MakeHuman `.target`: "index dx dy dz" lines, '#' comments).
struct Target {
    std::vector<std::uint32_t> index;
    std::vector<math::Vec3> delta; // same length as index, in the base mesh's units (decimetres for hm08)
};

[[nodiscard]] Result<Target> parse_target(std::string_view text);
// Reads `path`, or `path` + ".gz" when only the gzip-compressed copy exists (as vendored).
[[nodiscard]] Result<Target> read_target(const fs::Path& path);

// Decompresses a gzip member (RFC 1952 with RFC 1951 deflate), checking size and CRC-32.
// `max_bytes` bounds the output against decompression bombs.
[[nodiscard]] Result<std::vector<std::uint8_t>> gunzip(std::span<const std::uint8_t> data,
                                                       std::size_t max_bytes = std::size_t{1} << 28);

// ---- macro model -------------------------------------------------------------------------------

// MakeHuman's macro sliders, each 0..1. Ethnicity weights are normalised when used.
struct Phenotype {
    float gender{0.5f}; // 0 female .. 1 male
    float age{0.5f};    // 0 = 1 year, 0.1875 = 10, 0.5 = 25, 1 = 90 years (age_years)
    float muscle{0.5f}; // 0 minimum .. 0.5 average .. 1 maximum
    float weight{0.5f}; // 0 minimum .. 0.5 average .. 1 maximum
    float african{1.0f / 3.0f};
    float asian{1.0f / 3.0f};
    float caucasian{1.0f / 3.0f};
};

[[nodiscard]] float age_years(float age) noexcept;
[[nodiscard]] float age_from_years(float years) noexcept;

// One target (file stem, e.g. "universal-male-young-maxmuscle-averageweight") and its weight.
struct WeightedTarget {
    std::string name;
    float weight{0};
};

// The macro targets and weights for a phenotype: universal-{gender}-{age}-{muscle}-{weight} and
// {race}-{gender}-{age}. Only weights above 1e-4 are listed; weights of each family sum to 1.
[[nodiscard]] std::vector<WeightedTarget> macro_targets(const Phenotype& p);

// ---- detail modifiers --------------------------------------------------------------------------

// A detail slider. Bipolar modifiers ("nose/nose-trans-down|up") take -1..1 and apply
// `min_target` below 0 and `max_target` above; unipolar ones ("head/head-oval") take 0..1.
struct Modifier {
    std::string name;  // MakeHuman's .mhm name: "<group>/<target>-<min>|<max>" or "<group>/<target>"
    std::string group; // head, nose, mouth, ...
    std::string min_target, max_target; // file stems; min_target empty for unipolar modifiers
    [[nodiscard]] bool bipolar() const noexcept { return !min_target.empty(); }
};

// Parses MakeHuman's modeling_modifiers.json. Macro groups (macrovar entries) are skipped.
[[nodiscard]] Result<std::vector<Modifier>> parse_modifiers(std::string_view json);
// Targets for one modifier value (clamped to its range); empty at 0.
[[nodiscard]] std::vector<WeightedTarget> modifier_targets(const Modifier& m, float value);

// ---- characters --------------------------------------------------------------------------------

struct HumanSpec {
    Phenotype phenotype;
    std::map<std::string, float, std::less<>> modifiers; // Modifier::name -> value
    std::string name;                                    // .mhm "name", informational
};

// Reads the modifier lines of a MakeHuman / MPFB2 `.mhm` save ("modifier <name> <value>"),
// mapping macrodetails/Gender, Age, Muscle, Weight, African, Asian and Caucasian onto the
// phenotype. Other lines (skin, clothes, proxies, poses) are ignored.
[[nodiscard]] Result<HumanSpec> parse_mhm(std::string_view text);
// Writes the spec as an `.mhm` that MakeHuman and MPFB2 load.
[[nodiscard]] std::string write_mhm(const HumanSpec& spec);

// Every target a spec needs, with weights summed per target.
[[nodiscard]] std::vector<WeightedTarget> spec_targets(const HumanSpec& spec, std::span<const Modifier> modifiers);

// Loads targets from a directory of `.target` / `.target.gz` files and keeps them cached.
class TargetLibrary {
public:
    explicit TargetLibrary(fs::Path directory);
    // The target named `stem` (no extension). NotFound when neither file exists.
    [[nodiscard]] Result<const Target*> get(std::string_view stem);
    [[nodiscard]] const fs::Path& directory() const noexcept { return dir_; }
    [[nodiscard]] std::size_t cached() const noexcept { return cache_.size(); }

private:
    fs::Path dir_;
    std::map<std::string, std::unique_ptr<Target>, std::less<>> cache_;
};

// base + sum(weight * target). Targets that index past the base report InvalidArgument.
[[nodiscard]] Result<std::vector<math::Vec3>> apply_targets(std::span<const math::Vec3> base, TargetLibrary& library,
                                                            std::span<const WeightedTarget> targets);

// ---- base mesh ---------------------------------------------------------------------------------

// A Wavefront OBJ split by group (hm08's body, helper and proxy-fitting groups). Faces keep
// their polygon size (hm08 is all quads); indices are zero-based.
struct BaseMesh {
    std::vector<math::Vec3> positions;
    std::vector<math::Vec2> uvs;
    struct Face {
        std::uint32_t first{0}, count{0}; // corners in `corners`
        std::uint32_t group{0};
    };
    struct Corner {
        std::uint32_t position{0};
        std::int32_t uv{-1};
    };
    std::vector<Face> faces;
    std::vector<Corner> corners;
    std::vector<std::string> groups;
    // Faces whose group is the body skin (hm08: "body"), not helpers, joints or proxy rigs.
    [[nodiscard]] std::vector<std::uint32_t> faces_in(std::string_view group) const;
};

[[nodiscard]] Result<BaseMesh> parse_obj(std::string_view text);
// Reads `path` or `path` + ".gz".
[[nodiscard]] Result<BaseMesh> read_obj(const fs::Path& path);
// Writes the faces of `group` (all when empty) with `positions` (same count as the base) as OBJ.
[[nodiscard]] std::string write_obj(const BaseMesh& mesh, std::span<const math::Vec3> positions,
                                    std::string_view group = {});

// Height of the body (max Y - min Y of the given vertices) in the mesh's units.
[[nodiscard]] float mesh_height(std::span<const math::Vec3> positions, std::span<const std::uint32_t> vertices);
[[nodiscard]] std::vector<std::uint32_t> face_vertices(const BaseMesh& mesh, std::span<const std::uint32_t> faces);

} // namespace victus::human
