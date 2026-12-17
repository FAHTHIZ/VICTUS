// SPDX-License-Identifier: Apache-2.0
// Subject segmentation for photo_to_mesh (ADR-0264): GrabCut (Rother, Kolmogorov, Blake,
// SIGGRAPH 2004) with the Boykov-Kolmogorov max-flow (PAMI 2004). Classical: colour mixture
// models and a graph cut, no trained model.
#include "victus/assets/photo_mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <limits>
#include <vector>

namespace victus::assets {
namespace {

// ---- Boykov-Kolmogorov max-flow on an explicit graph -----------------------------------------

class MaxFlow {
public:
    explicit MaxFlow(std::size_t nodes, std::size_t edges_hint = 0) : nodes_(nodes) {
        arcs_.reserve(edges_hint * 2);
    }

    void add_tweights(std::size_t i, double to_source, double to_sink) {
        Node& n = nodes_[i];
        const double delta = n.tr_cap;
        if (delta > 0) to_source += delta;
        else to_sink -= delta;
        flow_ += std::min(to_source, to_sink);
        n.tr_cap = to_source - to_sink;
    }

    void add_edge(std::size_t i, std::size_t j, double cap, double rev_cap) {
        const int a = static_cast<int>(arcs_.size());
        arcs_.push_back({static_cast<int>(j), nodes_[i].first, cap});
        nodes_[i].first = a;
        arcs_.push_back({static_cast<int>(i), nodes_[j].first, rev_cap});
        nodes_[j].first = a + 1;
    }

    double solve() {
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            Node& n = nodes_[i];
            n.ts = 0;
            if (n.tr_cap > 0) n.is_sink = false, n.parent = kTerminal, n.dist = 1, activate(int(i));
            else if (n.tr_cap < 0) n.is_sink = true, n.parent = kTerminal, n.dist = 1, activate(int(i));
            else n.parent = kNone;
        }
        int current = -1;
        while (true) {
            int i = current;
            if (i >= 0 && nodes_[std::size_t(i)].parent == kNone) i = -1;
            if (i < 0) {
                i = next_active();
                if (i < 0) break;
            }
            Node& ni = nodes_[std::size_t(i)];
            int middle = -1;
            if (!ni.is_sink) {
                for (int a = ni.first; a >= 0; a = arcs_[std::size_t(a)].next) {
                    if (arcs_[std::size_t(a)].r_cap <= 0) continue;
                    Node& nj = nodes_[std::size_t(arcs_[std::size_t(a)].head)];
                    if (nj.parent == kNone) {
                        nj.is_sink = false, nj.parent = a ^ 1, nj.ts = ni.ts, nj.dist = ni.dist + 1;
                        activate(arcs_[std::size_t(a)].head);
                    } else if (nj.is_sink) {
                        middle = a;
                        break;
                    } else if (nj.ts <= ni.ts && nj.dist > ni.dist) {
                        nj.parent = a ^ 1, nj.ts = ni.ts, nj.dist = ni.dist + 1;
                    }
                }
            } else {
                for (int a = ni.first; a >= 0; a = arcs_[std::size_t(a)].next) {
                    if (arcs_[std::size_t(a ^ 1)].r_cap <= 0) continue;
                    Node& nj = nodes_[std::size_t(arcs_[std::size_t(a)].head)];
                    if (nj.parent == kNone) {
                        nj.is_sink = true, nj.parent = a ^ 1, nj.ts = ni.ts, nj.dist = ni.dist + 1;
                        activate(arcs_[std::size_t(a)].head);
                    } else if (!nj.is_sink) {
                        middle = a ^ 1;
                        break;
                    } else if (nj.ts <= ni.ts && nj.dist > ni.dist) {
                        nj.parent = a ^ 1, nj.ts = ni.ts, nj.dist = ni.dist + 1;
                    }
                }
            }
            ++time_;
            if (middle >= 0) {
                current = i;
                augment(middle);
                while (!orphans_.empty()) {
                    const int o = orphans_.front();
                    orphans_.pop_front();
                    if (nodes_[std::size_t(o)].is_sink) process_orphan<true>(o);
                    else process_orphan<false>(o);
                }
            } else {
                current = -1;
            }
        }
        return flow_;
    }

