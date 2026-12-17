"""Blender modelling script for the VICTUS Library prop packs (ADR-0280).

Run through tools/library/build_props.py, which generates the textures first:

    blender -b --factory-startup --python tools/library/blender_props.py -- TEX_DIR OUT_DIR [ids] [--no-previews]

Every prop is modelled from bevelled primitives in metres (Blender Z up; the glTF exporter
writes Y up), box-mapped at a fixed texel density onto shared procedural PBR sets
(tools/library/textures.py), and exported as one GLB with:

- a root node named after the prop, standing on the floor at the origin, facing -Y (glTF +Z);
- moving parts under named pivot nodes (Door_Pivot, Lid_Pivot, Handle_Pivot ...) so animation
  clips are plain node TRS channels the VICTUS animation system binds by name;
- clips exported from NLA tracks (Open, Close, Press, Turn ...), sampled at 30 fps;
- interaction sockets (empty nodes named Socket_*) where a character's hand or feet go, matching
  the interaction animation pack (door handles at 1.0 m, lever grips, chest lids);
- extras.victus on the root: kind "prop", category, clip list with seconds, sockets.

Each prop also gets a Cycles preview (OUT_DIR/<id>.png) and its stats are written to
OUT_DIR/props_manifest.json for the catalogue.
"""
import json
import math
import os
import sys

import bmesh
import bpy
from mathutils import Euler, Matrix, Vector

argv = sys.argv[sys.argv.index("--") + 1:]
TEX = argv[0]
OUT = argv[1]
ONLY = [a for a in (argv[2].split(",") if len(argv) > 2 and not argv[2].startswith("--") else []) if a]
PREVIEWS = "--no-previews" not in argv
FPS = 30

# ---- materials ---------------------------------------------------------------------------------

# Texture sets (textures.py) with their tile size in metres, or constant PBR values.
TEXTURED = {
    "wood_planks": 1.2, "wood_door_oak": 1.0, "wood_crate": 0.8, "wood_dark": 0.9, "wood_painted_teal": 1.0,
    "steel_painted_green": 1.0, "steel_painted_grey": 1.2, "steel_painted_yellow": 1.0, "steel_painted_red": 1.0,
    "steel_painted_blue": 1.0, "steel_brushed": 0.6, "steel_dark": 0.8, "iron_cast": 0.5, "iron_rusty": 0.6,
    "brass": 0.3, "concrete": 2.0, "stone_granite": 1.6, "stone_sandstone": 1.6, "stone_mossy": 1.6,
    "rubber": 0.5, "fabric_red": 0.5, "fabric_grey": 0.5, "tile_white": 1.0,
}
CONSTANT = {
    "glass": dict(color=(0.78, 0.86, 0.9, 1), rough=0.04, metal=0.0, alpha=0.22),
    "glass_wired": dict(color=(0.7, 0.78, 0.8, 1), rough=0.12, metal=0.0, alpha=0.35),
    "black_plastic": dict(color=(0.03, 0.03, 0.035, 1), rough=0.45, metal=0.0),
    "red_plastic": dict(color=(0.6, 0.04, 0.03, 1), rough=0.3, metal=0.0),
    "glow_green": dict(color=(0.1, 0.9, 0.35, 1), rough=0.3, metal=0.0, emit=(0.1, 1.0, 0.35), strength=6.0),
    "glow_amber": dict(color=(1.0, 0.55, 0.1, 1), rough=0.3, metal=0.0, emit=(1.0, 0.5, 0.08), strength=6.0),
    "glow_red": dict(color=(1.0, 0.1, 0.06, 1), rough=0.3, metal=0.0, emit=(1.0, 0.08, 0.04), strength=5.0),
    "chrome": dict(color=(0.9, 0.9, 0.92, 1), rough=0.08, metal=1.0),
    "gold": dict(color=(1.0, 0.77, 0.34, 1), rough=0.18, metal=1.0),
    "paper": dict(color=(0.86, 0.82, 0.72, 1), rough=0.85, metal=0.0),
    # Vehicles: automotive paints (metallic flake approximated by a low metalness), tinted glass
    # (opaque, glossy black: game cars rarely model interiors), lamps.
    "paint_red": dict(color=(0.42, 0.015, 0.02, 1), rough=0.18, metal=0.35),
    "paint_blue": dict(color=(0.02, 0.09, 0.32, 1), rough=0.2, metal=0.4),
    "paint_white": dict(color=(0.82, 0.83, 0.84, 1), rough=0.22, metal=0.05),
    "paint_black": dict(color=(0.012, 0.012, 0.014, 1), rough=0.16, metal=0.25),
    "paint_silver": dict(color=(0.55, 0.57, 0.6, 1), rough=0.24, metal=0.85),
    "paint_orange": dict(color=(0.75, 0.2, 0.01, 1), rough=0.2, metal=0.3),
    "paint_green": dict(color=(0.04, 0.16, 0.08, 1), rough=0.22, metal=0.35),
    "glass_car": dict(color=(0.015, 0.018, 0.022, 1), rough=0.04, metal=0.0),
    "glow_white": dict(color=(1.0, 0.97, 0.9, 1), rough=0.1, metal=0.0, emit=(1.0, 0.95, 0.85), strength=8.0),
    "glow_blue": dict(color=(0.1, 0.3, 1.0, 1), rough=0.3, metal=0.0, emit=(0.1, 0.3, 1.0), strength=8.0),
    "lens_amber": dict(color=(0.9, 0.42, 0.05, 1), rough=0.1, metal=0.0, emit=(1.0, 0.45, 0.05), strength=1.5),
    "book_red": dict(color=(0.42, 0.07, 0.06, 1), rough=0.6, metal=0.0),
    "book_blue": dict(color=(0.07, 0.15, 0.36, 1), rough=0.6, metal=0.0),
    "book_green": dict(color=(0.08, 0.26, 0.12, 1), rough=0.6, metal=0.0),
    "book_tan": dict(color=(0.55, 0.42, 0.24, 1), rough=0.65, metal=0.0),
    "hazard_yellow": dict(color=(0.85, 0.62, 0.03, 1), rough=0.5, metal=0.0),
}
_mats = {}


def _gltf_output_group():
    name = "glTF Material Output"
    if name in bpy.data.node_groups:
        return bpy.data.node_groups[name]
    g = bpy.data.node_groups.new(name, "ShaderNodeTree")
    g.interface.new_socket("Occlusion", in_out="INPUT", socket_type="NodeSocketFloat")
    g.nodes.new("NodeGroupInput")
    return g


def material(name):
    if name in _mats:
        return _mats[name]
    m = bpy.data.materials.new(name)
    if m.node_tree is None:
        m.use_nodes = True
    nt = m.node_tree
    for n in list(nt.nodes):
        nt.nodes.remove(n)
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
    if name in TEXTURED:
        def img(kind, ext, colour):
            node = nt.nodes.new("ShaderNodeTexImage")
            node.image = bpy.data.images.load(os.path.join(TEX, f"{name}_{kind}.{ext}"), check_existing=True)
            node.image.colorspace_settings.name = "sRGB" if colour else "Non-Color"
            return node
        base = img("base", "jpg", True)
        orm = img("orm", "jpg", False)
        nrm = img("normal", "jpg", False)
        nt.links.new(base.outputs["Color"], bsdf.inputs["Base Color"])
        sep = nt.nodes.new("ShaderNodeSeparateColor")
        nt.links.new(orm.outputs["Color"], sep.inputs["Color"])
        nt.links.new(sep.outputs["Green"], bsdf.inputs["Roughness"])
        nt.links.new(sep.outputs["Blue"], bsdf.inputs["Metallic"])
        grp = nt.nodes.new("ShaderNodeGroup")
        grp.node_tree = _gltf_output_group()
        nt.links.new(sep.outputs["Red"], grp.inputs["Occlusion"])
        nm = nt.nodes.new("ShaderNodeNormalMap")
        nt.links.new(nrm.outputs["Color"], nm.inputs["Color"])
        nt.links.new(nm.outputs["Normal"], bsdf.inputs["Normal"])
    else:
        c = CONSTANT[name]
        bsdf.inputs["Base Color"].default_value = c["color"]
        bsdf.inputs["Roughness"].default_value = c["rough"]
        bsdf.inputs["Metallic"].default_value = c["metal"]
        if "alpha" in c:
            bsdf.inputs["Alpha"].default_value = c["alpha"]
            m.surface_render_method = "BLENDED"
        if "emit" in c:
            bsdf.inputs["Emission Color"].default_value = (*c["emit"], 1)
            bsdf.inputs["Emission Strength"].default_value = c["strength"]
    _mats[name] = m
    return m


# ---- geometry ----------------------------------------------------------------------------------

_root = None


def empty(name, loc=(0, 0, 0), parent=None, rot=(0, 0, 0)):
    o = bpy.data.objects.new(name, None)
    o.empty_display_size = 0.1
    bpy.context.scene.collection.objects.link(o)
    o.parent = parent or _root
    o.location = loc
    o.rotation_euler = rot
    return o


def _finish(bm, name, mat, loc, rot, parent, bevel, segs, tile=None, smooth=True):
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(o)
    o.data.materials.append(material(mat))
    o.parent = parent or _root
    o.location = loc
    o.rotation_euler = rot
    if bevel > 0:
        b = o.modifiers.new("bevel", "BEVEL")
        b.width = bevel
        b.segments = segs
        b.limit_method = "ANGLE"
        b.angle_limit = math.radians(40)
        b.harden_normals = True
        b.miter_outer = "MITER_ARC"
    if smooth:
        for p in o.data.polygons:
            p.use_smooth = True
    _apply(o)
    _uv(o, tile if tile is not None else TEXTURED.get(mat, 1.0))
    return o


def _apply(o):
    if not o.modifiers:
        return
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(o.evaluated_get(dg), preserve_all_data_layers=True, depsgraph=dg)
    old = o.data
    o.modifiers.clear()
    o.data = me
    bpy.data.meshes.remove(old)


def _uv(o, tile):
    """Box mapping in world space (parents included) at `tile` metres per texture repeat."""
    bpy.context.view_layer.update()
    me = o.data
    bm = bmesh.new()
    bm.from_mesh(me)
    uv = bm.loops.layers.uv.verify()
    mw = o.matrix_world
    rot = mw.to_3x3().normalized()
    for f in bm.faces:
        n = rot @ f.normal
        a = max(range(3), key=lambda i: abs(n[i]))
        for lp in f.loops:
            p = mw @ lp.vert.co
            if a == 0:
                u, v = (p.y if n[0] > 0 else -p.y), p.z
            elif a == 1:
                u, v = (-p.x if n[1] > 0 else p.x), p.z
            else:
                u, v = p.x, (p.y if n[2] > 0 else -p.y)
            lp[uv].uv = (u / tile, v / tile)
    bm.to_mesh(me)
    bm.free()


def box(name, size, loc, mat, parent=None, rot=(0, 0, 0), bevel=0.004, segs=2, tile=None):
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    for v in bm.verts:
        v.co = Vector((v.co.x * size[0], v.co.y * size[1], v.co.z * size[2]))
    return _finish(bm, name, mat, loc, rot, parent, min(bevel, min(size) * 0.45), segs, tile, smooth=True)


def cyl(name, r, depth, loc, mat, parent=None, rot=(0, 0, 0), verts=24, bevel=0.003, segs=2, r2=None, tile=None):
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=False, segments=verts, radius1=r, radius2=r if r2 is None else r2,
                          depth=depth)
    return _finish(bm, name, mat, loc, rot, parent, min(bevel, r * 0.4, depth * 0.4), segs, tile)


def sphere(name, r, loc, mat, parent=None, subdiv=3, scale=(1, 1, 1)):
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=subdiv, radius=r)
    for v in bm.verts:
        v.co = Vector((v.co.x * scale[0], v.co.y * scale[1], v.co.z * scale[2]))
    return _finish(bm, name, mat, loc, (0, 0, 0), parent, 0, 0)


def torus(name, major, minor, loc, mat, parent=None, rot=(0, 0, 0), seg=32, ring=12):
    bm = bmesh.new()
    verts = []
    for i in range(seg):
        a = 2 * math.pi * i / seg
        for j in range(ring):
            b = 2 * math.pi * j / ring
            rr = major + minor * math.cos(b)
            verts.append(bm.verts.new((rr * math.cos(a), rr * math.sin(a), minor * math.sin(b))))
    for i in range(seg):
        for j in range(ring):
            a = verts[i * ring + j]
            b = verts[((i + 1) % seg) * ring + j]
            c = verts[((i + 1) % seg) * ring + (j + 1) % ring]
            d = verts[i * ring + (j + 1) % ring]
            bm.faces.new((a, b, c, d))
    return _finish(bm, name, mat, loc, rot, parent, 0, 0)


def bolts(prefix, points, mat, parent=None, r=0.008, h=0.006, axis="Y", sign=-1):
    rot = {"X": (0, math.pi / 2, 0), "Y": (math.pi / 2, 0, 0), "Z": (0, 0, 0)}[axis]
    for i, p in enumerate(points):
        cyl(f"{prefix}_{i}", r, h, p, mat, parent, rot, verts=6, bevel=0.0015, segs=1)


def join(objs, name):
    """Joins meshes that share a parent into one object (fewer nodes and draws)."""
    objs = [o for o in objs if o.type == "MESH"]
    if len(objs) < 2:
        if objs:
            objs[0].name = name
        return objs[0] if objs else None
    for o in bpy.context.scene.objects:
        o.select_set(False)
    for o in objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    with bpy.context.temp_override(active_object=objs[0], selected_editable_objects=objs, selected_objects=objs):
        bpy.ops.object.join()
    objs[0].name = name
    objs[0].data.name = name
    return objs[0]


def join_children(parent, name):
    return join([c for c in parent.children if c.type == "MESH"], name)


# ---- animation ---------------------------------------------------------------------------------

_clips = {}  # clip -> list of (obj, path, [(seconds, value)])
_clip_info = {}


def key(clip, obj, path, keys, loop=False, desc=""):
    _clips.setdefault(clip, []).append((obj, path, keys))
    info = _clip_info.setdefault(clip, {"name": clip, "loop": loop, "description": desc})
    info["seconds"] = max(info.get("seconds", 0), max(t for t, _ in keys))
    if desc:
        info["description"] = desc


def _bake_clips():
    rest = {}
    for clip, chans in _clips.items():
        for obj, path, _ in chans:
            rest.setdefault((obj.name, path), tuple(getattr(obj, path)))
    by_obj = {}
    for clip, chans in _clips.items():
        for obj, path, keys in chans:
            by_obj.setdefault(obj.name, {}).setdefault(clip, []).append((path, keys))
    for oname, clips in by_obj.items():
        obj = bpy.data.objects[oname]
        obj.animation_data_create()
        for clip, chans in clips.items():
            act = bpy.data.actions.new(f"{clip}|{oname}")
            obj.animation_data.action = act
            length = _clip_info[clip]["seconds"]
            for path, keys in chans:
                # Hold the first value from 0 and the last to the clip end so every channel spans the clip.
                full = [(0.0, keys[0][1])] + list(keys) + [(length, keys[-1][1])]
                for t, val in full:
                    setattr(obj, path, val)
                    obj.keyframe_insert(path, frame=1 + round(t * FPS))
            for fc in _fcurves(act):
                for kp in fc.keyframe_points:
                    kp.interpolation = "BEZIER"
                    kp.easing = "AUTO"
                    kp.handle_left_type = kp.handle_right_type = "AUTO_CLAMPED"
                fc.update()
            track = obj.animation_data.nla_tracks.new()
            track.name = clip
            strip = track.strips.new(clip, 1, act)
            strip.name = clip
            track.mute = True  # the exporter solos each track itself; muted tracks keep the rest pose
            obj.animation_data.action = None
        for (on, path), val in rest.items():
            if on == oname:
                setattr(obj, path, val)


def _fcurves(act):
    if hasattr(act, "fcurves") and act.fcurves is not None:
        try:
            return list(act.fcurves)
        except TypeError:
            pass
    out = []
    for layer in getattr(act, "layers", []):
        for strip in layer.strips:
            for bag in strip.channelbags:
                out.extend(bag.fcurves)
    return out


def ease_keys(a, b, t0, t1, steps=1):
    return [(t0, a), (t1, b)]


def swing(prefix, pivot, axis, angle, open_s=1.1, close_s=0.9, handle=None, handle_axis=1, handle_angle=-0.6,
          slam=True, rattle=True):
    """Open/Close (and handle press, locked rattle, slam) clips for a hinged part."""
    rest = tuple(pivot.rotation_euler)
    opened = list(rest)
    opened[axis] += angle
    opened = tuple(opened)
    p = prefix
    if handle is not None:
        hr = tuple(handle.rotation_euler)
        hp = list(hr)
        hp[handle_axis] += handle_angle
        hp = tuple(hp)
        key(f"{p}Open", handle, "rotation_euler", [(0, hr), (0.18, hp), (0.42, hp), (0.65, hr)])
        key(f"{p}Open", pivot, "rotation_euler", [(0, rest), (0.25, rest), (0.25 + open_s, opened)],
            desc="Handle pressed, then swings open with ease-out.")
        key(f"{p}Handle_Press", handle, "rotation_euler", [(0, hr), (0.15, hp), (0.45, hp), (0.65, hr)],
            desc="Handle pressed and released; the leaf stays shut.")
        if rattle:
            j = list(rest)
            j[axis] += math.copysign(math.radians(0.8), angle)
            j = tuple(j)
            k = []
            hk = []
            for i in range(6):
                t = 0.1 + i * 0.16
                k += [(t, j), (t + 0.08, rest)]
                hk += [(t, hp), (t + 0.08, hr)]
            key(f"{p}Locked_Rattle", pivot, "rotation_euler", [(0, rest)] + k + [(1.2, rest)],
                desc="Locked: the handle is forced and the leaf knocks against the latch.")
            key(f"{p}Locked_Rattle", handle, "rotation_euler", [(0, hr)] + hk + [(1.2, hr)])
    else:
        key(f"{p}Open", pivot, "rotation_euler", [(0, rest), (open_s, opened)], desc="Swings open with ease-out.")
    key(f"{p}Close", pivot, "rotation_euler", [(0, opened), (close_s, rest)], desc="Swings shut from fully open.")
    if slam:
        over = list(rest)
        over[axis] -= math.copysign(math.radians(1.5), angle)
        b1 = list(rest)
        b1[axis] += math.copysign(math.radians(3), angle)
        key(f"{p}Slam", pivot, "rotation_euler",
            [(0, opened), (0.32, tuple(over)), (0.42, tuple(b1)), (0.55, rest)],
            desc="Slammed shut from open with a small bounce.")


