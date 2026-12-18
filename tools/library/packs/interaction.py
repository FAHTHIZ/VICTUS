# SPDX-License-Identifier: Apache-2.0
"""VICTUS Library pack: Doors and Interaction (ADR-0279).

Handles, levers, buttons, valves, containers, carrying, ladders, seats and terminals. Hands that
touch something are IK-pinned to it, so a handle stays where it is while the body moves; the
heights match the VICTUS Library props (door handle 1.0 m, buttons 0.9 / 1.2 / 1.6 m, table
0.75 m, lever 1.1 m, ladder rungs every 0.3 m).
"""
from __future__ import annotations

import gait as G
from packs.common import (ClipDef, clip, fist, free, grip, hand_at, lift_feet, mirrored, open_hand, osc, rest,
                          shake, walk_layer)
import motion as M

HANDLE_Z = 1.0
TAGS = ("interaction",)


def _door_push(side_t="R"):
    t, o = side_t, ("L" if side_t == "R" else "R")
    x = -0.2 if t == "R" else 0.2
    return clip(f"Door_Push_Open_{t}", 1.7, M.merge(
        [(0.0, {}),
         (0.14, {"hips.x": 0.03 if t == "R" else -0.03, "chest.yaw": 5 if t == "R" else -5, "head.pitch": 4}),
         (0.3, {**hand_at(t, x, -0.52, HANDLE_Z), **grip(t), "spine.pitch": 7, "chest.yaw": 8 if t == "R" else -8,
                "hips.y": -0.03}),
         (0.48, {**hand_at(t, x - (0.04 if t == "R" else -0.04), -0.74, HANDLE_Z + 0.02), "spine.pitch": 11,
                 "hips.y": -0.16, "hips.z": -0.03, "head.pitch": 6}),
         (0.62, {**hand_at(t, x - (0.1 if t == "R" else -0.1), -0.86, HANDLE_Z + 0.03, w=0.6), **open_hand(t),
                 "hips.y": -0.24}),
         (0.8, {**free(t), "spine.pitch": 3, "chest.yaw": 0, "hips.y": -0.32, "hips.x": 0.0}),
         (1.0, rest(**{"hips.y": -0.36, "footL.y": -0.36, "footR.y": -0.36}))],
        M.step(t, 0.36, 0.6, dy=-0.36, lift=0.06),
        M.step(o, 0.6, 0.86, dy=-0.36, lift=0.06),
    ), tags=TAGS + ("door",), desc=f"Push a hinged door open with the {'right' if t == 'R' else 'left'} hand and walk "
                                     "through (root motion 0.36 m forward).", root=(0, -0.36, 0))


def _door_pull(t="R"):
    o = "L" if t == "R" else "R"
    s = 1 if t == "R" else -1
    x = -0.2 * s
    return clip(f"Door_Pull_Open_{t}", 2.0, M.merge(
        [(0.0, {}),
         (0.18, {**hand_at(t, x, -0.5, HANDLE_Z), **grip(t, 0.4), "spine.pitch": 6, "chest.yaw": 6 * s}),
         (0.28, {**grip(t), "head.pitch": 5}),
         (0.45, {**hand_at(t, x + 0.05 * s, -0.36, HANDLE_Z), "spine.pitch": -4, "hips.y": 0.1, "hips.z": -0.04,
                 "chest.yaw": 12 * s, "spine.yaw": 6 * s}),
         (0.62, {**hand_at(t, x - 0.12 * s, -0.22, HANDLE_Z + 0.01), "hips.y": 0.16, "hips.yaw": 18 * s,
                 "chest.yaw": 14 * s, "head.yaw": 20 * s}),
         (0.74, {**free(t), **open_hand(t), "armR.pitch" if t == "R" else "armL.pitch": -10}),
         (0.9, {"hips.yaw": 6 * s, "chest.yaw": 0, "spine.yaw": 0, "head.yaw": 0}),
         (1.0, rest(**{"hips.y": 0.16, "footL.y": 0.16, "footR.y": 0.16}))],
        M.step(o, 0.32, 0.5, dy=0.16, lift=0.05),
        M.step(t, 0.55, 0.78, dy=0.16, lift=0.05, yaw=10 * s),
        [(0.92, {f"foot{t}.yaw": 0.0})],
    ), tags=TAGS + ("door",), desc="Grip a handle, pull the door toward you while stepping back and clear its swing "
                                     "(root motion 0.16 m back).", root=(0, 0.16, 0))


def _door_close_push(t="R"):
    s = 1 if t == "R" else -1
    return clip(f"Door_Close_Push_{t}", 1.2, [
        (0.0, {}),
        (0.25, {**hand_at(t, -0.25 * s, -0.48, 1.15), **open_hand(t), "chest.yaw": 10 * s, "spine.pitch": 5}),
        (0.45, {**hand_at(t, -0.12 * s, -0.66, 1.15), "spine.pitch": 12, "hips.y": -0.05, "chest.yaw": 4 * s}),
        (0.6, {**hand_at(t, -0.1 * s, -0.68, 1.15, w=0.3)}),
        (0.75, {**free(t)}),
        (1.0, rest()),
    ], tags=TAGS + ("door",), desc="Push a door shut with a flat palm.")


def _door_close_pull(t="R"):
    s = 1 if t == "R" else -1
    return clip(f"Door_Close_Pull_{t}", 1.4, [
        (0.0, {}),
        (0.25, {**hand_at(t, -0.55 * s, -0.3, HANDLE_Z), **grip(t), "chest.yaw": -25 * s, "head.yaw": -30 * s,
                "spine.yaw": -10 * s, "hips.yaw": -8 * s}),
        (0.55, {**hand_at(t, -0.2 * s, -0.45, HANDLE_Z), "chest.yaw": 0, "head.yaw": 0, "spine.yaw": 0,
                "hips.yaw": 0, "spine.pitch": 4}),
        (0.68, {**hand_at(t, -0.2 * s, -0.45, HANDLE_Z, w=0.2), **open_hand(t)}),
        (0.8, free(t)),
        (1.0, rest()),
    ], tags=TAGS + ("door",), desc="Reach to the side, grab an open door and swing it shut.")


