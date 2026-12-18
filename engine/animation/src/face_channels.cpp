// SPDX-License-Identifier: Apache-2.0
#include "face_channels.hpp"

#include <algorithm>
#include <atomic>

namespace victus::animation {

namespace {
std::atomic<std::uint32_t> g_face_frame{0};
}

std::uint32_t begin_face_frame() noexcept {
    std::uint32_t f = g_face_frame.fetch_add(1, std::memory_order_relaxed) + 1;
    if (f == 0) f = g_face_frame.fetch_add(1, std::memory_order_relaxed) + 1; // 0 means "never"
    return f;
}

void ensure_face_channels(ecs::World& world, scene::Entity holder) {
    if (!world.has<FaceChannelsState>(holder)) world.add<FaceChannelsState>(holder);
}

FaceChannel face_channel(ecs::World& world, scene::Entity holder, std::uint32_t index, std::uint32_t frame) {
    auto* w = world.get<MorphWeightsComponent>(holder);
    auto* st = world.get<FaceChannelsState>(holder);
    if (!w || !st) return {};
    if (w->weights.size() <= index) w->weights.resize(index + 1u, 0.0f);
    if (st->stamp.size() <= index) {
        st->stamp.resize(index + 1u, 0u);
        st->base.resize(index + 1u, 0.0f);
        st->out.resize(index + 1u, 0.0f);
        st->keep.resize(index + 1u, 0.0f);
    }
    float& v = w->weights[index];
    if (st->stamp[index] != frame) {
        // Untouched by the Animator since our output: compose on the base recorded then.
        if (st->stamp[index] != 0 && v == st->out[index]) v = st->base[index];
        else st->base[index] = v;
        st->stamp[index] = frame;
        st->keep[index] = 0.0f;
    }
    return {&v, st->base[index], &st->keep[index]};
}

void finish_face_channels(ecs::World& world, std::uint32_t frame) {
    world.each<FaceChannelsState, MorphWeightsComponent>([&](scene::Entity, FaceChannelsState& st, MorphWeightsComponent& w) {
        const std::size_t n = std::min(st.stamp.size(), w.weights.size());
        for (std::size_t i = 0; i < n; ++i) {
            if (st.stamp[i] == 0) continue;
            if (st.stamp[i] == frame) {
                st.out[i] = w.weights[i];
                continue;
            }
            // A layer let go of it: hand the weight back.
            if (w.weights[i] == st.out[i]) w.weights[i] = st.base[i];
            st.stamp[i] = 0;
        }
    });
}

} // namespace victus::animation
