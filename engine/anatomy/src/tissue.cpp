// MIMIC soft tissue (ADR-0625): spring handles per region, spread over the skin after skinning.
// Original Gamut code; the method follows the idea of spring-decomposed skinning (Akyuerek and
// Sahillioglu, "Real-Time Secondary Animation with Spring Decomposed Skinning", CGF 44(5), 2025):
// simulate a few deformation handles instead of every vertex.
#include "gamut/anatomy/tissue.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <format>
#include <limits>
#include <unordered_map>

namespace gamut::anatomy::tissue {

using math::Vec3;

namespace {

constexpr std::string_view kDefaultProfile = R"(tissue_profile 1
# Conservative secondary motion for the starter layout (ADR-0625). Every region uses the same
# modest response (tissue lags 0.6 of a bone's speed change); profile authors opt in to more. Depths are metres of tissue over the bone.
name conservative
quality medium
budget_ms 0.5
max_handles 128
teleport_distance 0.5
gravity 0 -1 0

region abdomen
  joints Spine
  depth 0.025 0.08
  frequency 4.0
  damping 0.36
  max_offset 0.012
  sag 0.006
  handles 6
end
region pelvis
  joints Hips
  depth 0.03 0.09
  frequency 4.2
  damping 0.36
  max_offset 0.012
  sag 0.005
  handles 8
end
region chest
  joints Chest
  depth 0.025 0.08
  frequency 4.5
  damping 0.38
  max_offset 0.01
  sag 0.004
  handles 8
end
region thigh_l
  joints UpperLeg.L UpperLegTwist.L
  depth 0.03 0.08
  frequency 4.6
  damping 0.4
  max_offset 0.01
  sag 0.004
  handles 4
end
region thigh_r
  joints UpperLeg.R UpperLegTwist.R
  depth 0.03 0.08
  frequency 4.6
  damping 0.4
  max_offset 0.01
  sag 0.004
  handles 4
end
region calf_l
  joints LowerLeg.L
  depth 0.025 0.06
  frequency 6.0
  damping 0.45
  max_offset 0.006
  sag 0.002
  handles 2
end
region calf_r
  joints LowerLeg.R
  depth 0.025 0.06
  frequency 6.0
  damping 0.45
  max_offset 0.006
  sag 0.002
  handles 2
end
region upper_arm_l
  joints UpperArm.L UpperArmTwist.L
  depth 0.02 0.05
  frequency 5.2
  damping 0.4
  max_offset 0.008
  sag 0.004
  handles 3
end
region upper_arm_r
  joints UpperArm.R UpperArmTwist.R
  depth 0.02 0.05
  frequency 5.2
  damping 0.4
  max_offset 0.008
  sag 0.004
  handles 3
end
region jowls
  joints Jaw
  min_weight 0.4
  depth 0.012 0.035
  frequency 7.5
  damping 0.5
  max_offset 0.003
  sag 0.0015
  handles 3
end
)";

float smoothstep(float a, float b, float x) {
    if (b <= a) return x >= a ? 1.0f : 0.0f;
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

float dist_to_segment(Vec3 p, Vec3 a, Vec3 b) {
    const Vec3 ab = b - a;
    const float l2 = math::dot(ab, ab);
    const float t = l2 > 0 ? std::clamp(math::dot(p - a, ab) / l2, 0.0f, 1.0f) : 0.0f;
    return math::length(p - (a + ab * t));
}

float quality_handle_scale(Quality q) {
    switch (q) {
    case Quality::Off:
        return 0;
    case Quality::Low:
        return 0.5f;
    case Quality::Medium:
        return 1;
    case Quality::High:
        return 2;
    }
    return 1;
}
float quality_rate(Quality q) {
    switch (q) {
    case Quality::Off:
        return 0;
    case Quality::Low:
        return 60;
    case Quality::Medium:
        return 120;
    case Quality::High:
        return 240;
    }
    return 120;
}

std::string fmt_float(float v) {
    std::string s = std::format("{:.6g}", double(v));
    return s;
}

std::vector<std::string_view> split_ws(std::string_view line) {
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r'))
            ++i;
        std::size_t j = i;
        while (j < line.size() && line[j] != ' ' && line[j] != '\t' && line[j] != '\r')
            ++j;
        if (j > i) out.push_back(line.substr(i, j - i));
        i = j;
    }
    return out;
}

bool to_float(std::string_view s, float& out) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    return r.ec == std::errc{} && r.ptr == s.data() + s.size() && std::isfinite(out);
}

} // namespace

