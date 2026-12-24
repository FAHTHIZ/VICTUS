// MIMIC soft-tissue review scenes (M6, ADR-0744).
//
//   mimic_tissue OUT_DIR [seed=N] [preset=ID] [cell=300]
//
// Runs the same body through five scenes under three profiles and writes:
//   metrics.csv / metrics.md   per scene and profile: peak offset, when it happens, settle time after
//                              the motion ends, mean and worst step cost, and the most contacts
//   heat.ppm                   one side view per scene (rows) and profile (columns) at the frame of
//                              the scene's peak under the default profile, coloured by offset
//                              (black 0, red 4 mm, yellow 8 mm, white 12 mm and more)
//   curves.ppm                 peak offset over time per scene, one curve per profile
//
// Scenes: rest (still, 2 s), walk (1.2 m/s with a 2 Hz bounce, stop at 1.5 s), turn (2.5 m/s, a
// dead reversal at 1 s, stop at 2 s), jump (a 0.3 m hop at 0.5 s, landing at 1.0 s) and face (a
// 3 Hz head shake and a 4 Hz jaw chatter for 1 s). Profiles: off (quality off), conservative (the
// default profile) and lively (an opt-in profile: frequencies x0.7, damping x0.6, max offset x1.6).
// Build like mimic_look (README.md).
#include "gamut/anatomy/anatomy.hpp"
#include "gamut/anatomy/capture.hpp"
#include "gamut/anatomy/mimic.hpp"
#include "gamut/anatomy/tissue.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

using namespace gamut;
using namespace gamut::anatomy;
using math::Quat;
using math::Vec3;