def _kick_door():
    return clip("Door_Kick_Open", 1.5, [
        (0.0, {}),
        (0.18, {"hips.y": 0.06, "spine.pitch": -6, "armL.pitch": -25, "armL.out": 25, "armR.pitch": 20,
                "armR.out": 20, **fist("L"), **fist("R"), "hips.z": -0.03}),
        (0.32, {"footR.ik": 0.0, "legR.thigh": -85, "legR.knee": 105, "legR.foot": -10, "hips.z": -0.02,
                "spine.pitch": -12, "hips.pitch": -6}),
        (0.42, {"legR.thigh": -88, "legR.knee": 8, "legR.foot": 25, "spine.pitch": -16, "hips.y": -0.04,
                "head.pitch": 10, "armL.pitch": -40, "armR.pitch": 35}, "snap"),
        (0.52, {"legR.thigh": -70, "legR.knee": 75, "spine.pitch": -6}),
        (0.66, {"footR.ik": 1.0, "legR.thigh": -4, "legR.knee": 8, "legR.foot": 0, "hips.y": -0.04}),
        (1.0, rest()),
    ], tags=TAGS + ("door", "kick"), desc="Front kick a door open at lock height and recover.")


def _shoulder_bash():
    return clip("Door_Shoulder_Bash", 1.6, M.merge(
        [(0.0, {}),
         (0.16, {"hips.y": 0.08, "hips.z": -0.06, "spine.pitch": 8, "chest.yaw": -25, "hips.yaw": -15,
                 "armR.pitch": -30, "armR.out": 25, "armR.elbow": -95, **fist("R"), **fist("L"),
                 "shoulderR.shrug": 10}),
         (0.36, {"hips.y": -0.25, "spine.pitch": 14, "chest.yaw": -40, "head.yaw": 30}, "in"),
         (0.42, {"hips.y": -0.18, "spine.pitch": 4, "chest.yaw": -30, "head.pitch": -10, "head.roll": 8,
                 "shoulderR.shrug": 16}, "snap"),
         (0.6, {"hips.y": -0.12, "spine.pitch": 6, "chest.yaw": -15, "head.pitch": 3, "head.roll": 0,
                "shoulderR.shrug": 3}),
         (1.0, rest(**{"hips.y": -0.15, "footL.y": -0.15, "footR.y": -0.15}))],
        M.step("L", 0.1, 0.32, dy=-0.3, lift=0.08),
        M.step("R", 0.62, 0.86, dy=0.15, lift=0.04, base=(0, 0)),
        [(0.86, {"footL.y": -0.3}), (1.0, {"footL.y": -0.15})],
    ), tags=TAGS + ("door", "impact"), desc="Lunge and slam a shoulder into a stuck door, bounce off it.",
        root=(0, -0.15, 0), extra=shake(["chest.roll", "head.yaw"], 3.0, 9.0, 0.42, 0.62, 3.0))


def _locked():
    return clip("Door_Locked_Rattle", 2.2, [
        (0.0, {}),
        (0.15, {**hand_at("R", -0.2, -0.5, HANDLE_Z), **grip("R"), "spine.pitch": 7, "chest.yaw": 8}),
        (0.25, {"armR.wrist": -20, "head.pitch": 6}),
        (0.33, {"armR.wrist": 12}),
        (0.41, {"armR.wrist": -22, "hips.y": 0.03}),
        (0.49, {"armR.wrist": 14, "hips.y": -0.02}),
        (0.57, {"armR.wrist": -18, "hips.y": 0.04}),
        (0.66, {"armR.wrist": 0, "head.pitch": -4, "head.yaw": 15, "face.browDown_L": 0.6, "face.browDown_R": 0.6,
                "face.mouthFrown_L": 0.5, "face.mouthFrown_R": 0.5}),
        (0.76, {**free("R"), **open_hand("R"), "head.yaw": -6}),
        (1.0, rest()),
    ], tags=TAGS + ("door",), desc="Try a locked door: jiggle the handle, pull, give up frustrated.",
        extra=osc("hips.y", 0.012, 6.0, 0.25, 0.6))


def _knock(bang=False):
    keys = [(0.0, {}),
            (0.15, {**hand_at("R", -0.12, -0.42, 1.42), **fist("R"), "head.pitch": -2, "armR.twist": -40})]
    t0, n = 0.25, 3
    for i in range(n):
        u = t0 + i * (0.12 if not bang else 0.14)
        keys.append((u, hand_at("R", -0.12, -0.36 if not bang else -0.3, 1.42 if not bang else 1.38)))
        keys.append((u + 0.05, {**hand_at("R", -0.12, -0.5 if not bang else -0.52, 1.42 if not bang else 1.34),
                                "chest.pitch": 3 if bang else 0}, "snap"))
    keys += [(0.78, {**free("R"), "chest.pitch": 0}), (1.0, rest())]
    name = "Door_Bang_Fist" if bang else "Door_Knock"
    return clip(name, 1.8 if not bang else 1.9, keys, tags=TAGS + ("door",),
                desc="Bang on a door with the side of the fist." if bang else "Knock three times with the knuckles.")


