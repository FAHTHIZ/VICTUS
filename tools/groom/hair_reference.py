#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Reference far-field hair fibre BCSDF (Chiang et al. 2016, as in pbrt-v3) for fitting and
checking the real-time strand shading model in engine/render/shaders/pbr.frag (ADR-0984).

Angles follow pbrt: theta is the longitudinal angle from the normal plane (sin theta = dot(T, w)),
phi the azimuth around the fibre. All functions are vectorised over numpy arrays.
"""
import numpy as np
from scipy.special import i0e

ETA = 1.55
P_MAX = 3


def fresnel_dielectric(cos_i, eta=ETA):
    cos_i = np.clip(cos_i, -1.0, 1.0)
    sin_t = np.sqrt(np.maximum(0.0, 1.0 - cos_i * cos_i)) / eta
    cos_t = np.sqrt(np.maximum(0.0, 1.0 - sin_t * sin_t))
    rpar = (eta * cos_i - cos_t) / (eta * cos_i + cos_t)
    rperp = (cos_i - eta * cos_t) / (cos_i + eta * cos_t)
    return np.where(sin_t >= 1.0, 1.0, 0.5 * (rpar * rpar + rperp * rperp))


def longitudinal_variance(beta_m):
    v0 = (0.726 * beta_m + 0.812 * beta_m ** 2 + 3.7 * beta_m ** 20) ** 2
    return np.array([v0, 0.25 * v0, 4.0 * v0, 4.0 * v0])


def azimuthal_scale(beta_n):
    return np.sqrt(np.pi / 8.0) * (0.265 * beta_n + 1.194 * beta_n ** 2 + 5.372 * beta_n ** 22)


def mp(cos_ti, cos_to, sin_ti, sin_to, v):
    a = cos_ti * cos_to / v
    b = sin_ti * sin_to / v
    # exp(-b) I0(a) / (2 v sinh(1/v)), stable: I0(a) = i0e(a) e^a
    return np.exp(a - b - 1.0 / v + np.log(i0e(a)) - np.log(2.0 * v) - np.log1p(-np.exp(-2.0 / v)) + np.log(2.0))


def logistic(x, s):
    x = np.abs(x)
    return np.exp(-x / s) / (s * (1.0 + np.exp(-x / s)) ** 2)


def logistic_cdf(x, s):
    return 1.0 / (1.0 + np.exp(-x / s))


def trimmed_logistic(x, s, a=-np.pi, b=np.pi):
    return logistic(x, s) / (logistic_cdf(b, s) - logistic_cdf(a, s))


def phi_p(p, gamma_o, gamma_t):
    return 2.0 * p * gamma_t - 2.0 * gamma_o + p * np.pi


def wrap(phi):
    return np.mod(phi + np.pi, 2.0 * np.pi) - np.pi


def ap(cos_to, sin_to, h, sigma_a):
    """Attenuation per lobe p = 0..3 for absorption sigma_a (scalar) at offset h."""
    sin_tt = sin_to / ETA
    cos_tt = np.sqrt(1.0 - sin_tt * sin_tt)
    eta_p = np.sqrt(ETA * ETA - sin_to * sin_to) / cos_to
    sin_gt = h / eta_p
    cos_gt = np.sqrt(1.0 - sin_gt * sin_gt)
    T = np.exp(-sigma_a * (2.0 * cos_gt / cos_tt))
    cos_go = np.sqrt(1.0 - h * h)
    f = fresnel_dielectric(cos_to * cos_go)
    a0 = f
    a1 = (1 - f) ** 2 * T
    a2 = a1 * T * f
    a3 = a2 * f * T / (1.0 - T * f)
    return [a0, a1, a2, a3], np.arcsin(np.clip(h, -1, 1)), np.arcsin(np.clip(sin_gt, -1, 1))


def bcsdf(theta_i, theta_o, phi, sigma_a, beta_m, beta_n, alpha=0.0, nh=257, lobes=(0, 1, 2, 3)):
    """Far-field S = sum_p M_p A_p N_p (pbrt's f * |cos theta_i|), averaged over h in [-1, 1].
    theta_i, theta_o, phi broadcast; sigma_a scalar. Returns array of the broadcast shape."""
    theta_i, theta_o, phi = np.broadcast_arrays(np.asarray(theta_i, float), np.asarray(theta_o, float), np.asarray(phi, float))
    v = longitudinal_variance(beta_m)
    s = azimuthal_scale(beta_n)
    sin_ti, cos_ti = np.sin(theta_i), np.cos(theta_i)
    sin_to, cos_to = np.sin(theta_o), np.cos(theta_o)
    # cuticle tilt (pbrt): rotate theta_o per lobe
    s2a, c2a = np.sin(2 * alpha), np.cos(2 * alpha)
    sa, ca = np.sin(alpha), np.cos(alpha)
    s4a, c4a = np.sin(4 * alpha), np.cos(4 * alpha)
    shifted = [
        (sin_to * c2a - cos_to * s2a, cos_to * c2a + sin_to * s2a),
        (sin_to * ca + cos_to * sa, cos_to * ca - sin_to * sa),
        (sin_to * c4a + cos_to * s4a, cos_to * c4a - sin_to * s4a),
        (sin_to, cos_to),
    ]
    hs = (np.arange(nh) + 0.5) / nh * 2.0 - 1.0
    total = np.zeros(theta_i.shape)
    m = [mp(cos_ti, np.abs(shifted[p][1]), sin_ti, shifted[p][0], v[p]) for p in range(4)]
    for h in hs:
        a, go, gt = ap(cos_to, sin_to, h, sigma_a)
        for p in lobes:
            if p < 3:
                n = trimmed_logistic(wrap(phi - phi_p(p, go, gt)), s)
            else:
                n = np.full(phi.shape, 1.0 / (2.0 * np.pi))
            total += m[p] * a[p] * n
    return total / nh


def sigma_a_from_color(c, beta_n):
    """Chiang 2016: absorption that gives multiple-scattered albedo c (per channel)."""
    d = 5.969 - 0.215 * beta_n + 2.532 * beta_n ** 2 - 10.73 * beta_n ** 3 + 5.574 * beta_n ** 4 + 0.245 * beta_n ** 5
    return (np.log(np.maximum(c, 1e-4)) / d) ** 2


def sigma_a_from_melanin(eumelanin, pheomelanin):
    return eumelanin * np.array([0.419, 0.697, 1.37]) + pheomelanin * np.array([0.187, 0.4, 1.05])