namespace {

constexpr float kPi = 3.14159265f;
float len(Vec3 a) { return std::sqrt(math::dot(a, a)); }

int joint(const Body& b, std::string_view n) {
    for (std::size_t j = 0; j < b.joints.size(); ++j)
        if (b.joints[j].name == n) return int(j);
    return -1;
}

Pose make_pose(const Body& b, Vec3 root_offset, const std::vector<std::pair<int, Quat>>& turns = {}) {
    capture::Clip c;
    const std::size_t J = b.joints.size();
    c.times = {0.0f};
    c.rotations.resize(J);
    for (std::size_t j = 0; j < J; ++j)
        c.rotations[j] = b.joints[j].rotation;
    for (const auto& [j, q] : turns)
        if (j >= 0) c.rotations[std::size_t(j)] = math::normalize(b.joints[std::size_t(j)].rotation * q);
    std::size_t root = 0;
    while (root < J && b.joints[root].parent >= 0)
        ++root;
    c.root_translation = {b.joints[root].translation + root_offset};
    return capture::pose_at(b, c, 0);
}

struct Scene {
    std::string name;
    float seconds, motion_end; // the motion stops at motion_end (settle time is measured after it)
    std::function<Pose(float)> pose;
};

std::vector<Scene> scenes(const Body& b) {
    const int head = joint(b, "Head"), jaw = joint(b, "Jaw");
    std::vector<Scene> s;
    s.push_back({"rest", 2.0f, 0.0f, [&b](float) { return make_pose(b, {}); }});
    s.push_back({"walk", 3.0f, 1.5f, [&b](float t) {
                     const float tt = std::min(t, 1.5f);
                     return make_pose(b, {0, 0.03f * std::sin(2 * kPi * 2.0f * tt), 1.2f * tt});
                 }});
    s.push_back({"turn", 3.0f, 2.0f, [&b](float t) {
                     // forward at 2.5 m/s, a dead reversal at 1 s, stop at 2 s
                     const float z = t < 1.0f ? 2.5f * t : 2.5f - 2.5f * (std::min(t, 2.0f) - 1.0f);
                     return make_pose(b, {0, 0, z});
                 }});
    s.push_back({"jump", 2.5f, 1.0f, [&b](float t) {
                     // a hop at 0.5 s: 0.3 m apex, ballistic, landing at 1.0 s
                     float y = 0;
                     if (t > 0.5f && t < 1.0f) {
                         const float u = (t - 0.5f) / 0.5f;
                         y = 1.2f * u * (1 - u);
                     }
                     return make_pose(b, {0, y, 0});
                 }});
    s.push_back({"face", 2.5f, 1.0f, [&b, head, jaw](float t) {
                     const float on = t < 1.0f ? 1.0f : 0.0f;
                     const float shake = on * 0.26f * std::sin(2 * kPi * 3.0f * t);
                     const float chatter = on * 0.1f * (1 - std::cos(2 * kPi * 4.0f * t));
                     return make_pose(b, {}, {{head, Quat::axis_angle({0, 1, 0}, shake)},
                                              {jaw, Quat::axis_angle({1, 0, 0}, chatter)}});
                 }});
    return s;
}

struct Result {
    std::vector<float> peak;                // per frame, metres
    std::vector<std::vector<Vec3>> frames;  // posed positions per frame
    std::vector<std::vector<float>> offset; // per frame, per vertex magnitude
    float best{0}, best_t{0}, settle{0}, mean_ms{0}, max_ms{0};
    std::uint32_t contacts{0}, handles{0};
};

Result run(const Body& b, const tissue::Profile& p, const Scene& sc, float fps) {
    tissue::Simulator sim(b, p);
    Result r;
    r.handles = sim.stats().handles;
    std::vector<Vec3> pos, nrm;
    const int frames = int(std::lround(sc.seconds * fps));
    double sum = 0;
    for (int f = 0; f <= frames; ++f) {
        const float t = float(f) / fps;
        skin(b, sc.pose(t), pos, nrm);
        sim.step(f == 0 ? 0.0f : 1.0f / fps, pos, nrm);
        float peak = 0;
        std::vector<float> mag(pos.size());
        for (std::size_t v = 0; v < pos.size(); ++v)
            peak = std::max(peak, mag[v] = len(sim.offsets()[v]));
        r.peak.push_back(peak);
        r.frames.push_back(pos);
        r.offset.push_back(std::move(mag));
        if (f > 0) {
            sum += sim.stats().last_ms;
            r.max_ms = std::max(r.max_ms, float(sim.stats().last_ms));
        }
        r.contacts = std::max(r.contacts, sim.stats().contacts);
        if (peak > r.best) r.best = peak, r.best_t = t;
    }
    r.mean_ms = float(sum / std::max(1, frames));
    // Settle: the first time after the motion ends from which the peak stays under 5 % of its best.
    r.settle = 0;
    for (int f = frames; f >= 0 && r.best > 1e-5f; --f) {
        const float t = float(f) / fps;
        if (t < sc.motion_end) break;
        if (r.peak[std::size_t(f)] > 0.05f * r.best) {
            r.settle = t + 1.0f / fps - sc.motion_end;
            break;
        }
    }
    return r;
}

// ---- Drawing ---------------------------------------------------------------------------------
struct Image {
    int w, h;
    std::vector<float> rgb, z;
    Image(int W, int H) : w(W), h(H), rgb(std::size_t(W * H) * 3, 0.13f), z(std::size_t(W * H), 1e30f) {}
    void set(int x, int y, Vec3 c) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        const std::size_t i = std::size_t(y * w + x) * 3;
        rgb[i] = c.x, rgb[i + 1] = c.y, rgb[i + 2] = c.z;
    }
    void write(const std::string& path) const {
        std::ofstream o(path, std::ios::binary);
        o << "P6\n" << w << " " << h << "\n255\n";
        for (const float c : rgb)
            o.put(char(std::clamp(int(std::lround(std::pow(std::clamp(c, 0.0f, 1.0f), 1 / 2.2f) * 255)), 0, 255)));
    }
};

Vec3 heat(float mm) {
    const float t = std::clamp(mm / 12.0f, 0.0f, 1.0f);
    // black -> red (4 mm) -> yellow (8 mm) -> white (12 mm), over a grey base so the body reads
    const Vec3 base{0.32f, 0.33f, 0.35f};
    Vec3 c;
    if (t < 1 / 3.0f)
        c = {3 * t, 0, 0};
    else if (t < 2 / 3.0f)
        c = {1, 3 * t - 1, 0};
    else
        c = {1, 1, 3 * t - 2};
    const float k = std::min(1.0f, mm / 0.5f); // under 0.5 mm the grey base shows through
    return base * (1 - k) + c * k;
}