    // True when node i ends on the source side (reachable from the source in the residual graph).
    [[nodiscard]] bool source_side(std::size_t i) const noexcept {
        return nodes_[i].parent != kNone && !nodes_[i].is_sink;
    }

private:
    static constexpr int kNone = -1, kTerminal = -2, kOrphan = -3;
    static constexpr int kInfDist = std::numeric_limits<int>::max();
    struct Node {
        int first{-1};
        int parent{kNone};
        int ts{0}, dist{0};
        bool is_sink{false}, active{false};
        double tr_cap{0};
    };
    struct Arc {
        int head;
        int next;
        double r_cap;
    };

    void activate(int i) {
        Node& n = nodes_[std::size_t(i)];
        if (n.active) return;
        n.active = true;
        active_.push_back(i);
    }
    int next_active() {
        while (!active_.empty()) {
            const int i = active_.front();
            active_.pop_front();
            nodes_[std::size_t(i)].active = false;
            if (nodes_[std::size_t(i)].parent != kNone) return i;
        }
        return -1;
    }
    void orphan_front(int i) {
        nodes_[std::size_t(i)].parent = kOrphan;
        orphans_.push_front(i);
    }
    void orphan_rear(int i) {
        nodes_[std::size_t(i)].parent = kOrphan;
        orphans_.push_back(i);
    }
    [[nodiscard]] int tail(int a) const { return arcs_[std::size_t(a ^ 1)].head; }

    void augment(int middle) {
        double b = arcs_[std::size_t(middle)].r_cap;
        int i = tail(middle);
        for (int a = nodes_[std::size_t(i)].parent; a != kTerminal; a = nodes_[std::size_t(i)].parent) {
            b = std::min(b, arcs_[std::size_t(a ^ 1)].r_cap);
            i = arcs_[std::size_t(a)].head;
        }
        b = std::min(b, nodes_[std::size_t(i)].tr_cap);
        i = arcs_[std::size_t(middle)].head;
        for (int a = nodes_[std::size_t(i)].parent; a != kTerminal; a = nodes_[std::size_t(i)].parent) {
            b = std::min(b, arcs_[std::size_t(a)].r_cap);
            i = arcs_[std::size_t(a)].head;
        }
        b = std::min(b, -nodes_[std::size_t(i)].tr_cap);

        arcs_[std::size_t(middle ^ 1)].r_cap += b;
        arcs_[std::size_t(middle)].r_cap -= b;
        i = tail(middle);
        for (int a = nodes_[std::size_t(i)].parent; a != kTerminal; a = nodes_[std::size_t(i)].parent) {
            arcs_[std::size_t(a)].r_cap += b;
            arcs_[std::size_t(a ^ 1)].r_cap -= b;
            const int up = arcs_[std::size_t(a)].head;
            if (arcs_[std::size_t(a ^ 1)].r_cap <= 0) orphan_front(i);
            i = up;
        }
        nodes_[std::size_t(i)].tr_cap -= b;
        if (nodes_[std::size_t(i)].tr_cap <= 0) orphan_front(i);
        i = arcs_[std::size_t(middle)].head;
        for (int a = nodes_[std::size_t(i)].parent; a != kTerminal; a = nodes_[std::size_t(i)].parent) {
            arcs_[std::size_t(a ^ 1)].r_cap += b;
            arcs_[std::size_t(a)].r_cap -= b;
            const int up = arcs_[std::size_t(a)].head;
            if (arcs_[std::size_t(a)].r_cap <= 0) orphan_front(i);
            i = up;
        }
        nodes_[std::size_t(i)].tr_cap += b;
        if (nodes_[std::size_t(i)].tr_cap >= 0) orphan_front(i);
        flow_ += b;
    }

    // Residual capacity from a neighbour j (via arc a0 out of i) toward i, in the tree's direction.
    template <bool Sink>
    [[nodiscard]] double toward(int a0) const {
        return Sink ? arcs_[std::size_t(a0)].r_cap : arcs_[std::size_t(a0 ^ 1)].r_cap;
    }

