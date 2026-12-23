// MIMIC soft tissue (ADR-0625): secondary motion of flesh on a skinned Gamut Anatomy body.
//
// Spring-decomposed skinning (after Akyuerek & Sahillioglu 2025): each tissue region places a
// few spring "handles" on the skin; every frame the handles chase their skinned positions as
// damped oscillators at a fixed internal rate, and their lag is spread over the region's vertices
// with smooth weights, scaled by how much soft tissue lies over the bone there. The cost depends
// on the handle count, not the mesh resolution, and the result is added after skinning, so it
// works with any animation, identity or LOD (LODs share vertices).
//
// Regions are data: which joints' skin they cover, a tissue-depth window, stiffness (frequency),
// damping, offset and compression limits and a handle count. Nothing here knows body-part names;
// the default profile is a text file like any other. Profiles are conservative and
// non-sexualised by default: every region uses the same modest response unless a profile
// author opts in to more.
#pragma once

#include "gamut/anatomy/anatomy.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gamut::anatomy::tissue {

enum class Quality : std::uint8_t { Off, Low, Medium, High };
[[nodiscard]] std::string_view quality_name(Quality q) noexcept;

struct Region {
    std::string name;                // free text ("abdomen", "tail_base")
    std::vector<std::string> joints; // skin weighted to these joints belongs to the region
    float min_weight{0.35f};         // summed weight of `joints` where the region starts (feathered to 1)
    float depth_min{0.02f};          // metres of tissue over the nearest bone where motion starts ...
    float depth_max{0.07f};          // ... and where it is full
    float frequency_hz{3.0f};        // spring stiffness as natural frequency, 0.5 .. 12
    float damping{0.35f};            // damping ratio, 0.05 .. 2 (1 = critical)
    float max_offset{0.015f};        // metres a handle may lag its skinned position
    float compression{0.35f};        // inward travel along the normal, as a fraction of max_offset
    float sag{0.0f};                 // metres the tissue hangs under gravity, 0 .. 0.05: posed so its
                                     // rest "down" turns away from gravity, it settles this far
                                     // toward the new down (the rest mesh already holds its sag)
    float mass{0.6f};                // share of a bone speed change the tissue lags by, 0 .. 2
    std::uint32_t handles{6};        // springs at Medium quality (Low halves, High doubles)
};

struct Profile {
    std::string name{"custom"};
    Quality quality{Quality::Medium};
    float budget_ms{0.5f};          // per character and frame; see Simulator::over_budget
    std::uint32_t max_handles{128}; // hard cap across regions (memory and time)
    float teleport_distance{0.5f};  // a handle target jumping farther than this in one step resets
    math::Vec3 gravity{0, -1, 0};   // world down at 1 g (scale for low gravity; zero disables sag)
    std::vector<Region> regions;
};

// The conservative default for the starter layout (abdomen, gluteal, thighs, upper arms, chest,
// calves, cheeks), as text in `default_profile_text()`.
[[nodiscard]] Profile default_profile();
[[nodiscard]] std::string_view default_profile_text() noexcept;

// Text form: "tissue_profile 1", then "name", "quality", "budget_ms", "max_handles",
// "teleport_distance" lines and "region <name>" ... "end" blocks with one "key value..." per line
// (keys as in Region). '#' starts a comment.
[[nodiscard]] std::string to_text(const Profile& profile);
struct ProfileResult {
    std::optional<Profile> profile;
    std::string error; // "line 7: unknown key 'stifness'"
};
[[nodiscard]] ProfileResult parse_profile(std::string_view text);

struct Stats {
    std::uint32_t handles{0};     // simulated springs
    std::uint32_t vertices{0};    // vertices that can move
    std::uint32_t substeps{0};    // internal steps in the last step()
    std::size_t memory_bytes{0};  // simulator state and bindings
    double last_ms{0};            // wall time of the last step()
    std::uint32_t over_budget{0}; // consecutive steps above Profile::budget_ms
    bool reset{false};            // the last step() reset (first step, reset() or a teleport)
};

class Simulator {
  public:
    // Binds `profile` to `body` (any identity; joints are matched by name, unknown names are
    // ignored). About a millisecond for a MIMIC body; rebuild when the body changes.
    Simulator(const Body& body, const Profile& profile);

    // Advances by `dt` seconds. `positions` (and `normals`, for the compression limit) are the
    // body's skinned vertices for this frame; tissue offsets are added to `positions` in place.
    // Internal steps run at a fixed rate with the skinned targets interpolated across the frame,
    // so the motion does not depend on the frame rate. The first step after construction or
    // reset() only records the targets.
    void step(float dt, std::span<math::Vec3> positions, std::span<const math::Vec3> normals = {});
    // Forget all motion (cuts, teleports, respawns); the next step starts at rest.
    void reset() noexcept;
    // Distance and significance throttling: 0 fades the tissue out over a quarter second and then
    // stops simulating; 1 is full. Values in between scale the response.
    void set_significance(float s) noexcept;
    void set_quality(Quality q);

    [[nodiscard]] const Stats& stats() const noexcept { return stats_; }
    [[nodiscard]] const Profile& profile() const noexcept { return profile_; }
    // Tissue amount (0 .. 1) per vertex, for masks in tools and tests.
    [[nodiscard]] std::vector<float> mobility() const;
    // The offset each vertex received in the last step (zero outside the regions).
    [[nodiscard]] const std::vector<math::Vec3>& offsets() const noexcept { return offset_; }

  private:
    struct Handle {
        std::uint32_t anchor; // vertex whose skinned position is the target
        std::uint32_t region;
        math::Vec3 x, v;                // offset from the target and its velocity (world space)
        std::uint32_t frame_a, frame_b; // two skin neighbours: with the anchor, its surface frame
        math::Vec3 rest_down;           // gravity in that frame at rest
    };
    struct RegionState {
        float omega, zeta, max_offset, compression, mass, sag;
    };
    void build();
    // Where gravity holds a handle's offset in this frame (zero at rest).
    [[nodiscard]] math::Vec3 sag_target(const Handle& h, std::span<const math::Vec3> positions) const noexcept;

    const Body* body_;
    Profile profile_;
    Quality quality_;
    std::vector<RegionState> regions_;
    std::vector<Handle> handles_;
    std::vector<math::Vec3> prev_target_, prev_velocity_;
    // Per moving vertex: CSR over (handle, weight), and its region-limited compression.
    std::vector<std::uint32_t> vertex_, start_, handle_of_;
    std::vector<float> weight_of_, vertex_mobility_, vertex_compression_;
    std::vector<float> mobility_all_;
    std::vector<math::Vec3> offset_;
    float accumulator_{0};
    float significance_{1}, fade_{1};
    bool primed_{false}, have_velocity_{false};
    Stats stats_;
};

} // namespace gamut::anatomy::tissue
