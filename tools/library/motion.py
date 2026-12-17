# SPDX-License-Identifier: Apache-2.0
"""Keyframed motion authoring for the VICTUS Library animation packs (ADR-0279).

tools/characters/anim.py describes clips as hand-written samplers. That is fine for 41 cyclic
gaits and poses, but the library has hundreds of one-shot actions (doors, hit reactions, combat,
emotes), and those read best as key poses with timing. This module adds:

* Channels: named scalars ("spine.pitch", "armR.elbow", "footL.y", "face.jawOpen") with a
  standing default, keyed at normalised times and interpolated with monotone cubic Hermite
  curves (no overshoot between keys), per-key easing and per-body-part delay for overlapping
  action (the head and arms trail the torso slightly, which is what makes keyed motion look
  weighty rather than robotic).
* Full-skeleton forward kinematics on the anim.Pose delta convention: posed delta frames compose
  down the hierarchy (D_j = D_parent d_j) and joint positions follow P_j = P_p + D_p (h_j - h_p).
* Solved limbs: feet are IK-planted by default (they stay on the ground wherever the hips go and
  step only where keyed, with heel lift pivoting about the ball of the foot), and hands can be
  pinned to world targets (door handles, ledges, a box being carried). Each limb solve keeps the
  anim.Pose parameterisation (thigh, spread, knee / pitch, out, elbow), so a knee or elbow only
  ever bends about its hinge and blends with keyed values by an IK weight.

All coordinates are VICTUS authoring axes: Z up, -Y forward, +X the character's left, metres,
origin on the ground under the rest hips.
"""
from __future__ import annotations

import math

import numpy as np

import anim

SIDES = ((1, "L"), (-1, "R"))
BODY = ("Spine", "Chest", "Neck", "Head")


# ---- small rotation helpers ----------------------------------------------------------------------


def rot(axis, deg):
    a = np.asarray(axis, float)
    a = a / np.linalg.norm(a)
    t = math.radians(deg)
    c, s = math.cos(t), math.sin(t)
    x, y, z = a
    C = 1 - c
    return np.array([[c + x * x * C, x * y * C - z * s, x * z * C + y * s],
                     [y * x * C + z * s, c + y * y * C, y * z * C - x * s],
                     [z * x * C - y * s, z * y * C + x * s, c + z * z * C]])


def Rx(d):
    return rot((1, 0, 0), d)


def Ry(d):
    return rot((0, 1, 0), d)


def Rz(d):
    return rot((0, 0, 1), d)


def roll_out_m(side, d):
    return Ry(-side * d)


def mat_quat(R):
    m = R
    tr = m[0, 0] + m[1, 1] + m[2, 2]
    if tr > 0:
        s = math.sqrt(tr + 1.0) * 2
        q = [(m[2, 1] - m[1, 2]) / s, (m[0, 2] - m[2, 0]) / s, (m[1, 0] - m[0, 1]) / s, 0.25 * s]
    elif m[0, 0] > m[1, 1] and m[0, 0] > m[2, 2]:
        s = math.sqrt(1.0 + m[0, 0] - m[1, 1] - m[2, 2]) * 2
        q = [0.25 * s, (m[0, 1] + m[1, 0]) / s, (m[0, 2] + m[2, 0]) / s, (m[2, 1] - m[1, 2]) / s]
    elif m[1, 1] > m[2, 2]:
        s = math.sqrt(1.0 + m[1, 1] - m[0, 0] - m[2, 2]) * 2
        q = [(m[0, 1] + m[1, 0]) / s, 0.25 * s, (m[1, 2] + m[2, 1]) / s, (m[0, 2] - m[2, 0]) / s]
    else:
        s = math.sqrt(1.0 + m[2, 2] - m[0, 0] - m[1, 1]) * 2
        q = [(m[0, 2] + m[2, 0]) / s, (m[1, 2] + m[2, 1]) / s, 0.25 * s, (m[1, 0] - m[0, 1]) / s]
    q = np.array(q)
    return q / np.linalg.norm(q)


# ---- channels and curves -------------------------------------------------------------------------

STAND = {
    "hips.x": 0.0, "hips.y": 0.0, "hips.z": -0.012, "hips.yaw": 0.0, "hips.pitch": 0.0, "hips.roll": 0.0,
    "spine.pitch": 1.0, "chest.pitch": 0.0, "neck.pitch": 1.0, "head.pitch": 2.0,
    "jaw": 0.0, "eyes.yaw": 0.0, "eyes.pitch": 0.0,
}
for _p in ("spine", "chest", "neck", "head"):
    STAND.setdefault(f"{_p}.pitch", 0.0)
    STAND[f"{_p}.yaw"] = 0.0
    STAND[f"{_p}.roll"] = 0.0
