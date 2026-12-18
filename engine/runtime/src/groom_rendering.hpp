// SPDX-License-Identifier: Apache-2.0
// Groom components drawn as strands (ADR-0370). Private to the runtime module.
#pragma once
#include "victus/core/hash.hpp"
#include "victus/groom/component.hpp"
#include "victus/groom/simulation.hpp"
#include "victus/render/gpu_context.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace victus::render {
class SceneRenderer;
struct Camera3D;
}
namespace victus::scene {
class Scene;
}
namespace victus::jobs {
class JobSystem;
}

namespace victus::runtime {

struct ExtractStats;

class GroomCache {
public:
    // Steps, deforms and submits every enabled Groom component of `scene` (after renderer.begin()).
    void extract(scene::Scene& scene, render::GpuContext& ctx, render::SceneRenderer& renderer, const render::Camera3D& camera,
                 std::uint32_t render_height, jobs::JobSystem* jobs, ExtractStats& stats);
    // Releases the GPU chunk meshes and every groom (their next use rebuilds them).
    void clear(render::GpuContext& ctx);
    [[nodiscard]] std::size_t instance_count() const noexcept { return instances_.size(); }

private:
    struct LayerState {
        groom::GuideSim sim;
        groom::SimSettings settings;
        groom::StrandBuffer strands;
        std::vector<math::Mat4> palette;
    };
    struct Instance {
        groom::GroomComponent key;
        groom::Groom groom;
        std::vector<LayerState> layers;
        std::chrono::steady_clock::time_point last_step{};
        bool stepped{false};
        std::uint64_t seen{0};
    };
    const render::GpuMesh* chunk_mesh(render::GpuContext& ctx, std::uint32_t points);

    std::unordered_map<Uuid, Instance, UuidHash> instances_;
    std::unordered_map<std::uint32_t, render::GpuMesh> chunk_meshes_;
    std::uint64_t calls_{0};
};

} // namespace victus::runtime
