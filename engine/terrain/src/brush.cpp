// SPDX-License-Identifier: Apache-2.0
// Terrain editing (ADR-0063): sculpt and paint brushes, region snapshots and ray queries.
#include "gamut/terrain/terrain.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace gamut::terrain {

namespace {

float cell_x(const Heightfield& hf, math::Vec3 size) noexcept { return size.x / static_cast<float>(hf.resolution - 1); }
float cell_z(const Heightfield& hf, math::Vec3 size) noexcept { return size.z / static_cast<float>(hf.resolution - 1); }

SampleRect clamp_rect(const Heightfield& hf, SampleRect r) noexcept {
    const auto last = static_cast<std::int32_t>(hf.resolution) - 1;
    r.x0 = std::max(r.x0, 0);
    r.z0 = std::max(r.z0, 0);
    r.x1 = std::min(r.x1, last);
    r.z1 = std::min(r.z1, last);
    return r;
}


std::uint32_t mix(std::uint32_t x) noexcept {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

// Value noise in -1..1 on integer lattice points, smoothly interpolated.
float lattice(std::int32_t x, std::int32_t z, std::uint32_t seed) noexcept {
    const std::uint32_t h = mix(static_cast<std::uint32_t>(x) * 0x8DA6B343u ^ static_cast<std::uint32_t>(z) * 0xD8163841u ^ seed * 0xCB1AB31Fu);
    return static_cast<float>(h >> 8) / static_cast<float>(1u << 23) - 1.0f;
}
float value_noise(float x, float z, std::uint32_t seed) noexcept {
    const float fx = std::floor(x), fz = std::floor(z);
    const auto ix = static_cast<std::int32_t>(fx), iz = static_cast<std::int32_t>(fz);
    float tx = x - fx, tz = z - fz;
    tx = tx * tx * (3 - 2 * tx);
    tz = tz * tz * (3 - 2 * tz);
    const float a = lattice(ix, iz, seed), b = lattice(ix + 1, iz, seed), c = lattice(ix, iz + 1, seed), d = lattice(ix + 1, iz + 1, seed);
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * tz;
}

// Hydraulic droplets and one pass of slope collapse inside `area` (Erode). Heights are worked
// in metres so slopes are real; each change is scaled by the brush weight where it lands.
void erode_area(Heightfield& hf, math::Vec3 size, const Brush& b, SampleRect area, float sx, float sz, float cx, float cz,
                float strength, float amount) {
    const float hs = std::max(size.y, 1e-6f);
    const float cell = std::max(0.5f * (cx + cz), 1e-4f);
    const auto at = [&](std::int32_t x, std::int32_t z) -> float& {
        return hf.heights[hf.index(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(z))];
    };
    const auto weight = [&](float x, float z) {
        const float dx = (x - sx) * cx, dz = (z - sz) * cz;
        return brush_weight(b, std::sqrt(dx * dx + dz * dz));
    };
    const auto inside = [&](float x, float z) {
        return x >= static_cast<float>(area.x0) && z >= static_cast<float>(area.z0) && x < static_cast<float>(area.x1) &&
               z < static_cast<float>(area.z1);
    };
    // Height (metres) and gradient (metres per cell) by bilinear interpolation.
    const auto sample = [&](float x, float z, float& gx, float& gz) {
        const auto ix = static_cast<std::int32_t>(std::floor(x)), iz = static_cast<std::int32_t>(std::floor(z));
        const float u = x - static_cast<float>(ix), v = z - static_cast<float>(iz);
        const float h00 = at(ix, iz) * hs, h10 = at(ix + 1, iz) * hs, h01 = at(ix, iz + 1) * hs, h11 = at(ix + 1, iz + 1) * hs;
        gx = (h10 - h00) * (1 - v) + (h11 - h01) * v;
        gz = (h01 - h00) * (1 - u) + (h11 - h10) * u;
        return h00 * (1 - u) * (1 - v) + h10 * u * (1 - v) + h01 * (1 - u) * v + h11 * u * v;
    };
    const auto deposit = [&](float x, float z, float metres) { // metres > 0 adds, < 0 removes
        const auto ix = static_cast<std::int32_t>(std::floor(x)), iz = static_cast<std::int32_t>(std::floor(z));
        const float u = x - static_cast<float>(ix), v = z - static_cast<float>(iz);
        const float k = metres / hs;
        at(ix, iz) = std::clamp(at(ix, iz) + k * (1 - u) * (1 - v), 0.0f, 1.0f);
        at(ix + 1, iz) = std::clamp(at(ix + 1, iz) + k * u * (1 - v), 0.0f, 1.0f);
        at(ix, iz + 1) = std::clamp(at(ix, iz + 1) + k * (1 - u) * v, 0.0f, 1.0f);
        at(ix + 1, iz + 1) = std::clamp(at(ix + 1, iz + 1) + k * u * v, 0.0f, 1.0f);
    };
    constexpr float kInertia = 0.05f, kCapacity = 4.0f, kMinCapacity = 0.01f, kErode = 0.3f, kDeposit = 0.3f, kEvaporate = 0.02f,
                    kGravity = 4.0f;
    const float effort = strength * std::min(amount * 8.0f, 1.0f);
    const auto droplets = static_cast<int>(std::clamp(static_cast<float>(area.count()) * 0.25f * effort, 4.0f, 4000.0f));
    std::uint32_t rng = mix(b.seed * 0x9E3779B9u ^ std::bit_cast<std::uint32_t>(sx) ^ mix(std::bit_cast<std::uint32_t>(sz)));
    const auto next = [&]() {
        rng = mix(rng + 0x6D2B79F5u);
        return static_cast<float>(rng >> 8) / static_cast<float>(1u << 24);
    };
    const float rx = b.radius / cx, rz = b.radius / cz;
    for (int d = 0; d < droplets; ++d) {
        const float ang = next() * 6.2831853f, rad = std::sqrt(next());
        float x = sx + std::cos(ang) * rad * rx, z = sz + std::sin(ang) * rad * rz;
        if (!inside(x, z)) continue;
        float dirx = 0, dirz = 0, speed = 1, water = 1, sediment = 0;
        for (int life = 0; life < 48; ++life) {
            float gx = 0, gz = 0;
            const float h = sample(x, z, gx, gz);
            dirx = dirx * kInertia - gx * (1 - kInertia);
            dirz = dirz * kInertia - gz * (1 - kInertia);
            const float len = std::sqrt(dirx * dirx + dirz * dirz);
            if (len < 1e-6f) break;
            dirx /= len;
            dirz /= len;
            const float nx = x + dirx, nz = z + dirz;
            if (!inside(nx, nz)) break;
            float ngx = 0, ngz = 0;
            const float dh = sample(nx, nz, ngx, ngz) - h;
            const float w = weight(x, z) * effort;
            const float capacity = std::max(-dh / cell * speed * water * kCapacity, kMinCapacity) * cell * 0.1f;
            if (sediment > capacity || dh > 0) {
                const float put = dh > 0 ? std::min(dh, sediment) : (sediment - capacity) * kDeposit;
                sediment -= put;
                deposit(x, z, put * w);
            } else {
                const float take = std::min((capacity - sediment) * kErode, -dh);
                sediment += take;
                deposit(x, z, -take * w);
            }
            speed = std::sqrt(std::max(0.0f, speed * speed - dh / cell * kGravity));
            water *= 1 - kEvaporate;
            x = nx;
            z = nz;
        }
    }
    // Slope collapse: material above the talus angle (about 40 degrees) slides to lower neighbours.
    const float talus = 0.84f * cell; // tan(40 deg) metres per cell
    const HeightfieldRegion before = copy_region(hf, area);
    const auto old = [&](std::int32_t x, std::int32_t z) {
        return before.heights[static_cast<std::size_t>(z - before.rect.z0) * static_cast<std::size_t>(before.rect.x1 - before.rect.x0 + 1) +
                              static_cast<std::size_t>(x - before.rect.x0)] * hs;
    };
    for (std::int32_t z = area.z0 + 1; z < area.z1; ++z)
        for (std::int32_t x = area.x0 + 1; x < area.x1; ++x) {
            const float w = weight(static_cast<float>(x), static_cast<float>(z)) * effort;
            if (w <= 0) continue;
            const float h = old(x, z);
            static constexpr std::int32_t kN[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (const auto& n : kN) {
                const float diff = h - old(x + n[0], z + n[1]);
                if (diff <= talus) continue;
                const float move = (diff - talus) * 0.125f * w / hs;
                at(x, z) = std::clamp(at(x, z) - move, 0.0f, 1.0f);
                at(x + n[0], z + n[1]) = std::clamp(at(x + n[0], z + n[1]) + move, 0.0f, 1.0f);
            }
        }
}

} // namespace

math::Mat4 rigid_matrix(const math::Mat4& world) noexcept {
    math::Mat4 m = world;
    for (int c = 0; c < 3; ++c) {
        const math::Vec3 axis = m.c[c].xyz();
        const float len = math::length(axis);
        math::Vec3 unit{c == 0 ? 1.0f : 0.0f, c == 1 ? 1.0f : 0.0f, c == 2 ? 1.0f : 0.0f};
        if (len > 1e-8f) unit = axis * (1.0f / len);
        m.c[c] = math::Vec4(unit, 0.0f);
    }
    return m;
}

void SampleRect::merge(const SampleRect& o) noexcept {
    if (o.empty()) return;
    if (empty()) {
        *this = o;
        return;
    }
    x0 = std::min(x0, o.x0);
    z0 = std::min(z0, o.z0);
    x1 = std::max(x1, o.x1);
    z1 = std::max(z1, o.z1);
}

std::string_view brush_mode_name(BrushMode mode) noexcept {
    switch (mode) {
    case BrushMode::Raise: return "Raise";
    case BrushMode::Lower: return "Lower";
    case BrushMode::Smooth: return "Smooth";
    case BrushMode::Flatten: return "Flatten";
    case BrushMode::Paint: return "Paint";
    case BrushMode::Plant: return "Plant";
    case BrushMode::Clear: return "Clear";
    case BrushMode::Hole: return "Hole";
    case BrushMode::Fill: return "Fill";
    case BrushMode::Noise: return "Noise";
    case BrushMode::Erode: return "Erode";
    case BrushMode::Terrace: return "Terrace";
    }
    return "Raise";
}

float brush_weight(const Brush& brush, float distance) noexcept {
    const float r = std::max(brush.radius, 1e-4f);
    if (!(distance < r)) return 0.0f;
    const float falloff = std::clamp(brush.falloff, 0.0f, 1.0f);
    const float inner = 1.0f - falloff;
    const float d = std::max(distance, 0.0f) / r;
    if (d <= inner || falloff <= 0.0f) return 1.0f;
    const float t = std::clamp((d - inner) / falloff, 0.0f, 1.0f);
    return 1.0f - t * t * (3.0f - 2.0f * t);
}

SampleRect apply_brush(Heightfield& hf, math::Vec3 size, const Brush& brush, float x, float z, float amount) {
    if (hf.empty() || !std::isfinite(x) || !std::isfinite(z) || !(amount > 0.0f) || !std::isfinite(amount)) return {};
    const float strength = std::clamp(brush.strength, 0.0f, 1.0f);
    if (strength <= 0.0f) return {};
    const float cx = cell_x(hf, size), cz = cell_z(hf, size);
    const float radius = std::clamp(brush.radius, 1e-3f, std::max(size.x, size.z) * 2.0f);
    // Sample coordinates of the centre (sample 0 at -size/2).
    const float sx = (x + size.x * 0.5f) / cx, sz = (z + size.z * 0.5f) / cz;
    const SampleRect area = clamp_rect(hf, {static_cast<std::int32_t>(std::floor(sx - radius / cx)),
                                            static_cast<std::int32_t>(std::floor(sz - radius / cz)),
                                            static_cast<std::int32_t>(std::ceil(sx + radius / cx)),
                                            static_cast<std::int32_t>(std::ceil(sz + radius / cz))});
    if (area.empty()) return {};
    Brush b = brush;
    b.radius = radius;
    // Smoothing reads the unmodified neighbourhood.
    HeightfieldRegion source;
    if (brush.mode == BrushMode::Smooth)
        source = copy_region(hf, {area.x0 - 1, area.z0 - 1, area.x1 + 1, area.z1 + 1});
    const auto original = [&](std::int32_t ix, std::int32_t iz) {
        ix = std::clamp(ix, source.rect.x0, source.rect.x1);
        iz = std::clamp(iz, source.rect.z0, source.rect.z1);
        return source.heights[static_cast<std::size_t>(iz - source.rect.z0) * static_cast<std::size_t>(source.rect.x1 - source.rect.x0 + 1) +
                              static_cast<std::size_t>(ix - source.rect.x0)];
    };
    const float height_scale = size.y > 1e-6f ? 1.0f / size.y : 0.0f;
    const math::Vec4 onehot{brush.layer == 0 ? 1.0f : 0.0f, brush.layer == 1 ? 1.0f : 0.0f, brush.layer == 2 ? 1.0f : 0.0f,
                            brush.layer == 3 ? 1.0f : 0.0f};
    const bool foliage_mode = brush.mode == BrushMode::Plant || brush.mode == BrushMode::Clear;
    // Plant and Clear write one density channel: the shared mask or a species' own (ADR-0955).
    std::vector<std::uint8_t>* density_mask = nullptr;
    if (foliage_mode) {
        if (brush.channel > kFoliageChannels) return {};
        if (brush.mode == BrushMode::Plant && !hf.has_foliage_mask(brush.channel)) return {}; // already full everywhere
        hf.ensure_foliage_mask(brush.channel);
        density_mask = hf.foliage_mask(brush.channel);
    }
    if (brush.mode == BrushMode::Fill && !hf.has_holes()) return {}; // nothing to fill
    if (brush.mode == BrushMode::Hole) hf.ensure_hole_mask();
    if (brush.mode == BrushMode::Erode) {
        const HeightfieldRegion before = copy_region(hf, area);
        erode_area(hf, size, b, area, sx, sz, cx, cz, strength, amount);
        SampleRect changed;
        std::size_t k = 0;
        for (std::int32_t iz = area.z0; iz <= area.z1; ++iz)
            for (std::int32_t ix = area.x0; ix <= area.x1; ++ix, ++k)
                if (hf.heights[hf.index(static_cast<std::uint32_t>(ix), static_cast<std::uint32_t>(iz))] != before.heights[k])
                    changed.merge({ix, iz, ix, iz});
        if (!changed.empty()) hf.touch(changed.x0, changed.z0, changed.x1, changed.z1);
        return changed;
    }
    const float noise_scale = std::isfinite(brush.scale) ? std::max(brush.scale, 0.05f) : 8.0f;
    const float step = std::isfinite(brush.step) && brush.step > 1e-3f ? brush.step * height_scale : 0.0f;
    SampleRect changed;
    for (std::int32_t iz = area.z0; iz <= area.z1; ++iz)
        for (std::int32_t ix = area.x0; ix <= area.x1; ++ix) {
            const float dx = (static_cast<float>(ix) - sx) * cx, dz = (static_cast<float>(iz) - sz) * cz;
            const float w = brush_weight(b, std::sqrt(dx * dx + dz * dz));
            if (w <= 0.0f) continue;
            const std::size_t i = hf.index(static_cast<std::uint32_t>(ix), static_cast<std::uint32_t>(iz));
            bool did = false;
            switch (brush.mode) {
            case BrushMode::Raise:
            case BrushMode::Lower: {
                const float sign = brush.mode == BrushMode::Raise ? 1.0f : -1.0f;
                const float h = std::clamp(hf.heights[i] + sign * strength * amount * w * radius * 0.5f * height_scale, 0.0f, 1.0f);
                did = h != hf.heights[i];
                hf.heights[i] = h;
                break;
            }
            case BrushMode::Smooth: {
                float sum = 0.0f;
                for (std::int32_t oz = -1; oz <= 1; ++oz)
                    for (std::int32_t ox = -1; ox <= 1; ++ox) sum += original(ix + ox, iz + oz);
                const float k = std::clamp(strength * amount * w * 8.0f, 0.0f, 1.0f);
                const float h = hf.heights[i] + (sum / 9.0f - hf.heights[i]) * k;
                did = h != hf.heights[i];
                hf.heights[i] = h;
                break;
            }
            case BrushMode::Flatten: {
                const float k = std::clamp(strength * amount * w * 4.0f, 0.0f, 1.0f);
                const float h = hf.heights[i] + (std::clamp(brush.target, 0.0f, 1.0f) - hf.heights[i]) * k;
                did = h != hf.heights[i];
                hf.heights[i] = h;
                break;
            }
            case BrushMode::Paint: {
                if (brush.layer >= kLayerCount) break;
                const float k = std::clamp(strength * amount * w * 4.0f, 0.0f, 1.0f);
                const math::Vec4 cur = unpack_weights(hf.splat[i]);
                math::Vec4 next;
                for (int l = 0; l < 4; ++l) next[l] = cur[l] + (onehot[l] - cur[l]) * k;
                std::uint32_t packed = pack_weights(next);
                // Quantization can stall a slow stroke: always move at least one step.
                if (packed == hf.splat[i] && k > 0.0f && cur[static_cast<int>(brush.layer)] < 1.0f) {
                    for (int l = 0; l < 4; ++l) next[l] = cur[l] + (onehot[l] - cur[l]) * std::max(k, 2.0f / 255.0f);
                    packed = pack_weights(next);
                }
                did = packed != hf.splat[i];
                hf.splat[i] = packed;
                break;
            }
            case BrushMode::Plant:
            case BrushMode::Clear: {
                // Like Paint: a full-strength dab moves most of the way; at least one step.
                const float k = std::clamp(strength * amount * w * 4.0f, 0.0f, 1.0f);
                std::uint8_t& cell = (*density_mask)[i];
                const float cur = static_cast<float>(cell);
                const float goal = brush.mode == BrushMode::Plant ? 255.0f : 0.0f;
                float next = cur + (goal - cur) * k;
                if (k > 0.0f && std::lround(next) == std::lround(cur) && cur != goal) next = cur + (goal > cur ? 1.0f : -1.0f);
                const auto v = static_cast<std::uint8_t>(std::clamp(std::lround(next), 0l, 255l));
                did = v != cell;
                cell = v;
                break;
            }
            case BrushMode::Noise: {
                // Four octaves of value noise at terrain-local position: repeated dabs build the
                // same pattern instead of fuzz.
                const float px = static_cast<float>(ix) * cx / noise_scale, pz = static_cast<float>(iz) * cz / noise_scale;
                float n = 0, amp = 1, freq = 1, norm = 0;
                for (int o = 0; o < 4; ++o) {
                    n += value_noise(px * freq, pz * freq, brush.seed + static_cast<std::uint32_t>(o) * 101u) * amp;
                    norm += amp;
                    amp *= 0.5f;
                    freq *= 2.0f;
                }
                n /= norm;
                const float h = std::clamp(hf.heights[i] + n * strength * amount * w * noise_scale * 0.5f * height_scale, 0.0f, 1.0f);
                did = h != hf.heights[i];
                hf.heights[i] = h;
                break;
            }
            case BrushMode::Terrace: {
                if (step <= 0) break;
                // Flat treads with a short riser in the top fifth of each step.
                const float t = hf.heights[i] / step;
                const float base = std::floor(t), f = t - base;
                const float goal = std::clamp((base + std::clamp((f - 0.8f) / 0.2f, 0.0f, 1.0f)) * step, 0.0f, 1.0f);
                const float k = std::clamp(strength * amount * w * 4.0f, 0.0f, 1.0f);
                const float h = hf.heights[i] + (goal - hf.heights[i]) * k;
                did = h != hf.heights[i];
                hf.heights[i] = h;
                break;
            }
            case BrushMode::Erode: break; // handled above
            case BrushMode::Hole:
            case BrushMode::Fill: {
                // Binary: the inner half of the brush's weight cuts or closes.
                if (w < 0.5f) break;
                const std::uint8_t v = brush.mode == BrushMode::Hole ? 1u : 0u;
                did = hf.holes[i] != v;
                hf.holes[i] = v;
                break;
            }
            }
            if (did) changed.merge({ix, iz, ix, iz});
        }
    if (!changed.empty()) hf.touch(changed.x0, changed.z0, changed.x1, changed.z1);
    return changed;
}

HeightfieldRegion copy_region(const Heightfield& hf, SampleRect rect) {
    HeightfieldRegion out;
    if (hf.empty()) return out;
    out.rect = clamp_rect(hf, rect);
    if (out.rect.empty()) return out;
    out.heights.reserve(out.rect.count());
    out.splat.reserve(out.rect.count());
    const bool mask = hf.has_foliage_mask(), holes = hf.has_holes();
    if (mask) out.foliage.reserve(out.rect.count());
    if (holes) out.holes.reserve(out.rect.count());
    for (std::int32_t z = out.rect.z0; z <= out.rect.z1; ++z)
        for (std::int32_t x = out.rect.x0; x <= out.rect.x1; ++x) {
            const std::size_t i = hf.index(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(z));
            out.heights.push_back(hf.heights[i]);
            out.splat.push_back(hf.splat[i]);
            if (mask) out.foliage.push_back(hf.foliage[i]);
            if (holes) out.holes.push_back(hf.holes[i]);
        }
    for (std::uint32_t c = 1; c <= kFoliageChannels; ++c) {
        if (!hf.has_foliage_mask(c)) continue;
        const std::vector<std::uint8_t>& src = hf.foliage_channels[c - 1];
        std::vector<std::uint8_t>& dst = out.foliage_channels[c - 1];
        dst.reserve(out.rect.count());
        for (std::int32_t z = out.rect.z0; z <= out.rect.z1; ++z)
            for (std::int32_t x = out.rect.x0; x <= out.rect.x1; ++x)
                dst.push_back(src[hf.index(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(z))]);
    }
    return out;
}

void paste_region(Heightfield& hf, const HeightfieldRegion& region) {
    const SampleRect r = region.rect;
    if (hf.empty() || r.empty() || r.x0 < 0 || r.z0 < 0 || r.x1 >= static_cast<std::int32_t>(hf.resolution) ||
        r.z1 >= static_cast<std::int32_t>(hf.resolution) || region.heights.size() != r.count() || region.splat.size() != r.count())
        return;
    // A region without a mask was copied before the first foliage stroke: full density.
    const bool mask = region.foliage.size() == r.count();
    if (mask || hf.has_foliage_mask()) hf.ensure_foliage_mask();
    // Likewise a region without holes was copied before the first cut: solid.
    const bool holes = region.holes.size() == r.count();
    if (holes) hf.ensure_hole_mask();
    std::size_t k = 0;
    for (std::int32_t z = r.z0; z <= r.z1; ++z)
        for (std::int32_t x = r.x0; x <= r.x1; ++x, ++k) {
            const std::size_t i = hf.index(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(z));
            hf.heights[i] = std::clamp(region.heights[k], 0.0f, 1.0f);
            hf.splat[i] = region.splat[k];
            if (hf.has_foliage_mask()) hf.foliage[i] = mask ? region.foliage[k] : 255u;
            if (hf.has_holes()) hf.holes[i] = holes ? region.holes[k] : 0u;
        }
    // Species channels follow the shared mask's rule: a channel the region lacks was copied before
    // its first stroke, so it reads back as full density (ADR-0955).
    for (std::uint32_t c = 1; c <= kFoliageChannels; ++c) {
        const std::vector<std::uint8_t>& src = region.foliage_channels[c - 1];
        const bool has = src.size() == r.count();
        if (!has && !hf.has_foliage_mask(c)) continue;
        hf.ensure_foliage_mask(c);
        std::vector<std::uint8_t>& dst = hf.foliage_channels[c - 1];
        std::size_t j = 0;
        for (std::int32_t z = r.z0; z <= r.z1; ++z)
            for (std::int32_t x = r.x0; x <= r.x1; ++x, ++j)
                dst[hf.index(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(z))] = has ? src[j] : 255u;
    }
    hf.touch(r.x0, r.z0, r.x1, r.z1);
}

std::optional<math::Vec3> raycast_local(const Heightfield& hf, math::Vec3 size, math::Vec3 origin, math::Vec3 direction,
                                        float max_distance) noexcept {
    if (hf.empty() || !(max_distance > 0.0f)) return std::nullopt;
    const float len = math::length(direction);
    if (!(len > 1e-8f)) return std::nullopt;
    const math::Vec3 d = direction * (1.0f / len);
    // Clip to the terrain's bounding box.
    const math::Vec3 lo{-size.x * 0.5f, -1e-3f, -size.z * 0.5f}, hi{size.x * 0.5f, size.y + 1e-3f, size.z * 0.5f};
    float t0 = 0.0f, t1 = max_distance;
    const float o[3] = {origin.x, origin.y, origin.z}, dv[3] = {d.x, d.y, d.z};
    const float mn[3] = {lo.x, lo.y, lo.z}, mx[3] = {hi.x, hi.y, hi.z};
    for (int a = 0; a < 3; ++a) {
        if (std::abs(dv[a]) < 1e-9f) {
            if (o[a] < mn[a] || o[a] > mx[a]) return std::nullopt;
            continue;
        }
        float ta = (mn[a] - o[a]) / dv[a], tb = (mx[a] - o[a]) / dv[a];
        if (ta > tb) std::swap(ta, tb);
        t0 = std::max(t0, ta);
        t1 = std::min(t1, tb);
        if (t0 > t1) return std::nullopt;
    }
    const auto above = [&](float t) -> std::optional<float> {
        const math::Vec3 p = origin + d * t;
        const auto h = local_height(hf, size, std::clamp(p.x, lo.x, hi.x), std::clamp(p.z, lo.z, hi.z));
        if (!h) return std::nullopt;
        return p.y - *h;
    };
    const auto in_hole = [&](float t) {
        const math::Vec3 p = origin + d * t;
        return local_hole(hf, size, std::clamp(p.x, lo.x, hi.x), std::clamp(p.z, lo.z, hi.z));
    };
    const bool holes = hf.has_holes();
    // March at half a cell, then bisect the bracketing step.
    const float step = std::max(0.5f * std::min(cell_x(hf, size), cell_z(hf, size)), 1e-4f);
    auto prev = above(t0);
    if (!prev) return std::nullopt;
    if (*prev <= 0.0f && !(holes && in_hole(t0))) return origin + d * t0; // starts below the surface (or on it)
    // Below the surface after falling through a hole: only a crossing from above counts again.
    bool was_above = *prev > 0.0f;
    float tp = t0;
    for (int guard = 0; guard < 1 << 20; ++guard) {
        const float t = std::min(tp + step, t1);
        const auto cur = above(t);
        if (!cur) return std::nullopt;
        if (*cur <= 0.0f && !was_above) {
            if (t >= t1) break;
            tp = t;
            continue;
        }
        was_above = *cur > 0.0f;
        if (*cur <= 0.0f) {
            float a = tp, b = t;
            for (int i = 0; i < 24; ++i) {
                const float m = 0.5f * (a + b);
                const auto v = above(m);
                if (v && *v > 0.0f) a = m;
                else b = m;
            }
            if (holes && in_hole(b)) { // fell through a hole: keep going below the surface
                was_above = false;
                if (t >= t1) break;
                tp = t;
                continue;
            }
            return origin + d * b;
        }
        if (t >= t1) break;
        tp = t;
    }
    return std::nullopt;
}

std::optional<TerrainHit> raycast(scene::Scene& scene, scene::Entity entity, math::Vec3 origin, math::Vec3 direction,
                                  float max_distance) {
    auto& world = scene.world();
    const auto* rt = world.get<TerrainRuntime>(entity);
    const auto* wt = world.get<scene::WorldTransform>(entity);
    if (!rt || !rt->data || !wt) return std::nullopt;
    const float len = math::length(direction);
    if (!(len > 1e-8f)) return std::nullopt;
    const math::Mat4 m = rigid_matrix(wt->matrix);
    const math::Mat4 inv = math::inverse(m);
    const math::Vec3 lo = inv.transform_point(origin);
    const math::Vec3 ld = (inv * math::Vec4(direction * (1.0f / len), 0.0f)).xyz();
    const auto p = raycast_local(*rt->data, rt->built_size, lo, ld, max_distance);
    if (!p) return std::nullopt;
    TerrainHit hit;
    hit.entity = entity;
    hit.local = *p;
    hit.point = m.transform_point(*p);
    hit.distance = math::length(hit.point - origin);
    // Normal from the nearest sample's central differences.
    const Heightfield& hf = *rt->data;
    const auto last = static_cast<float>(hf.resolution - 1);
    const auto sx = static_cast<std::int32_t>(std::lround((p->x / rt->built_size.x + 0.5f) * last));
    const auto sz = static_cast<std::int32_t>(std::lround((p->z / rt->built_size.z + 0.5f) * last));
    hit.normal = math::normalize((m * math::Vec4(sample_normal(hf, rt->built_size, sx, sz), 0.0f)).xyz());
    return hit;
}

std::optional<TerrainHit> raycast(scene::Scene& scene, math::Vec3 origin, math::Vec3 direction, float max_distance) {
    std::vector<scene::Entity> terrains;
    scene.world().each<TerrainComponent>([&](scene::Entity e, TerrainComponent&) { terrains.push_back(e); });
    std::optional<TerrainHit> best;
    for (const scene::Entity e : terrains)
        if (auto h = raycast(scene, e, origin, direction, max_distance); h && (!best || h->distance < best->distance)) best = h;
    return best;
}

std::optional<TerrainSample> sample_at(scene::Scene& scene, scene::Entity entity, float x, float z) {
    const auto h = height_at(scene, entity, x, z);
    if (!h) return std::nullopt;
    auto& world = scene.world();
    const auto* rt = world.get<TerrainRuntime>(entity);
    const auto* wt = world.get<scene::WorldTransform>(entity);
    const Heightfield& hf = *rt->data;
    const math::Vec3 size = rt->built_size;
    const math::Mat4 m = rigid_matrix(wt->matrix);
    const math::Vec3 local = math::inverse(m).transform_point({x, *h, z});
    TerrainSample out;
    out.entity = entity;
    out.height = *h;
    const float u = local.x / size.x + 0.5f, v = local.z / size.z + 0.5f;
    out.weights = hf.weights(u, v);
    const math::Vec3 n = local_normal(hf, size, local.x, local.z);
    out.normal = math::normalize((m * math::Vec4(n, 0.0f)).xyz());
    return out;
}

std::optional<TerrainSample> sample_at(scene::Scene& scene, float x, float z) {
    std::vector<scene::Entity> terrains;
    scene.world().each<TerrainComponent>([&](scene::Entity e, TerrainComponent&) { terrains.push_back(e); });
    for (const scene::Entity e : terrains)
        if (auto s = sample_at(scene, e, x, z)) return s;
    return std::nullopt;
}

} // namespace gamut::terrain
