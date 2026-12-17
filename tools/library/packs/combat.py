# SPDX-License-Identifier: Apache-2.0
"""VICTUS Library pack: Combat (ADR-0279).

Unarmed strikes and kicks from a guard stance, blocks, dodges and rolls, one-handed sword,
sword and shield, bow, rifle and pistol actions, throws and deaths. Strikes have a wind-up,
a fast "snap" contact frame at a consistent fraction of the clip (listed in each description)
and a recovery back to the guard pose, so they chain in a controller.
"""
from __future__ import annotations

import math

import gait as G
import motion as M
from packs.common import clip, fist, grip, hand_at, lift_feet, mirrored, open_hand, rest, settle, shake

TAGS = ("combat",)

GUARD = {"hips.z": -0.08, "hips.yaw": -18, "chest.yaw": 10, "spine.pitch": 6, "head.yaw": 8, "head.pitch": 6,
         "footL.y": -0.16, "footR.y": 0.14, "footL.x": 0.02, "footR.x": -0.04, "footR.yaw": -25, "footL.yaw": -8,
         "footR.heel": 10,
         **hand_at("L", 0.12, -0.32, 1.45), **hand_at("R", -0.06, -0.2, 1.42), **fist("L"), **fist("R"),
         "armL.twist": -30, "armR.twist": -30}


def guard_clip():
    return clip("Guard_Idle", 2.0, [(0.0, GUARD), (1.0, GUARD)], loop=True, base=None, tags=TAGS + ("unarmed",),
                desc="Boxing guard, light bounce on the balls of the feet (loops).",
                extra=M.combine(M.breathing(1.3, 2), lambda u, v: v.__setitem__("hips.z", v["hips.z"] + 0.012 *
                                                                                 math.sin(4 * math.pi * u))))


def strike(name, seconds, contact, wind, hit, desc, steps=None, tags=()):
    keys = [(0.0, GUARD), (contact * 0.55, {**GUARD, **wind}), (contact, {**GUARD, **hit}, "snap"),
            (contact + 0.12, {**GUARD, **{k: v * 0.6 + GUARD.get(k, 0) * 0.4 for k, v in hit.items()
                                          if isinstance(v, (int, float))}}),
            (1.0, rest(**GUARD))]
    if steps:
        keys = M.merge(keys, steps)
    return clip(name, seconds, keys, tags=TAGS + tags, desc=desc + f" Contact at {contact:.0%}.")


def punches():
    out = [
        strike("Punch_Jab", 0.6, 0.3, {"chest.yaw": 14},
               {**hand_at("L", 0.06, -0.72, 1.48), "chest.yaw": -4, "hips.yaw": -24, "shoulderL.fwd": 10,
                "armL.twist": -80, "head.pitch": 8}, "Fast lead-hand jab.", tags=("unarmed", "punch")),
        strike("Punch_Cross", 0.75, 0.36, {"chest.yaw": 20, "hips.yaw": -24},
               {**hand_at("R", -0.02, -0.78, 1.46), "chest.yaw": -28, "hips.yaw": 6, "shoulderR.fwd": 14,
                "armR.twist": -80, "footR.heel": 30, "footR.yaw": 0, "hips.y": -0.05}, "Rear straight cross, "
               "hips and rear heel turn into it.", tags=("unarmed", "punch")),
        strike("Punch_Hook_L", 0.8, 0.38, {"chest.yaw": 24, "hips.yaw": -10},
               {**hand_at("L", -0.1, -0.5, 1.5), "armL.out": 80, "chest.yaw": -30, "hips.yaw": -34,
                "footL.heel": 18, "armL.twist": 0}, "Lead hook swinging across.", tags=("unarmed", "punch")),
        strike("Punch_Hook_R", 0.85, 0.4, {"chest.yaw": 26, "hips.yaw": -20},
               {**hand_at("R", 0.08, -0.52, 1.5), "chest.yaw": -38, "hips.yaw": 10, "footR.heel": 28, "footR.yaw": 0},
               "Rear hook.", tags=("unarmed", "punch")),
        strike("Punch_Uppercut", 0.9, 0.42, {"hips.z": -0.2, "spine.pitch": 14, "chest.yaw": 18,
                                              **hand_at("R", -0.12, -0.3, 1.05)},
               {**hand_at("R", -0.02, -0.5, 1.62), "hips.z": -0.04, "spine.pitch": -6, "chest.yaw": -18,
                "head.pitch": -4, "footR.heel": 25}, "Rising rear uppercut from a dip.", tags=("unarmed", "punch")),
        strike("Punch_Body_Hook", 0.85, 0.4, {"hips.z": -0.2, "chest.yaw": 22, "spine.roll": 8},
               {**hand_at("L", -0.06, -0.48, 1.08), "hips.z": -0.2, "chest.yaw": -26, "spine.roll": 10,
                "hips.yaw": -30}, "Dipping lead hook to the ribs.", tags=("unarmed", "punch")),
        strike("Elbow_Strike", 0.8, 0.38, {"chest.yaw": 28},
               {**hand_at("R", 0.06, -0.12, 1.5), "armR.out": 90, "chest.yaw": -40, "hips.yaw": 10, "footR.heel": 25},
               "Close-range horizontal rear elbow.", tags=("unarmed",)),
        strike("Knee_Strike", 0.9, 0.42, {**hand_at("L", 0.16, -0.5, 1.55), **hand_at("R", -0.16, -0.5, 1.55),
                                          **grip("L"), **grip("R")},
               {**hand_at("L", 0.14, -0.42, 1.2), **hand_at("R", -0.14, -0.42, 1.2), "footR.ik": 0.0,
                "legR.thigh": -95, "legR.knee": 120, "legR.foot": 30, "hips.y": 0.05, "spine.pitch": -8,
                "hips.pitch": -8}, "Clinch and drive the rear knee up.", tags=("unarmed",)),
    ]
    return out


