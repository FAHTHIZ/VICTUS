# SPDX-License-Identifier: Apache-2.0
"""VICTUS Library pack: Hit Reactions and Collisions (ADR-0279).

Reactions are generated from the physics of the hit rather than hand-keyed one by one: an
impulse direction (where the hit comes from), a body region (head, chest, gut, legs) and a
strength (light, medium, heavy). The struck part snaps away from the impulse with a fast attack,
the rest of the body follows with a delay (overlapping action), everything settles with a damped
oscillation, and heavy hits push the character into recovery steps along the impulse. Arms fly
toward the hit (inertia) and come back up to guard. The same parameters feed the active ragdoll
(ADR-0274), so an animated reaction and a simulated one agree on which way the body goes.

Also: knockbacks, knockdowns that end lying down and get-ups from face up and face down,
staggers, shoulder bumps, running into walls, trips, slips, explosions, electrocution and stuns.
"""
from __future__ import annotations

import math

import motion as M
from packs.common import clip, fist, lift_feet, open_hand, rest, settle, shake

TAGS = ("reaction", "hit")
DIRS = {"Front": (0.0, 1.0), "Back": (0.0, -1.0), "Left": (-1.0, 0.0), "Right": (1.0, 0.0)}  # push direction (x, y)
STRENGTH = {"Light": (0.45, 0.6), "Medium": (1.0, 0.9), "Heavy": (1.7, 1.4)}


def hit(direction, region, strength):
    px, py = DIRS[direction]          # where the body is pushed (authoring x = left, +y = back)
    a, seconds = STRENGTH[strength]
    imp = 0.12                        # impact time (fraction)
    back = py                         # +1 pushed backward (hit from the front)
    side = -px                        # +1 pushed to the character's right (hit from the left)
    k = {}
    # Torso response by region.
    head_w = {"Head": 1.0, "Chest": 0.45, "Gut": 0.25, "Legs": 0.15}[region]
    chest_w = {"Head": 0.35, "Chest": 1.0, "Gut": 0.6, "Legs": 0.3}[region]
    fold = 1.0 if region == "Gut" else 0.0
    k["head.pitch"] = -22 * a * head_w * back + 10 * fold * a
    k["neck.pitch"] = -10 * a * head_w * back
    k["head.roll"] = -18 * a * head_w * side
    k["head.yaw"] = 14 * a * head_w * side
    k["chest.pitch"] = -10 * a * chest_w * back + 16 * fold * a
    k["spine.pitch"] = -6 * a * chest_w * back + 18 * fold * a
    k["chest.roll"] = -9 * a * chest_w * side
    k["spine.roll"] = -5 * a * chest_w * side
    k["chest.yaw"] = 8 * a * chest_w * side * (1 if region != "Legs" else 0.3)
    k["hips.y"] = 0.04 * a * back
    k["hips.x"] = -0.03 * a * side
    # Arms: inertia throws them toward the hit, hands open.
    for s, t in ((1, "L"), (-1, "R")):
        k[f"arm{t}.pitch"] = 3 - 22 * a * back
        k[f"arm{t}.out"] = 9 + 16 * a * (1 if side * s < 0 else 0.3)
        k[f"arm{t}.elbow"] = -12 - 25 * a
        k.update(open_hand(t))
    k["face.eyeSquint_L"] = k["face.eyeSquint_R"] = min(1.0, 0.6 * a)
    k["face.mouthStretch_L"] = k["face.mouthStretch_R"] = min(1.0, 0.35 * a)
    k["face.browDown_L"] = k["face.browDown_R"] = min(1.0, 0.5 * a)
    if region == "Gut":
        for s, t in ((1, "L"), (-1, "R")):
            k[f"arm{t}.pitch"] = -30
            k[f"arm{t}.elbow"] = -80
            k[f"arm{t}.out"] = 4
        k["hips.y"] = 0.06 * a
        k["hips.z"] = -0.06 * a
    if region == "Legs":
        hurt = "L" if (side > 0 or (side == 0 and back > 0)) else "R"
        k["hips.z"] = -0.1 * a
        k["hips.roll"] = 6 * a * (1 if hurt == "L" else -1)
        k[f"foot{hurt}.heel"] = 20 * a
    keys = [(0.0, {}), (imp, k, "snap")]
    # Guard comes up after the hit (medium and heavy).
    guard = {}
    if a >= 1.0:
        for s, t in ((1, "L"), (-1, "R")):
            guard[f"arm{t}.pitch"] = -45
            guard[f"arm{t}.out"] = 14
            guard[f"arm{t}.elbow"] = -110
            guard.update(fist(t))
        guard["head.pitch"] = 6
        guard["chest.pitch"] = 4
        keys.append((0.42, {**{n: v * 0.35 for n, v in k.items() if not n.startswith(("arm", "face"))}, **guard}))
    else:
        keys.append((0.4, {n: v * 0.3 for n, v in k.items()}))
    keys.append((1.0, rest(**({"hips.y": 0.0} if a < 1.5 else {}))))
    root = (0.0, 0.0, 0.0)
    if strength == "Heavy":
        # Recovery steps along the push.
        d = 0.32
        lead = "R" if (back > 0 or side > 0) else "L"
        trail = "L" if lead == "R" else "R"
        steps = M.merge(M.step(lead, 0.16, 0.38, dx=px * d, dy=py * d, lift=0.05),
                        M.step(trail, 0.36, 0.6, dx=px * d, dy=py * d, lift=0.04))
        keys = M.merge(keys, steps, [(1.0, {"hips.x": px * d, "hips.y": py * d})])
        root = (px * d, py * d, 0.0)
    extra = M.combine(settle("chest.pitch", -5 * a * back, imp + 0.04), settle("head.roll", -7 * a * side, imp + 0.03),
                      settle("head.pitch", -6 * a * back, imp + 0.05))
    return clip(f"Hit_{region}_{direction}_{strength}", seconds, keys, tags=TAGS + (region.lower(), strength.lower()),
                desc=f"{strength} hit to the {region.lower()} from the {direction.lower()}"
                     + (", with recovery steps." if strength == "Heavy" else "."), extra=extra, root=root)


