#pragma once
// Skin-weight helpers shared by the anatomy sources (ADR-1132).

#include "gamut/anatomy/anatomy.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

namespace gamut::anatomy {

// Sums (joint, weight) pairs of several vertices and keeps the heaviest (ADR-1132): blends of
// skin weights (edge midpoints, card roots, merged mouth rims) without losing 16-bit joint indices.
struct InfluenceSum {
    std::array<std::pair<std::uint16_t, float>, 4 * kSkinInfluences> e{};
    int n{0};
    void add(int joint, float w) noexcept {
        if (!(w > 0.0f) || joint < 0) return;
        for (int i = 0; i < n; ++i)
            if (e[std::size_t(i)].first == joint) {
                e[std::size_t(i)].second += w;
                return;
            }
        if (n < int(e.size())) {
            e[std::size_t(n++)] = {std::uint16_t(joint), w};
            return;
        }
        int lo = 0; // full: replace the lightest
        for (int i = 1; i < n; ++i)
            if (e[std::size_t(i)].second < e[std::size_t(lo)].second) lo = i;
        if (w > e[std::size_t(lo)].second) e[std::size_t(lo)] = {std::uint16_t(joint), w};
    }
    void add(const SkinJoints& j, const SkinWeights& w, float scale = 1.0f) noexcept {
        for (int k = 0; k < kSkinInfluences; ++k) add(j[std::size_t(k)], w[std::size_t(k)] * scale);
    }
    // The `keep` heaviest (ties: lower joint first), normalised; joint 0 weight 1 when empty.
    void write(SkinJoints& j, SkinWeights& w, int keep = kSkinInfluences) const noexcept {
        auto s = e;
        // Insertion sort (std::sort on std::array trips -Warray-bounds in GCC here).
        for (int a = 1; a < n; ++a)
            for (int b = a; b > 0; --b) {
                auto& x = s[std::size_t(b)];
                auto& y = s[std::size_t(b - 1)];
                if (x.second > y.second || (x.second == y.second && x.first < y.first)) std::swap(x, y);
                else break;
            }
        j = {}, w = {};
        const int m = std::min({n, keep, kSkinInfluences});
        float sum = 0;
        for (int k = 0; k < m; ++k) sum += s[std::size_t(k)].second;
        if (!(sum > 0)) {
            w[0] = 1.0f;
            return;
        }
        for (int k = 0; k < m; ++k) j[std::size_t(k)] = s[std::size_t(k)].first, w[std::size_t(k)] = s[std::size_t(k)].second / sum;
    }
};

} // namespace gamut::anatomy