def kicks():

    return [
        strike("Kick_Front", 0.9, 0.4, {"footR.ik": 0.0, "legR.thigh": -85, "legR.knee": 110, "hips.y": 0.04},
               {"footR.ik": 0.0, "legR.thigh": -90, "legR.knee": 5, "legR.foot": 30, "spine.pitch": -14,
                "hips.pitch": -8, "footL.heel": 10}, "Front push kick with the rear leg.", tags=("unarmed", "kick")),
        strike("Kick_Side", 1.0, 0.44, {"footR.ik": 0.0, "legR.thigh": -80, "legR.knee": 120, "legR.spread": 30,
                                        "hips.yaw": -60, "chest.yaw": 40},
               {"footR.ik": 0.0, "legR.thigh": -30, "legR.spread": 80, "legR.knee": 5, "hips.yaw": -80,
                "hips.roll": 28, "chest.roll": -14, "chest.yaw": 50, "head.yaw": 50, "footL.yaw": -70},
               "Chambered side kick, hips turned over.", tags=("unarmed", "kick")),
        strike("Kick_Roundhouse", 1.1, 0.46, {"hips.yaw": -40, "footR.ik": 0.0, "legR.thigh": -60, "legR.knee": 100,
                                              "legR.spread": 40},
               {"footR.ik": 0.0, "legR.thigh": -50, "legR.spread": 75, "legR.knee": 15, "legR.turn": -40,
                "hips.yaw": -100, "hips.roll": 22, "chest.yaw": 70, "head.yaw": 80, "footL.yaw": -100,
                "footL.heel": 20, **hand_at("R", -0.3, 0.1, 1.1, w=0.0), "armR.pitch": 40, "armR.out": 40},
               "Roundhouse kick turning over on the lead foot.", tags=("unarmed", "kick")),
        strike("Kick_Low", 0.8, 0.38, {"hips.yaw": -30},
               {"footR.ik": 0.0, "legR.thigh": -30, "legR.spread": 40, "legR.knee": 10, "legR.turn": -30,
                "hips.yaw": -70, "chest.yaw": 40, "footL.yaw": -60}, "Low kick to the thigh.",
               tags=("unarmed", "kick")),
        strike("Stomp", 0.9, 0.5, {"footR.ik": 0.0, "legR.thigh": -70, "legR.knee": 90, "spine.pitch": 14,
                                   "head.pitch": 25},
               {"footR.ik": 1.0, "footR.y": -0.3, "hips.z": -0.14, "spine.pitch": 20, "head.pitch": 30},
               "Stomp on something on the ground in front.", tags=("unarmed", "kick")),
    ]


