# 11. Recipes for big games

> Author's note: Nobody ships a huge game in one go. Big games are lots of small systems that don't
> get in each other's way. Each recipe below tells you which template to start from, which pieces
> from earlier chapters to put together, and the one or two scripts that hold it all up. Take what
> you need, ignore the rest, and send us a video when it gets out of hand.

Every recipe lists its pieces first. The chapter that explains each piece is in brackets, so you
can jump back when a name doesn't ring a bell.

## Survival horror

Start from Horror Hallway (chapter 3).

| Piece | What it does here |
|---|---|
| Flashlight + LightFlicker (3) | Your only friend. Drain a `battery` attribute while it's on |
| AttributeSet + effects (5) | Health, battery, sanity. A `sanity` drain effect while in the dark |
| Perception + BehaviorTree (5) | A stalker that hears you run and sees your torch |
| Inventory + dialogue (5) | Keys, notes, a radio voice that knows too much |
| Save points (5) | `save.checkpoint` only in safe rooms, so death costs something |
| Post-process, fog, reverb zones (6, 7) | Most of the fear comes from what the player can't see |

The trick that makes it work is noise. Sprinting is loud, and the stalker's Perception hears it:

```lua
-- assets/scripts/footsteps.luau, on the player
local Steps = {}
Steps.walk_loudness = 0.3
Steps.run_loudness = 1.0

function Steps:start() self.t = 0 end

function Steps:update(dt)
    if vector.magnitude(input.vector("move_x", "move_y")) < 0.1 then return end
    self.t += dt
    if self.t < 0.45 then return end
    self.t = 0
    local loud = input.action("sprint") and self.run_loudness or self.walk_loudness
    ai.report_noise(self.entity.world_position, loud, self.entity)
end

return Steps
```

The guard tree from chapter 5 already has Investigate. Point it at `noise_position` from
`entity:perception()`, and the player learns to walk past the dangerous rooms. Then add one scripted
scare with the Sequencer (chapter 7) that plays exactly once, and resist adding a second.

## Open-world driving

Start from Third-Person Course and a big terrain (chapter 6).

| Piece | What it does here |
|---|---|
| Vehicle (Inspector > Drivable vehicle > Make Vehicle) | A car with suspension, gears and a limited-slip differential |
| TrafficNetwork + TrafficAgent | City traffic that keeps lanes, stops at lights and overtakes |
| `gamut world` streaming (6) | Cells load around the player so the map can be huge |
| SimulationLod (6) | Far-away scripts and AI tick slowly or not at all |
| Destructible (below) | Lamp posts and fences that deserve to be hit |
| Ragdoll (below) | For the moment you leave the car at 90 km/h |

For traffic, add a TrafficNetwork to an empty entity and give it one child, your car model. The
first child is the template and is hidden. It builds a grid of `columns` by `rows` blocks, or loads
a `.vroads` network, and spawns `vehicles` cars. `traffic.nearest_road(p)` and
`traffic.route_time(a, b)` are there for taxi missions and GPS arrows.

Getting in and out of a car is one script on the car:

```lua
-- assets/scripts/car_door.luau, on the car (Vehicle with "Drive with keyboard" unticked)
local Door = {}
Door.movement = "FirstPersonMovement"   -- the player's movement Behaviour, whichever you used
Door.reach = 3

function Door:start()
    self.player = scene.find("Player")
    self.speedo = scene.find("Speedo")    -- a UiText on your HUD
end

function Door:update(dt)
    local car, p = self.entity, self.player
    if input.action_pressed("interact") then
        if self.saved then                -- getting out, on the driver's side
            p:set(self.movement, self.saved)
            self.saved = nil
            p.position = car.world_position + car.world_right * 2
            p:set_visible(true)
        elseif vector.magnitude(p.world_position - car.world_position) < self.reach then
            self.saved = p:get(self.movement)
            p:remove(self.movement)
            p:set_visible(false)
        end
    end
    if self.saved then
        p.position = car.world_position   -- the player rides along, so the camera follows
        car:set_vehicle_input(input.value("move_y"), -input.value("move_x"),
                              input.action("crouch") and 1 or 0, input.action("jump"))
        local s = car:vehicle_state()
        if self.speedo and s then self.speedo:set_text(math.floor(math.abs(s.speed) * 3.6) .. " km/h") end
    else
        car:set_vehicle_input(0, 0, 1, true)   -- parked
    end
end

return Door
```

The car's front is its local +Z and its left is +X, which is why steering is the negated stick.
If it turns the wrong way, flip the sign and say nothing. Everyone does it.

## Action RPG or souls-like

Start from Third-Person Course.

| Piece | What it does here |
|---|---|
| AttributeSet (5) | Health, stamina, poise. Stamina regen as a periodic effect |
| Abilities (5) | Light attack, heavy attack, roll. `cost` takes stamina, `cooldown` stops spam |
| Animator + attachments (7) | `entity:attach(sword, "Socket.Hand.R")`. Root motion on the roll |
| BehaviorTree (5) | Enemies with Fight / Investigate / Patrol, and a boss with phases (4) |
| Dialogue + inventory (5) | Quest givers whose lines check `item.X` and your story flags |
| Hit stop + shake (7) | Without these, every hit feels like hitting a pillow |
| Saves (5) | Bonfires are checkpoints, and death reloads the last one |

Two rules keep combat fair. Give every attack a short wind-up the player can read (an animation
event or a 0.2 s timer before the hitbox goes live), and make the roll's invulnerability an effect
with a `tag`, so damage scripts can check `entity:has_tag("invulnerable")` and nothing else.

## Roguelike dungeon

Start from Empty 2D with a Tilemap and a `.vtileset` that has a "ground" terrain.