def slide(prefix, obj, delta, open_s=1.2, close_s=1.0, desc_open="Slides open.", desc_close="Slides shut."):
    rest = tuple(obj.location)
    opened = tuple(rest[i] + delta[i] for i in range(3))
    key(f"{prefix}Open", obj, "location", [(0, rest), (open_s, opened)], desc=desc_open)
    key(f"{prefix}Close", obj, "location", [(0, opened), (close_s, rest)], desc=desc_close)


def socket(name, loc, parent=None, rot=(0, 0, 0)):
    e = empty(f"Socket_{name}", loc, parent, rot)
    e.empty_display_type = "ARROWS"
    return e


# ---- props ---------------------------------------------------------------------------------------

PROPS = {}


def prop(pid, name, category, tags, desc):
    def deco(fn):
        PROPS[pid] = dict(fn=fn, id=pid, name=name, category=category, tags=tags, description=desc)
        return fn
    return deco


def door_frame(w, h, depth, mat, jamb=0.07, parent=None, threshold=False):
    f = empty("Frame", (0, 0, 0), parent)
    box("Jamb_L", (jamb, depth, h + jamb), (-w / 2 - jamb / 2, 0, (h + jamb) / 2), mat, f, bevel=0.006)
    box("Jamb_R", (jamb, depth, h + jamb), (w / 2 + jamb / 2, 0, (h + jamb) / 2), mat, f, bevel=0.006)
    box("Head", (w, depth, jamb), (0, 0, h + jamb / 2), mat, f, bevel=0.006)
    # casing trim on both faces
    for s, y in (("F", -depth / 2 - 0.008), ("B", depth / 2 + 0.008)):
        box(f"Casing_L_{s}", (0.09, 0.016, h + 0.01), (-w / 2 - 0.045 - 0.01, y, (h + 0.01) / 2), mat, f, bevel=0.005, segs=3)
        box(f"Casing_R_{s}", (0.09, 0.016, h + 0.01), (w / 2 + 0.045 + 0.01, y, (h + 0.01) / 2), mat, f, bevel=0.005, segs=3)
        box(f"Casing_H_{s}", (w + 0.22, 0.016, 0.09), (0, y, h + 0.055), mat, f, bevel=0.005, segs=3)
    # door stops
    box("Stop_L", (0.012, 0.02, h), (-w / 2 + 0.006, depth / 2 - 0.03, h / 2), mat, f, bevel=0.002)
    box("Stop_R", (0.012, 0.02, h), (w / 2 - 0.006, depth / 2 - 0.03, h / 2), mat, f, bevel=0.002)
    box("Stop_H", (w, 0.02, 0.012), (0, depth / 2 - 0.03, h - 0.006), mat, f, bevel=0.002)
    if threshold:
        box("Threshold", (w + 0.1, depth + 0.03, 0.018), (0, 0, 0.009), "wood_dark", f, bevel=0.004)
    return f


def lever_handle(prefix, parent, x, z, side_y, mat="brass", sign=1):
    """Lever handle with rosette, both faces; returns the handle pivot (rotates about Y)."""
    hp = empty(f"{prefix}Handle_Pivot", (x, 0, z), parent)
    for s, y in (("F", -side_y), ("B", side_y)):
        d = -1 if s == "F" else 1
        cyl(f"Rosette_{s}", 0.028, 0.012, (0, y + d * 0.006, 0), mat, hp, (math.pi / 2, 0, 0), verts=32, bevel=0.003, segs=3)
        cyl(f"Neck_{s}", 0.011, 0.05, (0, y + d * 0.035, 0), mat, hp, (math.pi / 2, 0, 0), verts=16)
        box(f"Lever_{s}", (0.13, 0.018, 0.02), (sign * 0.058, y + d * 0.058, 0), mat, hp, bevel=0.008, segs=3)
        sphere(f"Lever_Tip_{s}", 0.013, (sign * 0.122, y + d * 0.058, 0), mat, hp, 2)
    # escutcheon with keyhole below the lever (static on the leaf)
    for s, y in (("F", -side_y), ("B", side_y)):
        d = -1 if s == "F" else 1
        box(f"Escutcheon_{s}", (0.04, 0.008, 0.075), (x, y + d * 0.004, z - 0.085), mat, parent, bevel=0.003, segs=2)
        box(f"Keyhole_{s}", (0.008, 0.004, 0.02), (x, y + d * 0.009, z - 0.09), "black_plastic", parent, bevel=0.0015)
    return hp


def hinges(parent, x, zs, depth, mat="iron_cast"):
    for i, z in enumerate(zs):
        cyl(f"Hinge_{i}", 0.011, 0.1, (x, -depth / 2 + 0.004, z), mat, parent, verts=16, bevel=0.002)
        box(f"Hinge_Leaf_{i}", (0.035, 0.003, 0.09), (x + 0.02, -depth / 2 - 0.001, z), mat, parent, bevel=0.001)
        cyl(f"Hinge_Cap_{i}", 0.012, 0.006, (x, -depth / 2 + 0.004, z + 0.053), mat, parent, verts=16, bevel=0.002)


def panel_leaf(prefix, parent, w, h, t, mat, rows=((0.12, 0.5), (0.62, 0.36), (1.06, 0.88)), cols=2, glass_top=False):
    """Stile-and-rail door leaf with raised panels; the leaf origin is its hinge edge (x=0)."""
    st = 0.12
    box(f"{prefix}Core", (w - 0.01, t * 0.45, h - 0.01), (w / 2, 0, h / 2), mat, parent, bevel=0.002)
    box(f"{prefix}Stile_L", (st, t, h), (st / 2, 0, h / 2), mat, parent, bevel=0.005, segs=3)
    box(f"{prefix}Stile_R", (st, t, h), (w - st / 2, 0, h / 2), mat, parent, bevel=0.005, segs=3)
    zs = sorted(set([0.0] + [r[0] for r in rows] + [r[0] + r[1] for r in rows] + [h]))
    # rails fill the gaps between panel rows
    edges = [0.0]
    for z0, hh in rows:
        edges += [z0, z0 + hh]
    edges.append(h)
    for i in range(0, len(edges), 2):
        a, b = edges[i], edges[i + 1]
        if b - a > 0.005:
            box(f"{prefix}Rail_{i // 2}", (w - 2 * st, t, b - a), (w / 2, 0, (a + b) / 2), mat, parent, bevel=0.005, segs=3)
    mull = 0.1 if cols > 1 else 0
    pw = (w - 2 * st - mull * (cols - 1)) / cols
    for ri, (z0, hh) in enumerate(rows):
        for c in range(cols):
            cx = st + pw / 2 + c * (pw + mull)
            if glass_top and ri == len(rows) - 1:
                box(f"{prefix}Glass_{ri}_{c}", (pw, 0.006, hh), (cx, 0, z0 + hh / 2), "glass", parent, bevel=0.0)
                for s in (-1, 1):
                    box(f"{prefix}Bead_{ri}_{c}_{s}", (pw, 0.012, 0.016), (cx, s * t * 0.3, z0 + hh - 0.008), mat, parent)
                    box(f"{prefix}BeadB_{ri}_{c}_{s}", (pw, 0.012, 0.016), (cx, s * t * 0.3, z0 + 0.008), mat, parent)
            else:
                # raised field: a thick, strongly bevelled panel proud of the core
                box(f"{prefix}Panel_{ri}_{c}", (pw - 0.05, t * 0.72, hh - 0.05), (cx, 0, z0 + hh / 2), mat, parent,
                    bevel=0.03, segs=4)
                # ovolo moulding framing the field, proud of the stiles on both faces
                for mi, (mw, mh, mx, mz) in enumerate(((pw, 0.022, cx, z0 + 0.011), (pw, 0.022, cx, z0 + hh - 0.011),
                                                       (0.022, hh - 0.044, cx - pw / 2 + 0.011, z0 + hh / 2),
                                                       (0.022, hh - 0.044, cx + pw / 2 - 0.011, z0 + hh / 2))):
                    box(f"{prefix}Mould_{ri}_{c}_{mi}", (mw, t * 1.12, mh), (mx, 0, mz), mat, parent, bevel=0.009, segs=3)
        if cols > 1 and ri < len(rows):
            for c in range(cols - 1):
                mx = st + pw + mull / 2 + c * (pw + mull)
                box(f"{prefix}Mullion_{ri}_{c}", (mull, t, hh), (mx, 0, z0 + hh / 2), mat, parent, bevel=0.005, segs=3)


@prop("door_wood_panel", "Wooden Panel Door", "Doors", ["door", "wood", "interior", "hinged", "animated"],
      "Six-panel oak door in a casing frame with a brass lever handle, escutcheons and three hinges. Clips: Open, Close, Handle_Press, Locked_Rattle, Slam.")
def door_wood_panel():
    w, h, t = 0.9, 2.05, 0.045
    door_frame(w + 0.01, h + 0.01, 0.14, "wood_painted_teal", threshold=True)
    pv = empty("Door_Pivot", (-w / 2, 0.02, 0.005))
    leaf = empty("Leaf", (0, 0, 0), pv)
    panel_leaf("", leaf, w, h, t, "wood_door_oak")
    hp = lever_handle("", leaf, w - 0.07, 1.0, t / 2, "brass", sign=-1)
    hinges(pv, 0, (0.25, 1.05, 1.8), t)
    socket("Handle_Front", (w - 0.07 - 0.06, -t / 2 - 0.06, 1.0), leaf)
    socket("Handle_Back", (w - 0.07 - 0.06, t / 2 + 0.06, 1.0), leaf)
    socket("Stand_Front", (0.35, -0.55, 0), None)
    swing("", pv, 2, math.radians(-100), handle=hp, handle_axis=1, handle_angle=math.radians(-35))


@prop("door_metal_security", "Steel Security Door", "Doors", ["door", "metal", "industrial", "hinged", "animated", "push bar"],
      "Painted steel door with a wired-glass vision panel, push bar, kick plate, closer arm and pressed frame. Clips: Open, Close, Handle_Press, Locked_Rattle, Slam.")
def door_metal_security():
    w, h, t = 0.95, 2.1, 0.05
    door_frame(w + 0.01, h + 0.01, 0.16, "steel_painted_grey", jamb=0.06)
    pv = empty("Door_Pivot", (-w / 2, 0.025, 0.005))
    leaf = empty("Leaf", (0, 0, 0), pv)
    mat = "steel_painted_blue"
    box("Skin", (w, t, h), (w / 2, 0, h / 2), mat, leaf, bevel=0.008, segs=3)
    # pressed stiffening panels
    for s in (-1, 1):
        box(f"Press_Lo_{s}", (w - 0.16, 0.004, 0.75), (w / 2, s * (t / 2 + 0.001), 0.5), mat, leaf, bevel=0.012, segs=3)
    # vision panel: frame + wired glass
    for s in (-1, 1):
        y = s * (t / 2 + 0.006)
        box(f"Vision_T_{s}", (0.32, 0.014, 0.03), (w / 2, y, 1.82), "steel_dark", leaf, bevel=0.004)
        box(f"Vision_B_{s}", (0.32, 0.014, 0.03), (w / 2, y, 1.32), "steel_dark", leaf, bevel=0.004)
        box(f"Vision_L_{s}", (0.03, 0.014, 0.5), (w / 2 - 0.145, y, 1.57), "steel_dark", leaf, bevel=0.004)
        box(f"Vision_R_{s}", (0.03, 0.014, 0.5), (w / 2 + 0.145, y, 1.57), "steel_dark", leaf, bevel=0.004)
    box("Vision_Glass", (0.26, 0.008, 0.47), (w / 2, 0, 1.57), "glass_wired", leaf, bevel=0)
    for i in range(1, 6):
        box(f"Wire_V{i}", (0.002, 0.009, 0.47), (w / 2 - 0.13 + i * 0.043, 0, 1.57), "steel_dark", leaf, bevel=0)
    for i in range(1, 11):
        box(f"Wire_H{i}", (0.26, 0.009, 0.002), (w / 2, 0, 1.335 + i * 0.043), "steel_dark", leaf, bevel=0)
    # kick plate
    box("Kick_Plate", (w - 0.06, 0.003, 0.25), (w / 2, -t / 2 - 0.002, 0.15), "steel_brushed", leaf, bevel=0.002)
    bolts("Kick_Screw", [(x, -t / 2 - 0.004, z) for x in (0.06, w - 0.06) for z in (0.05, 0.25)], "steel_brushed", leaf, 0.006, 0.003)
    # push bar on the back side (the side it opens towards)
    hp = empty("Handle_Pivot", (w - 0.12, t / 2 + 0.07, 1.0), leaf)
    box("Push_Bar", (0.62, 0.045, 0.06), (-0.33, 0, 0), "steel_brushed", hp, bevel=0.014, segs=3)
    box("Push_Bar_Pad", (0.5, 0.006, 0.04), (-0.33, 0.026, 0), "rubber", hp, bevel=0.003)
    box("Bar_Housing_L", (0.06, 0.08, 0.1), (0.14 - w + 0.12 + w - 0.12 - 0.7, -0.035, 0), "steel_dark", hp, bevel=0.01, segs=3)
    box("Bar_Housing_R", (0.12, 0.08, 0.12), (0.02, -0.035, 0), "steel_dark", hp, bevel=0.012, segs=3)
    # pull handle on the front
    for zz in (0.92, 1.12):
        cyl(f"Pull_Post_{zz}", 0.012, 0.06, (w - 0.09, -t / 2 - 0.03, zz), "steel_brushed", leaf, (math.pi / 2, 0, 0), 12)
    cyl("Pull_Grip", 0.016, 0.26, (w - 0.09, -t / 2 - 0.06, 1.02), "steel_brushed", leaf, verts=16)
    # closer arm on the head (decorative, follows the leaf)
    box("Closer_Body", (0.3, 0.06, 0.07), (0.3, t / 2 + 0.035, h - 0.08), "steel_dark", leaf, bevel=0.01, segs=3)
    box("Closer_Arm", (0.25, 0.02, 0.02), (0.5, t / 2 + 0.07, h - 0.05), "steel_dark", leaf, bevel=0.005)
    hinges(pv, 0, (0.25, 1.05, 1.85), t)
    socket("Handle_Front", (w - 0.09, -t / 2 - 0.12, 1.02), leaf)
    socket("Handle_Back", (w - 0.4, t / 2 + 0.14, 1.0), leaf)
    socket("Stand_Front", (0.35, -0.55, 0), None)
    swing("", pv, 2, math.radians(95), handle=hp, handle_axis=1, handle_angle=0.0)
    # the push bar depresses instead of rotating
    _clips["Open"] = [c for c in _clips["Open"] if c[0] is not hp]
    _clips["Handle_Press"] = [c for c in _clips["Handle_Press"] if c[0] is not hp]
    _clips["Locked_Rattle"] = [c for c in _clips["Locked_Rattle"] if c[0] is not hp]
    r = tuple(hp.location)
    d = (r[0], r[1] - 0.025, r[2])
    key("Open", hp, "location", [(0, r), (0.15, d), (0.5, d), (0.75, r)])
    key("Handle_Press", hp, "location", [(0, r), (0.15, d), (0.45, d), (0.65, r)])
    key("Locked_Rattle", hp, "location", [(0, r)] + [p for i in range(6) for p in ((0.1 + i * 0.16, d), (0.18 + i * 0.16, r))] + [(1.2, r)])


@prop("door_double_wood", "Double Wooden Doors", "Doors", ["door", "double", "wood", "entrance", "hinged", "animated"],
      "Pair of glazed oak doors with brass levers in one frame. Clips: Open, Close (both leaves), Open_Left, Open_Right, Close_Left, Close_Right.")
def door_double_wood():
    w, h, t = 0.75, 2.2, 0.05
    door_frame(2 * w + 0.015, h + 0.01, 0.16, "wood_dark", jamb=0.08, threshold=True)
    leaves = []
    for side, sx in (("L", -1), ("R", 1)):
        pv = empty(f"Door_{side}_Pivot", (sx * (w + 0.005), 0.02, 0.005))
        leaf = empty(f"Leaf_{side}", (0, 0, 0), pv)
        if sx > 0:
            leaf.scale = (-1, 1, 1)
        panel_leaf(f"{side}_", leaf, w, h, t, "wood_door_oak", rows=((0.15, 0.6), (0.9, 1.15)), cols=1, glass_top=True)
        hp = lever_handle(f"{side}_", leaf, w - 0.08, 1.0, t / 2, "brass", sign=-1)
        hinges(pv, 0, (0.25, 1.1, 1.95), t)
        socket(f"Handle_{side}_Front", (w - 0.14, -t / 2 - 0.06, 1.0), leaf)
        leaves.append((side, pv, hp, sx))
    for side, pv, hp, sx in leaves:
        ang = math.radians(-100) * (-sx)
        swing(f"_{side}", pv, 2, ang, handle=hp, handle_angle=math.radians(-35), slam=False, rattle=False)
    # rename the per-leaf clips and add combined ones
    for side in ("L", "R"):
        nm = {"L": "Left", "R": "Right"}[side]
        for c in ("Open", "Close", "Handle_Press"):
            src = f"_{side}{c}"
            if src in _clips:
                _clips[f"{c}_{nm}"] = _clips.pop(src)
                info = _clip_info.pop(src)
                info["name"] = f"{c}_{nm}"
                _clip_info[f"{c}_{nm}"] = info
    for c in ("Open", "Close"):
        _clips[c] = _clips[f"{c}_Left"] + _clips[f"{c}_Right"]
        _clip_info[c] = dict(_clip_info[f"{c}_Left"], name=c, description=f"Both leaves: {_clip_info[c + '_Left']['description'].lower()}")
    for c in ("Handle_Press_Left", "Handle_Press_Right"):
        _clips.pop(c, None)
        _clip_info.pop(c, None)
    socket("Stand_Front", (0, -0.6, 0), None)