def blocks():
    high = {**GUARD, **hand_at("L", 0.12, -0.3, 1.66), **hand_at("R", -0.08, -0.3, 1.66), "head.pitch": 14,
            "armL.twist": -60, "armR.twist": -60}
    return [
        clip("Block_High_Idle", 2.0, [(0.0, high), (1.0, high)], loop=True, tags=TAGS + ("block",),
             desc="Forearms up covering the head (loops).", extra=M.breathing(1.0, 2)),
        clip("Block_High_Hit", 0.7, [(0.0, high), (0.12, {**high, "hips.y": 0.06, "chest.pitch": -8, "head.pitch": 18,
                                                        "hips.z": -0.12}, "snap"), (1.0, high)],
             tags=TAGS + ("block", "hit"), desc="Absorb a strike on the high guard.",
             extra=settle("chest.pitch", -3, 0.14)),
        clip("Block_Low_Hit", 0.7, [(0.0, GUARD), (0.12, {**GUARD, **hand_at("L", 0.1, -0.36, 1.0),
                                                          **hand_at("R", -0.1, -0.34, 1.02), "hips.z": -0.16,
                                                          "spine.pitch": 14}, "snap"), (1.0, GUARD)],
             tags=TAGS + ("block", "hit"), desc="Drop the guard to block a body shot."),
        clip("Parry_L", 0.6, [(0.0, GUARD), (0.3, {**GUARD, **hand_at("L", -0.12, -0.5, 1.4), "chest.yaw": -6},
                                             "snap"), (1.0, GUARD)], tags=TAGS + ("block",),
             desc="Lead-hand parry sweeping a strike across."),
    ]


def dodges():
    out = []
    for name, (dx, dy) in (("Back", (0, 0.5)), ("Left", (0.55, 0)), ("Right", (-0.55, 0)), ("Forward", (0, -0.45))):
        side = -1 if dx > 0 else 1
        def mv(k, f):
            k = dict(k)
            for t in "LR":
                k[f"hand{t}.x"] = GUARD[f"hand{t}.x"] + dx * f
                k[f"hand{t}.y"] = GUARD[f"hand{t}.y"] + dy * f
            return k

        keys = M.merge(
            [(0.0, GUARD),
             (0.3, {**mv(GUARD, 0.8), "hips.x": dx * 0.8, "hips.y": dy * 0.8, "hips.z": -0.2, "spine.roll": 18 * side * (dx != 0),
                    "spine.pitch": -10 if dy > 0 else 16, "chest.roll": 10 * side * (dx != 0)}, "out"),
             (0.55, {**mv({}, 1.0), "hips.x": dx, "hips.y": dy, "hips.z": -0.12}),
             (1.0, {**mv(GUARD, 1.0), "hips.x": dx, "hips.y": dy, "footL.y": GUARD["footL.y"] + dy,
                    "footR.y": GUARD["footR.y"] + dy, "footL.x": GUARD["footL.x"] + dx,
                    "footR.x": GUARD["footR.x"] + dx})],
            M.step("R" if dx <= 0 and dy >= 0 else "L", 0.05, 0.3, dx=dx, dy=dy, lift=0.06,
                   base=(GUARD["footR.x"] if dx <= 0 and dy >= 0 else GUARD["footL.x"],
                         GUARD["footR.y"] if dx <= 0 and dy >= 0 else GUARD["footL.y"])),
            M.step("L" if dx <= 0 and dy >= 0 else "R", 0.25, 0.5, dx=dx, dy=dy, lift=0.05,
                   base=(GUARD["footL.x"] if dx <= 0 and dy >= 0 else GUARD["footR.x"],
                         GUARD["footL.y"] if dx <= 0 and dy >= 0 else GUARD["footR.y"])))
        out.append(clip(f"Dodge_{name}", 0.7, keys, tags=TAGS + ("dodge",), root=(dx, dy, 0),
                        desc=f"Quick sidestep {name.lower()} out of the guard ({math.hypot(dx, dy):.2f} m)."))
    return out