def _peek(t="R"):
    s = 1 if t == "R" else -1
    return clip(f"Door_Peek_{t}", 2.4, [
        (0.0, {}),
        (0.25, {"hips.x": -0.08 * s, "spine.roll": -10 * s, "chest.roll": -12 * s, "head.roll": 6 * s,
                "head.yaw": -12 * s, "hips.z": -0.04, **hand_at("L" if t == "R" else "R", 0.06 * s, -0.36, 1.2),
                **open_hand("L" if t == "R" else "R")}),
        (0.6, {"head.yaw": -25 * s, "eyes.yaw": -12 * s}),
        (0.75, {"head.yaw": -8 * s, "eyes.yaw": 0}),
        (1.0, rest()),
    ], tags=TAGS + ("door", "stealth"), desc="Lean out past a door frame to look around the corner and back.")


def _slide_open():
    return clip("Door_Slide_Open", 1.6, [
        (0.0, {}),
        (0.25, {**hand_at("R", -0.05, -0.45, 1.1), **hand_at("L", 0.25, -0.45, 1.1), **open_hand("R"),
                **open_hand("L"), "spine.pitch": 6, "chest.yaw": -8}),
        (0.62, {**hand_at("R", -0.45, -0.42, 1.1), **hand_at("L", -0.1, -0.42, 1.1), "chest.yaw": -24,
                "hips.yaw": -8, "hips.x": -0.06, "spine.roll": -4}),
        (0.75, {**free("R"), **free("L")}),
        (1.0, rest()),
    ], tags=TAGS + ("door",), desc="Slide a door to the right with both hands.")


def _double_push():
    return clip("Door_Double_Push", 1.6, M.merge(
        [(0.0, {}),
         (0.25, {**hand_at("R", -0.28, -0.5, 1.15), **hand_at("L", 0.28, -0.5, 1.15), **open_hand("R"),
                 **open_hand("L"), "spine.pitch": 8}),
         (0.52, {**hand_at("R", -0.34, -0.78, 1.15), **hand_at("L", 0.34, -0.78, 1.15), "spine.pitch": 14,
                 "hips.y": -0.18}),
         (0.68, {**free("R"), **free("L"), "hips.y": -0.3}),
         (1.0, rest(**{"hips.y": -0.4, "footL.y": -0.4, "footR.y": -0.4}))],
        M.step("R", 0.34, 0.6, dy=-0.4, lift=0.06),
        M.step("L", 0.6, 0.88, dy=-0.4, lift=0.06),
    ), tags=TAGS + ("door",), desc="Push both leaves of a double door and walk through (0.4 m).", root=(0, -0.4, 0))


def _unlock_key():
    return clip("Door_Unlock_Key", 2.0, [
        (0.0, {}),
        (0.2, {**hand_at("R", -0.16, -0.44, 0.96), "armR.curl": 40, "armR.thumb": 50, "armR.index": 0.4,
               "spine.pitch": 12, "head.pitch": 14, "hips.z": -0.03}),
        (0.4, {"armR.wrist": 0}),
        (0.55, {"armR.wrist": -55, "armR.twist": -25}),
        (0.62, {"armR.wrist": -55}),
        (0.75, {"armR.wrist": 0, "armR.twist": 0}),
        (0.85, {**free("R"), "head.pitch": 2}),
        (1.0, rest()),
    ], tags=TAGS + ("door", "key"), desc="Insert a key at lock height, turn it and draw it back.")


def _keypad():
    keys = [(0.0, {}), (0.18, {**hand_at("R", -0.3, -0.36, 1.32), "armR.curl": 60, "armR.index": 0.0,
                               "armR.thumb": 40, "head.yaw": -18, "chest.yaw": -12, "head.pitch": 6})]
    pts = [(-0.3, 1.32), (-0.34, 1.28), (-0.27, 1.25), (-0.32, 1.36)]
    u = 0.26
    for x, z in pts:
        keys.append((u, hand_at("R", x, -0.36, z)))
        keys.append((u + 0.05, hand_at("R", x, -0.42, z)))
        keys.append((u + 0.1, hand_at("R", x, -0.36, z)))
        u += 0.13
    keys += [(0.85, {**free("R"), "head.yaw": 0, "chest.yaw": 0}), (1.0, rest())]
    return clip("Door_Keypad_Code", 2.6, keys, tags=TAGS + ("door", "button"), desc="Type a four-digit code on a "
                "wall keypad to the right of a door.")


def _card_swipe():
    return clip("Door_Card_Swipe", 1.4, [
        (0.0, {}),
        (0.25, {**hand_at("R", -0.3, -0.36, 1.25), "armR.curl": 55, "armR.thumb": 60, "armR.twist": -30,
                "head.yaw": -15, "chest.yaw": -10}),
        (0.4, hand_at("R", -0.3, -0.38, 1.28)),
        (0.55, hand_at("R", -0.3, -0.38, 1.12)),
        (0.7, {**free("R"), "head.yaw": 0, "chest.yaw": 0}),
        (1.0, rest()),
    ], tags=TAGS + ("door",), desc="Swipe a key card down a reader beside a door.")


def _lever(down=True, heavy=False):
    if heavy:
        return clip("Lever_Pull_Heavy", 2.4, [
            (0.0, {}),
            (0.2, {**hand_at("R", -0.1, -0.5, 1.55), **hand_at("L", 0.08, -0.5, 1.55), **grip("R"), **grip("L"),
                   "spine.pitch": -2, "head.pitch": -10}),
            (0.35, {"hips.z": -0.05, "spine.pitch": 4}),
            (0.7, {**hand_at("R", -0.1, -0.42, 0.85), **hand_at("L", 0.08, -0.42, 0.85), "hips.z": -0.32,
                   "hips.y": 0.08, "spine.pitch": 28, "head.pitch": 8, "face.eyeSquint_L": 0.7, "face.eyeSquint_R": 0.7,
                   "face.mouthStretch_L": 0.6, "face.mouthStretch_R": 0.6}, "in"),
            (0.8, {**free("R"), **free("L")}),
            (1.0, rest()),
        ], tags=TAGS + ("lever",), desc="Hang body weight on a stiff overhead lever to drag it down with both hands.",
            extra=shake(["hips.x", "chest.roll"], 0.6, 13.0, 0.35, 0.7))
    z0, z1 = (1.3, 0.85) if down else (0.85, 1.3)
    return clip("Lever_Pull_Down" if down else "Lever_Push_Up", 1.4, [
        (0.0, {}),
        (0.22, {**hand_at("R", -0.18, -0.46, z0), **grip("R"), "spine.pitch": 6, "head.pitch": 4}),
        (0.55, {**hand_at("R", -0.18, -0.44, z1), "spine.pitch": 16 if down else 0, "hips.z": -0.08 if down else -0.02},
         "in"),
        (0.68, {**free("R"), **open_hand("R")}),
        (1.0, rest()),
    ], tags=TAGS + ("lever",), desc=("Pull a wall lever down." if down else "Push a wall lever up."))


