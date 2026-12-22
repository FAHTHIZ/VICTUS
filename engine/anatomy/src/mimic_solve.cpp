// SPDX-License-Identifier: Apache-2.0
// MIMIC Human (ADR-0610): MetaHuman-style pinned-measurement body solve.
//
// Variables: the 20 body and 5 hand identity components of MHR's statistical space (unit
// variance) and, optionally, nine symmetric skeletal proportion groups (prior sigma = a quarter
// of MHR's validated range). Each Gauss-Newton step takes the minimum-norm change in those
// whitened variables that meets the linearised pinned measurements:
//     y' = y0 + J^T (J J^T + mu I)^-1 (r + J (y - y0)),   r = target - measured
// so unpinned measurements land on their most probable values given the pinned ones. The
// Jacobian is measured by finite differences on generate() + measure(), so the solve sees the
// same tape measurements the user does. Uses only the public anatomy API.
#include "gamut/anatomy/mimic.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace gamut::anatomy::mimic {

namespace {

constexpr std::string_view kMeasureNames[kMeasureCount] = {
    "height", "chest", "waist", "hips", "neck", "shoulder_width", "upper_arm", "wrist", "thigh", "calf", "ankle",
    "arm_length", "inside_leg", "torso_length",
};

constexpr float kIdentityLimit = 3.0f;

struct Var {
    int identity{-1};           // identity component, or -1
    std::vector<int> props;     // proportion indices moved together (symmetric groups)
    float sigma{1.0f}, lo{-kIdentityLimit}, hi{kIdentityLimit};
};

std::vector<Var> variables(bool with_proportions) {
    std::vector<Var> v;
    for (int i = 0; i < 20; ++i) v.push_back(Var{i, {}, 1.0f, -kIdentityLimit, kIdentityLimit});
    for (int i = 40; i < 45; ++i) v.push_back(Var{i, {}, 1.0f, -kIdentityLimit, kIdentityLimit});
    if (!with_proportions) return v;
    static constexpr std::string_view groups[][2] = {
        {"spine_length", {}}, {"neck_length", {}}, {"shoulder_width", {}}, {"uparms", {}}, {"lowarms", {}},
        {"hip_width", {}},    {"uplegs", {}},      {"lowlegs", {}},        {"l_hands", "r_hands"},
    };
    const auto list = proportions();
    for (const auto& g : groups) {
        Var var;
        for (const std::string_view n : g) {
            if (n.empty()) continue;
            const int i = proportion_index(n);
            if (i >= 0) var.props.push_back(i);
        }
        if (var.props.empty()) continue;
        const ProportionInfo& pi = list[std::size_t(var.props.front())];
        if (!(pi.max > pi.min)) continue;
        var.lo = pi.min;
        var.hi = pi.max;
        var.sigma = (pi.max - pi.min) * 0.25f;
        v.push_back(std::move(var));
    }
    return v;
}

float get(const Params& p, const Var& v) {
    return v.identity >= 0 ? p.identity[std::size_t(v.identity)] : p.proportions[std::size_t(v.props.front())];
}
void set(Params& p, const Var& v, float x) {
    x = std::clamp(x, v.lo, v.hi);
    if (v.identity >= 0) p.identity[std::size_t(v.identity)] = x;
    for (const int i : v.props) p.proportions[std::size_t(i)] = x;
}

// Solves A x = b for a small dense symmetric positive definite A (k x k, row-major) by
// Gaussian elimination with partial pivoting.
std::vector<double> solve_dense(std::vector<double> A, std::vector<double> b) {
    const std::size_t k = b.size();
    for (std::size_t c = 0; c < k; ++c) {
        std::size_t piv = c;
        for (std::size_t r = c + 1; r < k; ++r)
            if (std::fabs(A[r * k + c]) > std::fabs(A[piv * k + c])) piv = r;
        if (std::fabs(A[piv * k + c]) < 1e-18) continue;
        if (piv != c) {
            for (std::size_t j = 0; j < k; ++j) std::swap(A[c * k + j], A[piv * k + j]);
            std::swap(b[c], b[piv]);
        }
        for (std::size_t r = c + 1; r < k; ++r) {
            const double f = A[r * k + c] / A[c * k + c];
            for (std::size_t j = c; j < k; ++j) A[r * k + j] -= f * A[c * k + j];
            b[r] -= f * b[c];
        }
    }
    std::vector<double> x(k, 0.0);
    for (std::size_t c = k; c-- > 0;) {
        double s = b[c];
        for (std::size_t j = c + 1; j < k; ++j) s -= A[c * k + j] * x[j];
        x[c] = std::fabs(A[c * k + c]) < 1e-18 ? 0.0 : s / A[c * k + c];
    }
    return x;
}

} // namespace

