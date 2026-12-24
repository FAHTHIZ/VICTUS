// SPDX-License-Identifier: Apache-2.0
#include "gamut/groom/simulation.hpp"

#include "gamut/core/jobs.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace gamut::groom {
namespace {

using math::Quat;
using math::Vec3;

Vec3 place(const Attachment& at, Vec3 p) noexcept { return at.position + at.rotation.rotate(p * at.scale); }

float len(Vec3 v) noexcept { return std::sqrt(math::dot(v, v)); }

// Shortest rotation taking unit `a` to unit `b`.
Quat between(Vec3 a, Vec3 b) noexcept {
    const float d = math::dot(a, b);
    if (d > 0.999999f) return {};
    if (d < -0.999999f) {
        Vec3 axis = math::cross(Vec3{1, 0, 0}, a);
        if (math::dot(axis, axis) < 1e-6f) axis = math::cross(Vec3{0, 1, 0}, a);
        return Quat::axis_angle(axis, 3.14159265f);
    }
    const Vec3 c = math::cross(a, b);
    return math::normalize(Quat{c.x, c.y, c.z, 1.0f + d});
}

// between(a, b).rotate(v) without building the quaternion (Rodrigues, with k = a x b, |k| = sin):
// v cos + k x v + k (k . v) / (1 + cos).
Vec3 rotate_between(Vec3 a, Vec3 b, Vec3 v) noexcept {
    const float d = math::dot(a, b);
    if (d > 0.999999f) return v;
    if (d < -0.999999f) return between(a, b).rotate(v);
    const Vec3 k = math::cross(a, b);
    return v * d + math::cross(k, v) + k * (math::dot(k, v) / (1.0f + d));
}

Vec3 unit(Vec3 v) noexcept {
    const float l = len(v);
    return l > 1e-12f ? v * (1.0f / l) : Vec3{0, 1, 0};
}

Attachment blend(const Attachment& a, const Attachment& b, float t) noexcept {
    return {a.position + (b.position - a.position) * t, math::slerp(a.rotation, b.rotation, t), a.scale + (b.scale - a.scale) * t};
}

// Pushes `p` out of the colliders; returns the push (zero when free).
Vec3 collide(Vec3& p, float margin, std::span<const Sphere> spheres, std::span<const Capsule> capsules) noexcept {
    Vec3 push{};
    for (const Sphere& s : spheres) {
        const Vec3 d = p - s.centre;
        const float r = s.radius + margin, l2 = math::dot(d, d);
        if (l2 < r * r) {
            const float l = std::sqrt(l2);
            const Vec3 n = l > 1e-9f ? d * (1.0f / l) : Vec3{0, 1, 0};
            const Vec3 q = s.centre + n * r;
            push = push + (q - p);
            p = q;
        }
    }
    for (const Capsule& c : capsules) {
        const Vec3 ab = c.b - c.a;
        const float ab2 = math::dot(ab, ab);
        const float t = ab2 > 0 ? std::clamp(math::dot(p - c.a, ab) / ab2, 0.0f, 1.0f) : 0.0f;
        const Vec3 k = c.a + ab * t, d = p - k;
        const float r = c.radius + margin, l2 = math::dot(d, d);
        if (l2 < r * r) {
            const float l = std::sqrt(l2);
            const Vec3 n = l > 1e-9f ? d * (1.0f / l) : Vec3{0, 1, 0};
            const Vec3 q = k + n * r;
            push = push + (q - p);
            p = q;
        }
    }
    return push;
}

} // namespace

void GuideSim::reset(const Layer& layer, const Attachment& at) { reset(layer, std::span<const Attachment>(&at, 1)); }

void GuideSim::reset(const Layer& layer, std::span<const Attachment> roots) {
    guides_ = static_cast<std::uint32_t>(layer.guides.size());
    per_ = guides_ ? static_cast<std::uint32_t>(layer.guides[0].points.size()) : 0;
    rest_.clear();
    rest_.reserve(std::size_t(guides_) * per_);
    for (const Guide& g : layer.guides) {
        for (std::uint32_t j = 0; j < per_; ++j) rest_.push_back(j < g.points.size() ? g.points[j] : g.points.back());
    }
    rest_len_.assign(rest_.size(), 0.0f);
    phase_.assign(guides_, 0.0f);
    for (std::uint32_t g = 0; g < guides_; ++g) {
        phase_[g] = static_cast<float>((g * 2654435761u) >> 8) * (6.2831853f / 16777216.0f);
        for (std::uint32_t j = 1; j < per_; ++j)
            rest_len_[g * per_ + j] = len(rest_[g * per_ + j] - rest_[g * per_ + j - 1]);
    }
    fix_.assign(rest_.size(), Vec3{});
    shape_ = rest_;
    time_ = 0;
    snap(roots);
}

