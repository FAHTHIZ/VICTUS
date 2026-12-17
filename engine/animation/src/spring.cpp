// SPDX-License-Identifier: Apache-2.0
#include "victus/animation/spring.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace victus::animation {

using namespace math;

namespace {
constexpr float kLn2 = std::numbers::ln2_v<float>;
constexpr float kTinyHalflife = 1e-5f;

// Settled when every offset is below these (metres, radians, scale units).
constexpr float kSettleTranslation = 1e-4f;
constexpr float kSettleRotation = 1e-4f;
constexpr float kSettleScale = 1e-4f;

// Spring half-life as a fraction of the nominal transition duration: after `duration` five
// half-lives have passed and an offset that started at rest is below 1% of its initial size.
constexpr float kHalflifeFraction = 0.2f;

Quat shortest(Quat q) noexcept { return q.w < 0 ? Quat{-q.x, -q.y, -q.z, -q.w} : q; }
} // namespace

float halflife_to_damping(float halflife) noexcept {
    return (4.0f * kLn2) / std::max(halflife, kTinyHalflife);
}

void decay_spring(float& x, float& v, float halflife, float dt) noexcept {
    const float y = halflife_to_damping(halflife) * 0.5f;
    const float j1 = v + x * y;
    const float e = std::exp(-y * dt);
    x = e * (x + j1 * dt);
    v = e * (v - j1 * y * dt);
}

void decay_spring(Vec3& x, Vec3& v, float halflife, float dt) noexcept {
    decay_spring(x.x, v.x, halflife, dt);
    decay_spring(x.y, v.y, halflife, dt);
    decay_spring(x.z, v.z, halflife, dt);
}

void spring_toward(Vec3& x, Vec3& v, Vec3 goal, float halflife, float dt) noexcept {
    Vec3 off = x - goal;
    decay_spring(off, v, halflife, dt);
    x = goal + off;
}

Vec3 quat_to_scaled_axis(Quat q) noexcept {
    q = shortest(normalize(q));
    const float s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    if (s < 1e-8f) return {q.x * 2.0f, q.y * 2.0f, q.z * 2.0f}; // small-angle limit
    const float angle = 2.0f * std::atan2(s, q.w);
    const float k = angle / s;
    return {q.x * k, q.y * k, q.z * k};
}

Quat scaled_axis_to_quat(Vec3 v) noexcept {
    const float angle = length(v);
    if (angle < 1e-8f) return normalize(Quat{v.x * 0.5f, v.y * 0.5f, v.z * 0.5f, 1.0f});
    const float s = std::sin(angle * 0.5f) / angle;
    return {v.x * s, v.y * s, v.z * s, std::cos(angle * 0.5f)};
}

Vec3 angular_velocity(Quat a, Quat b, float dt) noexcept {
    if (dt <= 0.0f) return {};
    return quat_to_scaled_axis(b * a.conjugate()) * (1.0f / dt);
}

void Inertializer::reset() noexcept {
    offsets_.clear();
    active_ = false;
    elapsed_ = duration_ = 0;
}

void Inertializer::begin(std::span<const NodePose> previous, std::span<const NodePose> current_out, float dt,
                         std::span<const NodePose> target, float duration) {
    reset();
    const std::size_t n = target.size();
    if (n == 0 || current_out.size() != n || duration <= 0.0f) return;
    const bool have_velocity = dt > 0.0f && previous.size() == n;
    const float inv_dt = have_velocity ? 1.0f / dt : 0.0f;
    offsets_.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        Offset& o = offsets_[i];
        const NodePose& cur = current_out[i];
        const NodePose& dst = target[i];
        o.t = cur.translation - dst.translation;
        o.s = cur.scale - dst.scale;
        o.r = quat_to_scaled_axis(cur.rotation * dst.rotation.conjugate());
        if (have_velocity) {
            // The source pose's velocity carries into the offset; the destination is taken to start
            // at rest relative to it (its own motion comes from its clip from now on).
            const NodePose& prev = previous[i];
            o.tv = (cur.translation - prev.translation) * inv_dt;
            o.sv = (cur.scale - prev.scale) * inv_dt;
            o.rv = angular_velocity(prev.rotation, cur.rotation, dt);
        }
    }
    duration_ = duration;
    elapsed_ = 0;
    active_ = true;
}

bool Inertializer::apply(std::span<NodePose> pose, float dt) {
    if (!active_) return false;
    if (pose.size() != offsets_.size()) {
        reset();
        return false;
    }
    const float step = std::abs(dt);
    elapsed_ += step;
    const float halflife = duration_ * kHalflifeFraction;
    bool settled = true;
    for (std::size_t i = 0; i < offsets_.size(); ++i) {
        Offset& o = offsets_[i];
        decay_spring(o.t, o.tv, halflife, step);
        decay_spring(o.r, o.rv, halflife, step);
        decay_spring(o.s, o.sv, halflife, step);
        if (length(o.t) > kSettleTranslation || length(o.r) > kSettleRotation || length(o.s) > kSettleScale)
            settled = false;
        NodePose& p = pose[i];
        p.translation = p.translation + o.t;
        p.scale = p.scale + o.s;
        p.rotation = normalize(scaled_axis_to_quat(o.r) * p.rotation);
    }
    // Past the nominal duration the remaining offsets are below 1%; stop once they are also below
    // the settle thresholds, and never run longer than twice the duration.
    if ((elapsed_ >= duration_ && settled) || elapsed_ >= 2.0f * duration_) {
        reset();
    }
    return true;
}

float Inertializer::progress() const noexcept {
    if (!active_ || duration_ <= 0.0f) return 1.0f;
    return std::clamp(elapsed_ / duration_, 0.0f, 1.0f);
}

float Inertializer::max_translation_offset() const noexcept {
    float m = 0;
    for (const Offset& o : offsets_) m = std::max(m, length(o.t));
    return m;
}

float Inertializer::max_rotation_offset() const noexcept {
    float m = 0;
    for (const Offset& o : offsets_) m = std::max(m, length(o.r));
    return m;
}

} // namespace victus::animation