    template <bool Sink>
    void process_orphan(int i) {
        Node& ni = nodes_[std::size_t(i)];
        int best = kNone;
        int best_d = kInfDist;
        for (int a0 = ni.first; a0 >= 0; a0 = arcs_[std::size_t(a0)].next) {
            if (toward<Sink>(a0) <= 0) continue;
            int j = arcs_[std::size_t(a0)].head;
            if (nodes_[std::size_t(j)].is_sink != Sink || nodes_[std::size_t(j)].parent == kNone) continue;
            // Walk to the terminal to check j's origin.
            int d = 0;
            while (true) {
                Node& nj = nodes_[std::size_t(j)];
                if (nj.ts == time_) {
                    d += nj.dist;
                    break;
                }
                const int a = nj.parent;
                ++d;
                if (a == kTerminal) {
                    nj.ts = time_, nj.dist = 1;
                    break;
                }
                if (a == kOrphan || a == kNone) {
                    d = kInfDist;
                    break;
                }
                j = arcs_[std::size_t(a)].head;
            }
            if (d == kInfDist) continue;
            if (d < best_d) best = a0, best_d = d;
            for (j = arcs_[std::size_t(a0)].head; nodes_[std::size_t(j)].ts != time_;
                 j = arcs_[std::size_t(nodes_[std::size_t(j)].parent)].head) {
                nodes_[std::size_t(j)].ts = time_;
                nodes_[std::size_t(j)].dist = d--;
            }
        }
        ni.parent = best;
        if (best != kNone) {
            ni.ts = time_;
            ni.dist = best_d + 1;
            return;
        }
        for (int a0 = ni.first; a0 >= 0; a0 = arcs_[std::size_t(a0)].next) {
            const int j = arcs_[std::size_t(a0)].head;
            Node& nj = nodes_[std::size_t(j)];
            if (nj.is_sink != Sink || nj.parent == kNone) continue;
            if (toward<Sink>(a0) > 0) activate(j);
            const int a = nj.parent;
            if (a != kTerminal && a != kOrphan && arcs_[std::size_t(a)].head == i) orphan_rear(j);
        }
    }

    std::vector<Node> nodes_;
    std::vector<Arc> arcs_;
    std::deque<int> active_, orphans_;
    int time_{0};
    double flow_{0};
};

// ---- Gaussian mixture colour model -------------------------------------------------------------

struct Gmm {
    static constexpr int K = 5;
    struct Comp {
        double w{0};
        std::array<double, 3> mean{};
        std::array<double, 9> inv{};
        double log_norm{0}; // log(w) - 0.5 log det - 1.5 log 2pi
    };
    std::array<Comp, K> c{};

    [[nodiscard]] double comp_log(int k, const float* x) const noexcept {
        const auto& m = c[std::size_t(k)];
        if (m.w <= 0) return -1e30;
        const double d0 = x[0] - m.mean[0], d1 = x[1] - m.mean[1], d2 = x[2] - m.mean[2];
        const auto& v = m.inv;
        const double q = d0 * (v[0] * d0 + v[1] * d1 + v[2] * d2) + d1 * (v[3] * d0 + v[4] * d1 + v[5] * d2) +
                         d2 * (v[6] * d0 + v[7] * d1 + v[8] * d2);
        return m.log_norm - 0.5 * q;
    }
    [[nodiscard]] int best(const float* x) const noexcept {
        int b = 0;
        double bl = -1e300;
        for (int k = 0; k < K; ++k)
            if (const double l = comp_log(k, x); l > bl) bl = l, b = k;
        return b;
    }
    [[nodiscard]] double neg_log(const float* x) const noexcept {
        double mx = -1e300;
        std::array<double, K> l{};
        for (int k = 0; k < K; ++k) mx = std::max(mx, l[std::size_t(k)] = comp_log(k, x));
        double s = 0;
        for (int k = 0; k < K; ++k) s += std::exp(l[std::size_t(k)] - mx);
        return -(mx + std::log(std::max(s, 1e-300)));
    }