void GuideSim::snap(const Attachment& at) { snap(std::span<const Attachment>(&at, 1)); }

void GuideSim::snap(std::span<const Attachment> roots) {
    at_.assign(roots.begin(), roots.end());
    if (at_.empty() || (at_.size() != 1 && at_.size() != guides_)) at_.assign(1, Attachment{});
    from_ = at_;
    pos_.resize(rest_.size());
    for (std::size_t g = 0; g < guides_; ++g)
        for (std::uint32_t j = 0; j < per_; ++j) pos_[g * per_ + j] = place(to_of(g), rest_[g * per_ + j]);
    prev_ = pos_;
    has_at_ = true;
    stats_ = {};
    stats_.guides = guides_;
    stats_.points = static_cast<std::uint32_t>(pos_.size());
}

void GuideSim::step(float dt, const Attachment& at, const SimSettings& s, std::span<const Sphere> spheres,
                    std::span<const Capsule> capsules, jobs::JobSystem* jobs) {
    step(dt, std::span<const Attachment>(&at, 1), s, spheres, capsules, jobs);
}

void GuideSim::step(float dt, std::span<const Attachment> roots, const SimSettings& s, std::span<const Sphere> spheres,
                    std::span<const Capsule> capsules, jobs::JobSystem* jobs) {
    if (guides_ == 0) return;
    const bool valid = !roots.empty() && (roots.size() == 1 || roots.size() == guides_);
    // Teleport test on the largest root jump (a per-guide binding moves every root separately).
    float jump = 0;
    if (has_at_ && valid) {
        if (roots.size() == at_.size()) {
            for (std::size_t i = 0; i < roots.size(); ++i) jump = std::max(jump, len(roots[i].position - at_[i].position));
        } else {
            jump = s.teleport_distance * 2.0f; // the attachment layout changed: start again
        }
    }
    if (!valid || !has_at_ || s.kinematic || !(dt > 0) || jump > s.teleport_distance) {
        const bool teleport = has_at_ && valid && !s.kinematic && dt > 0 && jump > s.teleport_distance;
        if (valid) snap(roots);
        stats_.reset = teleport;
        return;
    }
    dt = std::min(dt, 1.0f / 15.0f); // a hitch is simulated as a slower frame, not a huge step
    const std::uint32_t n = std::max(s.substeps, 1u);
    const float h = dt / static_cast<float>(n);
    interact(dt, s);
    from_ = at_;
    at_.assign(roots.begin(), roots.end());
    auto run = [&](std::size_t g0, std::size_t g1) {
        for (std::uint32_t k = 0; k < n; ++k)
            substep(h, static_cast<float>(k) / static_cast<float>(n), static_cast<float>(k + 1) / static_cast<float>(n), time_ + h * static_cast<float>(k + 1), s, spheres,
                    capsules, g0, g1);
    };
    if (jobs && guides_ >= 128)
        jobs->parallel_for(0, guides_, 64, run);
    else
        run(0, guides_);
    time_ += dt;

    stats_ = {};
    stats_.guides = guides_;
    stats_.points = static_cast<std::uint32_t>(pos_.size());
    for (std::uint32_t g = 0; g < guides_; ++g)
        for (std::uint32_t j = 1; j < per_; ++j) {
            const std::size_t i = std::size_t(g) * per_ + j;
            const float r = rest_len_[i] * to_of(g).scale;
            if (r > 0) stats_.max_stretch = std::max(stats_.max_stretch, std::abs(len(pos_[i] - pos_[i - 1]) / r - 1.0f));
            Vec3 p = pos_[i];
            const Vec3 push = collide(p, 0.0f, spheres, capsules);
            stats_.max_penetration = std::max(stats_.max_penetration, len(push));
        }
}

