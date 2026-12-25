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
    if (!layers.empty()) {
        const auto vec = [](math::Vec3 x) {
            json::Value a = json::Value::array();
            a.push(x.x);
            a.push(x.y);
            a.push(x.z);
            return a;
        };
        json::Value ls = json::Value::array();
        for (const ClipBoneLayer& l : layers) {
            json::Value lv = json::Value::object();
            lv.set("bone", l.bone);
            json::Value keys = json::Value::array();
            for (const ClipLayerKey& k : l.keys) {
                json::Value kv = json::Value::object();
                kv.set("time", k.time);
                if (k.translation != math::Vec3{}) kv.set("translation", vec(k.translation));
                if (k.rotation != math::Vec3{}) kv.set("rotation", vec(k.rotation));
                keys.push(std::move(kv));
            }
            lv.set("keys", std::move(keys));
            ls.push(std::move(lv));
        }
        v.set("layers", std::move(ls));
    }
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
    if (const json::Value* ls = v.find("layers"); ls && ls->is_array()) {
        const auto vec = [](const json::Value& a) {
            math::Vec3 x{};
            if (a.is_array() && a.size() == 3) x = {a[0].as_float(), a[1].as_float(), a[2].as_float()};
            if (!std::isfinite(x.x) || !std::isfinite(x.y) || !std::isfinite(x.z)) x = {};
            return x;
        };
        for (const json::Value& lv : ls->as_array()) {
            if (!lv["bone"].is_string() || lv["bone"].as_string().empty())
                return Error{ErrorCode::ParseError, std::format("clip \"{}\": a layer needs a \"bone\" name", c.source)};
            ClipBoneLayer l;
            l.bone = lv["bone"].as_string();
            if (lv["keys"].is_array())
                for (const json::Value& kv : lv["keys"].as_array()) {
                    ClipLayerKey k;
                    k.time = kv["time"].as_float(0.0f);
                    if (!std::isfinite(k.time) || k.time < 0.0f) k.time = 0.0f;
                    k.translation = vec(kv["translation"]);
                    k.rotation = vec(kv["rotation"]);
                    set_layer_key(l, k);
                }
            c.layers.push_back(std::move(l));
        }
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

void set_layer_key(ClipBoneLayer& layer, const ClipLayerKey& key) {
    for (ClipLayerKey& k : layer.keys)
        if (std::abs(k.time - key.time) < 0.001f) {
            k = key;
            return;
        }
    const auto at = std::ranges::upper_bound(layer.keys, key.time, {}, &ClipLayerKey::time);
    layer.keys.insert(at, key);
}

ClipLayerKey sample_layer(const ClipBoneLayer& layer, float time) noexcept {
    ClipLayerKey out;
    out.time = time;
    const auto& ks = layer.keys;
    if (ks.empty()) return out;
    if (time <= ks.front().time) {
        out = ks.front();
    } else if (time >= ks.back().time) {
        out = ks.back();
    } else {
        std::size_t hi = 1;
        while (hi < ks.size() && ks[hi].time < time) ++hi;
        const ClipLayerKey& a = ks[hi - 1];
        const ClipLayerKey& b = ks[hi];
        const float span = b.time - a.time;
        const float f = span > 0.0f ? (time - a.time) / span : 0.0f;
        out.translation = a.translation + (b.translation - a.translation) * f;
        out.rotation = a.rotation + (b.rotation - a.rotation) * f;
    }
    out.time = time;
    return out;
}

Result<void> apply_bone_layers(animation::Clip& clip, std::span<const ModelNode> nodes, std::span<const ClipBoneLayer> layers) {
    constexpr float kDeg = 3.14159265358979f / 180.0f;
    for (const ClipBoneLayer& layer : layers) {
        if (layer.keys.empty()) continue;
        std::uint32_t node = 0;
        while (node < nodes.size() && nodes[node].name != layer.bone) ++node;
        if (node >= nodes.size())
            return Error{ErrorCode::NotFound, std::format("clip \"{}\": the model has no bone \"{}\"", clip.name, layer.bone)};
        const bool moves = std::ranges::any_of(layer.keys, [](const ClipLayerKey& k) { return k.translation != math::Vec3{}; });
        const bool turns = std::ranges::any_of(layer.keys, [](const ClipLayerKey& k) { return k.rotation != math::Vec3{}; });
        const auto channel_of = [&](animation::Path path) -> animation::Channel* {
            for (animation::Channel& ch : clip.channels)
                if (ch.node == node && ch.path == path) return &ch;
            return nullptr;
        };
        // Key times: the bone's own keys plus the layer's, inside the clip.
        std::vector<float> times;
        for (const animation::Path p : {animation::Path::Translation, animation::Path::Rotation})
            if (const animation::Channel* ch = channel_of(p)) times.insert(times.end(), ch->times.begin(), ch->times.end());
        for (const ClipLayerKey& k : layer.keys) times.push_back(std::min(k.time, clip.duration));
        if (clip.duration > 0.0f) {
            times.push_back(0.0f);
            times.push_back(clip.duration);
        }
        std::ranges::sort(times);
        times.erase(std::unique(times.begin(), times.end(), [](float a, float b) { return std::abs(a - b) < 1e-5f; }), times.end());
        const auto rebuild = [&](animation::Path path) {
            const animation::Channel* old = channel_of(path);
            animation::Channel next;
            next.node = node;
            next.path = path;
            next.interpolation = old && old->interpolation == animation::Interpolation::Step ? animation::Interpolation::Step
                                                                                              : animation::Interpolation::Linear;
            for (const float t : times) {
                const ClipLayerKey off = sample_layer(layer, t);
                next.times.push_back(t);
                if (path == animation::Path::Translation) {
                    const math::Vec3 base = old ? animation::sample_vec3(*old, t) : nodes[node].translation;
                    const math::Vec3 v = base + off.translation;
                    next.values.insert(next.values.end(), {v.x, v.y, v.z});
                } else {
                    const math::Quat base = old ? animation::sample_quat(*old, t) : nodes[node].rotation;
                    const math::Quat d = math::Quat::euler(off.rotation.x * kDeg, off.rotation.y * kDeg, off.rotation.z * kDeg);
                    const math::Quat q = math::normalize(base * d);
                    next.values.insert(next.values.end(), {q.x, q.y, q.z, q.w});
                }
            }
            if (animation::Channel* ch = channel_of(path)) *ch = std::move(next);
            else clip.channels.push_back(std::move(next));
        };
        if (moves) rebuild(animation::Path::Translation);
        if (turns) rebuild(animation::Path::Rotation);
    }
    return {};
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
        if (!e.layers.empty())
            if (auto r = apply_bone_layers(out.back(), model.nodes, e.layers); !r) return std::move(r).error();
    }
    model.animations = std::move(out);
    return {};
}

} // namespace gamut::assets