    // Fits each component to the samples assigned to it (`label` per sample, 0..K-1).
    void fit(const std::vector<const float*>& xs, const std::vector<int>& label) {
        std::array<double, K> n{};
        std::array<std::array<double, 3>, K> sum{};
        std::array<std::array<double, 9>, K> prod{};
        for (std::size_t s = 0; s < xs.size(); ++s) {
            const int k = label[s];
            const float* x = xs[s];
            n[std::size_t(k)] += 1;
            for (int a = 0; a < 3; ++a) {
                sum[std::size_t(k)][std::size_t(a)] += x[a];
                for (int b = 0; b < 3; ++b) prod[std::size_t(k)][std::size_t(a) * 3 + std::size_t(b)] += double(x[a]) * x[b];
            }
        }
        const double total = static_cast<double>(std::max<std::size_t>(1, xs.size()));
        for (int k = 0; k < K; ++k) {
            Comp& m = c[std::size_t(k)];
            if (n[std::size_t(k)] < 1) {
                m.w = 0;
                continue;
            }
            m.w = n[std::size_t(k)] / total;
            for (int a = 0; a < 3; ++a) m.mean[std::size_t(a)] = sum[std::size_t(k)][std::size_t(a)] / n[std::size_t(k)];
            std::array<double, 9> cov{};
            for (int a = 0; a < 3; ++a)
                for (int b = 0; b < 3; ++b)
                    cov[std::size_t(a) * 3 + std::size_t(b)] = prod[std::size_t(k)][std::size_t(a) * 3 + std::size_t(b)] / n[std::size_t(k)] -
                                                  m.mean[std::size_t(a)] * m.mean[std::size_t(b)];
            for (int a = 0; a < 3; ++a) cov[std::size_t(a) * 4] += 1e-4; // regularise (colours are 0..1)
            const double det = cov[0] * (cov[4] * cov[8] - cov[5] * cov[7]) - cov[1] * (cov[3] * cov[8] - cov[5] * cov[6]) +
                               cov[2] * (cov[3] * cov[7] - cov[4] * cov[6]);
            const double id = 1.0 / std::max(det, 1e-18);
            m.inv = {(cov[4] * cov[8] - cov[5] * cov[7]) * id, (cov[2] * cov[7] - cov[1] * cov[8]) * id,
                     (cov[1] * cov[5] - cov[2] * cov[4]) * id, (cov[5] * cov[6] - cov[3] * cov[8]) * id,
                     (cov[0] * cov[8] - cov[2] * cov[6]) * id, (cov[2] * cov[3] - cov[0] * cov[5]) * id,
                     (cov[3] * cov[7] - cov[4] * cov[6]) * id, (cov[1] * cov[6] - cov[0] * cov[7]) * id,
                     (cov[0] * cov[4] - cov[1] * cov[3]) * id};
            m.log_norm = std::log(m.w) - 0.5 * std::log(std::max(det, 1e-18)) - 1.5 * std::log(2.0 * 3.141592653589793);
        }
    }

    // Initial labels: k-means with farthest-point seeding (deterministic).
    static std::vector<int> kmeans(const std::vector<const float*>& xs) {
        std::vector<int> label(xs.size(), 0);
        if (xs.empty()) return label;
        std::array<std::array<float, 3>, K> centre{};
        std::vector<float> dmin(xs.size(), std::numeric_limits<float>::max());
        std::size_t pick = 0;
        auto d2 = [](const float* x, const std::array<float, 3>& c) {
            const float a = x[0] - c[0], b = x[1] - c[1], e = x[2] - c[2];
            return a * a + b * b + e * e;
        };
        for (int k = 0; k < K; ++k) {
            centre[std::size_t(k)] = {xs[pick][0], xs[pick][1], xs[pick][2]};
            float far = -1;
            for (std::size_t s = 0; s < xs.size(); ++s) {
                dmin[s] = std::min(dmin[s], d2(xs[s], centre[std::size_t(k)]));
                if (dmin[s] > far) far = dmin[s], pick = s;
            }
        }
        for (int it = 0; it < 8; ++it) {
            std::array<std::array<double, 4>, K> acc{};
            for (std::size_t s = 0; s < xs.size(); ++s) {
                int b = 0;
                float bd = std::numeric_limits<float>::max();
                for (int k = 0; k < K; ++k)
                    if (const float d = d2(xs[s], centre[std::size_t(k)]); d < bd) bd = d, b = k;
                label[s] = b;
                for (int a = 0; a < 3; ++a) acc[std::size_t(b)][std::size_t(a)] += xs[s][a];
                acc[std::size_t(b)][3] += 1;
            }
            for (int k = 0; k < K; ++k)
                if (acc[std::size_t(k)][3] > 0)
                    for (int a = 0; a < 3; ++a)
                        centre[std::size_t(k)][std::size_t(a)] = float(acc[std::size_t(k)][std::size_t(a)] / acc[std::size_t(k)][3]);
        }
        return label;
    }
};

} // namespace