for _s, _t in SIDES:
    STAND.update({
        f"shoulder{_t}.shrug": 0.0, f"shoulder{_t}.fwd": 0.0,
        f"arm{_t}.pitch": 3.0, f"arm{_t}.out": 9.0, f"arm{_t}.elbow": -12.0, f"arm{_t}.hand": -5.0,
        f"arm{_t}.twist": 0.0, f"arm{_t}.wrist": 0.0, f"arm{_t}.curl": 14.0, f"arm{_t}.thumb": -1.0,
        f"arm{_t}.spread": 0.0, f"arm{_t}.index": 1.0,
        f"hand{_t}.ik": 0.0, f"hand{_t}.x": 0.0, f"hand{_t}.y": 0.0, f"hand{_t}.z": 0.0,
        f"leg{_t}.thigh": -4.0, f"leg{_t}.knee": 8.0, f"leg{_t}.foot": 0.0, f"leg{_t}.toe": 0.0,
        f"leg{_t}.spread": 0.0, f"leg{_t}.turn": 0.0,
        f"foot{_t}.ik": 1.0, f"foot{_t}.x": 0.0, f"foot{_t}.y": 0.0, f"foot{_t}.z": 0.0,
        f"foot{_t}.yaw": 0.0, f"foot{_t}.pitch": 0.0, f"foot{_t}.roll": 0.0, f"foot{_t}.heel": 0.0,
    })

# Overlapping action: channels of these parts sample slightly later than the keys (fraction of
# the clip), so the extremities follow the torso.
DELAY = {"neck": 0.012, "head": 0.022, "eyes": 0.0, "shoulder": 0.008, "arm": 0.018, "hand": 0.0}


def _ease(kind, t):
    if kind == "linear":
        return t
    if kind == "in":
        return t * t
    if kind == "out":
        return 1 - (1 - t) * (1 - t)
    if kind == "snap":  # fast attack, long settle: impacts
        return 1 - (1 - t) ** 3
    if kind == "hold":
        return 0.0
    return t * t * (3 - 2 * t)  # "smooth"


class Curve:
    """Monotone cubic Hermite through (t, v) keys; optional per-segment easing overrides."""

    def __init__(self, keys, loop=False):
        keys = sorted(keys, key=lambda k: k[0])
        self.t = np.array([k[0] for k in keys], float)
        self.v = np.array([k[1] for k in keys], float)
        self.e = [k[2] if len(k) > 2 else None for k in keys]
        self.loop = loop
        n = len(self.t)
        m = np.zeros(n)
        if n > 1:
            d = np.diff(self.v) / np.maximum(np.diff(self.t), 1e-9)
            m[0], m[-1] = d[0], d[-1]
            if loop and abs(self.v[0] - self.v[-1]) < 1e-9 and n > 2:
                m[0] = m[-1] = 0.5 * (d[0] + d[-1])
            for i in range(1, n - 1):
                if d[i - 1] * d[i] <= 0:
                    m[i] = 0.0
                else:
                    w1 = 2 * (self.t[i + 1] - self.t[i]) + (self.t[i] - self.t[i - 1])
                    w2 = (self.t[i + 1] - self.t[i]) + 2 * (self.t[i] - self.t[i - 1])
                    m[i] = (w1 + w2) / (w1 / d[i - 1] + w2 / d[i])
        self.m = m

    def __call__(self, u):
        t, v = self.t, self.v
        if len(t) == 1 or u <= t[0]:
            return float(v[0])
        if u >= t[-1]:
            return float(v[-1])
        i = int(np.searchsorted(t, u) - 1)
        h = t[i + 1] - t[i]
        s = (u - t[i]) / h
        ease = self.e[i + 1]
        if ease is not None:
            return float(v[i] + (v[i + 1] - v[i]) * _ease(ease, s))
        h00 = 2 * s ** 3 - 3 * s ** 2 + 1
        h10 = s ** 3 - 2 * s ** 2 + s
        h01 = -2 * s ** 3 + 3 * s ** 2
        h11 = s ** 3 - s ** 2
        return float(h00 * v[i] + h10 * h * self.m[i] + h01 * v[i + 1] + h11 * h * self.m[i + 1])