@prop("door_sliding_glass", "Sliding Glass Door", "Doors", ["door", "sliding", "glass", "modern", "animated"],
      "Aluminium-framed sliding glass door with a fixed side light, top track, rollers and a bar handle. Clips: Open, Close.")
def door_sliding_glass():
    w, h = 0.95, 2.1
    al = "steel_brushed"
    f = empty("Frame")
    box("Track_Top", (2 * w + 0.12, 0.12, 0.08), (0, 0, h + 0.04), al, f, bevel=0.006)
    box("Track_Bottom", (2 * w + 0.12, 0.12, 0.025), (0, 0, 0.0125), al, f, bevel=0.004)
    box("Post_L", (0.06, 0.12, h), (-w - 0.03, 0, h / 2), al, f, bevel=0.006)
    box("Post_R", (0.06, 0.12, h), (w + 0.03, 0, h / 2), al, f, bevel=0.006)
    # fixed light at the back rail
    def glazed(prefix, parent, x0, y):
        fr = 0.05
        box(f"{prefix}Stile_L", (fr, 0.04, h - 0.03), (x0 + fr / 2, y, h / 2), al, parent, bevel=0.005, segs=3)
        box(f"{prefix}Stile_R", (fr, 0.04, h - 0.03), (x0 + w - fr / 2, y, h / 2), al, parent, bevel=0.005, segs=3)
        box(f"{prefix}Rail_T", (w - 2 * fr, 0.04, fr), (x0 + w / 2, y, h - 0.04), al, parent, bevel=0.005, segs=3)
        box(f"{prefix}Rail_B", (w - 2 * fr, 0.04, 0.1), (x0 + w / 2, y, 0.08), al, parent, bevel=0.005, segs=3)
        box(f"{prefix}Glass", (w - 2 * fr, 0.01, h - 0.2), (x0 + w / 2, y, h / 2 + 0.03), "glass", parent, bevel=0)
        box(f"{prefix}Seal_T", (w - 2 * fr, 0.014, 0.006), (x0 + w / 2, y, h - 0.068), "rubber", parent, bevel=0)
        box(f"{prefix}Seal_B", (w - 2 * fr, 0.014, 0.006), (x0 + w / 2, y, 0.132), "rubber", parent, bevel=0)
    glazed("Fixed_", f, 0.0, 0.03)
    sl = empty("Slider", (0, 0, 0))
    glazed("Slider_", sl, -w, -0.03)
    for i, x in enumerate((-w + 0.15, -0.15)):
        cyl(f"Roller_{i}", 0.018, 0.012, (x, -0.03, h + 0.025), "black_plastic", sl, (math.pi / 2, 0, 0), 16)
    box("Handle_Bar", (0.025, 0.03, 0.5), (-0.09, -0.085, 1.0), "chrome", sl, bevel=0.01, segs=3)
    for z in (0.8, 1.2):
        box(f"Handle_Stand_{z}", (0.02, 0.04, 0.02), (-0.09, -0.06, z), "chrome", sl, bevel=0.006)
    socket("Handle_Front", (-0.09, -0.15, 1.0), sl)
    socket("Stand_Front", (-0.4, -0.55, 0), None)
    slide("", sl, (w - 0.08, 0, 0), 1.3, 1.1, "Slides open behind the fixed light.", "Slides shut.")


@prop("door_garage_sectional", "Sectional Garage Door", "Doors", ["door", "garage", "sectional", "metal", "animated"],
      "Four-section insulated garage door with embossed panels, side tracks curving under the ceiling, rollers and a lift handle. Clips: Open, Close.")
def door_garage_sectional():
    W, H = 2.6, 2.2
    n = 4
    ph = H / n
    radius = 0.38
    mat = "steel_painted_grey"
    f = empty("Frame")
    for s in (-1, 1):
        x = s * (W / 2 + 0.04)
        box(f"Track_V_{s}", (0.04, 0.06, H), (x, 0.02, H / 2), "steel_dark", f, bevel=0.004)
        box(f"Track_H_{s}", (0.04, 2.6, 0.06), (x, 0.02 + radius + 1.3, H + radius), "steel_dark", f, bevel=0.004)
        box(f"Jamb_{s}", (0.1, 0.12, H + 0.15), (s * (W / 2 + 0.11), -0.04, (H + 0.15) / 2), "concrete", f, bevel=0.01)
        # quarter-round transition between the vertical and ceiling tracks
        for k in range(6):
            a0 = (k + 0.5) / 6 * math.pi / 2
            box(f"Track_C_{s}_{k}", (0.04, radius * math.pi / 12 + 0.01, 0.06),
                (x, 0.02 + radius - radius * math.cos(a0), H + radius * math.sin(a0)), "steel_dark", f, (a0, 0, 0), bevel=0.003)
        for k, yy in enumerate((1.2, 2.9)):
            box(f"Hanger_{s}_{k}", (0.035, 0.035, 0.5), (x, yy, H + radius + 0.28), "steel_dark", f, bevel=0.003)
        box(f"Hanger_Brace_{s}", (0.035, 1.8, 0.035), (x, 2.05, H + radius + 0.52), "steel_dark", f, bevel=0.003)
    box("Header", (W + 0.32, 0.12, 0.15), (0, -0.04, H + 0.075), "concrete", f, bevel=0.01)
    box("Spring_Bar", (W, 0.03, 0.03), (0, 0.2, H + 0.25), "steel_dark", f, bevel=0.006)
    cyl("Spring", 0.035, W * 0.7, (0, 0.2, H + 0.25), "steel_dark", f, (0, math.pi / 2, 0), 16)
    panels = []
    for i in range(n):
        p = empty(f"Section_{i}", (0, 0, i * ph))
        box(f"Section_{i}_Skin", (W, 0.045, ph - 0.006), (0, 0, ph / 2), mat, p, bevel=0.008, segs=3)
        for k in range(4):
            cx = -W / 2 + W / 8 + k * W / 4
            box(f"Section_{i}_Emboss_{k}", (W / 4 - 0.09, 0.012, ph - 0.16), (cx, -0.024, ph / 2), mat, p, bevel=0.018, segs=3)
        for s in (-1, 1):
            cyl(f"Section_{i}_Roller_{s}", 0.022, 0.03, (s * (W / 2 + 0.03), 0.02, 0.03), "black_plastic", p, (0, math.pi / 2, 0), 16)
            box(f"Section_{i}_Hinge_{s}", (0.06, 0.012, 0.09), (s * (W / 2 - 0.12), 0.03, 0.0), "steel_brushed", p, bevel=0.003)
        if i == 0:
            box("Bottom_Seal", (W, 0.05, 0.02), (0, 0, 0.0), "rubber", p, bevel=0.006)
            box("Lift_Handle", (0.18, 0.04, 0.03), (0, -0.05, 0.25), "steel_brushed", p, bevel=0.01, segs=3)
        panels.append(p)

    def path(s):
        """Position (y, z) and pitch along the track for arc length s from the bottom."""
        if s <= H:
            return 0.0, s, 0.0
        a = (s - H) / radius
        if a <= math.pi / 2:
            return radius - radius * math.cos(a), H + radius * math.sin(a), a
        return radius + (s - H - radius * math.pi / 2), H + radius, math.pi / 2

    travel = H + radius * math.pi / 2 + 0.1
    steps = 24
    T = 3.2
    for i, p in enumerate(panels):
        ko, kc = [], []
        for k in range(steps + 1):
            u = k / steps
            e = u * u * (3 - 2 * u)
            y, z, a = path(i * ph + e * travel)
            loc = (0.0, y, z)
            rot = (a, 0.0, 0.0)
            ko.append((u * T, loc, rot))
        key("Open", p, "location", [(t, l) for t, l, _ in ko], desc="Lifts along the tracks and rolls back under the ceiling.")
        key("Open", p, "rotation_euler", [(t, r) for t, _, r in ko])
        key("Close", p, "location", [(T - t, l) for t, l, _ in reversed(ko)], desc="Rolls forward and lowers to the floor.")
        key("Close", p, "rotation_euler", [(T - t, r) for t, _, r in reversed(ko)])
    socket("Handle_Front", (0, -0.12, 0.25), panels[0])
    socket("Stand_Front", (0, -0.6, 0), None)


@prop("door_elevator", "Elevator Doors", "Doors", ["door", "elevator", "lift", "sliding", "metal", "animated"],
      "Centre-opening brushed steel elevator doors in a stone surround with a call panel (lit up and down buttons) and a floor indicator. Clips: Open, Close, Call.")
def door_elevator():
    w, h = 1.1, 2.15
    f = empty("Frame")
    box("Wall", (2.4, 0.2, 2.9), (0, 0.12, 1.45), "stone_granite", f, bevel=0.004)
    box("Surround_L", (0.12, 0.06, h + 0.14), (-w / 2 - 0.06, -0.01, (h + 0.14) / 2), "steel_brushed", f, bevel=0.01, segs=3)
    box("Surround_R", (0.12, 0.06, h + 0.14), (w / 2 + 0.06, -0.01, (h + 0.14) / 2), "steel_brushed", f, bevel=0.01, segs=3)
    box("Surround_T", (w, 0.06, 0.14), (0, -0.01, h + 0.07), "steel_brushed", f, bevel=0.01, segs=3)
    box("Sill", (w + 0.1, 0.18, 0.012), (0, -0.05, 0.006), "steel_dark", f, bevel=0.002)
    for i in range(14):
        box(f"Sill_Groove_{i}", (w + 0.06, 0.004, 0.003), (0, -0.12 + i * 0.011, 0.012), "black_plastic", f, bevel=0)
    # indicator
    box("Indicator", (0.36, 0.03, 0.1), (0, -0.04, h + 0.25), "black_plastic", f, bevel=0.008, segs=3)
    box("Indicator_Glow", (0.14, 0.01, 0.05), (0, -0.056, h + 0.25), "glow_amber", f, bevel=0.002)
    for s in (-1, 1):
        box(f"Arrow_{s}", (0.03, 0.01, 0.03), (s * 0.12, -0.056, h + 0.25), "glow_green" if s > 0 else "black_plastic", f,
            rot=(0, math.radians(45), 0), bevel=0.002)
    # call panel
    cp = empty("Call_Panel", (w / 2 + 0.35, -0.03, 1.1))
    box("Call_Plate", (0.11, 0.015, 0.26), (0, 0, 0), "steel_brushed", cp, bevel=0.006, segs=3)
    bolts("Call_Screw", [(x, -0.009, z) for x in (-0.04, 0.04) for z in (-0.11, 0.11)], "chrome", cp, 0.004, 0.003)
    btn = []
    for nm, z in (("Up", 0.05), ("Down", -0.05)):
        bp = empty(f"Button_{nm}", (0, -0.008, z), cp)
        cyl(f"Button_{nm}_Ring", 0.026, 0.006, (0, -0.002, 0), "chrome", bp, (math.pi / 2, 0, 0), 32, 0.002, 3)
        cyl(f"Button_{nm}_Cap", 0.019, 0.008, (0, -0.006, 0), "glow_amber" if nm == "Up" else "black_plastic", bp,
            (math.pi / 2, 0, 0), 32, 0.003, 3)
        btn.append(bp)
    leaves = []
    for s, nm in ((-1, "L"), (1, "R")):
        lf = empty(f"Door_{nm}", (s * w / 4, 0, 0))
        box(f"Door_{nm}_Skin", (w / 2 - 0.004, 0.035, h - 0.01), (0, 0, h / 2), "steel_brushed", lf, bevel=0.004, segs=3)
        box(f"Door_{nm}_Edge", (0.012, 0.04, h - 0.01), (-s * (w / 4 - 0.006), 0, h / 2), "rubber", lf, bevel=0.003)
        for z in (0.35, 1.2, 1.9):
            box(f"Door_{nm}_Line_{z}", (w / 2 - 0.08, 0.002, 0.004), (0, -0.018, z), "steel_dark", lf, bevel=0)
        leaves.append((lf, s))
    for lf, s in leaves:
        r = tuple(lf.location)
        o = (r[0] + s * (w / 2 - 0.03), r[1], r[2])
        key("Open", lf, "location", [(0, r), (0.3, r), (1.6, o)], desc="Chime pause, then both leaves slide apart.")
        key("Close", lf, "location", [(0, o), (1.5, r)], desc="Both leaves slide together.")
    b = btn[0]
    r = tuple(b.location)
    key("Call", b, "location", [(0, r), (0.08, (r[0], r[1] + 0.004, r[2])), (0.25, r)], desc="The up call button is pressed.")
    socket("Call_Button", (w / 2 + 0.35, -0.12, 1.15), None)
    socket("Stand_Front", (0, -0.7, 0), None)


@prop("trapdoor_wood", "Wooden Trapdoor", "Doors", ["trapdoor", "hatch", "floor", "wood", "iron", "animated"],
      "Plank floor hatch with iron straps, strap hinges, a drop ring pull and a stone-lined frame. Clips: Open, Close, Ring_Lift.")
def trapdoor_wood():
    s = 0.95
    f = empty("Frame")
    for i, (sx, sy, x, y) in enumerate(((s + 0.24, 0.12, 0, -s / 2 - 0.06), (s + 0.24, 0.12, 0, s / 2 + 0.06),
                                        (0.12, s, -s / 2 - 0.06, 0), (0.12, s, s / 2 + 0.06, 0))):
        box(f"Frame_{i}", (sx, sy, 0.08), (x, y, -0.04), "stone_granite", f, bevel=0.012, segs=2)
    box("Shaft", (s, s, 0.02), (0, 0, -0.6), "concrete", f, bevel=0)
    pv = empty("Hatch_Pivot", (0, s / 2, 0.0))
    hat = empty("Hatch", (0, -s / 2, 0), pv)
    for i in range(6):
        pw = s / 6
        box(f"Plank_{i}", (pw - 0.006, s - 0.01, 0.04), (-s / 2 + pw / 2 + i * pw, 0, -0.02), "wood_planks", hat, bevel=0.005, segs=2)
    for y in (-0.3, 0.3):
        box(f"Strap_{y}", (s - 0.02, 0.06, 0.006), (0, y, 0.003), "iron_cast", hat, bevel=0.002)
        bolts(f"Strap_Nail_{y}", [(-s / 2 + 0.05 + k * (s - 0.1) / 5, y, 0.008) for k in range(6)], "iron_cast", hat, 0.007, 0.004, "Z")
    for x in (-0.3, 0.3):
        box(f"Hinge_Strap_{x}", (0.05, 0.3, 0.006), (x, s / 2 - 0.15, 0.003), "iron_cast", hat, bevel=0.002)
        cyl(f"Hinge_Knuckle_{x}", 0.014, 0.1, (x, s / 2, 0.006), "iron_cast", hat, (0, math.pi / 2, 0), 16)
    ring_p = empty("Ring_Pivot", (0, -s / 2 + 0.12, 0.012), hat)
    box("Ring_Plate", (0.08, 0.05, 0.006), (0, 0.0, -0.003), "iron_cast", hat.children[0] if False else hat, bevel=0.002)
    torus("Ring", 0.045, 0.007, (0, -0.045, 0.0), "iron_cast", ring_p, (0, 0, 0), 32, 10)
    r = tuple(ring_p.rotation_euler)
    up = (r[0] - math.radians(80), r[1], r[2])
    key("Ring_Lift", ring_p, "rotation_euler", [(0, r), (0.3, up), (0.6, up), (0.9, r)], desc="The ring is lifted and dropped.")
    key("Open", ring_p, "rotation_euler", [(0, r), (0.25, up), (1.3, up), (1.7, r)])
    rest = tuple(pv.rotation_euler)
    op = (rest[0] + math.radians(105), rest[1], rest[2])
    key("Open", pv, "rotation_euler", [(0, rest), (0.3, rest), (1.7, op)], desc="Ring lifted, then the hatch swings up past vertical.")
    key("Close", pv, "rotation_euler", [(0, op), (0.3, (op[0] - math.radians(12), op[1], op[2])), (1.0, rest)],
        desc="Pushed over and dropped shut.")
    socket("Ring", (0, -0.1, 0.05), hat)
    socket("Stand", (0, -s / 2 - 0.35, 0), None)


@prop("gate_iron", "Wrought Iron Gate", "Doors", ["gate", "iron", "fence", "garden", "stone", "animated"],
      "Wrought iron garden gate with spear finials, scroll collars and a latch between two capped stone pillars. Clips: Open, Close, Latch.")