LYING_UP = {"hips.z": -0.86, "hips.y": 0.0, "hips.pitch": -88, "spine.pitch": 2, "chest.pitch": 0, "head.pitch": -6,
            **lift_feet(0.0), "legL.thigh": 0, "legR.thigh": 0, "legL.knee": 8, "legR.knee": 14, "legL.foot": 30,
            "legR.foot": 30, "legL.spread": 6, "legR.spread": 5,
            "armL.pitch": 0, "armR.pitch": 0, "armL.out": 30, "armR.out": 42, "armL.elbow": -20, "armR.elbow": -35,
            "armL.curl": 25, "armR.curl": 25}
LYING_DOWN = {"hips.z": -0.84, "hips.y": 0.0, "hips.pitch": 88, "spine.pitch": -2, "chest.pitch": 0,
              "head.pitch": -20, "head.yaw": 70, **lift_feet(0.0), "legL.thigh": 0, "legR.thigh": -14,
              "legL.knee": 6, "legR.knee": 30, "legL.foot": 50, "legR.foot": 50, "legL.spread": 6, "legR.spread": 4,
              "armL.pitch": 4, "armR.pitch": 8, "armL.out": 60, "armR.out": 30, "armL.elbow": -8,
              "armR.elbow": -6, "armL.curl": 25, "armR.curl": 25}


