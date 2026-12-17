# SPDX-License-Identifier: Apache-2.0
"""VICTUS Library pack: Emotes & Social (ADR-0279).

Gestures, emotions, dances, fitness and everyday idles, with facial blend-shape channels where the
expression carries the read (mapped to the VICTUS face rig's ARKit-style names; channels are
dropped on characters without those targets).
"""
from __future__ import annotations

import math

import gait as G
import motion as M
from packs.common import clip, fist, grip, hand_at, lift_feet, mirrored, open_hand, osc, rest, settle, shake

TAGS = ("emote",)

SMILE = {"face.mouthSmile_L": 0.9, "face.mouthSmile_R": 0.9, "face.cheekSquint_L": 0.5, "face.cheekSquint_R": 0.5}
FROWN = {"face.mouthFrown_L": 0.8, "face.mouthFrown_R": 0.8, "face.browInnerUp": 0.7}
NEUTRAL = {k: 0.0 for k in list(SMILE) + list(FROWN)}


def e(name, seconds, keys, desc, tags=(), loop=False, extra=None, root=(0, 0, 0)):
    return clip(name, seconds, keys, loop=loop, tags=TAGS + tags, desc=desc, extra=extra, root=root)


def arms_up(**kw):
    return {"armL.pitch": -170, "armR.pitch": -170, "armL.out": 20, "armR.out": 20, "armL.elbow": -10,
            "armR.elbow": -10, **kw}


