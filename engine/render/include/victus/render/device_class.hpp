// SPDX-License-Identifier: Apache-2.0
// Device-class quality selection (ADR-0127): picks a starting quality tier from what the player
// can see about the device (GPU name, phone or not, RAM, compute support), the way Unity's
// Android quality presets and Unreal's device profiles do, so `rendering.quality = "auto"` runs
// at Low on an entry-level Mali and at High on a flagship Adreno without per-game tuning.
#pragma once

#include "victus/render/scene_renderer.hpp"

#include <cstdint>
#include <string>

namespace victus::render {

struct DeviceProfile {
    std::string gpu;            // rhi::DeviceCapabilities::driver_name, e.g. "vulkan (Mali-G52 MC2, ...)"
    bool mobile{false};         // Android or iOS
    std::uint32_t ram_mb{0};    // system RAM; 0 = unknown
    bool compute{true};         // compute pipelines (SSAO, occlusion culling, GPU particles)
};

// The GPU families the classifier knows. Unknown keeps the platform default.
enum class GpuFamily : std::uint8_t { Unknown, Software, Mali, Adreno, PowerVr, Xclipse, Apple, IntelIntegrated, Desktop };

struct DeviceClass {
    QualityTier tier{QualityTier::High};
    GpuFamily family{GpuFamily::Unknown};
    std::string reason; // one line for logs and `victus run`, e.g. "Mali-G52: entry-level GPU"
};

// `fallback` is used when nothing about the device says otherwise (the project's phone or desktop
// tier). RAM and missing compute only ever lower the result.
[[nodiscard]] DeviceClass classify_device(const DeviceProfile& device, QualityTier fallback);

// Asset residency defaults for `rendering.asset_budget_mb = -1` ("auto", ADR-0302). Phones share
// one pool of RAM between the OS, the game's CPU heap and the GPU, and the OS kills a game that
// grows too far, so on mobile the budget is a sixth of system RAM (256 MB to 1536 MB, in 64 MB
// steps; 512 MB when RAM is unknown; three quarters of that at the Low tier) and texture mip
// streaming is on. On desktop the budget stays unlimited and streaming stays as the project says,
// so "auto" changes nothing there.
struct ResidencyPolicy {
    std::uint32_t budget_mb{0}; // 0 = unlimited
    bool mip_streaming{false};
    std::string reason;
};
[[nodiscard]] ResidencyPolicy residency_policy(const DeviceProfile& device, QualityTier tier);

} // namespace victus::render