class Motion:
    """A keyed clip. `keys` is a list of (u, {channel: value}, ease?) poses; channels not
    mentioned in a key hold their previous value (or the base pose's). `extra(u, values)` may
    add procedural layers (breathing, tremor, oscillation) before the pose is built."""

    def __init__(self, keys, base=None, loop=False, extra=None, delay=True, mirror=False):
        self.base = dict(STAND)
        if base:
            self.base.update(base)
        self.loop = loop
        self.extra = extra
        self.delay = delay
        keys = sorted(keys, key=lambda k: k[0])
        if not keys or keys[0][0] > 0:
            keys = [(0.0, {})] + keys
        names = set()
        for k in keys:
            names |= set(k[1])
        names.discard("*")
        self.curves = {}
        for n in names:
            pts, cur = [], self.base.get(n, 0.0)
            for k in keys:
                if n in k[1]:
                    cur = k[1][n]
                    pts.append((k[0], cur, k[2] if len(k) > 2 else None))
                elif k[1].get("*") == "rest":
                    cur = self.base.get(n, 0.0)
                    pts.append((k[0], cur, k[2] if len(k) > 2 else None))
                elif not pts:
                    pts.append((k[0], cur, None))
            self.curves[n] = Curve(pts, loop)
        self.mirror = mirror

    def values(self, u):
        out = dict(self.base)
        for n, c in self.curves.items():
            uu = u
            if self.delay:
                part = n.split(".")[0].rstrip("LR") if n.split(".")[0][-1] in "LR" else n.split(".")[0]
                uu = u - DELAY.get(part, 0.0)
                if self.loop:
                    uu %= 1.0
                else:
                    uu = max(0.0, uu)
            out[n] = c(uu)
        if self.extra:
            self.extra(u, out)
        if self.mirror:
            out = mirror_values(out)
        return out


REST = {"*": "rest"}


def rest(**kw):
    """A key that returns every channel to the base pose (plus any explicit overrides)."""
    d = dict(kw)
    d["*"] = "rest"
    return d


def mirror_values(v):
    """Left/right mirror of a channel set (yaw and roll flip, sides swap, x flips)."""
    out = {}
    for n, val in v.items():
        part, _, field = n.partition(".")
        m = n
        if part[-1:] in ("L", "R") and part[:-1] in ("shoulder", "arm", "hand", "leg", "foot"):
            m = part[:-1] + ("R" if part[-1] == "L" else "L") + "." + field
        flip = field in ("yaw", "roll", "x", "turn") and part[:-1] not in ("arm",) or n == "eyes.yaw"
        if part[:-1] == "foot" and field in ("yaw", "roll"):
            flip = True
        if part[:-1] == "leg" and field == "turn":
            flip = True
        if part[:-1] == "leg" and field == "spread":
            flip = False
        out[m] = -val if flip else val
    return out


# ---- skeleton kinematics -------------------------------------------------------------------------


class Rig:
    def __init__(self, humanoid):
        self.h = humanoid
        self.names = humanoid.names
        self.parent = humanoid.parent
        self.head = humanoid.head
        self.order = sorted(range(len(self.names)), key=self._depth)
        self.rest_ankle = {t: self.head[self.idx(f"Foot.{t}")].copy() for _, t in SIDES}
        self.rest_ball = {t: self.head[self.idx(f"Toe.{t}")].copy() for _, t in SIDES}
        self.down = {s: roll_out_m(s, -humanoid.arm_rest[s]) for s, _ in SIDES}
        self.ground = float(min(self.rest_ball["L"][2], self.rest_ankle["L"][2]))

    def _depth(self, j):
        d = 0
        while self.parent[j] is not None:
            j = self.parent[j]
            d += 1
        return d

    def idx(self, n):
        return self.names.index(n)

    def fk(self, pose):
        """Delta frames D and positions P of every joint for an anim.Pose."""
        n = len(self.names)
        D = [None] * n
        P = [None] * n
        for j in self.order:
            q = pose.q.get(self.names[j])
            d = np.eye(3) if q is None else _qm(q)
            p = self.parent[j]
            if p is None:
                D[j] = d
                P[j] = self.head[j] + pose.loc
            else:
                D[j] = D[p] @ d
                P[j] = P[p] + D[p] @ (self.head[j] - self.head[p])
        return D, P