def gestures():
    wave = {"armR.pitch": -40, "armR.out": 70, "armR.elbow": -100, "armR.twist": 70, **open_hand("R"), **SMILE}
    out = [
        e("Wave", 2.0, [(0.0, {}), (0.2, wave), (0.85, wave), (1.0, rest())], "Friendly wave with the right hand.",
          ("greeting",), extra=osc("armR.out", 12, 4.5, 0.2, 0.85)),
        e("Wave_Both_Big", 2.2, [(0.0, {}), (0.15, arms_up(**open_hand("L"), **open_hand("R"), **SMILE)),
                                 (0.85, arms_up()), (1.0, rest())], "Big two-armed wave to someone far away.",
          ("greeting",), extra=M.combine(osc("armL.out", 18, 3, 0.15, 0.85), osc("armR.out", 18, 3, 0.15, 0.85,
                                                                                    phase=math.pi))),
        e("Bow", 2.4, [(0.0, {}), (0.4, {"spine.pitch": 40, "chest.pitch": 10, "head.pitch": 20, "hips.y": 0.06,
                                         "armL.pitch": 8, "armR.pitch": 8}), (0.65, {"spine.pitch": 40}),
                       (1.0, rest())], "Formal bow from the waist.", ("greeting", "polite")),
        e("Salute", 2.0, [(0.0, {}), (0.2, {**hand_at("R", -0.12, -0.08, 1.7), "armR.twist": 40, **open_hand("R"),
                                            "head.pitch": -4, "spine.pitch": -3}, "snap"),
                          (0.75, {**hand_at("R", -0.12, -0.08, 1.7)}), (0.9, {"handR.ik": 0.0}), (1.0, rest())],
          "Military salute.", ("greeting",)),
        e("Thumbs_Up", 1.6, [(0.0, {}), (0.25, {**hand_at("R", -0.18, -0.35, 1.3), **fist("R"), "armR.thumb": 0.0,
                                                "armR.twist": 60, **SMILE}), (0.8, {}), (1.0, rest())],
          "Thumbs up with a smile.", ("approval",)),
        e("Shrug", 1.6, [(0.0, {}), (0.3, {"shoulderL.shrug": 30, "shoulderR.shrug": 30, "armL.elbow": -90,
                                           "armR.elbow": -90, "armL.twist": 80, "armR.twist": 80,
                                           "armL.out": 30, "armR.out": 30, **open_hand("L"), **open_hand("R"),
                                           "head.roll": 10, "face.browInnerUp": 0.8, "face.mouthFrown_L": 0.4,
                                           "face.mouthFrown_R": 0.4}), (0.6, {}), (1.0, rest())],
          "Who knows? Shoulders up, palms out.", ("question",)),
        e("Facepalm", 2.4, [(0.0, {}), (0.3, {**hand_at("R", -0.04, -0.14, 1.68), **open_hand("R"), "head.pitch": 24,
                                              "spine.pitch": 8, "face.eyeBlink_L": 1.0, "face.eyeBlink_R": 1.0}),
                            (0.8, {}), (1.0, rest())], "Hand to the face in exasperation.", ("frustration",),
          extra=osc("head.yaw", 6, 1.5, 0.35, 0.8)),
        e("Point_Forward", 1.6, [(0.0, {}), (0.25, {**hand_at("R", -0.2, -0.65, 1.45), "armR.index": 0.0,
                                                    **fist("R"), "armR.index": 0.0, "head.pitch": -2}, "out"),
                                 (0.8, {}), (1.0, rest())], "Point straight ahead.", ("point",)),
        e("Beckon", 1.8, [(0.0, {}), (0.2, {"armR.pitch": -50, "armR.elbow": -70, "armR.twist": 80,
                                            **open_hand("R")}), (0.85, {}), (1.0, rest())],
          "Come here: palm-up beckoning.", ("call",), extra=osc("armR.curl", 35, 3.5, 0.2, 0.85)),
        e("Nod_Yes", 1.2, [(0.0, {}), (1.0, {})], "Nodding yes.", ("yes",), extra=osc("head.pitch", 12, 3, 0.05, 0.95)),
        e("Shake_Head_No", 1.4, [(0.0, {}), (1.0, {})], "Shaking the head no.", ("no",),
          extra=osc("head.yaw", 22, 3, 0.05, 0.95)),
        e("Phone_Call", 4.0, [(0.0, {}), (0.12, {**hand_at("R", -0.13, -0.02, 1.62), **grip("R", 0.6),
                                                 "head.roll": -6}), (0.9, {}), (1.0, rest())],
          "Talk on a phone held to the right ear (prop socket: Grip_R).", ("prop",),
          extra=M.combine(osc("jaw", 6, 4, 0.15, 0.85), osc("head.yaw", 8, 0.6, 0.15, 0.85))),
        e("Check_Watch", 1.8, [(0.0, {}), (0.3, {**hand_at("L", 0.04, -0.34, 1.3), "armL.twist": -70,
                                                 "head.pitch": 26, "head.yaw": 8}), (0.75, {}), (1.0, rest())],
          "Glance at a wristwatch.", ("idle",)),
        e("Arms_Crossed", 3.0, [(0.0, {**hand_at("L", -0.14, -0.2, 1.24), **hand_at("R", 0.14, -0.17, 1.28),
                                       "head.pitch": -4}), (1.0, {**hand_at("L", -0.14, -0.2, 1.24),
                                                                  **hand_at("R", 0.14, -0.17, 1.28)})],
          "Arms folded, waiting (loops).", ("idle",), loop=True, extra=M.breathing(1.0, 1)),
        e("Hands_On_Hips", 3.0, [(0.0, {**hand_at("L", 0.2, -0.04, 1.02), **hand_at("R", -0.2, -0.04, 1.02),
                                        "armL.twist": 60, "armR.twist": 60}),
                                 (1.0, {**hand_at("L", 0.2, -0.04, 1.02), **hand_at("R", -0.2, -0.04, 1.02)})],
          "Hands on hips (loops).", ("idle",), loop=True, extra=M.breathing(1.0, 1)),
        e("Talk_Explain", 4.0, [(0.0, {}), (0.1, {"armL.pitch": -30, "armR.pitch": -30, "armL.elbow": -80,
                                                  "armR.elbow": -80, "armL.twist": 60, "armR.twist": 60,
                                                  **open_hand("L"), **open_hand("R")}), (0.9, {}), (1.0, rest())],
          "Conversational gesturing with both hands.", ("talk",),
          extra=M.combine(osc("armL.out", 10, 1.1, 0.1, 0.9), osc("armR.out", 12, 0.9, 0.1, 0.9, phase=1.3),
                          osc("armR.elbow", 14, 1.3, 0.1, 0.9), osc("jaw", 6, 4.5, 0.1, 0.9),
                          osc("head.yaw", 6, 0.5, 0.1, 0.9))),
    ]
    out.append(mirrored(out[0], "Wave_L", "Friendly wave with the left hand."))
    return out