def gate_iron():
    w, h = 1.3, 1.5
    f = empty("Frame")
    for s in (-1, 1):
        x = s * (w / 2 + 0.2)
        box(f"Pillar_{s}", (0.36, 0.36, 1.75), (x, 0, 0.875), "stone_sandstone", f, bevel=0.012, segs=2)
        box(f"Pillar_Band_{s}", (0.4, 0.4, 0.06), (x, 0, 1.4), "stone_sandstone", f, bevel=0.01, segs=2)
        box(f"Cap_{s}", (0.44, 0.44, 0.08), (x, 0, 1.79), "stone_sandstone", f, bevel=0.015, segs=3)
        cyl(f"Cap_Dome_{s}", 0.13, 0.14, (x, 0, 1.9), "stone_sandstone", f, verts=24, r2=0.04, bevel=0.01)
        sphere(f"Cap_Ball_{s}", 0.08, (x, 0, 2.02), "stone_sandstone", f, 3)
    pv = empty("Gate_Pivot", (-w / 2, 0, 0.1))
    g = empty("Gate", (0, 0, 0), pv)
    iron = "iron_cast"
    box("Rail_Bottom", (w, 0.03, 0.04), (w / 2, 0, 0.02), iron, g, bevel=0.006)
    box("Rail_Mid", (w, 0.025, 0.03), (w / 2, 0, 0.38), iron, g, bevel=0.006)
    box("Rail_Top", (w, 0.03, 0.04), (w / 2, 0, h - 0.15), iron, g, bevel=0.006)
    box("Stile_Hinge", (0.05, 0.05, h + 0.02), (0.025, 0, (h + 0.02) / 2), iron, g, bevel=0.008)
    box("Stile_Latch", (0.05, 0.05, h - 0.1), (w - 0.025, 0, (h - 0.1) / 2), iron, g, bevel=0.008)
    nb = 11
    for i in range(nb):
        x = 0.07 + i * (w - 0.14) / (nb - 1)
        # arch the top: bars taller in the middle
        top = h - 0.12 + 0.18 * math.sin(math.pi * (i / (nb - 1)))
        cyl(f"Bar_{i}", 0.011, top, (x, 0, top / 2), iron, g, verts=10, bevel=0.002)
        cyl(f"Finial_{i}", 0.022, 0.09, (x, 0, top + 0.045), iron, g, verts=8, r2=0.0, bevel=0.002)
        cyl(f"Collar_{i}", 0.018, 0.03, (x, 0, 0.38), iron, g, verts=12, bevel=0.004)
        if i < nb - 1:
            xm = x + (w - 0.14) / (nb - 1) / 2
            torus(f"Scroll_{i}", 0.04, 0.006, (xm, 0, 0.2), iron, g, (math.pi / 2, 0, 0), 20, 6)
    for z in (0.25, h - 0.25):
        cyl(f"Hinge_Pin_{z}", 0.02, 0.12, (-0.01, 0, z), iron, pv, verts=12)
        box(f"Hinge_Bracket_{z}", (0.2, 0.03, 0.03), (-0.1, 0, z), iron, f, bevel=0.006)
    lp = empty("Latch_Pivot", (w - 0.02, -0.04, 0.95), g)
    box("Latch_Bar", (0.24, 0.015, 0.025), (0.1, 0, 0), iron, lp, bevel=0.006)
    sphere("Latch_Knob", 0.02, (0.0, -0.02, 0), iron, lp, 2)
    r = tuple(lp.rotation_euler)
    up = (r[0], r[1] + math.radians(-40), r[2])
    key("Latch", lp, "rotation_euler", [(0, r), (0.25, up), (0.6, up), (0.85, r)], desc="The latch bar is lifted and dropped.")
    key("Open", lp, "rotation_euler", [(0, r), (0.25, up), (0.7, up), (1.0, r)])
    rest = tuple(pv.rotation_euler)
    op = (rest[0], rest[1], rest[2] + math.radians(-95))
    key("Open", pv, "rotation_euler", [(0, rest), (0.35, rest), (1.9, op)], desc="Latch lifted, then the gate swings slowly open.")
    key("Close", pv, "rotation_euler", [(0, op), (1.4, rest)], desc="Swings shut and settles on the latch.")
    socket("Latch", (w - 0.04, -0.1, 0.95), g)
    socket("Stand_Front", (0.2, -0.6, 0), None)


@prop("locker_bank", "Steel Locker Bank", "Containers", ["locker", "metal", "storage", "school", "gym", "animated"],
      "Three ventilated steel lockers with number plates, recessed handles and padlock hasps, each door animated. Clips: Open_1-3, Close_1-3, Slam_1.")
def locker_bank():
    n, w, d, h = 3, 0.38, 0.45, 1.85
    body = empty("Body")
    mat = "steel_painted_green"
    W = n * w
    box("Back", (W, 0.01, h), (0, d / 2 - 0.005, h / 2), mat, body, bevel=0.003)
    box("Top", (W + 0.02, d + 0.02, 0.02), (0, 0, h), mat, body, bevel=0.005)
    box("Base", (W, d - 0.05, 0.1), (0, 0.02, 0.05), "steel_dark", body, bevel=0.005)
    for i in range(n + 1):
        box(f"Divider_{i}", (0.012, d, h - 0.1), (-W / 2 + i * w, 0, 0.1 + (h - 0.1) / 2), mat, body, bevel=0.003)
    for i in range(n):
        x0 = -W / 2 + i * w
        box(f"Shelf_{i}", (w - 0.02, d - 0.05, 0.01), (x0 + w / 2, 0.02, h - 0.3), mat, body, bevel=0.002)
        box(f"Hook_Bar_{i}", (w - 0.06, 0.01, 0.01), (x0 + w / 2, 0.05, h - 0.4), "chrome", body, bevel=0.003)
        pv = empty(f"Door_{i + 1}_Pivot", (x0 + 0.008, -d / 2, 0.11))
        dw, dh = w - 0.016, h - 0.13
        box(f"Door_{i + 1}_Skin", (dw, 0.02, dh), (dw / 2, -0.01, dh / 2), mat, pv, bevel=0.006, segs=3)
        box(f"Door_{i + 1}_Lip", (0.02, 0.03, dh), (dw - 0.01, 0.005, dh / 2), mat, pv, bevel=0.005)
        for k in range(6):
            for zbase in (dh - 0.18, 0.1):
                box(f"Door_{i + 1}_Vent_{zbase}_{k}", (dw - 0.12, 0.012, 0.012), (dw / 2, -0.016, zbase + k * 0.022), "black_plastic",
                    pv, bevel=0.005, segs=2)
        box(f"Door_{i + 1}_Number", (0.07, 0.004, 0.04), (dw / 2, -0.022, dh - 0.26), "brass", pv, bevel=0.002)
        box(f"Door_{i + 1}_Handle_Recess", (0.04, 0.01, 0.12), (dw - 0.06, -0.019, dh * 0.52), "steel_dark", pv, bevel=0.004)
        box(f"Door_{i + 1}_Handle", (0.025, 0.02, 0.09), (dw - 0.06, -0.03, dh * 0.52), "chrome", pv, bevel=0.006, segs=3)
        box(f"Door_{i + 1}_Hasp", (0.02, 0.025, 0.035), (dw - 0.06, -0.025, dh * 0.52 - 0.1), "chrome", pv, bevel=0.004)
        for z in (0.2, dh - 0.2):
            cyl(f"Door_{i + 1}_Hinge_{z}", 0.007, 0.06, (0, -0.02, z), "steel_dark", pv, verts=10)
        swing(f"{i + 1}:", pv, 2, math.radians(-110), slam=(i == 0), rattle=False)
        socket(f"Handle_{i + 1}", (x0 + w - 0.07, -d / 2 - 0.08, 0.11 + dh * 0.52), None)
    for k in list(_clips):
        if ":" in k:
            num, c = k.split(":")
            nk = f"{c}_{num}"
            _clips[nk] = _clips.pop(k)
            info = _clip_info.pop(k)
            info["name"] = nk
            _clip_info[nk] = info
    socket("Stand_Front", (0, -0.7, 0), None)


@prop("door_vault", "Bank Vault Door", "Doors", ["door", "vault", "bank", "safe", "heavy", "metal", "animated"],
      "Round steel vault door with a spoked wheel, ten locking bolts, a massive hinge and a concrete surround. Clips: Wheel_Unlock, Open, Close, Wheel_Lock.")
def door_vault():
    R, T = 1.0, 0.55
    f = empty("Frame")
    box("Wall", (3.2, 0.6, 3.0), (0, 0.32, 1.5), "concrete", f, bevel=0.01)
    cyl("Frame_Ring", R + 0.15, 0.1, (0, 0.0, 1.25), "steel_dark", f, (math.pi / 2, 0, 0), 64, 0.01, 3)
    pv = empty("Door_Pivot", (-R - 0.08, -0.1, 1.25))
    door = empty("Door", (R + 0.08, 0, 0), pv)
    cyl("Door_Body", R - 0.01, T, (0, 0.18, 0), "steel_brushed", door, (math.pi / 2, 0, 0), 72, 0.03, 4)
    for k, rr in enumerate((0.86, 0.6)):
        torus(f"Door_Ring_{k}", rr, 0.012, (0, -0.1, 0), "steel_dark", door, (math.pi / 2, 0, 0), 64, 8)
    bolts_p = empty("Bolts", (0, 0, 0), door)
    for i in range(10):
        a = 2 * math.pi * i / 10
        cyl(f"Bolt_{i}", 0.045, 0.22, (math.cos(a) * (R - 0.06), 0.18, math.sin(a) * (R - 0.06)), "chrome", bolts_p,
            (0, math.pi / 2, 0) if False else (0, 0, 0), 20, 0.01, 2)
    # bolts as radial cylinders: rotate each to point outward
    for i, b in enumerate([c for c in bolts_p.children]):
        a = 2 * math.pi * i / 10
        b.rotation_euler = (0, -a + math.pi / 2, 0)
    wp = empty("Wheel_Pivot", (0, -0.13, 0), door)
    cyl("Wheel_Hub", 0.1, 0.12, (0, -0.02, 0), "chrome", wp, (math.pi / 2, 0, 0), 32, 0.01, 3)
    torus("Wheel_Rim", 0.36, 0.022, (0, -0.08, 0), "chrome", wp, (math.pi / 2, 0, 0), 64, 12)
    for i in range(5):
        a = 2 * math.pi * i / 5
        box(f"Wheel_Spoke_{i}", (0.34, 0.03, 0.03), (math.cos(a) * 0.19, -0.07, math.sin(a) * 0.19), "chrome", wp,
            (0, -a, 0), bevel=0.012, segs=3)
        sphere(f"Wheel_Knob_{i}", 0.032, (math.cos(a) * 0.4, -0.08, math.sin(a) * 0.4), "chrome", wp, 2)
    box("Hinge_Block", (0.3, 0.3, 1.2), (-R - 0.08 + 0.15, -0.12, 0), "steel_dark", pv, bevel=0.02, segs=3)
    for z in (-0.45, 0.0, 0.45):
        cyl(f"Hinge_Barrel_{z}", 0.09, 0.3, (0, -0.12, z), "chrome", pv, verts=32, bevel=0.01)
    box("Dial_Plate", (0.18, 0.02, 0.18), (0.55, -0.11, 0.5), "steel_dark", door, bevel=0.01)
    cyl("Dial", 0.06, 0.04, (0.55, -0.13, 0.5), "chrome", door, (math.pi / 2, 0, 0), 48, 0.006, 3)
    wr = tuple(wp.rotation_euler)
    spun = (wr[0], wr[1] + math.radians(-540), wr[2])
    key("Wheel_Unlock", wp, "rotation_euler", [(0, wr), (2.0, spun)], desc="The wheel turns one and a half turns.")
    key("Wheel_Lock", wp, "rotation_euler", [(0, spun), (2.0, wr)], desc="The wheel turns back, locking the bolts.")
    br = tuple(bolts_p.scale)
    key("Wheel_Unlock", bolts_p, "scale", [(0, br), (0.4, br), (2.0, (0.9, 1, 0.9))])
    key("Wheel_Lock", bolts_p, "scale", [(0, (0.9, 1, 0.9)), (1.6, (0.9, 1, 0.9)), (2.0, br)])
    rest = tuple(pv.rotation_euler)
    op = (rest[0], rest[1], rest[2] + math.radians(-100))
    key("Open", pv, "rotation_euler", [(0, rest), (0.6, (rest[0], rest[1], rest[2] - math.radians(3))), (4.0, op)],
        desc="The heavy door creeps, then swings open over four seconds.")
    key("Open", bolts_p, "scale", [(0, (0.9, 1, 0.9)), (4.0, (0.9, 1, 0.9))])
    key("Close", pv, "rotation_euler", [(0, op), (3.5, rest)], desc="Swings shut over three and a half seconds.")
    key("Close", bolts_p, "scale", [(0, (0.9, 1, 0.9)), (3.5, (0.9, 1, 0.9))])
    socket("Wheel", (0.4, -0.3, 0), door)
    socket("Stand_Front", (0.6, -1.1, -1.25), pv)


@prop("chest_treasure", "Treasure Chest", "Containers", ["chest", "treasure", "wood", "iron", "loot", "animated"],
      "Barrel-topped plank chest with iron bands, corner brackets, a brass lock plate, side handles and a gold-filled interior. Clips: Open, Close, Locked_Rattle.")
def chest_treasure():
    W, D, H = 0.9, 0.55, 0.45
    b = empty("Body")
    for i in range(4):
        z = 0.04 + i * (H - 0.04) / 4 + (H - 0.04) / 8
        box(f"Board_F_{i}", (W, 0.03, (H - 0.04) / 4 - 0.004), (0, -D / 2 + 0.015, z), "wood_crate", b, bevel=0.005, segs=2)
        box(f"Board_B_{i}", (W, 0.03, (H - 0.04) / 4 - 0.004), (0, D / 2 - 0.015, z), "wood_crate", b, bevel=0.005, segs=2)
    for s in (-1, 1):
        box(f"Side_{s}", (0.03, D - 0.06, H - 0.04), (s * (W / 2 - 0.015), 0, H / 2 + 0.02), "wood_crate", b, bevel=0.005)
    box("Floor", (W - 0.06, D - 0.06, 0.03), (0, 0, 0.055), "wood_crate", b, bevel=0.003)
    for s in (-1, 1):
        for sy in (-1, 1):
            box(f"Foot_{s}_{sy}", (0.07, 0.07, 0.04), (s * (W / 2 - 0.035), sy * (D / 2 - 0.035), 0.02), "iron_cast", b, bevel=0.006)
            box(f"Corner_{s}_{sy}", (0.06, 0.06, H - 0.04), (s * (W / 2 - 0.02), sy * (D / 2 - 0.02), H / 2 + 0.02), "iron_cast", b,
                bevel=0.004)
    for x in (-0.27, 0.27):
        box(f"Band_F_{x}", (0.05, 0.006, H - 0.04), (x, -D / 2 - 0.002, H / 2 + 0.02), "iron_cast", b, bevel=0.002)
        box(f"Band_B_{x}", (0.05, 0.006, H - 0.04), (x, D / 2 + 0.002, H / 2 + 0.02), "iron_cast", b, bevel=0.002)
        bolts(f"Band_Rivet_{x}", [(x, -D / 2 - 0.006, 0.08 + k * 0.1) for k in range(4)], "iron_cast", b, 0.007, 0.004)
    for s in (-1, 1):
        hp = empty(f"Handle_{s}", (s * (W / 2 + 0.01), 0, H * 0.65), b)
        box(f"Handle_Plate_{s}", (0.006, 0.12, 0.05), (0, 0, 0), "iron_cast", hp, bevel=0.002)
        torus(f"Handle_Ring_{s}", 0.05, 0.008, (s * 0.012, 0, -0.04), "iron_cast", hp, (0, math.pi / 2, 0), 24, 8)
    box("Lock_Plate", (0.1, 0.01, 0.12), (0, -D / 2 - 0.004, H - 0.06), "brass", b, bevel=0.004, segs=2)
    box("Keyhole", (0.012, 0.004, 0.03), (0, -D / 2 - 0.01, H - 0.07), "black_plastic", b, bevel=0.002)
    # treasure inside
    box("Gold_Bed", (W - 0.08, D - 0.08, 0.06), (0, 0, H - 0.08), "gold", b, bevel=0.02)
    for i in range(28):
        a = i * 2.39996
        rr = 0.03 + 0.012 * i
        x, y = math.cos(a) * min(rr, W / 2 - 0.08), math.sin(a) * min(rr, D / 2 - 0.08) * 0.9
        cyl(f"Coin_{i}", 0.022, 0.005, (x, y, H - 0.045 + (i % 3) * 0.004), "gold", b, (0.3 * (i % 5 - 2), 0.2 * (i % 3 - 1), 0), 16)
    # lid
    pv = empty("Lid_Pivot", (0, D / 2, H))
    lid = empty("Lid", (0, -D / 2, 0), pv)
    n = 7
    for i in range(n):
        a0 = math.pi * i / n
        a1 = math.pi * (i + 1) / n
        am = (a0 + a1) / 2
        r = D / 2
        y = -math.cos(am) * r
        z = math.sin(am) * r * 0.55
        seg = 2 * r * math.sin((a1 - a0) / 2)
        box(f"Lid_Slat_{i}", (W - 0.02, seg * 1.02, 0.03), (0, y, z), "wood_crate", lid, (-(math.pi / 2 - am) * 0.95, 0, 0),
            bevel=0.005)
    for s in (-1, 1):
        cyl(f"Lid_End_{s}", D / 2, 0.03, (s * (W / 2 - 0.015), 0, 0), "wood_crate", lid, (0, math.pi / 2, 0), 32, 0.004)
        lid.children[-1].scale = (1, 1, 0.55)
    for x in (-0.27, 0.27):
        torus(f"Lid_Band_{x}", D / 2 + 0.012, 0.01, (x, 0, 0), "iron_cast", lid, (0, math.pi / 2, 0), 48, 6)
    box("Lid_Hasp", (0.06, 0.012, 0.1), (0, -D / 2 - 0.008, 0.0), "brass", lid, bevel=0.003)
    for c in lid.children:
        if c.name.startswith(("Lid_End", "Lid_Band")):
            # flatten the end caps and bands to the lid profile, keep the lower half hidden in the body
            c.scale = (1, 1, 0.55)
    swing("", pv, 0, math.radians(-105), open_s=1.0, close_s=0.7, slam=False, rattle=False)
    rest = tuple(pv.rotation_euler)
    j = (rest[0] - math.radians(1.5), rest[1], rest[2])
    key("Locked_Rattle", pv, "rotation_euler", [(0, rest)] + [p for i in range(5) for p in ((0.1 + i * 0.18, j), (0.19 + i * 0.18, rest))] + [(1.1, rest)],
        desc="The lid is forced but held by the lock.")
    socket("Lid_Front", (0, -D / 2 - 0.08, H + 0.05), None)
    socket("Stand_Front", (0, -0.75, 0), None)


