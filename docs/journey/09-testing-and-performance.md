# 9. Testing and performance

Nobody makes a game because they love writing tests. But the second time a "tiny tweak" to jump
height breaks the level you finished last month, you'll come back here. The nice part is that
Gamut's tests play your game the way a player does, with buttons, so they read like a speedrun more
than a spreadsheet.

## Playtests as code

Put files named `<something>.test.luau` in the project's `tests/` folder. Each `test_<name>`
function is one case, and each case starts a fresh copy of the game with physics, animation, audio,
streaming and your scripts running for real. Each also gets its own empty save folder.

```lua
-- tests/hopper.test.luau
local T = {}
T.scene = "scenes/main.vscene"
T.timeout = 900   -- frames before a case fails as timed out

function T:test_double_jump_reaches_the_ledge(t)
    local player = scene.find("Player")
    t:wait(30)                      -- land first
    local y = player.position.y
    t:press("Space")
    t:wait(12)
    t:press("Space")                -- second jump in mid-air
    t:wait_until(function() return player.position.y > y + 3 end, 60, "double jump is high enough")
end

function T:test_coin_scores(t)
    local coin = scene.find("Coin")
    local player = scene.find("Player")
    player.position = coin.position + vector.create(-1, 0, 0)
    t:hold("D")
    t:wait_until(function() return (game.score() or 0) >= 1 end, 120, "touching a coin scores")
    t:release("D")
end

function T:test_dash_has_a_cooldown(t)
    local player = scene.find("Player")
    t:press("K")
    t:wait(2)
    t:expect(player:ability_cooldown("dash") > 0, "dash starts its cooldown")
    t:wait_seconds(1)
    t:equal(player:ability_cooldown("dash"), 0, "cooldown finished")
end

return T
```

The context `t` has `expect`, `equal` (deep for tables), `near` (with a tolerance), `wait`,
`wait_seconds`, `wait_until`, `press`, `hold`, `release`, `axis` for analog sticks, `mouse_to`,
`mouse_by`, `scroll`, `type` and `log`. Controls use binding names: `Space`, `D`, `Mouse.Left`,
`Pad.South`, `Pad.LeftX+`. Set `T.fps = 30` or `144` to catch bugs that depend on frame rate.

Run them:

```bash
$B/gamut test Hopper                                  # PASS/FAIL per case, exit 1 on failure
$B/gamut test Hopper --filter dash                    # just the dash cases
$B/gamut test Hopper --junit results.xml              # for CI dashboards
```

In the Studio, Window > Test Runner streams results as each case finishes. Double-click a failure to
open its line. Failing tests also stay in the Problems panel until they pass again. Each run is a
separate process, so a test that hangs can't take the Studio down.

## Recorded sessions as tests

Sometimes it's easier to just play. A capture stores every frame's input, frame times, the random
seed and a digest of the game state every 60 frames.

```bash
$B/gamut run Hopper --record tests/level1_route.vcapture     # play the level normally
$B/gamut simulate Hopper --replay tests/level1_route.vcapture
```

Any `.vcapture` in `tests/` runs as a test. When something changes how the game plays, the replay
fails at the frame where it diverged and names the culprit, for example
`Keeper: script.score 11 expected 10`. In the Studio, the toolbar's Record button and Play >
Replay Last Capture do the same.

Record a full run of every level once it's finished. Those captures are your safety net.

## Headless smoke checks

```bash
$B/gamut check Hopper                                     # every scene, script, tree, dialogue, sequence
$B/gamut simulate Hopper --frames 1200 --hold D,Space     # run and jump for 20 seconds, no GPU
$B/gamut run Hopper --frames 300 --keys Space@5,D@20-120 --screenshot shot.png
```

The last one presses keys at given frames and saves the final frame, which makes a cheap visual
check for a level's opening shot.

## Measuring performance

1. Window > Profiler shows frame times (p50, p95 and p99), CPU time per scope (systems, scripts,
   render passes), GPU memory, and records a 300-frame trace you can open in Perfetto or Chrome.
2. `gamut run Hopper --profile report.json` writes the same report after a run.
3. To profile an exported build on another machine, start it with `--profile-port 27961`, then
   in the Profiler pick Target: Remote Player and connect. `gamut profile-watch 127.0.0.1:27961
   --seconds 30 --out live.json` does the same from a terminal. On a network you share, add
   `--profile-password <word>` to the player and set `GAMUT_PROFILE_PASSWORD` to the same word
   where Studio runs; the link is then encrypted.
4. `gamut run Hopper --render-report render.json` lists every rendering feature as active, reduced
   or off, and why.

### Where the time usually goes

| Symptom | Likely cause | Fix |
|---|---|---|
| Scripts high in the profiler | Searching every frame: `scene.find`, `scene.query` in `update` | Look things up once in `start` and keep them |
| Long physics steps | Many dynamic bodies awake, mesh colliders on moving things | Primitive colliders, sleeping bodies, collision layers |
| Lots of draw calls | Many unique materials | Share materials, use material instances, prefabs |
| Far AI costs a lot | Every agent thinks every frame | `SimulationLod` on agents; behaviour tree `tick_interval` |
| Hitches when moving | Loading a big level at once | `gamut world` streaming, smaller textures |
| Slow on low-end hardware | Medium/High effects | Quality tiers: `graphics.set_quality("low")`, `set_render_scale` |

Quality tiers (Low, Medium, High, Ultra) scale shadows, SSAO, contact shadows, reflections and
rain or snow drop counts, among others.
Test on Low early. Players with the weakest laptops write the loudest reviews.

## Things to try

1. Write a test that walks into each Hazard and checks that `life_lost` follows.
2. Record a capture of your fastest run and keep it as `tests/speedrun.vcapture`.
3. Profile with 50 enemies, then add `SimulationLod` and profile again.

Next: [10. Shipping](10-shipping.md).