def knockdown(front):
    """Front: hit from the front, falls on the back and ends lying face up."""
    s = 1 if front else -1
    end = LYING_UP if front else LYING_DOWN
    end = dict(end)
    end["hips.y"] = 0.95 * s
    mid = {"hips.z": -0.45, "hips.y": 0.45 * s, "hips.pitch": -45 * s, **lift_feet(0.0),
           "legL.thigh": -50, "legR.thigh": -30, "legL.knee": 40, "legR.knee": 30, "legL.foot": 10, "legR.foot": 10,
           "armL.pitch": -70 * s, "armR.pitch": -60 * s, "armL.out": 50, "armR.out": 55, "armL.elbow": -20,
           "armR.elbow": -25, "head.pitch": 24 * s if front else -10, "spine.pitch": 8 * s,
           "face.eyeWide_L": 0.7, "face.eyeWide_R": 0.7, "face.mouthStretch_L": 0.5, "face.mouthStretch_R": 0.5}
    keys = [(0.0, {}),
            (0.1, {"chest.pitch": -16 * s, "head.pitch": -24 * s, "hips.y": 0.06 * s, "armL.out": 30, "armR.out": 30},
             "snap"),
            (0.22, {"footL.ik": 1.0, "footR.ik": 1.0, "hips.y": 0.18 * s, "hips.z": -0.08, "footR.y": 0.25 * s}),
            (0.42, mid, "in"),
            (0.58, {**end, "hips.z": -0.8, "head.pitch": 10 if front else -30}, "in"),
            (0.66, {"hips.z": -0.84, "head.pitch": -14 if front else -24}),
            (1.0, end)]
    return clip("Knockdown_" + ("Front" if front else "Back"), 2.0, keys, tags=TAGS + ("knockdown",),
                desc=("Heavy hit from the front: stagger back, fall and land on the back (ends lying face up, root 0.95 m "
                      "back)." if front else "Heavy hit from behind: pitch forward onto the chest (ends lying face "
                                             "down, root 0.95 m forward)."),
                root=(0, 0.95 * s, 0), extra=settle("head.pitch", 8, 0.62))


def getup(face_up):
    start = dict(LYING_UP if face_up else LYING_DOWN)
    if face_up:
        keys = [(0.0, start),
                (0.2, {"spine.pitch": 30, "chest.pitch": 20, "head.pitch": 20, "armL.pitch": 30, "armR.pitch": 30,
                       "armL.out": 20, "armR.out": 20, "legL.thigh": -50, "legL.knee": 100, "legR.thigh": -10}),
                (0.42, {"hips.pitch": -45, "hips.z": -0.7, "hips.y": 0.15, "spine.pitch": 35, "legL.thigh": -110,
                        "legL.knee": 140, "legR.thigh": -60, "legR.knee": 120, "legL.foot": -20, "legR.foot": -10,
                        "armR.pitch": 50, "armR.out": 30, "armR.elbow": -5}),
                (0.62, {"hips.pitch": -5, "hips.z": -0.5, "hips.y": 0.05, "spine.pitch": 35, "footL.ik": 1.0,
                        "footR.ik": 1.0, "footL.y": -0.1, "head.pitch": 0}, "out"),
                (0.85, {"hips.z": -0.08, "spine.pitch": 8, "footL.y": 0.0}),
                (1.0, rest())]
        desc = "Get up from lying on the back: sit up, tuck the legs, push off one hand and stand."
    else:
        keys = [(0.0, start),
                (0.2, {"head.yaw": 0, "head.pitch": -20, "armL.pitch": -60, "armR.pitch": -60, "armL.out": 30,
                       "armR.out": 30, "armL.elbow": -90, "armR.elbow": -90}),
                (0.4, {"hips.pitch": 60, "hips.z": -0.62, "spine.pitch": -20, "armL.pitch": -80, "armR.pitch": -80,
                       "armL.elbow": -10, "armR.elbow": -10, "legL.thigh": -60, "legL.knee": 120, "legR.thigh": -30,
                       "legR.knee": 110, "head.pitch": -10}),
                (0.62, {"hips.pitch": 10, "hips.z": -0.5, "hips.y": 0.0, "spine.pitch": 40, "footL.ik": 1.0,
                        "footR.ik": 1.0, "footR.y": 0.1, "armL.pitch": -20, "armR.pitch": -20}, "out"),
                (0.85, {"hips.z": -0.08, "spine.pitch": 8, "footR.y": 0.0}),
                (1.0, rest())]
        desc = "Get up from lying face down: push up on both arms, bring a knee under and stand."
    return clip("Getup_Face_Up" if face_up else "Getup_Face_Down", 2.4, keys, tags=("reaction", "getup"), desc=desc)