def _button(height, name, desc):
    lean = {"Low": 26, "Mid": 6, "High": -2}[name]
    knee = {"Low": -0.18, "Mid": -0.01, "High": 0.0}[name]
    return clip(f"Button_Press_{name}", 1.1, [
        (0.0, {}),
        (0.28, {**hand_at("R", -0.14, -0.44, height), "armR.curl": 62, "armR.index": 0.0, "armR.thumb": 35,
                "spine.pitch": lean, "hips.z": knee, "head.pitch": 10 if name == "Low" else (-8 if name == "High" else 4),
                "footR.heel": 18 if name == "High" else 0, "footL.heel": 18 if name == "High" else 0}),
        (0.4, hand_at("R", -0.14, -0.5, height)),
        (0.5, hand_at("R", -0.14, -0.44, height)),
        (0.68, free("R")),
        (1.0, rest()),
    ], tags=TAGS + ("button",), desc=desc)


def _valve(loop=True):
    keys = []
    import math
    n = 8
    for i in range(n + 1):
        a = 2 * math.pi * i / n
        r = 0.18
        keys.append((i / n, {**hand_at("R", -r * math.cos(a), -0.48, 1.15 + r * math.sin(a)),
                             **hand_at("L", r * math.cos(a), -0.48, 1.15 - r * math.sin(a)),
                             **grip("R"), **grip("L"), "spine.pitch": 8, "hips.z": -0.05,
                             "chest.roll": 6 * math.sin(a), "hips.x": 0.02 * math.sin(a)}, "linear"))
    return clip("Valve_Turn_Loop", 2.4, keys, loop=True, tags=TAGS + ("valve",),
                desc="Turn a wheel valve hand over hand (loops).")


def _crank():
    import math
    keys = []
    n = 8
    for i in range(n + 1):
        a = 2 * math.pi * i / n
        keys.append((i / n, {**hand_at("R", -0.18, -0.45 - 0.16 * math.cos(a), 1.0 + 0.16 * math.sin(a)), **grip("R"),
                             "chest.yaw": 4 * math.cos(a), "spine.pitch": 8 + 4 * math.cos(a)}, "linear"))
    return clip("Crank_Turn_Loop", 1.6, keys, loop=True, tags=TAGS,
                desc="Wind a side crank with the right hand (loops).")


def _chest(open_=True):
    if open_:
        return clip("Chest_Open", 2.2, [
            (0.0, {}),
            (0.25, {"hips.z": -0.42, "hips.y": 0.08, "spine.pitch": 30, "head.pitch": 10,
                    **hand_at("R", -0.2, -0.5, 0.48), **hand_at("L", 0.2, -0.5, 0.48), **grip("R", 0.5),
                    **grip("L", 0.5)}),
            (0.55, {**hand_at("R", -0.2, -0.42, 0.95), **hand_at("L", 0.2, -0.42, 0.95), "hips.z": -0.22,
                    "spine.pitch": 12, "head.pitch": 22}),
            (0.65, {**hand_at("R", -0.2, -0.36, 1.08, w=0.4), **hand_at("L", 0.2, -0.36, 1.08, w=0.4),
                    **open_hand("R"), **open_hand("L")}),
            (0.75, {**free("R"), **free("L"), "hips.z": -0.3, "spine.pitch": 26, "head.pitch": 25,
                    "face.eyeWide_L": 0.5, "face.eyeWide_R": 0.5}),
            (1.0, {"hips.z": -0.34, "spine.pitch": 28, "head.pitch": 22, "armL.pitch": -25, "armR.pitch": -25,
                   "armL.elbow": -40, "armR.elbow": -40}),
        ], tags=TAGS + ("container",), desc="Crouch at a chest, lift its lid with both hands and look inside "
                                             "(ends crouched; follow with Search_Low or Stand_From_Crouch).")
    return clip("Chest_Close", 1.4, [
        (0.0, {"hips.z": -0.34, "spine.pitch": 28, "head.pitch": 22, "armL.pitch": -25, "armR.pitch": -25,
               "armL.elbow": -40, "armR.elbow": -40}),
        (0.3, {**hand_at("R", -0.2, -0.36, 1.08), **hand_at("L", 0.2, -0.36, 1.08), **open_hand("R"),
               **open_hand("L"), "hips.z": -0.22, "spine.pitch": 12}),
        (0.55, {**hand_at("R", -0.2, -0.5, 0.5), **hand_at("L", 0.2, -0.5, 0.5), "hips.z": -0.42, "spine.pitch": 30},
         "in"),
        (0.7, {**free("R"), **free("L")}),
        (1.0, rest()),
    ], tags=TAGS + ("container",), desc="Swing a chest lid shut from a crouch and stand.")