@prop("dresser_drawers", "Oak Chest of Drawers", "Furniture", ["dresser", "drawers", "furniture", "wood", "bedroom", "animated"],
      "Three-drawer oak dresser with a moulded top, plinth, dovetailed drawer boxes and brass knobs. Clips: Open_Drawer_1-3, Close_Drawer_1-3.")
def dresser_drawers():
    W, D, H = 1.0, 0.48, 0.86
    b = empty("Body")
    m = "wood_dark"
    box("Top", (W + 0.04, D + 0.03, 0.03), (0, -0.005, H - 0.015), m, b, bevel=0.01, segs=3)
    box("Plinth", (W, D - 0.02, 0.08), (0, 0.0, 0.04), m, b, bevel=0.008, segs=2)
    for s in (-1, 1):
        box(f"Side_{s}", (0.02, D, H - 0.11), (s * (W / 2 - 0.01), 0, 0.08 + (H - 0.11) / 2), m, b, bevel=0.004)
    box("Back", (W - 0.04, 0.01, H - 0.11), (0, D / 2 - 0.005, 0.08 + (H - 0.11) / 2), m, b, bevel=0.002)
    dh = (H - 0.15) / 3
    for i in range(3):
        z0 = 0.09 + i * dh
        box(f"Divider_{i}", (W - 0.04, D - 0.02, 0.015), (0, 0, z0 - 0.0075), m, b, bevel=0.003)
        dp = empty(f"Drawer_{3 - i}", (0, 0, z0))
        box(f"Drawer_{3 - i}_Front", (W - 0.05, 0.022, dh - 0.012), (0, -D / 2 + 0.011, dh / 2), m, dp, bevel=0.006, segs=3)
        box(f"Drawer_{3 - i}_Face", (W - 0.11, 0.008, dh - 0.07), (0, -D / 2 - 0.002, dh / 2), m, dp, bevel=0.012, segs=3)
        for s in (-1, 1):
            box(f"Drawer_{3 - i}_Side_{s}", (0.012, D - 0.06, dh - 0.04), (s * (W / 2 - 0.04), 0.01, dh / 2 - 0.005), "wood_crate", dp,
                bevel=0.002)
        box(f"Drawer_{3 - i}_Back", (W - 0.08, 0.012, dh - 0.04), (0, D / 2 - 0.035, dh / 2 - 0.005), "wood_crate", dp, bevel=0.002)
        box(f"Drawer_{3 - i}_Bottom", (W - 0.08, D - 0.06, 0.006), (0, 0.01, 0.012), "wood_crate", dp, bevel=0.001)
        for kx in (-0.25, 0.25):
            cyl(f"Drawer_{3 - i}_Knob_Base_{kx}", 0.016, 0.012, (kx, -D / 2 - 0.012, dh / 2), "brass", dp, (math.pi / 2, 0, 0), 24, 0.003)
            sphere(f"Drawer_{3 - i}_Knob_{kx}", 0.018, (kx, -D / 2 - 0.03, dh / 2), "brass", dp, 2, (1, 0.8, 1))
        r = tuple(dp.location)
        o = (r[0], r[1] - D * 0.62, r[2])
        key(f"Open_Drawer_{3 - i}", dp, "location", [(0, r), (0.7, o)], desc=f"Drawer {3 - i} (1 = top) slides out.")
        key(f"Close_Drawer_{3 - i}", dp, "location", [(0, o), (0.55, r)], desc=f"Drawer {3 - i} (1 = top) is pushed shut.")
        socket(f"Drawer_{3 - i}", (0, -D / 2 - 0.09, z0 + dh / 2), None)
    socket("Stand_Front", (0, -0.75, 0), None)


@prop("lever_wall", "Wall Lever", "Interactive", ["lever", "switch", "industrial", "wall", "animated"],
      "Heavy industrial wall lever with a bolted housing, slotted guide, rubber grip, red knob and status lamps. Clips: Pull_Down, Push_Up.")
def lever_wall():
    b = empty("Base", (0, 0, 1.1))
    box("Back_Plate", (0.26, 0.02, 0.46), (0, 0.0, 0), "steel_painted_yellow", b, bevel=0.008, segs=3)
    bolts("Plate_Bolt", [(x, -0.012, z) for x in (-0.1, 0.1) for z in (-0.2, 0.2)], "steel_dark", b, 0.012, 0.008)
    box("Housing", (0.12, 0.09, 0.3), (0, -0.055, 0), "steel_dark", b, bevel=0.012, segs=3)
    box("Guide_Slot", (0.03, 0.01, 0.26), (0, -0.101, 0), "black_plastic", b, bevel=0.004)
    for z, mat in ((0.19, "glow_green"), (-0.19, "glow_red")):
        cyl(f"Lamp_Ring_{z}", 0.022, 0.012, (0.09, -0.016, z), "chrome", b, (math.pi / 2, 0, 0), 24, 0.002)
        sphere(f"Lamp_{z}", 0.016, (0.09, -0.024, z), mat, b, 2, (1, 0.6, 1))
    pv = empty("Lever_Pivot", (0, -0.07, 0), b)
    cyl("Pivot_Hub", 0.04, 0.14, (0, 0, 0), "steel_brushed", pv, (0, math.pi / 2, 0), 32, 0.006, 3)
    box("Arm", (0.035, 0.035, 0.36), (0, -0.05, 0.18), "steel_brushed", pv, (math.radians(-12), 0, 0), bevel=0.01, segs=3)
    cyl("Grip", 0.028, 0.11, (0, -0.09, 0.36), "rubber", pv, (math.radians(-12), 0, 0), 24, 0.008, 3)
    sphere("Knob", 0.045, (0, -0.1, 0.43), "red_plastic", pv, 3)
    rest = tuple(pv.rotation_euler)
    down = (rest[0] + math.radians(-150), rest[1], rest[2])
    key("Pull_Down", pv, "rotation_euler", [(0, rest), (0.2, (rest[0] + math.radians(-8), 0, 0)), (0.75, down), (0.85, (down[0] + 0.04, 0, 0)), (0.95, down)],
        desc="Resists, then is hauled down to the lower stop.")
    key("Push_Up", pv, "rotation_euler", [(0, down), (0.7, rest)], desc="Pushed back up to the top stop.")
    socket("Grip", (0, -0.2, 1.1 + 0.36), None)
    socket("Stand_Front", (0, -0.5, 0), None)


@prop("button_panel", "Emergency Button Panel", "Interactive", ["button", "switch", "panel", "emergency", "industrial", "animated"],
      "Wall-mounted yellow control box with a red mushroom push button in a guard collar, lit status ring and warning labels. Clips: Press, Press_Hold.")
def button_panel():
    b = empty("Box", (0, 0, 1.25))
    box("Housing", (0.2, 0.09, 0.26), (0, -0.045, 0), "steel_painted_yellow", b, bevel=0.015, segs=3)
    box("Gasket", (0.18, 0.004, 0.24), (0, -0.092, 0), "rubber", b, bevel=0.004)
    bolts("Housing_Screw", [(x, -0.095, z) for x in (-0.08, 0.08) for z in (-0.11, 0.11)], "chrome", b, 0.006, 0.004)
    box("Face_Plate", (0.16, 0.003, 0.15), (0, -0.0945, 0.02), "black_plastic", b, bevel=0.002)
    for i in range(6):
        # short chevrons kept inside the face plate border
        box(f"Hazard_{i}", (0.012, 0.002, 0.04), (-0.065 + i * 0.026, -0.0965, -0.035), "hazard_yellow", b,
            (0, math.radians(35), 0), bevel=0)
        box(f"Hazard_T_{i}", (0.012, 0.002, 0.04), (-0.065 + i * 0.026, -0.0965, 0.075), "hazard_yellow", b,
            (0, math.radians(35), 0), bevel=0)
    cyl("Guard_Collar", 0.055, 0.03, (0, -0.105, 0.02), "steel_painted_yellow", b, (math.pi / 2, 0, 0), 32, 0.006, 3)
    torus("Status_Ring", 0.046, 0.005, (0, -0.121, 0.02), "glow_green", b, (math.pi / 2, 0, 0), 48, 8)
    bp = empty("Button_Pivot", (0, -0.12, 0.02), b)
    cyl("Button_Stem", 0.02, 0.03, (0, -0.005, 0), "chrome", bp, (math.pi / 2, 0, 0), 24)
    cyl("Button_Cap", 0.042, 0.022, (0, -0.03, 0), "red_plastic", bp, (math.pi / 2, 0, 0), 48, 0.01, 4)
    sphere("Button_Dome", 0.04, (0, -0.04, 0), "red_plastic", bp, 3, (1, 0.35, 1))
    box("Label", (0.14, 0.003, 0.03), (0, -0.093, -0.095), "paper", b, bevel=0.001)
    r = tuple(bp.location)
    d = (r[0], r[1] + 0.014, r[2])
    key("Press", bp, "location", [(0, r), (0.08, d), (0.2, d), (0.35, r)], desc="Pressed and released.")
    key("Press_Hold", bp, "location", [(0, r), (0.08, d), (1.0, d)], desc="Pressed and held in.")
    socket("Button", (0, -0.22, 1.27), None)
    socket("Stand_Front", (0, -0.5, 0), None)


@prop("valve_wheel", "Pipe Valve", "Interactive", ["valve", "pipe", "wheel", "industrial", "steam", "animated"],
      "Flanged gate valve on a pipe run with bolted flanges, a yoke, a rising stem and a five-spoke hand wheel. Clips: Turn_Open, Turn_Close, Turn_Loop.")
def valve_wheel():
    b = empty("Pipe", (0, 0, 0.9))
    cyl("Pipe_L", 0.07, 0.9, (-0.6, 0, 0), "steel_painted_red", b, (0, math.pi / 2, 0), 32, 0.004)
    cyl("Pipe_R", 0.07, 0.9, (0.6, 0, 0), "steel_painted_red", b, (0, math.pi / 2, 0), 32, 0.004)
    for s in (-1, 1):
        cyl(f"Flange_{s}", 0.13, 0.03, (s * 0.15, 0, 0), "iron_cast", b, (0, math.pi / 2, 0), 40, 0.006, 3)
        for k in range(8):
            a = 2 * math.pi * k / 8
            cyl(f"Flange_Bolt_{s}_{k}", 0.012, 0.06, (s * 0.15, math.cos(a) * 0.105, math.sin(a) * 0.105), "steel_dark", b,
                (0, math.pi / 2, 0), 6, 0.002, 1)
    sphere("Valve_Body", 0.13, (0, 0, 0), "iron_cast", b, 3, (1.0, 0.85, 1.0))
    cyl("Bonnet", 0.08, 0.14, (0, 0, 0.16), "iron_cast", b, verts=32, bevel=0.008)
    box("Yoke_L", (0.025, 0.04, 0.2), (-0.05, 0, 0.32), "iron_cast", b, bevel=0.006)
    box("Yoke_R", (0.025, 0.04, 0.2), (0.05, 0, 0.32), "iron_cast", b, bevel=0.006)
    box("Yoke_Top", (0.13, 0.05, 0.03), (0, 0, 0.43), "iron_cast", b, bevel=0.006)
    stem = empty("Stem", (0, 0, 0.3), b)
    cyl("Stem_Rod", 0.012, 0.32, (0, 0, 0.12), "steel_brushed", stem, verts=12)
    wp = empty("Wheel_Pivot", (0, 0, 0.47), b)
    torus("Wheel_Rim", 0.17, 0.016, (0, 0, 0), "steel_painted_red", wp, (0, 0, 0), 64, 12)
    cyl("Wheel_Hub", 0.03, 0.04, (0, 0, 0), "steel_dark", wp, verts=24, bevel=0.006)
    for i in range(5):
        a = 2 * math.pi * i / 5
        box(f"Wheel_Spoke_{i}", (0.16, 0.018, 0.014), (math.cos(a) * 0.09, math.sin(a) * 0.09, 0), "steel_painted_red", wp, (0, 0, a),
            bevel=0.006, segs=2)
    for i in range(3):
        box(f"Support_{i}", (0.06, 0.18, 0.84 - 0.07), (-0.85 + i * 0.85, 0, -0.9 + (0.84 - 0.07) / 2 + 0.0), "steel_dark", b, bevel=0.008)
    wr = tuple(wp.rotation_euler)
    turns = math.radians(720)
    sr = tuple(stem.location)
    key("Turn_Open", wp, "rotation_euler", [(0, wr), (2.4, (wr[0], wr[1], wr[2] + turns))], desc="Two turns anticlockwise; the stem rises.")
    key("Turn_Open", stem, "location", [(0, sr), (2.4, (sr[0], sr[1], sr[2] + 0.06))])
    key("Turn_Close", wp, "rotation_euler", [(0, (wr[0], wr[1], wr[2] + turns)), (2.4, wr)], desc="Two turns clockwise; the stem lowers.")
    key("Turn_Close", stem, "location", [(0, (sr[0], sr[1], sr[2] + 0.06)), (2.4, sr)])
    key("Turn_Loop", wp, "rotation_euler", [(0, wr), (1.2, (wr[0], wr[1], wr[2] + math.radians(360)))], loop=True,
        desc="One full turn for a looping crank (pair with Valve_Turn_Loop).")
    socket("Wheel", (0.17, 0, 1.37), None)
    socket("Stand_Front", (0, -0.55, 0), None)


@prop("crate_wood", "Wooden Crate", "Containers", ["crate", "box", "wood", "cargo", "static"],
      "Framed pine shipping crate with corner battens, diagonal braces and nail heads. Stackable 0.8 m cube.")
def crate_wood():
    S = 0.8
    b = empty("Crate")
    t = 0.022
    for face, (n, rot) in {"F": ((0, -1, 0), (0, 0, 0)), "B": ((0, 1, 0), (0, 0, math.pi)), "L": ((-1, 0, 0), (0, 0, -math.pi / 2)),
                            "R": ((1, 0, 0), (0, 0, math.pi / 2))}.items():
        fp = empty(f"Face_{face}", (n[0] * (S / 2 - t / 2), n[1] * (S / 2 - t / 2), 0), b, rot)
        for i in range(4):
            box(f"{face}_Board_{i}", (S - 2 * t, t, S / 4 - 0.004), (0, 0, S / 8 + i * S / 4), "wood_crate", fp, bevel=0.004, segs=2)
        box(f"{face}_Batten_T", (S - 0.004, 0.02, 0.09), (0, -0.02, S - 0.045), "wood_crate", fp, bevel=0.005)
        box(f"{face}_Batten_B", (S - 0.004, 0.02, 0.09), (0, -0.02, 0.045), "wood_crate", fp, bevel=0.005)
        box(f"{face}_Batten_L", (0.09, 0.02, S - 0.18), (-S / 2 + 0.045, -0.02, S / 2), "wood_crate", fp, bevel=0.005)
        box(f"{face}_Batten_R", (0.09, 0.02, S - 0.18), (S / 2 - 0.045, -0.02, S / 2), "wood_crate", fp, bevel=0.005)
        ang = math.atan2(S - 0.18, S - 0.18)
        box(f"{face}_Brace", (math.hypot(S - 0.2, S - 0.2), 0.016, 0.085), (0, -0.018, S / 2), "wood_crate", fp, (0, -ang, 0), bevel=0.005)
        nails = [(x, -0.031, z) for x in (-S / 2 + 0.045, S / 2 - 0.045) for z in (0.045, S - 0.045)]
        nails += [(x, -0.031, z) for x in (-0.2, 0.2) for z in (0.045, S - 0.045)]
        bolts(f"{face}_Nail", nails, "iron_cast", fp, 0.006, 0.003)
    for z, nm in ((t / 2, "Bottom"), (S - t / 2, "Top")):
        for i in range(4):
            box(f"{nm}_Board_{i}", (S - 0.004, S / 4 - 0.004, t), (0, -S / 2 + S / 8 + i * S / 4, z), "wood_crate", b, bevel=0.004)
    for i in range(3):
        box(f"Top_Batten_{i}", (S - 0.004, 0.08, 0.02), (0, -S / 2 + 0.06 + i * (S - 0.12) / 2, S + 0.01), "wood_crate", b, bevel=0.005)


@prop("crate_military", "Military Supply Crate", "Containers", ["crate", "military", "ammo", "metal", "loot", "animated"],
      "Olive steel supply crate with ribbed sides, toggle latches, rope handles, stencil plate and a hinged lid. Clips: Open, Close.")
