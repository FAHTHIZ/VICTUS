// SPDX-License-Identifier: Apache-2.0
// Parallel system scheduling benchmark (ADR-0502): one PostUpdate pass of the built-in
// "particles.update" and "audio.update" systems, the batch the player runs, once in order on
// one thread and once with the scheduler running the batch on a worker pool. Particles use no
// internal parallel_for here, so the difference is the cross-system overlap alone. Items are
// live particles plus audio sources.
#include "bench_harness.hpp"

#include "victus/audio/audio.hpp"
#include "victus/core/jobs.hpp"
#include "victus/gameplay/gameplay.hpp"
#include "victus/particles/particles.hpp"

#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

using namespace victus;

int main(int argc, char** argv) {
    bench::Harness h(bench::parse_options(argc, argv));
    const auto dir = std::filesystem::temp_directory_path() / "victus_schedule_bench";
    std::filesystem::create_directories(dir);
    std::vector<float> tone(48000);
    for (std::size_t i = 0; i < tone.size(); ++i) tone[i] = 0.2f * std::sin(static_cast<float>(i) * 0.0576f);
    if (!audio::write_wav(dir / "tone.wav", tone.data(), tone.size(), 1, 48000)) return 1;
    audio::register_components();
    jobs::JobSystem workers(0);
    for (const bool threaded : {false, true}) {
        audio::EngineOptions o;
        o.assets_root = dir;
        o.null_device = true;
        o.max_voices = 256;
        auto a = audio::AudioEngine::create(o);
        if (!a) return 1;
        scene::Scene s;
        s.world().add<audio::AudioListenerComponent>(s.create("listener"));
        constexpr int kSources = 256, kEmitters = 24;
        for (int i = 0; i < kSources; ++i) {
            const auto e = s.create("src");
            s.world().get<scene::Transform>(e)->position = {std::cos(static_cast<float>(i)) * 5, 0, std::sin(static_cast<float>(i)) * 5};
            auto& c = s.world().add<audio::AudioSourceComponent>(e);
            c.clip = "tone.wav";
            c.loop = true;
            c.spatial = true;
        }
        for (int i = 0; i < kEmitters; ++i) {
            const auto e = s.create("fx");
            s.world().get<scene::Transform>(e)->position = {static_cast<float>(i % 6) * 2.0f, 0, static_cast<float>(i / 6) * 2.0f};
            auto& c = s.world().add<particles::ParticleEmitterComponent>(e);
            c.seed = static_cast<std::uint32_t>(i + 1);
            c.max_particles = 256;
            c.rate = 400;
            c.lifetime_min = 0.5f;
            c.lifetime_max = 0.7f;
            c.gravity = {0, -2, 0};
            c.drag = 0.5f;
        }
        particles::ParticleSystem ps; // serial inside: measure cross-system overlap only
        gameplay::Simulation sim;
        sim.jobs = threaded ? &workers : nullptr;
        particles::add_particle_systems(sim, ps);
        audio::add_audio_systems(sim, **a);
        for (int f = 0; f < 120; ++f) sim.tick(s, 1.0f / 60.0f); // steady state
        const std::uint64_t items = ps.stats().alive + static_cast<std::uint64_t>(kSources);
        h.run(std::string("schedule/postupdate_particles_audio_") + (threaded ? "parallel" : "serial"), items,
              [&] { sim.tick(s, 1.0f / 60.0f); });
        if (threaded && sim.parallel_batches() == 0) return 3;
    }
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    return h.finish();
}