def lying(face_up):
    base = LYING_UP if face_up else LYING_DOWN
    return clip("Lying_Face_Up_Loop" if face_up else "Lying_Face_Down_Loop", 4.0, [(0.0, base), (1.0, base)], loop=True,
                tags=("reaction", "down"), desc="Lie still on the ground, breathing (loops; pairs with knockdowns).",
                extra=M.breathing(1.5, 2))


def knockback(direction):
    px, py = DIRS[direction]
    d = 0.9
    side = -px
    back = py
    lean = {"chest.pitch": -14 * back, "spine.pitch": -8 * back, "chest.roll": -12 * side, "spine.roll": -6 * side,
            "head.pitch": -20 * back, "head.roll": -16 * side, "armL.out": 45, "armR.out": 45, "armL.pitch": -30 * back,
            "armR.pitch": -30 * back, "armL.elbow": -30, "armR.elbow": -30, **open_hand("L"), **open_hand("R"),
            "face.eyeWide_L": 0.6, "face.eyeWide_R": 0.6}
    lead = "R" if (back > 0 or side > 0) else "L"
    trail = "L" if lead == "R" else "R"
    steps = M.merge(M.step(lead, 0.1, 0.3, dx=px * d / 3, dy=py * d / 3, lift=0.06),
                    M.step(trail, 0.28, 0.5, dx=px * 2 * d / 3, dy=py * 2 * d / 3, lift=0.06),
                    M.step(lead, 0.48, 0.7, dx=px * 2 * d / 3, dy=py * 2 * d / 3, lift=0.04,
                           base=(px * d / 3, py * d / 3)),
                    M.step(trail, 0.66, 0.84, dx=px * d / 3, dy=py * d / 3, lift=0.03,
                           base=(px * 2 * d / 3, py * 2 * d / 3)))
    keys = M.merge([(0.0, {}), (0.08, lean, "snap"),
                    (0.3, {"hips.x": px * d * 0.4, "hips.y": py * d * 0.4, "hips.z": -0.08}),
                    (0.6, {"hips.x": px * d * 0.85, "hips.y": py * d * 0.85, "hips.z": -0.1,
                           **{n: v * 0.5 for n, v in lean.items() if not n.startswith("face")}}),
                    (1.0, rest(**{"hips.x": px * d, "hips.y": py * d}))], steps)
    return clip(f"Knockback_{direction}", 1.6, keys, tags=TAGS + ("knockback",),
                desc=f"Shoved hard from the {direction.lower()}: stumble {d} m and regain balance.",
                root=(px * d, py * d, 0))


def stagger(direction):
    px, py = DIRS[direction]
    side, back = -px, py
    keys = [(0.0, {}),
            (0.12, {"chest.pitch": -8 * back, "chest.roll": -8 * side, "head.pitch": -10 * back, "head.roll": -8 * side,
                    "hips.x": px * 0.06, "hips.y": py * 0.06, "armL.out": 30, "armR.out": 30, "footR.heel": 10,
                    "face.eyeSquint_L": 0.5, "face.eyeSquint_R": 0.5}, "snap"),
            (0.45, {"chest.pitch": 6 * back, "chest.roll": 6 * side, "head.pitch": 8, "hips.x": -px * 0.02,
                    "hips.y": -py * 0.02, "hips.z": -0.06, "armL.out": 18, "armR.out": 18, "footR.heel": 0}),
            (1.0, rest())]
    return clip(f"Stagger_{direction}", 1.2, keys, tags=TAGS + ("stagger",),
                desc=f"Off balance from the {direction.lower()}: sway, catch it with the hips and recover in place.",
                extra=settle("chest.roll", 4 * side, 0.15))