std::vector<std::uint8_t> segment_subject(const render::Image& photo, std::uint32_t iterations, float border) {
    const std::uint32_t pw = photo.width, ph = photo.height;
    if (pw < 4 || ph < 4 || photo.pixels.size() < std::size_t{pw} * ph * 4) return {};
    // Work at up to 512 pixels on the longer side; the graph has one node per pixel.
    constexpr std::uint32_t kWork = 512;
    const std::uint32_t longer = std::max(pw, ph);
    const double scale = longer > kWork ? double(kWork) / longer : 1.0;
    const std::uint32_t w = std::max(4u, static_cast<std::uint32_t>(std::lround(pw * scale)));
    const std::uint32_t h = std::max(4u, static_cast<std::uint32_t>(std::lround(ph * scale)));
    const std::size_t n = std::size_t{w} * h;
    std::vector<float> rgb(n * 3);
    for (std::uint32_t y = 0; y < h; ++y) {
        const std::uint32_t y0 = y * ph / h, y1 = std::max(y0 + 1, (y + 1) * ph / h);
        for (std::uint32_t x = 0; x < w; ++x) {
            const std::uint32_t x0 = x * pw / w, x1 = std::max(x0 + 1, (x + 1) * pw / w);
            double s[3] = {0, 0, 0};
            for (std::uint32_t sy = y0; sy < y1; ++sy)
                for (std::uint32_t sx = x0; sx < x1; ++sx)
                    for (int c = 0; c < 3; ++c) s[c] += photo.pixels[(std::size_t{sy} * pw + sx) * 4 + std::size_t(c)];
            const double cnt = double(y1 - y0) * (x1 - x0) * 255.0;
            for (int c = 0; c < 3; ++c) rgb[(std::size_t{y} * w + x) * 3 + std::size_t(c)] = float(s[c] / cnt);
        }
    }
    // Trimap: a band along the border is certain background; the rest may be subject.
    const std::uint32_t band = std::max(2u, static_cast<std::uint32_t>(std::lround(std::clamp(border, 0.0f, 0.4f) * std::max(w, h))));
    std::vector<std::uint8_t> fixed_bg(n, 0), fg(n, 0);
    for (std::uint32_t y = 0; y < h; ++y)
        for (std::uint32_t x = 0; x < w; ++x) {
            const bool edge = x < band || y < band || x + band >= w || y + band >= h;
            fixed_bg[std::size_t{y} * w + x] = edge ? 1 : 0;
            fg[std::size_t{y} * w + x] = edge ? 0 : 1;
        }

    // Smoothness: gamma * exp(-beta |dz|^2) / distance over 8 neighbours.
    constexpr double kGamma = 50.0;
    const int dx[4] = {1, 0, 1, -1}, dy[4] = {0, 1, 1, 1};
    double sum = 0;
    std::size_t pairs = 0;
    auto diff2 = [&](std::size_t a, std::size_t b) {
        const float* p = &rgb[a * 3];
        const float* q = &rgb[b * 3];
        return double(p[0] - q[0]) * (p[0] - q[0]) + double(p[1] - q[1]) * (p[1] - q[1]) + double(p[2] - q[2]) * (p[2] - q[2]);
    };
    for (std::uint32_t y = 0; y < h; ++y)
        for (std::uint32_t x = 0; x < w; ++x)
            for (int k = 0; k < 4; ++k) {
                const int nx = int(x) + dx[k], ny = int(y) + dy[k];
                if (nx < 0 || ny < 0 || nx >= int(w) || ny >= int(h)) continue;
                sum += diff2(std::size_t{y} * w + x, std::size_t(ny) * w + std::size_t(nx));
                ++pairs;
            }
    const double beta = pairs > 0 && sum > 0 ? 1.0 / (2.0 * sum / double(pairs)) : 0.0;

    Gmm gfg, gbg;
    std::vector<const float*> xf, xb;
    std::vector<int> lf, lb;
    for (std::uint32_t it = 0; it < std::max(1u, iterations); ++it) {
        xf.clear(), xb.clear();
        for (std::size_t i = 0; i < n; ++i) (fg[i] ? xf : xb).push_back(&rgb[i * 3]);
        if (xf.empty() || xb.empty()) break;
        if (it == 0) {
            lf = Gmm::kmeans(xf), lb = Gmm::kmeans(xb);
        } else {
            lf.resize(xf.size()), lb.resize(xb.size());
            for (std::size_t s = 0; s < xf.size(); ++s) lf[s] = gfg.best(xf[s]);
            for (std::size_t s = 0; s < xb.size(); ++s) lb[s] = gbg.best(xb[s]);
        }
        gfg.fit(xf, lf);
        gbg.fit(xb, lb);

        MaxFlow mf(n, n * 4);
        const double hard = 9.0 * kGamma;
        for (std::size_t i = 0; i < n; ++i) {
            if (fixed_bg[i]) mf.add_tweights(i, 0.0, hard);
            else mf.add_tweights(i, gbg.neg_log(&rgb[i * 3]), gfg.neg_log(&rgb[i * 3]));
        }
        for (std::uint32_t y = 0; y < h; ++y)
            for (std::uint32_t x = 0; x < w; ++x)
                for (int k = 0; k < 4; ++k) {
                    const int nx = int(x) + dx[k], ny = int(y) + dy[k];
                    if (nx < 0 || ny < 0 || nx >= int(w) || ny >= int(h)) continue;
                    const std::size_t a = std::size_t{y} * w + x, b = std::size_t(ny) * w + std::size_t(nx);
                    const double wgt = kGamma * std::exp(-beta * diff2(a, b)) / ((dx[k] && dy[k]) ? std::sqrt(2.0) : 1.0);
                    mf.add_edge(a, b, wgt, wgt);
                }
        (void)mf.solve();
        bool changed = false;
        for (std::size_t i = 0; i < n; ++i) {
            const std::uint8_t v = !fixed_bg[i] && mf.source_side(i) ? 1 : 0;
            changed = changed || v != fg[i];
            fg[i] = v;
        }
        if (!changed) break;
    }

    // Back to photo resolution: bilinear on the labels, thresholded, for smooth edges.
    std::vector<std::uint8_t> out(std::size_t{pw} * ph, 0);
    for (std::uint32_t y = 0; y < ph; ++y) {
        const float fy = std::clamp((y + 0.5f) * float(h) / float(ph) - 0.5f, 0.0f, float(h - 1));
        const std::uint32_t y0 = static_cast<std::uint32_t>(fy), y1 = std::min(h - 1, y0 + 1);
        const float ty = fy - float(y0);
        for (std::uint32_t x = 0; x < pw; ++x) {
            const float fx = std::clamp((x + 0.5f) * float(w) / float(pw) - 0.5f, 0.0f, float(w - 1));
            const std::uint32_t x0 = static_cast<std::uint32_t>(fx), x1 = std::min(w - 1, x0 + 1);
            const float tx = fx - float(x0);
            auto at = [&](std::uint32_t xx, std::uint32_t yy) { return float(fg[std::size_t{yy} * w + xx]); };
            const float v = (at(x0, y0) * (1 - tx) + at(x1, y0) * tx) * (1 - ty) + (at(x0, y1) * (1 - tx) + at(x1, y1) * tx) * ty;
            out[std::size_t{y} * pw + x] = v >= 0.5f ? 255 : 0;
        }
    }
    return out;
}

} // namespace victus::assets