def _qm(q):
    x, y, z, w = q / np.linalg.norm(q)
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def _solve(f, x0, lo, hi, iters=14):
    """Damped Gauss-Newton on a 3-vector residual f(x), x clamped to [lo, hi]."""
    x = np.array(x0, float)
    r = f(x)
    lam = 1e-3
    for _ in range(iters):
        err = float(r @ r)
        if err < 1e-10:
            break
        J = np.zeros((3, len(x)))
        for k in range(len(x)):
            dx = np.zeros(len(x))
            dx[k] = 0.25
            J[:, k] = (f(x + dx) - r) / 0.25
        A = J.T @ J + lam * np.eye(len(x))
        step = np.linalg.solve(A, J.T @ r)
        xn = np.clip(x - step, lo, hi)
        rn = f(xn)
        if float(rn @ rn) < err:
            x, r, lam = xn, rn, lam * 0.5
        else:
            lam *= 8
    return x


class Builder:
    """Turns channel values into an anim.Pose, solving planted feet and pinned hands."""

    def __init__(self, rig: Rig):
        self.rig = rig

    def body_pose(self, p, v):
        p.loc = np.array([v["hips.x"], v["hips.y"], v["hips.z"]])
        p.rot("Hips", anim.yaw(v["hips.yaw"]), anim.rx(v["hips.pitch"]), anim.roll_y(v["hips.roll"]))
        for part, joint in (("spine", "Spine"), ("chest", "Chest"), ("neck", "Neck"), ("head", "Head")):
            p.rot(joint, anim.yaw(v[f"{part}.yaw"]), anim.rx(v[f"{part}.pitch"]), anim.roll_y(v[f"{part}.roll"]))
        if v.get("jaw"):
            p.rot("Jaw", anim.rx(-v["jaw"]))
            p.face(jawOpen=min(1.0, v["jaw"] / 14.0))
        for e in ("Eye.L", "Eye.R"):
            if v["eyes.yaw"] or v["eyes.pitch"]:
                p.rot(e, anim.yaw(v["eyes.yaw"]), anim.rx(v["eyes.pitch"]))
        for side, t in SIDES:
            p.rot(f"Shoulder.{t}", anim.roll_out(side, v[f"shoulder{t}.shrug"]), anim.yaw(-side * v[f"shoulder{t}.fwd"]))
        for k, val in v.items():
            if k.startswith("face.") and val > 1e-4:
                p.face(**{k[5:]: float(min(1.0, val))})

    def arm(self, p, side, t, v, pitch, out, elbow):
        p.q.pop(f"UpperArm.{t}", None)
        p.q.pop(f"LowerArm.{t}", None)
        p.q.pop(f"Hand.{t}", None)
        p.arm(side, pitch, out, elbow=elbow, hand=v[f"arm{t}.hand"], twist=v[f"arm{t}.twist"],
              wrist_side=v[f"arm{t}.wrist"])

    def fingers(self, p, side, t, v):
        curl = v[f"arm{t}.curl"]
        thumb = None if v[f"arm{t}.thumb"] < 0 else v[f"arm{t}.thumb"]
        ix = v[f"arm{t}.index"]
        p.fingers(side, curl, thumb=thumb, spread=v[f"arm{t}.spread"], per=(0.8 * ix, 1.0, 1.15, 1.3))

    def build(self, v, p):
        rig = self.rig
        self.body_pose(p, v)
        for side, t in SIDES:
            self.arm(p, side, t, v, v[f"arm{t}.pitch"], v[f"arm{t}.out"], v[f"arm{t}.elbow"])
            self.fingers(p, side, t, v)
            p.leg(side, v[f"leg{t}.thigh"], v[f"leg{t}.knee"], v[f"leg{t}.foot"], toe=v[f"leg{t}.toe"],
                  spread=v[f"leg{t}.spread"], turn=v[f"leg{t}.turn"])
        need_feet = any(v[f"foot{t}.ik"] > 1e-3 for _, t in SIDES)
        need_hands = any(v[f"hand{t}.ik"] > 1e-3 for _, t in SIDES)
        if not (need_feet or need_hands):
            return p
        D, P = rig.fk(p)
        if need_feet:
            for side, t in SIDES:
                w = v[f"foot{t}.ik"]
                if w > 1e-3:
                    self._foot(p, D, P, side, t, v, w)
        if need_hands:
            for side, t in SIDES:
                w = v[f"hand{t}.ik"]
                if w > 1e-3:
                    self._hand(p, D, P, side, t, v, w)
        return p

    # ---- feet ----
    def foot_targets(self, t, v):
        """World ankle target and world foot orientation for the foot channels."""
        rig = self.rig
        F = Rz(v[f"foot{t}.yaw"]) @ Ry(v[f"foot{t}.roll"]) @ Rx(v[f"foot{t}.pitch"])
        off = np.array([v[f"foot{t}.x"], v[f"foot{t}.y"], v[f"foot{t}.z"]])
        ball = rig.rest_ball[t] + off
        ankle0 = rig.rest_ankle[t] + off
        # The foot rotates about the ball; heel lift rotates it about the ball's lateral axis.
        heel = v[f"foot{t}.heel"]
        F = F @ Rx(heel) if heel else F
        ankle = ball + F @ (ankle0 - ball)
        return ankle, F, heel

    def _foot(self, p, D, P, side, t, v, w):
        rig = self.rig
        a, b, c = (rig.idx(f"{n}.{t}") for n in ("UpperLeg", "LowerLeg", "Foot"))
        hips = rig.idx("Hips")
        Dp = D[hips]
        A = P[a]
        ab = rig.head[b] - rig.head[a]
        bc = rig.head[c] - rig.head[b]
        turn = v[f"leg{t}.turn"]
        target, F, heel = self.foot_targets(t, v)

        def end(x):
            thigh, spread, knee = x
            dt = Rx(thigh) @ roll_out_m(side, spread) @ Rz(turn)
            return A + Dp @ dt @ (ab + Rx(knee) @ bc)

        x0 = [v[f"leg{t}.thigh"], v[f"leg{t}.spread"], max(v[f"leg{t}.knee"], 4.0)]
        x = _solve(lambda x: end(x) - target, x0, [-130, -60, 0.0], [80, 60, 155])
        thigh = x[0] * w + x0[0] * (1 - w)
        spread = x[1] * w + x0[1] * (1 - w)
        knee = x[2] * w + v[f"leg{t}.knee"] * (1 - w)
        dt = Rx(thigh) @ roll_out_m(side, spread) @ Rz(turn)
        dk = Rx(knee)
        p.q[f"UpperLeg.{t}"] = mat_quat(dt)
        p.q[f"LowerLeg.{t}"] = mat_quat(dk)
        Dk = Dp @ dt @ dk
        df = Dk.T @ F
        if w < 1:
            fk = _qm(p.q.get(f"Foot.{t}", np.array([0, 0, 0, 1.0])))
            df = _slerp_m(fk, df, w)
        p.q[f"Foot.{t}"] = mat_quat(df)
        toe = v[f"leg{t}.toe"] - heel * w
        p.q[f"Toe.{t}"] = mat_quat(Rx(toe))

    # ---- hands ----
    def _hand(self, p, D, P, side, t, v, w):
        rig = self.rig
        sh = rig.idx(f"Shoulder.{t}")
        a, b, c = (rig.idx(f"{n}.{t}") for n in ("UpperArm", "LowerArm", "Hand"))
        Dp = D[sh]
        A = P[a]
        ab = rig.head[b] - rig.head[a]
        bc = rig.head[c] - rig.head[b]
        down = rig.down[side]
        up = down.T
        twist = v[f"arm{t}.twist"]
        target = np.array([v[f"hand{t}.x"], v[f"hand{t}.y"], v[f"hand{t}.z"]])

        def end(x):
            pitch, out, elbow = x
            du = Rx(pitch) @ roll_out_m(side, out) @ Rz(side * twist) @ down
            dl = up @ Rx(elbow) @ down
            return A + Dp @ du @ (ab + dl @ bc)

        x0 = [v[f"arm{t}.pitch"], v[f"arm{t}.out"], min(v[f"arm{t}.elbow"], -8.0)]
        x = _solve(lambda x: end(x) - target, x0, [-200, -40, -150], [80, 170, -2])
        vals = [x[i] * w + x0[i] * (1 - w) for i in range(3)]
        self.arm(p, side, t, v, *vals)


