# SPDX-License-Identifier: Apache-2.0
"""VICTUS Library pack: Locomotion (ADR-0279).

Every travelling cycle is in place (treadmill feet on IK, so stance feet never skate) and loops;
the clip's `rootMotion` metadata gives the travel per cycle so gameplay moves the capsule. Styled
walks come from one gait model with different parameters; jumps, climbs, vaults, crawls and swims
are keyed.
"""
from __future__ import annotations

import math

import gait as G
import motion as M
from packs.common import clip, fist, grip, hand_at, lift_feet, mirrored, open_hand, rest, settle

TAGS = ("locomotion",)


def cycle(name, seconds, g, desc, tags=(), base_keys=None, extra=None):
    dx, dy = g.direction
    n = math.hypot(dx, dy) or 1.0
    travel = 2 * g.stride  # one full cycle = two steps
    keys = base_keys or [(0.0, {}), (1.0, {})]
    layers = [G.layer(g)] + ([extra] if extra else [])
    return clip(name, seconds, keys, loop=True, tags=TAGS + tags, root=(dx / n * travel, dy / n * travel, 0),
                desc=desc + f" In place; {travel / seconds:.2f} m/s.", extra=M.combine(*layers))


def walks():
    W = G.WALK
    out = [
        cycle("Walk_Casual", 1.1, W, "Relaxed everyday walk.", ("walk",)),
        cycle("Walk_Brisk", 0.95, G.styled(W, stride=0.72, arm_swing=30, lean=5, bob=0.03), "Purposeful fast walk.",
              ("walk",)),
        cycle("Walk_Tired", 1.4, G.styled(W, stride=0.45, lift=0.05, lean=12, head_pitch=14, arm_swing=8, bob=0.02,
                                          sway=2.0, heel=10, curl=4), "Exhausted shuffle, head down.", ("walk", "tired")),
        cycle("Walk_Injured_L", 1.5, G.styled(W, stride=0.42, limp=1, limp_amount=1.0, lean=6, arm_swing=10,
                                              extra={"armL.pitch": -20, "armL.elbow": -60, "spine.roll": 4}),
              "Limping on a hurt left leg, hand near the thigh.", ("walk", "injured")),
        cycle("Walk_Sneak", 1.6, G.styled(W, stride=0.4, lift=0.12, drop=0.22, bob=0.01, lean=18, arm_swing=6,
                                          elbow=-70, curl=10, head_pitch=-12, heel=8,
                                          extra={"armL.pitch": -25, "armR.pitch": -25, "armL.out": 12,
                                                 "armR.out": 12}), "Crouched tiptoe sneak.", ("walk", "stealth")),
        cycle("Walk_Swagger", 1.2, G.styled(W, stride=0.6, hips_yaw=10, hips_roll=6, chest_yaw=12, sway=4,
                                            arm_swing=26, arm_out=18, lean=-3, head_pitch=-6),
              "Confident swagger with exaggerated shoulder roll.", ("walk", "style")),
        cycle("Walk_Old", 1.6, G.styled(W, stride=0.36, lift=0.04, lean=16, head_pitch=-6, arm_swing=6, bob=0.01,
                                        drop=0.07, width=0.03, heel=6,
                                        extra={"legL.knee": 10, "legR.knee": 10, "armL.elbow": -30, "armR.elbow": -30}),
              "Elderly short-stepped walk, stooped.", ("walk", "style")),
        cycle("Walk_Zombie", 2.0, G.styled(W, stride=0.34, lift=0.03, limp=-1, limp_amount=0.8, sway=6, lean=10,
                                           head_pitch=10, arms=True, arm_swing=3, heel=4,
                                           extra={"armL.pitch": -75, "armR.pitch": -70, "armL.elbow": -15,
                                                  "armR.elbow": -25, "head.roll": 16, "jaw": 12}),
              "Shambling undead walk, arms out, dragging the right foot.", ("walk", "zombie", "style")),
        cycle("Walk_Drunk", 1.5, G.styled(W, stride=0.42, sway=9, width=0.05, lean=4, head_pitch=6, arm_out=24,
                                          hips_roll=6, extra={"head.roll": 8}), "Unsteady drunken weave.",
              ("walk", "style")),
        cycle("Walk_Happy", 0.9, G.styled(W, stride=0.6, bob=0.05, lift=0.13, arm_swing=34, head_pitch=-8, lean=-2,
                                          extra={"face.mouthSmile_L": 0.8, "face.mouthSmile_R": 0.8}),
              "Bouncy happy walk.", ("walk", "emotion")),
        cycle("Walk_Sad", 1.4, G.styled(W, stride=0.45, lift=0.05, lean=8, head_pitch=22, arm_swing=6, bob=0.01,
                                        extra={"shoulderL.fwd": 10, "shoulderR.fwd": 10,
                                               "face.mouthFrown_L": 0.6, "face.mouthFrown_R": 0.6}),
              "Dejected walk, shoulders slumped.", ("walk", "emotion")),
        cycle("Walk_Backward", 1.2, G.styled(W, stride=0.42, direction=(0, 1), lean=2, arm_swing=12),
              "Walking backwards.", ("walk",)),
        cycle("Walk_Strafe_L", 1.1, G.styled(W, stride=0.36, direction=(1, 0), arm_swing=8),
              "Sidestep walk to the left, facing forward.", ("walk", "strafe")),
        cycle("Walk_Strafe_R", 1.1, G.styled(W, stride=0.36, direction=(-1, 0), arm_swing=8),
              "Sidestep walk to the right, facing forward.", ("walk", "strafe")),
        cycle("Walk_Forward_L45", 1.1, G.styled(W, stride=0.5, direction=(0.707, -0.707)),
              "Walk diagonally forward-left, facing forward.", ("walk", "strafe")),
        cycle("Walk_Forward_R45", 1.1, G.styled(W, stride=0.5, direction=(-0.707, -0.707)),
              "Walk diagonally forward-right, facing forward.", ("walk", "strafe")),
        cycle("Walk_Backward_L45", 1.2, G.styled(W, stride=0.42, direction=(0.707, 0.707)),
              "Walk diagonally backward-left.", ("walk", "strafe")),
        cycle("Walk_Backward_R45", 1.2, G.styled(W, stride=0.42, direction=(-0.707, 0.707)),
              "Walk diagonally backward-right.", ("walk", "strafe")),
        cycle("Walk_Carry_Heavy", 1.5, G.styled(W, stride=0.4, arms=False, lean=-6, width=0.04, bob=0.015,
                                                head_pitch=-4),
              "Carrying a heavy box against the stomach.", ("walk", "carry"),
              base_keys=[(0.0, {**hand_at("L", 0.2, -0.3, 1.05), **hand_at("R", -0.2, -0.3, 1.05), **grip("L", 0.6),
                                **grip("R", 0.6)}),
                         (1.0, {**hand_at("L", 0.2, -0.3, 1.05), **hand_at("R", -0.2, -0.3, 1.05)})]),
        cycle("Walk_Crouch", 1.4, G.styled(W, stride=0.44, drop=0.36, bob=0.012, lean=22, lift=0.08, arm_swing=10,
                                           elbow=-50, heel=10, head_pitch=-16), "Crouched walk forward.",
              ("walk", "crouch", "stealth")),
        cycle("Walk_Phone", 1.2, G.styled(W, stride=0.5, arms=False, head_pitch=26, lean=4),
              "Walking while looking at a phone.", ("walk", "prop"),
              base_keys=[(0.0, {**hand_at("R", -0.06, -0.3, 1.18), **grip("R", 0.6), "armL.pitch": 4}),
                         (1.0, {**hand_at("R", -0.06, -0.3, 1.18)})]),
    ]
    out.append(mirrored(next(c for c in out if c.name == "Walk_Injured_L"), "Walk_Injured_R",
                        "Limping on a hurt right leg, hand near the thigh."))
    return out


