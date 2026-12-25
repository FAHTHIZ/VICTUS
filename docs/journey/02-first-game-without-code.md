# 2. Your first game, no code

> Author's note: A lot of engines sell "no code" and then hand you a node graph the size of a
> subway map. Here no code means no code. You click an object, press a button that says what it
> should be, and it becomes that. Programmers, don't skip this one. Every Behaviour in this chapter
> saves you a script later.

You'll build a short 2D platformer from an empty scene: a floor, a player who runs and double
jumps, coins, a patrolling enemy you can stomp, spikes, a moving platform with a switch, a locked
door, a checkpoint and a goal flag. You'll also get a HUD with score, lives and a timer.

## Start empty

```bash
$B/gamut new Hopper --template empty2d
$B/gamut_editor Hopper
```

You get an orthographic camera and nothing else. If you'd rather be walked through the first five
minutes, `$B/gamut_editor --lesson 2d` starts the same build as a guided lesson with a "Do it for
me" button on every step.

## 1. A floor

1. Entity > Sprite. In the Inspector, make it wide with Size (try 20 by 1).
2. Add Component > Collider 2D, so things can stand on it.
3. Rename it Ground (double-click in the Hierarchy). Names matter later, because Behaviours and
   scripts find objects by name.

Make a few more sprites as ledges at different heights. Move is W, Rotate E and Scale R, and holding
Ctrl while dragging flips grid snapping on or off.

## 2. A player

1. Entity > Sprite, placed above the floor.
2. In the Inspector press Make it a... > Player.

That single press adds four things: Platformer Movement (run and jump), Health (3 hit points, respawn
on death), Camera Follow on the camera, and a Game Rules object for the whole scene, because a game
needs someone keeping score. The whole thing is one undo step.

Press Ctrl+P and click the viewport. A and D run and Space jumps. Press Ctrl+P again to stop, and
everything goes back to where it was.

Now open the Platformer Movement component. These are the fields that decide how your game feels:

| Field | Default | Try |
|---|---|---|
| Speed | 6 | 8 for a fast, Sonic-ish feel |
| Acceleration / Deceleration | 60 / 70 | 20 / 10 for ice |
| Jump Speed | 9 | 12 for floaty, 7 for grounded |
| Max Jumps | 1 | 2 for a double jump |
| Coyote Time | 0.1 s | Lets a jump still count just after you run off a ledge |
| Jump Buffer | 0.12 s | Remembers a jump pressed just before you land |
| Variable Jump | on | Releasing Space early cuts the jump short |

Set Max Jumps to 2. Coyote time and the jump buffer are why the movement feels kind even though
the player is mashing buttons a few frames late. Leave them on.

## 3. Things to collect, things that hurt

| Make it a... | What it adds | Change this |
|---|---|---|
| Coin | A Collectible of kind Score, amount 1 | Amount, a Sound, a Message |
| Hazard | A Hazard: 1 damage, knockback 6 | Instant Kill for pits and lava |
| Enemy | A stompable Hazard, a Patrol that turns at ledges, 1 hit point | Patrol Offset and Speed |
| Checkpoint | Respawn point once touched | |
| Goal | Reaching it wins | Mode: Win, NextScene or LoadScene; Require All Collectibles |

Put ten coins along a route, a row of spikes in a gap, and two enemies on ledges. Jump on an enemy
to stomp it. Walk into one to lose a life. Patrol turns around at ledge edges, so your enemies won't
march off cliffs unless you untick Turn At Ledges.

Once you've built one good coin, right-click it in the Hierarchy and choose Create Prefab. Now you
can drag copies from Assets, and changing the prefab changes every coin at once.

## 4. Platforms, switches, doors and keys

1. Make a sprite into a Moving Platform. It travels to Offset and back, and anything standing on it
   rides along. Tick Wait For Trigger so it stays put for now.
2. Name the platform Platform. Make another sprite a Switch. Its Trigger targets "Platform" with the
   Start action. Walk up and press E, and the platform starts moving.
3. Make a tall sprite a Door. It's solid and needs a Key. Make a small sprite a Key and hide it
   somewhere annoying.
4. Make a sprite a Sign and write a hint in Trigger > Message.
5. Make a sprite a Jump Pad. Landing on it launches the player at Strength 16.

The Door's Trigger has Required Item set to Key. Walk into it empty-handed and it tells you "You
need a Key". That message is free, and you didn't write it.

## 5. The rules of the game

Select the Game Rules object that Make it a... Player created:

| Field | Use it for |
|---|---|
| Score To Win | Win by points instead of a flag |
| Lives | 3 by default; 0 means no game over |
| Time Limit | Seconds on the clock; running out loses |
| Show HUD | Score, lives, timer and health bar on screen |
| Title / Start Prompt | A title card before play starts |
| Allow Pause | Esc pauses |
| Keep Best Score | Remembers the high score between runs |
| Carry Over | Score and lives survive into the next level |

Set a 90-second limit and play your level against the clock. Now it's a game.

## 6. A second level

1. File > Save Scene As, `scenes/level2.vscene`. Rearrange it so it's harder.
2. Back in level 1, set the Goal's Mode to NextScene (or LoadScene and pick the file).
3. Leave Carry Over on in Game Rules so the score follows you.

## Why it works

Every Behaviour is an ordinary component written in C++
(`engine/script/include/gamut/script/behaviours.hpp`), and they talk to each other through
events: `collected`, `damaged`, `died`, `stomped`, `checkpoint`, `goal_reached`, `game_won`,
`life_lost` and about twenty more. Make it a... only adds and configures components. You could
build the same thing by hand with Add Component, and the result would be identical.

This matters in chapter 4. A script can listen for those same events, so you keep the Behaviours
for the boring 90% and write code only for the part that makes your game yours.

## The rest of the Behaviour box

| Behaviour | What it's for |
|---|---|
| Top Down Movement | Zelda-style or twin-stick movement, optionally relative to the camera |
| Spawner | Spawns a prefab every Interval seconds, up to Max Alive |
| Shooter + Projectile | A gun: projectile prefab (empty for a built-in bullet), action "fire", cooldown, automatic, a target tag |
| Chase | Follows the player inside Detect range, gives up past Lose range |
| Lifetime | Destroys itself after a while (bullets, effects) |
| Conversation | A full `.vdlg` dialogue with speakers, from chapter 5 |
| Light Flicker | Candle, Broken, Pulse or Strobe lights |

## Things to try

1. Make a turret. Give a sprite a Shooter, tick Automatic, set Cooldown to 1.8 and Target Tag to
   Player. "Player" also matches anything with a movement Behaviour, so you don't have to tag it.
2. Make a Spawner drop slimes from a pipe every 3 seconds, Max Alive 4.
3. Make a boss room: a big Enemy with Health 10 and a Goal that Requires All Collectibles.
4. Compare yours with `$B/gamut new Ref --template nocode`, which uses every piece in this chapter.

Next: [3. Into the third dimension](03-going-3d.md).