void GuideSim::substep(float h, float alpha0, float alpha, float t, const SimSettings& s, std::span<const Sphere> spheres,
                       std::span<const Capsule> capsules, std::size_t g0, std::size_t g1) {
    const float keep = std::exp(-std::max(s.damping, 0.0f) * h);
    const float drag = 1.0f - std::exp(-std::max(s.drag, 0.0f) * h);
    const float vmax = s.max_speed * h;
    const float gs = std::clamp(s.global_stiffness, 0.0f, 1.0f), ls = std::clamp(s.local_stiffness, 0.0f, 1.0f);
    const float margin = s.collision_margin;
    const bool windy = math::dot(s.wind, s.wind) > 0;
    const std::uint32_t iters = std::max(s.iterations, 1u);
    const float last = static_cast<float>(std::max(per_, 2u) - 1);
    const bool shared = at_.size() == 1;
    const Attachment shared_to = shared ? blend(from_of(0), to_of(0), alpha) : Attachment{};
    const Attachment shared_was = shared ? blend(from_of(0), to_of(0), alpha0) : Attachment{};
    const float follow = std::clamp(s.follow, 0.0f, 1.0f);
    const float ang_thr = s.follow_angular > 0 ? s.follow_angular : 1e30f;
    const float lin_thr = s.follow_linear > 0 ? s.follow_linear : 1e30f;
    for (std::size_t g = g0; g < g1; ++g) {
        const Attachment to = shared ? shared_to : blend(from_of(g), to_of(g), alpha);
        const Attachment was = shared ? shared_was : blend(from_of(g), to_of(g), alpha0);
        Vec3* p = pos_.data() + g * per_;
        Vec3* q = prev_.data() + g * per_;
        const Vec3* r = shape_.data() + g * per_;
        // Velocity shock propagation: carry part of the root's rigid motion over this substep to
        // every point and its previous position, so the motion relative to the head is kept and
        // only the remaining fraction becomes world-space inertia (lag, swing).
        {
            const Quat dq = math::normalize(to.rotation * was.rotation.conjugate());
            const float ang = 2.0f * std::acos(std::clamp(std::abs(dq.w), 0.0f, 1.0f));
            const float lin = len(to.position - was.position);
            const float ramp = std::max(std::clamp(ang / (h * ang_thr) - 1.0f, 0.0f, 1.0f),
                                        std::clamp(lin / (h * lin_thr) - 1.0f, 0.0f, 1.0f));
            const float f = follow + (1.0f - follow) * ramp;
            if (f > 0 && (ang > 1e-7f || lin > 1e-9f || to.scale != was.scale)) {
                const float sc = was.scale > 0 ? to.scale / was.scale : 1.0f;
                const Vec3 o = place(was, r[0]);
                const Vec3 o2 = place(to, r[0]);
                for (std::uint32_t j = 1; j < per_; ++j) {
                    p[j] = p[j] + (o2 + dq.rotate((p[j] - o) * sc) - p[j]) * f;
                    q[j] = q[j] + (o2 + dq.rotate((q[j] - o) * sc) - q[j]) * f;
                }
            }
        }
        const float* rl = rest_len_.data() + g * per_;
        Vec3* fx = fix_.data() + g * per_;
        // Wind with per-guide gusts (two incommensurate sines, cheap and smooth).
        Vec3 wind = s.wind;
        if (windy && s.wind_turbulence > 0) {
            const float ph = phase_[g];
            const float gust = 1.0f + s.wind_turbulence * (0.6f * std::sin(1.7f * t + ph) + 0.4f * std::sin(4.3f * t + 2.1f * ph));
            const Vec3 side = math::cross(unit(s.wind), Vec3{0, 1, 0});
            wind = s.wind * gust + side * (len(s.wind) * s.wind_turbulence * 0.3f * std::sin(2.9f * t + 1.3f * ph));
        }
        // Integrate (Verlet with damping, gravity, wind drag); the root is pinned.
        const Vec3 root = place(to, r[0]);
        q[0] = p[0];
        p[0] = root;
        for (std::uint32_t j = 1; j < per_; ++j) {
            Vec3 v = (p[j] - q[j]) * keep;
            if (windy) v = v + (wind * h - v) * drag;
            const float sp = len(v);
            if (sp > vmax) v = v * (vmax / sp);
            q[j] = p[j];
            p[j] = p[j] + v + s.gravity * (h * h);
        }
        // The attached rest pose and rest segments do not change during the iterations.
        thread_local std::vector<Vec3> rest_scratch;
        rest_scratch.resize(std::size_t(per_) * 3);
        Vec3* rest_at = rest_scratch.data();      // place(to, r[j])
        Vec3* seg_rest = rest_at + per_;          // rest segment j-1 -> j, attached, scaled
        Vec3* seg_dir = seg_rest + per_;          // its direction
        for (std::uint32_t j = 0; j < per_; ++j) {
            rest_at[j] = place(to, r[j]);
            if (j > 0) {
                seg_rest[j] = to.rotation.rotate(r[j] - r[j - 1]) * to.scale;
                seg_dir[j] = unit(seg_rest[j]);
            }
        }
        const Vec3 root_dir = per_ > 1 ? unit(to.rotation.rotate(r[1] - r[0])) : Vec3{0, 1, 0};
        for (std::uint32_t it = 0; it < iters; ++it) {
            // Shape: global pull to the attached rest pose (stronger at the root) and local pull of
            // each segment toward its rest bend relative to its parent segment.
            Vec3 parent_rest = root_dir;
            Vec3 parent_now = parent_rest;
            for (std::uint32_t j = 1; j < per_; ++j) {
                const float u = static_cast<float>(j) / last;
                const float gj = gs * (1.0f + (s.global_tip - 1.0f) * u);
                if (gj > 0) p[j] = p[j] + (rest_at[j] - p[j]) * gj;
                if (ls > 0) {
                    const Vec3 target = p[j - 1] + rotate_between(parent_rest, parent_now, seg_rest[j]);
                    p[j] = p[j] + (target - p[j]) * (j == 1 ? std::max(ls, 0.9f) : ls);
                }
                parent_rest = seg_dir[j];
                parent_now = unit(p[j] - p[j - 1]);
            }
            // Inextensibility (follow-the-leader from the root) with collisions resolved point by point,
            // so a contact bends the strand instead of stretching the segments after it.
            for (std::uint32_t j = 1; j < per_; ++j) {
                const float seg = rl[j] * to.scale;
                const Vec3 before = p[j];
                p[j] = p[j - 1] + unit(p[j] - p[j - 1]) * seg;
                const Vec3 push = collide(p[j], margin, spheres, capsules);
                if (math::dot(push, push) > 0) {
                    // Alternate length and contact a few times so the point slides along the body to
                    // where both hold, then settle contact last: a draped strand may stretch a fraction
                    // of a millimetre rather than sink into the body.
                    for (int k = 0; k < 4; ++k) {
                        p[j] = p[j - 1] + unit(p[j] - p[j - 1]) * seg;
                        const Vec3 again = collide(p[j], margin, spheres, capsules);
                        if (math::dot(again, again) <= 1e-14f) break;
                    }
                    if (s.friction > 0) {
                        const Vec3 nrm = unit(push), v = p[j] - q[j];
                        q[j] = q[j] + (v - nrm * math::dot(v, nrm)) * std::clamp(s.friction, 0.0f, 1.0f);
                    }
                }
                fx[j] = p[j] - before;
            }
        }
        // DFTL velocity correction: the FTL fix pushed into a point's child is removed from its velocity.
        if (s.length_damping > 0)
            for (std::uint32_t j = 1; j + 1 < per_; ++j) q[j] = q[j] + fx[j + 1] * s.length_damping;
    }
}