def runs():
    J, R = G.JOG, G.RUN
    return [
        cycle("Jog_Forward", 0.72, J, "Steady jog.", ("jog",)),
        cycle("Jog_Backward", 0.8, G.styled(J, stride=0.55, direction=(0, 1), lean=0, arm_swing=20),
              "Backpedal jog.", ("jog",)),
        cycle("Jog_Strafe_L", 0.72, G.styled(J, stride=0.55, direction=(1, 0), arm_swing=10),
              "Strafing jog to the left.", ("jog", "strafe")),
        cycle("Jog_Strafe_R", 0.72, G.styled(J, stride=0.55, direction=(-1, 0), arm_swing=10),
              "Strafing jog to the right.", ("jog", "strafe")),
        cycle("Run_Forward", 0.62, R, "Fast run.", ("run",)),
        cycle("Sprint", 0.54, G.styled(R, stride=1.25, lean=16, arm_swing=58, lift=0.26, heel=46),
              "All-out sprint.", ("run",)),
        cycle("Run_Injured", 0.8, G.styled(J, stride=0.6, limp=1, limp_amount=0.8, arm_swing=18,
                                           extra={"armL.pitch": -30, "armL.elbow": -80}),
              "Hobbling run on a hurt left leg.", ("run", "injured")),
        cycle("Run_Scared", 0.6, G.styled(R, lean=6, head_pitch=-10, arm_swing=30, arm_out=30,
                                          extra={"head.yaw": 20, "face.eyeWide_L": 0.8, "face.eyeWide_R": 0.8,
                                                 "face.browInnerUp": 0.8}),
              "Panicked run, glancing back.", ("run", "emotion")),
        cycle("Run_Rifle", 0.66, G.styled(J, arms=False, stride=0.95), "Run carrying a rifle at port arms.",
              ("run", "rifle"),
              base_keys=[(0.0, {**hand_at("R", -0.14, -0.24, 1.12), **hand_at("L", 0.12, -0.36, 1.32),
                                **grip("R"), **grip("L"), "chest.yaw": 10}),
                         (1.0, {**hand_at("R", -0.14, -0.24, 1.12), **hand_at("L", 0.12, -0.36, 1.32)})]),
    ]