def bump(t):
    s = 1 if t == "L" else -1
    return clip(f"Bump_Shoulder_{t}", 0.9, [
        (0.0, {}),
        (0.12, {"shoulder" + t + ".fwd": -12, "chest.yaw": 22 * s, "spine.yaw": 8 * s, "head.yaw": 25 * s,
                "head.roll": -6 * s, "hips.x": -0.04 * s, "arm" + t + ".pitch": 18, "arm" + t + ".out": 20,
                "face.browDown_L": 0.4, "face.browDown_R": 0.4}, "snap"),
        (0.5, {"chest.yaw": 6 * s, "spine.yaw": 2 * s, "head.yaw": 30 * s, "shoulder" + t + ".fwd": 0, "hips.x": 0}),
        (1.0, rest()),
    ], tags=("reaction", "collision", "crowd"), desc=f"Clip someone with the {'left' if t == 'L' else 'right'} shoulder "
                                                   "while passing in a crowd and look back.")


def wall(front):
    s = 1 if front else -1
    if front:
        keys = [(0.0, {"spine.pitch": 8, "armL.pitch": -20, "armR.pitch": 20}),
                (0.08, {"chest.pitch": -18, "head.pitch": -28, "neck.pitch": -10, "hips.y": 0.05, "armL.pitch": -70,
                        "armR.pitch": -65, "armL.out": 20, "armR.out": 20, "armL.elbow": -30, "armR.elbow": -35,
                        **open_hand("L"), **open_hand("R"), "face.eyeSquint_L": 1.0, "face.eyeSquint_R": 1.0,
                        "face.mouthStretch_L": 0.7, "face.mouthStretch_R": 0.7}, "snap"),
                (0.3, {"hips.y": 0.18, "hips.z": -0.08, "chest.pitch": 10, "head.pitch": 14, "armL.pitch": -40,
                       "armR.pitch": -20, "armR.elbow": -110}),
                (0.55, {"armR.pitch": -60, "armR.out": 5, "armR.elbow": -130, **{"handR.ik": 0.0},
                        "head.pitch": 18}),
                (1.0, rest(**{"hips.y": 0.2, "footL.y": 0.2, "footR.y": 0.2}))]
        keys = M.merge(keys, M.step("L", 0.12, 0.34, dy=0.2, lift=0.04), M.step("R", 0.3, 0.5, dy=0.2, lift=0.03))
        return clip("Wall_Impact_Front", 1.5, keys, tags=("reaction", "collision"), root=(0, 0.2, 0),
                    desc="Run face-first into a wall: recoil, bounce back two steps, rub the forehead.",
                    extra=settle("head.pitch", -8, 0.1))
    keys = [(0.0, {}),
            (0.1, {"chest.pitch": 14, "head.pitch": 24, "hips.y": -0.04, "armL.out": 40, "armR.out": 40,
                   "armL.pitch": 20, "armR.pitch": 20, "face.eyeSquint_L": 1.0, "face.eyeSquint_R": 1.0}, "snap"),
            (0.4, {"chest.pitch": 4, "head.pitch": 6, "hips.z": -0.1, "hips.y": -0.08}),
            (1.0, rest(**{"hips.y": -0.08, "footL.y": -0.08, "footR.y": -0.08}))]
    keys = M.merge(keys, M.step("R", 0.14, 0.36, dy=-0.08, lift=0.03), M.step("L", 0.3, 0.5, dy=-0.08, lift=0.03))
    return clip("Wall_Slam_Back", 1.2, keys, tags=("reaction", "collision"), root=(0, -0.08, 0),
                desc="Slammed back-first into a wall: head and arms whip, push off the wall.",
                extra=settle("head.pitch", 8, 0.1))