std::string_view quality_name(Quality q) noexcept {
    switch (q) {
    case Quality::Off:
        return "off";
    case Quality::Low:
        return "low";
    case Quality::Medium:
        return "medium";
    case Quality::High:
        return "high";
    }
    return "medium";
}

std::string_view default_profile_text() noexcept { return kDefaultProfile; }

Profile default_profile() { return *parse_profile(kDefaultProfile).profile; }

std::string to_text(const Profile& p) {
    std::string out = "tissue_profile 1\n";
    out += "name " + p.name + "\n";
    out += std::format("quality {}\n", quality_name(p.quality));
    out += "budget_ms " + fmt_float(p.budget_ms) + "\n";
    out += std::format("max_handles {}\n", p.max_handles);
    out += "teleport_distance " + fmt_float(p.teleport_distance) + "\n";
    out += "gravity " + fmt_float(p.gravity.x) + " " + fmt_float(p.gravity.y) + " " + fmt_float(p.gravity.z) + "\n";
    for (const Region& r : p.regions) {
        out += "\nregion " + r.name + "\n  joints";
        for (const std::string& j : r.joints)
            out += " " + j;
        out += "\n  min_weight " + fmt_float(r.min_weight);
        out += "\n  depth " + fmt_float(r.depth_min) + " " + fmt_float(r.depth_max);
        out += "\n  frequency " + fmt_float(r.frequency_hz);
        out += "\n  damping " + fmt_float(r.damping);
        out += "\n  max_offset " + fmt_float(r.max_offset);
        out += "\n  compression " + fmt_float(r.compression);
        out += "\n  mass " + fmt_float(r.mass);
        out += "\n  sag " + fmt_float(r.sag);
        out += std::format("\n  handles {}\nend\n", r.handles);
    }
    return out;
}