def stairs(name, up, seconds):
    g = G.styled(G.WALK, stride=0.3, lift=0.12, lean=10 if up else 2, head_pitch=10 if not up else -2)
    rise = 0.17
    base = G.layer(g)

    def f(u, v):
        base(u, v)
        for side, t in ((1, "L"), (-1, "R")):
            fp = (u + (0.0 if side > 0 else 0.5)) % 1.0
            if fp < g.stance:
                k = fp / g.stance
                z = rise * (1 - k) if up else -rise * k
            else:
                k = (fp - g.stance) / (1 - g.stance)
                sm = k * k * (3 - 2 * k)
                z = rise * sm if up else -rise * (1 - sm)
            v[f"foot{t}.z"] += z + (0.0 if up else rise)
        v["hips.z"] += 0.5 * rise if up else 0.3 * rise
    return clip(name, seconds, [(0.0, {}), (1.0, {})], loop=True, tags=TAGS + ("stairs",),
                root=(0, -0.6, 2 * rise * (1 if up else -1)), extra=f,
                desc=f"Walk {'up' if up else 'down'} 17 cm stairs (in place, two steps per cycle).")


def turns():
    out = []
    for ang in (90, 180):
        for d, sgn in (("L", 1), ("R", -1)):
            yaw = ang * sgn
            lead = d
            other = "R" if d == "L" else "L"
            sec = 0.9 if ang == 90 else 1.2
            keys = M.merge([(0.0, {}), (0.35, {"hips.yaw": yaw * 0.45, "chest.yaw": yaw * 0.1, "head.yaw": yaw * 0.15,
                                               "hips.z": -0.03}),
                            (0.7, {"hips.yaw": yaw * 0.9}), (1.0, rest(**{"hips.yaw": yaw}))],
                           M.step(lead, 0.05, 0.45, lift=0.06, yaw=yaw * 0.7,
                                  base=(0.1 if lead == "L" else -0.1, 0.0)),
                           M.step(other, 0.4, 0.85, lift=0.06, yaw=yaw, base=(0.1 if other == "L" else -0.1, 0.0)))
            out.append(clip(f"Turn_{ang}_{d}", sec, keys, tags=TAGS + ("turn",), delay=False,
                            desc=f"Turn {ang} degrees on the spot to the {'left' if d == 'L' else 'right'} "
                                 f"(root yaw {yaw:+d})."))
    return out