def _drawer(open_=True):
    y0, y1 = (-0.46, -0.24) if open_ else (-0.24, -0.46)
    return clip("Drawer_Open" if open_ else "Drawer_Close", 1.2, [
        (0.0, {}),
        (0.3, {**hand_at("R", -0.15, y0, 0.72), **grip("R", 0.6 if open_ else 0.0), "spine.pitch": 22,
               "hips.z": -0.06, "head.pitch": 14}),
        (0.6, {**hand_at("R", -0.15, y1, 0.72), "hips.y": 0.04 if open_ else -0.02}),
        (0.75, free("R")),
        (1.0, rest()),
    ], tags=TAGS + ("container",), desc="Pull a waist-high drawer open." if open_ else "Push a drawer shut.")


def _cabinet_high():
    return clip("Cabinet_Open_High", 1.4, [
        (0.0, {}),
        (0.3, {**hand_at("R", -0.05, -0.42, 1.7), **grip("R", 0.5), "head.pitch": -14, "footR.heel": 12,
               "footL.heel": 12, "hips.z": 0.015}),
        (0.6, {**hand_at("R", -0.42, -0.25, 1.68), "chest.yaw": -18, "head.yaw": -12}),
        (0.72, free("R")),
        (1.0, rest()),
    ], tags=TAGS + ("container",), desc="Swing open a wall cabinet above head height.")


def _pickup(level):
    z = {"Floor": 0.06, "Table": 0.78, "Shelf": 1.6}[level]
    if level == "Floor":
        body = {"hips.z": -0.5, "hips.y": 0.1, "spine.pitch": 32, "chest.pitch": 12, "head.pitch": 6, "footL.y": -0.15}
    elif level == "Table":
        body = {"spine.pitch": 18, "chest.pitch": 6, "head.pitch": 14, "hips.z": -0.03}
    else:
        body = {"head.pitch": -18, "footR.heel": 16, "footL.heel": 16, "hips.z": 0.018}
    return clip(f"Pickup_{level}", 1.4, [
        (0.0, {}),
        (0.38, {**body, **hand_at("R", -0.16, -0.45, z), **open_hand("R")}),
        (0.5, grip("R", 0.85)),
        (0.75, {**hand_at("R", -0.22, -0.3, 1.05), "hips.z": -0.012, "spine.pitch": 3, "chest.pitch": 0,
                "head.pitch": 10, "footL.y": 0, "footR.heel": 0, "footL.heel": 0, "hips.y": 0}),
        (1.0, {**hand_at("R", -0.24, -0.28, 1.05), "head.pitch": 6}),
    ], tags=TAGS + ("pickup",), desc=f"Pick an object up from {level.lower()} height and hold it in front.")


def _put_down(level):
    z = {"Floor": 0.06, "Table": 0.78}[level]
    body = ({"hips.z": -0.5, "hips.y": 0.1, "spine.pitch": 32, "chest.pitch": 12, "head.pitch": 6, "footL.y": -0.15}
            if level == "Floor" else {"spine.pitch": 18, "chest.pitch": 6, "head.pitch": 14, "hips.z": -0.03})
    return clip(f"Put_Down_{level}", 1.3, [
        (0.0, {**hand_at("R", -0.24, -0.28, 1.05), **grip("R", 0.85)}),
        (0.45, {**body, **hand_at("R", -0.16, -0.45, z)}),
        (0.55, open_hand("R")),
        (0.8, {**free("R"), "hips.z": -0.012, "spine.pitch": 1, "chest.pitch": 0, "head.pitch": 2, "footL.y": 0,
               "hips.y": 0}),
        (1.0, rest()),
    ], tags=TAGS + ("pickup",), desc=f"Set a held object down at {level.lower()} height.")


def _inspect():
    return clip("Inspect_Item", 3.0, [
        (0.0, {**hand_at("R", -0.12, -0.32, 1.25), **grip("R", 0.6), "head.pitch": 18}),
        (0.25, {"armR.twist": -50, "armR.wrist": -20, "head.roll": 8}),
        (0.5, {"armR.twist": 40, "armR.wrist": 25, "head.roll": -6, "head.yaw": -8}),
        (0.75, {**hand_at("R", -0.12, -0.28, 1.35), "armR.twist": 0, "armR.wrist": 0, "head.pitch": 10,
                "face.browInnerUp_L": 0.4, "face.browInnerUp_R": 0.4}),
        (1.0, {**hand_at("R", -0.12, -0.32, 1.25), "head.pitch": 18, "head.roll": 0, "head.yaw": 0}),
    ], loop=True, tags=TAGS + ("item",), desc="Turn a held item over and study it (loops).")


def _throw(over=True):
    if over:
        return clip("Throw_Overarm", 1.3, M.merge(
            [(0.0, {}),
             (0.3, {"chest.yaw": -45, "hips.yaw": -20, "spine.pitch": -8, "armR.pitch": 40, "armR.out": 80,
                    "armR.elbow": -100, "armR.twist": 60, **grip("R"), "armL.pitch": -50, "armL.out": 30,
                    "head.yaw": 30, "hips.y": 0.06}),
             (0.46, {"chest.yaw": 25, "hips.yaw": 10, "spine.pitch": 18, "armR.pitch": -70, "armR.out": 40,
                     "armR.elbow": -20, "armR.twist": 0, "armL.pitch": 20, "head.yaw": 0, "hips.y": -0.1}, "snap"),
             (0.5, open_hand("R")),
             (0.7, {"chest.yaw": 15, "spine.pitch": 10, "armR.pitch": -10, "armR.out": 20, "armR.elbow": -30}),
             (1.0, rest(**{"hips.y": -0.12, "footL.y": -0.24, "footR.y": 0.0}))],
            M.step("L", 0.2, 0.44, dy=-0.24, lift=0.05),
        ), tags=TAGS + ("throw",), desc="Wind up and throw overarm, stepping into it.", root=(0, -0.12, 0))
    return clip("Throw_Underarm", 1.2, [
        (0.0, {}),
        (0.3, {"armR.pitch": 55, "armR.elbow": -10, **grip("R"), "spine.pitch": 12, "hips.z": -0.08,
               "chest.yaw": -10}),
        (0.5, {"armR.pitch": -70, "armR.elbow": -20, "spine.pitch": 0, "hips.z": -0.01, "chest.yaw": 5,
               "footR.heel": 14}, "snap"),
        (0.54, open_hand("R")),
        (1.0, rest()),
    ], tags=TAGS + ("throw",), desc="Lob an object underarm.")