void GuideSim::interact(float dt, const SimSettings& s) {
    const float fr = std::clamp(s.hair_friction, 0.0f, 1.0f);
    if (fr <= 0 || guides_ < 2 || per_ < 2 || !(dt > 0)) return;
    // The last substep's velocity without the DFTL bias stored in prev_ (the child's length fix):
    // smoothing the biased value would feed the length corrections back as energy.
    const float ld = s.length_damping;
    const auto true_velocity = [&](std::size_t i) {
        const std::size_t j = i % per_;
        return j + 1 < per_ && ld > 0 ? pos_[i] - prev_[i] + fix_[i + 1] * ld : pos_[i] - prev_[i];
    };
    Vec3 lo = pos_[0], hi = pos_[0];
    for (const Vec3 v : pos_) {
        lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)};
        hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
    }
    if (!std::isfinite(lo.x + lo.y + lo.z + hi.x + hi.y + hi.z)) return;
    constexpr int kMax = 46;
    const Vec3 ext = hi - lo;
    // A world-aligned lattice whose cell only changes in powers of two: a grid that moved with the
    // groom's bounds every frame would resample the velocity field differently each frame.
    float cell = std::max(s.grid_cell, 1e-3f);
    while (std::max({ext.x, ext.y, ext.z}) / cell > static_cast<float>(kMax)) cell *= 2.0f;
    const float inv = 1.0f / cell;
    const Vec3 origin{std::floor(lo.x * inv) * cell - cell, std::floor(lo.y * inv) * cell - cell, std::floor(lo.z * inv) * cell - cell};
    const int nx = static_cast<int>((hi.x - origin.x) * inv) + 3, ny = static_cast<int>((hi.y - origin.y) * inv) + 3,
              nz = static_cast<int>((hi.z - origin.z) * inv) + 3;
    constexpr int kC = 4; // weight, momentum xyz (roots are pinned and carry none)
    grid_.assign(std::size_t(nx) * ny * nz * kC, 0.0f);
    struct Tri {
        int x, y, z;
        float fx, fy, fz;
    };
    const auto locate = [&](Vec3 v) {
        const Vec3 l = (v - origin) * inv;
        Tri t{std::clamp(static_cast<int>(l.x), 0, nx - 2), std::clamp(static_cast<int>(l.y), 0, ny - 2),
              std::clamp(static_cast<int>(l.z), 0, nz - 2), 0, 0, 0};
        t.fx = std::clamp(l.x - static_cast<float>(t.x), 0.0f, 1.0f);
        t.fy = std::clamp(l.y - static_cast<float>(t.y), 0.0f, 1.0f);
        t.fz = std::clamp(l.z - static_cast<float>(t.z), 0.0f, 1.0f);
        return t;
    };
    const auto cell_of = [&](const Tri& t, int c) {
        return grid_.data() + ((std::size_t(t.z + ((c >> 2) & 1)) * ny + t.y + ((c >> 1) & 1)) * nx + t.x + (c & 1)) * kC;
    };
    const auto weight = [](const Tri& t, int c) {
        return ((c & 1) ? t.fx : 1 - t.fx) * ((c & 2) ? t.fy : 1 - t.fy) * ((c & 4) ? t.fz : 1 - t.fz);
    };
    // Splat (serial, fixed order: deterministic, and the gather below is read-only).
    for (std::size_t i = 0; i < pos_.size(); ++i) {
        if (i % per_ == 0) continue;
        const Vec3 v = true_velocity(i);
        const Tri t = locate(pos_[i]);
        for (int c = 0; c < 8; ++c) {
            const float w = weight(t, c);
            float* cp = cell_of(t, c);
            cp[0] += w;
            cp[1] += v.x * w;
            cp[2] += v.y * w;
            cp[3] += v.z * w;
        }
    }
    // Gather: pull each point's motion across its strand toward the local average (along the
    // strand the length constraint would undo the change).
    for (std::size_t g = 0; g < guides_; ++g)
        for (std::uint32_t j = 1; j < per_; ++j) {
            const std::size_t i = g * per_ + j;
            const Tri t = locate(pos_[i]);
            float mw = 0;
            Vec3 mom{};
            for (int c = 0; c < 8; ++c) {
                const float w = weight(t, c);
                const float* cp = cell_of(t, c);
                mw += cp[0] * w;
                mom = mom + Vec3{cp[1], cp[2], cp[3]} * w;
            }
            if (mw <= 1e-6f) continue;
            Vec3 dv = (mom * (1.0f / mw) - true_velocity(i)) * fr;
            const Vec3 tg = unit(pos_[i] - pos_[i - 1]);
            dv = dv - tg * math::dot(dv, tg);
            prev_[i] = prev_[i] - dv;
        }
}

float GuideSim::settle_rest(const SimSettings& settings, std::uint32_t rounds, jobs::JobSystem* jobs) {
    if (guides_ == 0 || per_ < 2) return 0;
    const std::vector<Attachment> keep = at_;
    const Attachment id{};
    SimSettings s = settings;
    s.kinematic = false;
    s.wind = {};
    s.damping = std::max(s.damping, 20.0f); // static equilibrium: damping only speeds convergence
    s.teleport_distance = 1e30f;
    shape_ = rest_;
    float worst = 0;
    for (std::uint32_t round = 0; round <= rounds; ++round) {
        snap(id);
        for (int k = 0; k < 90; ++k) step(1.0f / 60.0f, std::span<const Attachment>(&id, 1), s, {}, {}, jobs);
        worst = 0;
        for (std::size_t i = 0; i < pos_.size(); ++i) {
            if (i % per_ == 0) continue;
            const Vec3 e = rest_[i] - pos_[i];
            worst = std::max(worst, len(e));
            if (round < rounds) shape_[i] = shape_[i] + e;
        }
    }
    snap(keep);
    return worst;
}

} // namespace gamut::groom
