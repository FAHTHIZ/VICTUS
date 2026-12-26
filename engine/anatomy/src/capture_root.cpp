// SPDX-License-Identifier: Apache-2.0
// MIMIC Capture root motion (ADR-1161): a smoothed floor trajectory with heading split off the
// hips of a captured clip, so `root_motion` states move the character without the pelvis sway.
// See capture.hpp. Original Gamut code.
#include "gamut/anatomy/capture.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace gamut::anatomy::capture {
using math::Quat;
using math::Vec3;

namespace {

constexpr float kPi = 3.14159265358979323846f;

int root_joint(const Body& body) {
    for (std::size_t j = 0; j < body.joints.size(); ++j)
        if (body.joints[j].parent < 0) return int(j);
    return -1;
}

Quat yaw_quat(float yaw) { return Quat::axis_angle({0, 1, 0}, yaw); }

// Gaussian smoothing with an odd reflection about both ends (x[-k] = 2 x[0] - x[k]), so the
// first and last values are kept exactly and a steady drift is not bent near the ends. Keeping
// the ends makes a looping clip's travel per cycle the hips' own travel.
std::vector<float> smooth(const std::vector<float>& x, float sigma_frames) {
    const std::size_t n = x.size();
    if (n < 3 || sigma_frames <= 0.0f) return x;
    const long half = std::max(1L, long(std::ceil(3.0f * sigma_frames)));
    const long last = long(n) - 1;
    const auto at = [&](long i) -> double {
        if (i < 0) return 2.0 * double(x[0]) - double(x[std::size_t(std::min(-i, last))]);
        if (i > last) return 2.0 * double(x[std::size_t(last)]) - double(x[std::size_t(std::max(2 * last - i, 0L))]);
        return double(x[std::size_t(i)]);
    };
    std::vector<float> out(n);
    for (std::size_t i = 0; i < n; ++i) {
        double sum = 0, wsum = 0;
        for (long k = -half; k <= half; ++k) {
            const double w = std::exp(-0.5 * double(k * k) / (double(sigma_frames) * double(sigma_frames)));
            sum += w * at(long(i) + k);
            wsum += w;
        }
        out[i] = float(sum / wsum);
    }
    return out;
}

} // namespace

void root_world(const Body& body, const Clip& clip, std::size_t frame, Quat& rotation, Vec3& position) {
    const int r = root_joint(body);
    if (r < 0) {
        rotation = Quat{};
        position = Vec3{};
        return;
    }
    const std::size_t J = body.joints.size();
    const std::size_t F = clip.times.size();
    const std::size_t f = F ? std::min(frame, F - 1) : 0;
    const Joint& bj = body.joints[std::size_t(r)];
    rotation = clip.rotations.size() == F * J && F ? clip.rotations[f * J + std::size_t(r)] : bj.rotation;
    position = clip.root_translation.size() == F && F ? clip.root_translation[f] : bj.translation;
    if (clip.has_trajectory()) {
        const Quat yaw = yaw_quat(clip.trajectory_yaw[f]);
        rotation = math::normalize(yaw * rotation);
        position = clip.trajectory[f] + yaw.rotate(position);
    }
}

void bake_root_motion(const Body& body, Clip& clip) {
    if (!clip.has_trajectory()) {
        clip.trajectory.clear();
        clip.trajectory_yaw.clear();
        return;
    }
    const int r = root_joint(body);
    const std::size_t F = clip.times.size();
    const std::size_t J = body.joints.size();
    if (r >= 0) {
        if (clip.root_translation.size() != F) clip.root_translation.assign(F, body.joints[std::size_t(r)].translation);
        const bool joints = clip.rotations.size() == F * J;
        for (std::size_t f = 0; f < F; ++f) {
            Quat q;
            Vec3 p;
            root_world(body, clip, f, q, p);
            clip.root_translation[f] = p;
            if (joints) clip.rotations[f * J + std::size_t(r)] = q;
        }
    }
    clip.trajectory.clear();
    clip.trajectory_yaw.clear();
}

RootMotionReport extract_root_motion(const Body& body, Clip& clip, const RootMotionOptions& options) {
    RootMotionReport rep;
    const int r = root_joint(body);
    const std::size_t F = clip.times.size();
    const std::size_t J = body.joints.size();
    if (r < 0) {
        rep.warning = "the body has no root joint";
        return rep;
    }
    if (F < 2 || clip.rotations.size() != F * J) {
        rep.warning = "the clip has no joint animation";
        return rep;
    }
    bake_root_motion(body, clip);
    const std::size_t R = std::size_t(r);
    if (clip.root_translation.size() != F) clip.root_translation.assign(F, body.joints[R].translation);

    // Raw floor position and heading of the hips per frame. Heading is the body's rest forward
    // (+Z) carried by the hips' rotation away from rest, projected onto the floor.
    const Quat rest_inv = body.joints[R].rotation.conjugate();
    std::vector<float> x(F), z(F), h(F);
    float prev = 0.0f;
    bool have_prev = false;
    std::size_t degenerate = 0;
    for (std::size_t f = 0; f < F; ++f) {
        x[f] = clip.root_translation[f].x;
        z[f] = clip.root_translation[f].z;
        const Vec3 fwd = math::normalize(clip.rotations[f * J + R] * rest_inv).rotate({0, 0, 1});
        const float flat = std::sqrt(fwd.x * fwd.x + fwd.z * fwd.z);
        float a = have_prev ? prev : 0.0f;
        if (flat > 0.2f) {
            a = std::atan2(fwd.x, fwd.z);
            // Unwrap: keep each frame within half a turn of the previous one.
            if (have_prev) a = prev + std::remainder(a - prev, 2.0f * kPi);
        } else {
            ++degenerate;
        }
        h[f] = a;
        prev = a;
        have_prev = have_prev || flat > 0.2f;
    }
    if (!have_prev) h.assign(F, 0.0f);
    if (degenerate) rep.warning = std::to_string(degenerate) + " frames face up or down; they keep the previous heading";
    if (!options.heading) h.assign(F, 0.0f);

    const float duration = clip.times.back() - clip.times.front();
    const float frame_dt = duration > 0 ? duration / float(F - 1) : 1.0f / 30.0f;
    const float sigma = std::max(0.0f, options.smooth_seconds) / frame_dt;
    const std::vector<float> sx = smooth(x, sigma), sz = smooth(z, sigma), sh = smooth(h, sigma);

    clip.trajectory.resize(F);
    clip.trajectory_yaw.resize(F);
    for (std::size_t f = 0; f < F; ++f) {
        clip.trajectory[f] = {sx[f], 0.0f, sz[f]};
        clip.trajectory_yaw[f] = sh[f];
        const Quat inv = yaw_quat(sh[f]).conjugate();
        const Vec3 local = inv.rotate(clip.root_translation[f] - clip.trajectory[f]);
        rep.sway = std::max(rep.sway, std::sqrt(local.x * local.x + local.z * local.z));
        clip.root_translation[f] = local;
        clip.rotations[f * J + R] = math::normalize(inv * clip.rotations[f * J + R]);
        if (f > 0) {
            const Vec3 d = clip.trajectory[f] - clip.trajectory[f - 1];
            rep.distance += std::sqrt(d.x * d.x + d.z * d.z);
        }
    }
    const Vec3 d = clip.trajectory.back() - clip.trajectory.front();
    rep.travel = std::sqrt(d.x * d.x + d.z * d.z);
    rep.turn = sh.back() - sh.front();
    rep.extracted = true;
    return rep;
}

} // namespace gamut::anatomy::capture
