# Blender tools

> Author's note: Gamut reads `.blend` files by asking your Blender to export them. This folder
> has the other direction: a button in Blender that drops the model into your project.

## Importing .blend files

Put a `.blend` file in a project's `assets` folder and Gamut Studio imports it like a `.glb`
(ADR-1157). Gamut does not read the file itself: it runs Blender 3.0 or newer in the background
with factory settings, exports the file to binary glTF and imports that. Blender is found from
Edit > Preferences > External Tools > Blender, then the `GAMUT_BLENDER` environment variable,
`blender` on `PATH`, and the usual install folders. Install Blender from
[blender.org](https://www.blender.org/download/).

## Send to Gamut add-on

`send_to_gamut/` is a Blender extension (Blender 4.2 or newer) that exports the selection or the
whole scene as a `.glb` into a project's `assets/<folder>`, where Studio notices the new file and
imports it. Install: zip the folder (or run `blender --command extension build` inside it) and use
Edit > Preferences > Get Extensions > Install from Disk in Blender. Then pick the project in the
add-on's preferences (or save your `.blend` inside the project) and use the Gamut tab in the 3D
view's sidebar, or File > Export > Gamut.

The add-on is licensed under the GNU GPL version 3 or later (see `send_to_gamut/LICENSE`), as
Blender add-ons that use its Python API are. It is a separate program: nothing of it is part of
the Apache-2.0 engine, and Gamut does not need it.