// Side view from the body's left (screen x = world z, screen y = world y), orthographic, centred on
// the hips' height band, `scale` pixels per metre.
void draw_body(Image& img, int ox, int oy, int cw, int ch, const Body& b, const std::vector<Vec3>& pos,
               const std::vector<float>& mag, float cz, float scale) {
    const Vec3 light = math::normalize(Vec3{0.6f, 0.5f, 0.4f});
    for (std::size_t t = 0; t + 2 < b.indices.size(); t += 3) {
        const Vec3 p[3] = {pos[b.indices[t]], pos[b.indices[t + 1]], pos[b.indices[t + 2]]};
        const Vec3 n = math::normalize(math::cross(p[1] - p[0], p[2] - p[0]));
        if (n.x < 0) continue; // facing away from a camera on +x
        float sx[3], sy[3];
        for (int k = 0; k < 3; ++k) {
            sx[k] = float(ox) + 0.5f * float(cw) - (p[k].z - cz) * scale;
            sy[k] = float(oy + ch) - 8.0f - p[k].y * scale;
        }
        const int x0 = std::max(ox, int(std::floor(std::min({sx[0], sx[1], sx[2]}))));
        const int x1 = std::min(ox + cw - 1, int(std::ceil(std::max({sx[0], sx[1], sx[2]}))));
        const int y0 = std::max(oy, int(std::floor(std::min({sy[0], sy[1], sy[2]}))));
        const int y1 = std::min(oy + ch - 1, int(std::ceil(std::max({sy[0], sy[1], sy[2]}))));
        const float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
        if (std::abs(area) < 1e-9f) continue;
        const float m = (mag[b.indices[t]] + mag[b.indices[t + 1]] + mag[b.indices[t + 2]]) * (1000.0f / 3);
        const Vec3 c = heat(m) * (0.35f + 0.65f * std::max(0.0f, math::dot(n, light)));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const float px = float(x) + 0.5f, py = float(y) + 0.5f;
                const float w0 = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) / area;
                const float w1 = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) / area;
                const float w2 = 1 - w0 - w1;
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                const float depth = -(w0 * p[0].x + w1 * p[1].x + w2 * p[2].x);
                float& zz = img.z[std::size_t(y * img.w + x)];
                if (depth >= zz) continue;
                zz = depth;
                img.set(x, y, c);
            }
    }
}