BOX = {**hand_at("R", -0.21, -0.32, 1.02), **hand_at("L", 0.21, -0.32, 1.02), **grip("R", 0.45), **grip("L", 0.45),
       "armR.twist": 30, "armL.twist": 30, "spine.pitch": -3, "chest.pitch": -2, "head.pitch": 6}


def _carry():
    return [
        clip("Carry_Box_Pickup", 1.8, [
            (0.0, {}),
            (0.4, {"hips.z": -0.46, "hips.y": 0.1, "spine.pitch": 28, "chest.pitch": 8, "head.pitch": 6,
                   **hand_at("R", -0.21, -0.42, 0.2), **hand_at("L", 0.21, -0.42, 0.2), **grip("R", 0.4),
                   **grip("L", 0.4), "armR.twist": 30, "armL.twist": 30}),
            (0.5, {"face.mouthStretch_L": 0.3, "face.mouthStretch_R": 0.3}),
            (0.85, {**BOX, "hips.z": -0.03, "hips.y": 0.0, "face.mouthStretch_L": 0, "face.mouthStretch_R": 0}, "in"),
            (1.0, {**BOX, "hips.z": -0.012}),
        ], tags=TAGS + ("carry",), desc="Squat, lift a box with both hands and hold it (lift with the legs)."),
        clip("Carry_Box_Idle", 3.0, [(0.0, BOX), (1.0, BOX)], loop=True, tags=TAGS + ("carry",),
             desc="Stand holding a box (loops).", extra=M.breathing(1.2, 2)),
        clip("Carry_Box_Walk", 1.0, [(0.0, {**BOX, "spine.pitch": -5}), (1.0, {**BOX, "spine.pitch": -5})], loop=True,
             tags=TAGS + ("carry", "locomotion"), desc="Walk carrying a box at 1.0 m/s (in place, loops).",
             extra=G.layer(G.styled(G.WALK, arms=False, stride=0.6, lean=-1.0, bob=0.03))),
        clip("Carry_Box_Drop", 1.4, [
            (0.0, BOX),
            (0.4, {**hand_at("R", -0.21, -0.42, 0.2), **hand_at("L", 0.21, -0.42, 0.2), "hips.z": -0.46, "hips.y": 0.1,
                   "spine.pitch": 28, "chest.pitch": 8}),
            (0.5, {**open_hand("R"), **open_hand("L")}),
            (0.75, {**free("R"), **free("L"), "hips.z": -0.012, "hips.y": 0, "spine.pitch": 1, "chest.pitch": 0}),
            (1.0, rest()),
        ], tags=TAGS + ("carry",), desc="Squat and set a carried box on the floor."),
    ]


def _push_pull(push=True):
    hand_y = -0.5 if push else -0.42
    base = {**hand_at("R", -0.22, hand_y, 1.15 if push else 0.95), **hand_at("L", 0.22, hand_y, 1.15 if push else 0.95),
            **(open_hand("R") if push else grip("R")), **(open_hand("L") if push else grip("L")),
            "spine.pitch": 22 if push else -8, "hips.z": -0.12, "head.pitch": -12 if push else 8,
            "face.eyeSquint_L": 0.5, "face.eyeSquint_R": 0.5, "face.mouthStretch_L": 0.5, "face.mouthStretch_R": 0.5}
    g = G.styled(G.WALK, arms=False, stride=0.34 if push else -0.3, lift=0.06, stance=0.72, bob=0.01, lean=0,
                 hips_yaw=3, chest_yaw=0, head_pitch=0, heel=30 if push else 8)

    def hold(u, v):
        v["hips.y"] += 0.1 if push else -0.06

    return clip("Push_Heavy_Loop" if push else "Pull_Heavy_Loop", 1.6, [(0.0, base), (1.0, base)], loop=True,
                tags=TAGS + ("push" if push else "pull", "locomotion"),
                desc=("Lean into a heavy crate and shove it forward with short steps (loops, 0.2 m/s)." if push else
                      "Grip a heavy object and drag it backward with short steps (loops)."),
                extra=M.combine(G.layer(g), hold))


def _ladder(up=True):
    import math

    def f(u, v):
        s = 1 if up else -1
        for side, t, off in ((1, "L", 0.0), (-1, "R", 0.5)):
            ph = (u * s + off) % 1.0
            # Hands and feet alternate rungs 0.3 m apart; the opposite hand and foot move together.
            hz = 2.05 + 0.3 * (0.5 - abs(ph - 0.5) * 2) * 1.0
            v.update(hand_at(t, 0.2 * side, -0.32, hz))
            v.update(grip(t, 0.9 if ph > 0.2 else 0.3))
            fz = 0.3 * max(0.0, math.sin(math.pi * ((ph + 0.5) % 1.0)))
            v[f"foot{t}.y"] = -0.18
            v[f"foot{t}.z"] = 0.3 + fz
            v[f"foot{t}.pitch"] = -6
        # The body hangs on the ladder above the floor: everything rises with the rung height.
        v["hips.z"] = 0.36 + 0.04 * math.sin(4 * math.pi * u)
        v["hips.y"] = 0.1
        v["spine.pitch"] = 4
        v["head.pitch"] = -6
    return clip("Ladder_Climb_Up_Loop" if up else "Ladder_Climb_Down_Loop", 1.4, [(0.0, {}), (1.0, {})], loop=True,
                tags=TAGS + ("ladder", "traversal"), extra=f, delay=False,
                desc=("Climb a ladder (rungs 0.3 m apart, one rung per half cycle, loops)." if up
                      else "Climb down a ladder (loops)."))


