#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fits and checks the strand hair shading model of engine/render/shaders/pbr.frag (ADR-0984)
against the numerically integrated Chiang et al. 2016 fibre model (hair_reference.py).

  python3 tools/groom/fit_hair_bsdf.py fit      # TT azimuthal lobe and dual-scattering fits
  python3 tools/groom/fit_hair_bsdf.py check    # azimuthal error of the shader model vs reference
  python3 tools/groom/fit_hair_bsdf.py render out.png   # hair-ball comparison image

Needs numpy and scipy (matplotlib for `render`). The shader's constants are the output of `fit`.
"""
import sys
import numpy as np
from scipy.optimize import curve_fit

import hair_reference as H

PI = np.pi
# Constants as they appear in pbr.frag (hair_tt_fit coefficients, order (c^i b^j)).
NAMES = [(0, 0), (0, 1), (0, 2), (0, 3), (1, 0), (1, 1), (1, 2), (2, 0), (2, 1), (3, 0)]
TT_AMP = [0.2398, 0.2067, -0.5043, 0.1655, 0.193, 0.1014, -0.1802, 0.2811, -0.3402, -0.0131]
TT_K = [0.7302, 2.2436, -5.641, 2.5663, -0.0928, 0.7431, 0.4115, 2.2142, -3.7973, 0.5835]


def poly(co, c, b):
    return sum(k * c ** i * b ** j for k, (i, j) in zip(co, NAMES))


def gauss(b, x):
    return np.exp(-0.5 * x * x / (b * b)) / (2.50662827 * b)


def fres(c):
    f0 = 0.04652
    m = np.clip(1 - c, 0, 1)
    return f0 + (1 - f0) * m ** 5


def beta_n(b):
    return (-0.726 + np.sqrt(0.527076 + 3.248 * b)) / 1.624


def i0(x):
    t = x / 3.75
    small = 1 + t * t * (3.5156229 + t * t * (3.0899424 + t * t * (1.2067492 + t * t * (0.2659732 + t * t * (0.0360768 + t * t * 0.0045813)))))
    u = 3.75 / np.maximum(x, 3.75)
    big = np.exp(x) / np.sqrt(np.maximum(x, 1e-3)) * (0.39894228 + u * (0.01328592 + u * (0.00225319 + u * (-0.00157565 + u * (0.00916281 + u * (-0.02057706 + u * (0.02635537 + u * (-0.01647633 + u * 0.00392377))))))))
    return np.where(x < 3.75, small, big)


def shader_bsdf(sl, sv, cos_phi, vl, albedo, rough, tilt=0.0, scatter=1.0, shadow=1.0, single_only=False):
    """numpy mirror of hair_bsdf in pbr.frag; albedo (...,3) or scalar; returns rgb (...,3)."""
    sl, sv, cos_phi, vl = (np.asarray(a, float)[..., None] for a in (sl, sv, cos_phi, vl))
    shadow = np.asarray(shadow, float)
    shadow = shadow[..., None] if shadow.ndim else shadow
    c = np.asarray(albedo, float)
    td = 0.5 * (np.arcsin(sv) - np.arcsin(sl))
    cos_td, sin_td = np.maximum(np.cos(td), 1e-3), np.sin(td)
    chp = np.sqrt(np.clip(0.5 + 0.5 * cos_phi, 0, 1))
    b = max(rough * rough, 1 / 255)
    bn = beta_n(b)
    hs = sl + sv
    sa = H.sigma_a_from_color(c, bn)
    eta = 1.55
    cos_tt = np.sqrt(1 - (sin_td / eta) ** 2)
    m_r = gauss(b * np.maximum(1.41421356 * chp, 0.2), hs + 2 * tilt)
    n_r = 0.25 * chp * fres(np.sqrt(np.clip(0.5 + 0.5 * vl, 0, 1)))
    f1 = fres(cos_td)
    a_tt = (1 - f1) ** 2 * np.exp(-sa * 2 / cos_tt)
    amp, k = poly(TT_AMP, cos_td, bn), np.maximum(poly(TT_K, cos_td, bn), 0.01)
    d = np.arccos(np.clip(-cos_phi, -1, 1))
    d_tt = amp * np.exp(-0.5 * d * d * k)
    eta_p = np.sqrt(eta * eta - sin_td ** 2) / cos_td
    cos_gt = np.sqrt(np.clip(1 - 0.75 / eta_p ** 2, 0, 1))
    f2 = fres(cos_td * 0.5)
    t2 = np.exp(-sa * 2 * cos_gt / cos_tt)
    a_trt = (1 - f2) ** 2 * f2 * t2 * t2
    sr = np.clip(1.5 * (1 - bn), 0, 1)
    d_trt = sr * np.exp(sr * (17 * cos_phi - 16.78))
    single = m_r * n_r + gauss(0.5 * b, hs - tilt) * d_tt * a_tt + gauss(2 * b, hs - 3 * tilt) * d_trt * a_trt
    if single_only:
        return single * shadow
    t0 = np.exp(-2 * sa)
    ct = np.sqrt(np.clip(1 - sl * sl, 0, 1))
    a_f = np.clip(0.0488 + 0.3404 * t0 + 0.0499 * t0 * t0 + 0.5267 * t0 * ct + 0.0629 * (1 - ct), 0, 0.98)
    a_b = np.clip(0.0255 + 0.0596 * t0 + 0.0356 * t0 * b + 0.1357 * (1 - ct) + 0.1013 * (1 - ct) * t0, 1e-3, 0.9)
    beta_f = 0.6 * b
    beta_b = np.minimum(b * (1.1837 + 0.3434 * t0 - 0.451 * b), 0.7)
    lam = -np.log(np.maximum(shadow, 1e-4))
    t_f = np.exp(-lam * (1 - a_f))
    var_f = lam * beta_f * beta_f
    af2 = a_f * a_f
    a_back = a_b * af2 / (1 - af2) + a_b ** 3 * af2 / (1 - af2) ** 3
    sigma_b = ((1 + 0.7 * af2) * a_b * np.sqrt(2 * beta_f ** 2 + beta_b ** 2) + a_b ** 3 * np.sqrt(2 * beta_f ** 2 + 3 * beta_b ** 2)) / (a_b + a_b ** 3 * (2 * beta_f + 3 * beta_b))
    d_f = d_b = np.clip(0.7 * scatter, 0, 1)
    back_norm = 2 * ct / (PI * cos_td * cos_td)
    color = shadow * (single + d_b * a_back * gauss(sigma_b, hs) * back_norm)
    t_s = np.maximum(t_f - shadow, 0)
    mass_tt = amp * np.sqrt(2 * PI / k) * a_tt
    mass_trt = sr * np.exp(-16.78 * sr) * 2 * PI * i0(17 * sr) * a_trt
    wf, wb = 0.5 - 0.5 * cos_phi, 0.5 + 0.5 * cos_phi
    fs_g = (gauss(np.sqrt(b * b + var_f), hs + 2 * tilt) * fres(cos_td) * wb + gauss(np.sqrt(0.25 * b * b + var_f), hs - tilt) * mass_tt * wf +
            gauss(np.sqrt(4 * b * b + var_f), hs - 3 * tilt) * mass_trt * wb) / PI
    color = color + t_s * d_f * (fs_g + PI * d_b * a_back * gauss(np.sqrt(sigma_b ** 2 + var_f), hs) * back_norm)
    return color


def fit():
    phi = np.linspace(-PI, PI, 361)

    def n_tt(theta, bn, nh=401):
        s = H.azimuthal_scale(bn)
        tot = np.zeros_like(phi)
        for h in (np.arange(nh) + 0.5) / nh * 2 - 1:
            a, go, gt = H.ap(np.cos(theta), np.sin(theta), h, 0.0)
            tot += a[1] * H.trimmed_logistic(H.wrap(phi - H.phi_p(1, go, gt)), s)
        a, _, _ = H.ap(np.cos(theta), np.sin(theta), 0.0, 0.0)
        return tot / nh / a[1]

    g = lambda x, a, w: a * np.exp(-0.5 * H.wrap(x - PI) ** 2 / (w * w))
    rows = []
    for th in np.linspace(0, 1.4, 8):
        for bn in [0.05, 0.1, 0.2, 0.3, 0.45, 0.6, 0.8, 1.0]:
            y = n_tt(th, bn)
            (a, w), _ = curve_fit(g, phi, y, p0=[1, 0.5], maxfev=20000)
            rows.append((np.cos(th), bn, a, 1 / (w * w), np.sqrt(np.mean((g(phi, a, w) - y) ** 2)) / y.max()))
    R = np.array(rows)
    X = np.stack([R[:, 0] ** i * R[:, 1] ** j for i, j in NAMES], 1)
    print("D_TT Gaussian fit, worst RMS / peak:", R[:, 4].max())
    print("TT amplitude:", np.round(np.linalg.lstsq(X, R[:, 2], rcond=None)[0], 4).tolist())
    print("TT 1/width^2:", np.round(np.linalg.lstsq(X, R[:, 3], rcond=None)[0], 4).tolist())
    # Dual scattering: average forward/backward attenuation and spreads (Zinke 2008 eq. 6, 12).
    to = np.linspace(-1.55, 1.55, 125)[:, None]
    ph = np.linspace(-PI, PI, 121)[None, :]
    front = np.abs(ph) > PI / 2
    rows = []
    for th in [0.0, 0.4, 0.8, 1.2]:
        for bn in [0.1, 0.25, 0.45]:
            for sa in [0.02, 0.1, 0.3, 0.8, 2.0, 5.0]:
                S = H.bcsdf(th, to, ph, sa, bn, bn, nh=65) * np.cos(to) * (to[1, 0] - to[0, 0]) * (ph[0, 1] - ph[0, 0])
                Sf, Sb = np.where(front, S, 0), np.where(front, 0, S)
                dev = (to + th) * np.ones_like(ph)
                af, ab = Sf.sum(), Sb.sum()
                bf = np.sqrt((Sf * (dev - (Sf * dev).sum() / af) ** 2).sum() / af)
                bb = np.sqrt((Sb * (dev - (Sb * dev).sum() / ab) ** 2).sum() / ab)
                rows.append((th, 0.726 * bn + 0.812 * bn ** 2, sa, af, ab, bf, bb))
    th, b, sa, af, ab, bf, bb = np.array(rows).T
    t, ct = np.exp(-2 * sa), np.cos(th)
    lsq = lambda y, cols: np.round(np.linalg.lstsq(np.stack(cols, 1), y, rcond=None)[0], 4).tolist()
    one = np.ones_like(t)
    print("a_f [1, t, t^2, t cos, 1 - cos]:", lsq(af, [one, t, t * t, t * ct, 1 - ct]))
    print("a_b [1, t, t b, 1 - cos, (1 - cos) t]:", lsq(ab, [one, t, t * b, 1 - ct, (1 - ct) * t]))
    print("beta_f / b range:", (bf / b).min(), (bf / b).max())
    print("beta_b [b, b t, b^2]:", lsq(bb, [b, b * t, b * b]))


def karis(sl, sv, cos_phi, vl, c, rough):
    """The pre-ADR-0984 single scattering (Karis 2016 fits), for the comparison."""
    sl, sv, cos_phi, vl = (np.asarray(a, float)[..., None] for a in (sl, sv, cos_phi, vl))
    c = np.clip(np.asarray(c, float), 1e-4, 1)
    cos_td = np.maximum(np.cos(0.5 * np.abs(np.arcsin(sv) - np.arcsin(sl))), 1e-3)
    chp = np.sqrt(np.clip(0.5 + 0.5 * cos_phi, 0, 1))
    b = max(rough * rough, 1 / 255)
    hs = sl + sv
    out = gauss(b * np.maximum(1.41421356 * chp, 0.2), hs) * 0.25 * chp * fres(np.sqrt(np.clip(0.5 + 0.5 * vl, 0, 1)))
    ie = 1 / 1.55
    h = chp * (1 + ie * (0.6 - 0.8 * cos_phi))
    ftt = fres(cos_td * np.sqrt(np.clip(1 - h * h, 0, 1)))
    out = out + gauss(0.5 * b, hs) * np.exp(-3.65 * cos_phi - 3.98) * (1 - ftt) ** 2 * c ** (0.5 * np.sqrt(np.clip(1 - h * h * ie * ie, 0, 1)) / cos_td)
    ftrt = fres(cos_td * 0.5)
    return out + gauss(2 * b, hs) * np.exp(17 * cos_phi - 16.78) * (1 - ftrt) ** 2 * ftrt * c ** (0.8 / cos_td)


def check():
    """Azimuthal response (integrated over the light's inclination) against the reference."""
    ti = np.linspace(-1.55, 1.55, 311)[:, None, None]
    dti = ti[1, 0, 0] - ti[0, 0, 0]
    to = np.array([0.0, 0.4, 0.8, 1.1])[None, :, None]
    phi = np.linspace(-PI, PI, 73)[None, None, :]
    integ = lambda S: (S * np.cos(ti)[..., None]).sum(0) * dti
    for name, col in [("blond", [0.85, 0.65, 0.4]), ("brown", [0.35, 0.2, 0.1]), ("black", [0.05, 0.04, 0.03])]:
        for rough in [0.25, 0.45, 0.7]:
            b = rough * rough
            bn = beta_n(b)
            sl, sv = np.sin(ti) + 0 * phi + 0 * to, np.sin(to) + 0 * ti + 0 * phi
            cp = np.cos(phi) + 0 * ti + 0 * to
            vl = np.cos(ti) * np.cos(to) * cp + sl * sv
            ours = integ(shader_bsdf(sl, sv, cp, vl, col, rough, single_only=True))
            old = integ(karis(sl, sv, cp, vl, col, rough))
            ref = np.stack([(H.bcsdf(ti, to, phi, H.sigma_a_from_color(c, bn), bn, bn, nh=129, lobes=(0, 1, 2)) * np.cos(ti)).sum(0) * dti for c in col], -1)
            e = lambda m: np.abs(m - ref).sum() / ref.sum()
            print(f"{name} roughness {rough}: azimuthal L1 error, Karis 2016 {e(old):.3f}, ADR-0984 {e(ours):.3f}")


def render(path):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    N = 220
    y, x = np.mgrid[1:-1:N * 1j, -1:1:N * 1j]
    r2 = x * x + y * y
    m = r2 < 1
    z = np.sqrt(np.clip(1 - r2, 0, 1))
    P = np.stack([x, y, z], -1)
    T = -np.stack([-x * y, 1 - y * y, -z * y], -1)
    T /= np.linalg.norm(T, axis=-1, keepdims=True) + 1e-9
    V = np.array([0, 0, 1.0])
    cols = {"blond": [0.80, 0.62, 0.38], "brown": [0.32, 0.18, 0.09], "black": [0.04, 0.035, 0.03], "red": [0.55, 0.18, 0.07]}
    lights = {"key": [0.6, 0.4, 0.7], "rim": [-0.3, 0.5, -0.8]}
    fig, ax = plt.subplots(len(lights), len(cols), figsize=(3 * len(cols), 3 * len(lights)))
    for i, (ln, L) in enumerate(lights.items()):
        L = np.asarray(L, float) / np.linalg.norm(L)
        sl, sv = T @ L, T @ V
        lp, vp = L - sl[..., None] * T, V - sv[..., None] * T
        cp = (lp * vp).sum(-1) / np.sqrt((lp * lp).sum(-1) * (vp * vp).sum(-1) + 1e-4)
        bd = (P * L).sum(-1)
        depth = np.maximum(-bd + np.sqrt(np.maximum(bd * bd - (r2 + z * z - 1), 0)), 0)
        for j, (cn, c) in enumerate(cols.items()):
            img = shader_bsdf(sl, sv, cp, np.full(sl.shape, V @ L), c, 0.45, -0.05, 1.0, np.exp(-6 * depth)) * 3
            ax[i, j].imshow(np.clip(np.where(m[..., None], img / (1 + img), 0.02), 0, 1) ** (1 / 2.2))
            ax[i, j].set_title(f"{cn}, {ln} light", fontsize=8)
            ax[i, j].axis("off")
    plt.tight_layout()
    plt.savefig(path, dpi=80)


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else "check"
    {"fit": fit, "check": check}.get(cmd, lambda: render(sys.argv[2] if len(sys.argv) > 2 else "hair.png"))()