def crate_military():
    W, D, H = 1.0, 0.55, 0.42
    b = empty("Body")
    m = "steel_painted_green"
    box("Shell", (W, D, H - 0.06), (0, 0, (H - 0.06) / 2), m, b, bevel=0.02, segs=3)
    for x in (-0.3, 0.0, 0.3):
        box(f"Rib_F_{x}", (0.04, 0.012, H - 0.12), (x, -D / 2 - 0.004, (H - 0.06) / 2), m, b, bevel=0.006)
        box(f"Rib_B_{x}", (0.04, 0.012, H - 0.12), (x, D / 2 + 0.004, (H - 0.06) / 2), m, b, bevel=0.006)
    box("Stencil_Plate", (0.2, 0.004, 0.08), (-0.15, -D / 2 - 0.004, 0.2), "paper", b, bevel=0.001)
    box("Stencil_Band", (0.16, 0.005, 0.012), (-0.15, -D / 2 - 0.006, 0.2), "black_plastic", b, bevel=0)
    for s in (-1, 1):
        box(f"Skid_{s}", (W - 0.06, 0.06, 0.03), (0, s * (D / 2 - 0.06), -0.0), "steel_dark", b, bevel=0.006)
        box(f"Handle_Block_{s}", (0.012, 0.16, 0.06), (s * (W / 2 + 0.006), 0, H * 0.55), "steel_dark", b, bevel=0.003)
        torus(f"Rope_{s}", 0.065, 0.012, (s * (W / 2 + 0.02), 0, H * 0.5), "fabric_grey", b, (0, math.pi / 2, 0), 32, 8)
    pv = empty("Lid_Pivot", (0, D / 2, H - 0.06))
    lid = empty("Lid", (0, -D / 2, 0), pv)
    box("Lid_Shell", (W + 0.012, D + 0.012, 0.07), (0, 0, 0.035), m, lid, bevel=0.02, segs=3)
    box("Lid_Panel", (W - 0.16, D - 0.14, 0.012), (0, 0, 0.073), m, lid, bevel=0.01, segs=3)
    latches = []
    for x in (-0.32, 0.32):
        lp = empty(f"Latch_{x}", (x, -D / 2 - 0.02, -0.02), b)
        box(f"Latch_{x}_Lever", (0.05, 0.014, 0.08), (0, 0, 0.03), "steel_brushed", lp, bevel=0.006)
        box(f"Latch_{x}_Base", (0.07, 0.01, 0.04), (0, 0.008, -0.02), "steel_brushed", lp, bevel=0.004)
        box(f"Catch_{x}", (0.05, 0.012, 0.02), (x, -D / 2 - 0.012, 0.065), "steel_brushed", lid, bevel=0.003)
        latches.append(lp)
    for lp in latches:
        r = tuple(lp.rotation_euler)
        o = (r[0] + math.radians(-120), r[1], r[2])
        key("Open", lp, "rotation_euler", [(0, r), (0.3, o)])
        key("Close", lp, "rotation_euler", [(0, o), (0.9, o), (1.2, r)])
    rest = tuple(pv.rotation_euler)
    op = (rest[0] + math.radians(-100), rest[1], rest[2])
    key("Open", pv, "rotation_euler", [(0, rest), (0.35, rest), (1.3, op)], desc="Latches flipped, lid swings up.")
    key("Close", pv, "rotation_euler", [(0, op), (0.8, rest)], desc="Lid drops shut, latches clamp it.")
    socket("Lid_Front", (0, -D / 2 - 0.1, H), None)
    socket("Stand_Front", (0, -0.75, 0), None)


def _barrel(mat_staves, mat_hoops, staves=True, ribs=False, R=0.3, H=0.88, bulge=0.04, name="Barrel"):
    b = empty(name)
    n = 20
    if staves:
        for i in range(n):
            a = 2 * math.pi * i / n
            seg = 8
            bm = bmesh.new()
            w = 2 * math.pi * R / n * 0.98
            prev = None
            rows = []
            for k in range(seg + 1):
                z = H * k / seg
                r = R + bulge * math.sin(math.pi * k / seg) - 0.0
                row = []
                for (dx, dr) in ((-w / 2, 0), (w / 2, 0), (w / 2, -0.022), (-w / 2, -0.022)):
                    row.append(bm.verts.new((dx, r + dr, z)))
                rows.append(row)
            for k in range(seg):
                a0, a1 = rows[k], rows[k + 1]
                for j in range(4):
                    bm.faces.new((a0[j], a0[(j + 1) % 4], a1[(j + 1) % 4], a1[j]))
            bm.faces.new(rows[0][::-1])
            bm.faces.new(rows[-1])
            bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
            _finish(bm, f"Stave_{i}", mat_staves, (0, 0, 0), (0, 0, a), b, 0.003, 1, tile=None)
        cyl("Head_Top", R - 0.01, 0.025, (0, 0, H - 0.04), mat_staves, b, verts=40, bevel=0.003)
        cyl("Head_Bottom", R - 0.01, 0.025, (0, 0, 0.04), mat_staves, b, verts=40, bevel=0.003)
        for k, z in enumerate((0.07, 0.25, H - 0.25, H - 0.07)):
            # hoops must clear the stave corners (polygon, not circle) across their whole height
            zs = (z - 0.0225, z, z + 0.0225)
            rmax = max(R + bulge * math.sin(math.pi * min(max(q, 0.0), H) / H) for q in zs)
            rr = math.hypot(rmax, math.pi * R / n) + 0.003
            cyl(f"Hoop_{k}", rr, 0.045, (0, 0, z), mat_hoops, b, verts=48, bevel=0.003)
        cyl("Bung", 0.03, 0.015, (0, 0.12, H - 0.025), "wood_dark", b, verts=16, bevel=0.003)
    else:
        cyl("Drum", R, H - 0.02, (0, 0, H / 2), mat_staves, b, verts=48, bevel=0.012, segs=3)
        for k, z in enumerate((0.01, H * 0.33, H * 0.66, H - 0.01)):
            torus(f"Rib_{k}", R + 0.004, 0.012, (0, 0, z), mat_staves, b, (0, 0, 0), 64, 10)
        cyl("Lid_Plate", R - 0.02, 0.006, (0, 0, H - 0.007), mat_staves, b, verts=48, bevel=0.002)
        for nm, (x, y, r) in {"Bung_L": (0.17, 0.0, 0.035), "Bung_S": (-0.17, 0.0, 0.022)}.items():
            cyl(nm, r, 0.012, (x, y, H), "steel_dark", b, verts=24, bevel=0.003, segs=2)
    return b


@prop("barrel_wood", "Oak Barrel", "Containers", ["barrel", "wood", "cask", "tavern", "static"],
      "Coopered oak barrel: twenty bulged staves, four iron hoops, inset heads and a bung.")
def barrel_wood():
    _barrel("wood_planks", "iron_rusty")


@prop("barrel_oil", "Steel Oil Drum", "Containers", ["barrel", "drum", "oil", "metal", "industrial", "static"],
      "200-litre steel drum with rolling ribs, chime rings and two bungs, in worn blue paint.")
def barrel_oil():
    _barrel("steel_painted_blue", "steel_dark", staves=False, R=0.29, H=0.88)


@prop("barrel_explosive", "Explosive Barrel", "Containers", ["barrel", "explosive", "hazard", "red", "metal", "static"],
      "Red steel drum with hazard bands and a warning plate, the classic shoot-to-explode barrel.")
def barrel_explosive():
    b = _barrel("steel_painted_red", "steel_dark", staves=False, R=0.29, H=0.88)
    cyl("Hazard_Band", 0.293, 0.1, (0, 0, 0.6), "hazard_yellow", b, verts=48, bevel=0.002)
    box("Warning_Plate", (0.16, 0.006, 0.16), (0, -0.29, 0.38), "hazard_yellow", b, (0, math.radians(45), 0), bevel=0.004)
    box("Warning_Mark", (0.02, 0.008, 0.07), (0, -0.294, 0.39), "black_plastic", b, bevel=0.002)
    cyl("Warning_Dot", 0.012, 0.008, (0, -0.294, 0.335), "black_plastic", b, (math.pi / 2, 0, 0), 12)


@prop("table_wood", "Farmhouse Table", "Furniture", ["table", "wood", "furniture", "kitchen", "tavern", "static"],
      "Plank-top farmhouse table with breadboard ends, aprons and turned legs.")
def table_wood():
    W, D, H = 1.6, 0.85, 0.76
    b = empty("Table")
    for i in range(5):
        box(f"Top_Plank_{i}", (W - 0.12, D / 5 - 0.004, 0.04), (0, -D / 2 + D / 10 + i * D / 5, H - 0.02), "wood_planks", b, bevel=0.006)
    for s in (-1, 1):
        box(f"Breadboard_{s}", (0.06, D, 0.042), (s * (W / 2 - 0.03), 0, H - 0.021), "wood_planks", b, bevel=0.008, segs=3)
        box(f"Apron_X_{s}", (W - 0.3, 0.025, 0.1), (0, s * (D / 2 - 0.09), H - 0.09), "wood_dark", b, bevel=0.004)
        box(f"Apron_Y_{s}", (0.025, D - 0.2, 0.1), (s * (W / 2 - 0.15), 0, H - 0.09), "wood_dark", b, bevel=0.004)
    for sx in (-1, 1):
        for sy in (-1, 1):
            x, y = sx * (W / 2 - 0.15), sy * (D / 2 - 0.09)
            lg = empty(f"Leg_{sx}_{sy}", (x, y, 0), b)
            box("Leg_Block", (0.075, 0.075, 0.14), (0, 0, H - 0.04 - 0.07), "wood_dark", lg, bevel=0.006)
            cyl("Leg_Turn_1", 0.034, 0.18, (0, 0, H - 0.27), "wood_dark", lg, verts=20, r2=0.028, bevel=0.006)
            sphere("Leg_Bead", 0.04, (0, 0, H - 0.37), "wood_dark", lg, 2, (1, 1, 0.5))
            cyl("Leg_Turn_2", 0.03, 0.3, (0, 0, 0.2), "wood_dark", lg, verts=20, r2=0.034, bevel=0.006)
            cyl("Leg_Foot", 0.026, 0.05, (0, 0, 0.025), "wood_dark", lg, verts=20, r2=0.03, bevel=0.006)


@prop("chair_wood", "Spindle-Back Chair", "Furniture", ["chair", "seat", "wood", "furniture", "kitchen", "static"],
      "Windsor-style chair with a shaped seat, splayed legs, stretchers, five spindles and a curved crest rail.")
def chair_wood():
    b = empty("Chair")
    seat_h = 0.45
    box("Seat", (0.44, 0.42, 0.04), (0, 0, seat_h), "wood_door_oak", b, bevel=0.016, segs=4)
    for sx in (-1, 1):
        for sy in (-1, 1):
            x, y = sx * 0.17, sy * 0.15
            cyl(f"Leg_{sx}_{sy}", 0.018, seat_h, (x * 1.05, y * 1.05, seat_h / 2), "wood_door_oak", b,
                (sy * math.radians(5), -sx * math.radians(5), 0), 16, r2=0.014, bevel=0.004)
    for sy in (-1, 1):
        cyl(f"Stretcher_X_{sy}", 0.011, 0.34, (0, sy * 0.155, 0.17), "wood_door_oak", b, (0, math.pi / 2, 0), 12)
    cyl("Stretcher_Y", 0.011, 0.32, (0, 0, 0.15), "wood_door_oak", b, (math.pi / 2, 0, 0), 12)
    for i in range(5):
        x = -0.14 + i * 0.07
        cyl(f"Spindle_{i}", 0.01, 0.42, (x, 0.18, seat_h + 0.23), "wood_door_oak", b, (math.radians(-8), 0, 0), 12, r2=0.008)
    for i in range(7):
        a = -0.6 + i * 0.2
        box(f"Crest_{i}", (0.08, 0.035, 0.07), (math.sin(a) * 0.22, 0.2 + math.cos(a) * 0.03 - 0.03, seat_h + 0.45), "wood_door_oak", b,
            (0, 0, a * 0.5), bevel=0.012, segs=3)
    for s in (-1, 1):
        cyl(f"Back_Post_{s}", 0.016, 0.46, (s * 0.19, 0.18, seat_h + 0.23), "wood_door_oak", b, (math.radians(-8), 0, 0), 16, r2=0.013)
    socket("Sit", (0, 0.02, seat_h + 0.02), None)
    socket("Stand_Front", (0, -0.4, 0), None)


@prop("bookshelf", "Library Bookshelf", "Furniture", ["bookshelf", "books", "shelf", "wood", "furniture", "library", "static"],
      "Tall oak bookcase with a cornice, five shelves and a hundred-odd books of varied height, thickness and colour, some leaning.")
def bookshelf():
    W, D, H = 1.0, 0.34, 2.0
    b = empty("Bookshelf")
    m = "wood_dark"
    for s in (-1, 1):
        box(f"Side_{s}", (0.025, D, H), (s * (W / 2 - 0.0125), 0, H / 2), m, b, bevel=0.004)
    box("Back", (W - 0.05, 0.012, H - 0.05), (0, D / 2 - 0.006, H / 2), m, b, bevel=0.002)
    box("Cornice", (W + 0.06, D + 0.04, 0.06), (0, -0.01, H + 0.03), m, b, bevel=0.012, segs=3)
    box("Plinth", (W, D - 0.02, 0.09), (0, 0, 0.045), m, b, bevel=0.006)
    shelves = [0.09 + i * (H - 0.12) / 5 for i in range(6)]
    for i, z in enumerate(shelves):
        box(f"Shelf_{i}", (W - 0.05, D - 0.02, 0.022), (0, -0.005, z), m, b, bevel=0.004)
    cols = ["book_red", "book_blue", "book_green", "book_tan", "paper", "fabric_red", "fabric_grey"]
    seed = 7
    def rnd():
        nonlocal seed
        seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
        return seed / 0x7FFFFFFF
    nb = 0
    for i in range(5):
        z0 = shelves[i] + 0.011
        gap = shelves[i + 1] - z0 - 0.02
        x = -W / 2 + 0.03
        while x < W / 2 - 0.08:
            t = 0.02 + rnd() * 0.035
            hh = gap * (0.62 + rnd() * 0.33)
            dd = D * (0.6 + rnd() * 0.25)
            lean = 0.0
            if rnd() < 0.06 and x < W / 2 - 0.2:
                lean = math.radians(14)
                x += 0.05
            box(f"Book_{nb}", (t, dd, hh), (x + t / 2, -0.02, z0 + hh / 2 * math.cos(lean)), cols[int(rnd() * len(cols))], b,
                (0, lean, 0), bevel=0.003, segs=2)
            box(f"Book_{nb}_Pages", (t * 0.8, 0.004, hh * 0.94), (x + t / 2, -0.02 - dd / 2 - 0.0005, z0 + hh / 2), "paper", b,
                (0, lean, 0), bevel=0)
            nb += 1
            x += t + 0.002 + (0.03 if rnd() < 0.05 else 0)


@prop("bench_park", "Park Bench", "Furniture", ["bench", "park", "seat", "outdoor", "iron", "wood", "static"],
      "Cast iron park bench with scrolled end frames, armrests and seven slatted wooden boards.")
def bench_park():
    L = 1.7
    b = empty("Bench")
    for s in (-1, 1):
        fr = empty(f"End_{s}", (s * (L / 2 - 0.08), 0, 0), b)
        box("Leg_Front", (0.05, 0.05, 0.44), (0, -0.22, 0.22), "iron_cast", fr, (math.radians(-6), 0, 0), bevel=0.012)
        box("Leg_Back", (0.05, 0.05, 0.85), (0, 0.22, 0.42), "iron_cast", fr, (math.radians(14), 0, 0), bevel=0.012)
        box("Seat_Rail", (0.05, 0.55, 0.05), (0, 0.0, 0.42), "iron_cast", fr, bevel=0.012)
        box("Arm", (0.06, 0.5, 0.04), (0, -0.05, 0.64), "iron_cast", fr, bevel=0.015, segs=3)
        cyl("Arm_Post", 0.02, 0.2, (0, -0.25, 0.53), "iron_cast", fr, verts=12)
        torus("Scroll", 0.06, 0.012, (0, -0.31, 0.64), "iron_cast", fr, (0, math.pi / 2, 0), 24, 8)
        cyl("Foot_Pad", 0.04, 0.02, (0, -0.24, 0.01), "rubber", fr, verts=16)
    for i in range(4):
        box(f"Seat_Slat_{i}", (L, 0.085, 0.035), (0, -0.2 + i * 0.12, 0.455), "wood_planks", b, bevel=0.008, segs=3)
    for i in range(3):
        z = 0.58 + i * 0.12
        y = 0.25 + i * 0.03
        box(f"Back_Slat_{i}", (L, 0.03, 0.085), (0, y, z), "wood_planks", b, (math.radians(14), 0, 0), bevel=0.008, segs=3)
    socket("Sit_L", (-0.45, -0.05, 0.47), None)
    socket("Sit_R", (0.45, -0.05, 0.47), None)


def _rock(name, seed, size, mat, flat=0.35, rough=0.45):
    b = empty(name)
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=5, radius=1.0)
    # deterministic multi-octave displacement using trigonometric noise
    rs = [(math.sin(seed * 12.9898 + k * 78.233) * 43758.5453) % 1 for k in range(64)]
    for v in bm.verts:
        p = v.co.copy()
        d = 0.0
        amp = rough
        freq = 1.3
        for o in range(5):
            ox, oy, oz = rs[o * 3] * 10, rs[o * 3 + 1] * 10, rs[o * 3 + 2] * 10
            d += amp * (math.sin(p.x * freq + ox) * math.sin(p.y * freq * 1.1 + oy) * math.sin(p.z * freq * 0.9 + oz))
            amp *= 0.5
            freq *= 2.1
        # faceted facets: quantize a little for chiselled planes
        r = 1.0 + d
        q = p * r
        q.x *= size[0]
        q.y *= size[1]
        q.z *= size[2]
        if q.z < -size[2] * flat:
            q.z = -size[2] * flat + (q.z + size[2] * flat) * 0.08
        v.co = q
    zmin = min(v.co.z for v in bm.verts)
    for v in bm.verts:
        v.co.z -= zmin + 0.02 * size[2]
    _finish(bm, f"{name}_Mesh", mat, (0, 0, 0), (0, 0, 0), b, 0, 0)


@prop("rock_boulder", "Granite Boulder", "Nature", ["rock", "boulder", "stone", "nature", "granite", "static"],
      "Weathered granite boulder about 2 m across with a flattened base, cracks and speckle.")
def rock_boulder():
    _rock("Boulder", 1.3, (1.0, 0.8, 0.7), "stone_granite")


@prop("rock_mossy", "Mossy Rock", "Nature", ["rock", "stone", "moss", "forest", "nature", "static"],
      "Low, wide forest rock with moss on its upper faces.")
def rock_mossy():
    _rock("Mossy", 4.7, (0.8, 0.65, 0.4), "stone_mossy", flat=0.2)


