#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Builds the Monument sample: the Gamut mark as a steel sculpture standing in a still lake at
the end of the day.

    python3 samples/monument/tools/generate_monument.py samples/monument

It is the scene in the README screenshot, and it is meant to show off the outdoor renderer in one
frame: physical sky and volumetric clouds, a low sun through volumetric fog, water with
reflections and refraction, polished metal, scanned stone and rock, and shadows at a distance.

The sculpture is extruded from the same construction as the logo (tools/brand/build.py). Rocks come
from library/props, ground materials from the reference scenes' CC0 textures. UUIDs are derived
from names, so regenerating writes identical files.

Needs numpy, shapely, trimesh and mapbox-earcut.
"""
import json
import math
import shutil
import sys
import uuid
from pathlib import Path

import numpy as np
import trimesh

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools/brand"))
import build as brand  # noqa: E402

NS = uuid.UUID("3f6b2c1a-8e4d-4b7a-9c2e-6d1f0a5b8c37")


def uid(name):
    return str(uuid.uuid5(NS, name))


def quat(yaw=0.0, pitch=0.0, roll=0.0):
    """Yaw about Y, then pitch about X, then roll about Z (degrees)."""
    def axis(ax, deg):
        h = math.radians(deg) / 2
        q = [0.0, 0.0, 0.0, math.cos(h)]
        q["xyz".index(ax)] = math.sin(h)
        return q

    def mul(a, b):
        ax, ay, az, aw = a
        bx, by, bz, bw = b
        return [aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
                aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz]

    return mul(mul(axis("y", yaw), axis("x", pitch)), axis("z", roll))


def tf(pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0, 1)):
    return {"position": [round(v, 4) for v in pos], "rotation": [round(v, 7) for v in rot],
            "scale": [round(v, 4) for v in scale]}


def write_json(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=2) + "\n")


def meta(path, importer, settings=None, key=None):
    m = {"gamut_meta": 1, "uuid": uid(key or path.name), "importer": importer}
    if settings:
        m["settings"] = settings
    write_json(path.with_name(path.name + ".meta"), m)
    return m["uuid"]


def material(out, name, color, metallic, roughness, textures=None, uv=(1, 1), normal_scale=1.0):
    m = {"gamut_material": 1, "base_color": list(color) + [1], "base_color_texture": None,
         "metallic": metallic, "roughness": roughness, "metallic_roughness_texture": None,
         "normal_texture": None, "normal_scale": normal_scale, "emissive": [0, 0, 0], "emissive_strength": 1.0,
         "emissive_texture": None, "alpha_cutoff": 0, "uv_scale": list(uv), "uv_offset": [0, 0],
         "filter": "linear", "unlit": False, "double_sided": False, "vertex_alpha": "opacity",
         "coverage_response": 1, "blend": "opaque", "occlusion_strength": 1}
    if textures:
        m.update(textures)
    path = out / "assets/materials" / f"{name}.vmat"
    write_json(path, m)
    return meta(path, "", key="material/" + name)


def sculpture(out):
    """The mark, 9 m across and 0.7 m deep, as a GLB with smooth sides and flat faces."""
    mark = brand.Mark()
    s = 0.01                          # mark units to metres: radius 450 -> 4.5 m
    depth = 0.7
    parts = []
    for poly in getattr(mark.geom, "geoms", [mark.geom]):
        poly = poly.simplify(0.15)
        m = trimesh.creation.extrude_polygon(poly, depth / s)
        parts.append(m)
    mesh = trimesh.util.concatenate(parts)
    mesh.apply_translation([0, 0, -depth / s / 2])
    mesh.apply_scale(s)
    mesh.apply_transform(trimesh.transformations.reflection_matrix([0, 0, 0], [0, 1, 0]))  # y down -> up
    mesh.fix_normals()
    mesh = trimesh.graph.smooth_shade(mesh, angle=math.radians(35))
    path = out / "assets/models/gamut_sculpture.glb"
    path.parent.mkdir(parents=True, exist_ok=True)
    mesh.export(path)
    return meta(path, "gltf", {"texture_compression": "auto", "rgba8_max_size": 256}, key="model/sculpture")


class Scene:
    def __init__(self):
        self.entities = []

    def add(self, name, comps, parent=None):
        e = {"uuid": uid("entity/" + name), "name": name.split("#")[0], "components": comps}
        if parent:
            e["parent"] = parent
        self.entities.append(e)
        return e["uuid"]

    def mesh(self, name, pos, scale=(1, 1, 1), rot=(0, 0, 0, 1), primitive=None, mesh=None, material=None,
             color=(1, 1, 1), metallic=0.0, roughness=0.6, shadows=True, parent=None):
        m = {"base_color": list(color) + [1], "metallic": metallic, "roughness": roughness,
             "cast_shadows": shadows, "visible": True}
        if primitive:
            m["primitive"] = primitive
        if mesh:
            m["mesh"] = mesh
            m["mesh_index"] = 0
        if material:
            m["material"] = material
        return self.add(name, {"MeshRenderer": m, "Transform": tf(pos, scale, rot)}, parent)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = Path(sys.argv[1])
    for d in ("assets", "scenes"):
        if (out / d).exists():
            shutil.rmtree(out / d)

    # Textures: the CC0 scans the reference scenes already ship.
    ref = ROOT / "samples/reference_scenes/assets/textures"
    tex = {}
    for f in sorted(ref.glob("*.jpg")):
        if f.stem.split("_")[0] in ("paving", "rock"):
            dst = out / "assets/textures" / f.name
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(f, dst)
            shutil.copyfile(f.with_name(f.name + ".meta"), dst.with_name(dst.name + ".meta"))
            tex[f.stem] = json.loads(f.with_name(f.name + ".meta").read_text())["uuid"]

    def scanned(kind):
        return {"base_color_texture": tex[f"{kind}_color"], "metallic_roughness_texture": tex[f"{kind}_orm"],
                "normal_texture": tex[f"{kind}_normal"]}

    steel = material(out, "brushed_steel", (0.62, 0.63, 0.65), 1.0, 0.26)
    plinth = material(out, "plinth_stone", (0.42, 0.41, 0.40), 1.0, 1.0, scanned("rock"), (3, 1))
    paving = material(out, "paving", (0.85, 0.82, 0.78), 1.0, 1.0, scanned("paving"), (6, 6))
    shore = material(out, "shore_rock", (0.55, 0.52, 0.48), 1.0, 1.0, scanned("rock"), (8, 8))
    lakebed = material(out, "lakebed", (0.18, 0.17, 0.15), 0.0, 0.9)

    # Rocks from the library.
    rocks = {}
    for name in ("gamut_prop_rock_boulder", "gamut_prop_rock_mossy", "gamut_prop_rock_sandstone"):
        dst = out / "assets/models" / f"{name}.glb"
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / "library/props" / f"{name}.glb", dst)
        rocks[name.split("_")[-1]] = meta(dst, "gltf", {"texture_compression": "auto", "rgba8_max_size": 256},
                                          key="model/" + name)
    mark_mesh = sculpture(out)

    sc = Scene()
    sc.add("Main Camera", {"Camera": {"projection": "perspective", "fov_y": 42, "ortho_height": 10, "near": 0.1,
                                      "far": 900, "primary": True},
                           "Transform": tf((-3.2, 1.35, 19.5), rot=quat(-9, 6.5))})
    sc.add("Sun", {"Light": {"type": "directional", "color": [1.0, 0.72, 0.46, 1], "intensity": 5.5, "range": 10.0,
                             "shadows": True},
                   "Transform": tf((0, 30, 0), rot=quat(152, -11))})
    sc.add("Sky Fill", {"Light": {"type": "directional", "color": [0.45, 0.58, 0.85, 1], "intensity": 0.35,
                                  "range": 10.0, "shadows": False},
                        "Transform": tf((0, 30, 0), rot=quat(20, -50))})
    sc.add("Environment", {"Environment": {
        "sky_zenith": [0.16, 0.27, 0.52, 1], "sky_horizon": [0.98, 0.66, 0.42, 1], "ground": [0.12, 0.1, 0.09, 1],
        "ambient_intensity": 0.55, "draw_sky": True, "clear_color": [0.02, 0.02, 0.025, 1], "physical_sky": True,
        "atmosphere_density": 1.1, "atmosphere_haze": 0.25, "atmosphere_intensity": 1.0, "atmosphere_tints_sun": True,
        "clouds": True, "cloud_coverage": 0.48, "cloud_density": 0.6, "cloud_bottom": 1600, "cloud_thickness": 1800,
        "cloud_size": 1.2, "cloud_detail": 0.6, "cloud_sun": 1.2, "cloud_ambient": 0.7, "cloud_anisotropy": 0.65,
        "cloud_shadows": 0.9, "cloud_distance": 30000,
        "tonemapper": "agx", "exposure": 1.0, "exposure_compensation": 0.2, "auto_exposure": False,
        "saturation": 1.05, "contrast": 1.12, "vignette": 0.22, "bloom_intensity": 0.05, "bloom_threshold": 1.0,
        "film_grain": 0.0, "chromatic_aberration": 0.0,
        "ao_intensity": 1.0, "ao_radius": 0.8, "shadow_distance": 120,
        "fog": "exponential", "fog_density": 0.0011, "fog_color": [0.92, 0.66, 0.5, 1], "fog_from_sky": True,
        "volumetric_fog": True, "volumetric_density": 0.0035, "volumetric_height": 0.0, "volumetric_falloff": 0.12,
        "volumetric_anisotropy": 0.75, "volumetric_distance": 120, "volumetric_sun": 1.8,
        "volumetric_noise": 0.35, "volumetric_noise_scale": 0.08, "volumetric_temporal": 0.9}})

    # The sculpture on its plinth, turned a little so its depth shows.
    yaw = -22.0
    sc.mesh("Plinth", (0, 0.45, 0), (5.2, 1.3, 2.4), quat(yaw), primitive="cube", material=plinth)
    sc.mesh("Plinth Step", (0, -0.05, 0), (6.8, 0.6, 3.6), quat(yaw), primitive="cube", material=plinth)
    sc.mesh("Gamut Sculpture", (0, 5.75, 0), rot=quat(yaw), mesh=mark_mesh, material=steel)
    sc.add("Sculpture Probe", {"ReflectionProbe": {"size": [40, 20, 40], "intensity": 1, "resolution": 128},
                               "Transform": tf((0, 5, 6))})

    # Lake, its bed and the shore.
    sc.add("Lake", {"Water": {"size": [260, 260], "shallow_color": [0.55, 0.62, 0.6, 1],
                              "deep_color": [0.02, 0.05, 0.07, 1], "clarity": 2.5, "wave_height": 0.03,
                              "wavelength": 3.0, "wave_direction": 40, "steepness": 0.2, "wave_speed": 0.6,
                              "foam": 0.15, "refraction": 0.02, "roughness": 0.03, "resolution": 256},
                    "Transform": tf((0, 0.0, -30))})
    sc.mesh("Lakebed", (0, -1.2, -30), (300, 1, 300), primitive="plane", material=lakebed, shadows=False)

    # A paved jetty from the camera out towards the sculpture.
    for i in range(7):
        z = 16.5 - i * 2.05
        sc.mesh(f"Jetty#{i}", (-2.2, 0.12, z), (2.6, 0.3, 2.0), quat(-3), primitive="cube", material=paving)
    sc.mesh("Jetty Shore", (-2.0, 0.05, 23), (16, 0.6, 6), quat(-3), primitive="cube", material=shore)

    # Far shore: low hills of rock and big boulders, lost in the haze.
    rng = np.random.default_rng(7)
    for i in range(9):
        x = -150 + i * 38 + rng.uniform(-10, 10)
        z = -190 + rng.uniform(-30, 15)
        sc_ = rng.uniform(28, 46)
        kind = ("boulder", "mossy")[i % 2]
        sc.mesh(f"Far Shore#{i}", (x, -sc_ * 0.3, z), (sc_ * 1.6, sc_, sc_ * 1.2), quat(rng.uniform(0, 360)),
                mesh=rocks[kind])
    for i in range(6):
        side = -1 if i % 2 else 1
        x = side * rng.uniform(16, 40)
        z = rng.uniform(-60, -10)
        s = rng.uniform(3, 8)
        kind = ("boulder", "mossy", "boulder")[i % 3]
        sc.mesh(f"Lake Rock#{i}", (x, -s * 0.3, z), (s, s * 0.8, s), quat(rng.uniform(0, 360)), mesh=rocks[kind])
    for i, (x, z, s) in enumerate([(-7.5, 19.5, 1.6), (3.5, 21, 1.2), (-9.5, 15.5, 1.0), (5.5, 17.5, 0.8)]):
        sc.mesh(f"Shore Rock#{i}", (x, 0.0, z), (s, s, s), quat(40 * i), mesh=rocks[("mossy", "boulder")[i % 2]])

    write_json(out / "scenes/main.vscene", {"format": "gamut.scene", "version": 1, "name": "Monument",
                                            "entities": sc.entities})
    write_json(out / "gamut.project", {"format": "gamut.project", "version": 1, "name": "Monument",
                                       "startup_scene": "scenes/main.vscene", "engine_version": "0.2.0",
                                       "window": {"width": 1920, "height": 1080, "vsync": True},
                                       "rendering": {"quality": "ultra"}, "input": {"actions": []}})
    write_json(out / "sample.json", {"summary": "The Gamut mark as a steel sculpture in a lake at sunset: sky, "
                                                "clouds, volumetric light, water and scanned stone in one scene.",
                                     "tags": ["3D", "Rendering"], "audience": "everyone", "order": 20})
    print(f"wrote {out} ({len(sc.entities)} entities)")


if __name__ == "__main__":
    main()