def trip():
    keys = M.merge([
        (0.0, {}),
        (0.12, {"footR.ik": 1.0, "chest.pitch": 18, "spine.pitch": 14, "head.pitch": -14, "hips.y": -0.08,
                "armL.pitch": -50, "armR.pitch": -55, "armL.out": 40, "armR.out": 40, **open_hand("L"),
                **open_hand("R"), "face.eyeWide_L": 0.9, "face.eyeWide_R": 0.9}, "snap"),
        (0.3, {"chest.pitch": 22, "hips.y": -0.3, "hips.z": -0.12, "armL.pitch": -80, "armR.pitch": 20}),
        (0.55, {"chest.pitch": 6, "spine.pitch": 6, "hips.y": -0.62, "hips.z": -0.04, "armL.pitch": -30,
                "armR.pitch": 10, "armL.out": 25, "armR.out": 25, "head.pitch": 2}),
        (1.0, rest(**{"hips.y": -0.75, "footL.y": -0.75, "footR.y": -0.75}))],
        M.step("L", 0.14, 0.32, dy=-0.4, lift=0.05),
        M.step("R", 0.3, 0.5, dy=-0.75, lift=0.07),
        M.step("L", 0.5, 0.7, dy=-0.35, lift=0.05, base=(0, -0.4)))
    return clip("Trip_Stumble", 1.6, keys, tags=("reaction", "collision", "trip"), root=(0, -0.75, 0),
                desc="Catch a toe on an obstacle, lurch forward with windmilling arms and recover in three steps.")


def slip():
    end = dict(LYING_UP)
    end["hips.y"] = 0.2
    keys = [(0.0, {}),
            (0.1, {"footL.ik": 0.0, "legL.thigh": -50, "legL.knee": 10, "legL.foot": 20, "hips.y": 0.06,
                   "chest.pitch": -16, "head.pitch": -10, "armL.out": 60, "armR.out": 60, "armL.pitch": -40,
                   "armR.pitch": -40, **open_hand("L"), **open_hand("R"), "face.eyeWide_L": 1.0, "face.eyeWide_R": 1.0},
             "snap"),
            (0.3, {"footR.ik": 0.0, "legR.thigh": -60, "legR.knee": 30, "hips.z": -0.45, "hips.pitch": -40,
                   "hips.y": 0.15, "legL.thigh": -80}),
            (0.45, {**end, "hips.z": -0.8}, "in"),
            (0.55, {"hips.z": -0.86, "head.pitch": -14}),
            (1.0, end)]
    return clip("Slip_Fall_Back", 1.6, keys, tags=("reaction", "slip", "knockdown"), root=(0, 0.2, 0),
                desc="Feet go out on a slippery floor: fall on the back (ends lying face up; follow with Getup_Face_Up).",
                extra=settle("head.pitch", 10, 0.52))


def flinch():
    return clip("Flinch_Duck", 0.9, [
        (0.0, {}),
        (0.1, {"hips.z": -0.18, "spine.pitch": 22, "chest.pitch": 10, "head.pitch": 18, "shoulderL.shrug": 14,
               "shoulderR.shrug": 14, "armL.pitch": -80, "armR.pitch": -80, "armL.out": 30, "armR.out": 30,
               "armL.elbow": -130, "armR.elbow": -130, **fist("L"), **fist("R"), "face.eyeBlink_L": 1.0,
               "face.eyeBlink_R": 1.0, "face.mouthStretch_L": 0.6, "face.mouthStretch_R": 0.6}, "snap"),
        (0.5, {"hips.z": -0.12, "face.eyeBlink_L": 0.0, "face.eyeBlink_R": 0.0}),
        (1.0, rest()),
    ], tags=("reaction", "flinch"), desc="Duck and cover the head from something flying past.")