| Piece | What it does here |
|---|---|
| Tilemap scripting | `fill_tiles`, `set_tile`, `paint_terrain` build each floor at run time |
| Prefabs + `scene.instantiate` (6) | Enemies and chests dropped into rooms |
| `scene.load(path, params)` (5) | The next floor, carrying the seed and the run's state |
| Saves (5) | A meta-progression file that survives death. Each run itself doesn't |
| Tests (9) | Seed-based floors are deterministic, so you can test them |

```lua
-- assets/scripts/floor.luau, on the Tilemap entity
local Floor = {}
Floor.rooms = 8
Floor.wall = 0          -- the wall tile's index in your tile set

function Floor:start()
    local params = scene.params() or {}
    math.randomseed(params.seed or os.time())
    local map = self.entity
    map:clear_tiles()
    map:fill_tiles(-40, -40, 40, 40, self.wall)

    local x, y = 0, 0
    local centres = {}
    for i = 1, self.rooms do
        local w, h = math.random(4, 8), math.random(3, 6)
        for cx = x - w, x + w do
            for cy = y - h, y + h do map:paint_terrain(cx, cy, "ground") end
        end
        table.insert(centres, { x, y })
        -- walk to the next room and carve a corridor on the way
        local nx, ny = x + math.random(-14, 14), y + math.random(-10, 10)
        while x ~= nx do x += (nx > x) and 1 or -1; map:paint_terrain(x, y, "ground") end
        while y ~= ny do y += (ny > y) and 1 or -1; map:paint_terrain(x, y, "ground") end
    end

    scene.find("Player").position = map:tile_to_world(centres[1][1], centres[1][2])
    for i = 2, #centres do
        local c = centres[i]
        scene.instantiate("prefabs/slime.vprefab", { position = map:tile_to_world(c[1], c[2]) })
    end
end

return Floor
```

`paint_terrain` picks the right edge and corner tiles on its own, so the corridors look
hand-placed. Put a Goal in the last room that calls `scene.load` with `seed + 1`, and a test that
loads seed 42 and checks the player can walk to it. That way a broken generator never reaches a
player.

## Co-op shooter

Start from Multiplayer Arena (chapter 8).

| Piece | What it does here |
|---|---|
| Server authority (8) | Damage, pickups and enemy AI only run where `net.is_server()` |
| `net.rewind_raycast` (8) | Lag-compensated hits, so shots land where the shooter saw them |
| BehaviorTree + Perception (5) | Enemies that pick the nearest player, on the server |
| Relevancy (8) | Players only receive the part of the map near them |
| Spawner + GameRules (2) | Waves, a timer and a win condition |
| Effects and audio (7) | Muzzle flash and hit sounds are cosmetic, so play them locally at once |

Start with two players and one enemy type. Measure with `--show network` before you add the
fourth player, because bandwidth problems are much cheaper to fix early.

## Physics sandbox

Any 3D template. This one's for people who just want to break things.

| Piece | What it does |
|---|---|
| Destructible | Breaks into `pieces` fragments at `strength`. Walls with `support` collapse properly |
| Joints | Hinges, sliders and springs, with `break_force` and motors |
| Ragdoll | `off`, `kinematic`, `powered` or `passive`, and `ragdoll_get_up` to stand back up |
| Cloth | Flags, curtains and hammocks that drape over colliders and flap in the wind |
| Water | Buoyancy for anything with a RigidBody (6) |

An explosion fits in one short script:

```lua
-- assets/scripts/barrel.luau, on a barrel with Health
local Barrel = {}
Barrel.radius = 6
Barrel.force = 25

function Barrel:on_event(name)
    if name ~= "died" then return end
    local c = self.entity.world_position
    scene.effect("explosion", { position = c })
    for _, e in physics.overlap_sphere(c, self.radius) do
        if e.id == self.entity.id then continue end
        local push = vector.normalize(e.world_position - c) * self.force
        if e:has("Destructible") then e:damage(e.world_position, self.force * 4) end
        if e:has("Ragdoll") then e:set_ragdoll("passive") end
        e:add_impulse(push)
    end
    events.emit("shake", { amount = 1 })
    self.entity:destroy()
end

return Barrel
```

The screen shake comes from the camera script in chapter 7. A thrown ragdoll gets back up with
`entity:ragdoll_get_up(0.4)`. Play your "get up from back" clip when the result's `face_up` is
true, and the "from front" clip otherwise.

## When Luau isn't enough

1. Native plugins. `gamut plugins MyGame --new pathfinder` makes a C template with a CMake file.
   Build it, and scripts call `plugins.call("pathfinder.solve", {...})`. Exports ship the library
   next to the pack. See [Plugins](../PLUGINS.md).
2. Helper processes. Declare a program under `"bridges"` in `gamut.project` (a Python ML model,
   a .NET simulation) and talk to it with `bridge.open("sim"):request({ op = "frame" })`, one JSON
   message per line.
3. Procedural meshes. `entity:set_mesh_data{positions=..., indices=..., normals=...}` builds
   geometry from tables, which is handy for roads, ropes, voxel chunks and anything else you'd
   rather compute.
4. The engine itself. It's all here, under Apache-2.0. [Architecture](../ARCHITECTURE.md) explains
   how the pieces fit, and [Contributing](../../CONTRIBUTING.md) explains how to send a change back.

## Last words

1. Make the smallest version that's fun, then grow it. A greybox level that feels good beats a
   gorgeous one that doesn't.
2. Write a test the moment something breaks twice.
3. Profile before you optimise, and ship before you're ready. You'll never feel ready.

That's the journey. Go make something we didn't think of, and then tell us about it in
[Discussions](https://github.com/FenXtD/gamut/discussions).

Back to [the map](README.md).