ProfileResult parse_profile(std::string_view text) {
    ProfileResult res;
    Profile p;
    p.regions.clear();
    Region* region = nullptr;
    bool header = false;
    std::size_t line_no = 0, at = 0;
    const auto fail = [&](std::string msg) {
        res.error = std::format("line {}: {}", line_no, msg);
        return res;
    };
    while (at <= text.size()) {
        const std::size_t nl = text.find('\n', at);
        std::string_view line = text.substr(at, nl == std::string_view::npos ? std::string_view::npos : nl - at);
        at = nl == std::string_view::npos ? text.size() + 1 : nl + 1;
        ++line_no;
        if (const std::size_t hash = line.find('#'); hash != std::string_view::npos) line = line.substr(0, hash);
        const auto f = split_ws(line);
        if (f.empty()) continue;
        const std::string_view key = f[0];
        if (!header) {
            if (key != "tissue_profile" || f.size() != 2 || f[1] != "1") return fail("expected 'tissue_profile 1'");
            header = true;
            continue;
        }
        const auto number = [&](std::size_t i, float lo, float hi, float& out) -> bool {
            return f.size() > i && to_float(f[i], out) && out >= lo && out <= hi;
        };
        if (region) {
            if (key == "end") {
                if (region->joints.empty()) return fail(std::format("region '{}' has no joints", region->name));
                region = nullptr;
            } else if (key == "joints") {
                for (std::size_t i = 1; i < f.size(); ++i)
                    region->joints.emplace_back(f[i]);
            } else if (key == "min_weight") {
                if (!number(1, 0.0f, 1.0f, region->min_weight)) return fail("min_weight needs 0 .. 1");
            } else if (key == "depth") {
                if (!number(1, 0.0f, 1.0f, region->depth_min) || !number(2, 0.0f, 1.0f, region->depth_max) ||
                    region->depth_max < region->depth_min)
                    return fail("depth needs two distances in metres, min <= max");
            } else if (key == "frequency") {
                if (!number(1, 0.5f, 12.0f, region->frequency_hz)) return fail("frequency needs 0.5 .. 12 Hz");
            } else if (key == "damping") {
                if (!number(1, 0.05f, 2.0f, region->damping)) return fail("damping needs 0.05 .. 2");
            } else if (key == "max_offset") {
                if (!number(1, 0.0f, 0.2f, region->max_offset)) return fail("max_offset needs 0 .. 0.2 m");
            } else if (key == "compression") {
                if (!number(1, 0.0f, 1.0f, region->compression)) return fail("compression needs 0 .. 1");
            } else if (key == "sag") {
                if (!number(1, 0.0f, 0.05f, region->sag)) return fail("sag needs 0 .. 0.05 m");
            } else if (key == "mass") {
                if (!number(1, 0.0f, 2.0f, region->mass)) return fail("mass needs 0 .. 2");
            } else if (key == "handles") {
                float h = 0;
                if (!number(1, 1.0f, 64.0f, h) || h != std::floor(h))
                    return fail("handles needs a whole number 1 .. 64");
                region->handles = std::uint32_t(h);
            } else {
                return fail(std::format("unknown region key '{}'", key));
            }
            continue;
        }
        if (key == "name") {
            if (f.size() < 2) return fail("name needs a value");
            p.name = std::string(f[1]);
        } else if (key == "quality") {
            if (f.size() < 2) return fail("quality needs off, low, medium or high");
            if (f[1] == "off")
                p.quality = Quality::Off;
            else if (f[1] == "low")
                p.quality = Quality::Low;
            else if (f[1] == "medium")
                p.quality = Quality::Medium;
            else if (f[1] == "high")
                p.quality = Quality::High;
            else
                return fail(std::format("unknown quality '{}'", f[1]));
        } else if (key == "budget_ms") {
            if (!number(1, 0.0f, 100.0f, p.budget_ms)) return fail("budget_ms needs 0 .. 100");
        } else if (key == "max_handles") {
            float h = 0;
            if (!number(1, 0.0f, 4096.0f, h) || h != std::floor(h))
                return fail("max_handles needs a whole number 0 .. 4096");
            p.max_handles = std::uint32_t(h);
        } else if (key == "teleport_distance") {
            if (!number(1, 0.01f, 1000.0f, p.teleport_distance)) return fail("teleport_distance needs 0.01 .. 1000 m");
        } else if (key == "gravity") {
            if (!number(1, -10.0f, 10.0f, p.gravity.x) || !number(2, -10.0f, 10.0f, p.gravity.y) ||
                !number(3, -10.0f, 10.0f, p.gravity.z) || f.size() != 4)
                return fail("gravity needs three numbers (world down at 1 g, each -10 .. 10)");
        } else if (key == "region") {
            if (f.size() != 2) return fail("region needs one name");
            p.regions.push_back(Region{});
            region = &p.regions.back();
            region->name = std::string(f[1]);
        } else {
            return fail(std::format("unknown key '{}'", key));
        }
    }
    if (!header) {
        res.error = "empty profile (expected 'tissue_profile 1')";
        return res;
    }
    if (region) {
        res.error = std::format("region '{}' is not closed with 'end'", region->name);
        return res;
    }
    res.profile = std::move(p);
    return res;
}

// ---- Simulator ---------------------------------------------------------------------------------

Simulator::Simulator(const Body& body, const Profile& profile)
    : body_(&body), profile_(profile), quality_(profile.quality) {
    build();
}

void Simulator::set_quality(Quality q) {
    if (q == quality_) return;
    quality_ = q;
    build();
}

