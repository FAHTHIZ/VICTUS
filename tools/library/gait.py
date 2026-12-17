# SPDX-License-Identifier: Apache-2.0
"""In-place gait cycles on IK-planted feet (ADR-0279).

A gait is a procedural channel layer: the stance foot slides back under the body at the travel
speed (a treadmill, so the clip loops in place and gameplay moves the character), the swing foot
lifts heel-first, travels forward on an arc and plants heel-down. Because the feet are solved
with IK, stance feet never skate relative to the ground speed, whatever the hips do. Style
parameters cover the library's locomotion variety (tired, injured, sneaking, swaggering,
carrying) without hand-keying each one.
"""
from __future__ import annotations

import math
from dataclasses import dataclass, field, replace


@dataclass
class Gait:
    stride: float = 0.62        # metres between successive plants of the same foot / 2
    lift: float = 0.10          # swing foot clearance
    stance: float = 0.6         # fraction of the cycle a foot is on the ground
    width: float = 0.0          # extra half-width between the feet
    bob: float = 0.025          # vertical hips motion
    drop: float = 0.03          # average hips lowering
    hips_yaw: float = 6.0
    hips_roll: float = 2.5
    lean: float = 3.0           # forward spine lean
    chest_yaw: float = 6.0
    arm_swing: float = 22.0
    arm_out: float = 9.0
    elbow: float = -20.0
    elbow_swing: float = 10.0
    curl: float = 18.0
    head_pitch: float = -2.0
    heel: float = 22.0          # heel lift at toe-off
    direction: tuple = (0.0, -1.0)  # travel direction (x, y): forward is -Y
    limp: int = 0               # +1 left leg injured, -1 right leg injured
    limp_amount: float = 0.0
    sway: float = 0.0           # side-to-side upper body sway
    arms: bool = True           # False: leave the arms to other layers (carrying, aiming)
    extra: dict = field(default_factory=dict)  # constant channel offsets


def styled(base: Gait, **kw) -> Gait:
    return replace(base, **kw)


WALK = Gait()
JOG = Gait(stride=0.85, lift=0.14, stance=0.45, bob=0.035, drop=0.05, hips_yaw=7, lean=7, chest_yaw=9,
           arm_swing=34, elbow=-70, elbow_swing=12, curl=40, head_pitch=-5, heel=30)
RUN = Gait(stride=1.05, lift=0.2, stance=0.38, bob=0.045, drop=0.07, hips_yaw=9, lean=10, chest_yaw=12,
           arm_swing=46, elbow=-85, elbow_swing=14, curl=50, head_pitch=-8, heel=38)


def _foot(g: Gait, ph: float):
    """(along, z, heel, pitch) of a foot at cycle phase ph in [0, 1): stance from 0 to g.stance."""
    s = g.stance
    if ph < s:
        k = ph / s
        along = g.stride * (0.5 - k)  # front -> back under the body
        heel = g.heel * max(0.0, (k - 0.7) / 0.3) ** 1.5
        pitch = -10.0 * max(0.0, 1 - k / 0.12) if k < 0.12 else 0.0  # heel strike, toe comes down
        return along, 0.0, heel, pitch
    k = (ph - s) / (1 - s)
    sm = k * k * (3 - 2 * k)
    along = g.stride * (-0.5 + sm)
    z = g.lift * math.sin(math.pi * k) ** 1.3
    heel = g.heel * max(0.0, 1 - k / 0.35)
    pitch = -12.0 * max(0.0, (k - 0.6) / 0.4)
    return along, z, heel, pitch


def layer(g: Gait, phase_offset: float = 0.0):
    """Channel layer f(u, values) adding gait `g` (one cycle per clip)."""
    dx, dy = g.direction
    n = math.hypot(dx, dy) or 1.0
    dx, dy = dx / n, dy / n
    lateral = abs(dx) > 0.5

    def f(u, v):
        u = (u + phase_offset) % 1.0
        ph = 2 * math.pi * u
        for side, t in ((1, "L"), (-1, "R")):
            fp = (u + (0.0 if side > 0 else 0.5)) % 1.0
            along, z, heel, pitch = _foot(g, fp)
            hurt = g.limp == side
            if hurt:
                z *= 1 - 0.5 * g.limp_amount
                heel *= 1 - 0.6 * g.limp_amount
            # Along the travel direction (forward = -Y): `along` > 0 means ahead of the body.
            v[f"foot{t}.x"] += dx * along
            v[f"foot{t}.y"] += dy * along
            v[f"foot{t}.x"] += side * g.width
            if lateral:
                # Crossing over is avoided: the leading foot widens, the trailing narrows.
                v[f"foot{t}.x"] += side * 0.03 * abs(math.sin(math.pi * fp))
                heel *= 0.4
            v[f"foot{t}.z"] += z
            v[f"foot{t}.heel"] += heel
            v[f"foot{t}.pitch"] += pitch
            v[f"foot{t}.yaw"] += side * 4.0
            if g.arms:
                swing = g.arm_swing * math.cos(2 * math.pi * fp) * (0.4 if lateral else 1.0)
                # The arm swings opposite its leg: when the left leg is forward the left arm is back.
                v[f"arm{t}.pitch"] += swing * (1 if dy < 0 else -1) + (2 if not lateral else 0)
                v[f"arm{t}.out"] += g.arm_out - 9.0
                v[f"arm{t}.elbow"] += (g.elbow + 12.0) - g.elbow_swing * max(0.0, -math.cos(2 * math.pi * fp))
                v[f"arm{t}.curl"] += g.curl - 14.0
        # Body: the hips are lowest just after each plant (u = 0.1, 0.6) and highest mid-stance.
        stance_dip = math.cos(2 * ph * 1.0 - 2 * math.pi * 0.2)
        limp = g.limp_amount * (1 if g.limp else 0)
        limp_dip = 0.0
        if g.limp:
            hurt_ph = (u + (0.0 if g.limp > 0 else 0.5)) % 1.0
            limp_dip = 0.035 * limp * math.sin(math.pi * min(1.0, hurt_ph / g.stance)) if hurt_ph < g.stance else 0.0
        v["hips.z"] += -g.drop - g.bob * 0.5 * (1 + stance_dip) - limp_dip
        v["hips.yaw"] += g.hips_yaw * math.cos(ph) * (0.3 if lateral else 1.0) * (1 if dy <= 0 else -1)
        v["hips.roll"] += g.hips_roll * math.sin(2 * ph) * 0.5 - g.sway * math.cos(ph) + (g.limp * 4.0 * limp_dip / 0.035 if g.limp else 0)
        v["hips.x"] += -0.012 * math.cos(ph) * (1 + g.sway * 0.2)
        v["spine.pitch"] += g.lean * (0.45 if dy > 0 else 1.0)
        v["chest.yaw"] += -g.chest_yaw * math.cos(ph) * (0.3 if lateral else 1.0) * (1 if dy <= 0 else -1)
        v["chest.roll"] += g.sway * 0.6 * math.cos(ph)
        v["head.pitch"] += g.head_pitch
        v["head.yaw"] += g.hips_yaw * 0.4 * math.cos(ph)
        v["head.roll"] += -g.sway * 0.3 * math.cos(ph)
        for k, val in g.extra.items():
            v[k] = v.get(k, 0.0) + val

    return f