def roll(direction):
    dx, dy = {"Forward": (0, -1.6), "Back": (0, 1.4), "Left": (1.4, 0), "Right": (-1.4, 0)}[direction]
    tuck = {**lift_feet(0.0), "legL.thigh": -120, "legR.thigh": -115, "legL.knee": 145, "legR.knee": 140,
            "legL.foot": -20, "legR.foot": -20, "spine.pitch": 40, "chest.pitch": 25, "head.pitch": 30,
            "armL.pitch": -80, "armR.pitch": -80, "armL.elbow": -100, "armR.elbow": -100, **fist("L"), **fist("R")}
    sign = -1 if dy < 0 else 1
    axis = "hips.pitch" if dx == 0 else "hips.roll"
    spin = 360 * (1 if (dy < 0 or dx < 0) else -1) * (1 if dx == 0 else -1)
    keys = [(0.0, {}),
            (0.15, {"hips.z": -0.45, "spine.pitch": 30, "hips.x": dx * 0.1, "hips.y": dy * 0.1}),
            (0.3, {**tuck, "hips.z": -0.62, axis: spin * 0.25, "hips.x": dx * 0.3, "hips.y": dy * 0.3}),
            (0.5, {**tuck, "hips.z": -0.47, axis: spin * 0.5, "hips.x": dx * 0.55, "hips.y": dy * 0.55}, "linear"),
            (0.7, {**tuck, "hips.z": -0.62, axis: spin * 0.85, "hips.x": dx * 0.85, "hips.y": dy * 0.85}, "linear"),
            (0.82, {"footL.ik": 1.0, "footR.ik": 1.0, axis: spin, "hips.z": -0.4, "spine.pitch": 30,
                    "footL.x": dx, "footR.x": dx, "footL.y": dy, "footR.y": dy, "hips.x": dx, "hips.y": dy,
                    "legL.thigh": -4, "legR.thigh": -4, "legL.knee": 8, "legR.knee": 8}),
            (1.0, rest(**{axis: spin, "footL.x": dx, "footR.x": dx, "footL.y": dy, "footR.y": dy,
                          "hips.x": dx, "hips.y": dy}))]
    return clip(f"Roll_{direction}", 1.1, keys, tags=TAGS + ("dodge", "roll"), root=(dx, dy, 0), delay=False,
                desc=f"Combat roll {direction.lower()} ({math.hypot(dx, dy):.1f} m), back on the feet at the end.")


SWORD_IDLE = {"hips.z": -0.06, "hips.yaw": -12, "chest.yaw": 8, "spine.pitch": 4, "footL.y": -0.14, "footR.y": 0.14,
              "footR.yaw": -20, **hand_at("R", -0.18, -0.34, 1.12), **grip("R"), "armR.twist": -20,
              "armR.hand": 25, "armL.pitch": -10, "armL.out": 20, "armL.elbow": -50, **fist("L")}