def emotions():
    cheer = arms_up(**fist("L"), **fist("R"), **SMILE, jaw=18)
    return [
        e("Cheer", 2.0, [(0.0, {}), (0.15, {"hips.z": -0.1}), (0.3, cheer, "out"), (0.85, cheer), (1.0, rest())],
          "Fists up cheering.", ("happy", "celebrate"), extra=osc("hips.z", 0.05, 4, 0.3, 0.85)),
        e("Clap", 2.0, [(0.0, {}), (0.15, {**hand_at("L", 0.04, -0.33, 1.3), **hand_at("R", -0.04, -0.33, 1.3),
                                           **open_hand("L"), **open_hand("R"), **SMILE}), (0.9, {}), (1.0, rest())],
          "Applause.", ("happy",),
          extra=M.combine(osc("handL.x", 0.07, 6, 0.15, 0.9), osc("handR.x", -0.07, 6, 0.15, 0.9))),
        e("Victory_Fist_Pump", 1.8, [(0.0, {}), (0.2, {"hips.z": -0.14, **hand_at("R", -0.2, -0.2, 1.1),
                                                       **fist("R"), "spine.pitch": 14}),
                                     (0.35, {**hand_at("R", -0.22, -0.15, 0.95), "jaw": 16, **SMILE}, "snap"),
                                     (0.5, {**hand_at("R", -0.25, -0.2, 1.3)}), (0.65, {**hand_at("R", -0.22,
                                                                                         -0.15, 0.95)}, "snap"),
                                     (1.0, rest())], "Yes! Double fist pump.", ("happy", "celebrate")),
        e("Jump_Celebrate", 1.6, [(0.0, {}), (0.2, {"hips.z": -0.2, "spine.pitch": 14}),
                                  (0.4, {**lift_feet(0.0), **cheer, "hips.z": 0.25, "legL.knee": 60,
                                         "legR.knee": 70, "legL.thigh": -30, "legR.thigh": -20}, "out"),
                                  (0.55, {**lift_feet(1.0), "hips.z": -0.18}, "in"), (1.0, rest())],
          "Leap in the air with arms up.", ("happy", "celebrate")),
        e("Laugh", 2.4, [(0.0, {}), (0.15, {"spine.pitch": 14, "head.pitch": -10, **SMILE, "jaw": 20,
                                            **hand_at("R", -0.05, -0.2, 1.1)}), (0.85, {}), (1.0, rest())],
          "Belly laugh, doubling over a little.", ("happy",),
          extra=M.combine(osc("chest.pitch", 4, 6, 0.15, 0.85), osc("jaw", 6, 6, 0.15, 0.85))),
        e("Cry", 4.0, [(0.0, {}), (0.15, {**hand_at("L", 0.04, -0.15, 1.62), **hand_at("R", -0.04, -0.15, 1.62),
                                          **open_hand("L"), **open_hand("R"), "head.pitch": 28, "spine.pitch": 14,
                                          **FROWN}), (0.9, {}), (1.0, rest(**NEUTRAL))],
          "Sobbing into the hands.", ("sad",), extra=shake(["chest.pitch", "head.pitch"], 2.5, 3.0, 0.15, 0.9)),
        e("Defeat", 3.0, [(0.0, {}), (0.3, {"hips.z": -0.5, "footL.y": -0.25, "footR.y": 0.25, "footR.heel": 50,
                                            "spine.pitch": 30, "head.pitch": 35, "armL.pitch": 10, "armR.pitch": 10,
                                            **FROWN}), (1.0, {})],
          "Drop to one knee, head hung in defeat.", ("sad",)),
        e("Angry_Stomp", 1.6, [(0.0, {}), (0.2, {"footR.z": 0.25, "footR.heel": 0, "spine.pitch": 8, **fist("L"),
                                                 **fist("R"), "armL.elbow": -70, "armR.elbow": -70,
                                                 "face.browDown_L": 1.0, "face.browDown_R": 1.0}),
                               (0.3, {"footR.z": 0.0, "hips.z": -0.06}, "snap"), (0.8, {}), (1.0, rest())],
          "Frustrated stomp with clenched fists.", ("angry",)),
        e("Scared_Cower", 2.4, [(0.0, {}), (0.15, {"hips.z": -0.3, "spine.pitch": 25, "head.pitch": 20,
                                                   **hand_at("L", 0.1, -0.22, 1.6), **hand_at("R", -0.1, -0.22, 1.6),
                                                   "face.eyeWide_L": 1.0, "face.eyeWide_R": 1.0,
                                                   "face.browInnerUp": 1.0}, "out"), (0.85, {}), (1.0, rest())],
          "Cower with arms over the head.", ("fear",), extra=shake(["chest.yaw", "head.yaw"], 1.5, 9, 0.15, 0.85)),
        e("Surprised", 1.6, [(0.0, {}), (0.12, {"hips.y": 0.06, "chest.pitch": -8, "head.pitch": -8,
                                                "armL.pitch": -40, "armR.pitch": -40, "armL.elbow": -80,
                                                "armR.elbow": -80, **open_hand("L"), **open_hand("R"), "jaw": 20,
                                                "face.eyeWide_L": 1.0, "face.eyeWide_R": 1.0,
                                                "face.browInnerUp": 1.0}, "snap"), (0.6, {}), (1.0, rest())],
          "Startled jump back.", ("surprise",)),
        e("Think", 4.0, [(0.0, {}), (0.15, {**hand_at("R", -0.03, -0.14, 1.56), **fist("R"), "armR.index": 0.4,
                                            **hand_at("L", -0.06, -0.15, 1.2), "head.pitch": -10, "head.yaw": 14,
                                            "face.browDown_L": 0.4, "face.eyeLookUp_L": 0.6,
                                            "face.eyeLookUp_R": 0.6}), (0.9, {}), (1.0, rest())],
          "Hand on chin, pondering.", ("think",), extra=osc("head.yaw", 5, 0.4, 0.2, 0.9)),
        e("Yawn", 3.0, [(0.0, {}), (0.3, {**arms_up(), "armL.elbow": -70, "armR.elbow": -70,
                                          "spine.pitch": -10, "head.pitch": -14, "jaw": 28, "face.eyeBlink_L": 0.9,
                                          "face.eyeBlink_R": 0.9}), (0.6, {}), (1.0, rest())],
          "Big yawning stretch.", ("tired", "idle")),
        e("Look_Around", 4.0, [(0.0, {}), (0.25, {"head.yaw": 60, "chest.yaw": 15}),
                               (0.5, {"head.yaw": -60, "chest.yaw": -15}), (0.7, {"head.yaw": 0, "head.pitch": -14}),
                               (1.0, rest())], "Scan the surroundings.", ("idle",)),
        e("Kneel_Pray", 4.0, [(0.0, {"hips.z": -0.52, "footL.y": 0.12, "footR.y": 0.12, "footL.heel": 50,
                                     "footR.heel": 50, "spine.pitch": 6, "head.pitch": 26,
                                     **hand_at("L", 0.015, -0.24, 1.0), **hand_at("R", -0.015, -0.24, 1.0),
                                     **open_hand("L"), **open_hand("R"), "face.eyeBlink_L": 1.0,
                                     "face.eyeBlink_R": 1.0}),
                              (1.0, {"hips.z": -0.52})], "Kneeling in prayer (loops).", ("idle",), loop=True,
          extra=M.breathing(0.6, 1)),
        e("Sit_Ground_Idle", 4.0, [(0.0, {"hips.z": -0.84, **lift_feet(0.0), "legL.thigh": -80, "legR.thigh": -80,
                                          "legL.knee": 145, "legR.knee": 145, "legL.spread": 30, "legR.spread": 30,
                                          "legL.turn": 40, "legR.turn": 40, "spine.pitch": 10,
                                          **hand_at("L", 0.3, -0.25, 0.38), **hand_at("R", -0.3, -0.25, 0.38)}),
                                   (1.0, {"hips.z": -0.84})], "Sitting cross-legged on the ground (loops).",
          ("idle", "sit"), loop=True, extra=M.breathing(1.0, 1)),
    ]