def _slerp_m(A, B, w):
    qa, qb = mat_quat(A), mat_quat(B)
    if qa @ qb < 0:
        qb = -qb
    q = qa * (1 - w) + qb * w
    return _qm(q / np.linalg.norm(q))


def sampler(motion: Motion, rig: Rig):
    """An anim.py-compatible sampler f(body, pose, u) for a Motion."""
    b = Builder(rig)
    guard = [(rig.idx(f"Foot.{t}"), rig.idx(f"Toe.{t}"), rig.idx(f"LowerLeg.{t}"), t) for _, t in SIDES]
    tips = [([rig.idx(f"{f}3.{t}") for f in ("Thumb", "Index", "Middle", "Ring", "Pinky")] +
             [rig.idx(f"Hand.{t}"), rig.idx(f"LowerArm.{t}")], t) for _, t in SIDES]

    def f(_body, p, u):
        v = motion.values(u)
        b.build(v, p)
        # Floor guard: a free (not IK-planted) foot cannot pass through the ground, so the whole
        # body is raised until the lowest free ankle / toe touches it (falls, get-ups, landings).
        for _ in range(3):
            _D, P = rig.fk(p)
            deficit = 0.0
            for fa, ft, fk, t in guard:
                if v[f"foot{t}.ik"] > 0.999:
                    continue
                deficit = max(deficit, FLOOR_ANKLE - P[fa][2], FLOOR_TOE - P[ft][2], FLOOR_KNEE - P[fk][2])
            for js, t in tips:
                if v[f"hand{t}.ik"] > 0.999:
                    continue
                deficit = max(deficit, max(FLOOR_HAND - P[j][2] for j in js))
            if deficit < 1e-4:
                break
            v = dict(v)
            v["hips.z"] += deficit
            p.q.clear()
            p.loc = np.zeros(3)
            p.morph.clear()
            b.build(v, p)

    return f