void Simulator::build() {
    const Body& b = *body_;
    const std::size_t V = b.positions.size();
    handles_.clear();
    regions_.clear();
    vertex_.clear();
    start_.assign(1, 0);
    handle_of_.clear();
    weight_of_.clear();
    vertex_mobility_.clear();
    vertex_compression_.clear();
    mobility_all_.assign(V, 0.0f);
    offset_.assign(V, Vec3{0, 0, 0});
    primed_ = false;
    have_velocity_ = false;
    accumulator_ = 0;
    stats_ = {};
    if (quality_ == Quality::Off || V == 0) return;

    // Skin vertices (the part named "skin"; every part when none is).
    std::vector<std::uint8_t> is_skin(V, 0);
    bool found = false;
    for (const BodyPart& part : b.parts)
        if (part.name == "skin") {
            found = true;
            for (std::uint32_t i = part.first_index; i < part.first_index + part.index_count && i < b.indices.size();
                 ++i)
                if (b.indices[i] < V) is_skin[b.indices[i]] = 1;
        }
    if (!found) std::fill(is_skin.begin(), is_skin.end(), std::uint8_t(1));

    // Tissue depth: distance to the nearest bone segment of the rest skeleton.
    std::vector<std::array<Vec3, 2>> bones;
    for (const Joint& j : b.joints)
        if (j.parent >= 0) bones.push_back({b.joints[std::size_t(j.parent)].world_position, j.world_position});
    std::vector<float> depth(V, 0.0f);
    for (std::size_t v = 0; v < V; ++v) {
        if (!is_skin[v]) continue;
        float best = std::numeric_limits<float>::max();
        for (const auto& s : bones)
            best = std::min(best, dist_to_segment(b.positions[v], s[0], s[1]));
        depth[v] = bones.empty() ? 1.0f : best;
    }

    // Skin edges, plus zero-length links between vertices split at UV seams (same position), so
    // the mobility ramp below never tears the skin open.
    struct Edge {
        std::uint32_t a, b;
        float length;
    };
    std::vector<Edge> edges;
    for (const BodyPart& part : b.parts) {
        if (found && part.name != "skin") continue;
        for (std::uint32_t t = part.first_index;
             t + 2 < part.first_index + part.index_count && t + 2 < b.indices.size(); t += 3)
            for (std::uint32_t e = 0; e < 3; ++e) {
                const std::uint32_t i = b.indices[t + e], j = b.indices[t + (e + 1) % 3];
                if (i < V && j < V && i < j) edges.push_back({i, j, math::length(b.positions[i] - b.positions[j])});
            }
    }
    if (!found)
        for (std::size_t t = 0; t + 2 < b.indices.size(); t += 3)
            for (std::size_t e = 0; e < 3; ++e) {
                const std::uint32_t i = b.indices[t + e], j = b.indices[t + (e + 1) % 3];
                if (i < V && j < V && i < j) edges.push_back({i, j, math::length(b.positions[i] - b.positions[j])});
            }
    {
        std::unordered_map<std::uint64_t, std::uint32_t> at;
        const auto key = [](Vec3 p) {
            const auto q = [](float x) { return std::uint64_t(std::int64_t(std::lround(x * 1e5f)) & 0x1fffff); };
            return q(p.x) | q(p.y) << 21 | q(p.z) << 42;
        };
        for (std::uint32_t v = 0; v < V; ++v) {
            if (!is_skin[v]) continue;
            const auto [it, fresh] = at.emplace(key(b.positions[v]), v);
            if (!fresh) edges.push_back({it->second, v, 0.0f});
        }
    }
    // Mobility may rise by at most 1 per kRamp metres across the skin: a distance-transform style
    // relaxation, so painted weights that switch joints within one edge still give a smooth edge.
    constexpr float kRamp = 0.08f;
    const auto limit_slope = [&](std::vector<float>& m) {
        for (int iter = 0; iter < 256; ++iter) {
            bool changed = false;
            for (const Edge& e : edges) {
                const float step = e.length / kRamp;
                if (m[e.a] > m[e.b] + step + 1e-6f) m[e.a] = m[e.b] + step, changed = true;
                if (m[e.b] > m[e.a] + step + 1e-6f) m[e.b] = m[e.a] + step, changed = true;
            }
            if (!changed) break;
        }
    };

    std::unordered_map<std::string, int> joint_index;
    for (std::size_t j = 0; j < b.joints.size(); ++j)
        joint_index.emplace(b.joints[j].name, int(j));

    // Handle budget: scale every region's count so the total stays under max_handles.
    const float qs = quality_handle_scale(quality_);
    std::vector<std::uint32_t> wanted(profile_.regions.size());
    std::uint64_t total = 0;
    for (std::size_t r = 0; r < profile_.regions.size(); ++r) {
        wanted[r] = std::max(1u, std::uint32_t(std::lround(float(profile_.regions[r].handles) * qs)));
        total += wanted[r];
    }
    if (total > profile_.max_handles && total > 0) {
        const double k = double(profile_.max_handles) / double(total);
        for (auto& w : wanted)
            w = std::uint32_t(std::floor(double(w) * k));
    }

    // Per vertex: entries from every region, gathered then flattened.
    struct Entry {
        std::uint32_t handle;
        float weight;
    };
    std::vector<std::vector<Entry>> per_vertex(V);
    std::vector<float> mob_sum(V, 0.0f), comp_sum(V, 0.0f);
    for (std::size_t r = 0; r < profile_.regions.size(); ++r) {
        const Region& reg = profile_.regions[r];
        if (wanted[r] == 0) continue;
        std::vector<int> joints;
        for (const std::string& n : reg.joints)
            if (auto it = joint_index.find(n); it != joint_index.end()) joints.push_back(it->second);
        if (joints.empty()) continue;
        std::vector<std::uint32_t> verts;
        std::vector<float> mob;
        const float w_full = std::min(1.0f, reg.min_weight + 0.4f);
        std::vector<float> region_mob(V, 0.0f);
        for (std::size_t v = 0; v < V; ++v) {
            if (!is_skin[v]) continue;
            float w = 0;
            for (int k = 0; k < 4; ++k)
                if (b.skin_weights[v][std::size_t(k)] > 0 &&
                    std::find(joints.begin(), joints.end(), int(b.skin_joints[v][std::size_t(k)])) != joints.end())
                    w += b.skin_weights[v][std::size_t(k)];
            region_mob[v] = smoothstep(reg.min_weight, w_full, w) * smoothstep(reg.depth_min, reg.depth_max, depth[v]);
        }
        limit_slope(region_mob);
        for (std::size_t v = 0; v < V; ++v) {
            if (region_mob[v] <= 1e-3f) continue;
            verts.push_back(std::uint32_t(v));
            mob.push_back(region_mob[v]);
        }
        if (verts.empty()) continue;
        // Handles: farthest-point samples among the region's well-covered vertices, starting at the
        // vertex with the most tissue (deterministic: ties go to the lowest index).
        std::vector<std::uint32_t> core;
        for (std::size_t i = 0; i < verts.size(); ++i)
            if (mob[i] >= 0.5f) core.push_back(std::uint32_t(i));
        if (core.empty())
            for (std::size_t i = 0; i < verts.size(); ++i)
                core.push_back(std::uint32_t(i));
        std::uint32_t first = core[0];
        for (const std::uint32_t i : core)
            if (mob[i] > mob[first]) first = i;
        std::vector<std::uint32_t> picks{first};
        std::vector<float> dmin(core.size(), std::numeric_limits<float>::max());
        while (picks.size() < wanted[r] && picks.size() < core.size()) {
            const Vec3 last = b.positions[verts[picks.back()]];
            std::size_t best = 0;
            float best_d = -1;
            for (std::size_t c = 0; c < core.size(); ++c) {
                dmin[c] = std::min(dmin[c], math::length(b.positions[verts[core[c]]] - last));
                if (dmin[c] > best_d) best_d = dmin[c], best = c;
            }
            if (best_d <= 1e-4f) break;
            picks.push_back(core[best]);
        }
        // Spread: Gaussian falloff with the handle spacing as width, nearest four handles.
        float spacing = 0;
        for (std::size_t i = 0; i < picks.size(); ++i) {
            float nn = std::numeric_limits<float>::max();
            for (std::size_t k = 0; k < picks.size(); ++k)
                if (k != i)
                    nn = std::min(nn, math::length(b.positions[verts[picks[i]]] - b.positions[verts[picks[k]]]));
            if (picks.size() > 1) spacing += nn;
        }
        spacing = picks.size() > 1 ? spacing / float(picks.size()) : 0.1f;
        const float sigma = std::max(0.03f, 0.75f * spacing);
        const std::uint32_t h0 = std::uint32_t(handles_.size());
        for (const std::uint32_t pk : picks)
            handles_.push_back(Handle{verts[pk], std::uint32_t(regions_.size()), {}, {}, verts[pk], verts[pk], {}});
        const float omega = 2.0f * 3.14159265f * reg.frequency_hz;
        regions_.push_back(
            RegionState{omega, reg.damping, reg.max_offset, reg.compression * reg.max_offset, reg.mass, reg.sag});
        for (std::size_t i = 0; i < verts.size(); ++i) {
            const Vec3 p = b.positions[verts[i]];
            // The four nearest handles, plus the fifth's distance: each weight is the Gaussian
            // minus the fifth's, so a handle's weight reaches zero exactly where it drops out of
            // the nearest four and neighbouring vertices never jump (relative to the nearest, so
            // vertices far from every handle do not underflow).
            constexpr std::size_t K = 4;
            std::array<std::pair<float, std::uint32_t>, K + 1> near{};
            std::size_t n = 0;
            for (std::size_t k = 0; k < picks.size(); ++k) {
                const float d = math::length(p - b.positions[verts[picks[k]]]);
                std::size_t at;
                if (n < near.size())
                    at = n++;
                else if (d < near[K].first)
                    at = K;
                else
                    continue;
                while (at > 0 && near[at - 1].first > d) {
                    near[at] = near[at - 1];
                    --at;
                }
                near[at] = {d, std::uint32_t(k)};
            }
            const float inv_s2 = 1.0f / (sigma * sigma);
            const float d0 = n > 0 ? near[0].first * near[0].first : 0.0f;
            const float cut = n > K ? std::exp(-(near[K].first * near[K].first - d0) * inv_s2) : 0.0f;
            const std::size_t used = std::min(n, K);
            float wsum = 0;
            std::array<float, K> w{};
            for (std::size_t k = 0; k < used; ++k) {
                w[k] = std::max(0.0f, std::exp(-(near[k].first * near[k].first - d0) * inv_s2) - cut);
                wsum += w[k];
            }
            if (wsum <= 1e-12f) { // equidistant from the nearest five: share the nearest equally
                for (std::size_t k = 0; k < used; ++k)
                    w[k] = 1;
                wsum = float(used);
            }
            if (wsum <= 0) continue;
            for (std::size_t k = 0; k < used; ++k)
                per_vertex[verts[i]].push_back(Entry{h0 + near[k].second, mob[i] * w[k] / wsum});
            mob_sum[verts[i]] += mob[i];
            comp_sum[verts[i]] += mob[i] * reg.compression * reg.max_offset;
        }
    }
    for (std::size_t v = 0; v < V; ++v) {
        if (per_vertex[v].empty()) continue;
        // Overlapping regions never add up to more than one region's motion.
        const float scale = mob_sum[v] > 1.0f ? 1.0f / mob_sum[v] : 1.0f;
        vertex_.push_back(std::uint32_t(v));
        for (const Entry& e : per_vertex[v]) {
            handle_of_.push_back(e.handle);
            weight_of_.push_back(e.weight * scale);
        }
        start_.push_back(std::uint32_t(handle_of_.size()));
        vertex_mobility_.push_back(std::min(1.0f, mob_sum[v]));
        vertex_compression_.push_back(comp_sum[v] / mob_sum[v]);
        mobility_all_[v] = std::min(1.0f, mob_sum[v]);
    }
    // Surface frames for gravity: each anchor and the two skin neighbours that span the widest
    // angle (a triangle that turns with the skin; it needs no pose input).
    {
        std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> nbr;
        for (const Handle& hd : handles_)
            nbr.emplace(hd.anchor, std::vector<std::uint32_t>{});
        for (const Edge& e : edges) {
            if (e.length <= 0) continue;
            if (auto it = nbr.find(e.a); it != nbr.end()) it->second.push_back(e.b);
            if (auto it = nbr.find(e.b); it != nbr.end()) it->second.push_back(e.a);
        }
        const Vec3 g = profile_.gravity;
        for (Handle& hd : handles_) {
            const auto& n = nbr[hd.anchor];
            if (n.size() < 2) continue;
            const Vec3 p0 = b.positions[hd.anchor];
            float best = -1;
            for (std::size_t i = 0; i < n.size(); ++i)
                for (std::size_t j = i + 1; j < n.size(); ++j) {
                    const Vec3 c =
                        math::cross(math::normalize(b.positions[n[i]] - p0), math::normalize(b.positions[n[j]] - p0));
                    if (const float a = math::dot(c, c); a > best) best = a, hd.frame_a = n[i], hd.frame_b = n[j];
                }
            if (best < 1e-4f) {
                hd.frame_a = hd.frame_b = hd.anchor;
                continue;
            }
            const Vec3 e1 = math::normalize(b.positions[hd.frame_a] - p0);
            const Vec3 nn = math::normalize(math::cross(e1, b.positions[hd.frame_b] - p0));
            const Vec3 e2 = math::cross(nn, e1);
            hd.rest_down = Vec3{math::dot(e1, g), math::dot(e2, g), math::dot(nn, g)};
        }
    }
    prev_target_.assign(handles_.size(), Vec3{0, 0, 0});
    prev_velocity_.assign(handles_.size(), Vec3{0, 0, 0});
    stats_.handles = std::uint32_t(handles_.size());
    stats_.vertices = std::uint32_t(vertex_.size());
    stats_.memory_bytes =
        handles_.size() * (sizeof(Handle) + sizeof(Vec3) * 2) + regions_.size() * sizeof(RegionState) +
        (vertex_.size() + start_.size() + handle_of_.size()) * sizeof(std::uint32_t) +
        (weight_of_.size() + vertex_mobility_.size() + vertex_compression_.size() + mobility_all_.size()) *
            sizeof(float) +
        offset_.size() * sizeof(Vec3);
}

