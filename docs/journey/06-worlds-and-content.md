# 6. Worlds and content

> Author's note: Grey boxes are honest. They tell you whether the game is fun before you spend a
> weekend on rocks. Once it is fun, this chapter turns the grey boxes into a place. Fair warning: the
> terrain brushes are the most relaxing part of the engine, and an hour will vanish without you
> noticing.

You'll take an outdoor level from flat ground to a sculpted, textured, lit and streamed world, using
only free content you're allowed to ship.

## Bringing in your own files

1. Drop `.gltf`, `.glb`, `.png` or `.jpg` files into the project's `assets/` folder.
2. Choose Assets > Reimport All, or run `$B/gamut import MyGame`.
3. Drag a model from Assets into the viewport to place it.

Imports run in the background (Assets > Import Queue shows progress and errors per file). The
original files stay as they are, and cooked copies go into a cache that `gamut export` packs.

Prefer glTF. Blender exports it directly, and skinned characters, morph targets and animation clips
come through. For 2D, `gamut sprites` packs frames into an atlas with a `.vsheet` next to it.

## The Asset Store: free content you can ship

Assets > Asset Store... opens a tab next to the Viewport. You get scanned materials and HDR skies
from Poly Haven and ambientCG, models from Sketchfab and the Smithsonian, sound effects from
BigSoundBank, nature recordings from the U.S. National Park Service, and Kenney's game kits. Only
licences that let you sell, modify and ship are offered (CC0, CC BY and public domain).

The same thing from a terminal:

```bash
$B/gamut library search ambientcg wood --type material
$B/gamut library install MyGame ambientcg Wood096 --variant 2K-JPG
$B/gamut library install MyGame polyhaven rock_face_02 --variant 1k
$B/gamut library list MyGame
```

Installed assets land in `assets/library/<source>/<name>`, with a `LICENSE.txt` and a
`provenance.json` beside each one. `CREDITS.md` at the project root lists everything you installed.
When a licence needs attribution, that list is your credits screen, already written.

## Materials

A `.vmat` is a PBR material: base colour, metallic, roughness, normal map, emission. Double-click
one to open the Material Editor, which previews it on a sphere, cube, plane or cylinder under
Studio, Daylight or Night lighting. Every change saves right away and has its own undo history.

1. Install a material set from the Asset Store. It comes with a ready `.vmat`.
2. Drag it onto a mesh, or set the Mesh Renderer's material.
3. Make variations with material instances, so one rock material can be mossy, wet and dusty.
4. If you need something no slider covers, Assets > New Surface Shader lets you write your own GLSL
   surface function.

From scripts, `entity:set_material("materials/rust.vmat")`, `set_color`, `set_emissive` and
`set_uv_scroll` cover the usual tricks: damage flashes, glowing runes and conveyor belts.

## Terrain

Switch to the World workspace.

1. Create > Terrain adds a generated `.vterrain` heightfield.
2. Window > Terrain Tools gives you brushes for raise, lower, smooth, flatten and paint layers.
   Each stroke is one undo step.
3. The third row of brushes shapes ground the way weather does. Noise adds bumps and Erode lets
   water carve gullies down the slope.
4. Hole (8) cuts the ground away for cave mouths and wells, and Fill (9) closes it again. Collision,
   foliage and the navmesh all respect holes.
5. Paint layers: grass on the flats, rock on the slopes, dirt for paths.

Scripts can read the ground and change it while the game runs. Run-time changes never touch the
saved level:

```lua
local y = terrain.height(p.x, p.z)                                   -- for placing things
terrain.brush(p.x, p.z, { mode = "lower", radius = 3, depth = 2 })   -- a crater
terrain.reset()                                                      -- put it back
```

## Foliage, trees and grass

In Terrain Tools, Add Foliage scatters a mesh over the current paint layer, with density, slope,
height range and draw distance on its Foliage component. Add Tree Foliage does the same with
procedural trees whose kind, height, seed and colours you can change, and past 60 m they draw as
impostor cards. The Plant (6) and Clear (7) brushes paint where foliage grows. That's how you get
paths and clearings. Details are in [Vegetation](../VEGETATION.md).

## Water

Add a `Water` component. Its position is the rest surface and `size` is its extent. Tune wave
height, wavelength, direction and speed, or set `waves` to `spectrum` for an FFT ocean. Rigid bodies
lighter than water float and drift with the `current`. Scripts get `water.query(position)`,
`water.height(x, z)` and `entity:water_state()`, plus `water_entered` and `water_exited` events
with the splash speed. That's enough to play a splash sound and slow the player down.

## Light and weather

1. The scene's `Environment` owns the sun, sky, fog, exposure and colour grading. For crisp feet,
   set `contact_shadow_length` to 0.3.
2. Add > Directional, Point, Spot or Area Light. Area Lights are glowing rectangles for windows,
   screens and ceiling panels.
3. Volumetric fog and volumetric clouds are Environment settings too. Fog plus a spot light gives
   you visible beams.
4. Set Environment `precipitation` to `rain` or `snow` and raise `wetness`. Stone and wood darken
   and shine, as if it really rained.
5. Mark static meshes Static Lighting and choose Bake Lighting from the Assets menu. You get soft
   bounced light that's cheap on every device. Bake again after moving things.
6. A `PostProcessVolume` changes the look in one area, like a cave that's darker and bluer. Its
   Blend Distance makes the change gradual.

## Roads, rivers and patrol routes: splines

Add a `Spline` (Add Component > Gameplay). Shift+click the curve to add a point, drag a point to move
it, Ctrl+click to delete. Splines are good for rails, fences, rivers, camera paths and patrol
routes, and followers can ride along them. Road networks for traffic are in chapter 11.

## Big worlds: streaming

When a level gets too big to load at once, split it into cells:

```bash
$B/gamut world MyGame --scene scenes/main.vscene --out worlds/main --cell-size 64 --dry-run
$B/gamut world MyGame --scene scenes/main.vscene --out worlds/main --cell-size 64
```

Props move into cell scenes under `worlds/main/`. The camera, player, scripts, UI, lights, terrain
and anything wider than a cell stay in the main scene, along with a World Streaming entity. During
play, cells within `load_radius` (96 m by default) of the camera load in the background and appear
when their textures are ready. Put a Streaming Source on the player to stream around it instead.
Things you change in a cell, like a moved crate or a destroyed prop, are remembered when it unloads
and come back with it. Scripts hear `on_cell_loaded(name, id)` and `on_cell_unloaded`.

For crowds and wildlife in a big world, add `SimulationLod` to the agents. Far-away AI then updates
every 2nd, 4th or 8th frame and still keeps exact timings.

## Prefabs everywhere

Anything you build twice should be a prefab. Right-click > Create Prefab writes
`assets/prefabs/<Name>.vprefab`. Instances keep per-instance overrides. Apply pushes them back to the
prefab and Revert throws them away. Spawn them from code with `scene.instantiate`.

## Things to try

1. Build a valley: a river from a spline and Water, a road along it, a forest with a clearing,
   and a cave mouth cut with the Hole brush.
2. Make a lever that lowers the water level by tweening the Water entity's position.
3. Crater the ground with `terrain.brush` wherever an explosion happens.
4. Split the valley with `gamut world` and fly across it with the profiler open (chapter 9).

Next: [7. Feel and polish](07-feel-and-polish.md).