def _sit():
    seat = {"hips.z": -0.5, "hips.y": 0.22, "hips.pitch": -4, "spine.pitch": 6, "head.pitch": 4,
            "footL.y": -0.08, "footR.y": -0.08, "footL.x": 0.03, "footR.x": -0.03,
            "armL.pitch": -30, "armR.pitch": -30, "armL.elbow": -55, "armR.elbow": -55, "armL.out": 12, "armR.out": 12}
    return [
        clip("Sit_Chair_Down", 1.6, [
            (0.0, {}), (0.2, {"head.pitch": 10, "head.yaw": 20}), (0.35, {"head.yaw": 0}),
            (0.75, {**seat, "spine.pitch": 24, "hips.z": -0.45}, "in"), (1.0, seat)],
            tags=TAGS + ("sit",), desc="Glance back and sit down on a chair (seat height 0.46 m)."),
        clip("Sit_Chair_Idle", 5.0, [(0.0, seat), (0.5, {**seat, "head.yaw": 18, "spine.pitch": 3}), (1.0, seat)],
             loop=True, tags=TAGS + ("sit", "idle"), desc="Sit on a chair and look around (loops).",
             extra=M.breathing(1.0, 2)),
        clip("Sit_Chair_Stand", 1.4, [
            (0.0, seat), (0.35, {**seat, "spine.pitch": 32, "hips.y": 0.1, "head.pitch": -4}),
            (0.7, {"hips.z": -0.1, "hips.y": 0.02, "spine.pitch": 10}, "out"), (1.0, rest())],
            tags=TAGS + ("sit",), desc="Lean forward and stand up from a chair."),
        clip("Sit_Ground_Down", 2.0, [
            (0.0, {}),
            (0.4, {"hips.z": -0.5, "spine.pitch": 30, **hand_at("R", -0.3, 0.1, 0.05), "footL.y": -0.2,
                   "footR.y": -0.1}),
            (0.8, {"hips.z": -0.86, "hips.y": 0.18, "hips.pitch": -10, "spine.pitch": 14, "footL.y": -0.45,
                   "footR.y": -0.5, "footL.x": 0.04, "footR.x": -0.04, "footL.pitch": 35, "footR.pitch": 35,
                   **hand_at("R", -0.3, 0.25, 0.05)}),
            (1.0, {"hips.z": -0.86, "hips.y": 0.18, "hips.pitch": -10, "spine.pitch": 18, "footL.y": -0.45,
                   "footR.y": -0.5, "footL.x": 0.04, "footR.x": -0.04, "footL.pitch": 35, "footR.pitch": 35,
                   **free("R"), "armL.pitch": -35, "armR.pitch": -35, "armL.elbow": -40, "armR.elbow": -40}),
        ], tags=TAGS + ("sit",), desc="Lower yourself to sit on the ground, knees up, propped on one hand."),
    ]


def _terminal():
    def f(u, v):
        import math
        for side, t, ph in ((1, "L", 0.0), (-1, "R", 0.37)):
            tap = max(0.0, math.sin(2 * math.pi * (u * 7 + ph))) ** 4
            v.update(hand_at(t, 0.13 * side + 0.02 * math.sin(2 * math.pi * (u * 2 + ph)), -0.42, 1.02 - 0.02 * tap))
    base = {"spine.pitch": 14, "head.pitch": 16, "armL.curl": 30, "armR.curl": 30, "armL.hand": 18, "armR.hand": 18,
            "hips.z": -0.02, "head.yaw": 0}
    return clip("Terminal_Type_Loop", 3.0, [(0.0, base), (0.5, {**base, "head.yaw": 6}), (1.0, base)], loop=True,
                tags=TAGS + ("terminal",), desc="Stand at a console and type (loops).", extra=f, delay=False)


def _drink():
    return clip("Drink", 2.2, [
        (0.0, {}),
        (0.25, {**hand_at("R", -0.14, -0.28, 1.1), **grip("R", 0.6)}),
        (0.45, {**hand_at("R", -0.05, -0.14, 1.55), "head.pitch": -22, "neck.pitch": -8, "armR.twist": -40,
                "armR.wrist": -30, "face.mouthPucker": 0.5}),
        (0.7, {"head.pitch": -26}),
        (0.82, {**hand_at("R", -0.14, -0.28, 1.1), "head.pitch": 4, "neck.pitch": 1, "armR.twist": 0,
                "armR.wrist": 0, "face.mouthPucker": 0}),
        (1.0, rest(**{**hand_at("R", -0.16, -0.24, 1.05), **grip("R", 0.6)})),
    ], tags=TAGS + ("consume",), desc="Raise a bottle or cup and drink, keep it in hand.")


def _eat():
    return clip("Eat", 2.4, [
        (0.0, {}),
        (0.25, {**hand_at("R", -0.05, -0.16, 1.5), **grip("R", 0.5), "head.pitch": 8, "jaw": 12}),
        (0.38, {"jaw": 0}),
        (0.48, {"jaw": 7}), (0.56, {"jaw": 0}), (0.64, {"jaw": 7}), (0.72, {"jaw": 0}),
        (0.82, {**free("R")}),
        (1.0, rest()),
    ], tags=TAGS + ("consume",), desc="Take a bite of food held in the right hand and chew.")


