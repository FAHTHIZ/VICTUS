// SPDX-License-Identifier: Apache-2.0
// Gamut MIMIC human generator (ADR-0423): MakeHuman-compatible parametric humans.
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
#include "gamut/core/fs.hpp"
#include "gamut/core/math.hpp"
#include "gamut/core/result.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gamut::human {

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
    // The remaining MakeHuman macros (ADR-0428), all 0 .. 0.5 average .. 1.
    float height{0.5f};          // macrodetails-height/Height: short .. tall for the age
    float proportions{0.5f};     // macrodetails-proportions/BodyProportions: uncommon .. regular .. ideal
    float breast_size{0.5f};     // breast/BreastSize: cup size (female targets)
    float breast_firmness{0.5f}; // breast/BreastFirmness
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

// Parses MakeHuman's modeling_modifiers.json. Macro groups (macrovar entries) are skipped: the
// macros are Phenotype fields, weighted by macro_targets.
[[nodiscard]] Result<std::vector<Modifier>> parse_modifiers(std::string_view json);
// Targets for one modifier value (clamped to its range); empty at 0.
[[nodiscard]] std::vector<WeightedTarget> modifier_targets(const Modifier& m, float value);

// ---- skin complexion (ADR-0584) -----------------------------------------------------------------

// Skin colour from its optical causes, relative to a base tone (the ancestry mix): epidermal
// melanin (brown-black eumelanin mixed with red-yellow pheomelanin) over a dermis whose colour
// comes from oxygenated and deoxygenated hemoglobin. Adapted from Humanoit's spectral skin model
// (MIT, third_party/humanoit): 31 spectral bands from 400 to 700 nm through Beer-Lambert
// absorption, then CIE XYZ and linear sRGB. The defaults reproduce the base tone exactly.
struct SkinComplexion {
    float melanin{0.0f};       // -1 lighter .. 0 base tone .. 1 deeper (epidermal melanin)
    float pheomelanin{0.18f};  // 0 brown-black .. 1 red-yellow melanin mix
    float epidermis_mm{0.08f}; // 0.035 .. 0.16 effective pigment layer thickness
    float blood{0.35f};        // 0 .. 1 hemoglobin volume (0.35 typical, 1 flushed)
    float oxygenation{0.76f};  // 0 venous .. 1 fully oxygenated blood
    float warmth{0.0f};        // -1 cool .. 1 warm undertone
    float olive{0.0f};         // -1 pink .. 1 olive undertone

    [[nodiscard]] bool operator==(const SkinComplexion&) const noexcept = default;
};

// Every field clamped to its range; non-finite values take the default.
[[nodiscard]] SkinComplexion clamp_complexion(const SkinComplexion& c) noexcept;
// Linear sRGB of the modelled skin under an equal-energy illuminant (no base tone), each channel
// clamped to 0..1. Absolute values are approximate; complexion_gain uses only ratios.
[[nodiscard]] math::Vec3 skin_reflectance(float melanin_fraction, float pheomelanin, float epidermis_mm, float blood_fraction,
                                          float oxygenation) noexcept;
// Per-channel multiplier for a base tone whose sRGB red channel is `base_red_srgb` (0..1). The
// reference skin of that tone is modelled, so the gain is (1, 1, 1) at the defaults.
[[nodiscard]] math::Vec3 complexion_gain(const SkinComplexion& c, float base_red_srgb) noexcept;
// `base_linear` (linear RGB albedo) with the complexion applied, clamped to 0..1.
[[nodiscard]] math::Vec3 apply_complexion(math::Vec3 base_linear, const SkinComplexion& c) noexcept;

// ---- characters --------------------------------------------------------------------------------