FLOOR_ANKLE = 0.05  # rest ankle height is 0.076 m
FLOOR_TOE = 0.018   # rest toe joint height is 0.029 m
FLOOR_KNEE = 0.045  # knee joint centre (kneeling, crawling)
FLOOR_HAND = 0.012  # finger tips, wrists and elbows of free arms


# ---- motion vocabulary helpers ---------------------------------------------------------------------


def step(t, u0, u1, dx=0.0, dy=0.0, lift=0.08, yaw=None, base=None):
    """Keys for one foot step between u0 and u1: the foot lifts (heel first), travels by (dx, dy)
    and plants. `base` is the foot offset before the step (x, y)."""
    bx, by = base or (0.0, 0.0)
    um = u0 + (u1 - u0) * 0.5
    k = [
        (u0, {f"foot{t}.x": bx, f"foot{t}.y": by, f"foot{t}.z": 0.0, f"foot{t}.heel": 0.0, f"foot{t}.pitch": 0.0}),
        (u0 + (u1 - u0) * 0.2, {f"foot{t}.heel": 18.0, f"foot{t}.z": 0.0}),
        (um, {f"foot{t}.x": bx + dx * 0.5, f"foot{t}.y": by + dy * 0.5, f"foot{t}.z": lift, f"foot{t}.heel": 6.0,
              f"foot{t}.pitch": -8.0}),
        (u0 + (u1 - u0) * 0.85, {f"foot{t}.z": 0.012, f"foot{t}.pitch": -6.0, f"foot{t}.heel": 0.0}),
        (u1, {f"foot{t}.x": bx + dx, f"foot{t}.y": by + dy, f"foot{t}.z": 0.0, f"foot{t}.pitch": 0.0}),
    ]
    if yaw is not None:
        k[2][1][f"foot{t}.yaw"] = yaw * 0.6
        k[4][1][f"foot{t}.yaw"] = yaw
    return k


def merge(*lists):
    """Merges key lists, combining keys at the same time."""
    by_t = {}
    for lst in lists:
        for k in lst:
            u = round(k[0], 6)
            entry = by_t.setdefault(u, [{}, None])
            entry[0].update(k[1])
            if len(k) > 2:
                entry[1] = k[2]
    out = []
    for u in sorted(by_t):
        d, e = by_t[u]
        out.append((u, d, e) if e else (u, d))
    return out


def breathing(amount=1.0, rate=1.0):
    def f(u, v):
        b = math.sin(2 * math.pi * u * rate) * amount
        v["chest.pitch"] -= 1.0 * b
        v["neck.pitch"] += 0.5 * b
        v["shoulderL.shrug"] += 1.2 * b
        v["shoulderR.shrug"] += 1.2 * b
    return f


def combine(*fs):
    fs = [f for f in fs if f]

    def g(u, v):
        for f in fs:
            f(u, v)
    return g
