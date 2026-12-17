# SPDX-License-Identifier: Apache-2.0
"""Blender script: renders an Asset Store preview of an animation pack (ADR-0279).

    blender -b --factory-startup -P tools/library/blender_preview.py -- PACK.glb OUT.png CLIP@U ...

Imports the pack once per listed clip, poses each copy of the VICTUS Puppet at fraction U of that
clip, lines them up on a studio floor and renders with Cycles (CPU, denoised) at 640x400.
"""
import math
import sys

import bpy

argv = sys.argv[sys.argv.index("--") + 1:]
glb, out = argv[0], argv[1]
shots = [a.rsplit("@", 1) for a in argv[2:]]

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = "CYCLES"
scene.cycles.device = "CPU"
scene.cycles.samples = 96
scene.cycles.use_denoising = True
scene.render.resolution_x, scene.render.resolution_y = 640, 400
scene.render.film_transparent = False
scene.view_settings.view_transform = "AgX"
scene.view_settings.look = "AgX - Medium High Contrast"

n = len(shots)
spacing = 1.05
for i, (clip, u) in enumerate(shots):
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=glb)
    new = [o for o in bpy.data.objects if o not in before]
    arm = next(o for o in new if o.type == "ARMATURE")
    roots = [o for o in new if o.parent is None]
    x = (i - (n - 1) / 2) * spacing
    for r in roots:
        r.location.x += x
        r.rotation_euler.z += math.radians(32)
    act = bpy.data.actions.get(clip) or next((a for a in bpy.data.actions if a.name.startswith(clip)), None)
    if act is None:
        raise SystemExit(f"clip {clip} not found")
    ad = arm.animation_data_create()
    for tr in list(ad.nla_tracks):
        ad.nla_tracks.remove(tr)
    ad.action = act
    try:
        slots = act.slots
        if len(slots):
            arm.animation_data.action_slot = slots[0]
    except AttributeError:
        pass
    lo, hi = act.frame_range
    frame = lo + (hi - lo) * float(u)
    for o in new:
        if o.animation_data and o is not arm:
            o.animation_data.action = None
            for tr in list(o.animation_data.nla_tracks):
                o.animation_data.nla_tracks.remove(tr)
    arm["victus_frame"] = frame
    # Bake this armature's pose now: evaluate at the frame, then drop the action.
    scene.frame_set(int(frame), subframe=frame - int(frame))
    bpy.context.view_layer.update()
    for pb in arm.pose.bones:
        pb.matrix_basis = pb.matrix_basis.copy()
    pose = {pb.name: pb.matrix_basis.copy() for pb in arm.pose.bones}
    arm.animation_data.action = None
    for pb in arm.pose.bones:
        pb.matrix_basis = pose[pb.name]

# Studio: curved backdrop floor, key/rim/fill area lights, soft world.
bpy.ops.mesh.primitive_plane_add(size=40, location=(0, 0, 0))
floor = bpy.context.object
mat = bpy.data.materials.new("Floor")
bsdf = mat.node_tree.nodes["Principled BSDF"]
bsdf.inputs["Base Color"].default_value = (0.055, 0.06, 0.075, 1)
bsdf.inputs["Roughness"].default_value = 0.45
floor.data.materials.append(mat)

world = bpy.data.worlds.new("World")
scene.world = world
bg = world.node_tree.nodes["Background"]
bg.inputs["Color"].default_value = (0.012, 0.014, 0.02, 1)
bg.inputs["Strength"].default_value = 1.0


target = bpy.data.objects.new("Target", None)
target.location = (0, 0, 0.9)
scene.collection.objects.link(target)


def area(name, loc, energy, size, color):
    d = bpy.data.lights.new(name, "AREA")
    d.energy, d.size, d.color = energy, size, color
    o = bpy.data.objects.new(name, d)
    o.location = loc
    c = o.constraints.new("TRACK_TO")
    c.target, c.track_axis, c.up_axis = target, "TRACK_NEGATIVE_Z", "UP_Y"
    scene.collection.objects.link(o)


area("Key", (3.5, -5.0, 4.5), 1400, 3.0, (1.0, 0.96, 0.92))
area("Fill", (-5.0, -4.0, 2.0), 450, 5.0, (0.65, 0.78, 1.0))
area("Rim", (-2.5, 4.0, 3.5), 1600, 2.0, (1.0, 0.5, 0.15))
area("Rim2", (3.0, 4.0, 2.5), 900, 2.0, (0.4, 0.7, 1.0))

cam_d = bpy.data.cameras.new("Camera")
cam_d.lens = 50
cam = bpy.data.objects.new("Camera", cam_d)
scene.collection.objects.link(cam)
scene.camera = cam
width = (n - 1) * spacing + 1.4
dist = max(4.2, width * 1.55)
cam.location = (0.0, -dist, 1.45)
c = cam.constraints.new("TRACK_TO")
c.target, c.track_axis, c.up_axis = target, "TRACK_NEGATIVE_Z", "UP_Y"
scene.render.filepath = out
bpy.ops.render.render(write_still=True)