struct HumanSpec {
    Phenotype phenotype;
    SkinComplexion skin; // .mhm "skinComplexion <field> <value>" lines (a Gamut extension)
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

// Reads a text file, or its gzip-compressed `path` + ".gz" copy (the vendored layout).
[[nodiscard]] Result<std::string> read_text_maybe_gz(const fs::Path& path);

// ---- face units (ADR-0427) ----------------------------------------------------------------------
// The 52 ARKit face shapes ("browDownLeft" ... "tongueOut"), in ARKit's documented order, as
// sculpted on hm08 by the CC0 "Faceunits 01" MakeHuman asset pack.
[[nodiscard]] std::span<const char* const> arkit_face_units();
struct FaceUnit {
    std::string name;
    Target target; // hm08 units (decimetres), like the modelling targets
};
// Reads `<makehuman_dir>/faceunits/<name>.target[.gz]` for every ARKit face unit.
[[nodiscard]] Result<std::vector<FaceUnit>> read_face_units(const fs::Path& makehuman_dir);

// ---- rig ---------------------------------------------------------------------------------------
//
// MakeHuman's reference skeleton (`default.mhskel`, 163 bones) places every joint at the mean of
// a vertex group, so it fits any shape made from targets; `default_weights.mhw` holds its skin
// weights. rig_human uses both to turn a shaped hm08 body into a Gamut Humanoid: the same
// 60-joint layout, names, rest pose (A-pose, arms 40 degrees from vertical) and joint frames as
// the shipped Mannequin M character (Mannequin F until ADR-0689) (tools/characters/fit.py, ADR-0179), so every Humanoid
// animation plays on it.

struct Rig {
    struct Bone {
        std::string name;
        std::string head, tail; // joint names
        std::int32_t parent{-1};
    };
    std::vector<Bone> bones;    // parents before children
    std::map<std::string, std::vector<std::uint32_t>, std::less<>> joints;
    std::vector<std::vector<std::pair<std::uint32_t, float>>> weights; // per bone
    [[nodiscard]] std::int32_t find(std::string_view bone) const noexcept;
    // Mean of the joint's vertex group (zero when unknown or out of range).
    [[nodiscard]] math::Vec3 joint_position(std::span<const math::Vec3> v, std::string_view joint) const noexcept;
};

[[nodiscard]] Result<Rig> parse_rig(std::string_view mhskel_json, std::string_view mhw_json);
// Reads `dir`/default.mhskel and `dir`/default_weights.mhw (or their .gz copies).
[[nodiscard]] Result<Rig> read_rig(const fs::Path& dir);

// Linear blend skinning with MakeHuman/BVH semantics: `rotations` (one per bone, identity when
// shorter) are world-aligned local rotations; a bone turns its subtree about its head joint.
[[nodiscard]] std::vector<math::Vec3> pose_mesh(std::span<const math::Vec3> rest, const Rig& rig,
                                                std::span<const math::Quat> rotations);

// One Gamut Humanoid joint in glTF space (metres, Y up, +Z forward, feet on y = 0).
struct HumanoidJoint {
    std::string name;
    std::int32_t parent{-1};
    math::Vec3 head, tail;
    math::Quat rest; // world rest rotation: local +Y along head->tail, zero roll
};

// The Gamut Humanoid layout as (name, parent) pairs: 21 core joints, twist and finger joints,
// Jaw and eyes (60 joints).
[[nodiscard]] std::vector<std::pair<std::string, std::int32_t>> humanoid_layout();

struct RiggedHuman {
    std::vector<math::Vec3> positions; // every base vertex, glTF space
    std::vector<HumanoidJoint> joints;  // humanoid_layout() order
    std::vector<std::array<std::uint16_t, 4>> skin_joints;
    std::vector<std::array<float, 4>> skin_weights; // sum to 1
    float scale{0.1f}; // base mesh units -> metres
};

struct RigOptions {
    float height{0.0f}; // metres from soles to the top of the head; 0 keeps MakeHuman's size
    bool a_pose{true};  // straighten the arms and close the stance like the shipped characters
};

// ---- proxies ------------------------------------------------------------------------------------
//
// A MakeHuman proxy (`.mhclo`: eyes, eyebrows, eyelashes, teeth, hair, clothes) binds each of its
// vertices to a base-mesh triangle with barycentric weights plus an offset scaled by the body's
// size along each axis, so it follows any shape (and pose) of the base.

struct Proxy {
    std::string name, obj_file;
    std::vector<std::array<std::uint32_t, 3>> refs;
    std::vector<math::Vec3> weights, offsets;
    struct Scale {
        std::uint32_t a{0}, b{0};
        float reference{0}; // |a - b| along the axis on the original base; 0 = unscaled
    };
    std::array<Scale, 3> scale; // x, y, z
};

[[nodiscard]] Result<Proxy> parse_mhclo(std::string_view text);
// Proxy vertex positions on `base` (any shape or pose of hm08). Refs past `base` give an error.
[[nodiscard]] Result<std::vector<math::Vec3>> fit_proxy(const Proxy& proxy, std::span<const math::Vec3> base);
// Skin weights for the proxy: the barycentric blend of its triangle's weights, top four kept.
void proxy_skin(const Proxy& proxy, const struct RiggedHuman& human, std::vector<std::array<std::uint16_t, 4>>& joints,
                std::vector<std::array<float, 4>>& weights);

// `shaped` is the hm08 base after targets (apply_targets). Fails on a mesh or rig that does not
// match hm08.
[[nodiscard]] Result<RiggedHuman> rig_human(std::span<const math::Vec3> shaped, const BaseMesh& mesh, const Rig& rig,
                                            const RigOptions& options = {});

} // namespace gamut::human
