// SPDX-License-Identifier: Apache-2.0
// Clip list on model import (ADR-0574): rename, split into time ranges and skip animation clips.
#include "gamut/assets/importers.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <set>

namespace gamut::assets {

json::Value ClipImportSettings::to_json() const {
    json::Value v = json::Value::object();
    v.set("source", source);
    if (!name.empty()) v.set("name", name);
    if (start != 0.0f) v.set("start", start);
    if (end >= 0.0f) v.set("end", end);
    if (skip) v.set("skip", true);
    if (loop && *loop && ping_pong) v.set("loop", "ping_pong");
    else if (loop) v.set("loop", *loop);
    return v;
}

Result<ClipImportSettings> ClipImportSettings::from_json(const json::Value& v) {
    ClipImportSettings c;
    if (!v.is_object() || !v["source"].is_string() || v["source"].as_string().empty())
        return Error{ErrorCode::ParseError, "clip entry needs a \"source\" clip name"};
    c.source = v["source"].as_string();
    if (v["name"].is_string()) c.name = v["name"].as_string();
    c.start = v["start"].as_float(0.0f);
    c.end = v["end"].as_float(-1.0f);
    if (!std::isfinite(c.start) || c.start < 0.0f) c.start = 0.0f;
    if (!std::isfinite(c.end)) c.end = -1.0f;
    c.skip = v["skip"].as_bool(false);
    if (v["loop"].is_bool()) c.loop = v["loop"].as_bool();
    if (v["loop"].as_string_or("") == "ping_pong") {
        c.loop = true;
        c.ping_pong = true;
    }
    return c;
}

namespace {

// Value of one key (the middle third of a cubic-spline key) as a component span.
std::span<const float> key_value(const animation::Channel& ch, std::size_t key) {
    const std::uint32_t n = ch.components();
    if (ch.interpolation == animation::Interpolation::CubicSpline) return {ch.values.data() + key * 3 * n + n, n};
    return {ch.values.data() + key * n, n};
}

// Samples any channel at `t` into `out` (components() floats).
void sample_into(const animation::Channel& ch, float t, std::vector<float>& out) {
    const std::uint32_t n = ch.components();
    out.assign(n, 0.0f);
    if (ch.times.empty()) return;
    if (ch.path == animation::Path::Rotation) {
        const math::Quat q = animation::sample_quat(ch, t);
        out = {q.x, q.y, q.z, q.w};
        return;
    }
    if (ch.path != animation::Path::Weights) {
        const math::Vec3 v = animation::sample_vec3(ch, t);
        out = {v.x, v.y, v.z};
        return;
    }
    // Weights: linear (or step) between keys.
    const auto& ts = ch.times;
    if (t <= ts.front()) {
        auto k = key_value(ch, 0);
        out.assign(k.begin(), k.end());
        return;
    }
    if (t >= ts.back()) {
        auto k = key_value(ch, ts.size() - 1);
        out.assign(k.begin(), k.end());
        return;
    }
    const std::size_t hi = static_cast<std::size_t>(std::upper_bound(ts.begin(), ts.end(), t) - ts.begin());
    const std::size_t lo = hi - 1;
    const float span = ts[hi] - ts[lo];
    const float f = ch.interpolation == animation::Interpolation::Step || span <= 0.0f ? 0.0f : (t - ts[lo]) / span;
    const auto a = key_value(ch, lo), b = key_value(ch, hi);
    for (std::uint32_t i = 0; i < n; ++i) out[i] = a[i] + (b[i] - a[i]) * f;
}

} // namespace

animation::Clip cut_clip(const animation::Clip& clip, float start, float end, std::string name) {
    animation::Clip out;
    out.name = std::move(name);
    start = std::max(0.0f, start);
    end = std::max(start, end);
    out.duration = end - start;
    std::vector<float> scratch;
    for (const animation::Channel& ch : clip.channels) {
        animation::Channel c;
        c.node = ch.node;
        c.path = ch.path;
        c.width = ch.width;
        c.interpolation = ch.interpolation == animation::Interpolation::Step ? animation::Interpolation::Step : animation::Interpolation::Linear;
        const auto push = [&](float t, std::span<const float> v) {
            c.times.push_back(t - start);
            c.values.insert(c.values.end(), v.begin(), v.end());
        };
        sample_into(ch, start, scratch);
        push(start, scratch);
        for (std::size_t k = 0; k < ch.times.size(); ++k)
            if (ch.times[k] > start && ch.times[k] < end) push(ch.times[k], key_value(ch, k));
        if (end > start) {
            sample_into(ch, end, scratch);
            push(end, scratch);
        }
        out.channels.push_back(std::move(c));
    }
    for (const animation::ClipMarker& m : clip.markers)
        if (m.time >= start && m.time <= end) out.markers.push_back({m.name, m.time - start});
    return out;
}

Result<void> apply_import_clips(CookedModel& model, std::span<const ClipImportSettings> clips) {
    if (clips.empty()) return {};
    const auto find = [&](std::string_view n) -> const animation::Clip* {
        for (const animation::Clip& c : model.animations)
            if (c.name == n) return &c;
        return nullptr;
    };
    std::set<std::string> replaced, skipped;
    for (const ClipImportSettings& e : clips) {
        const animation::Clip* src = find(e.source);
        if (!src) return Error{ErrorCode::NotFound, std::format("clip list: the file has no clip \"{}\"", e.source)};
        if (e.skip) skipped.insert(e.source);
        else replaced.insert(e.source);
    }
    std::vector<animation::Clip> out;
    std::set<std::string> names;
    // Unnamed sources first, in file order, then the list's clips in list order.
    for (const animation::Clip& c : model.animations)
        if (!replaced.contains(c.name) && !skipped.contains(c.name)) {
            names.insert(c.name);
            out.push_back(c);
        }
    for (const ClipImportSettings& e : clips) {
        if (e.skip) continue;
        const animation::Clip& src = *find(e.source);
        const float end = e.end < 0.0f ? src.duration : std::min(e.end, src.duration);
        const std::string name = e.name.empty() ? e.source : e.name;
        if (!(end > e.start))
            return Error{ErrorCode::InvalidArgument,
                         std::format("clip list: \"{}\" ends ({:.3g} s) at or before it starts ({:.3g} s)", name, end, e.start)};
        if (!names.insert(name).second) return Error{ErrorCode::InvalidArgument, std::format("clip list: two clips are called \"{}\"", name)};
        if (e.start <= 0.0f && end >= src.duration) {
            // The whole clip: keep its keys (and cubic tangents) exactly.
            animation::Clip whole = src;
            whole.name = name;
            out.push_back(std::move(whole));
        } else {
            out.push_back(cut_clip(src, e.start, end, name));
        }
        if (e.loop)
            out.back().loop = !*e.loop ? animation::ClipLoop::Once : e.ping_pong ? animation::ClipLoop::PingPong : animation::ClipLoop::Loop;
    }
    model.animations = std::move(out);
    return {};
}

} // namespace gamut::assets
