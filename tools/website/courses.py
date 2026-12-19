"""The long courses of website/learn (ADR-0456), written by tools/website/build_pages.py.

Each course builds one complete game over many chapters and uses Studio 2 (ADR-0450..0455):
the workspace bar, the Place panel, Systems, Environment, Audio Mixer, World and the Character
Creator, then Behaviours, visual scripts (the Graph Editor) and Luau for the same game. Every
field, panel and function named here exists in the engine; when one changes, change it here.
"""

COURSES = [  # (path, nav label, card title, card text)
    ('learn/course-studio-2.html', 'Course: Studio 2', 'Studio 2, end to end', 'Workspaces, Place, Systems and the three experience levels.'),
    ('learn/course-arcade-2d.html', 'Course: 2D arcade', 'Star Rush: a 2D arcade shooter', 'Waves, bullets, score, lives, a boss and a title screen.'),
    ('learn/course-topdown-2d.html', 'Course: top-down 2D', 'Echo Dungeon: a top-down 2D adventure', 'Tiles, 2D lights, keys, doors, talkers, chasers and saves.'),
    ('learn/course-hybrid.html', 'Course: hybrid 2.5D', 'Lantern Valley: a hybrid 2.5D world', 'Sprite heroes on 3D terrain with water, weather and baked light.'),
    ('learn/course-fps.html', 'Course: first person', 'Blackout: a first-person game', 'Flashlight, batteries, AI that hunts you, shooting, horror and a cutscene.'),
    ('learn/course-third-person.html', 'Course: third person', 'Neon District: a third-person city', 'Your own human, animation, cars, traffic, ragdolls and a streamed city.'),
]


def kbd(*keys):
    return '+'.join(f'<kbd>{k}</kbd>' for k in keys)


def table(head, rows):
    h = ''.join(f'<th>{c}</th>' for c in head)
    r = ''.join('<tr>' + ''.join(f'<td>{c}</td>' for c in row) + '</tr>' for row in rows)
    return f'<div class="table-scroll"><table><tr>{h}</tr>{r}</table></div>'


def ol(*items):
    return '<ol class="do">' + ''.join(f'<li>{i}</li>' for i in items) + '</ol>'


def ul(*items):
    return '<ul class="do">' + ''.join(f'<li>{i}</li>' for i in items) + '</ul>'