def explosion(direction):
    px, py = DIRS[direction]
    face_up = py > 0 or px != 0
    end = dict(LYING_UP if face_up else LYING_DOWN)
    d = 2.2
    end["hips.x"], end["hips.y"] = px * d, py * d
    back, side = py, -px
    air = {**lift_feet(0.0), "hips.z": 0.35, "hips.x": px * d * 0.5, "hips.y": py * d * 0.5,
           "hips.pitch": -55 * back, "hips.roll": 50 * side, "legL.thigh": -40, "legR.thigh": -20, "legL.knee": 70,
           "legR.knee": 40, "armL.pitch": -60 * back, "armR.pitch": -50 * back, "armL.out": 70, "armR.out": 70,
           "head.pitch": 20 * back, "face.eyeSquint_L": 1.0, "face.eyeSquint_R": 1.0, "face.mouthStretch_L": 0.9,
           "face.mouthStretch_R": 0.9}
    keys = [(0.0, {}), (0.06, {"hips.z": -0.06, "chest.pitch": -10 * back, "chest.roll": -10 * side}, "snap"),
            (0.3, air, "out"), (0.5, {**end, "hips.z": -0.6}, "in"), (0.58, {**end, "hips.z": -0.84}),
            (0.66, {**end, "hips.z": -0.78}), (0.74, end, "in"), (1.0, end)]
    return clip(f"Explosion_Knockback_{direction}", 2.2, keys, tags=TAGS + ("explosion", "knockdown"),
                root=(px * d, py * d, 0),
                desc=f"Blast from the {direction.lower()}: thrown {d} m through the air, land, bounce and lie still.")


def electrocuted():
    base = {"hips.z": -0.08, "spine.pitch": -6, "chest.pitch": -8, "head.pitch": -16, "armL.out": 55, "armR.out": 55,
            "armL.elbow": -50, "armR.elbow": -60, "armL.pitch": -20, "armR.pitch": -25, "armL.curl": 70,
            "armR.curl": 65, "face.eyeWide_L": 1.0, "face.eyeWide_R": 1.0, "face.mouthStretch_L": 1.0,
            "face.mouthStretch_R": 1.0, "footL.heel": 20, "footR.heel": 20}
    return clip("Electrocuted_Loop", 1.2, [(0.0, base), (1.0, base)], loop=True, tags=("reaction", "electric"),
                desc="Rigid, shaking body under an electric shock (loops).",
                extra=shake(["chest.roll", "head.roll", "armL.elbow", "armR.elbow", "hips.x", "spine.pitch",
                             "armL.pitch", "armR.out"], 5.0, 14.0))


def stunned():
    base = {"hips.z": -0.05, "spine.pitch": 6, "head.pitch": 12, "armL.pitch": 8, "armR.pitch": 8, "armL.out": 14,
            "armR.out": 14, "armL.curl": 8, "armR.curl": 8, "face.eyeSquint_L": 0.4, "face.eyeSquint_R": 0.2}

    def f(u, v):
        a = 2 * math.pi * u
        v["hips.roll"] += 4 * math.sin(a)
        v["hips.pitch"] += 3 * math.cos(a)
        v["chest.roll"] += 5 * math.sin(a + 0.6)
        v["head.roll"] += 9 * math.sin(a + 1.2)
        v["head.yaw"] += 12 * math.cos(a + 1.0)
        v["hips.x"] += 0.03 * math.sin(a)
    return clip("Stunned_Dizzy_Loop", 3.0, [(0.0, base), (1.0, base)], loop=True, tags=("reaction", "stun"),
                desc="Dazed: the body circles on the hips, head lolling (loops).", extra=f)


def fire_panic():
    def f(u, v):
        for s, t, ph in ((1, "L", 0.0), (-1, "R", 0.5)):
            k = math.sin(2 * math.pi * (u * 3 + ph))
            v[f"hand{t}.ik"] = 1.0
            v[f"hand{t}.x"] = 0.12 * s + 0.06 * k
            v[f"hand{t}.y"] = -0.2
            v[f"hand{t}.z"] = 1.15 + 0.2 * k
        v["chest.yaw"] += 15 * math.sin(2 * math.pi * u * 2)
        v["head.yaw"] += 25 * math.sin(2 * math.pi * u * 2 + 0.8)
    base = {"spine.pitch": 14, "hips.z": -0.08, "face.eyeWide_L": 1.0, "face.eyeWide_R": 1.0,
            "face.mouthStretch_L": 0.8, "face.mouthStretch_R": 0.8, **open_hand("L"), **open_hand("R")}
    return clip("On_Fire_Panic_Loop", 2.0, [(0.0, base), (1.0, base)], loop=True, tags=("reaction", "fire"),
                desc="Patting out flames on the body in a panic (loops).", extra=f, delay=False)