math::Vec3 Simulator::sag_target(const Handle& h, std::span<const math::Vec3> positions) const noexcept {
    const float sag = regions_[h.region].sag;
    if (sag <= 0 || h.frame_a == h.anchor) return Vec3{0, 0, 0};
    const Vec3 p0 = positions[h.anchor];
    const Vec3 a = positions[h.frame_a] - p0;
    const float la = math::length(a);
    const Vec3 c = math::cross(a, positions[h.frame_b] - p0);
    const float lc = math::length(c);
    if (la <= 1e-9f || lc <= 1e-12f) return Vec3{0, 0, 0};
    const Vec3 e1 = a * (1.0f / la), nn = c * (1.0f / lc), e2 = math::cross(nn, e1);
    // Rest "down" carried by the skin into this frame; the tissue hangs toward the true down.
    const Vec3 carried = e1 * h.rest_down.x + e2 * h.rest_down.y + nn * h.rest_down.z;
    Vec3 x = (profile_.gravity - carried) * sag;
    const float l = math::length(x), cap = regions_[h.region].max_offset;
    if (l > cap && l > 0) x = x * (cap / l);
    return x;
}

void Simulator::reset() noexcept {
    primed_ = false;
    have_velocity_ = false;
    accumulator_ = 0;
    for (Handle& h : handles_)
        h.x = h.v = Vec3{0, 0, 0};
}

