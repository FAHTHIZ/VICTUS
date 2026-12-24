# 7. Feel and polish

> Author's note: Two games can have the same mechanics, where one feels like wet cardboard and the
> other feels like a slot machine that loves you. The difference is about forty small things: a
> puff of dust on landing, a beat of slow motion on a kill, the music ducking when someone talks.
> This chapter is those forty things. They're cheap and they're the best hours you'll spend.

## Particles: make things go puff

The quickest route is the twenty built-in effects. Find them in the Place panel's effects group, or
spawn one from a script:

```lua
scene.effect("impact_dust", { position = feet })           -- one-shot, cleans itself up
scene.effect("torch", { parent = torch_entity })            -- follows its parent
scene.effect("confetti", { position = goal, lifetime = 3 })
```

| Group | Effects |
|---|---|
| Fire | `fire`, `torch`, `embers` |
| Smoke | `smoke`, `steam`, `ground_mist` |
| Impact | `sparks`, `explosion`, `impact_dust`, `blood` |
| Weather | `rain`, `snow`, `falling_leaves` |
| Ambient | `dust_motes`, `fireflies`, `fountain` |
| Magic | `magic_swirl`, `portal`, `healing`, `confetti` |

For your own, add a `ParticleEmitter`. It has rate and bursts, a shape (point, sphere, cone,
box), speed, gravity, drag, size and colour over life, spin, additive blending and soft fading
into geometry. It also takes flipbook textures (a grid of frames, up to 15 by 15) for smoke and
flames. 2D scenes draw the same emitters as sprites. Scripts call `emit_particles(n)` for a burst,
`set_emitting(on)` for a stream, and `particles()` to see how many are alive.

## Game feel recipes

### Landing dust and footsteps

```lua
-- on the player
function Feel:start() self.was_grounded = true end

function Feel:update(dt)
    local g = self.entity.grounded
    if g and not self.was_grounded then
        scene.effect("impact_dust", { position = self.entity.position })
        audio.play("audio/land.ogg", { volume = 0.6, pitch = 0.9 + math.random() * 0.2,
                                       position = self.entity.position })
    end
    self.was_grounded = g
end
```

The random pitch matters. The same sample at the same pitch every time is how a game starts to
sound cheap. Movement Behaviours also fire a `footstep` event, and First Person Movement has a
Footstep Sound field.

### Screen shake

Camera Follow moves the camera before scripts run, so a script on the camera can add an offset on
top:

```lua
-- on the camera
local Shake = {}
Shake.decay = 4

function Shake:start() self.trauma = 0 end

function Shake:on_event(name, payload)
    if name == "shake" then
        self.trauma = math.min(1, self.trauma + ((payload and payload.amount) or 0.5))
    end
end

function Shake:update(dt)
    if self.trauma <= 0 then return end
    local s = self.trauma * self.trauma * 0.3      -- squared, so small hits stay small
    local t = time.now() * 40
    self.entity:translate(vector.create(math.noise(t, 1) * s, math.noise(t, 2) * s, 0))
    self.trauma = math.max(0, self.trauma - self.decay * dt)
end

return Shake
```

Behaviour events like `damaged` and `stomped` go to the player, not the camera. So the player
passes them on, and anything that wants a shake just asks for one:

```lua
-- on the player
function Hero:on_event(name)
    if name == "damaged" then events.emit("shake", { amount = 0.6 }) end
    if name == "stomped" then events.emit("shake", { amount = 0.3 }) end
end
```

### Hit stop and slow motion

```lua
cvar.set("game.time_scale", 0.1)            -- everything at a tenth of the speed
self.entity:start_timer("unfreeze", 0.006)  -- timers run on game time: ~0.06 s for real
-- in on_event:
if name == "unfreeze" then cvar.set("game.time_scale", 1) end
```

Use a couple of frames of hit stop on a heavy hit and a second of 0.3 on the final enemy. People
will think you hired an animator.

### Flash and glow

`set_color` tints a mesh or sprite and `set_emissive(color, strength)` makes it glow. Health blinks
the entity during invulnerability on its own. For a pickup, try a quick emissive pulse plus a
`healing` effect.

## Cameras and cutscenes

1. Camera Follow: Offset places the camera, Smoothing sets how snappy it is (0 locks it on), and
   Follow X, Y and Z pick axes. For a side-scroller that doesn't bob, turn off Follow Y.
2. Several cameras: switch with `entity:set("Camera", { primary = true })`.
3. Cutscenes go in the Sequencer (Window > Sequencer). A `.vseq` timeline animates transforms,
   any component field, lights, materials, animation clips, audio, camera cuts and events, and the
   Curves view edits tangents. Play it with `entity:play_sequence("cinematics/intro.vseq")`. Events
   on the timeline arrive in `on_sequence_event`. With Conversation's Lock Player, you have a
   full story beat. See [Sequencer](../SEQUENCER.md).