def sword():
    S = SWORD_IDLE

    def s(name, seconds, contact, wind, hit_, desc):
        return clip(name, seconds, [(0.0, S), (contact * 0.6, {**S, **wind}), (contact, {**S, **hit_}, "snap"),
                                    (contact + 0.15, {**S, **{k: v * 0.5 + S.get(k, 0) * 0.5
                                                               for k, v in hit_.items()}}), (1.0, rest(**S))],
                    tags=TAGS + ("sword", "melee"), desc=desc + f" Contact at {contact:.0%}.")

    out = [
        clip("Sword_Idle", 2.0, [(0.0, S), (1.0, S)], loop=True, tags=TAGS + ("sword",),
             desc="One-handed sword ready stance (loops).", extra=M.breathing(1.0, 2)),
        s("Sword_Slash_Horizontal_L", 0.9, 0.42, {**hand_at("R", -0.5, -0.05, 1.3), "chest.yaw": 35, "hips.yaw": 10},
          {**hand_at("R", 0.35, -0.55, 1.2), "chest.yaw": -35, "hips.yaw": -30, "armR.hand": 0},
          "Flat slash from right to left."),
        s("Sword_Slash_Horizontal_R", 0.9, 0.42, {**hand_at("R", 0.25, -0.25, 1.35), "chest.yaw": -35,
                                                   "armR.twist": -90},
          {**hand_at("R", -0.6, -0.45, 1.2), "chest.yaw": 30, "hips.yaw": 10, "armR.twist": -90},
          "Backhand slash from left to right."),
        s("Sword_Slash_Diagonal", 0.95, 0.44, {**hand_at("R", -0.35, -0.05, 1.75), "chest.yaw": 30,
                                                "spine.pitch": -6},
          {**hand_at("R", 0.2, -0.5, 0.8), "chest.yaw": -25, "spine.pitch": 20, "hips.z": -0.14},
          "Downward diagonal cut from the right shoulder."),
        s("Sword_Overhead", 1.1, 0.5, {**hand_at("R", -0.12, 0.05, 1.9), "spine.pitch": -12, "head.pitch": -10,
                                        "armR.hand": 40},
          {**hand_at("R", -0.05, -0.7, 0.9), "spine.pitch": 26, "hips.z": -0.2, "hips.y": -0.08, "head.pitch": 14},
          "Two-beat overhead chop."),
        s("Sword_Thrust", 0.8, 0.4, {**hand_at("R", -0.22, -0.1, 1.15), "chest.yaw": 25, "hips.y": 0.05},
          {**hand_at("R", -0.08, -0.85, 1.25), "chest.yaw": -10, "hips.y": -0.12, "spine.pitch": 12,
           "armR.hand": -10}, "Lunging thrust."),
    ]
    combo = [(0.0, S)]
    seq = [({**hand_at("R", -0.5, -0.05, 1.3), "chest.yaw": 35}, {**hand_at("R", 0.35, -0.55, 1.2), "chest.yaw": -35}),
           ({**hand_at("R", 0.25, -0.25, 1.35), "chest.yaw": -35}, {**hand_at("R", -0.6, -0.45, 1.2), "chest.yaw": 30}),
           ({**hand_at("R", -0.12, 0.05, 1.9), "spine.pitch": -12},
            {**hand_at("R", -0.05, -0.7, 0.9), "spine.pitch": 26, "hips.z": -0.2})]
    for i, (w, h) in enumerate(seq):
        u = 0.08 + i * 0.28
        combo += [(u + 0.06, {**S, **w}), (u + 0.14, {**S, **h}, "snap")]
    combo.append((1.0, S))
    out.append(clip("Sword_Combo_3", 2.2, combo, tags=TAGS + ("sword", "melee", "combo"),
                    desc="Three-hit combo: forehand, backhand, overhead (contacts at 22%, 50%, 78%)."))
    shield = {**S, **hand_at("L", 0.1, -0.42, 1.25), "armL.twist": -70, **grip("L")}
    out += [
        clip("Shield_Block_Idle", 2.0, [(0.0, shield), (1.0, shield)], loop=True, tags=TAGS + ("shield", "block"),
             desc="Shield raised in front, sword ready (loops).", extra=M.breathing(1.0, 2)),
        clip("Shield_Block_Hit", 0.7, [(0.0, shield), (0.12, {**shield, "hips.y": 0.08, "hips.z": -0.14,
                                                            "chest.pitch": -8, **hand_at("L", 0.1, -0.32, 1.28)},
                                       "snap"), (1.0, shield)], tags=TAGS + ("shield", "block", "hit"),
             desc="Take a heavy blow on the shield and push back.", extra=settle("chest.pitch", -3, 0.14)),
        clip("Shield_Bash", 0.9, [(0.0, shield), (0.25, {**shield, "chest.yaw": 25, **hand_at("L", 0.2, -0.2, 1.25)}),
                                  (0.42, {**shield, "chest.yaw": -10, "hips.y": -0.15, **hand_at("L", 0.06, -0.72, 1.3)},
                                   "snap"), (1.0, shield)], tags=TAGS + ("shield", "melee"),
             desc="Drive the shield forward into an enemy."),
        clip("Sword_Sheathe", 1.2, [(0.0, S), (0.4, {**hand_at("R", 0.18, 0.02, 1.0), "chest.yaw": -15,
                                                     "head.pitch": 10, **hand_at("L", 0.16, 0.0, 0.98)}),
                                    (0.6, {**hand_at("R", 0.16, 0.06, 0.9)}), (0.7, open_hand("R")),
                                    (1.0, rest())], tags=TAGS + ("sword",), desc="Slide the sword into a left-hip "
                                                                                   "scabbard."),
        clip("Sword_Draw", 1.0, [(0.0, {}), (0.3, {**hand_at("R", 0.16, 0.06, 0.92), **grip("R"),
                                                   **hand_at("L", 0.16, 0.0, 0.98), "chest.yaw": -15}),
                                 (0.6, {**hand_at("R", -0.4, -0.3, 1.35), "chest.yaw": 10, **{"handL.ik": 0.0}}, "out"),
                                 (1.0, S)], tags=TAGS + ("sword",), desc="Draw a sword from the left hip into the "
                                                                          "ready stance."),
    ]
    return out