def jumps():
    crouch = {"hips.z": -0.24, "spine.pitch": 18, "head.pitch": -10, "armL.pitch": 40, "armR.pitch": 40,
              "armL.elbow": -20, "armR.elbow": -20}
    air = {**lift_feet(0.0), "hips.z": 0.25, "legL.thigh": -30, "legR.thigh": -12, "legL.knee": 50, "legR.knee": 40,
           "legL.foot": 20, "legR.foot": 30, "armL.pitch": -110, "armR.pitch": -110, "armL.out": 20, "armR.out": 20,
           "spine.pitch": -4, "head.pitch": -8}
    fall = {**lift_feet(0.0), "legL.thigh": -20, "legR.thigh": -6, "legL.knee": 30, "legR.knee": 18,
            "armL.pitch": -60, "armR.pitch": -60, "armL.out": 60, "armR.out": 60, "spine.pitch": 4}
    land = {"hips.z": -0.3, "spine.pitch": 22, "head.pitch": -14, "armL.pitch": -20, "armR.pitch": -20,
            "armL.out": 30, "armR.out": 30}
    return [
        clip("Jump_Start", 0.5, [(0.0, {}), (0.6, crouch), (0.85, {"hips.z": 0.02, "footL.heel": 40,
                                                                   "footR.heel": 40, "armL.pitch": -120,
                                                                   "armR.pitch": -120}, "out"),
                                 (1.0, {**air, "hips.z": 0.15})], tags=TAGS + ("jump",),
             desc="Standing jump take-off; chain into Jump_Air_Loop."),
        clip("Jump_Air_Loop", 0.8, [(0.0, air), (0.5, {**air, "legL.thigh": -26, "legR.thigh": -16}), (1.0, air)],
             loop=True, tags=TAGS + ("jump", "air"), desc="Airborne hold (loops)."),
        clip("Fall_Loop", 1.0, [(0.0, fall), (0.5, {**fall, "armL.pitch": -80, "armR.pitch": -40, "legL.thigh": -6,
                                                   "legR.thigh": -24}), (1.0, fall)], loop=True,
             tags=TAGS + ("fall", "air"), desc="Falling, arms windmilling for balance (loops)."),
        clip("Jump_Land", 0.6, [(0.0, {**air, "hips.z": 0.0}), (0.15, land, "snap"), (1.0, rest())],
             tags=TAGS + ("jump", "land"), desc="Soft landing from a jump."),
        clip("Land_Hard", 1.4, [(0.0, {**fall, "hips.z": 0.0}),
                                (0.1, {"hips.z": -0.52, "spine.pitch": 40, "head.pitch": -20, "footL.y": -0.1,
                                       **hand_at("R", -0.25, -0.45, 0.06), "handR.ik": 1.0, **open_hand("R"),
                                       "armL.pitch": -10, "armL.out": 60}, "snap"),
                                (0.45, {"hips.z": -0.5}), (1.0, rest())], tags=TAGS + ("land",),
             desc="Superhero landing from a big fall: knee and hand down, then rise."),
        clip("Jump_Running", 0.9, M.merge(
            [(0.0, {}), (0.2, {"hips.z": -0.1, "spine.pitch": 10, "armL.pitch": 30, "armR.pitch": -40}),
             (0.35, {**air, "hips.z": 0.3, "legL.thigh": -70, "legL.knee": 60, "legR.thigh": 20, "legR.knee": 50,
                     "armL.pitch": -60, "armR.pitch": 40, "hips.y": -0.6}, "out"),
             (0.7, {**air, "hips.z": 0.1, "legL.thigh": -40, "legR.thigh": -10, "hips.y": -1.4}),
             (0.85, {**land, "hips.z": -0.2, "hips.y": -1.8, "footL.y": -1.8, "footR.y": -1.8, "footL.ik": 1.0,
                     "footR.ik": 1.0}, "snap"),
             (1.0, rest(**{"hips.y": -2.0, "footL.y": -2.0, "footR.y": -2.0}))]),
             tags=TAGS + ("jump",), root=(0, -2.0, 0), delay=False, desc="Running long jump covering 2 m."),
    ]


def crouch_idle():
    c = {"hips.z": -0.42, "spine.pitch": 24, "head.pitch": -18, "footL.y": -0.12, "footR.y": 0.1, "footR.heel": 30,
         "armL.pitch": -30, "armR.pitch": -20, "armL.elbow": -60, "armR.elbow": -40}
    return clip("Crouch_Idle", 3.0, [(0.0, c), (1.0, c)], loop=True, tags=TAGS + ("crouch", "idle"),
                desc="Low crouch, weight on the balls of the feet (loops).", extra=M.breathing(1.0, 2))