def dances():
    def dance(name, seconds, f, desc, base=None):
        return e(name, seconds, [(0.0, base or {}), (1.0, base or {})], desc, ("dance",), loop=True, extra=f)

    def groove(u, v):
        ph = 2 * math.pi * u * 4
        v["hips.z"] += -0.05 - 0.04 * math.cos(ph)
        v["hips.x"] += 0.06 * math.sin(ph / 2)
        v["chest.roll"] += 6 * math.sin(ph / 2)
        v["head.pitch"] += 8 * math.cos(ph)
        for side, t in ((1, "L"), (-1, "R")):
            v[f"arm{t}.pitch"] += -40 - 20 * math.sin(ph / 2 * side)
            v[f"arm{t}.elbow"] += -90
            v[f"arm{t}.curl"] += 60
            v[f"foot{t}.heel"] += 20 * max(0.0, math.sin(ph / 2 * side))

    def disco(u, v):
        ph = 2 * math.pi * u * 2
        up = math.sin(ph) > 0
        v["handR.ik"] = 1.0
        v["handR.x"] = -0.35 if up else 0.1
        v["handR.y"] = -0.25
        v["handR.z"] = 1.95 if up else 0.85
        v["armR.index"] = 0.0
        v["armR.curl"] = 80
        v["hips.yaw"] += 10 * math.sin(ph)
        v["hips.x"] += -0.06 * math.sin(ph)
        v["hips.z"] += -0.05 + 0.03 * math.cos(2 * ph)
        v["armL.pitch"] += -10
        v["armL.out"] += 30
        v["armL.elbow"] += -60
        v["head.yaw"] += 20 * math.sin(ph)

    def robot(u, v):
        k = int(u * 8) % 8
        poses = [(-90, 0, -90, -90), (-90, -90, -90, 0), (0, -90, -90, -90), (-90, -90, 0, -90),
                 (-90, 0, -90, -90), (-60, -120, -120, -60), (-90, -90, -90, -90), (-120, -60, -60, -120)]
        lp, le, rp, re = poses[k]
        v["armL.pitch"] = lp
        v["armL.elbow"] = le
        v["armR.pitch"] = rp
        v["armR.elbow"] = re
        v["armL.curl"] = 0
        v["armR.curl"] = 0
        v["head.yaw"] = [0, 30, 0, -30, 0, 30, 0, -30][k]
        v["chest.yaw"] = [0, 10, 0, -10, 0, 10, 0, -10][k]
        v["hips.z"] += -0.03 * (k % 2)

    def twist(u, v):
        ph = 2 * math.pi * u * 4
        v["hips.yaw"] += 30 * math.sin(ph)
        v["chest.yaw"] += -40 * math.sin(ph)
        v["hips.z"] += -0.18 - 0.05 * math.cos(2 * ph)
        v["footL.yaw"] += 30 * math.sin(ph)
        v["footR.yaw"] += 30 * math.sin(ph)
        v["armL.pitch"] += -50
        v["armR.pitch"] += -50
        v["armL.out"] += 40
        v["armR.out"] += 40
        v["armL.elbow"] += -60
        v["armR.elbow"] += -60
        v["armL.twist"] += 30 * math.sin(ph)
        v["armR.twist"] += 30 * math.sin(ph)

    def hiphop(u, v):
        ph = 2 * math.pi * u * 4
        v["hips.z"] += -0.12 - 0.07 * math.cos(ph)
        v["spine.pitch"] += 10 + 8 * math.cos(ph)
        v["head.pitch"] += 14 * math.cos(ph)
        for side, t in ((1, "L"), (-1, "R")):
            v[f"foot{t}.x"] += side * 0.1
            v[f"arm{t}.pitch"] += -30 - 30 * max(0, math.sin(ph / 2 * side))
            v[f"arm{t}.out"] += 30
            v[f"arm{t}.elbow"] += -70 - 20 * math.cos(ph)
            v[f"arm{t}.curl"] += 70
        v["chest.yaw"] += 15 * math.sin(ph / 2)

    def chicken(u, v):
        ph = 2 * math.pi * u * 4
        for side, t in ((1, "L"), (-1, "R")):
            v[f"hand{t}.ik"] = 1.0
            v[f"hand{t}.x"] = side * 0.17
            v[f"hand{t}.y"] = 0.02
            v[f"hand{t}.z"] = 1.42
            v[f"arm{t}.out"] = 40 + 40 * max(0, math.sin(ph))
        v["head.pitch"] += -10 * math.sin(ph * 0.5)
        v["hips.z"] += -0.12 - 0.04 * math.cos(ph)
        v["footL.heel"] += 30 * max(0, math.sin(ph / 2))
        v["footR.heel"] += 30 * max(0, -math.sin(ph / 2))

    def macarena(u, v):
        k = int(u * 8) % 8
        sides = ["R", "L"]
        for i in range(k + 1):
            t = sides[i % 2]
            side = 1 if t == "L" else -1
            stage = min(4, (k - i) // 2 + 1) if i < 8 else 0
        stage = k // 2
        for side, t in ((1, "L"), (-1, "R")):
            v[f"hand{t}.ik"] = 1.0
            if stage == 0:
                v[f"hand{t}.x"], v[f"hand{t}.y"], v[f"hand{t}.z"] = side * 0.18, -0.55, 1.35
            elif stage == 1:
                v[f"hand{t}.x"], v[f"hand{t}.y"], v[f"hand{t}.z"] = -side * 0.14, -0.2, 1.35
            elif stage == 2:
                v[f"hand{t}.x"], v[f"hand{t}.y"], v[f"hand{t}.z"] = side * 0.1, 0.0, 1.72
            else:
                v[f"hand{t}.x"], v[f"hand{t}.y"], v[f"hand{t}.z"] = side * 0.18, 0.06, 0.98
        v["hips.x"] += 0.06 * math.sin(2 * math.pi * u * 8)
        v["hips.z"] += -0.04

    def floss(u, v):
        ph = 2 * math.pi * u * 4
        s = math.sin(ph)
        v["hips.x"] += 0.1 * s
        v["hips.roll"] += -6 * s
        for side, t in ((1, "L"), (-1, "R")):
            v[f"hand{t}.ik"] = 1.0
            v[f"hand{t}.x"] = -0.25 * s + side * 0.05
            v[f"hand{t}.y"] = (0.25 if (side * s) > 0 else -0.25) * abs(s)
            v[f"hand{t}.z"] = 0.92
            v[f"arm{t}.curl"] = 70

    def salsa(u, v):
        ph = 2 * math.pi * u * 2
        s = math.sin(ph)
        v["footL.y"] += -0.18 * max(0, s)
        v["footR.y"] += 0.18 * max(0, -s)
        v["footL.heel"] += 15 * max(0, s)
        v["footR.heel"] += 15 * max(0, -s)
        v["hips.y"] += -0.06 * s
        v["hips.roll"] += 8 * math.sin(2 * ph)
        v["chest.roll"] += -5 * math.sin(2 * ph)
        v["armL.pitch"] += -40
        v["armR.pitch"] += -40
        v["armL.out"] += 40 + 10 * s
        v["armR.out"] += 40 - 10 * s
        v["armL.elbow"] += -80
        v["armR.elbow"] += -80

    return [
        dance("Dance_Groove", 2.0, groove, "Head-nodding shoulder groove (120 BPM, loops)."),
        dance("Dance_Disco_Point", 2.0, disco, "Classic disco point up and down (120 BPM, loops)."),
        dance("Dance_Robot", 4.0, robot, "Robotic hit poses on the beat (120 BPM, loops)."),
        dance("Dance_Twist", 2.0, twist, "Sixties twist (120 BPM, loops)."),
        dance("Dance_Hip_Hop_Bounce", 2.0, hiphop, "Wide-stance hip-hop bounce (120 BPM, loops)."),
        dance("Dance_Chicken", 2.0, chicken, "Chicken dance wing flaps (120 BPM, loops)."),
        dance("Dance_Macarena", 4.0, macarena, "Macarena-style arm sequence (120 BPM, loops)."),
        dance("Dance_Floss", 2.0, floss, "Floss: arms swing in front and behind the hips (120 BPM, loops)."),
        dance("Dance_Salsa_Basic", 2.0, salsa, "Salsa basic step, forward and back (loops)."),
    ]


def fitness():
    pushup = {**lift_feet(1.0), "hips.z": -0.62, "hips.pitch": 74, "hips.y": 0.45, "footL.y": 1.45,
              "footR.y": 1.45, "footL.heel": 70, "footR.heel": 70, "spine.pitch": -2, "head.pitch": -40,
              **hand_at("L", 0.24, 0.0, 0.02), **hand_at("R", -0.24, 0.0, 0.02), **open_hand("L"),
              **open_hand("R"), "armL.twist": 0, "armR.twist": 0}

    def pump(u, v):
        v["hips.z"] += -0.18 * (0.5 - 0.5 * math.cos(2 * math.pi * u))

    def jacks(u, v):
        s = 0.5 - 0.5 * math.cos(2 * math.pi * u)
        air = math.sin(2 * math.pi * u * 2)
        v["footL.x"] += 0.22 * s
        v["footR.x"] += -0.22 * s
        v["footL.z"] += 0.06 * max(0, air)
        v["footR.z"] += 0.06 * max(0, air)
        v["hips.z"] += 0.04 * max(0, air) - 0.05 * s
        v["armL.out"] += 140 * s
        v["armR.out"] += 140 * s

    def squat(u, v):
        s = 0.5 - 0.5 * math.cos(2 * math.pi * u)
        v["hips.z"] += -0.42 * s
        v["hips.y"] += 0.12 * s
        v["spine.pitch"] += 30 * s
        v["head.pitch"] += -24 * s
        v["armL.pitch"] += -80 * s
        v["armR.pitch"] += -80 * s

    def stretch(u, v):
        s = math.sin(2 * math.pi * u)
        v["spine.roll"] += 18 * s
        v["chest.roll"] += 10 * s
        v["armL.pitch"] += -170 * max(0, -s) / 1.0
        v["armR.pitch"] += -170 * max(0, s)

    def jog(u, v):
        G.layer(G.styled(G.JOG, stride=0.0, lift=0.12))(u, v)

    sit = {**lift_feet(0.0), "hips.z": -0.82, "hips.pitch": -86, "legL.thigh": -55, "legR.thigh": -55,
           "legL.knee": 105, "legR.knee": 105, "legL.foot": 10, "legR.foot": 10, "armL.pitch": -150,
           "armR.pitch": -150, "armL.out": 50, "armR.out": 50, "armL.elbow": -130, "armR.elbow": -130,
           "head.pitch": 6}

    def situp(u, v):
        s = 0.5 - 0.5 * math.cos(2 * math.pi * u)
        v["spine.pitch"] += 38 * s
        v["chest.pitch"] += 26 * s
        v["head.pitch"] += 16 * s

    return [
        e("Push_Ups", 1.6, [(0.0, pushup), (1.0, pushup)], "Push-ups (one rep per cycle, loops).", ("fitness",),
          loop=True, extra=pump),
        e("Jumping_Jacks", 0.9, [(0.0, {}), (1.0, {})], "Jumping jacks (loops).", ("fitness",), loop=True,
          extra=jacks),
        e("Squats", 2.0, [(0.0, {}), (1.0, {})], "Bodyweight squats, arms forward (loops).", ("fitness",), loop=True,
          extra=squat),
        e("Side_Stretch", 4.0, [(0.0, {"footL.x": 0.1, "footR.x": -0.1}), (1.0, {"footL.x": 0.1, "footR.x": -0.1})],
          "Overhead side stretch, alternating (loops).", ("fitness",), loop=True, extra=stretch),
        e("Jog_In_Place", 0.7, [(0.0, {}), (1.0, {})], "Jogging on the spot (loops).", ("fitness",), loop=True,
          extra=jog),
        e("Sit_Ups", 2.0, [(0.0, sit), (1.0, sit)], "Crunch sit-ups lying on the back, hands behind the head (loops).", ("fitness",),
          loop=True, extra=situp),
    ]


def clips():
    return gestures() + emotions() + dances() + fitness()


PACK = {
    "id": "anim_emotes",
    "name": "Emotes & Social",
    "category": "Animation",
    "description": "Greetings, gestures and conversation, emotions with facial expressions (cheer, laugh, cry, "
                   "anger, fear, surprise, thinking), nine looping dances at 120 BPM, fitness loops and everyday "
                   "idles such as kneeling, sitting on the ground and arms crossed.",
    "tags": ["emote", "gesture", "dance", "emotion", "social", "fitness", "idle", "wave", "cheer"],
}