void Simulator::set_significance(float s) noexcept { significance_ = std::clamp(s, 0.0f, 1.0f); }

std::vector<float> Simulator::mobility() const { return mobility_all_; }

void Simulator::step(float dt, std::span<math::Vec3> positions, std::span<const math::Vec3> normals) {
    const auto t0 = std::chrono::steady_clock::now();
    stats_.reset = false;
    stats_.substeps = 0;
    const std::size_t V = body_->positions.size();
    for (const std::uint32_t v : vertex_)
        offset_[v] = Vec3{0, 0, 0};
    if (handles_.empty() || positions.size() < V || !(dt >= 0)) {
        stats_.last_ms = 0;
        return;
    }
    // Significance fades the output in and out over a quarter second.
    const float fade_rate = 4.0f;
    if (fade_ < significance_)
        fade_ = std::min(significance_, fade_ + fade_rate * dt);
    else
        fade_ = std::max(significance_, fade_ - fade_rate * dt);
    if (fade_ <= 0) {
        // Not simulated; restart from rest when it becomes significant again.
        reset();
        stats_.last_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return;
    }

    // Targets: the anchors' skinned positions this frame.
    bool teleport = false, primed_now = false;
    if (primed_)
        for (std::size_t h = 0; h < handles_.size(); ++h)
            if (math::length(positions[handles_[h].anchor] - prev_target_[h]) > profile_.teleport_distance)
                teleport = true;
    if (!primed_ || teleport) {
        if (primed_ || teleport) reset();
        for (std::size_t h = 0; h < handles_.size(); ++h) {
            prev_target_[h] = positions[handles_[h].anchor];
            handles_[h].x = sag_target(handles_[h], positions); // start settled in this pose
        }
        primed_ = true;
        stats_.reset = true;
        primed_now = true;
    }

    // Fixed internal rate; a long hitch is clamped (the tissue catches up rather than exploding).
    const float rate = quality_rate(quality_);
    const float h = 1.0f / rate;
    const float frame = std::min(dt, 0.1f);
    // A priming step or dt == 0 only shows the current state.
    const bool advance = !primed_now && frame > 0;
    std::uint32_t steps = 0;
    if (advance) {
        accumulator_ += frame;
        steps = std::uint32_t(accumulator_ / h);
        accumulator_ -= float(steps) * h;
    }
    // The target moves linearly across the frame: x is the offset from it, so its velocity change
    // between frames is an impulse on x (inertia), and within the frame the spring pulls x home.
    for (std::size_t i = 0; advance && i < handles_.size(); ++i) {
        Handle& hd = handles_[i];
        const RegionState& rs = regions_[hd.region];
        const Vec3 target = positions[hd.anchor];
        const Vec3 vel = (target - prev_target_[i]) * (1.0f / frame);
        // v is the tissue's velocity relative to its target. When the target speeds up by dv, the
        // tissue lags behind: v -= mass * dv. The first frame after a reset only learns the speed.
        if (have_velocity_) hd.v = hd.v - (vel - prev_velocity_[i]) * rs.mass;
        prev_velocity_[i] = vel;
        prev_target_[i] = target;
        const Vec3 rest_at = sag_target(hd, positions);
        for (std::uint32_t s = 0; s < steps; ++s) {
            const Vec3 a = (hd.x - rest_at) * (-rs.omega * rs.omega) - hd.v * (2.0f * rs.zeta * rs.omega);
            hd.v = hd.v + a * h;
            hd.x = hd.x + hd.v * h;
            const float l = math::length(hd.x);
            if (l > rs.max_offset && l > 0) {
                const Vec3 n = hd.x * (1.0f / l);
                hd.x = n * rs.max_offset;
                const float out = math::dot(hd.v, n);
                if (out > 0) hd.v = hd.v - n * out;
            }
        }
    }
    stats_.substeps = steps;
    if (advance) have_velocity_ = true;

    // Spread over the skin, then keep the tissue from sinking into the body.
    const bool has_normals = normals.size() >= V;
    for (std::size_t i = 0; i < vertex_.size(); ++i) {
        Vec3 off{0, 0, 0};
        for (std::uint32_t k = start_[i]; k < start_[i + 1]; ++k)
            off = off + handles_[handle_of_[k]].x * weight_of_[k];
        off = off * fade_;
        const std::uint32_t v = vertex_[i];
        if (has_normals) {
            const float c = math::dot(off, normals[v]);
            const float limit = vertex_compression_[i];
            if (c < -limit) off = off - normals[v] * (c + limit);
        }
        offset_[v] = off;
        positions[v] = positions[v] + off;
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    stats_.last_ms = ms;
    stats_.over_budget = ms > double(profile_.budget_ms) ? stats_.over_budget + 1 : 0;
}

} // namespace gamut::anatomy::tissue
