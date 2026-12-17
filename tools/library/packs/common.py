# SPDX-License-Identifier: Apache-2.0
"""Shared clip record and helpers for the library animation packs (ADR-0279)."""
from __future__ import annotations

import math
from dataclasses import dataclass, field

import gait as G
import motion as M
from motion import rest  # noqa: F401  (re-exported for packs)


@dataclass
class ClipDef:
    name: str
    seconds: float
    motion: M.Motion
    loop: bool = False
    tags: tuple = ()
    description: str = ""
    root_motion: tuple = (0.0, 0.0, 0.0)  # authoring metres travelled by the Hips over the clip
    layer: str = "Full"


def clip(name, seconds, keys, loop=False, tags=(), desc="", base=None, extra=None, mirror=False, root=(0, 0, 0),
         delay=True, layer="Full"):
    return ClipDef(name, seconds, M.Motion(keys, base=base, loop=loop, extra=extra, delay=delay, mirror=mirror),
                   loop, tuple(tags), desc, tuple(root), layer)


def mirrored(c: ClipDef, name: str, desc: str | None = None) -> ClipDef:
    m = c.motion
    mm = M.Motion([], base=None, loop=m.loop)
    mm.base, mm.curves, mm.extra, mm.delay, mm.loop = m.base, m.curves, m.extra, m.delay, m.loop
    mm.mirror = not m.mirror
    rx, ry, rz = c.root_motion
    return ClipDef(name, c.seconds, mm, c.loop, c.tags, desc or c.description, (-rx, ry, rz), c.layer)


def grip(t, amount=1.0):
    """Closed hand around a handle or bar."""
    return {f"arm{t}.curl": 14 + 58 * amount, f"arm{t}.thumb": 20 + 40 * amount}


def open_hand(t):
    return {f"arm{t}.curl": 6.0, f"arm{t}.thumb": 6.0, f"arm{t}.spread": 6.0}


def fist(t):
    return {f"arm{t}.curl": 88.0, f"arm{t}.thumb": 55.0}


def hand_at(t, x, y, z, w=1.0, **extra):
    d = {f"hand{t}.ik": w, f"hand{t}.x": x, f"hand{t}.y": y, f"hand{t}.z": z}
    d.update(extra)
    return d


def free(t):
    return {f"hand{t}.ik": 0.0}


def lift_feet(w=0.0):
    """Feet follow the keyed leg angles instead of the ground (airborne, kicking, lying)."""
    return {"footL.ik": w, "footR.ik": w}


def walk_layer(gait=G.WALK, **kw):
    return G.layer(G.styled(gait, **kw) if kw else gait)


def osc(channel, amp, freq, start=0.0, end=1.0, decay=0.0, phase=0.0):
    """Procedural oscillation on one channel between start and end (fractions of the clip)."""
    def f(u, v):
        if start <= u <= end:
            k = (u - start) / max(1e-6, end - start)
            env = math.sin(math.pi * min(1.0, k * 4)) if k < 0.25 else 1.0
            env *= math.exp(-decay * k) * (1 - max(0.0, (k - 0.85) / 0.15))
            v[channel] = v.get(channel, 0.0) + amp * env * math.sin(2 * math.pi * freq * (u - start) + phase)
    return f


def shake(channels, amp, freq=11.0, start=0.0, end=1.0, decay=0.0):
    fs = [osc(c, amp * (1.0 if i % 2 == 0 else 0.7), freq * (1 + 0.13 * i), start, end, decay, phase=i * 1.3)
          for i, c in enumerate(channels)]
    return M.combine(*fs)


def settle(channel, amp, start, freq=2.2, decay=4.0):
    """Damped follow-through after an impact at `start`."""
    def f(u, v):
        if u >= start:
            k = u - start
            v[channel] = v.get(channel, 0.0) + amp * math.exp(-decay * k * 3) * math.sin(2 * math.pi * freq * k * 3)
    return f