void line(Image& img, float x0, float y0, float x1, float y1, Vec3 c) {
    const int n = int(std::max(std::abs(x1 - x0), std::abs(y1 - y0))) + 1;
    for (int i = 0; i <= n; ++i) {
        const float u = float(i) / float(n);
        img.set(int(x0 + (x1 - x0) * u), int(y0 + (y1 - y0) * u), c);
        img.set(int(x0 + (x1 - x0) * u), int(y0 + (y1 - y0) * u) + 1, c);
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: mimic_tissue OUT_DIR [seed=N] [preset=ID] [cell=300]\n");
        return 2;
    }
    const std::string out = argv[1];
    mimic::Params mp;
    int cell = 300;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a.starts_with("seed="))
            mp = mimic::random(std::uint64_t(std::atoll(a.c_str() + 5))).resolve();
        else if (a.starts_with("preset=")) {
            if (const mimic::Preset* pp = mimic::find_preset(a.substr(7))) mp = pp->design.resolve();
        } else if (a.starts_with("cell="))
            cell = std::max(120, std::atoi(a.c_str() + 5));
    }
    const Body b = mimic::generate(mp);

    tissue::Profile off = tissue::default_profile(), lively = tissue::default_profile();
    off.quality = tissue::Quality::Off;
    off.name = "off";
    lively.name = "lively";
    for (tissue::Region& r : lively.regions) {
        r.frequency_hz = std::max(0.5f, r.frequency_hz * 0.7f);
        r.damping = std::max(0.05f, r.damping * 0.6f);
        r.max_offset *= 1.6f;
    }
    const tissue::Profile profiles[3] = {off, tissue::default_profile(), lively};
    const std::vector<Scene> sc = scenes(b);
    const float fps = 60;

    std::ostringstream csv, md;
    csv << "scene,profile,handles,peak_mm,peak_at_s,settle_s,mean_step_ms,max_step_ms,max_contacts\n";
    md << "| Scene | Profile | Peak (mm) | At (s) | Settles (s after motion) | Step mean / max (ms) | Contacts |\n";
    md << "|---|---|---|---|---|---|---|\n";
    const int cw = cell * 2 / 3, ch = cell, label = 0;
    Image hm(cw * 3, ch * int(sc.size()) + label);
    const int pw = 360, ph = 130;
    Image cv(pw, ph * int(sc.size()));
    const Vec3 colours[3] = {{0.5f, 0.5f, 0.5f}, {0.3f, 0.7f, 1.0f}, {1.0f, 0.55f, 0.2f}};
    for (std::size_t s = 0; s < sc.size(); ++s) {
        Result res[3];
        for (int p = 0; p < 3; ++p) {
            res[p] = run(b, profiles[p], sc[s], fps);
            const Result& r = res[p];
            char buf[256];
            std::snprintf(buf, sizeof buf, "%s,%s,%u,%.3f,%.3f,%.3f,%.4f,%.4f,%u\n", sc[s].name.c_str(),
                          profiles[p].name.c_str(), r.handles, r.best * 1000, r.best_t, r.settle, r.mean_ms, r.max_ms,
                          r.contacts);
            csv << buf;
            std::snprintf(buf, sizeof buf, "| %s | %s | %.2f | %.2f | %.2f | %.3f / %.3f | %u |\n", sc[s].name.c_str(),
                          profiles[p].name.c_str(), r.best * 1000, r.best_t, r.settle, r.mean_ms, r.max_ms, r.contacts);
            md << buf;
            std::fprintf(stderr, "%s", buf);
        }
        // Heat views at the frame of the default profile's peak (the rest scene: its last frame).
        const std::size_t f = sc[s].name == "rest" ? res[1].peak.size() - 1
                                                   : std::size_t(std::lround(res[1].best_t * fps));
        for (int p = 0; p < 3; ++p) {
            const auto& pos = res[p].frames[f];
            float cz = 0, lo = 1e9f, hi = -1e9f;
            for (const Vec3& v : pos)
                lo = std::min(lo, v.z), hi = std::max(hi, v.z);
            cz = 0.5f * (lo + hi);
            draw_body(hm, p * cw, int(s) * ch + label, cw, ch, b, pos, res[p].offset[f], cz, float(ch - 16) / 2.0f);
        }
        // Curves: 0 .. 12 mm over the scene's duration.
        const int oy = int(s) * ph;
        line(cv, 30, float(oy + ph - 10), float(pw - 5), float(oy + ph - 10), {0.5f, 0.5f, 0.5f});
        line(cv, 30, float(oy + 8), 30, float(oy + ph - 10), {0.5f, 0.5f, 0.5f});
        const float me = sc[s].motion_end / sc[s].seconds;
        if (me > 0) line(cv, 30 + me * float(pw - 35), float(oy + 8), 30 + me * float(pw - 35), float(oy + ph - 10), {0.3f, 0.3f, 0.3f});
        for (int p = 0; p < 3; ++p) {
            const auto& pk = res[p].peak;
            for (std::size_t i = 1; i < pk.size(); ++i) {
                const auto X = [&](std::size_t k) { return 30 + float(k) / float(pk.size() - 1) * float(pw - 35); };
                const auto Y = [&](float v) { return float(oy + ph - 10) - std::min(v * 1000 / 12.0f, 1.0f) * float(ph - 20); };
                line(cv, X(i - 1), Y(pk[i - 1]), X(i), Y(pk[i]), colours[p]);
            }
        }
    }
    std::ofstream(out + "/metrics.csv") << csv.str();
    std::ofstream(out + "/metrics.md") << md.str();
    hm.write(out + "/heat.ppm");
    cv.write(out + "/curves.ppm");
    return 0;
}
