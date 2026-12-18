# Hello Vix (VICTUS sample)

The smallest 3D sample: Vix, the VICTUS mascot, hovers on a stage with a camera, a sun and a
ground plane. An animation controller loops its `Idle_Hover` clip; press a key and Vix waves or
celebrates, then settles back into the hover by itself. One scene, one controller, one short script.

<img src="../../library/characters/victus_vix.png" width="256" alt="Vix, the VICTUS mascot, hovering on its thruster">

```sh
victus run samples/hello_vix                 # play
victus_editor samples/hello_vix              # open it in the editor
victus simulate samples/hello_vix --scene scenes/autoplay.vscene --frames 840 --seed 1 --save final.vscene
```

`scenes/autoplay.vscene` is the same scene with the script's `autoplay` property on: Vix waves
and celebrates in turn every 3.5 seconds. The `victus_sample_hello_vix` CTest runs it headless
for 14 seconds and checks that the final scene's status line reads "Waves 2    Celebrations 2",
counted from the states the controller actually entered.

## Controls

| Action | Keyboard | Gamepad |
| --- | --- | --- |
| Wave | 1 or W | X (West) |
| Celebrate | 2 or C | A (South) |

## How it works

| Part | File |
| --- | --- |
| Vix, the animated library character (CC0, node animation, 10 clips) | `assets/models/victus_vix.glb`, a copy of [`library/characters/victus_vix.glb`](../../library/characters/victus_vix.glb) kept in sync by `tools/library/vix_model.py` |
| Animation controller: `Idle` loops `Idle_Hover`; the `wave` and `celebrate` triggers cross-fade into the one-shot `Wave` and `Celebrate` states, which return to `Idle` when the clip ends (`exit_time` 1) | `assets/anim/vix.vanim` |
| Fires the triggers from the `wave` and `celebrate` input actions (or the autoplay timer) and shows the controller's state | `assets/scripts/vix.luau` |
| Camera, sun, environment, ground plane, Vix's `Animator` and `Script`, and the HUD | `scenes/main.vscene` |

The script is three calls: `input.action_pressed`, `entity:anim_trigger` and `entity:anim_state`
([docs/ANIMATION.md](../../docs/ANIMATION.md)). To play another clip, add a state for it to
`vix.vanim` (any of `Happy_Bounce`, `Thinking`, `Sad_Droop`, `Error_Shake`, `Fly_Forward`,
`Turn_Left`, `Turn_Right`) with a trigger, the same way as `Wave`. The clips are listed in the
[library README](../../library/README.md#characters).

To use Vix in your own project, install it from the Asset Store (Window > Asset Store > VICTUS
Library, search for Vix) or copy the GLB and this controller into your `assets/` folder.