BOW = {"hips.yaw": -70, "chest.yaw": 70, "head.yaw": 70, "footL.y": -0.1, "footR.y": 0.12, "footR.yaw": -60,
       "footL.yaw": -30, **hand_at("L", 0.6, -0.15, 1.45), **grip("L"), "armL.twist": -80}


def bow():
    drawn = {**BOW, **hand_at("R", 0.0, 0.06, 1.55), "armR.out": 80, "armR.curl": 40, "armR.index": 0.6,
             "head.roll": -8, "chest.roll": -3}
    return [
        clip("Bow_Draw", 1.0, [(0.0, {**BOW, **hand_at("R", 0.5, -0.12, 1.45), **grip("R", 0.5)}),
                               (0.8, drawn, "in"), (1.0, drawn)], tags=TAGS + ("bow", "ranged"),
             desc="Nock and draw a bow to the cheek."),
        clip("Bow_Aim_Loop", 2.0, [(0.0, drawn), (1.0, drawn)], loop=True, tags=TAGS + ("bow", "ranged"),
             desc="Hold full draw (loops, slight strain tremor).",
             extra=shake(["handR.y", "chest.roll"], 0.003, 7.0)),
        clip("Bow_Release", 0.8, [(0.0, drawn), (0.06, {**drawn, **hand_at("R", -0.08, 0.16, 1.58),
                                                        **open_hand("R")}, "snap"),
                                  (0.5, {**BOW, "handR.ik": 0.0}), (1.0, BOW)], tags=TAGS + ("bow", "ranged"),
             desc="Loose the arrow; the string hand flies back."),
    ]


RIFLE = {"hips.yaw": -30, "chest.yaw": 26, "head.yaw": 24, "spine.pitch": 6, "head.pitch": 6, "hips.z": -0.05,
         "footL.y": -0.16, "footR.y": 0.12, "footR.yaw": -30,
         **hand_at("R", -0.14, -0.12, 1.42), **hand_at("L", 0.04, -0.48, 1.36), **grip("R", 0.85), **grip("L", 0.75),
         "armR.index": 0.3, "armR.twist": -40, "armL.twist": -60, "armR.out": 60}


def rifle():
    low = {**RIFLE, **hand_at("R", -0.18, -0.16, 1.15), **hand_at("L", 0.06, -0.4, 1.0), "head.yaw": 20,
           "head.pitch": 2}
    return [
        clip("Rifle_Aim_Idle", 2.0, [(0.0, RIFLE), (1.0, RIFLE)], loop=True, tags=TAGS + ("rifle", "ranged"),
             desc="Rifle shouldered and aimed (loops).", extra=M.breathing(0.6, 2)),
        clip("Rifle_Low_Ready", 2.0, [(0.0, low), (1.0, low)], loop=True, tags=TAGS + ("rifle",),
             desc="Rifle at the low ready (loops).", extra=M.breathing(1.0, 2)),
        clip("Rifle_Fire", 0.3, [(0.0, RIFLE), (0.1, {**RIFLE, **hand_at("R", -0.14, -0.06, 1.45),
                                                       **hand_at("L", 0.04, -0.43, 1.39), "chest.pitch": -3,
                                                       "head.pitch": 3}, "snap"), (1.0, RIFLE)],
             tags=TAGS + ("rifle", "ranged"), desc="Single shot recoil."),
        clip("Rifle_Reload", 2.4, [(0.0, RIFLE), (0.15, low),
                                   (0.3, {**low, **hand_at("L", 0.0, -0.3, 1.0), "head.pitch": 18}),
                                   (0.45, {**low, **hand_at("L", 0.14, -0.08, 1.0)}),
                                   (0.6, {**low, **hand_at("L", 0.0, -0.3, 1.0)}),
                                   (0.68, {**low, **hand_at("L", 0.0, -0.32, 1.06)}, "snap"),
                                   (0.8, {**low, **hand_at("L", -0.08, -0.2, 1.18), "head.pitch": 10}),
                                   (1.0, RIFLE)], tags=TAGS + ("rifle",),
             desc="Drop the magazine, fetch a new one from the belt, seat it and rack the charging handle."),
        clip("Rifle_Walk_Aim", 1.0, [(0.0, RIFLE), (1.0, RIFLE)], loop=True, tags=TAGS + ("rifle", "locomotion"),
             desc="Walk forward while aiming (in place, loops).",
             extra=G.layer(G.styled(G.WALK, arms=False, stride=0.5, bob=0.012, hips_yaw=2, chest_yaw=0,
                                    head_pitch=0))),
    ]