def prone():
    base = {**lift_feet(0.0), "handL.ik": 0.0, "handR.ik": 0.0, "hips.z": -0.86, "hips.pitch": 86, "spine.pitch": -4, "head.pitch": -40,
            "legL.foot": 50, "legR.foot": 50, "legL.spread": 8, "legR.spread": 8,
            "armL.pitch": -120, "armR.pitch": -120, "armL.out": 60, "armR.out": 60, "armL.elbow": -100,
            "armR.elbow": -100, "armL.twist": 40, "armR.twist": 40}

    def crawl(u, v):
        s = math.sin(2 * math.pi * u)
        v["armL.pitch"] += 25 * s
        v["armR.pitch"] -= 25 * s
        v["armL.elbow"] += 25 * s
        v["armR.elbow"] -= 25 * s
        v["legL.thigh"] += -30 * max(0, -s)
        v["legR.thigh"] += -30 * max(0, s)
        v["legL.knee"] += 70 * max(0, -s)
        v["legR.knee"] += 70 * max(0, s)
        v["legL.spread"] += 25 * max(0, -s)
        v["legR.spread"] += 25 * max(0, s)
        v["hips.roll"] += 4 * s
        v["hips.yaw"] += 3 * s
    kneel = {"hips.z": -0.5, "footL.y": 0.15, "footR.y": 0.25, "spine.pitch": 40, "legL.thigh": -10,
             **hand_at("L", 0.2, -0.4, 0.05), **hand_at("R", -0.2, -0.4, 0.05), **open_hand("L"), **open_hand("R")}
    return [
        clip("Prone_Idle", 3.0, [(0.0, base), (1.0, base)], loop=True, tags=TAGS + ("prone", "idle"),
             desc="Lying prone on the elbows (loops).", extra=M.breathing(0.6, 1)),
        clip("Prone_Crawl", 1.6, [(0.0, base), (1.0, base)], loop=True, tags=TAGS + ("prone", "crawl"),
             root=(0, -0.6, 0), desc="Army crawl on elbows and knees (in place, 0.38 m/s).", extra=crawl),
        clip("Stand_To_Prone", 1.6, [(0.0, {}), (0.35, kneel), (0.7, {**base, "hips.z": -0.7, "hips.pitch": 60}),
                                     (1.0, base)], tags=TAGS + ("prone", "transition"), delay=False,
             desc="Drop from standing to prone via the hands."),
        clip("Prone_To_Stand", 1.8, [(0.0, base), (0.35, {**base, "hips.z": -0.7, "hips.pitch": 60}),
                                     (0.65, kneel), (1.0, rest())], tags=TAGS + ("prone", "transition"), delay=False,
             desc="Push up from prone and stand."),
    ]


def swim():
    sw = {**lift_feet(0.0), "hips.pitch": 70, "head.pitch": -55, "spine.pitch": -6, "legL.foot": 40, "legR.foot": 40}

    def stroke(u, v):
        ph = 2 * math.pi * u
        a = 0.5 - 0.5 * math.cos(ph)
        v["armL.pitch"] += -160 + 120 * a
        v["armR.pitch"] += -160 + 120 * a
        v["armL.out"] += 20 + 60 * a
        v["armR.out"] += 20 + 60 * a
        v["armL.elbow"] += -60 * math.sin(ph) ** 2
        v["armR.elbow"] += -60 * math.sin(ph) ** 2
        k = max(0.0, math.sin(ph + 1.0))
        v["legL.thigh"] += -40 * k
        v["legR.thigh"] += -40 * k
        v["legL.knee"] += 90 * k
        v["legR.knee"] += 90 * k
        v["legL.spread"] += 25 * k
        v["legR.spread"] += 25 * k
        v["hips.z"] += 0.03 * math.sin(ph)

    def tread(u, v):
        ph = 2 * math.pi * u
        for side, t in ((1, "L"), (-1, "R")):
            v[f"arm{t}.pitch"] += -40 + 25 * math.sin(ph * 2 + side)
            v[f"arm{t}.out"] += 50 + 20 * math.cos(ph * 2)
            v[f"leg{t}.thigh"] += -30 + 25 * math.sin(ph + side * 1.5)
            v[f"leg{t}.knee"] += 50 + 30 * math.sin(ph + side * 1.5 + 1)
        v["hips.z"] += 0.02 * math.sin(ph * 2)
    tw = {**lift_feet(0.0), "spine.pitch": 4, "head.pitch": -6, "armL.elbow": -40, "armR.elbow": -40}
    return [
        clip("Swim_Breaststroke", 1.4, [(0.0, sw), (1.0, sw)], loop=True, tags=TAGS + ("swim",), root=(0, -1.4, 0),
             desc="Breaststroke (in place, 1.0 m/s); hips height is the water line.", extra=stroke),
        clip("Swim_Tread", 2.0, [(0.0, tw), (1.0, tw)], loop=True, tags=TAGS + ("swim", "idle"),
             desc="Treading water upright (loops).", extra=tread),
    ]