def build(tutorial, code, note, shot, B, BLOB):
    nav = [(p, t) for p, _, t, _ in COURSES]

    def neighbours(i):
        prev = nav[i - 1] if i > 0 else ('learn/ship-your-game.html', 'Ship your game')
        nxt = nav[i + 1] if i + 1 < len(nav) else None
        return prev, nxt

    paths3 = 'Three ways to do the same thing'
    ways = lambda nocode, graph, luau: table(['No code (Behaviours)', 'Visual script (Graph Editor)', 'Luau'], [[nocode, graph, luau]])

    # ------------------------------------------------------------ Studio 2
    p, n = neighbours(0)
    tutorial(COURSES[0][0], 'Course: Studio 2, end to end',
             'A complete tour of VICTUS Studio 2: experience levels, workspaces, the Place panel, the Systems catalogue, Environment looks, the Audio Mixer, World streaming and the Character Creator.',
             'Studio 2 puts every engine system one click away without burying beginners. This course walks through each part once, so the five game courses after it can say "open Environment" and you know where to look.',
             ['45 minutes', 'Every user', 'No code'], [
        ('levels', 'Pick how much the Studio shows', '''<p>At the right end of the workspace bar (the row of tabs under the toolbar) is a three-way switch:</p>''' +
         table(['Level', 'Who it is for', 'What changes'], [
             ['<strong>Guided</strong>', 'First game, or teaching', 'Only the common settings of each component, with suggestions in the Inspector header and the Getting Started lessons up front.'],
             ['<strong>Creator</strong>', 'Everyday work', 'The full Inspector, the Place panel and every workspace. Expert-only fields stay folded.'],
             ['<strong>Expert</strong>', 'Power users', 'Every engine setting and statistic: render internals, physics layers, network replication, profiler counters, raw component JSON.'],
         ]) + '<p>The switch never changes your project, only what is drawn, so switch freely. The choice is remembered per computer.</p>' +
         shot(B, 's2_build', 'VICTUS Studio 2 Build workspace with the Player selected', 'The Build workspace in Creator level: Hierarchy, viewport, Inspector and Place.') +
         note('tip', 'Search beats menus', f'<p>Whatever the level, {kbd("Ctrl", "Shift", "P")} opens the command palette: type any action, panel, component or effect name and press Enter.</p>')),
        ('workspaces', 'Workspaces: one tab per job', '<p>Each tab of the workspace bar opens a layout made for one kind of work. Your own panel arrangement inside a workspace is kept.</p>' +
         table(['Tab', 'Opens', 'Use it to'], [
             ['<strong>Build</strong>', 'Hierarchy, viewport, Inspector, Place, Assets', 'Put objects in the scene, make them gameplay objects, press Play.'],
             ['<strong>World</strong>', 'A large viewport, Terrain Tools, World', 'Sculpt terrain, scatter trees, split a level into streamed cells.'],
             ['<strong>Logic</strong>', 'Graph Editor, Behaviour Tree Editor, Script Debugger, Console', 'Visual scripts, AI trees and Luau with breakpoints.'],
             ['<strong>Art</strong>', 'Material Editor, Environment', 'Materials, sky, fog, post-processing and baked light.'],
             ['<strong>Animate</strong>', 'Animation, Sequencer', 'Clips, state machines, IK and cutscenes.'],
             ['<strong>Characters</strong>', 'Character Creator, Animation', 'Make a human with sliders, then rig, animate and ragdoll it.'],
             ['<strong>Audio</strong>', 'Audio Mixer', 'Buses, ducking, reverb and every sound source in the scene.'],
             ['<strong>UI</strong>', 'UI Editor', 'HUDs, menus and buttons.'],
             ['<strong>Debug</strong>', 'Profiler, Systems, Network, AI Debugger', 'Find what is slow or wrong while the game runs.'],
         ]) + shot(B, 's2_world', 'VICTUS Studio 2 World workspace', 'The World workspace: a large viewport with the world tools beside it.')),
        ('place', 'The Place panel', '''<p><strong>Place</strong> is a searchable shelf of everything you can put in a scene. Click a tile to add it in front of the camera, already set up. Groups:</p>''' +
         table(['Group', 'Tiles'], [
             ['Shapes', 'Empty, Cube, Sphere, Plane, Cylinder'],
             ['Lights', 'Sun, Point, Spot and Area lights, Camera, Reflection Probe, Light Probe Volume, Post-Process Volume'],
             ['Characters', 'Orion, Nova, Mannequin M and F, Ragdoll Lab, <strong>Create a Human...</strong>'],
             ['Gameplay', 'Player, First-Person Player, Enemy, Coin, Hazard, Checkpoint, Goal, Moving Platform, Jump Pad, Key, Door, Sign, Switch, Talker, Flashlight, Flickering Light, Battery, Scare Zone'],
             ['2D', 'Sprite, 2D Light, Tile Palette'],
             ['Effects', 'Decal, Fog Volume, Force Field, Line, Mirror, and the effect presets: Fire, Torch Flame, Embers, Smoke Column, Steam, Ground Mist, Sparks, Explosion, Impact Dust, Rain Shower, Snowfall, Falling Leaves, Fireflies, Magic Swirl, Portal, Healing Aura, Confetti and more'],
             ['World', 'Terrain, Water, Tree, City, Traffic Network, Nav Mesh Surface, Streaming Source, Reverb Zone, Sound'],
             ['Interface', 'UI Canvas, Button, Text, Image, Progress Bar, Slider, Open UI Editor'],
         ]) + '<p>Gameplay tiles are the same as the Inspector\'s <strong>Make it a...</strong> roles: a Player tile is a body with movement, health and a following camera; you can still change every field afterwards.</p>'),
        ('inspector', 'The new Inspector', ul(
            'The header shows the object\'s name, its role (Player, Enemy...), its tags and a filter box: type <code>jump</code> to see only fields with "jump" in their name, across every component.',
            'Components are cards. Each card can be folded, switched off, reset or removed from its menu; a dot marks fields that differ from the default.',
            'In <strong>Guided</strong>, cards show the common fields first and a <em>More</em> line for the rest. In <strong>Expert</strong> every field is open.',
            '<strong>Add Component</strong> at the bottom has search. The <strong>Behaviours</strong> group is the no-code toolbox the courses use all the time.',
        )),
        ('systems', 'Systems: every engine system on one page', '''<p>Open <strong>Systems</strong> from the Debug workspace or the command palette. It lists the engine's systems (rendering, lighting, 2D and 3D physics, characters, vehicles, cloth, destruction, ragdolls, animation, IK, audio, acoustics, navigation, behaviour trees, perception, crowds, traffic, terrain, water, weather, foliage, particles, world streaming, sequencer, UI, localisation, networking, save games, scripting, visual scripting, plugins and more) with:</p>''' +
         ul('how many objects in the open scene use each one,',
            '<strong>Open tool</strong>, which opens that system\'s editor panel,',
            '<strong>Add to selected...</strong>, which adds the system\'s components to the selected object.') +
         '<p>It is the quickest way to answer "can VICTUS do X, and where is it?"</p>'
         + shot(B, 's2_debug', 'VICTUS Studio 2 Debug workspace with Profiler and Systems', 'The Debug workspace: Profiler and Systems side by side.')),
        ('environment', 'Environment: sky, light and weather in one click', '''<p>Open the <strong>Art</strong> workspace. The <strong>Environment</strong> panel starts with eight <em>looks</em>: Clear Day, Golden Hour, Overcast, Night, Foggy, Rain, Snow and Neutral Studio. Click one and the sun, sky, fog, ambient light, exposure and post-processing all change together, as one undo step.</p>''' +
         shot(B, 's2_art', 'VICTUS Studio 2 Art workspace with the Environment looks', 'The Art workspace: the eight Environment looks above the Sky and Ambient Light section.') +
         ul('A <strong>Quality</strong> switch (Low, Medium, High, Ultra) sets shadows, reflections and effects for the whole scene.',
            'Below it, the settings are in sections: Sun and Sky, Fog, Clouds, Lens Effects, Colour and Exposure, Ambient Occlusion, Reflections and more. They are the scene\'s Environment component, so scripts can read them too.',
            '<strong>Bake Lighting</strong> bakes lightmaps and light probes for static objects.',
            'The <strong>Volumes</strong> list shows every Post-Process and Fog volume in the scene: a cave can have its own fog and colour grade.') +
         note('', 'No Environment yet?', '<p>Press <strong>Add Environment</strong> at the top of the panel.</p>')),
        ('audio', 'The Audio Mixer', ul(
            'Open the <strong>Audio</strong> workspace. Each bus (Master, Music, SFX, Voice, Ambient, UI) is a strip with a volume fader, mute, low-pass and reverb send.',
            '<strong>Ducking</strong> lowers one bus while another plays: duck Music under Voice so dialogue is always heard.',
            'The sources list shows every Audio Source in the scene; click one to select it.',
            '<strong>Save to Project</strong> keeps the mix in <code>victus.project</code>: the game starts with it and restores its effects after every scene change. Unsaved changes are marked, and <strong>Revert</strong> goes back to the saved mix.',
            '<strong>Copy as Luau</strong> copies the mixer settings as <code>audio.set_volume</code>, <code>audio.set_ducking</code> and <code>audio.set_reverb_send</code> lines, ready to paste into a script (a pause menu that lowers music, for example).',
        ) + shot(B, 's2_audio', 'VICTUS Studio 2 Audio Mixer with six bus strips', 'The Audio Mixer: one strip per bus, wrapping to fit the panel.')),
        ('world', 'World: big levels that stream', ul(
            'Open the <strong>World</strong> workspace. The World panel shows a map of the scene from above, with its objects as dots.',
            '<strong>Create World</strong> (after saving, with Play stopped) splits the scene into a grid of cells saved as their own files. In the game, only cells near a <strong>Streaming Source</strong> (usually on the player) are loaded.',
            'The panel lists the world systems in the scene: terrain, water, foliage, traffic, navigation and weather, each with a button to select it.',
        )),
        ('creator', 'The Character Creator', ul(
            'Open the <strong>Characters</strong> workspace, or <strong>Place › Characters › Create a Human...</strong>.',
            'Phenotype sliders: Gender, Age, Muscle, Weight, Height, Proportions and Ancestry (African, Asian, Caucasian). Presets: Average, Athletic Man, Athletic Woman, Heavy, Elder, Teen, Child.',
            'Detail sliders for face and body come from the bundled MakeHuman modifiers. <strong>Randomize</strong> rolls a new person; <strong>Reset details</strong> keeps the phenotype.',
            '<strong>Save</strong> writes <code>assets/characters/&lt;name&gt;.mhm</code> (it opens in MakeHuman and MPFB2 too) and imports it as a rigged character. <strong>Save &amp; Place</strong> also puts it in the scene.',
        ) + shot(B, 's2_characters', 'VICTUS Studio 2 Character Creator', 'The Character Creator: presets, Body sliders, Ancestry and Face and Detail.') + note('', 'Honest limits', f'<p>The creator edits proportions with modifiers; it does not sculpt. Clothes and hair come from your own assets. See <a href="{BLOB}docs/KNOWN_LIMITATIONS.md">Known limitations</a>.</p>')),
        ('coding', paths3, '<p>Every course shows the same feature three ways. Use whichever you like; they mix freely in one game.</p>' +
         ways('Click <strong>Make it a...</strong> or add a Behaviour, set fields in the Inspector.',
              '<strong>Assets › New Visual Script</strong>, then wire nodes (On Died → Add Score). The graph becomes Luau when you save, so it runs just as fast.',
              'Add Component › <strong>Script</strong>, point it at a <code>.luau</code> file. Edits reload while the game runs.') +
         '<p>Behaviours send events (<code>damaged</code>, <code>died</code>, <code>collected</code>, <code>score_changed</code>, <code>game_won</code>...). Graph event nodes and Luau\'s <code>on_event(name, payload, sender)</code> receive them, so code only fills the gaps.</p>'),
    ], prev=p, nxt=n)

    # ------------------------------------------------------------ 2D arcade
    p, n = neighbours(1)
    tutorial(COURSES[1][0], 'Course: Star Rush, a 2D arcade shooter',
             'A long VICTUS course: build a complete 2D arcade shooter with waves of enemies, bullets, score, lives, power-ups, a boss, effects, sound and a title screen, with Behaviours, visual scripts and Luau.',
             'A ship at the bottom of the screen, waves of enemies from the top, a boss at the end. You build it with no code first, then score kills with a visual script and write the power-up and the boss in Luau.',
             ['About 3 hours', '2D', 'No code, then visual script and Luau', '14 chapters'], [
        ('plan', 'What you will build', '<p>Star Rush is a vertical shooter. You move with WASD or a stick, fire with the mouse, Space or the right trigger, and survive waves until the boss appears.</p>' +
         table(['Part of the game', 'Engine feature'], [
             ['Ship that moves on both axes', 'Top-Down Movement, Character Controller 2D (Top Down)'],
             ['Bullets', 'Shooter, Projectile, Lifetime'],
             ['Enemies in waves', 'Prefabs, Spawner, Health, Hazard'],
             ['Score, lives, timer, title, best score', 'Game Rules'],
             ['Explosions and stars', 'Place › Effects presets, particles'],
             ['Power-up', 'Collectible, visual script (On Collected)'],
             ['Boss', 'Luau: timers, events, patterns, <code>game.win()</code>'],
             ['Music and sounds', 'Audio Mixer, ducking'],
             ['HUD and pause', 'Game Rules HUD, UI Editor'],
         ])),
        ('project', 'Start the project', ol(
            'On the start screen press <strong>New Project</strong>, filter <strong>2D</strong>, pick <strong>No-Code Platformer</strong> and name it <code>StarRush</code>. The template brings the input actions, Game Rules and art you can reuse.',
            'In <strong>Getting Started</strong>, press <strong>2D platformer</strong>. You get a clean 2D scene with a camera. Skip the lesson steps; you are building your own game.',
            'Save it as <code>scenes/star_rush.vscene</code> (<strong>File › Save Scene As...</strong>) and choose <strong>Set As Startup Scene</strong> from its right-click menu in Assets.',
            'Pick <strong>Creator</strong> in the workspace bar and stay on <strong>Build</strong>.',
        ) + note('', 'From a terminal', '<p><code>victus new StarRush --template nocode</code></p>')),
        ('ship', 'The ship', ol(
            '<strong>Place › Gameplay › Player</strong>. Rename it <code>Ship</code> (double-click in the Hierarchy). Keep its <strong>Player</strong> tag.',
            'In the Inspector, remove <strong>Platformer Movement</strong> (card menu › Remove) and <strong>Camera Follow</strong>: an arcade camera stays still.',
            '<strong>Add Component › Behaviours › Top-Down Movement</strong>. Speed <code>7</code>, untick <strong>Face Movement</strong> so the ship always points up.',
            'On its <strong>Character Controller 2D</strong>, tick <strong>Top Down</strong>: no gravity, slides along walls.',
            'Drag your ship picture from your computer onto the window, then onto the Sprite\'s <strong>Texture</strong>. For pixel art: right-click it in Assets › <strong>Import Settings...</strong> › Filter <em>nearest</em>.',
            'Press Play: the ship flies in all directions.',
        ) + note('tip', 'Keep it on screen', '<p>Add four long, thin sprites around the screen edge with a <strong>Collider 2D</strong> and no texture (or switch their Sprite off). The controller slides along them.</p>')),
        ('shoot', 'Shooting', ol(
            'With Ship selected, <strong>Add Component › Behaviours › Shooter</strong>.',
            'Action <code>fire</code> (left mouse, right trigger), Direction <code>0, 1, 0</code>, Speed <code>14</code>, Cooldown <code>0.15</code>, Damage <code>1</code>, Target Tag <code>Enemy</code>. Leave Prefab empty for the built-in bullet.',
            'Add Space as a fire key: <strong>Edit › Input Actions...</strong>, select <code>fire</code>, add <code>Space</code>. (Space is also <code>jump</code>, which this game does not use.)',
            'Play and hold fire. Bullets vanish on their own after their Lifetime.',
        ) + note('', 'Your own bullet', '<p>Make a small sprite, add <strong>Projectile</strong> (velocity is set by the Shooter) and <strong>Lifetime</strong> <code>1.5</code>, right-click it in the Hierarchy › <strong>Create Prefab</strong>, delete it from the scene and set the Shooter\'s Prefab to it.</p>')),
        ('enemy', 'An enemy prefab', ol(
            '<strong>Place › Gameplay › Enemy</strong>. Name it <code>Drone</code>. Remove <strong>Patrol</strong>.',
            '<strong>Add Component › Behaviours › Projectile</strong>: Velocity <code>0, -2.5, 0</code>, Damage <code>1</code>, Target Tag <code>Player</code>. Now it flies down and hurts the ship on contact.',
            'Its <strong>Health</strong>: Max <code>2</code>, On Death <em>Destroy</em>. On its <strong>Hazard</strong>, untick Stompable.',
            'Add <strong>Lifetime</strong> <code>12</code> so missed drones leave the game.',
            'Right-click Drone › <strong>Create Prefab</strong>, then delete it from the scene. It now lives in <code>prefabs/</code>.',
        )),
        ('waves', 'Waves with Spawners', ol(
            '<strong>Place › Shapes › Empty</strong> above the top of the screen. Name it <code>Wave Spawner</code>.',
            '<strong>Add Component › Behaviours › Spawner</strong>: Prefab <code>prefabs/drone.vprefab</code>, Interval <code>1.2</code>, Max Alive <code>8</code>, Radius <code>7</code>.',
            'Play. Drones rain down at random places along the top.',
            'Make a second enemy, <code>Turret</code>: Health <code>4</code>, slower Projectile (<code>0, -1, 0</code>) and a <strong>Shooter</strong> with <strong>Automatic</strong> ticked, Direction <code>0, -1, 0</code>, Cooldown <code>1.2</code>, Target Tag <code>Player</code>. Prefab it and give it its own Spawner with Interval <code>6</code>, Max Alive <code>2</code>.',
        )),
        ('rules', 'Score, lives and a title screen', '<p>Select <strong>Game Rules</strong> in the Hierarchy (the template made one). Set:</p>' +
         table(['Field', 'Value', 'Why'], [
             ['Lives', '3', 'A hit that empties Health costs a life; the ship respawns.'],
             ['Score To Win', '0', 'The boss decides the win, later.'],
             ['Title', 'Star Rush', 'Shown big over the paused game until the player presses fire or jump.'],
             ['Start Prompt', 'Press Space to launch', 'The line under the title.'],
             ['Keep Best Score', 'on', 'Saved on the player\'s computer, shown next to the score.'],
             ['Health Bar', 'on', 'Give the ship Health Max 3 to see it.'],
             ['Lose Message', 'Ship destroyed', 'Shown at game over; Restart On Game Over restarts the level.'],
         ]) + '<p>Score for destroyed enemies comes from a two-node visual script in the next chapter.</p>'),
        ('graph', 'Score on kill: your first visual script', ol(
            'Open the Drone prefab. Switch to the <strong>Logic</strong> workspace.',
            '<strong>Assets › New Visual Script</strong>, then rename the new graph in Assets to <code>drone_score</code>. It opens in the Graph Editor; press <strong>Use on Selected</strong> in its toolbar to attach it to the Drone.',
            'Right-click the canvas, search <em>On Died</em>, add it. Drag from its output, search <em>Add Score</em>, set the amount to <code>100</code>.',
            'Drag again from Add Score\'s output: <em>Play Sound</em> with an explosion sound, if you have one.',
            'Save. Play: each drone you destroy adds 100 to the HUD score.',
        ) + '<p>The graph is saved as a <code>.vgraph</code> file and generates Luau when saved; the Script Debugger can stop on its nodes like on any script.</p>' +
         ways('(none; scoring kills needs an event)', 'On Died → Add Score 100', 'function Drone:on_event(name) if name == "died" then game.add_score(100) end end')),
        ('fx', 'Explosions and a star field', ol(
            '<strong>Place › Effects › Explosion</strong> makes an explosion effect. Add <strong>Lifetime</strong> <code>2</code> to it, right-click it › <strong>Create Prefab</strong> and delete it from the scene.',
            'In <code>drone_score</code>, after On Died: <em>Instantiate Prefab</em> <code>prefabs/explosion.vprefab</code> at the drone\'s <em>Get Position</em>. The drone is gone a moment later; the explosion stays for two seconds.',
            'Background: <strong>Place › Effects › Dust Motes</strong> or <strong>Snowfall</strong>, recoloured white and stretched tall, behind everything, makes drifting stars. Or tile a star picture on a big sprite and scroll it with Luau\'s <code>entity:set_uv_scroll</code>.',
            'Add a <strong>2D Light</strong> as a child of the Ship for an engine glow.',
        )),
        ('powerup', 'A power-up', ol(
            'A small sprite named <code>Rapid Fire</code>, then <strong>Add Component › Behaviours › Collectible</strong>: Kind <em>Item</em>, Item <code>rapid</code>, Message <code>Rapid fire!</code>.',
            'Prefab it. On the Drone prefab, nothing drops it yet; give the <strong>Wave Spawner</strong> a sibling Spawner of power-ups with Interval <code>15</code>, Max Alive <code>1</code>, and give the power-up a Projectile of <code>0, -1.5, 0</code> so it drifts down.',
            'Check the pickup first with a graph on the Ship: <em>On Collected</em> → <em>Log</em> "power-up". Play and pick one up; the Console shows the line.',
            'Changing the Shooter\'s cooldown for a few seconds is shorter in Luau: the next chapter does it.',
        )),
        ('luau', 'Luau: change a Behaviour from code', '<p>Create <code>scripts/ship.luau</code> in your text editor (the Studio reloads it as soon as you save). On the Ship, <strong>Add Component › Script</strong> and set it to the file.</p>' + code('''
-- Rapid fire for 8 seconds when the ship collects the "rapid" item.
local Ship = {}
Ship.rapid_seconds = 8

function Ship:on_event(name, payload)
    if name == "collected" and payload.item == "rapid" then
        local shooter = self.entity:get("Shooter")
        shooter.cooldown = 0.05
        self.entity:set("Shooter", shooter)
        self.entity:start_timer("rapid_over", self.rapid_seconds, false)
    elseif name == "rapid_over" then
        local shooter = self.entity:get("Shooter")
        shooter.cooldown = 0.15
        self.entity:set("Shooter", shooter)
    end
end

return Ship''') + '<p><code>get</code>/<code>set</code> read and write any component as a table, so every Inspector field is reachable from code. <code>start_timer</code> sends the event back to <code>on_event</code>.</p>'),
        ('boss', 'The boss', '<p>After 90 seconds a boss arrives. Make a big sprite <code>Boss</code> with Health Max <code>60</code> and tag <code>Enemy</code>, and park it far above the screen at <code>0, 30, 0</code>. Make a boss bullet prefab: a small sprite with Projectile (Velocity <code>0, -6, 0</code>, Target Tag <code>Player</code>) and Lifetime <code>3</code>. Then on Game Rules add a Script:</p>' + code('''
-- scripts/director.luau: stops the waves and brings in the boss.
local Director = {}
Director.boss_after = 90

function Director:start()
    self.entity:start_timer("boss", self.boss_after, false)
    self.boss = scene.find("Boss")
end

function Director:on_event(name, payload, sender)
    if name == "boss" then
        for _, s in scene.query("Spawner") do s:remove("Spawner") end
        self.boss.position = vector.create(0, 9, 0)
        self.t = 0
        self.entity:start_timer("boss_fire", 0.8, true)
    elseif name == "boss_fire" then
        -- A fan of three bullets from the boss.
        for i = -1, 1 do
            scene.instantiate("prefabs/boss_bullet.vprefab",
                { position = self.boss.position + vector.create(i * 1.2, -1, 0) })
        end
    elseif name == "died" and sender == self.boss then
        game.add_score(5000)
        game.win()
    end
end

function Director:update(dt)
    if not self.t or not self.boss then return end
    self.t += dt
    -- Sweep left and right while slowly coming down to y = 5.
    local y = math.max(5, 9 - self.t)
    self.boss.position = vector.create(math.sin(self.t * 0.8) * 6, y, 0)
end

return Director''') + note('', 'Events from other objects', '<p>Behaviour events like <code>died</code> are broadcast to every script, with the object that died as <code>sender</code>, so a single director script can follow the whole game.</p>')),
        ('audio', 'Music and sound', ol(
            'Drop your music file into Assets. <strong>Place › World › Sound</strong>, set its clip, tick Loop and Play On Start, and set its Bus to <code>music</code>.',
            'Give the Shooter a fire sound and the Collectible a pickup sound (both have sound fields).',
            'Open the <strong>Audio</strong> workspace. Lower <strong>Music</strong> to about −8 dB. Turn on <strong>Ducking</strong> of Music by SFX with a small depth so explosions punch through.',
            'Press <strong>Copy as Luau</strong> and paste into <code>director.luau</code>\'s <code>start</code> if you want the mix set from code.',
        )),
        ('polish', 'Polish and ship', ol(
            '<strong>Art</strong> workspace › Environment › Lens Effects: a little bloom makes bullets glow.',
            'Open the <strong>Debug</strong> workspace while playing: the Profiler shows frame time; Systems shows how many objects each system runs.',
            'Run <code>victus check StarRush</code> often: it finds missing prefabs and broken references. The status bar\'s Problems count shows the same in the Studio.',
            '<strong>File › Export Game...</strong> writes a folder anyone can run. See <a href="ship-your-game.html">Ship your game</a>.',
        )),
    ], prev=p, nxt=n)

    # ------------------------------------------------------------ top-down 2D
    p, n = neighbours(2)
    tutorial(COURSES[2][0], 'Course: Echo Dungeon, a top-down 2D adventure',
             'A long VICTUS course: build a top-down 2D adventure with tile maps, 2D lights, keys and doors, switches, dialogue, enemies that chase, checkpoints, save games and a boss room.',
             'A Zelda-like dungeon seen from above: paint rooms with tiles, light them with torches, lock doors behind keys, talk to a ghost, outrun bats and save your progress.',
             ['About 3 hours', 'Top-down 2D', 'No code, then visual script and Luau', '13 chapters'], [
        ('plan', 'What you will build', table(['Part of the game', 'Engine feature'], [
            ['Rooms and walls', 'Tile Palette, tile sets, tile colliders'],
            ['Hero moving in 8 directions', 'Top-Down Movement, Character Controller 2D (Top Down), sprite animation'],
            ['Dark rooms, torches', 'Environment Night look, 2D Light, Flickering Light'],
            ['Keys, locked doors, switches', 'Key, Door, Switch roles; Trigger (Required Item)'],
            ['A ghost who talks', 'Talker role, Conversation, dialogue files'],
            ['Bats and skeletons', 'Chase, Patrol, Hazard, Health'],
            ['Checkpoints and saving', 'Checkpoint, quick save / quick load, Luau <code>save</code>'],
            ['Boss room', 'Trigger (Start), Spawner, visual script'],
        ])),
        ('project', 'Start the project', ol(
            'New Project › <strong>2D</strong> › <strong>2D Platformer</strong> (the Luau one) or <strong>No-Code Platformer</strong>, named <code>EchoDungeon</code>. Either brings input actions and Game Rules.',
            'Getting Started › <strong>2D platformer</strong> for an empty 2D scene, then <strong>File › Save Scene As...</strong> <code>scenes/dungeon.vscene</code>.',
            'Set the 2D gravity to zero for a top-down game: <strong>Edit › Project Settings...</strong> › Physics, or leave it and rely on Top Down controllers (they ignore gravity).',
        )),
        ('tiles', 'Paint the rooms', ol(
            'Drop a tile sheet (a picture of 16×16 or 32×32 tiles) into Assets. Right-click it › <strong>Create Tile Set...</strong>, set the tile size.',
            '<strong>Place › 2D › Tile Palette</strong> opens the palette and adds a tile map. Pick the tile set.',
            'Paint the floor on one layer, then walls on a second layer. In the tile set, set the wall tiles\' Collision to <em>solid</em> (or <em>one_way</em> for ledges): the tile map builds the colliders.',
            'Make four rooms joined by corridors. Leave a one-tile gap where each door will go.',
        ) + note('tip', 'Painting from code', '<p><code>entity:set_tile(x, y, id)</code>, <code>fill_tiles</code>, <code>world_to_tile</code> and <code>tile_to_world</code> let a script generate or change rooms, for crumbling floors or random dungeons.</p>')),
        ('hero', 'The hero', ol(
            '<strong>Place › Gameplay › Player</strong>, name it <code>Hero</code>. Remove Platformer Movement and add <strong>Top-Down Movement</strong> (Speed <code>4</code>, Face Movement on). Tick <strong>Top Down</strong> on its Character Controller 2D.',
            'Keep <strong>Camera Follow</strong>, Offset <code>0, 0, 10</code>, Smoothing a bit higher for a soft camera.',
            'Sprite animation: right-click a walk sheet › <strong>Create Sprite Sheet...</strong>, name clips <code>idle</code> and <code>walk</code> and add a <strong>Sprite Animator</strong>. A graph <em>On Update</em> → <em>Branch</em> on the <em>Length</em> of <em>Get Velocity</em> → <em>Play Sprite Clip</em> <code>walk</code> or <code>idle</code> switches them (Luau: <code>entity:play_sprite("walk")</code>).',
            'Health Max <code>5</code>, On Death <em>Respawn</em>.',
        )),
        ('light', 'Darkness and torches', ol(
            '<strong>Art</strong> workspace › Environment › <strong>Night</strong>. The dungeon goes dark.',
            '<strong>Place › 2D › 2D Light</strong> as a child of Hero: a radius of 4 tiles around the player.',
            '<strong>Place › Gameplay › Flickering Light</strong> on each wall torch, and <strong>Place › Effects › Torch Flame</strong> on top.',
            'Back on <strong>Build</strong>, Play: the rooms glow only where torches are.',
        )),
        ('keys', 'Keys, doors and switches', ol(
            'A key sprite › <strong>Make it a... › Key</strong>. It becomes a Collectible of kind Item named <code>key</code>.',
            'A door sprite in a corridor gap › <strong>Make it a... › Door</strong>. Its Trigger has Required Item <code>key</code> and action Remove: touching it with the key opens it.',
            'For a second, different door, rename the item on both to <code>red_key</code>.',
            'A floor plate › <strong>Make it a... › Switch</strong>: Press To Use (interact, <kbd>E</kbd>) and action <em>Animate</em> or <em>Show</em> to raise a bridge or reveal a chest.',
        )),
        ('ghost', 'A ghost who talks', ol(
            'A ghost sprite › <strong>Make it a... › Talker</strong>. It gets a Conversation with a Range.',
            'Its Dialogue is a <code>.vdlg</code> file: lines, choices and conditions. Write the ghost\'s lines: who it is, where the red key is, one choice ("Help me" / "Leave me alone").',
            'Play and press <kbd>E</kbd> near it. The dialogue box and choices appear on their own.',
        ) + '<p>Graph nodes <em>On Dialogue Choice</em>, <em>On Conversation Ended</em> and Luau\'s <code>entity:talk</code>, <code>dialogue.get</code>/<code>dialogue.set</code> let choices change the game: the next chapter uses one.</p>'),
        ('enemies', 'Bats and skeletons', ol(
            'A bat sprite › <strong>Make it a... › Enemy</strong>. Remove Patrol, add <strong>Chase</strong>: Detect Radius <code>5</code>, Speed <code>2.5</code>. Untick Stompable on its Hazard (there is no jumping).',
            'A skeleton: keep <strong>Patrol</strong> and set Offset <code>4, 0, 0</code>; the viewport draws its route.',
            'Fight back: give Hero a <strong>Shooter</strong> with no Direction needed (it fires where Top-Down Movement faces), Speed <code>9</code>, Cooldown <code>0.4</code>: a magic bolt.',
            'Prefab both, and add a Spawner of bats in the big room (Max Alive <code>3</code>).',
        )),
        ('choice', 'A choice that matters (visual script)', ol(
            'Select the ghost. <strong>Logic</strong> workspace › <strong>Assets › New Visual Script</strong> (then <strong>Use on Selected</strong>) <code>ghost</code>.',
            '<em>On Dialogue Choice</em> → <em>Branch</em> on the choice index equal to 0 → <em>Heal</em> the Player by 5 and <em>Set Visible</em> a hidden red key to true.',
            'The other branch: <em>Hurt</em> Player 1 and <em>Log</em> "The ghost is offended".',
            'Save and Play. Help the ghost and the red key appears.',
        )),
        ('save', 'Checkpoints and saving', ol(
            '<strong>Place › Gameplay › Checkpoint</strong> at each room entrance: dying respawns you at the last one touched.',
            'Quick save and load are already bound: <kbd>F5</kbd> and <kbd>F9</kbd> (or the shoulder buttons). They store every object\'s state, including scripts that define <code>save_state</code>.',
            'A real save slot in Luau:',
        ) + code('''
-- scripts/hero_save.luau: remembers keys and the furthest room between sessions.
local Save = {}

function Save:start()
    local data = save.read("slot1")
    if data and data.room then
        local spawn = scene.find(data.room)
        if spawn then self.entity.position = spawn.position end
    end
end

function Save:on_event(name, payload, sender)
    if name == "checkpoint" then
        save.write("slot1", { room = sender.name, keys = self.entity:items() })
    end
end

return Save''')),
        ('boss', 'The boss room', ol(
            'A large room behind the red door. At its entrance, an invisible sprite with a <strong>Trigger</strong>: action <em>Start</em>, target the boss.',
            'The boss: Health <code>20</code>, Chase Speed <code>1.5</code>, an automatic Shooter aimed at the Player, and a Spawner of bats as a child.',
            'Visual script on the boss: <em>On Damaged</em> → <em>Branch</em> (its <em>Health</em> below 10) → <em>Do Once</em> → <em>Set Color</em> red and <em>Emit Particles</em>: an angry second phase.',
            '<em>On Died</em> → <em>Win Game</em>.',
        )),
        ('hud', 'HUD and menu', ol(
            'Game Rules already draws score, lives and the health bar. Set Title <code>Echo Dungeon</code>.',
            'For your own HUD: <strong>UI</strong> workspace › UI Editor › <strong>New Canvas</strong>, add a Text <code>Keys: 0</code> and, in a graph on Hero, <em>On Collected</em> → <em>Set Text</em> on it.',
            'A pause menu: Game Rules\' Allow Pause shows "Paused" on <kbd>Esc</kbd>; for buttons, add a Canvas with <strong>Button</strong>s and use <em>On UI Click</em>.',
        )),
        ('ship', 'Test and ship', ul(
            'Play through every room. The Problems count in the status bar must be zero.',
            '<code>victus check EchoDungeon</code>, then <strong>File › Export Game...</strong>.',
            'Want gamepad players? Every action already has pad bindings; check them in <strong>Edit › Input Actions...</strong>.',
        )),
    ], prev=p, nxt=n)

    # ------------------------------------------------------------ hybrid
    p, n = neighbours(3)
    tutorial(COURSES[3][0], 'Course: Lantern Valley, a hybrid 2.5D world',
             'A long VICTUS course: flat sprite characters exploring a lit 3D world with sculpted terrain, water, trees, weather, baked lighting, day and night and a cutscene.',
             'The HD-2D look, taken all the way: a pixel-art hero walks across a sculpted 3D valley with a lake, a forest and a village, under a sky that changes from day to rain to night.',
             ['About 3 hours', 'Hybrid 2D + 3D', 'No code, then visual script and Luau', '12 chapters'], [
        ('plan', 'What you will build', table(['Part of the game', 'Engine feature'], [
            ['Sprite hero and villagers casting shadows', 'Sprite (In 3D scenes: Facing, Cast Shadows, Alpha Cutoff)'],
            ['Valley, hills, paths', 'Terrain, Terrain Tools (sculpt and paint)'],
            ['Lake', 'Water (waves, floating)'],
            ['Forest', 'Tree, foliage scatter'],
            ['Weather and time of day', 'Environment looks, Rain Shower and Snowfall effects, Luau'],
            ['Good light', 'Bake Lighting, Reflection Probe, Light Probe Volume, Post-Process Volume'],
            ['Lanterns to collect', 'Collectible, Game Rules (Score To Win)'],
            ['Opening cutscene', 'Sequencer'],
        ])),
        ('project', 'Start the project', ol(
            'New Project › <strong>Hybrid</strong> › <strong>Hybrid 2.5D</strong>, named <code>LanternValley</code>. Play it once to see the template\'s Paper Path.',
            '<strong>File › New Scene</strong>, save as <code>scenes/valley.vscene</code>, Set As Startup Scene.',
            '<strong>Art</strong> workspace › Environment: if the panel says so, press <strong>Add Environment</strong>, then pick <strong>Golden Hour</strong>.',
        )),
        ('terrain', 'Sculpt the valley', ol(
            'Switch to the <strong>World</strong> workspace. <strong>Place › World › Terrain</strong>.',
            'In <strong>Terrain Tools</strong>, raise hills around the edge, flatten a village plateau and smooth a riverbed. Hold the brush key and drag; the brush size and strength are on the panel.',
            'Paint layers: grass everywhere, dirt for paths, rock on the steep slopes.',
        ) + note('', 'Scripts can dig too', '<p><code>terrain.height(x, z)</code> and <code>terrain.brush(x, z, {mode, radius, strength})</code> sample or change a run-time copy of the terrain: footprints, craters, farming.</p>')),
        ('water', 'A lake', ol(
            '<strong>Place › World › Water</strong>, move it to the riverbed height and size it to the lake.',
            'Wave Height small for a lake, Shallow and Deep colours, Clarity. Physics bodies float on it, and scripts get <code>water_entered</code> events.',
            'Drop a crate (a cube with a dynamic Rigid Body) into it in Play to see floating.',
        )),
        ('forest', 'A forest and a village', ol(
            '<strong>Place › World › Tree</strong> for one tree. Scatter many with Terrain Tools\' foliage brush, which keeps them on the ground.',
            'Village houses: models from <strong>Assets › Asset Store...</strong> (licences go to <code>CREDITS.md</code>) or cubes with materials from <strong>Assets › New Material</strong>.',
            'Select each house › <strong>Drop to Floor</strong> from the right-click menu.',
        )),
        ('hero', 'The sprite hero in 3D', ol(
            '<strong>Place › 2D › Sprite</strong>, drag the hero picture onto Texture. In <strong>In 3D scenes</strong>: Facing <em>Upright</em>, Cast Shadows on, Alpha Cutoff <code>0.5</code>.',
            '<strong>Make it a... › Player</strong>. In a 3D scene it gets a 3D Character Controller, Platformer Movement and Camera Follow.',
            'Swap Platformer Movement for <strong>Top-Down Movement</strong> with <strong>Camera Relative</strong> on: free walking across the valley, like an HD-2D RPG.',
            'Camera Follow Offset <code>0, 6, 9</code>: high and behind, looking down.',
        )),
        ('people', 'Villagers and lanterns', ol(
            'Villager sprites › <strong>Make it a... › Talker</strong>, each with a short dialogue about where lanterns are.',
            'Ten lantern sprites with Facing <em>Full</em>, <strong>Make it a... › Coin</strong>, a <strong>Point Light</strong> child each (warm colour, small range).',
            'Game Rules: Score To Win <code>10</code>, Title <code>Lantern Valley</code>, Win Message <code>The valley is lit</code>.',
        )),
        ('lighting', 'Light it properly', ol(
            'Place a <strong>Reflection Probe</strong> over the lake and a <strong>Light Probe Volume</strong> over the village: moving sprites and objects pick up light from them.',
            'Mark houses, rocks and terrain static, then <strong>Environment › Bake Lighting</strong>. Baked shadows and bounce light cost nothing at run time.',
            'A <strong>Post-Process Volume</strong> over the forest with a greener grade and more fog: walking in changes the mood smoothly.',
            'Quality: try <strong>High</strong> and <strong>Low</strong> in Environment to see what a slower computer gets.',
        )),
        ('weather', 'Weather and day to night (Luau)', '<p>On Game Rules add a Script <code>scripts/sky.luau</code>. It turns the Sun over time and starts the rain for part of each day:</p>' + code('''
local Sky = {}
Sky.day_length = 240  -- seconds for a full day

function Sky:start()
    self.sun = scene.find("Sun")
    self.rain = scene.find("Rain Shower")   -- Place > Effects > Rain Shower, left off
    self.t = 0
end

function Sky:update(dt)
    self.t += dt
    local day = (self.t % self.day_length) / self.day_length   -- 0..1
    -- Pitch the sun through the day (flip the sign if your sun rises below the ground).
    self.sun.rotation = vector.create(-math.sin(day * math.pi * 2) * 60, 30, 0)
    if self.rain then self.rain:set_emitting(day > 0.35 and day < 0.5) end
end

return Sky''') + note('', 'Changing the look too', '<p>For night, switch the Environment look in the editor and compare: every look is a set of Environment fields you can also read and write from Luau with <code>get("Environment")</code> and <code>set</code>.</p>')),
        ('cutscene', 'An opening cutscene', ol(
            '<strong>Animate</strong> workspace › <strong>Sequencer</strong>. New sequence <code>intro</code>.',
            'Add a camera track: three keys flying over the lake, the village and down to the hero.',
            'Add an event track at the end that sends <code>intro_done</code>.',
            'A graph on the hero: <em>On Start</em> → <em>Play Sequence</em> <code>sequences/intro.vseq</code> (Luau: <code>self.entity:play_sequence("sequences/intro.vseq")</code>). <em>On Sequence Event</em> reacts to its event track.',
        )),
        ('sound', 'Sound of the valley', ol(
            '<strong>Place › World › Sound</strong> by the lake with a water loop, 3D, small range. Another with birds in the forest, bus <code>ambient</code>.',
            '<strong>Place › World › Reverb Zone</strong> inside the big house.',
            '<strong>Audio</strong> workspace: Ambient slightly under Music; duck Music under Voice for dialogue.',
        )),
        ('ship', 'Performance and shipping', ul(
            '<strong>Debug</strong> workspace while playing: the Profiler shows where time goes. Thousands of trees? Foliage is instanced; check the draw count.',
            'If the valley gets huge, the <strong>World</strong> panel\'s <strong>Create World</strong> turns it into streamed cells, with a Streaming Source on the hero.',
            '<strong>File › Export Game...</strong>.',
        )),
    ], prev=p, nxt=n)

    # ------------------------------------------------------------ FPS
    p, n = neighbours(4)
    tutorial(COURSES[4][0], 'Course: Blackout, a first-person game',
             'A long VICTUS course: a first-person game with a flashlight and batteries, scare zones, a monster driven by a behaviour tree with sight and hearing, shooting, volumetric fog, acoustics and a cutscene.',
             'Night, fog, a dead flashlight and something in the woods. You build a first-person survival game that uses the engine\'s AI, acoustics, rendering and physics, then turn it into a shooter with one component.',
             ['About 4 hours', '3D first person', 'No code, visual script, behaviour tree and Luau', '14 chapters'], [
        ('plan', 'What you will build', table(['Part of the game', 'Engine feature'], [
            ['Walking, sprinting, crouching, head bob', 'First-Person Movement'],
            ['Flashlight that runs out', 'Flashlight role, Battery role, <code>flashlight_empty</code> event'],
            ['Jump scares', 'Scare Zone role, Flickering Light'],
            ['A monster that sees and hears', 'Nav Mesh Surface, NavAgent, behaviour tree, perception, <code>ai.report_noise</code>'],
            ['Gun', 'Shooter, Projectile, <code>physics.raycast</code>'],
            ['Breakable boards, physics props', 'Destructible, Rigid Body'],
            ['Fog, moonlight, dread', 'Environment Night and Foggy, Fog Volume, Post-Process Volume'],
            ['Echoes and muffled sound', 'Reverb Zone, audio occlusion, low-pass'],
            ['Escape cutscene', 'Sequencer'],
        ])),
        ('project', 'Start the project', ol(
            'New Project › <strong>3D</strong> › <strong>Horror</strong> (or <strong>First Person</strong>), named <code>Blackout</code>. The Horror template is a finished short game; play it first.',
            '<strong>File › New Scene</strong>, save as <code>scenes/woods.vscene</code>.',
        ) + note('', 'From a terminal', '<p><code>victus new Blackout --template horror</code>. Other first-person starts: <code>firstperson</code> and <code>bodycam</code>.</p>')),
        ('ground', 'Ground and night', ol(
            '<strong>Place › World › Terrain</strong>, sculpt a clearing ringed by hills. Scatter trees thick around the edge.',
            '<strong>Art</strong> workspace › Environment › <strong>Night</strong>, then open <strong>Fog</strong> and raise volumetric density a little.',
            '<strong>Place › Effects › Fog Volume</strong> in the hollows, <strong>Ground Mist</strong> along the paths.',
            'A cabin from cubes or the Asset Store. Inside, a <strong>Post-Process Volume</strong> with stronger vignette and grain.',
        )),
        ('player', 'The player', ol(
            '<strong>Place › Gameplay › First-Person Player</strong>. It has First-Person Movement, a camera at eye height, Health and the mouse captured in Play.',
            'First-Person Movement: Speed <code>3</code>, Sprint Speed <code>5.5</code>, Crouch on, Head Bob on, a Footstep Sound.',
            'Play: <kbd>W</kbd><kbd>A</kbd><kbd>S</kbd><kbd>D</kbd>, mouse to look, <kbd>Shift</kbd> sprint, <kbd>C</kbd> crouch, <kbd>Space</kbd> jump. <kbd>Esc</kbd> frees the mouse.',
        )),
        ('flashlight', 'Flashlight and batteries', ol(
            '<strong>Place › Gameplay › Flashlight</strong> and parent it to the player\'s camera. <kbd>F</kbd> toggles it; it drains.',
            'Scatter a few <strong>Place › Gameplay › Battery</strong> pickups; they refill it.',
            'Graph on the player: <em>On Flashlight Empty</em> → <em>Play Sound</em> a dead-battery click → <em>Report Noise</em> at the player\'s <em>Get Position</em>, loudness <code>1</code>. The monster hears the click (Luau: <code>ai.report_noise(self.entity.world_position, 1)</code>).',
        )),
        ('scares', 'Scares', ol(
            '<strong>Place › Gameplay › Scare Zone</strong> on the cabin porch: entering it plays its sound and effect once.',
            '<strong>Place › Gameplay › Flickering Light</strong> in the cabin.',
            'A switch inside (<strong>Make it a... › Switch</strong>, Press To Use) that turns the cabin lights on: action <em>Show</em> on a light group.',
        )),
        ('nav', 'Ground the monster can walk', ol(
            '<strong>Place › World › Nav Mesh Surface</strong> covering the play area. The navmesh is built from static colliders.',
            '<strong>View › Navigation Mesh</strong> shows it in the viewport. Fix gaps by adding colliders to the ground and houses.',
        )),
        ('monster', 'The monster: a behaviour tree', ol(
            '<strong>Place › Characters › Mannequin M</strong> (or any rigged model), name it <code>Stalker</code>, add <strong>NavAgent</strong>, <strong>Perception</strong> (sight cone and hearing) and Health.',
            '<strong>Logic</strong> workspace › <strong>New Behaviour Tree</strong> <code>stalker</code>. Build: a Selector with three branches:',
            'A Selector whose first branch checks the blackboard\'s sight of the target and moves to it, whose second moves to the last heard noise, and whose last walks between waypoints with a wait. The Behaviour Tree Editor\'s node list and <a href="' + BLOB + 'docs/AI.md">AI</a> name each condition and action.',
            'Set the tree on the Stalker\'s Behaviour Tree component. Play: it wanders, turns toward noise, runs at you on sight.',
            'Hit by it: a <strong>Hazard</strong> with Damage <code>1</code>, Knockback on.',
        ) + '<p>Watch it think in the <strong>Debug</strong> workspace\'s <strong>AI Debugger</strong>: the active branch, blackboard values and what it sees.</p>' +
         note('', 'Custom actions', '<p>A tree <code>action</code> leaf with no built-in action calls <code>self:&lt;action&gt;(dt, first)</code> in the Stalker\'s Luau script, returning <code>"running"</code>, <code>"success"</code> or <code>"failure"</code>.</p>')),
        ('gun', 'Make it a shooter', ol(
            'On the player\'s camera, <strong>Add Component › Behaviours › Shooter</strong>: Action <code>fire</code>, Speed <code>40</code>, Damage <code>2</code>, Target Tag <code>Enemy</code>, Cooldown <code>0.25</code>. Tag the Stalker <code>Enemy</code>.',
            'For hitscan instead, a script on the camera:',
        ) + code('''
-- scripts/hitscan.luau: instant shots along the camera's view.
local Gun = {}
Gun.damage = 2
Gun.range = 60

function Gun:update(dt)
    if not input.action_pressed("fire") then return end
    local origin = self.entity.world_position
    local hit = physics.raycast(origin, self.entity.world_forward, self.range)
    audio.play("audio/shot.wav", { bus = "sfx", position = origin })
    ai.report_noise(origin, 2)                       -- gunshots are loud
    if hit and hit.entity then
        hit.entity:hurt(self.damage, self.entity)
        if hit.entity:has("RigidBody") then hit.entity:add_impulse(self.entity.world_forward * 4) end
    end
end

return Gun''')),
        ('physics', 'Things that break', ol(
            'Board up a cabin window with planks: each a cube with a <strong>Destructible</strong> (Pieces <code>8</code>, Strength low).',
            'Shooting or the monster breaking through shatters them. Debris lifetime keeps the scene clean.',
            'Loose props (buckets, chairs) with dynamic Rigid Bodies get knocked around by the gun\'s impulse.',
        )),
        ('acoustics', 'Sound that tells you where it is', ol(
            '<strong>Place › World › Reverb Zone</strong> inside the cabin: footsteps echo indoors.',
            'Give the Stalker an Audio Source with a breathing loop, 3D. Walls between you muffle it automatically (occlusion).',
            '<strong>Audio</strong> workspace: lower Music, add a low-pass on Music when the Stalker sees you, from a graph or <code>audio.set_lowpass("music", 800)</code>.',
        )),
        ('goal', 'Escape', ol(
            'Five car parts as <strong>Make it a... › Key</strong>-style items, or Coins with Score To Win <code>5</code>.',
            'The car: a <strong>Goal</strong> with Require All Collectibles.',
            'Sequencer: a short <code>escape</code> sequence of the headlights coming on and the camera pulling back. A graph on the car: <em>On Game Won</em> → <em>Play Sequence</em> <code>sequences/escape.vseq</code>.',
        )),
        ('perf', 'Make it run well', ul(
            'Fog and shadows cost the most. In Environment, <strong>Quality</strong> Medium is a good default; Expert level shows each pass\'s cost in the Profiler.',
            'Bake the cabin\'s lighting (static objects) and keep the flashlight as the only moving shadow.',
            '<code>graphics.set_quality</code> and <code>graphics.set_render_scale</code> let a settings menu change quality in the game.',
        )),
        ('ship', 'Ship it', ul(
            'Test with a gamepad: look is on the right stick, flashlight on the top face button.',
            '<code>victus check Blackout</code>, then <strong>File › Export Game...</strong>.',
        )),
    ], prev=p, nxt=n)

    # ------------------------------------------------------------ third person
    p, n = neighbours(5)
    tutorial(COURSES[5][0], 'Course: Neon District, a third-person city',
             'A long VICTUS course: a third-person game with your own human from the Character Creator, an animation state machine, IK, a drivable car, city traffic, ragdolls, a streamed city, multiplayer and save games.',
             'The biggest course: create a human with sliders, animate them through a city at night, steal a car, weave through traffic and get knocked into a ragdoll. Then stream the city and add a second player.',
             ['About 5 hours', '3D third person', 'Every way of working', '15 chapters'], [
        ('plan', 'What you will build', table(['Part of the game', 'Engine feature'], [
            ['Your own character', 'Character Creator (.mhm), MIMIC rig'],
            ['Walk, run, jump, interact', 'Animation controller (state machine, blend space), Camera Follow'],
            ['Feet on stairs, looking at things', 'IK and Foot Placement, gaze'],
            ['A city', 'Place › World › City, materials, decals'],
            ['Cars and traffic lights', 'Make Vehicle, Traffic Network, Traffic Obstacle'],
            ['Getting hit', 'Ragdoll, get up'],
            ['Missions', 'Triggers, dialogue, events, Luau'],
            ['Huge map', 'World: Create World, Streaming Source'],
            ['A friend', 'Multiplayer template ideas, <code>net.*</code>'],
        ])),
        ('project', 'Start the project', ol(
            'New Project › <strong>3D</strong> › <strong>3D Platformer</strong> (Luau) named <code>NeonDistrict</code>. It already has a scripted third-person character with an animation controller.',
            '<strong>File › New Scene</strong>, <code>scenes/district.vscene</code>. Pick <strong>Creator</strong> or <strong>Expert</strong>.',
        )),
        ('human', 'Create your human', ol(
            '<strong>Characters</strong> workspace. In the Character Creator, start from <strong>Hero</strong>, then set Age, Muscle, Weight, Height and Ancestry.',
            'Use the detail sliders for face and body. <strong>Randomize</strong> for extras later.',
            'Name it <code>Kai</code> and press <strong>Save &amp; Place</strong>. You get <code>assets/characters/kai.mhm</code>, imported as a rigged character, in the scene.',
            'Make three random pedestrians the same way.',
        )),
        ('move', 'Make Kai playable', ol(
            'Select Kai › <strong>Make it a... › Player</strong>: Platformer Movement, Camera Follow and a Character Controller.',
            'Swap to <strong>Top-Down Movement</strong> with Camera Relative and Face Movement on: free third-person walking.',
            'Camera Follow: Offset <code>0, 2.2, 5</code>, Smoothing a little higher.',
            'Play. Kai slides without animating; the next chapter fixes that.',
        )),
        ('anim', 'Animation state machine', ol(
            '<strong>Animate</strong> workspace. Give Kai an Animator with <code>assets/anim/characters/victus_locomotion.vanim</code> (the starter controller): Idle/Walk/Run blend from <code>speed</code>, Jump, Fall, Land and Interact.',
            'Movement behaviours set <code>speed</code> and <code>grounded</code> for you. In the Animation panel, watch the state change live while playing.',
            'Retarget: the starter clips play on any humanoid rig, including Creator characters.',
            '<strong>IK and Foot Placement</strong> (Animation panel menu): feet land on stairs and slopes.',
        )),
        ('city', 'Build the city', ol(
            '<strong>World</strong> workspace › <strong>Place › World › City</strong>: blocks of buildings and streets.',
            '<strong>Art</strong> workspace › Environment › <strong>Rain</strong> then <strong>Night</strong>: wet streets reflect the lights.',
            'Neon: emissive materials on signs (<strong>Assets › New Material</strong>, emission colour), and <strong>Place › Effects › Decal</strong> for graffiti and puddles.',
            'A <strong>Reflection Probe</strong> per street; Bake Lighting for the static buildings.',
        )),
        ('car', 'A car you can drive', ol(
            'Import a car model whose wheels are named <code>Wheel FL</code>, <code>Wheel FR</code>, <code>Wheel RL</code>, <code>Wheel RR</code>, or use a box with a dynamic Rigid Body.',
            'In the Inspector\'s <strong>Drivable vehicle</strong> card press <strong>Make Vehicle</strong>.',
            'Tick <strong>Drive with keyboard and gamepad</strong> to test: <kbd>W</kbd>/<kbd>S</kbd>, <kbd>A</kbd>/<kbd>D</kbd>, <kbd>Space</kbd> handbrake.',
        )),
        ('enter', 'Get in and out (Luau)', '<p>Untick the keyboard option again: a script decides who drives. On Kai:</p>' + code('''
-- scripts/kai.luau: press E near a car to drive it, E again to get out.
local Kai = {}

function Kai:start()
    self.car = scene.find("Car")
    self.cam = scene.find("Main Camera")
end

function Kai:update(dt)
    if not input.action_pressed("interact") then
        if self.driving then
            local move = input.vector("move_x", "move_y")
            self.car:set_vehicle_input(move.y, -move.x, 0, input.action("jump") and 1 or 0)
        end
        return
    end
    if self.driving then
        self.driving = false
        self.entity.position = self.car.position + self.car.world_right * 2
        self.entity:set_visible(true)
        self:follow(self.entity)
    elseif vector.magnitude(self.car.position - self.entity.position) < 3 then
        self.driving = true
        self.entity:set_visible(false)
        self:follow(self.car)
    end
end

function Kai:follow(target)
    local follow = self.cam:get("CameraFollow")
    follow.target = target.name
    self.cam:set("CameraFollow", follow)
end

return Kai''') + note('', 'Where Camera Follow lives', '<p>Make it a... › Player puts Camera Follow on the camera. If yours is on another object, change <code>scene.find("Main Camera")</code>.</p>')),
        ('traffic', 'Traffic', ol(
            '<strong>Place › World › Traffic Network</strong>. Its first child is the car template: drag a car model under it.',
            'Columns, Rows and Block to match the City, Vehicles <code>30</code>. In Play, cars follow lanes, stop at red lights and overtake.',
            'Add <strong>Traffic Obstacle</strong> to the player\'s car and to Kai: traffic brakes for them.',
            'A taxi: tick Drive To Destination on one car\'s TrafficAgent, or <code>car:set("TrafficAgent", {route = true, destination = {150, 0, 140}})</code>; it sends <code>traffic_arrived</code>.',
        )),
        ('ragdoll', 'Ragdolls', ol(
            '<strong>Place › Characters › Ragdoll Lab</strong> shows a ready ragdoll to play with. For Kai, press <strong>Make Ragdoll</strong> in the Inspector\'s Ragdoll card: it sets up the humanoid bones with limits.',
            'Hit by a car: in Luau, <code>on_collision_enter(other, info)</code> with a fast <code>info.speed</code> → <code>self.entity:set_ragdoll("passive")</code>.',
            'Two seconds later: <code>local g = self.entity:ragdoll_get_up(0.4)</code>, then play the get-up clip for <code>g.face_up</code>.',
        )),
        ('people', 'Pedestrians and a mission', ol(
            'Pedestrians: the random humans with <strong>NavAgent</strong> and a simple behaviour tree that wanders between random nav points (<code>nav.random_point</code>).',
            'A mission giver: <strong>Make it a... › Talker</strong> with a dialogue. Its choice sets a destination marker (<strong>Place › Effects › Portal</strong>) and starts a timer.',
            'At the marker, a <strong>Trigger</strong> action <em>Win</em>, or use Game Rules Time Limit for a race against the clock.',
            'Expressions: <code>entity:set_emotion</code>, <code>entity:set_gaze</code> and <code>entity:speak</code> (lip sync) bring the talker to life.',
        )),
        ('stream', 'Stream the city', ol(
            'Save, stop Play, <strong>World</strong> workspace › World panel › <strong>Create World</strong>. Confirm: the city is split into cells.',
            'Add a <strong>Streaming Source</strong> to Kai (and the car). In Play only nearby cells load.',
            '<strong>Preview</strong> in the World panel shows which cells would load from the camera.',
        )),
        ('save', 'Save the game', code('''
-- Save where Kai is and the mission state; F5/F9 quick save works too.
function Kai:save_state()
    return { driving = self.driving, mission = self.mission }
end

function Kai:load_state(state)
    self.driving = state.driving
    self.mission = state.mission
end''') + '<p>Quick save (<kbd>F5</kbd>) stores every object and calls <code>save_state</code>; <code>save.write</code>/<code>save.read</code> make named slots for a menu.</p>'),
        ('multi', 'A second player', ul(
            'Open the <strong>Multiplayer</strong> template once to see a networked arena: <strong>Play as Host</strong> in the toolbar runs a listen server.',
            'Mark Kai and the car for replication (Expert level shows the Network component\'s fields); <code>entity:has_authority()</code> and <code>entity:is_local()</code> decide who reads input.',
            'The <strong>Network</strong> panel in the Debug workspace shows bandwidth and latency.',
        )),
        ('ship', 'Ship the district', ul(
            'Profile at night in the rain with 30 cars: the Profiler and Systems panels show physics, traffic and render costs.',
            '<code>victus check NeonDistrict</code> and <strong>File › Export Game...</strong>. Streamed cells are packed with the game.',
            f'Read <a href="{BLOB}docs/CHARACTERS.md">Characters</a>, <a href="{BLOB}docs/ANIMATION.md">Animation</a> and <a href="{BLOB}docs/AI.md">AI</a> for every field used here.',
        )),
    ], prev=p, nxt=n)