@prop("rock_sandstone", "Sandstone Outcrop", "Nature", ["rock", "stone", "sandstone", "desert", "cliff", "nature", "static"],
      "Tall sandstone pillar rock for desert and canyon scenes.")
def rock_sandstone():
    _rock("Sandstone", 9.1, (0.6, 0.55, 1.3), "stone_sandstone", flat=0.4, rough=0.38)


@prop("rock_small_set", "Small Rocks", "Nature", ["rock", "pebble", "stone", "scatter", "nature", "static"],
      "Five small granite stones for scattering, each its own node.")
def rock_small_set():
    for i, (x, y, s) in enumerate(((0, 0, 0.25), (0.4, 0.1, 0.18), (-0.35, 0.2, 0.15), (0.15, -0.35, 0.12), (-0.2, -0.3, 0.2))):
        _rock(f"Stone_{i}", 20 + i * 3.3, (s, s * 0.85, s * 0.6), "stone_granite" if i % 2 == 0 else "stone_mossy")
        bpy.data.objects[f"Stone_{i}"].location = (x, y, 0)


# ---- build --------------------------------------------------------------------------------------



# ---- vehicles ----------------------------------------------------------------------------------
#
# Cars are one sculpted shell each: a closed side profile (y forward is -Y, z up) smoothed by
# Chaikin corner cutting and swept across the width through stations whose half-width follows the
# height (tumblehome above the belt line, tuck under the sills) and rounds off toward the nose and
# tail in plan view. A bevel rounds the shoulders; wheel arches are cut with exact booleans whose
# faces take the cutter's black liner material. Glass, lamps, grille, bumpers, mirrors, handles and
# panel seams are separate trim pieces on the shell. Each wheel is an empty named Wheel_FL/FR/RL/RR
# (tyre, rim, spokes, hub, brake disc) so physics::make_vehicle finds it by name.


def _chaikin(pts, iterations=3):
    for _ in range(iterations):
        out = []
        n = len(pts)
        for i in range(n):
            p, q = pts[i], pts[(i + 1) % n]
            out.append((0.75 * p[0] + 0.25 * q[0], 0.75 * p[1] + 0.25 * q[1]))
            out.append((0.25 * p[0] + 0.75 * q[0], 0.25 * p[1] + 0.75 * q[1]))
        pts = out
    return pts


class CarShape:
    def __init__(self, profile, width, belt, roof, tumble=0.17, tuck=0.07, plan=0.12, ends=0.75):
        self.raw = profile
        self.pts = _chaikin(profile, 3)
        ys = [p[0] for p in profile]
        self.y0, self.y1 = min(ys), max(ys)
        self.W, self.belt, self.roof = width, belt, roof
        self.tumble, self.tuck, self.plan, self.ends = tumble, tuck, plan, ends

    def hw(self, y, z):
        h = self.W / 2
        t = min(max((z - self.belt) / max(self.roof - self.belt, 1e-3), 0.0), 1.0)
        h *= 1 - self.tumble * t ** 1.3
        h *= 1 - self.tuck * min(max((0.5 - z) / 0.35, 0.0), 1.0)
        d = min(y - self.y0, self.y1 - y)
        if d < self.ends:
            h *= 1 - self.plan * ((self.ends - d) / self.ends) ** 2
        return h


def car_shell(name, shape: CarShape, mat, parent=None, stations=16, bevel=0.045):
    bm = bmesh.new()
    rows = []
    for k in range(stations):
        u = -1 + 2 * k / (stations - 1)
        rows.append([bm.verts.new((u * shape.hw(y, z), y, z)) for y, z in shape.pts])
    n = len(shape.pts)
    for k in range(stations - 1):
        for i in range(n):
            bm.faces.new((rows[k][i], rows[k][(i + 1) % n], rows[k + 1][(i + 1) % n], rows[k + 1][i]))
    caps = [bm.faces.new(rows[0]), bm.faces.new(rows[-1])]
    bmesh.ops.triangulate(bm, faces=caps, quad_method="BEAUTY", ngon_method="BEAUTY")
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return _finish(bm, name, mat, (0, 0, 0), (0, 0, 0), parent, bevel, 4)


def cut_arches(body, wheels, radius, liner="black_plastic"):
    for i, (x, y) in enumerate(wheels):
        cutter = cyl(f"{body.name}_Arch_{i}", radius, 3.0, (0, y, radius * 0.0 + x), liner, None, (0, math.pi / 2, 0), 48, 0)
        m = body.modifiers.new("arch", "BOOLEAN")
        m.object = cutter
        m.operation = "DIFFERENCE"
        m.solver = "EXACT"
        m.use_self = True
        m.use_hole_tolerant = True
        if hasattr(m, "material_mode"):
            m.material_mode = "TRANSFER"
        _apply(body)
        bpy.data.objects.remove(cutter, do_unlink=True)
        if not body.data.polygons:
            raise RuntimeError(f"{body.name}: wheel arch {i} removed the whole shell")
    _uv(body, 1.0)


def glass_panel(name, poly, shape: CarShape, side, parent=None, mat="glass_car", lift=0.004):
    """A side window: polygon (y, z) placed just outside the shell's side at x = side * hw."""
    bm = bmesh.new()
    pts = _chaikin(poly, 2)
    vs = [bm.verts.new((side * (shape.hw(y, z) + lift), y, z)) for y, z in pts]
    f = bm.faces.new(vs if side < 0 else vs[::-1])
    bmesh.ops.triangulate(bm, faces=[f], quad_method="BEAUTY", ngon_method="BEAUTY")
    return _finish(bm, name, mat, (0, 0, 0), (0, 0, 0), parent, 0, 0, smooth=False)