## Animation

Characters use `.vanim` controllers: states that play a clip or blend several by a parameter (Idle
at 0, Walk at 1.6, Run at 5), plus transitions on conditions. Drive them with parameters:

```lua
local v = self.entity.velocity
self.model:set_anim_param("speed", vector.magnitude(vector.create(v.x, 0, v.z)))
self.model:set_anim_param("grounded", self.entity.grounded)
if jumped then self.model:anim_trigger("jump") end
```

Window > Animation previews a controller in the editor scene with live sliders. Mark a state
`root_motion` and the clip moves the character. `set_ik_target` plants hands and feet, and
`anim_events()` returns clip markers such as footfalls. For 2D, a `.vsheet` with a SpriteAnimator
plays clips by name with `entity:play_sprite("run")`. The full format is in
[Animation controllers](../ANIMATION.md).

## Sound and music

1. An `AudioSource` holds a clip, bus, volume, pitch, loop, play on start, stream (for music) and
   spatial settings. Drag a `.wav`, `.ogg`, `.mp3` or `.flac` onto Clip.
2. The buses are Master, Music, Sfx, Ui, Ambient and Voice. Give each its own volume slider in your
   options menu with `audio.set_volume("Music", 0.6)`.
3. Duck the music while characters talk: `audio.set_ducking("Music", "Voice", { depth = 0.5 })`.
4. Make rooms sound like rooms with a `ReverbZone`, and tick `occlusion` on sources so walls muffle
   them. An `AcousticMaterial` makes concrete block more than wood.
5. A listener under water hears everything muffled without being told. Use
   `audio.set_lowpass("Sfx", 600)` for the same effect when the player is stunned.

## Menus and HUDs

Game Rules draws a HUD for you. When you want your own:

1. Window > Tools > UI Editor gives you a visual canvas with preview sizes from 720p to 4K, phone
   and tablet.
2. A `UiCanvas` is authored at 1280x720 and scales with the window. Under it go `UiRect` (anchors,
   pivot, size) plus `UiPanel`, `UiImage`, `UiText`, `UiButton`, `UiSlider`, `UiToggle`,
   `UiTextInput`, `UiProgressBar`, `UiLayout` and `UiScroll`.
3. Give each UiButton an action string. Clicks bubble up to any ancestor's script.

```lua
-- on the menu canvas
local Menu = {}

function Menu:on_click(button, action)
    if action == "play" then scene.load("scenes/level1.vscene")
    elseif action == "quit" then game.quit() end
end

function Menu:on_value_changed(widget, action, value)
    if action == "music_volume" then audio.set_volume("Music", value) end
    if action == "big_text" then accessibility.set{ text_scale = if value then 1.5 else 1 } end
end

return Menu
```

Set the canvas's Keyboard Navigation so gamepads and arrow keys can move the focus, and call
`ui.focus(scene.find("Play Button"))` to choose where it starts. `ui.pointer_over_ui()` tells your
gameplay code to ignore clicks that land on the HUD. `graphics.set_quality("low")` and
`graphics.set_render_scale(0.75)` give players a graphics menu.

### Accessibility

Every game gets player options for its UI. `accessibility.set{...}` covers `text_scale` (0.5 to 3),
`subtitles`, colour-vision modes for protanopia, deuteranopia, tritanopia and achromatopsia, and
`high_contrast`. `accessibility.subtitle("Over here!", 3, "Mira")` shows a subtitle with the
speaker in colour. Give widgets a `UiAccessible` name, and focus changes are announced for screen
readers. Save the options with `save.write` and apply them at start.

## Translations

One string table per language goes in `assets/localization/<locale>.vstrings`:

```json
{ "name": "Français", "strings": { "hud": { "score": "Score : {score}", "start": "Appuyez sur Espace" } } }
```

Set a UiText's `key` field to `hud.start` and it follows the locale. From code, use
`loc.text("hud.score", { score = 120 })` or `set_text_key`. Plurals use CLDR rules, so
`loc.plural("hud.coins", n)` reads correctly in Polish too. `loc.set_locale("fr")` switches for the
session. `gamut strings` lists dialogue lines that are still missing from the string table, and
`gamut strings-sheet` swaps tables with translators as CSV.

## Things to try

1. Make a landing squash: scale the sprite to (1.2, 0.8) on landing and ease it back over 0.1 s.
2. Make the final enemy's death a two-second slow motion with the camera pulling in, then a
   `confetti` burst.
3. Build a pause menu with Resume, Options and Quit. Game Rules' `paused` and `resumed` events tell
   you when to show it.
4. Put the whole game in a second language and play it through. You'll find every hard-coded
   string.

Next: [8. Multiplayer](08-multiplayer.md).
