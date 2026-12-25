// SPDX-License-Identifier: Apache-2.0
// MIMIC Capture (ADR-1140): FBX takes as a BVH-equivalent source. See capture.hpp.
//
// ufbx (MIT, ADR-0173) loads the file into a +Y up, +Z front, metre space; every bone and its
// ancestors become a BvhJoint. Each frame is evaluated with ufbx_evaluate_scene, so scale
// inheritance, pivots and pre-rotations are already resolved in the node-to-world matrices. The
// file's static pose is the BVH rest pose: joint offsets are its world-space bone vectors (BVH
// rest = identity rotations), and each frame's rotations are the world change from that pose,
// written as local ZXY Euler channels plus position channels on every joint, so the existing
// retarget() handles FBX exactly as it handles BVH.
#include "gamut/anatomy/capture.hpp"

#include <ufbx.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <memory>

namespace gamut::anatomy::capture {
using math::Quat;
using math::Vec3;

namespace {

constexpr float kRadToDeg = 180.0f / 3.14159265358979f;

struct SceneDeleter {
    void operator()(ufbx_scene* s) const noexcept { ufbx_free_scene(s); }
};
using ScenePtr = std::unique_ptr<ufbx_scene, SceneDeleter>;

// The take's time range: its LocalStart/Stop (or ReferenceStart/Stop), else the span of its keys
// (some exporters write neither). Returns false when the take has no keys at all.
bool take_range(const ufbx_anim_stack* s, double& begin, double& end) {
    begin = s->time_begin;
    end = s->time_end;
    if (end > begin) return true;
    double lo = 1e300, hi = -1e300;
    for (std::size_t l = 0; l < s->layers.count; ++l) {
        const ufbx_anim_layer* layer = s->layers.data[l];
        for (std::size_t v = 0; v < layer->anim_values.count; ++v)
            for (const ufbx_anim_curve* c : layer->anim_values.data[v]->curves)
                if (c && c->keyframes.count > 0) {
                    lo = std::min(lo, c->min_time);
                    hi = std::max(hi, c->max_time);
                }
    }
    if (hi < lo) return false;
    begin = lo;
    end = hi;
    return true;
}

std::string message(const ufbx_error& err) {
    char buf[512];
    ufbx_format_error(buf, sizeof buf, &err);
    std::string s(buf);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    return s;
}

// World rotation and position of a node, with scale removed from the rotation.
void world_of(const ufbx_node* n, Quat& r, Vec3& t) {
    const ufbx_transform x = ufbx_matrix_to_transform(&n->node_to_world);
    r = math::normalize(Quat{float(x.rotation.x), float(x.rotation.y), float(x.rotation.z), float(x.rotation.w)});
    t = {float(x.translation.x), float(x.translation.y), float(x.translation.z)};
}

} // namespace

// q = Rz(a) * Rx(b) * Ry(c), the order evaluate_bvh composes "Zrotation Xrotation Yrotation".
Vec3 zxy_degrees(Quat q) noexcept {
    q = math::normalize(q);
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    const float m01 = 2 * (x * y - w * z), m11 = 1 - 2 * (x * x + z * z);
    const float m20 = 2 * (x * z - w * y), m21 = 2 * (y * z + w * x), m22 = 1 - 2 * (x * x + y * y);
    const float b = std::asin(std::clamp(m21, -1.0f, 1.0f));
    float a, c;
    if (std::abs(m21) < 0.99999f) {
        a = std::atan2(-m01, m11);
        c = std::atan2(-m20, m22);
    } else { // gimbal lock: put the whole turn about the vertical into Z
        const float m00 = 1 - 2 * (y * y + z * z), m10 = 2 * (x * y + w * z);
        a = std::atan2(m10, m00);
        c = 0;
    }
    return {a * kRadToDeg, b * kRadToDeg, c * kRadToDeg};
}

FbxTakes list_fbx_takes(std::span<const std::uint8_t> bytes) {
    FbxTakes out;
    ufbx_load_opts opts{};
    ufbx_error err{};
    ScenePtr scene(ufbx_load_memory(bytes.data(), bytes.size(), &opts, &err));
    if (!scene) {
        out.error = message(err);
        return out;
    }
    for (std::size_t i = 0; i < scene->anim_stacks.count; ++i) {
        const ufbx_anim_stack* s = scene->anim_stacks.data[i];
        out.names.emplace_back(s->name.data, s->name.length);
        double b = 0, e = 0;
        take_range(s, b, e);
        out.seconds.push_back(float(e - b));
    }
    return out;
}

BvhResult parse_fbx(std::span<const std::uint8_t> bytes, const FbxOptions& options) {
    BvhResult out;
    auto fail = [&](std::string why) {
        out.error = std::move(why);
        return out;
    };
    ufbx_load_opts opts{};
    opts.target_axes = {UFBX_COORDINATE_AXIS_POSITIVE_X, UFBX_COORDINATE_AXIS_POSITIVE_Y, UFBX_COORDINATE_AXIS_POSITIVE_Z};
    opts.target_unit_meters = 1.0;
    opts.space_conversion = UFBX_SPACE_CONVERSION_TRANSFORM_ROOT;
    opts.inherit_mode_handling = UFBX_INHERIT_MODE_HANDLING_COMPENSATE;
    opts.ignore_geometry = true;
    opts.ignore_embedded = true;
    opts.load_external_files = false;
    ufbx_error err{};
    ScenePtr scene(ufbx_load_memory(bytes.data(), bytes.size(), &opts, &err));
    if (!scene) return fail(message(err));

    // Joints: every bone node plus its ancestors below the scene root, parents first.
    const std::size_t N = scene->nodes.count;
    std::vector<char> keep(N, 0);
    bool any_bone = false;
    for (std::size_t i = 0; i < N; ++i) {
        const ufbx_node* n = scene->nodes.data[i];
        if (!n->bone || n->is_root) continue;
        any_bone = true;
        for (const ufbx_node* a = n; a && !a->is_root; a = a->parent) keep[a->typed_id] = 1;
    }
    if (!any_bone) return fail("the file has no skeleton (no bone or LimbNode nodes)");
    std::vector<const ufbx_node*> order;
    std::vector<int> index(N, -1);
    std::vector<const ufbx_node*> stack{scene->root_node};
    while (!stack.empty()) { // depth-first, children in file order
        const ufbx_node* n = stack.back();
        stack.pop_back();
        if (!n->is_root && keep[n->typed_id]) {
            index[n->typed_id] = int(order.size());
            order.push_back(n);
        }
        for (std::size_t c = n->children.count; c-- > 0;) stack.push_back(n->children.data[c]);
    }

    // Take.
    const ufbx_anim_stack* take = nullptr;
    double begin = 0, end = 0;
    if (!options.take.empty()) {
        for (std::size_t i = 0; i < scene->anim_stacks.count; ++i) {
            const ufbx_anim_stack* s = scene->anim_stacks.data[i];
            if (std::string_view(s->name.data, s->name.length) == options.take) take = s;
        }
        if (!take) return fail(std::format("no take named \"{}\"", options.take));
        take_range(take, begin, end);
    } else {
        for (std::size_t i = 0; i < scene->anim_stacks.count && !take; ++i)
            if (take_range(scene->anim_stacks.data[i], begin, end)) take = scene->anim_stacks.data[i];
        if (!take) return fail("the file has no animation take");
    }
    double fps = options.fps > 0 ? double(options.fps) : scene->settings.frames_per_second;
    if (!(fps > 0) || fps > 1000) fps = 30;
    const std::uint32_t frames = std::uint32_t(std::floor((end - begin) * fps + 1e-6)) + 1;
    constexpr std::uint32_t kMaxFrames = 1u << 20;
    if (frames > kMaxFrames) return fail(std::format("the take is too long ({} frames)", frames));

    // Rest pose: the file's static node transforms.
    const std::size_t J = order.size();
    std::vector<Quat> rest_r(J);
    std::vector<Vec3> rest_t(J);
    for (std::size_t j = 0; j < J; ++j) world_of(order[j], rest_r[j], rest_t[j]);

    Bvh b;
    b.joints.resize(J);
    for (std::size_t j = 0; j < J; ++j) {
        const ufbx_node* n = order[j];
        BvhJoint& bj = b.joints[j];
        bj.name.assign(n->name.data, n->name.length);
        bj.parent = (n->parent && !n->parent->is_root) ? index[n->parent->typed_id] : -1;
        bj.offset = bj.parent >= 0 ? rest_t[j] - rest_t[std::size_t(bj.parent)] : rest_t[j];
        bj.channels = {Channel::XPosition, Channel::YPosition, Channel::ZPosition,
                       Channel::ZRotation, Channel::XRotation, Channel::YRotation};
        bj.first_channel = b.channel_count;
        b.channel_count += 6;
    }
    b.frames = frames;
    b.frame_time = 1.0 / fps;
    b.values.resize(std::size_t(frames) * b.channel_count);

    std::vector<Quat> wr(J), delta(J);
    std::vector<Vec3> wt(J);
    for (std::uint32_t f = 0; f < frames; ++f) {
        const double t = std::min(begin + double(f) / fps, end);
        ScenePtr ev(ufbx_evaluate_scene(scene.get(), take->anim, t, nullptr, &err));
        if (!ev) return fail(std::format("frame {}: {}", f, message(err)));
        float* row = b.values.data() + std::size_t(f) * b.channel_count;
        for (std::size_t j = 0; j < J; ++j) {
            world_of(ev->nodes.data[order[j]->typed_id], wr[j], wt[j]);
            delta[j] = math::normalize(wr[j] * rest_r[j].conjugate());
            const int p = b.joints[j].parent;
            Quat local = delta[j];
            Vec3 pos = wt[j];
            if (p >= 0) {
                const Quat pc = delta[std::size_t(p)].conjugate();
                local = math::normalize(pc * delta[j]);
                pos = pc.rotate(wt[j] - wt[std::size_t(p)]);
            }
            const Vec3 e = zxy_degrees(local);
            float* c = row + b.joints[j].first_channel;
            c[0] = pos.x;
            c[1] = pos.y;
            c[2] = pos.z;
            c[3] = e.x;
            c[4] = e.y;
            c[5] = e.z;
        }
    }
    out.bvh = std::move(b);
    return out;
}

} // namespace gamut::anatomy::capture