def glass_strip(name, a, b, shape: CarShape, inset=0.10, t0=0.1, t1=0.92, mat="glass_car", parent=None, lift=0.006, cols=10):
    """Windscreen / rear window on the profile segment a -> b (y, z), across the width."""
    bm = bmesh.new()
    ay, az = a
    by, bz = b
    dy, dz = by - ay, bz - az
    ln = math.hypot(dy, dz)
    ny, nz = -dz / ln, dy / ln  # profile normal; flip to point away from the car's centre
    cy, cz = (shape.y0 + shape.y1) / 2, shape.belt
    if ny * ((ay + by) / 2 - cy) + nz * ((az + bz) / 2 - cz) < 0:
        ny, nz = -ny, -nz
    rows = []
    for r in range(5):
        t = t0 + (t1 - t0) * r / 4
        y, z = ay + dy * t + ny * lift, az + dz * t + nz * lift
        h = shape.hw(y, z) - inset - 0.02 * (r / 4)
        rows.append([bm.verts.new((-h + 2 * h * c / cols, y, z + 0.012 * (1 - (2 * c / cols - 1) ** 2))) for c in range(cols + 1)])
    for r in range(4):
        for c in range(cols):
            bm.faces.new((rows[r][c], rows[r][c + 1], rows[r + 1][c + 1], rows[r + 1][c]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return _finish(bm, name, mat, (0, 0, 0), (0, 0, 0), parent, 0, 0)


def surface_z(shape: CarShape, y, top=True):
    """Height of the shell's upper (or lower) profile at y."""
    best = None
    pts = shape.pts
    for i in range(len(pts)):
        (y0, z0), (y1, z1) = pts[i], pts[(i + 1) % len(pts)]
        if (y0 - y) * (y1 - y) <= 0 and y0 != y1:
            z = z0 + (z1 - z0) * (y - y0) / (y1 - y0)
            if best is None or (z > best if top else z < best):
                best = z
    return best


def wheel(name, x, y, r, width, rim="steel_brushed", spokes=5, parent=None, sport=False):
    w = empty(name, (x, y, r), parent)
    side = 1 if x > 0 else -1
    rot = (0, math.pi / 2, 0)
    cyl(f"{name}_Tyre", r, width, (0, 0, 0), "rubber", w, rot, 48, bevel=r * 0.22, segs=4)
    rr = r * (0.70 if sport else 0.64)
    cyl(f"{name}_Barrel", rr, width * 0.9, (side * 0.004, 0, 0), "steel_dark", w, rot, 40, bevel=0.004)
    cyl(f"{name}_Face", rr * 0.98, 0.02, (side * width * 0.40, 0, 0), rim, w, rot, 40, bevel=0.006)
    cyl(f"{name}_Hub", rr * 0.22, 0.05, (side * width * 0.46, 0, 0), "chrome", w, rot, 24, bevel=0.008)
    for k in range(5):
        a = 2 * math.pi * k / 5
        cyl(f"{name}_Nut_{k}", 0.009, 0.02, (side * (width * 0.47 + 0.012), math.cos(a) * rr * 0.13, math.sin(a) * rr * 0.13),
            "chrome", w, rot, 10, bevel=0.002)
    for k in range(spokes):
        a = 2 * math.pi * k / spokes
        box(f"{name}_Spoke_{k}", (0.045, rr * 0.80, rr * (0.16 if sport else 0.24)),
            (side * width * 0.45, math.cos(a) * rr * 0.5, math.sin(a) * rr * 0.5), rim, w, (a, 0, 0), bevel=0.008)
    cyl(f"{name}_Disc", rr * 0.82, 0.025, (side * width * 0.2, 0, 0), "steel_brushed", w, rot, 32, bevel=0.003)
    box(f"{name}_Caliper", (0.05, 0.12, 0.08), (side * width * 0.25, -rr * 0.55, rr * 0.25),
        "red_plastic" if sport else "steel_dark", w, bevel=0.01)
    return w


def car(spec):
    """Common car assembly from a parameter dict."""
    shape = CarShape(spec["profile"], spec["width"], spec["belt"], spec["roof"], tumble=spec.get("tumble", 0.17),
                     tuck=spec.get("tuck", 0.07), plan=spec.get("plan", 0.12), ends=spec.get("ends", 0.75))
    b = empty("Body")
    body = car_shell("Shell", shape, spec["paint"], b, stations=spec.get("stations", 16))
    r, wb, track = spec["wheel_r"], spec["wheelbase"], spec["track"]
    yf, yr = spec.get("front_axle", -wb / 2), spec.get("front_axle", -wb / 2) + wb
    cut_arches(body, [(r, yf), (r, yr)], r + spec.get("arch_gap", 0.05))
    if spec.get("bed"):
        y0, y1, zf = spec["bed"]
        cutter = box("BedCut", (shape.W - 0.16, y1 - y0, 1.0), (0, (y0 + y1) / 2, zf + 0.5), "steel_dark", None, bevel=0)
        m = body.modifiers.new("bed", "BOOLEAN")
        m.object = cutter
        m.operation = "DIFFERENCE"
        m.solver = "EXACT"
        if hasattr(m, "material_mode"):
            m.material_mode = "TRANSFER"
        _apply(body)
        bpy.data.objects.remove(cutter, do_unlink=True)
        _uv(body, 1.0)
        for k in range(6):
            box(f"Bed_Rib_{k}", (shape.W - 0.2, 0.03, 0.012), (0, y0 + 0.1 + k * (y1 - y0 - 0.2) / 5, zf + 0.006), "rubber", b, bevel=0.003)
    # Glass.
    for side in (-1, 1):
        glass_panel(f"Window_{'L' if side > 0 else 'R'}", spec["side_window"], shape, side, b)
    glass_strip("Windscreen", *spec["windscreen"], shape, parent=b)
    if spec.get("rear_window"):
        glass_strip("Rear_Window", *spec["rear_window"], shape, inset=0.12, parent=b)
    # B-pillar in the body colour over the side glass.
    if spec.get("b_pillar") is not None:
        yb = spec["b_pillar"]
        for side in (-1, 1):
            z0, z1 = spec["belt"] + 0.02, surface_z(shape, yb) - 0.04
            zc = (z0 + z1) / 2
            box(f"B_Pillar_{side}", (0.012, 0.07, z1 - z0), (side * (shape.hw(yb, zc) + 0.008), yb, zc), "black_plastic", b, bevel=0.003)
    # Lamps, grille and bumpers.
    yn, yt = shape.y0, shape.y1
    zl = spec["lamp_z"]
    for side in (-1, 1):
        x = side * (shape.hw(yn + 0.12, zl) - 0.2)
        box(f"Headlamp_{side}", (0.34, 0.05, 0.09), (x, yn + 0.07, zl), "glow_white", b, (spec.get("lamp_tilt", 0.25), 0, 0), bevel=0.02)
        box(f"Indicator_{side}", (0.09, 0.04, 0.035), (side * (shape.hw(yn + 0.12, zl) - 0.04), yn + 0.1, zl - 0.07), "lens_amber", b, bevel=0.01)
        box(f"Taillamp_{side}", (0.38, 0.05, 0.08), (side * (shape.hw(yt - 0.1, spec["tail_z"]) - 0.22), spec.get("tail_y", yt - 0.06), spec["tail_z"]),
            "glow_red", b, (-0.15, 0, 0), bevel=0.02)
        box(f"Mirror_{side}", (0.06, 0.2, 0.11), (side * (shape.hw(spec["mirror_y"], spec["belt"]) + 0.07), spec["mirror_y"], spec["belt"] + 0.07),
            spec.get("mirror", spec["paint"]), b, (0, 0, side * 0.1), bevel=0.025)
        box(f"Mirror_Glass_{side}", (0.008, 0.16, 0.08), (side * (shape.hw(spec["mirror_y"], spec["belt"]) + 0.07), spec["mirror_y"] + 0.101,
                                                       spec["belt"] + 0.07), "chrome", b, bevel=0.003)
        # Door seams and handles on each side.
        for k, (ys, zs0, zs1) in enumerate(spec["seams"]):
            zc = (zs0 + zs1) / 2
            box(f"Seam_{side}_{k}", (0.006, 0.006, zs1 - zs0), (side * (shape.hw(ys, zc) + 0.002), ys, zc), "black_plastic", b, bevel=0)
        for k, yh in enumerate(spec["handles"]):
            zh = spec["belt"] - 0.07
            box(f"Handle_{side}_{k}", (0.02, 0.16, 0.035), (side * (shape.hw(yh, zh) + 0.008), yh, zh), spec.get("handle", "chrome"), b, bevel=0.01)
        box(f"Sill_{side}", (0.05, wb - 2 * r - 0.25, 0.08),
            (side * (shape.hw((yf + yr) / 2, 0.3) - 0.01), (yf + yr) / 2, spec["sill_z"]), "black_plastic", b, bevel=0.015)
    box("Grille", (spec["grille_w"], 0.04, spec["grille_h"]), (0, yn + 0.05, spec["grille_z"]), "black_plastic", b, (0.15, 0, 0), bevel=0.02)
    for k in range(4):
        box(f"Grille_Bar_{k}", (spec["grille_w"] - 0.04, 0.012, 0.012),
            (0, yn + 0.03, spec["grille_z"] - spec["grille_h"] * 0.35 + k * spec["grille_h"] * 0.23), "chrome", b, bevel=0.004)
    box("Bumper_Front", (shape.W - 0.12, 0.12, 0.14), (0, yn + 0.08, spec["bumper_z"]), spec.get("bumper", "black_plastic"), b, bevel=0.05)
    box("Bumper_Rear", (shape.W - 0.12, 0.12, 0.14), (0, yt - 0.08, spec["bumper_z"] + 0.04), spec.get("bumper", "black_plastic"), b, bevel=0.05)
    box("Plate_Front", (0.52, 0.01, 0.12), (0, yn + 0.015, spec["bumper_z"]), "paper", b, bevel=0.004)
    box("Plate_Rear", (0.52, 0.01, 0.12), (0, yt - 0.015, spec["tail_z"] - 0.18), "paper", b, bevel=0.004)
    box("Underbody", (shape.W - 0.3, (yr - yf) + 0.6, 0.05), (0, (yf + yr) / 2, spec["sill_z"] - 0.03), "steel_dark", b, bevel=0.01)
    for side in (-1, 1):
        cyl(f"Exhaust_{side}", 0.04, 0.2, (side * 0.35 if spec.get("twin_exhaust") else 0.45, yt - 0.06, spec["bumper_z"] - 0.08),
            "chrome", b, (math.pi / 2, 0, 0), 20, bevel=0.004)
        if not spec.get("twin_exhaust"):
            break
    if spec.get("extra"):
        spec["extra"](b, shape)
    for name, x, y in (("Wheel_FL", 1, yf), ("Wheel_FR", -1, yf), ("Wheel_RL", 1, yr), ("Wheel_RR", -1, yr)):
        wheel(name, x * track / 2, y, r, spec["tyre_w"], spec.get("rim", "steel_brushed"), spec.get("spokes", 5), None, spec.get("sport", False))
    socket("Driver_Seat", (0.37, spec["seat_y"], spec["seat_z"]))
    socket("Door_L", (shape.hw(spec["seat_y"], 0.9) + 0.45, spec["seat_y"] - 0.2, 0.0), None, (0, 0, math.pi / 2))
    socket("Exit_L", (shape.hw(spec["seat_y"], 0.9) + 0.9, spec["seat_y"], 0.0), None, (0, 0, math.pi / 2))
    _root["vehicle"] = json.dumps(dict(mass=spec["mass"], wheel_radius=r, wheelbase=wb, track=track,
                                       drive=spec.get("drive", "rear"), max_speed_kmh=spec.get("vmax", 180)))


_SEDAN = dict(
    profile=[(-2.36, 0.24), (-2.40, 0.48), (-2.32, 0.70), (-2.02, 0.80), (-1.15, 0.93), (-0.48, 1.40), (0.52, 1.45),
             (1.30, 1.36), (1.86, 1.03), (2.30, 1.00), (2.40, 0.74), (2.36, 0.26), (1.85, 0.22), (-1.80, 0.22)],
    width=1.84, belt=0.95, roof=1.45, wheel_r=0.33, wheelbase=2.78, track=1.58, tyre_w=0.23, front_axle=-1.42,
    paint="paint_blue", side_window=[(-1.0, 0.99), (-0.46, 1.36), (0.5, 1.40), (1.2, 1.33), (1.62, 1.02)],
    windscreen=((-1.15, 0.93), (-0.48, 1.40)), rear_window=((1.86, 1.03), (1.30, 1.36)), b_pillar=0.25,
    lamp_z=0.72, tail_z=0.86, mirror_y=-0.92, seams=[(-0.98, 0.32, 0.93), (0.22, 0.32, 0.93), (1.42, 0.32, 0.93)],
    handles=[(-0.1, ), (1.1, )], sill_z=0.30, grille_w=0.62, grille_h=0.2, grille_z=0.6, bumper_z=0.42,
    seat_y=0.15, seat_z=0.55, mass=1450, vmax=210)
_SEDAN["handles"] = [-0.1, 1.1]


@prop("car_sedan", "Sedan", "Vehicles", ["car", "sedan", "vehicle", "drivable", "city", "traffic", "static"],
      "Four-door mid-size sedan in metallic blue: sculpted body shell with tumblehome and cut wheel arches, tinted glass, LED head and "
      "tail lamps, chrome grille, mirrors, door seams and handles, five-spoke alloys with brake discs. Wheels are Wheel_FL/FR/RL/RR "
      "for the physics vehicle (Add > Vehicle or physics::make_vehicle); driver seat and door sockets.")
def car_sedan():
    car(_SEDAN)


@prop("car_police", "Police Cruiser", "Vehicles", ["car", "police", "sedan", "vehicle", "drivable", "emergency", "city", "static"],
      "Black-and-white police sedan with a roof light bar (red and blue lamps), push bar and steel wheels. Same chassis, wheel "
      "names and sockets as the Sedan.")
def car_police():
    spec = dict(_SEDAN, paint="paint_black", rim="steel_dark", spokes=8, mirror="paint_black", handle="black_plastic")

    def extra(b, shape):
        zr = surface_z(shape, 0.0) + 0.03
        box("Lightbar_Base", (1.1, 0.26, 0.05), (0, 0.0, zr), "black_plastic", b, bevel=0.015)
        for side, m in ((-1, "glow_red"), (1, "glow_blue")):
            box(f"Lightbar_{side}", (0.5, 0.22, 0.08), (side * 0.27, 0.0, zr + 0.06), m, b, bevel=0.03)
        for side in (-1, 1):
            for y0, y1 in ((-1.0, 0.22), (0.22, 1.4)):
                yc = (y0 + y1) / 2
                box(f"Door_White_{side}_{y0}", (0.006, y1 - y0 - 0.04, 0.42), (side * (shape.hw(yc, 0.68) + 0.004), yc, 0.68),
                    "paint_white", b, bevel=0.002)
        box("Push_Bar", (0.9, 0.06, 0.35), (0, shape.y0 - 0.08, 0.5), "steel_dark", b, bevel=0.02)
    spec["extra"] = extra
    car(spec)


@prop("car_sports", "Sports Coupe", "Vehicles", ["car", "sports", "coupe", "vehicle", "drivable", "racing", "static"],
      "Low two-door sports coupe in red: long hood, fastback roof, wide rear haunches, twin exhausts, rear wing, big multi-spoke "
      "alloys with red calipers. Wheel names and sockets as the Sedan.")
def car_sports():
    spec = dict(
        profile=[(-2.18, 0.20), (-2.24, 0.38), (-2.12, 0.55), (-1.75, 0.66), (-0.85, 0.80), (-0.22, 1.20), (0.40, 1.24),
                 (1.20, 1.00), (2.10, 0.86), (2.25, 0.72), (2.22, 0.24), (1.75, 0.18), (-1.70, 0.18)],
        width=1.92, belt=0.84, roof=1.24, tumble=0.26, tuck=0.05, plan=0.16, ends=0.9, wheel_r=0.34, wheelbase=2.55, track=1.66,
        tyre_w=0.27, front_axle=-1.30, paint="paint_red", sport=True, spokes=10, rim="chrome",
        side_window=[(-0.70, 0.87), (-0.22, 1.17), (0.38, 1.20), (0.95, 0.98), (0.80, 0.87)],
        windscreen=((-0.85, 0.80), (-0.22, 1.20)), rear_window=((1.20, 1.00), (0.40, 1.24)), b_pillar=None,
        lamp_z=0.6, lamp_tilt=0.5, tail_z=0.76, mirror_y=-0.65, seams=[(-0.75, 0.3, 0.84), (0.75, 0.3, 0.84)], handles=[0.55],
        sill_z=0.26, grille_w=0.9, grille_h=0.14, grille_z=0.36, bumper_z=0.32, twin_exhaust=True, seat_y=0.25, seat_z=0.42,
        mass=1320, vmax=290)

    def extra(b, shape):
        for side in (-1, 1):
            box(f"Wing_Strut_{side}", (0.04, 0.08, 0.16), (side * 0.6, 1.95, 0.95), "black_plastic", b, bevel=0.01)
        box("Wing", (1.6, 0.28, 0.035), (0, 2.0, 1.04), "black_plastic", b, (0.12, 0, 0), bevel=0.012)
        box("Splitter", (1.7, 0.2, 0.025), (0, shape.y0 + 0.08, 0.2), "black_plastic", b, bevel=0.008)
        for side in (-1, 1):
            box(f"Side_Vent_{side}", (0.01, 0.4, 0.12), (side * (shape.hw(0.95, 0.55) + 0.004), 0.95, 0.55), "black_plastic", b, bevel=0.004)
    spec["extra"] = extra
    car(spec)


@prop("car_pickup", "Pickup Truck", "Vehicles", ["car", "truck", "pickup", "vehicle", "drivable", "offroad", "static"],
      "Full-size crew-cab pickup in white with an open cargo bed, tall grille, chrome bumpers, side steps and chunky all-terrain "
      "tyres. Wheel names and sockets as the Sedan.")
def car_pickup():
    spec = dict(
        profile=[(-2.75, 0.42), (-2.80, 0.75), (-2.70, 1.08), (-2.30, 1.16), (-1.15, 1.20), (-0.75, 1.82), (0.45, 1.86),
                 (0.60, 1.80), (0.64, 1.22), (0.70, 0.86), (2.62, 0.86), (2.70, 0.80), (2.68, 0.48), (2.1, 0.40), (-2.2, 0.40)],
        width=2.0, belt=1.22, roof=1.86, tumble=0.12, tuck=0.04, plan=0.06, ends=0.5, wheel_r=0.42, wheelbase=3.55, track=1.72,
        tyre_w=0.31, front_axle=-1.85, arch_gap=0.07, paint="paint_white", rim="steel_brushed", spokes=6,
        side_window=[(-1.0, 1.27), (-0.72, 1.76), (0.42, 1.78), (0.52, 1.27)],
        windscreen=((-1.15, 1.20), (-0.75, 1.82)), rear_window=None, b_pillar=-0.12,
        lamp_z=1.0, lamp_tilt=0.0, tail_z=0.98, mirror_y=-0.95, seams=[(-1.05, 0.5, 1.2), (-0.12, 0.5, 1.2), (0.6, 0.5, 1.2)],
        handles=[-0.3, 0.4], tail_y=2.66, sill_z=0.45, grille_w=1.2, grille_h=0.42, grille_z=0.9, bumper_z=0.6, bumper="chrome",
        seat_y=-0.45, seat_z=0.9, mass=2300, vmax=170, drive="all")

    def extra(b, shape):
        for side in (-1, 1):
            box(f"Step_{side}", (0.16, 1.7, 0.05), (side * (shape.hw(-0.3, 0.5) + 0.06), -0.4, 0.5), "steel_dark", b, bevel=0.01)
            box(f"Bed_Side_{side}", (0.07, 1.98, 0.40), (side * (shape.hw(1.6, 1.0) - 0.035), 1.66, 1.03), "paint_white", b, bevel=0.02)
            box(f"Bed_Rail_{side}", (0.09, 1.98, 0.03), (side * (shape.hw(1.6, 1.0) - 0.035), 1.66, 1.245), "black_plastic", b, bevel=0.01)
        box("Tailgate", (shape.W - 0.12, 0.07, 0.44), (0, 2.62, 1.0), "paint_white", b, bevel=0.02)
        box("Tailgate_Handle", (0.25, 0.02, 0.05), (0, 2.66, 1.12), "chrome", b, bevel=0.008)
        for k in range(6):
            box(f"Bed_Rib_{k}", (shape.W - 0.3, 0.03, 0.012), (0, 0.85 + k * 0.33, 0.866), "rubber", b, bevel=0.003)
    spec["extra"] = extra
    car(spec)


@prop("car_suv", "SUV", "Vehicles", ["car", "suv", "vehicle", "drivable", "offroad", "family", "static"],
      "Five-door SUV in dark green: tall glasshouse, roof rails, black wheel-arch cladding, skid plates and six-spoke alloys. "
      "Wheel names and sockets as the Sedan.")
def car_suv():
    spec = dict(
        profile=[(-2.38, 0.36), (-2.44, 0.66), (-2.34, 0.95), (-2.0, 1.04), (-1.2, 1.12), (-0.62, 1.70), (1.6, 1.74),
                 (2.22, 1.62), (2.40, 1.20), (2.40, 0.40), (1.8, 0.34), (-1.8, 0.34)],
        width=1.95, belt=1.12, roof=1.74, tumble=0.13, tuck=0.05, plan=0.1, ends=0.6, wheel_r=0.38, wheelbase=2.86, track=1.66,
        tyre_w=0.27, front_axle=-1.45, arch_gap=0.06, paint="paint_green", rim="steel_brushed", spokes=6,
        side_window=[(-1.05, 1.16), (-0.6, 1.64), (1.6, 1.68), (2.12, 1.58), (2.2, 1.16)],
        windscreen=((-1.2, 1.12), (-0.62, 1.70)), rear_window=((2.40, 1.20), (2.22, 1.62)), b_pillar=0.35,
        lamp_z=0.92, lamp_tilt=0.1, tail_z=1.2, mirror_y=-0.98, seams=[(-1.08, 0.45, 1.12), (0.32, 0.45, 1.12), (1.55, 0.45, 1.12)],
        handles=[0.05, 1.25], sill_z=0.42, grille_w=0.95, grille_h=0.3, grille_z=0.75, bumper_z=0.55, seat_y=-0.05, seat_z=0.85,
        mass=2050, vmax=190, drive="all")

    def extra(b, shape):
        zr = surface_z(shape, 0.5) + 0.04
        for side in (-1, 1):
            box(f"Roof_Rail_{side}", (0.04, 2.2, 0.04), (side * (shape.hw(0.5, 1.74) - 0.12), 0.55, zr), "black_plastic", b, bevel=0.012)
        box("Skid_Front", (1.0, 0.35, 0.03), (0, shape.y0 + 0.2, 0.33), "steel_brushed", b, (0.3, 0, 0), bevel=0.01)
    spec["extra"] = extra
    car(spec)


def clear():
    global _root
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o, do_unlink=True)
    for coll in (bpy.data.meshes, bpy.data.materials, bpy.data.actions, bpy.data.images, bpy.data.lights, bpy.data.cameras,
                 bpy.data.worlds):
        for x in list(coll):
            coll.remove(x)
    _mats.clear()
    _clips.clear()
    _clip_info.clear()
    _root = None


def optimise():
    """Joins static meshes under each parent; moving parts stay under their pivots."""
    parents = {}
    for o in bpy.context.scene.objects:
        if o.type == "MESH":
            parents.setdefault(o.parent.name if o.parent else "", []).append(o)
    for pname, objs in parents.items():
        if len(objs) > 1:
            join(objs, f"{pname}_Mesh")
        elif objs:
            objs[0].name = f"{pname}_Mesh"


def stats():
    tris = 0
    mats = set()
    for o in bpy.context.scene.objects:
        if o.type == "MESH":
            o.data.calc_loop_triangles()
            tris += len(o.data.loop_triangles)
            for m in o.data.materials:
                mats.add(m.name)
    return tris, sorted(mats)


def bounds():
    lo = Vector((1e9, 1e9, 1e9))
    hi = Vector((-1e9, -1e9, -1e9))
    for o in bpy.context.scene.objects:
        if o.type == "MESH":
            for c in o.bound_box:
                w = o.matrix_world @ Vector(c)
                lo = Vector(map(min, lo, w))
                hi = Vector(map(max, hi, w))
    return lo, hi


def build(spec):
    global _root
    clear()
    scn = bpy.context.scene
    scn.render.fps = FPS
    _root = bpy.data.objects.new(spec["id"], None)
    scn.collection.objects.link(_root)
    spec["fn"]()
    bpy.context.view_layer.update()
    optimise()
    _bake_clips()
    scn.frame_set(1)
    tris, mats = stats()
    lo, hi = bounds()
    clips = [dict(_clip_info[c]) for c in sorted(_clip_info)]
    for c in clips:
        c["seconds"] = round(c["seconds"], 3)
    sockets = sorted(o.name for o in scn.objects if o.name.startswith("Socket_"))
    _root["victus"] = json.dumps(dict(kind="prop", category=spec["category"], clips=clips, sockets=sockets,
                                      licence="CC0-1.0", generator="tools/library/blender_props.py"))
    path = os.path.join(OUT, f"victus_prop_{spec['id']}.glb")
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", export_animation_mode="NLA_TRACKS", export_extras=True,
                              export_yup=True, export_apply=False, export_cameras=False, export_lights=False,
                              export_image_format="AUTO", export_texcoords=True, export_normals=True, export_tangents=False,
                              export_force_sampling=True, export_frame_step=1, export_optimize_animation_size=True,
                              export_anim_slide_to_zero=True, export_def_bones=False, use_selection=False)
    rec = dict(id=spec["id"], name=spec["name"], category=spec["category"], tags=spec["tags"], description=spec["description"],
               file=os.path.basename(path), triangles=tris, materials=mats, clips=clips, sockets=sockets,
               size=[round(hi[i] - lo[i], 3) for i in range(3)])
    if PREVIEWS:
        render(spec["id"], lo, hi)
    return rec


def render(pid, lo, hi):
    scn = bpy.context.scene
    scn.render.engine = "CYCLES"
    scn.cycles.device = "CPU"
    scn.cycles.samples = 64
    scn.cycles.use_denoising = True
    scn.render.resolution_x = 512
    scn.render.resolution_y = 512
    scn.render.film_transparent = False
    scn.view_settings.view_transform = "AgX"
    scn.view_settings.look = "AgX - Medium High Contrast"
    world = bpy.data.worlds.new("World")
    scn.world = world
    if world.node_tree is None:
        world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    bg.inputs["Color"].default_value = (0.035, 0.04, 0.055, 1)
    bg.inputs["Strength"].default_value = 1.0
    c = (lo + hi) / 2
    ext = hi - lo
    radius = max(ext.length / 2, 0.15)
    # floor
    bm = bmesh.new()
    bmesh.ops.create_grid(bm, x_segments=1, y_segments=1, size=radius * 12)
    me = bpy.data.meshes.new("PreviewFloor")
    bm.to_mesh(me)
    bm.free()
    fl = bpy.data.objects.new("PreviewFloor", me)
    scn.collection.objects.link(fl)
    fl.location = (c.x, c.y, min(lo.z, 0) - 0.001)
    fm = bpy.data.materials.new("PreviewFloorMat")
    if fm.node_tree is None:
        fm.use_nodes = True
    p = fm.node_tree.nodes.get("Principled BSDF")
    p.inputs["Base Color"].default_value = (0.05, 0.055, 0.065, 1)
    p.inputs["Roughness"].default_value = 0.55
    me.materials.append(fm)
    cam_data = bpy.data.cameras.new("Cam")
    cam_data.lens = 50
    cam = bpy.data.objects.new("Cam", cam_data)
    scn.collection.objects.link(cam)
    scn.camera = cam
    yaw = math.radians(-35)
    pitch = math.radians(18 if ext.z > ext.x * 0.6 else 30)
    dist = radius / math.tan(cam_data.angle / 2) * 1.12
    d = Vector((math.sin(yaw) * math.cos(pitch), -math.cos(yaw) * math.cos(pitch), math.sin(pitch)))
    cam.location = c + d * dist
    cam.rotation_euler = (-d).to_track_quat("-Z", "Y").to_euler()

    def light(name, energy, loc, size, color=(1, 1, 1)):
        ld = bpy.data.lights.new(name, "AREA")
        ld.energy = energy * radius * radius * 4
        ld.size = size * radius
        ld.color = color
        lo_ = bpy.data.objects.new(name, ld)
        scn.collection.objects.link(lo_)
        lo_.location = c + Vector(loc) * radius
        lo_.rotation_euler = (c - lo_.location).to_track_quat("-Z", "Y").to_euler()
    light("Key", 260, (-2.2, -2.6, 2.8), 2.2, (1.0, 0.93, 0.85))
    light("Fill", 60, (2.8, -2.0, 1.0), 3.0, (0.75, 0.85, 1.0))
    light("Rim", 220, (1.2, 3.2, 2.4), 1.6, (1.0, 0.65, 0.35))
    scn.render.filepath = os.path.join(OUT, f"victus_prop_{pid}.png")
    bpy.ops.render.render(write_still=True)


def main():
    os.makedirs(OUT, exist_ok=True)
    ids = ONLY or list(PROPS)
    manifest_path = os.path.join(OUT, "props_manifest.json")
    manifest = {}
    if os.path.exists(manifest_path):
        with open(manifest_path) as fh:
            manifest = {r["id"]: r for r in json.load(fh)}
    for pid in ids:
        rec = build(PROPS[pid])
        manifest[pid] = rec
        print(f"PROP {pid}: {rec['triangles']} triangles, {len(rec['clips'])} clips, {rec['size']}", flush=True)
    with open(manifest_path, "w") as fh:
        json.dump([manifest[k] for k in PROPS if k in manifest], fh, indent=1)


main()