def climbing():
    ledge = 2.15
    hang = {**lift_feet(0.0), "hips.z": 0.2, **hand_at("L", 0.22, -0.18, ledge), **hand_at("R", -0.22, -0.18, ledge),
            **grip("L"), **grip("R"), "legL.thigh": -8, "legR.thigh": -2, "legL.knee": 12, "legR.knee": 6,
            "legL.foot": 30, "legR.foot": 30, "head.pitch": -10}

    def shimmy(dx):
        def f(u, v):
            ph = 2 * math.pi * u
            v["handL.x"] += dx * 0.2 * (max(0, math.sin(ph)) if dx > 0 else max(0, -math.sin(ph))) - dx * 0.1
            v["handR.x"] += dx * 0.2 * (max(0, -math.sin(ph)) if dx > 0 else max(0, math.sin(ph))) - dx * 0.1
            v["hips.x"] += 0.02 * math.sin(ph)
            v["hips.roll"] += 4 * math.sin(ph)
            v["legL.thigh"] += -6 * math.sin(ph)
            v["legR.thigh"] += 6 * math.sin(ph)
        return f
    top = 1.2
    climb = [(0.0, hang),
             (0.3, {**hang, "hips.z": 0.55, "hips.y": -0.05, "spine.pitch": 20, "legL.thigh": -50, "legL.knee": 90,
                    **hand_at("L", 0.22, -0.18, ledge), **hand_at("R", -0.22, -0.18, ledge)}),
             (0.55, {**hang, "hips.z": 0.95, "hips.y": -0.25, "spine.pitch": 45, "head.pitch": -20,
                     **hand_at("L", 0.24, -0.3, ledge - 0.02), **hand_at("R", -0.24, -0.3, ledge - 0.02),
                     "footL.ik": 1.0, "footL.x": 0.1, "footL.y": -0.28, "footL.z": ledge - 0.0,
                     "legR.thigh": 10, "legR.knee": 40}),
             (0.8, {"hips.z": ledge - 0.2, "hips.y": -0.45, "spine.pitch": 20, "handL.ik": 0.0, "handR.ik": 0.0,
                    "footL.ik": 1.0, "footR.ik": 1.0, "footL.x": 0.1, "footL.y": -0.45, "footL.z": ledge,
                    "footR.x": -0.1, "footR.y": -0.4, "footR.z": ledge, **open_hand("L"), **open_hand("R"),
                    "legL.thigh": 0, "legR.thigh": 0, "legL.knee": 0, "legR.knee": 0}),
             (1.0, rest(**{"hips.z": ledge, "hips.y": -0.5, "footL.z": ledge, "footR.z": ledge, "footL.y": -0.5,
                           "footR.y": -0.5}))]
    vault_h = 0.95
    vault = [(0.0, {}),
             (0.2, {"hips.z": -0.08, "hips.y": -0.2, "spine.pitch": 20, **hand_at("L", 0.15, -0.6, vault_h),
                    **hand_at("R", -0.15, -0.6, vault_h), "handL.ik": 0.4, "handR.ik": 0.4}),
             (0.4, {**lift_feet(0.0), "hips.z": 0.25, "hips.y": -0.55, "hips.roll": 25, "spine.pitch": 30,
                    **hand_at("L", 0.15, -0.6, vault_h), **hand_at("R", -0.15, -0.6, vault_h),
                    "legL.thigh": -80, "legR.thigh": -70, "legL.spread": 40, "legR.spread": -10,
                    "legL.knee": 40, "legR.knee": 60}),
             (0.6, {**lift_feet(0.0), "hips.z": 0.15, "hips.y": -0.95, "hips.roll": 10, "handL.ik": 0.0,
                    "handR.ik": 0.0, "armL.out": 50, "armR.pitch": -40, "legL.thigh": -40, "legR.thigh": -30,
                    "legL.knee": 30, "legR.knee": 40}),
             (0.8, {"hips.z": -0.18, "hips.y": -1.3, "hips.roll": 0, "footL.ik": 1.0, "footR.ik": 1.0,
                    "footL.y": -1.35, "footR.y": -1.25, "spine.pitch": 18}, "snap"),
             (1.0, rest(**{"hips.y": -1.5, "footL.y": -1.5, "footR.y": -1.5}))]
    slide = {"hips.z": -0.72, "hips.pitch": -55, "hips.y": -1.5, **lift_feet(0.0), "legL.thigh": -10,
             "legR.thigh": -40, "legR.knee": 90, "legL.knee": 5, "spine.pitch": 30, "head.pitch": 10,
             "armL.out": 60, "armR.pitch": -20, "armL.pitch": 20, **open_hand("L")}
    return [
        clip("Hang_Idle", 2.4, [(0.0, hang), (1.0, hang)], loop=True, tags=TAGS + ("climb", "hang"),
             desc=f"Hanging from a ledge at {ledge} m by both hands (loops).", extra=M.breathing(0.8, 1)),
        clip("Hang_Shimmy_L", 1.2, [(0.0, hang), (1.0, hang)], loop=True, tags=TAGS + ("climb", "hang"),
             root=(0.4, 0, 0), desc="Shimmy left along a ledge (in place).", extra=shimmy(1)),
        clip("Hang_Shimmy_R", 1.2, [(0.0, hang), (1.0, hang)], loop=True, tags=TAGS + ("climb", "hang"),
             root=(-0.4, 0, 0), desc="Shimmy right along a ledge (in place).", extra=shimmy(-1)),
        clip("Ledge_Climb_Up", 2.0, climb, tags=TAGS + ("climb",), root=(0, -0.5, ledge), delay=False,
             desc=f"Pull up from hanging and stand on top of the ledge ({ledge} m up, 0.5 m in)."),
        clip("Climb_Up_Low", 1.4, [(0.0, {}),
                                   (0.3, {**hand_at("L", 0.2, -0.45, top), **hand_at("R", -0.2, -0.45, top),
                                          "spine.pitch": 25, "footL.ik": 1.0, "footL.x": 0.1, "footL.y": -0.4,
                                          "footL.z": top, "hips.z": 0.1, "hips.y": -0.1}),
                                   (0.65, {"hips.z": top - 0.1, "hips.y": -0.4, "spine.pitch": 20,
                                           "footR.x": -0.1, "footR.y": -0.45, "footR.z": top, "handL.ik": 0.0,
                                           "handR.ik": 0.0, "footL.y": -0.5}),
                                   (1.0, rest(**{"hips.z": top, "hips.y": -0.5, "footL.z": top, "footR.z": top,
                                                 "footL.y": -0.5, "footR.y": -0.5}))],
             tags=TAGS + ("climb",), root=(0, -0.5, top), delay=False,
             desc=f"Step-and-push climb onto a {top} m wall."),
        clip("Vault_Low", 1.1, vault, tags=TAGS + ("vault",), root=(0, -1.5, 0), delay=False,
             desc=f"Speed vault over a {vault_h} m obstacle 0.6 m ahead."),
        clip("Slide", 1.6, [(0.0, {}), (0.2, {**slide, "hips.y": -0.6, "hips.z": -0.5, "hips.pitch": -30}),
                            (0.35, slide), (0.75, {**slide, "hips.y": -3.0}, "linear"),
                            (1.0, rest(**{"hips.y": -3.4, "footL.y": -3.4, "footR.y": -3.4}))],
             tags=TAGS + ("slide",), root=(0, -3.4, 0), delay=False,
             desc="Baseball slide under an obstacle, back on the feet after 3.4 m."),
    ]


def ladder_like():
    return []


def clips():
    out = walks() + runs() + [stairs("Stairs_Up", True, 1.2), stairs("Stairs_Down", False, 1.1)]
    out += turns() + jumps() + [crouch_idle()] + prone() + swim() + climbing()
    return out


PACK = {
    "id": "anim_locomotion",
    "name": "Locomotion",
    "category": "Animation",
    "description": "Styled walks (casual, brisk, tired, injured, sneak, swagger, old, zombie, drunk, happy, sad, "
                   "carry, phone), eight-way walks, jogs, runs and sprint, stairs, turns, jumps and landings, "
                   "crouch, prone crawl, swimming, ledge hang, shimmy and climb, vault and slide. Cycles are "
                   "in place with root-motion metadata.",
    "tags": ["locomotion", "walk", "run", "jog", "stairs", "jump", "climb", "vault", "swim", "crawl", "turn"],
}