PISTOL = {"spine.pitch": 4, "head.pitch": 4, **hand_at("R", -0.06, -0.55, 1.4), **hand_at("L", 0.0, -0.52, 1.38),
          **grip("R", 0.85), **grip("L", 0.7), "armR.index": 0.3, "armR.twist": -40, "armL.twist": -60,
          "footR.y": 0.08, "footL.y": -0.06}


def pistol():
    return [
        clip("Pistol_Aim_Idle", 2.0, [(0.0, PISTOL), (1.0, PISTOL)], loop=True, tags=TAGS + ("pistol", "ranged"),
             desc="Two-handed pistol aim (loops).", extra=M.breathing(0.6, 2)),
        clip("Pistol_Fire", 0.3, [(0.0, PISTOL), (0.1, {**PISTOL, **hand_at("R", -0.06, -0.5, 1.47),
                                                         **hand_at("L", 0.0, -0.47, 1.45), "armR.hand": -20},
                                                 "snap"), (1.0, PISTOL)], tags=TAGS + ("pistol", "ranged"),
             desc="Pistol shot, muzzle flip."),
        clip("Pistol_Reload", 1.8, [(0.0, PISTOL), (0.2, {**PISTOL, **hand_at("R", -0.08, -0.35, 1.25),
                                                          **hand_at("L", 0.12, 0.0, 1.0), "head.pitch": 16}),
                                    (0.5, {**PISTOL, **hand_at("R", -0.08, -0.35, 1.25),
                                           **hand_at("L", -0.04, -0.33, 1.18)}),
                                    (0.6, {**PISTOL, **hand_at("R", -0.08, -0.35, 1.25),
                                           **hand_at("L", -0.04, -0.33, 1.24)}, "snap"),
                                    (1.0, PISTOL)], tags=TAGS + ("pistol",),
             desc="Swap the magazine and bring the pistol back up."),
    ]


def grenade():
    return clip("Grenade_Throw", 1.4, [
        (0.0, {}),
        (0.2, {**hand_at("L", 0.1, -0.3, 1.3), **hand_at("R", -0.08, -0.3, 1.3), "head.pitch": 14}),
        (0.3, {**hand_at("L", 0.25, -0.3, 1.35)}),
        (0.45, {"handR.ik": 0.0, "handL.ik": 0.0, "chest.yaw": -45, "armR.pitch": 40, "armR.out": 80,
                "armR.elbow": -100, "armL.pitch": -60, "armL.out": 30, "head.yaw": 30, "spine.pitch": -8}),
        (0.6, {"chest.yaw": 25, "spine.pitch": 16, "armR.pitch": -80, "armR.out": 40, "armR.elbow": -15,
               "armL.pitch": 20, "head.yaw": 0}, "snap"),
        (0.64, open_hand("R")),
        (1.0, rest()),
    ], tags=TAGS + ("throw",), desc="Pull the pin with the left hand and throw a grenade overarm.")