def _search_low():
    crouch = {"hips.z": -0.48, "hips.y": 0.12, "spine.pitch": 36, "chest.pitch": 10, "head.pitch": 18,
              "footL.y": -0.12}
    return clip("Search_Low_Loop", 3.0, [
        (0.0, {**crouch, **hand_at("R", -0.18, -0.46, 0.3), **hand_at("L", 0.18, -0.46, 0.3)}),
        (0.25, {**hand_at("R", -0.05, -0.55, 0.22), **hand_at("L", 0.28, -0.4, 0.34), "chest.yaw": 8}),
        (0.5, {**hand_at("R", -0.3, -0.4, 0.35), **hand_at("L", 0.06, -0.56, 0.24), "chest.yaw": -8,
               "head.yaw": -10}),
        (0.75, {**hand_at("R", -0.12, -0.6, 0.25), **hand_at("L", 0.2, -0.5, 0.28), "chest.yaw": 0, "head.yaw": 6}),
        (1.0, {**crouch, **hand_at("R", -0.18, -0.46, 0.3), **hand_at("L", 0.18, -0.46, 0.3), "chest.yaw": 0,
               "head.yaw": 0}),
    ], loop=True, tags=TAGS + ("search",), desc="Crouch and rummage through a crate or the ground (loops).")


def _plant():
    return clip("Plant_Device", 2.6, [
        (0.0, {}),
        (0.3, {"hips.z": -0.5, "hips.y": 0.1, "spine.pitch": 34, "head.pitch": 14, "footL.y": -0.2,
               **hand_at("R", -0.08, -0.5, 0.08), **hand_at("L", 0.1, -0.5, 0.08), **grip("R", 0.5)}),
        (0.45, {**open_hand("R")}),
        (0.55, {**hand_at("L", 0.04, -0.5, 0.12), "armL.curl": 60, "armL.index": 0}),
        (0.62, hand_at("L", 0.04, -0.5, 0.09)),
        (0.68, hand_at("L", 0.04, -0.5, 0.12)),
        (0.8, {**free("R"), **free("L"), "hips.z": -0.012, "hips.y": 0, "spine.pitch": 1, "head.pitch": 2,
               "footL.y": 0}),
        (1.0, rest()),
    ], tags=TAGS + ("device",), desc="Kneel, place a device on the floor, press it to arm it and stand back up.")


def _switch():
    return clip("Flip_Switch", 0.9, [
        (0.0, {}),
        (0.3, {**hand_at("R", -0.3, -0.38, 1.35), "armR.curl": 50, "armR.index": 0.2, "head.yaw": -14}),
        (0.42, hand_at("R", -0.3, -0.38, 1.29)),
        (0.6, {**free("R"), "head.yaw": 0}),
        (1.0, rest()),
    ], tags=TAGS + ("button",), desc="Flick a light switch on the wall with the fingertips.")


def _read_note():
    hold = {**hand_at("R", -0.1, -0.3, 1.2), **hand_at("L", 0.1, -0.3, 1.2), **grip("R", 0.3), **grip("L", 0.3),
            "head.pitch": 20, "armR.twist": 20, "armL.twist": 20}
    return clip("Read_Note_Loop", 4.0, [(0.0, hold), (0.5, {**hold, "head.pitch": 26, "eyes.pitch": 4}),
                                        (1.0, hold)], loop=True, tags=TAGS + ("item",),
                desc="Hold a note in both hands and read it (loops).", extra=M.breathing(0.8, 3))


def _phone():
    hold = {**hand_at("R", -0.13, -0.08, 1.62), **grip("R", 0.6), "head.roll": 6, "armR.twist": -30}
    return clip("Phone_Call_Loop", 4.0, [(0.0, hold), (0.3, {**hold, "head.yaw": 10, "jaw": 6}),
                                         (0.5, {**hold, "jaw": 0, "head.yaw": -6}), (0.7, {**hold, "jaw": 5}),
                                         (1.0, hold)], loop=True, tags=TAGS + ("item",),
                desc="Hold a phone to the right ear and talk (loops).", extra=M.breathing(1.0, 2))


def clips():
    out = []
    for t in ("R", "L"):
        out += [_door_push(t), _door_pull(t), _door_close_push(t), _door_close_pull(t), _peek(t)]
    out += [_kick_door(), _shoulder_bash(), _locked(), _knock(), _knock(True), _slide_open(),
            mirrored(_slide_open(), "Door_Slide_Open_Left", "Slide a door to the left with both hands."),
            _double_push(), _unlock_key(), _keypad(), _card_swipe(),
            _lever(True), _lever(False), _lever(True, True),
            _button(0.62, "Low", "Bend and press a low button (0.6 m)."),
            _button(1.2, "Mid", "Press a button at chest height (1.2 m)."),
            _button(1.75, "High", "Reach up on tiptoes and press a high button (1.75 m)."),
            _valve(), _crank(), _chest(True), _chest(False), _drawer(True), _drawer(False), _cabinet_high(),
            _pickup("Floor"), _pickup("Table"), _pickup("Shelf"), _put_down("Floor"), _put_down("Table"),
            _inspect(), _throw(True), _throw(False)]
    out += _carry()
    out += [_push_pull(True), _push_pull(False), _ladder(True), _ladder(False)]
    out += _sit()
    out += [_terminal(), _drink(), _eat(), _search_low(), _plant(), _switch(), _read_note(), _phone()]
    return out


PACK = {
    "id": "anim_interaction",
    "name": "Doors and Interaction",
    "category": "Animation",
    "description": "Doors (push, pull, close, kick, bash, locked, knock, peek, sliding, double, key, keypad, card), "
                   "levers, buttons at three heights, valves, cranks, chests, drawers, cabinets, pick up and put down "
                   "at three heights, throws, carrying, pushing and pulling heavy objects, ladders, sitting, terminals, "
                   "eating, drinking and more. Hands are IK-pinned to the props they touch.",
    "tags": ["door", "interaction", "use", "pickup", "carry", "ladder", "sit", "lever", "button"],
}