def car_hit():
    end = dict(LYING_UP)
    end["hips.x"] = -2.6
    end["hips.y"] = 0.4
    keys = [(0.0, {}),
            (0.05, {**lift_feet(0.0), "legL.thigh": -40, "legL.knee": 50, "legR.thigh": -10, "legR.knee": 20,
                    "hips.roll": -30, "chest.roll": 20, "head.roll": 30, "hips.x": -0.2, "hips.z": 0.0,
                    "armL.out": 80, "armR.out": 30, "face.eyeSquint_L": 1.0, "face.eyeSquint_R": 1.0}, "snap"),
            (0.25, {"hips.z": 0.25, "hips.x": -1.2, "hips.roll": -80, "hips.pitch": -30, "chest.roll": -10,
                    "head.roll": 20, "legL.thigh": -70, "legR.thigh": -30, "armL.pitch": -80, "armR.pitch": 40}),
            (0.45, {**end, "hips.x": -2.2, "hips.z": -0.55, "hips.roll": -40}, "in"),
            (0.55, {**end, "hips.x": -2.45, "hips.z": -0.82}),
            (0.7, {**end, "hips.z": -0.76, "hips.x": -2.55}),
            (0.8, end, "in"), (1.0, end)]
    return clip("Vehicle_Hit_Side", 2.4, keys, tags=TAGS + ("vehicle", "collision", "knockdown"), root=(-2.6, 0.4, 0),
                desc="Struck by a vehicle from the left: legs swept, thrown 2.6 m to the right, land on the back.")


def recover():
    return clip("Catch_Breath_Recover", 2.6, [
        (0.0, {"spine.pitch": 30, "chest.pitch": 10, "hips.z": -0.12, "head.pitch": -6,
               **{"handL.ik": 1.0, "handL.x": 0.16, "handL.y": -0.28, "handL.z": 0.55, "handR.ik": 1.0,
                  "handR.x": -0.16, "handR.y": -0.28, "handR.z": 0.55}, "face.mouthStretch_L": 0.4,
               "face.mouthStretch_R": 0.4, "jaw": 8}),
        (0.6, {"spine.pitch": 24, "jaw": 4}),
        (0.8, {"handL.ik": 0.0, "handR.ik": 0.0, "spine.pitch": 8, "jaw": 0}),
        (1.0, rest()),
    ], tags=("reaction", "recover"), desc="Hands on knees, catch your breath and straighten up.",
        extra=M.breathing(3.0, 6))


def clips():
    out = []
    for region in ("Head", "Chest", "Gut", "Legs"):
        for d in ("Front", "Back", "Left", "Right"):
            for s in ("Light", "Medium", "Heavy"):
                out.append(hit(d, region, s))
    out += [knockdown(True), knockdown(False), getup(True), getup(False), lying(True), lying(False)]
    out += [knockback(d) for d in DIRS] + [stagger(d) for d in DIRS]
    out += [bump("L"), bump("R"), wall(True), wall(False), trip(), slip(), flinch()]
    out += [explosion(d) for d in DIRS]
    out += [electrocuted(), stunned(), fire_panic(), car_hit(), recover()]
    return out


PACK = {
    "id": "anim_reactions",
    "name": "Hit Reactions and Collisions",
    "category": "Animation",
    "description": "48 directional hit reactions (head, chest, gut and legs from four directions at three strengths, "
                   "with recovery steps on heavy hits), knockbacks, staggers, knockdowns with get-ups, crowd shoulder "
                   "bumps, wall impacts, trips, slips, explosions, vehicle hits, electrocution, stuns and fire panic.",
    "tags": ["hit", "reaction", "impact", "collision", "knockdown", "getup", "stagger", "explosion"],
}