std::string_view measure_name(Measure m) noexcept {
    const auto i = std::size_t(m);
    return i < kMeasureCount ? kMeasureNames[i] : std::string_view{};
}

float measurement(const Measurements& m, Measure which) noexcept {
    switch (which) {
    case Measure::Height: return m.height_cm;
    case Measure::Chest: return m.chest_cm;
    case Measure::Waist: return m.waist_cm;
    case Measure::Hips: return m.hips_cm;
    case Measure::Neck: return m.neck_cm;
    case Measure::ShoulderWidth: return m.shoulder_width_cm;
    case Measure::UpperArm: return m.upper_arm_cm;
    case Measure::Wrist: return m.wrist_cm;
    case Measure::Thigh: return m.thigh_cm;
    case Measure::Calf: return m.calf_cm;
    case Measure::Ankle: return m.ankle_cm;
    case Measure::ArmLength: return m.arm_length_cm;
    case Measure::InsideLeg: return m.inside_leg_cm;
    case Measure::TorsoLength: return m.torso_length_cm;
    }
    return 0.0f;
}

SolveResult solve(std::span<const Constraint> pinned, const Params& start, const SolveOptions& options) {
    SolveResult out;
    Params p = start;
    // Pinned height is exact through uniform scale; the solve meets the rest at that height.
    std::vector<Constraint> pins;
    bool height_pinned = false;
    for (const Constraint& c : pinned) {
        if (!std::isfinite(c.target_cm) || std::size_t(c.measure) >= kMeasureCount) continue;
        if (c.measure == Measure::Height) {
            p.height_cm = c.target_cm;
            height_pinned = true;
            continue;
        }
        bool dup = false;
        for (Constraint& q : pins)
            if (q.measure == c.measure) {
                q.target_cm = c.target_cm; // the last pin of a measurement wins
                dup = true;
            }
        if (!dup) pins.push_back(c);
    }
    if (!height_pinned && !options.anchor_to_start) p.height_cm = 0.0f;

    const std::vector<Var> vars = variables(options.proportions);
    const std::size_t n = vars.size(), k = pins.size();
    std::vector<double> y(n), y0(n);
    for (std::size_t i = 0; i < n; ++i) {
        y0[i] = options.anchor_to_start ? double(get(start, vars[i])) / vars[i].sigma : 0.0;
        y[i] = double(get(start, vars[i])) / vars[i].sigma;
        if (!options.anchor_to_start) y[i] = y0[i]; // MetaHuman: the pins define the body
        set(p, vars[i], float(y[i] * vars[i].sigma));
    }

    const auto residual = [&](const Params& q, std::vector<double>& r, Measurements& m) {
        m = measure(generate(q));
        double worst = 0;
        for (std::size_t c = 0; c < k; ++c) {
            r[c] = double(pins[c].target_cm) - double(measurement(m, pins[c].measure));
            worst = std::max(worst, std::fabs(r[c]));
        }
        return worst;
    };

    std::vector<double> r(k), rt(k);
    Measurements m, mt;
    double worst = residual(p, r, m);
    // Forward-difference Jacobian in whitened variables (cm per sigma).
    std::vector<double> J(k * n);
    const auto jacobian = [&] {
        constexpr double h = 0.05;
        for (std::size_t i = 0; i < n; ++i) {
            Params q = p;
            const double hi = double(vars[i].hi / vars[i].sigma);
            const double use = y[i] + h <= hi ? h : -h; // at the upper limit, step down
            set(q, vars[i], float((y[i] + use) * vars[i].sigma));
            const Measurements mq = measure(generate(q));
            for (std::size_t c = 0; c < k; ++c)
                J[c * n + i] = (double(measurement(mq, pins[c].measure)) - double(measurement(m, pins[c].measure))) / use;
        }
    };
    int it = 0;
    bool fresh = false;
    if (k > 0 && worst > options.tolerance_cm) {
        jacobian();
        fresh = true;
    }
    for (; it < options.max_iterations && k > 0 && worst > options.tolerance_cm; ++it) {
        // y' = y0 + J^T (J J^T + mu I)^-1 (r + J (y - y0))
        std::vector<double> rhs(k), A(k * k);
        for (std::size_t c = 0; c < k; ++c) {
            double sum = r[c];
            for (std::size_t i = 0; i < n; ++i) sum += J[c * n + i] * (y[i] - y0[i]);
            rhs[c] = sum;
            for (std::size_t d = 0; d < k; ++d) {
                double a = 0;
                for (std::size_t i = 0; i < n; ++i) a += J[c * n + i] * J[d * n + i];
                A[c * k + d] = a + (c == d ? 1e-4 : 0.0);
            }
        }
        const std::vector<double> lam = solve_dense(A, rhs);
        std::vector<double> target(n);
        for (std::size_t i = 0; i < n; ++i) {
            double sum = y0[i];
            for (std::size_t c = 0; c < k; ++c) sum += J[c * n + i] * lam[c];
            target[i] = sum;
        }
        // Backtrack if the full step overshoots (the measurements are only piecewise smooth).
        bool improved = false;
        std::vector<double> yt(n);
        for (double t = 1.0; t > 0.1; t *= 0.5) {
            Params q = p;
            for (std::size_t i = 0; i < n; ++i) {
                yt[i] = std::clamp(y[i] + t * (target[i] - y[i]), double(vars[i].lo / vars[i].sigma), double(vars[i].hi / vars[i].sigma));
                set(q, vars[i], float(yt[i] * vars[i].sigma));
            }
            const double w = residual(q, rt, mt);
            if (w < worst) {
                // Broyden rank-1 update of J from the observed change, so later iterations cost
                // one evaluation instead of a fresh Jacobian.
                double dd = 0;
                for (std::size_t i = 0; i < n; ++i) dd += (yt[i] - y[i]) * (yt[i] - y[i]);
                if (dd > 1e-12) {
                    for (std::size_t c = 0; c < k; ++c) {
                        double pred = 0;
                        for (std::size_t i = 0; i < n; ++i) pred += J[c * n + i] * (yt[i] - y[i]);
                        const double dm = (r[c] - rt[c]) - pred; // measured change minus predicted
                        for (std::size_t i = 0; i < n; ++i) J[c * n + i] += dm * (yt[i] - y[i]) / dd;
                    }
                }
                p = q;
                y = yt;
                r = rt;
                m = mt;
                worst = w;
                improved = true;
                break;
            }
        }
        if (improved) {
            fresh = false;
            continue;
        }
        if (fresh) break; // a fresh Jacobian made no progress: as close as the space allows
        jacobian();
        fresh = true;
    }
    out.params = p;
    out.achieved = m;
    out.iterations = it;
    out.worst_error_cm = float(worst);
    out.converged = worst <= options.tolerance_cm;
    return out;
}

} // namespace gamut::anatomy::mimic
