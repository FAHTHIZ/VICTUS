# SPDX-License-Identifier: GPL-3.0-or-later
# Send to Gamut: a Blender add-on that exports the selection (or the whole scene) as a binary
# glTF into a Gamut project's assets folder, where Gamut Studio picks it up and imports it.
#
# This add-on is licensed under the GNU General Public License, version 3 or later, because it
# uses Blender's Python API. It is a separate program from Gamut, which is Apache-2.0; nothing of
# it is linked into or shipped with the engine. See LICENSE in this folder.

import os

import bpy
from bpy.props import BoolProperty, EnumProperty, StringProperty
from bpy.types import AddonPreferences, Operator, Panel

PROJECT_FILE = "gamut.project"


def find_project_root(path):
    """The folder holding gamut.project at or above `path`, or None."""
    path = os.path.abspath(bpy.path.abspath(path)) if path else ""
    while path:
        if os.path.isfile(os.path.join(path, PROJECT_FILE)):
            return path
        parent = os.path.dirname(path)
        if parent == path:
            return None
        path = parent
    return None


def safe_name(name):
    """A file name without characters that Windows, macOS or Linux refuse."""
    out = "".join("_" if c in '<>:"/\\|?*' or ord(c) < 32 else c for c in name).strip(" .")
    return out or "untitled"


def output_path(project_root, folder, name):
    folder = folder.replace("\\", "/").strip("/")
    if ".." in folder.split("/"):
        raise ValueError("the folder must stay inside the project's assets folder")
    return os.path.join(project_root, "assets", *[p for p in folder.split("/") if p], safe_name(name) + ".glb")


def addon_prefs(context):
    return context.preferences.addons[__package__].preferences


class GAMUT_AP_preferences(AddonPreferences):
    bl_idname = __package__

    project: StringProperty(
        name="Gamut project",
        description="Folder of the Gamut project (the one with gamut.project). Empty: the folder of this .blend or one above it",
        subtype="DIR_PATH",
        default="",
    )

    def draw(self, context):
        self.layout.prop(self, "project")


class GAMUT_OT_send(Operator):
    """Export to the Gamut project's assets folder as a .glb; Gamut Studio imports it when it changes"""

    bl_idname = "gamut.send"
    bl_label = "Send to Gamut"
    bl_options = {"REGISTER"}

    what: EnumProperty(
        name="Export",
        items=[
            ("SELECTION", "Selection", "Selected objects only"),
            ("SCENE", "Scene", "Every object in the scene"),
        ],
        default="SELECTION",
    )

    def execute(self, context):
        prefs = addon_prefs(context)
        scene = context.scene
        root = find_project_root(prefs.project) if prefs.project else None
        if root is None and bpy.data.filepath:
            root = find_project_root(os.path.dirname(bpy.data.filepath))
        if root is None:
            self.report({"ERROR"}, "No Gamut project: set one in the add-on preferences, or save this .blend inside a project")
            return {"CANCELLED"}
        if self.what == "SELECTION" and not context.selected_objects:
            self.report({"ERROR"}, "Nothing is selected")
            return {"CANCELLED"}
        name = scene.gamut_name
        if not name:
            if bpy.data.filepath:
                name = os.path.splitext(os.path.basename(bpy.data.filepath))[0]
            elif context.active_object:
                name = context.active_object.name
            else:
                name = scene.name
        try:
            path = output_path(root, scene.gamut_folder, name)
        except ValueError as e:
            self.report({"ERROR"}, str(e))
            return {"CANCELLED"}
        os.makedirs(os.path.dirname(path), exist_ok=True)
        # Write in the project's .gamut folder (not scanned for assets) and rename, so Studio
        # never imports a half-written file.
        staging = os.path.join(root, ".gamut", "send_to_gamut")
        os.makedirs(staging, exist_ok=True)
        tmp = os.path.join(staging, os.path.basename(path))
        result = bpy.ops.export_scene.gltf(
            filepath=tmp,
            export_format="GLB",
            use_selection=self.what == "SELECTION",
            export_yup=True,
            export_apply=scene.gamut_apply_modifiers,
            export_animations=scene.gamut_animations,
            export_extras=True,
        )
        if "FINISHED" not in result or not os.path.isfile(tmp):
            self.report({"ERROR"}, "The glTF export failed; see the system console")
            return {"CANCELLED"}
        os.replace(tmp, path)
        self.report({"INFO"}, "Sent to Gamut: " + os.path.relpath(path, root))
        return {"FINISHED"}


class GAMUT_PT_panel(Panel):
    bl_label = "Send to Gamut"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Gamut"

    def draw(self, context):
        scene = context.scene
        layout = self.layout
        prefs = addon_prefs(context)
        root = find_project_root(prefs.project) if prefs.project else None
        if root is None and bpy.data.filepath:
            root = find_project_root(os.path.dirname(bpy.data.filepath))
        layout.label(text=("Project: " + os.path.basename(root)) if root else "No project (see add-on preferences)",
                     icon="CHECKMARK" if root else "ERROR")
        layout.prop(scene, "gamut_folder")
        layout.prop(scene, "gamut_name")
        layout.prop(scene, "gamut_apply_modifiers")
        layout.prop(scene, "gamut_animations")
        row = layout.row(align=True)
        row.operator(GAMUT_OT_send.bl_idname, text="Send Selection").what = "SELECTION"
        row.operator(GAMUT_OT_send.bl_idname, text="Send Scene").what = "SCENE"


def menu_export(self, context):
    self.layout.operator(GAMUT_OT_send.bl_idname, text="Gamut (send to project)").what = "SELECTION"


classes = (GAMUT_AP_preferences, GAMUT_OT_send, GAMUT_PT_panel)


def register():
    for c in classes:
        bpy.utils.register_class(c)
    bpy.types.Scene.gamut_folder = StringProperty(name="Folder", description="Folder inside the project's assets folder", default="models")
    bpy.types.Scene.gamut_name = StringProperty(name="Name", description="File name without .glb. Empty: the .blend's name", default="")
    bpy.types.Scene.gamut_apply_modifiers = BoolProperty(name="Apply Modifiers", default=True)
    bpy.types.Scene.gamut_animations = BoolProperty(name="Animations", default=True)
    bpy.types.TOPBAR_MT_file_export.append(menu_export)


def unregister():
    bpy.types.TOPBAR_MT_file_export.remove(menu_export)
    for p in ("gamut_folder", "gamut_name", "gamut_apply_modifiers", "gamut_animations"):
        delattr(bpy.types.Scene, p)
    for c in reversed(classes):
        bpy.utils.unregister_class(c)
