# 3. Into the third dimension

> Author's note: Everything you learned in chapter 2 still works here. The Behaviours don't care
> whether the world is flat. The only real difference in 3D is that the camera now has opinions,
> and lighting becomes a hobby you'll lose whole evenings to.

You'll make three small games in this chapter. First a third-person obstacle course, then a
first-person explorer, then a horror hallway with a jump scare in it. None of
them need a script.

## Part A: a third-person obstacle course

```bash
$B/gamut new Lava --template empty
$B/gamut_editor Lava
```

Or run `$B/gamut_editor --lesson 3d` for the guided version.

1. Entity > Cube. Make it flat and wide with Scale (try 12, 0.5, 12) and add a Collider. That's
   your floor.
2. Another cube above it, then Make it a... > Player. In 3D the player gets Top Down Movement, so
   WASD moves you relative to the camera. You also get Health that respawns you, and a Camera Follow
   that sits behind and above at offset (0, 4, 8).
3. Top Down Movement starts with Jump Speed 0, which means no jumping. Set it to 6.
4. Build stepping stones: small cubes with Colliders and gaps between them.
5. Put a big flat cube under everything as lava. Make it a Hazard and tick Instant Kill.
6. Sprinkle spheres along the route and Make them Coins. Put a Checkpoint halfway and a Goal at the end.
7. Make a cube an Enemy. It patrols, and you can jump on it.
8. Make a Moving Platform that crosses the widest gap. Try Spin for a rotating one.

Press Ctrl+P. You now have a small 3D platformer. Compare it with the `nocode3d` template, which
adds a turret and a gold gate.

### Make it look like a game

1. Select the Environment (every 3D scene has one). Turn on sun shadows and set
   `contact_shadow_length` to 0.3 for crisp shadows under your feet.
2. Change the sky, the fog colour and the exposure until the lava glows.
3. Assets > Asset Store... (it opens as a tab next to the Viewport) and pick a free scanned material from Poly Haven or
   ambientCG. Drop it on the floor. Chapter 6 covers this properly.
4. Add a Point Light near the lava with Light Flicker in Candle mode. Instant atmosphere.

### Use a real character

A cube with legs is charming but limited. Start a project from the `3d` template to see the
Mannequin M starter character: it already has the Idle, Walk, Run, Jump, Fall, Land and Interact
clips, the `assets/anim/characters/gamut_locomotion.vanim` controller and a player script that feeds
it. The Characters workspace opens the Character Creator, where you can shape your own body, face
and hair. Hand items to a character through its sockets: `Socket.Head`, `Socket.Hand.L`,
`Socket.Hand.R`, `Socket.Back` and `Socket.Root`. The full pipeline is in
[Characters](../CHARACTERS.md).

## Part B: a first-person explorer

```bash
$B/gamut new Tower --template empty
```

1. Make a floor, then a cube where you want the player to stand.
2. Make it a... > First-Person Player. It gets First Person Movement and a child camera called Eyes
   at 1.6 m. The mouse is captured during play. Escape frees it and a click takes it back.
3. Build stairs and ledges from cubes. The character controller climbs steps on its own.

| First Person Movement field | Default | Notes |
|---|---|---|
| Speed / Sprint Speed / Crouch Speed | 3.5 / 6 / 1.6 m/s | Sprint is Shift, crouch is C |
| Jump Speed | 4.5 | 0 turns jumping off |
| Look Sensitivity | 0.12 degrees per pixel | Gamepad look has its own speed |
| Head Bob | 0.035 m | 0 for a steady camera |
| Sway | 1.2 degrees | Roll when strafing, the body-cam look |
| Footstep Sound | none | Plays every Step Length (0.75 m) on the ground |
| Eye Height / Crouch Eye Height | 1.6 / 0.95 m | |

Put a Coin on every ledge and a Goal on top. That's the `firstperson` template, built by hand.

## Part C: a horror hallway

This part is where no-code gets genuinely scary.

```bash
$B/gamut new Hallway --template empty
```

1. Build a long corridor from cubes, with a turn at the end. Dark materials help.
2. Add a First-Person Player.
3. Add > Spot Light, drag it onto the Eyes camera so it's a child of the Eyes camera, then Make it a... > Flashlight. F toggles it.
   Set Battery to 90 seconds. It starts flickering below 20% charge, and when it runs out a
   `flashlight_empty` event fires.
4. Make a few cubes Batteries and hide them in side rooms.
5. Put Point Lights along the ceiling and Make them Flickering Lights. Set Mode to Broken, with
   Off Chance 0.35 and a Buzz Sound if you have one. They cut out and stutter back on.
6. On the Environment, turn on volumetric fog. Add a Post Process Volume over the corridor with
   film grain, a vignette and lower saturation. Its Blend Distance fades the look in as you walk.
7. The scare. Put something horrible at the end of the corridor, name it Scare, and turn off its
   Mesh Renderer > Visible. Then put a cube across the corridor a few steps before it and Make it a...
   > Scare. That invisible zone reveals Scare once, when you walk in. Add a sound on it.
8. Make a Key in a side room and a Door at the exit. With an animated door from the Asset Store,
   the Door role switches to press E to open and close.

Play it with the lights off and headphones on. Then open the `horror` template and see how much
further the same pieces go. The `bodycam` template is the same idea pointed at found-footage realism:
a wide, distorted chest camera, rain, a REC overlay and evidence to collect.

## Talking characters

Any object can say a few lines. Make it a... > Talker gives it a Trigger with Press To Use, and
each `|` in Trigger > Message is one more press of E:

```text
Evening.|The bridge is out, you'll want the cave.|Mind the bats.
```

When you outgrow that, chapter 5 swaps it for a Conversation with a real `.vdlg` screenplay. That
gets you choices, variables, emotions, lip sync and characters who look at whoever is talking.

## Why it works

3D and 2D share the same Behaviours. The engine picks Jolt for 3D physics and Box2D for 2D, and the
character controllers on each side handle steps, slopes and moving platforms. Make it a... looks
at the scene to decide: a Player in 2D gets Platformer Movement, and in 3D it gets Top Down
Movement. First-Person Player always gets mouse look and a camera.

## Things to try

1. Turn Camera Follow's Offset to (0, 12, 0.1) for a top-down dungeon camera.
2. Lower Platformer or Top Down Movement's Deceleration for a slippery ice level.
3. Make a Jump Pad, then tilt its Direction for a side launch across a canyon.
4. In the horror hallway, give the Scare object a Chase (Detect Radius 6, Lose Radius 10) and a
   Hazard, so whatever appears also comes for you.

Next: [4. Your first scripts](04-first-scripts.md).
