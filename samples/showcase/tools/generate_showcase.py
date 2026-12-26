#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Builds the Foundry showcase sample from a fresh Gamut 3D template project.

    gamut new /tmp/showcase_template --template 3d
    python3 samples/showcase/tools/generate_showcase.py /tmp/showcase_template samples/showcase

The Foundry is the scene on the front page of the README: the template's robot (the Mannequin M
starter character) standing in a sci-fi hangar, with a glowing reactor door at the far end,
volumetric light, emissive trim, reflective metal floors, crates and hovering drones. Everything
is built from engine primitives, the CC0 starter materials and a handful of emissive materials,
so the whole sample is generated and needs no external art.

Copies the template's art with its .meta files (asset UUIDs stay stable), reuses the template's
Player, robot, follow camera and HUD scripts, and writes gamut.project, scenes/main.vscene and the
materials. UUIDs are derived from names (uuid5), so regenerating produces identical files.
"""
import copy
import json
import math
import shutil
import sys
import uuid
from pathlib import Path

NS = uuid.UUID("6a1d3c9e-2f4b-4d8a-9c7e-5b0f1e2d3c4a")
STARTER = {"metal": "d6b9a1f0-0f5e-4c6e-8d55-0b8f5f3e9a11", "crate": None, "paving": "126386bf-b6d7-49b8-a925-f68faa031016"}


def uid(name):
    return str(uuid.uuid5(NS, name))


def quat_y(deg):
    r = math.radians(deg) / 2
    return [0, math.sin(r), 0, math.cos(r)]


def quat_x(deg):
    r = math.radians(deg) / 2
    return [math.sin(r), 0, 0, math.cos(r)]


def quat_mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return [aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz]


def transform(pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0, 1)):
    return {"position": list(pos), "rotation": list(rot), "scale": list(scale)}


class Scene:
    def __init__(self):
        self.entities = []

    def add(self, name, components, parent=None):
        e = {"uuid": uid(name), "name": name.split("#")[0], "components": components}
        if parent:
            e["parent"] = parent
        self.entities.append(e)
        return e["uuid"]

    def mesh(self, name, primitive, pos, scale, material=None, color=(1, 1, 1), metallic=0.0, roughness=0.6,
             rot=(0, 0, 0, 1), shadows=True, parent=None, collide=False):
        m = {"primitive": primitive, "base_color": list(color) + [1], "metallic": metallic,
             "roughness": roughness, "cast_shadows": shadows, "visible": True}
        if material:
            m["material"] = material
        comps = {"MeshRenderer": m, "Transform": transform(pos, scale, rot)}
        if collide:
            comps["Collider"] = {"shape": "box" if primitive in ("cube", "plane") else "cylinder", "size": [1, 1, 1],
                                 "radius": 0.5, "height": 1, "offset": [0, 0, 0], "friction": 0.5, "restitution": 0,
                                 "is_trigger": False, "layer": 0, "mask": 65535}
            if primitive == "plane":
                comps["Collider"]["size"] = [1, 0.2, 1]
                comps["Collider"]["offset"] = [0, -0.1, 0]
            comps["RigidBody"] = {"type": "static", "mass": 1, "linear_damping": 0.05, "angular_damping": 0.05,
                                  "gravity_scale": 1, "continuous": False, "lock_rotation": False,
                                  "start_awake": True, "linear_velocity": [0, 0, 0], "angular_velocity": [0, 0, 0]}
        return self.add(name, comps, parent)

    def light(self, name, kind, pos, color, intensity, rng, rot=(0, 0, 0, 1), shadows=False, **extra):
        l = {"type": kind, "color": list(color) + [1], "intensity": intensity, "range": rng, "shadows": shadows}
        l.update(extra)
        return self.add(name, {"Light": l, "Transform": transform(pos, (1, 1, 1), rot)})


def material(path, color, metallic, roughness, emissive=(0, 0, 0), strength=1.0, base=None):
    m = {"gamut_material": 1, "base_color": list(color) + [1], "base_color_texture": None, "metallic": metallic,
         "roughness": roughness, "metallic_roughness_texture": None, "normal_texture": None, "normal_scale": 1,
         "emissive": list(emissive), "emissive_strength": strength, "emissive_texture": None, "alpha_cutoff": 0,
         "uv_scale": [1, 1], "uv_offset": [0, 0], "filter": "linear", "unlit": False, "double_sided": False,
         "shader": None, "shader_params": [], "vertex_alpha": "opacity", "coverage_response": 1, "blend": "opaque"}
    if base:
        m.update(base)
    path.write_text(json.dumps(m, indent=2) + "\n")
    meta = path.with_name(path.name + ".meta")
    meta.write_text(json.dumps({"gamut_meta": 1, "uuid": uid("material/" + path.name), "importer": ""}, indent=2) + "\n")
    return uid("material/" + path.name)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    template, out = Path(sys.argv[1]), Path(sys.argv[2])
    tscene = json.loads((template / "scenes/main.vscene").read_text())
    by_name = {}
    for e in tscene["entities"]:
        by_name.setdefault(e["name"], e)

    # Art: copy everything the template ships except its level (scenes, the lightmap) and README.
    if (out / "assets").exists():
        shutil.rmtree(out / "assets")
    shutil.copytree(template / "assets", out / "assets")
    for f in ("gamut.d.luau",):
        if (template / f).exists():
            shutil.copy2(template / f, out / f)
    metal_meta = json.loads((template / "assets/materials/starter/metal.vmat.meta").read_text())
    STARTER["metal"] = metal_meta["uuid"]
    crate_meta = json.loads((template / "assets/materials/starter/crate.vmat.meta").read_text())
    STARTER["crate"] = crate_meta["uuid"]
    metal = json.loads((template / "assets/materials/starter/metal.vmat").read_text())

    mats = out / "assets/materials"
    # Textured metal variants: the starter metal's PBR maps, tinted.
    tex = {k: metal[k] for k in ("base_color_texture", "metallic_roughness_texture", "normal_texture",
                                 "triplanar", "triplanar_sharpness", "occlusion_strength")}
    floor = material(mats / "foundry_floor.vmat", (0.16, 0.17, 0.19), 1, 0.42, base={**tex, "metallic_roughness_texture": None, "uv_scale": [0.5, 0.5]})
    panel = material(mats / "foundry_panel.vmat", (0.16, 0.17, 0.20), 1, 0.7, base={**tex, "uv_scale": [0.8, 0.8]})
    trim = material(mats / "foundry_trim.vmat", (0.62, 0.64, 0.68), 1, 0.3, base={**tex, "uv_scale": [2, 2]})
    amber = material(mats / "glow_amber.vmat", (1.0, 0.55, 0.15), 0, 0.4, (1.0, 0.52, 0.12), 14)
    cyan = material(mats / "glow_cyan.vmat", (0.2, 0.8, 1.0), 0, 0.4, (0.15, 0.75, 1.0), 10)
    reactor = material(mats / "glow_reactor.vmat", (1.0, 0.7, 0.35), 0, 0.5, (1.0, 0.62, 0.25), 30)
    paint = material(mats / "robot_paint.vmat", (0.92, 0.30, 0.05), 0.4, 0.38)
    dark = material(mats / "foundry_dark.vmat", (0.05, 0.05, 0.06), 0.8, 0.45)

    s = Scene()
    cam = copy.deepcopy(by_name["Main Camera"])
    cam["components"]["Transform"] = transform((1.25, 1.05, 4.6), (1, 1, 1),
                                               quat_mul(quat_y(12), quat_x(1)))
    cam["components"]["Camera"]["fov_y"] = 52
    cam["components"]["Camera"]["far"] = 200
    # The follow camera script would swing behind the player; the showcase holds a framed shot.
    cam["components"].pop("Script", None)
    s.entities.append(cam)

    env = copy.deepcopy(by_name["Environment"])
    ec = env["components"]["Environment"]
    ec.update({"draw_sky": False, "clear_color": [0.01, 0.012, 0.016, 1], "ambient_intensity": 0.08,
               "sky_zenith": [0.02, 0.025, 0.035, 1], "sky_horizon": [0.05, 0.05, 0.06, 1], "ground": [0.02, 0.02, 0.02, 1],
               "exposure": 1.0, "tonemapper": "aces", "bloom_intensity": 0.12, "bloom_threshold": 1.0,
               "vignette": 0.35, "contrast": 1.08, "saturation": 1.05, "chromatic_aberration": 0.15,
               "ao_intensity": 1.2, "ao_radius": 0.8, "shadow_distance": 40, "environment_intensity": 0.25,
               "fog": "exponential_squared", "fog_color": [0.08, 0.06, 0.05, 1], "fog_density": 0.006,
               "fog_from_sky": False, "fog_start": 4, "fog_end": 120,
               "volumetric_fog": True, "volumetric_density": 0.022, "volumetric_height": 9,
               "volumetric_falloff": 0.15, "volumetric_albedo": [1, 0.95, 0.9], "volumetric_anisotropy": 0.55,
               "volumetric_distance": 60, "volumetric_sun": 1, "volumetric_ambient": 0.02,
               "volumetric_local_lights": 1.0, "volumetric_noise": 0.35})
    ec.pop("lightmap", None)
    s.entities.append(env)

    # Key light: a narrow sun through the roof slots, mostly for volumetric shafts.
    s.light("Roof Sun", "directional", (0, 20, 0), (1.0, 0.86, 0.7), 2.2,
            10, quat_mul(quat_y(-35), quat_x(-62)), shadows=True)

    W, L, H = 7.0, 40.0, 7.5  # half width, length, height of the hall
    s.mesh("Floor", "plane", (0, 0, -L / 2 + 6), (2 * W, 1, L), floor, roughness=0.55, collide=True)
    # Floor inlays: cyan light lanes either side of the walkway, amber hazard strips at the door.
    for side in (-1, 1):
        s.mesh(f"Lane#{side}", "cube", (side * 2.2, 0.01, -L / 2 + 6), (0.08, 0.02, L - 2), cyan, shadows=False)
        s.mesh(f"Gutter#{side}", "cube", (side * (W - 0.6), 0.04, -L / 2 + 6), (1.2, 0.08, L), dark)
    for i in range(14):
        s.mesh(f"Hazard#{i}", "cube", (-3.25 + i * 0.5, 0.012, -L + 8.5), (0.22, 0.02, 0.9), amber, shadows=False,
               rot=quat_y(30))

    # Walls: bays of dark panels between metal ribs, a lit window strip high up.
    z0 = 6.0
    bay = 4.0
    n = int(L / bay)
    for i in range(n + 1):
        z = z0 - i * bay
        for side in (-1, 1):
            x = side * W
            s.mesh(f"Rib#{i}{side}", "cube", (x - side * 0.35, H / 2, z), (0.7, H, 0.6), trim, metallic=1, roughness=0.3)
            s.mesh(f"RibFoot#{i}{side}", "cube", (x - side * 0.6, 0.45, z), (1.2, 0.9, 0.9), panel)
            s.mesh(f"RibLight#{i}{side}", "cube", (x - side * 0.71, 3.2, z), (0.04, 1.6, 0.12), cyan, shadows=False)
            # Ceiling beam
            if side == 1:
                s.mesh(f"Beam#{i}", "cube", (0, H, z), (2 * W, 0.6, 0.5), trim)
            if i < n:
                zc = z - bay / 2
                s.mesh(f"Panel#{i}{side}", "cube", (x, H / 2, zc), (0.3, H, bay), panel)
                s.mesh(f"Window#{i}{side}", "cube", (x - side * 0.16, H - 1.3, zc), (0.02, 0.5, bay - 1.0), amber,
                       shadows=False)
                s.mesh(f"Vent#{i}{side}", "cube", (x - side * 0.2, 1.6, zc), (0.12, 1.1, bay - 1.6), dark)
    # Roof with light slots between the beams.
    for i in range(n):
        z = z0 - i * bay - bay / 2
        for side in (-1, 1):
            s.mesh(f"Roof#{i}{side}", "cube", (side * (W - 2.25), H + 0.35, z), (4.5, 0.3, bay), panel)

    # The reactor door at the far end: frame, glowing core, and the light it throws.
    zd = z0 - L
    s.mesh("Back Wall", "cube", (0, H / 2, zd - 0.3), (2 * W, H, 0.6), panel)
    s.mesh("Door Glow", "cube", (0, 2.6, zd + 0.02), (4.4, 5.2, 0.1), reactor, shadows=False)
    for side in (-1, 1):
        s.mesh(f"Door Frame#{side}", "cube", (side * 2.6, 2.8, zd + 0.3), (0.8, 5.6, 0.8), trim)
        s.mesh(f"Door Stripe#{side}", "cube", (side * 2.2, 2.8, zd + 0.72), (0.06, 5.0, 0.04), amber, shadows=False)
    s.mesh("Door Lintel", "cube", (0, 5.9, zd + 0.3), (6.0, 0.8, 0.8), trim)
    s.light("Reactor Light", "spot", (0, 3.0, zd + 1.0), (1.0, 0.6, 0.28), 900, 60, quat_y(0), shadows=True,
            inner_angle=30, outer_angle=60)
    s.light("Reactor Fill", "point", (0, 2.5, zd + 3), (1.0, 0.55, 0.22), 60, 18)

    # Overhead lamps down the hall: warm spots with volumetric cones.
    for i in range(1, n, 2):
        z = z0 - i * bay
        s.mesh(f"Lamp#{i}", "cylinder", (0, H - 0.5, z), (0.9, 0.18, 0.9), trim)
        s.mesh(f"Lamp Lens#{i}", "cylinder", (0, H - 0.6, z), (0.7, 0.04, 0.7), amber, shadows=False)
        s.light(f"Lamp Light#{i}", "spot", (0, H - 0.7, z), (1.0, 0.78, 0.55), 260, 16, quat_x(-90),
                shadows=i < 6, inner_angle=22, outer_angle=40)
    # Cyan accent fill along the ribs.
    for i in range(0, n, 2):
        for side in (-1, 1):
            s.light(f"Rib Fill#{i}{side}", "point", (side * (W - 1.2), 3.2, z0 - i * bay), (0.2, 0.7, 1.0), 6, 5)

    # Props: crates and canisters near the camera, a robot work stand, pipes.
    crate = STARTER["crate"]
    for k, (x, y, z, sz, r) in enumerate([(-4.4, 0.6, 1.2, 1.2, 12), (-4.6, 0.6, -0.3, 1.2, -6), (-4.5, 1.8, 0.5, 1.2, 25),
                                          (4.6, 0.5, -6.5, 1.0, 8), (4.2, 0.5, -8.0, 1.0, -15), (-4.8, 0.45, -14, 0.9, 40)]):
        s.mesh(f"Crate#{k}", "cube", (x, y, z), (sz, sz, sz), crate, rot=quat_y(r), collide=True)
    for k, (x, z) in enumerate([(3.6, 2.0), (4.3, 1.5), (3.9, 0.7), (-4.0, -10.5), (-3.4, -11.2)]):
        s.mesh(f"Canister#{k}", "cylinder", (x, 0.6, z), (0.55, 1.2, 0.55), paint, metallic=0.6, roughness=0.35)
        s.mesh(f"Canister Band#{k}", "cylinder", (x, 0.95, z), (0.58, 0.06, 0.58), cyan, shadows=False)
    for side in (-1, 1):
        for j, y in enumerate((5.2, 5.6)):
            s.mesh(f"Pipe#{side}{j}", "cylinder", (side * (W - 1.0), y, z0 - L / 2), (0.25, L, 0.25), trim,
                   rot=quat_x(90))

    # Hovering drones with a cyan eye, softly lit.
    for k, (x, y, z) in enumerate([(-1.6, 3.1, -6.0), (2.3, 3.8, -12.0), (-0.6, 4.2, -20.0)]):
        root = s.add(f"Drone#{k}", {"Transform": transform((x, y, z)), "Oscillator": {
            "amplitude": [0, 0.15, 0], "frequency": 0.35 + 0.1 * k, "phase": k * 1.3}})
        s.mesh(f"Drone Body#{k}", "sphere", (0, 0, 0), (0.6, 0.45, 0.6), trim, metallic=1, roughness=0.25, parent=root)
        s.mesh(f"Drone Eye#{k}", "sphere", (0, -0.02, 0.27), (0.18, 0.18, 0.08), cyan, shadows=False, parent=root)
        s.mesh(f"Drone Ring#{k}", "cylinder", (0, 0, 0), (0.9, 0.04, 0.9), cyan, shadows=False, parent=root)
        s.light(f"Drone Light#{k}", "point", (x, y - 0.3, z + 0.3), (0.25, 0.75, 1.0), 5, 4)

    # The robot: the template's player character, standing on the walkway looking at the door.
    keep = set()
    player = by_name["Player"]
    keep.add(player["uuid"])
    ids = {e["uuid"]: e for e in tscene["entities"]}
    children = {}
    for e in tscene["entities"]:
        children.setdefault(e.get("parent"), []).append(e)

    def subtree(root):
        out_ = [root]
        for c in children.get(root["uuid"], []):
            out_ += subtree(c)
        return out_

    robot_tree = [copy.deepcopy(e) for e in subtree(player)]
    robot_tree[0]["components"]["Transform"] = transform((-0.55, 0.0, 1.9), (1, 1, 1), quat_y(205))
    for e in robot_tree:
        mr = e["components"].get("MeshRenderer")
        if mr and "SkinnedMesh" in e["components"]:
            mr["base_color"] = [0.86, 0.88, 0.92, 1]
            mr["metallic"] = 0.85
            mr["roughness"] = 0.28
        anim = e["components"].get("Animator")
        if anim:
            anim["clip"] = "Idle"
    s.entities += robot_tree
    # Robot armour, parented to the animated bones so it moves with every clip.
    bone = {}
    for e in robot_tree:
        bone.setdefault(e["name"], e["uuid"])
    armour = [
        ("Backpack", "Chest", "cube", (0, 0.17, -0.16), (0.28, 0.32, 0.13), paint, (0, 0, 0, 1)),
        ("Backpack Frame", "Chest", "cube", (0, 0.17, -0.23), (0.22, 0.25, 0.03), trim, (0, 0, 0, 1)),
        ("Backpack Core", "Chest", "cylinder", (0, 0.18, -0.245), (0.1, 0.03, 0.1), cyan, quat_x(90)),
        ("Exhaust L", "Chest", "cylinder", (-0.12, -0.04, -0.2), (0.06, 0.12, 0.06), dark, (0, 0, 0, 1)),
        ("Exhaust R", "Chest", "cylinder", (0.12, -0.04, -0.2), (0.06, 0.12, 0.06), dark, (0, 0, 0, 1)),
        ("Chest Plate", "Chest", "cube", (0, 0.18, 0.1), (0.3, 0.22, 0.06), paint, (0, 0, 0, 1)),
        ("Chest Light", "Chest", "cube", (0, 0.2, 0.135), (0.12, 0.03, 0.01), cyan, (0, 0, 0, 1)),
        ("Pad L", "UpperArm.L", "sphere", (0, 0.04, 0), (0.17, 0.15, 0.17), paint, (0, 0, 0, 1)),
        ("Pad R", "UpperArm.R", "sphere", (0, 0.04, 0), (0.17, 0.15, 0.17), paint, (0, 0, 0, 1)),
        ("Visor", "Head", "cube", (0, 0.085, 0.1), (0.17, 0.045, 0.05), cyan, (0, 0, 0, 1)),
        ("Ear L", "Head", "cylinder", (-0.105, 0.08, 0), (0.07, 0.04, 0.07), paint, (0, 0, 0.7071, 0.7071)),
        ("Ear R", "Head", "cylinder", (0.105, 0.08, 0), (0.07, 0.04, 0.07), paint, (0, 0, 0.7071, 0.7071)),
        ("Antenna", "Head", "cylinder", (0.07, 0.25, -0.03), (0.012, 0.16, 0.012), trim, (0, 0, 0, 1)),
        ("Antenna Tip", "Head", "sphere", (0.07, 0.335, -0.03), (0.03, 0.03, 0.03), amber, (0, 0, 0, 1)),
        ("Knee L", "LowerLeg.L", "sphere", (0, 0.02, 0.05), (0.12, 0.12, 0.08), paint, (0, 0, 0, 1)),
        ("Knee R", "LowerLeg.R", "sphere", (0, 0.02, 0.05), (0.12, 0.12, 0.08), paint, (0, 0, 0, 1)),
    ]
    for name, b, prim, pos, size, mat, rot in armour:
        if b in bone:
            glow = mat in (cyan, amber)
            s.mesh("Robot " + name, prim, pos, size, mat, metallic=0.0 if glow else 0.6, roughness=0.35, rot=rot,
                   shadows=not glow, parent=bone[b])
    s.light("Robot Core Light", "point", (-0.55, 1.3, 1.55), (0.2, 0.75, 1.0), 4, 2.5)
    s.light("Robot Rim", "spot", (-1.5, 3.2, -1.8), (0.35, 0.8, 1.0), 120, 10,
            quat_mul(quat_y(-150), quat_x(-35)), shadows=False, inner_angle=20, outer_angle=40)
    s.light("Robot Key", "spot", (1.8, 2.6, 2.6), (1.0, 0.85, 0.7), 60, 6,
            quat_mul(quat_y(55), quat_x(-40)), shadows=True, inner_angle=18, outer_angle=36)

    (out / "scenes").mkdir(parents=True, exist_ok=True)
    scene = {"format": "gamut.scene", "version": 1, "name": "Foundry", "entities": s.entities}
    (out / "scenes/main.vscene").write_text(json.dumps(scene, indent=2) + "\n")

    project = json.loads((template / "gamut.project").read_text())
    project["name"] = "Foundry"
    project.pop("template", None)
    project["window"] = {"width": 1920, "height": 1080, "vsync": True}
    project["rendering"] = {"quality": "ultra"}
    (out / "gamut.project").write_text(json.dumps(project, indent=2) + "\n")
    pruned = prune_unused_assets(out)
    print(f"wrote {len(s.entities)} entities to {out / 'scenes/main.vscene'}; pruned {pruned} unused assets")


def prune_unused_assets(out):
    """Removes template assets nothing references by UUID or path (repeats until stable).

    Scripts and string tables are kept: scripts load each other by name at run time."""
    binary = (".jpg", ".png", ".hdr", ".glb", ".wav", ".ktx2")
    texts = {}
    for f in out.rglob("*"):
        if f.is_file() and f.suffix.lower() not in binary:
            texts[f] = f.read_text(errors="ignore")
    metas = {}
    for m in (out / "assets").rglob("*.meta"):
        try:
            metas[m.with_suffix("")] = json.loads(m.read_text()).get("uuid")
        except ValueError:
            pass
    removed = set()
    changed = True
    while changed:
        changed = False
        for asset, u in metas.items():
            if asset in removed or not u or asset.suffix in (".luau", ".vstrings"):
                continue
            rel = asset.relative_to(out / "assets").as_posix()
            meta = asset.with_name(asset.name + ".meta")
            used = any(f not in removed and f not in (asset, meta) and (u in t or rel in t) for f, t in texts.items())
            if not used:
                removed.update((asset, meta))
                changed = True
    for f in removed:
        f.unlink(missing_ok=True)
    return len(removed) // 2


if __name__ == "__main__":
    main()