def deaths():
    from packs.reactions import LYING_DOWN, LYING_UP
    out = []
    specs = [("Front", LYING_UP, (0, 0.95), "Shot from the front: crumple backward onto the back."),
             ("Back", LYING_DOWN, (0, -0.95), "Shot from behind: pitch forward face down."),
             ("Left", LYING_UP, (-0.9, 0.2), "Hit from the left: spin and fall to the right."),
             ("Right", LYING_UP, (0.9, 0.2), "Hit from the right: spin and fall to the left.")]
    for name, end, (dx, dy), desc in specs:
        e = dict(end)
        e["hips.x"], e["hips.y"] = dx, dy
        spin = {"Left": -60, "Right": 60}.get(name, 0)
        keys = [(0.0, {}),
                (0.1, {"chest.pitch": -14 * (1 if dy > 0 else -1), "head.pitch": -20 * (1 if dy > 0 else -1),
                       "hips.yaw": spin * 0.4, "chest.yaw": spin * 0.5, **open_hand("L"), **open_hand("R"),
                       "face.eyeWide_L": 0.8, "face.eyeWide_R": 0.8}, "snap"),
                (0.35, {"hips.z": -0.35, "hips.x": dx * 0.3, "hips.y": dy * 0.3, "hips.yaw": spin,
                        "spine.pitch": 18, "head.pitch": 20, "armL.out": 30, "armR.out": 40, "armL.pitch": 10,
                        "armR.pitch": -20, "face.eyeWide_L": 0.0, "face.eyeWide_R": 0.0, "face.eyeBlink_L": 0.6,
                        "face.eyeBlink_R": 0.6}),
                (0.55, {**e, "hips.z": -0.78, "hips.yaw": spin}, "in"),
                (0.62, {"hips.z": -0.84, "head.pitch": -14}),
                (1.0, {**e, "hips.yaw": spin, "face.eyeBlink_L": 0.7, "face.eyeBlink_R": 0.7, "jaw": 6})]
        out.append(clip(f"Death_{name}", 2.0, keys, tags=TAGS + ("death",), root=(dx, dy, 0), desc=desc,
                        extra=settle("head.pitch", 8, 0.6)))
    e = dict(LYING_DOWN)
    e["hips.y"] = -0.4
    e["legL.knee"] = e.get("legL.knee", 8)
    out.append(clip("Death_Crumple", 2.2, [
        (0.0, {}),
        (0.2, {"hips.z": -0.2, "spine.pitch": 20, "head.pitch": 26, "armL.pitch": 10, "armR.pitch": 10,
               "face.eyeBlink_L": 0.8, "face.eyeBlink_R": 0.8}),
        (0.45, {"hips.z": -0.55, "footL.y": -0.05, "spine.pitch": 35, "head.pitch": 30, "legL.knee": 100}, "in"),
        (0.7, {**e, "hips.z": -0.8}, "in"), (1.0, {**e, "face.eyeBlink_L": 0.8, "face.eyeBlink_R": 0.8})],
        tags=TAGS + ("death",), root=(0, -0.4, 0), desc="Legs give out: sink to the knees and slump forward."))
    e = dict(LYING_UP)
    e["hips.y"] = 0.5
    out.append(clip("Death_Headshot", 1.4, [
        (0.0, {}),
        (0.06, {"head.pitch": -40, "neck.pitch": -20, "chest.pitch": -10, **open_hand("L"), **open_hand("R"),
                "face.eyeWide_L": 1.0, "face.eyeWide_R": 1.0, "jaw": 10}, "snap"),
        (0.3, {**lift_feet(0.3), "hips.z": -0.3, "hips.y": 0.2, "hips.pitch": -25, "armL.out": 50, "armR.out": 50}),
        (0.55, {**e, "hips.z": -0.8}, "in"), (1.0, e)], tags=TAGS + ("death",), root=(0, 0.5, 0),
        desc="Head snaps back and the body drops straight back, limp.", extra=settle("head.pitch", -10, 0.58)))
    return out


def taunt():
    return clip("Taunt_Come_On", 2.0, [
        (0.0, GUARD),
        (0.2, {"handR.ik": 0.0, "armR.pitch": -60, "armR.out": 20, "armR.elbow": -40, "armR.curl": 10,
               "armR.twist": 80, "head.pitch": -6, "chest.pitch": -6}),
        (0.35, {"armR.curl": 70}), (0.5, {"armR.curl": 10}), (0.65, {"armR.curl": 70}), (0.8, {"armR.curl": 10}),
        (1.0, GUARD)], tags=TAGS + ("taunt",), desc="Beckon the opponent with a curling hand.")


def clips():
    out = [guard_clip()] + punches() + kicks() + blocks() + dodges() + [roll(d) for d in
                                                                         ("Forward", "Back", "Left", "Right")]
    out += sword() + bow() + rifle() + pistol() + [grenade(), taunt()] + deaths()
    out.append(mirrored(next(c for c in out if c.name == "Kick_Front"), "Kick_Front_L", "Front kick with the left leg."))
    return out


PACK = {
    "id": "anim_combat",
    "name": "Combat",
    "category": "Animation",
    "description": "Unarmed guard, punches, elbows, knees and kicks, blocks and parries, dodges and rolls in four "
                   "directions, one-handed sword with a three-hit combo, sword and shield, bow, rifle and pistol "
                   "actions, grenade throw, taunt and six deaths. Strikes list their contact frame.",
    "tags": ["combat", "fight", "melee", "sword", "punch", "kick", "bow", "rifle", "pistol", "death", "dodge"],
}
