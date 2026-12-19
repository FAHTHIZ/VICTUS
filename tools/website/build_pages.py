#!/usr/bin/env python3
"""Writes the HTML pages of website/ (python3 tools/website/build_pages.py).

Edit the lessons here, run it, and commit both this file and the pages it writes. Screenshots
live in website/assets/img and come from the Studio itself (victus_editor --screenshot).
"""
import pathlib, html, sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import courses  # noqa: E402  (the long courses, ADR-0456)

ROOT = pathlib.Path(__file__).resolve().parents[2] / "website"
REPO = 'https://github.com/FAHTHIZ/VICTUS'
BLOB = REPO + '/blob/main/'

PAGES = [  # (path, nav label)
    ('learn/install.html', 'Install'),
    ('learn/studio-tour.html', 'Studio tour'),
    ('learn/first-2d-game.html', '2D game'),
    ('learn/first-3d-game.html', '3D game'),
    ('learn/hybrid-game.html', 'Hybrid game'),
    ('learn/ship-your-game.html', 'Ship it'),
] + [(p, label) for p, label, _, _ in courses.COURSES]


def head(title, desc, base, current):
    nav = []
    for path, label in [('learn/install.html', 'Install'), ('learn/first-2d-game.html', '2D'), ('learn/first-3d-game.html', '3D'),
                        ('learn/hybrid-game.html', 'Hybrid'), ('learn/ship-your-game.html', 'Ship'), ('docs/index.html', 'Docs')]:
        cur = ' aria-current="page"' if path == current else ''
        nav.append(f'<a href="{base}{path}"{cur}>{label}</a>')
    nav.append(f'<a class="gh" href="{REPO}">GitHub</a>')
    return f'''<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{html.escape(title)}</title>
<meta name="description" content="{html.escape(desc)}">
<meta name="theme-color" content="#05070d">
<meta property="og:title" content="{html.escape(title)}">
<meta property="og:description" content="{html.escape(desc)}">
<meta property="og:image" content="{base}assets/img/og.jpg">
<link rel="icon" href="{base}assets/img/favicon.svg" type="image/svg+xml">
<link rel="preconnect" href="https://api.fontshare.com" crossorigin>
<link rel="preconnect" href="https://fonts.googleapis.com">
<link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>
<link href="https://api.fontshare.com/v2/css?f[]=cabinet-grotesk@700,800,900&f[]=satoshi@400,500,700&display=swap" rel="stylesheet">
<link href="https://fonts.googleapis.com/css2?family=JetBrains+Mono:wght@400;600&display=swap" rel="stylesheet">
<link rel="stylesheet" href="{base}assets/css/site.css">
</head>
<body>
<a class="skip" href="#main">Skip to content</a>
<header class="site-header">
  <div class="wrap">
    <a class="brand" href="{base}index.html"><img src="{base}assets/img/victus-mark.svg" alt="" width="34" height="34">VICTUS <small>Learn</small></a>
    <button class="menu-btn" type="button" aria-expanded="false" aria-controls="nav">Menu</button>
    <nav class="nav" id="nav" aria-label="Main">{''.join(nav)}</nav>
  </div>
</header>
<main id="main">
'''


def foot(base):
    return f'''</main>
<footer class="site-footer">
  <div class="wrap">
    <span>VICTUS is open source under the Apache-2.0 licence. Every screenshot and video on this site is a real capture from VICTUS Studio and its games; Vix's portraits are artwork.</span>
    <nav aria-label="Footer">
      <a href="{base}learn/install.html">Install</a>
      <a href="{base}docs/index.html">Documentation</a>
      <a href="{REPO}">Source code</a>
      <a href="{REPO}/issues">Report a problem</a>
    </nav>
  </div>
</footer>
<script src="{base}assets/js/site.js" defer></script>
</body>
</html>
'''


def shot(base, name, alt, caption=None, small=True, bar=True, cls=''):
    src = f'{base}assets/img/{name}-800.webp' if small else f'{base}assets/img/{name}.webp'
    full = f'{base}assets/img/{name}.webp'
    srcset = f' srcset="{base}assets/img/{name}-800.webp 800w, {full} 1600w" sizes="(max-width: 820px) 100vw, 760px"' if small else ''
    w, h = (1600, 900) if small else (None, None)
    dims = f' width="{w}" height="{h}"' if w else ''
    b = '<div class="bar"><span></span><span></span><span></span></div>' if bar else ''
    cap = f'<figcaption>{caption}</figcaption>' if caption else ''
    return f'<figure class="{cls}"><div class="frame">{b}<img class="zoom" src="{src}"{srcset}{dims} alt="{html.escape(alt)}" loading="lazy" decoding="async" data-full="{full}"></div>{cap}</figure>'


def video(base, name, title, caption=None):
    """A narrated lesson video (ADR-0398): MP4 with English captions and a poster frame, made by
    tools/website/build_video.py from tools/website/demos/<name>.json."""
    v = f'{base}assets/video/{name}'
    cap = f'<figcaption>{caption}</figcaption>' if caption else ''
    return (f'<figure class="video"><div class="frame"><video controls preload="metadata" playsinline width="1280" height="720" '
            f'poster="{v}.jpg" aria-label="{html.escape(title)}"><source src="{v}.mp4" type="video/mp4">'
            f'<track kind="captions" src="{v}.vtt" srclang="en" label="English" default>'
            f'<a href="{v}.mp4">Download the video</a></video></div>{cap}</figure>')


def crop(base, name, alt, caption=None, w=None, h=None):
    dims = f' width="{w}" height="{h}"' if w else ''
    cap = f'<figcaption>{caption}</figcaption>' if caption else ''
    return f'<figure><div class="frame"><img class="zoom" src="{base}assets/img/{name}.webp"{dims} alt="{html.escape(alt)}" loading="lazy" decoding="async"></div>{cap}</figure>'


def code(text):
    lines = []
    for l in text.strip('\n').split('\n'):
        if l.lstrip().startswith('#'):
            lines.append(f'<span class="c">{html.escape(l)}</span>')
        elif '  # ' in l:
            a, b = l.split('  # ', 1)
            lines.append(f'{html.escape(a)}  <span class="c"># {html.escape(b)}</span>')
        else:
            lines.append(html.escape(l))
    return '<div class="code"><pre><code>' + '\n'.join(lines) + '</code></pre></div>'


def note(kind, title, body):
    return f'<div class="note {kind}"><strong>{title}</strong>{body}</div>'


def tutorial(path, title, desc, lede, chips, steps, prev=None, nxt=None):
    base = '../'
    toc = ''.join(f'<li><a href="#{sid}">{html.escape(t)}</a></li>' for sid, t, _ in steps)
    others = ''.join(f'<a href="{base}{p}"{" aria-current=\"page\"" if p == path else ""}>{l}</a>' for p, l in PAGES)
    body = []
    for i, (sid, t, content) in enumerate(steps, 1):
        body.append(f'<section class="step" id="{sid}"><h2><span class="n">{i:02d}</span>{html.escape(t)}</h2>{content}</section>')
    pager = '<nav class="pager" aria-label="Next and previous">'
    if prev:
        pager += f'<a href="{base}{prev[0]}"><span>Previous</span>{prev[1]}</a>'
    if nxt:
        pager += f'<a class="next" href="{base}{nxt[0]}"><span>Next</span>{nxt[1]}</a>'
    pager += '</nav>'
    chips_html = ''.join(f'<span class="chip">{c}</span>' for c in chips)
    page = head(title + ' · VICTUS', desc, base, path) + f'''
<div class="wrap doc">
  <aside class="toc" aria-label="On this page">
    <h4>On this page</h4>
    <ol>{toc}</ol>
    <div class="others"><h4>All lessons</h4>{others}</div>
  </aside>
  <article class="article">
    <header>
      <div class="eyebrow">Learn VICTUS</div>
      <h1>{html.escape(title)}</h1>
      <p>{lede}</p>
      <div class="meta">{chips_html}</div>
    </header>
    {''.join(body)}
    {pager}
  </article>
</div>
''' + foot(base)
    out = ROOT / path
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(page)


B = '../'

# ---------------------------------------------------------------- install
tutorial('learn/install.html', 'Install VICTUS', 'Build VICTUS Studio from source on Windows, macOS or Linux, step by step.',
         'VICTUS is built from its source code with CMake. It takes one download, one command to install the tools, and one build. After that, everything happens in VICTUS Studio.',
         ['About 45 minutes the first time', 'Windows, macOS, Linux', 'No account needed'], [
    ('needs', 'Check what you need', '''
<p>Any recent 64-bit computer works. Rendering needs a graphics driver with Vulkan (Windows, Linux) or Metal (macOS).</p>
<div class="table-scroll"><table>
<tr><th>System</th><th>What to install</th></tr>
<tr><td>Windows 10 or 11</td><td>Visual Studio 2022 (17.8 or newer) with <strong>Desktop development with C++</strong>, Python 3.10 or newer, and Git. CMake comes with Visual Studio.</td></tr>
<tr><td>macOS 14 or newer (Apple Silicon)</td><td>The Xcode command line tools: run <code>xcode-select --install</code>. The setup script below installs the rest with Homebrew.</td></tr>
<tr><td>Linux (Ubuntu 24.04+, Debian, Fedora)</td><td>Nothing yet. The setup script below installs the compiler, CMake, Ninja and the libraries SDL3 needs.</td></tr>
</table></div>
<p>The first build needs about 5.5 GB of free disk space. Later builds only recompile what changed.</p>'''),
    ('get', 'Get the code', '<p>Open a terminal (on Windows, the <strong>Developer PowerShell for VS 2022</strong>) and download VICTUS:</p>' + code('''
git clone https://github.com/FAHTHIZ/VICTUS.git
cd VICTUS''') + note('tip', 'No Git?', f'<p>On the <a href="{REPO}">GitHub page</a>, press <strong>Code › Download ZIP</strong> and unzip it. Then open a terminal in that folder.</p>')),
    ('tools', 'Install the tools', '<p>On Linux and macOS, one script installs everything, then a checker confirms it worked:</p>' + code('''
tools/setup/install_deps.sh        # Linux and macOS
python3 tools/setup/check_env.py   # lists anything still missing''') +
     '<p>On Windows, skip the script: Visual Studio is the toolchain. Run <code>python tools/setup/check_env.py</code> to check it.</p>' +
     note('', 'Good to know', '<p>The engine\'s libraries (SDL3, Jolt, Box2D, Luau, miniaudio and the rest) are downloaded by CMake on the first build from pinned, checksum-verified archives. You do not install them yourself.</p>')),
    ('build', 'Build VICTUS', '<p>This builds the engine, the Studio, the player and the command-line tool:</p>' + code('''
cmake --preset release
cmake --build --preset release''') +
     '<p>The programs end up in <code>build/release/bin</code>. The first build takes a while: roughly 40 minutes on a two-core laptop, much less on a desktop.</p>' +
     note('tip', 'Building for development?', '<p>Use the <code>dev</code> preset instead (<code>cmake --preset dev</code>, then <code>cmake --build --preset dev</code> and <code>ctest --preset dev</code>). It is a debug build that also runs the tests.</p>')),
    ('open', 'Open VICTUS Studio', '<p>Start the Studio:</p>' + code('''
build/release/bin/victus_editor        # Linux and macOS
build\\release\\bin\\victus_editor.exe    # Windows''') +
     '<p>You see the start screen. The <strong>New Project</strong> page shows a picture of every template; the filters above it narrow them to 2D, 3D, Hybrid or No code.</p>' +
     shot(B, 'launcher', 'The VICTUS Studio start screen with seven template cards and a details panel on the right', 'The start screen. Pick a template, name the project, press Create Project.') +
     note('studio', 'Text too small?', '<p>Use <strong>Interface size</strong> at the bottom left of the start screen, or <kbd>Ctrl</kbd>+<kbd>=</kbd> and <kbd>Ctrl</kbd>+<kbd>-</kbd> anywhere in the Studio.</p>')),
    ('trouble', 'If something goes wrong', f'''
<div class="table-scroll"><table>
<tr><th>What you see</th><th>What to do</th></tr>
<tr><td>CMake is not found</td><td>On Windows, use the Developer PowerShell for VS 2022. On Linux and macOS, run <code>tools/setup/install_deps.sh</code> again.</td></tr>
<tr><td>The Studio opens but the viewport stays black</td><td>Update your graphics driver. On Linux, install <code>mesa-vulkan-drivers</code> and check with <code>vulkaninfo --summary</code>.</td></tr>
<tr><td>The download of a library fails</td><td>Check your internet connection and run the same command again. The download resumes.</td></tr>
</table></div>
<p>More answers are in <a href="{BLOB}docs/GETTING_STARTED.md">Getting started</a>. If you are stuck, <a href="{REPO}/issues">open an issue</a> with what you typed and what you saw; the Studio's <strong>Help › Report a Problem</strong> builds a diagnostics file to attach.</p>'''),
], nxt=('learn/studio-tour.html', 'A tour of the Studio'))

# ---------------------------------------------------------------- studio tour
tutorial('learn/studio-tour.html', 'A tour of the Studio', 'The parts of VICTUS Studio and what each one is for.',
         'Five areas, each with one job. Learn where they are once and every lesson after this is just clicking in the right place.',
         ['5 minutes', 'No code'], [
    ('screen', 'The screen at a glance', shot(B, 'studio_2d', 'VICTUS Studio with the Hierarchy on the left, the viewport in the middle, the Inspector on the right and the Assets panel at the bottom', 'The No-Code Platformer, open in the Studio with the Player selected.') + '''
<div class="table-scroll"><table>
<tr><th>Area</th><th>Where</th><th>What it is for</th></tr>
<tr><td><strong>Hierarchy</strong></td><td>Top left</td><td>Every object in the scene. Click one to select it; <strong>+ Add</strong> creates a new one.</td></tr>
<tr><td><strong>Viewport</strong></td><td>Middle</td><td>Your level. Drag the coloured arrows to move the selected object. The strip at the top left switches between move, rotate and scale.</td></tr>
<tr><td><strong>Inspector</strong></td><td>Right</td><td>The settings of the selected object, grouped into components such as Transform, Sprite and Platformer Movement.</td></tr>
<tr><td><strong>Assets</strong></td><td>Bottom</td><td>Pictures, sounds, models and materials in your project. Drag files from your computer onto the window to import them.</td></tr>
<tr><td><strong>Getting Started</strong></td><td>Under the Hierarchy</td><td>A checklist and two lessons that tick themselves off as you work.</td></tr>
</table></div>'''),
    ('toolbar', 'Play, pause, stop', '''<p>The buttons in the middle of the toolbar run your game right inside the viewport: <strong>Play</strong> (green), <strong>Pause</strong>, <strong>Stop</strong> and <strong>Record</strong>. Click the viewport after pressing Play so the game gets your keyboard. Changes you make while playing are thrown away when you press Stop, so you can experiment freely.</p>''' +
     shot(B, 'play_2d', 'The No-Code Platformer running inside the Studio, showing its title screen: Slime Hills, Press Space to start', 'Play mode. The badge in the toolbar turns green and says Playing.')),
    ('inspector', 'Change settings in the Inspector', '<div class="two">' +
     crop(B, 'inspector_2d', 'The Inspector showing the Player\'s Transform, Sprite and Platformer Movement settings', 'Every field has a tooltip. Hover it to see what it does.', 335, 800) +
     '''<div><p>Select an object and its settings appear here. Numbers can be typed or dragged left and right.</p>
<p>Under <strong>Make it a...</strong> at the bottom, one click turns any object into a Player, Enemy, Coin, Hazard, Checkpoint, Goal, Moving Platform, Key, Door, Sign, Switch, Jump Pad or Talker.</p>
<p><strong>Add Component</strong> adds more abilities. The <strong>Behaviours</strong> group is the no-code toolbox: Patrol, Chase, Hazard, Collectible, Spawner and more.</p></div></div>''' +
     shot(B, 'addcomp', 'The Add Component menu open over the Studio, with a search box and component groups', 'Add Component, with search. Behaviours start working as soon as you press Play.')),
    ('help', 'Finding anything', '''<ul class="do">
<li><strong>Search commands</strong> (top right, or <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>P</kbd>) finds and runs any Studio action by name.</li>
<li><strong>Help</strong> (<kbd>F2</kbd>) opens plain-language topics with a search box, plus every keyboard shortcut.</li>
<li><strong>Edit › Undo History</strong> lists every change; click one to go back to it.</li>
<li>The status bar at the bottom says whether the scene is saved and how many problems the project has. Click a count to see them.</li>
</ul>'''),
], prev=('learn/install.html', 'Install VICTUS'), nxt=('learn/first-2d-game.html', 'Your first 2D game'))

# ---------------------------------------------------------------- 2D
tutorial('learn/first-2d-game.html', 'Your first 2D game', 'Make a 2D platformer in VICTUS Studio without writing code: a template, then a game from an empty scene.',
         'Two ways in. First open a finished platformer and change it. Then build one from an empty scene with the Studio\'s lesson, which checks each step for you.',
         ['15 minutes', '2D', 'No code', 'Video'], [
    ('watch', 'Watch it first', video(B, 'first-2d-game', 'Video: building a 2D platformer from an empty scene in VICTUS Studio, narrated',
          'A minute and a half, narrated, with captions: the Studio builds the lesson below step by step, plays it and wins. Recorded straight from VICTUS Studio.')),
    ('create', 'Create the project', '''<ol class="do">
<li>On the start screen, press <strong>New Project</strong> and the <strong>2D</strong> filter.</li>
<li>Pick <strong>No-Code Platformer</strong>.</li>
<li>Type a name, such as <code>MyPlatformer</code>, and press <strong>Create Project</strong>.</li>
</ol>''' + note('', 'From a terminal', '<p><code>victus new MyPlatformer --template nocode</code> makes the same project; <code>victus_editor MyPlatformer</code> opens it.</p>')),
    ('play', 'Press Play', '''<p>The level is already a whole game. Press <strong>Play</strong>, click the viewport, then press <kbd>Space</kbd> to start.</p>
<ul class="do"><li><kbd>A</kbd> <kbd>D</kbd> or the arrow keys run.</li><li><kbd>Space</kbd> jumps; press it again in the air to double jump.</li><li>Land on slimes to stomp them, collect coins, reach the flag.</li></ul>
<p>Press <strong>Stop</strong> when you are done.</p>'''),
    ('feel', 'Change how it feels', '<div class="two">' + crop(B, 'inspector_2d', 'Platformer Movement settings in the Inspector: Speed 7, Jump Speed 12.5, Max Jumps 2', None, 335, 800) +
     '''<div><ol class="do"><li>Click <strong>Player</strong> in the Hierarchy.</li>
<li>In the Inspector, find <strong>Platformer Movement</strong>.</li>
<li>Set <strong>Jump Speed</strong> to <code>16</code> and <strong>Max Jumps</strong> to <code>3</code>.</li>
<li>Press Play. The player now jumps higher and triple jumps.</li></ol>
<p>Try <strong>Speed</strong>, <strong>Acceleration</strong> and <strong>Coyote Time</strong> (how long after leaving a ledge you can still jump) too.</p></div></div>'''),
    ('lesson', 'Build one from nothing', '''<p>Now make your own level. In the <strong>Getting Started</strong> panel, press <strong>2D platformer</strong> (or, from the start screen, open <strong>Learn</strong> and press <strong>Start the 2D lesson</strong>). The Studio saves your scene and opens an empty one with a camera, a sky and a sun.</p>
<p>The lesson has seven steps. Each one ticks itself off as soon as the Studio sees it done, whichever way you did it, and each has a button that does the step for you while you watch.</p>''' +
     shot(B, 'lesson', 'Lesson step 1 done: a green floor in an empty 2D scene, with the lesson panel on the left asking for the player next', 'Step 1 done: the floor. The panel already asks for the player.')),
    ('steps', 'The seven steps', '''<ol class="do">
<li><strong>Add a floor.</strong> <strong>Entity › Sprite</strong> (or <strong>+ Add</strong> in the Hierarchy). Make it wide: set its Sprite <strong>Size</strong> to <code>18</code> by <code>1</code>.</li>
<li><strong>Add the player.</strong> Add another sprite above the floor, then press <strong>Make it a... › Player</strong> in the Inspector. It gets movement, health and a camera that follows it.</li>
<li><strong>Add a coin.</strong> Another sprite, then <strong>Make it a... › Coin</strong>.</li>
<li><strong>Add an enemy.</strong> A sprite on the floor, then <strong>Make it a... › Enemy</strong>. It patrols and turns at ledges; land on it to stomp it.</li>
<li><strong>Add a goal.</strong> A sprite at the far end, then <strong>Make it a... › Goal</strong>. Touching it wins.</li>
<li><strong>Play and reach the goal.</strong> Press Play and get there.</li>
<li><strong>Save.</strong> <kbd>Ctrl</kbd>+<kbd>S</kbd>.</li>
</ol>''' + shot(B, 'lesson2d_5', 'Lesson at step 6: floor, player, coin, enemy and goal placed in a simple 2D level', 'Five steps in: floor, player (blue), coin (yellow), enemy (red) and goal (green).') +
     note('tip', 'Make it yours', '<p>Drag a picture from your computer onto the Studio window, then drag it from Assets onto a sprite\'s <strong>Texture</strong>. Every coloured box becomes art.</p>')),
    ('next', 'Where to go next', f'''<ul class="do">
<li>Add <strong>Moving Platform</strong>, <strong>Jump Pad</strong> or <strong>Hazard</strong> from <strong>Make it a...</strong>.</li>
<li>Select <strong>Game Rules</strong> to set lives, a time limit and a title screen.</li>
<li>When you want code: the <strong>2D platformer</strong> template is the same kind of game written in Luau. See the <a href="{BLOB}docs/SCRIPT_API.md">script reference</a>.</li>
</ul>'''),
], prev=('learn/studio-tour.html', 'A tour of the Studio'), nxt=('learn/first-3d-game.html', 'Your first 3D game'))

# ---------------------------------------------------------------- 3D
tutorial('learn/first-3d-game.html', 'Your first 3D game', 'Make a 3D adventure in VICTUS Studio without writing code: an animated robot, islands, coins, enemies and a goal.',
         'The same ideas as 2D, one dimension up. Open a finished 3D adventure, look around it, then build your own with the 3D lesson.',
         ['20 minutes', '3D', 'No code', 'Video'], [
    ('watch', 'Watch it first', video(B, 'first-3d-game', 'Video: building a 3D game from an empty scene in VICTUS Studio, narrated',
          'Under a minute and a half, narrated, with captions: the Studio builds the 3D lesson below step by step, walks the player to the goal and wins. Recorded straight from VICTUS Studio.')),
    ('create', 'Create the project', '''<ol class="do">
<li>On the start screen, press <strong>New Project</strong> and the <strong>3D</strong> filter.</li>
<li>Pick <strong>No-Code 3D Adventure</strong>, name it and press <strong>Create Project</strong>.</li>
</ol>''' + shot(B, 'studio_3d', 'The No-Code 3D Adventure open in the Studio, showing the animated robot on a grassy island above lava', 'Robot Islands: an animated robot on grassy islands over lava.') +
     note('', 'From a terminal', '<p><code>victus new MyAdventure --template nocode3d</code></p>')),
    ('camera', 'Look around', '''<ul class="do">
<li>Hold the <strong>right mouse button</strong> in the viewport and move the mouse to look around.</li>
<li>While holding it, <kbd>W</kbd> <kbd>A</kbd> <kbd>S</kbd> <kbd>D</kbd> move and <kbd>Q</kbd> <kbd>E</kbd> go down and up. Hold <kbd>Shift</kbd> to go faster.</li>
<li>The middle mouse button pans and the wheel zooms. Press <kbd>F</kbd> to jump to the selected object.</li>
</ul>'''),
    ('play', 'Press Play', '<p>Press Play, click the viewport, press <kbd>Space</kbd> to start. Walk with <kbd>W</kbd> <kbd>A</kbd> <kbd>S</kbd> <kbd>D</kbd> and jump with <kbd>Space</kbd>. Collect the coins, stomp the guard, dodge the turret and reach the gold gate. A gamepad works too.</p>' +
     shot(B, 'play_3d', 'The 3D adventure in play mode, with the title Robot Islands over the level', 'The title screen comes from Game Rules. Give it a different Title to rename the game.')),
    ('change', 'Change it', '''<ol class="do">
<li>Select <strong>Player</strong> and open <strong>Platformer Movement</strong> in the Inspector. Movement behaviours drive the robot's animations, so faster speeds play the run cycle sooner.</li>
<li>Select an island and drag the arrows to move it. Holding <kbd>Ctrl</kbd> while you drag turns snapping on or off.</li>
<li>Select the patrolling guard: the viewport draws its route in blue. Change the <strong>Offset</strong> of its Patrol and watch the line follow.</li>
</ol>'''),
    ('lesson', 'Build one from nothing', '''<p>On the start screen, open <strong>Learn</strong> and press <strong>Start the 3D lesson</strong>, or in a project's <strong>Getting Started</strong> panel press <strong>3D adventure</strong>. You get an empty 3D scene with a camera, a sun and an environment, and the same seven steps as the 2D lesson: floor, player, coin, enemy, goal, play, save. In 3D the objects are cubes from <strong>Entity › Cube</strong>.</p>''' +
     shot(B, 'lesson3d_1', 'The 3D lesson after step 1: a long green floor in an empty 3D scene', 'Step 1: the floor.') +
     shot(B, 'lesson3d_5', 'The 3D lesson after five steps: player, coin, enemy and goal cubes one behind the other along a long floor', 'Five steps in. Press Play, click the viewport and hold W: the goal is straight ahead.')),
    ('look', 'Make it look good', f'''<ul class="do">
<li>Select <strong>Environment</strong> to change the sky, fog and ambient light.</li>
<li>Select a cube and press <strong>New</strong> next to Material for its own colour, metal and roughness.</li>
<li><strong>Window › Asset Store</strong> installs free models and materials with their licences tracked for you.</li>
<li>Read the <a href="{BLOB}docs/USER_GUIDE.md">user guide</a> for lights, terrain, particles and weather.</li>
</ul>'''),
], prev=('learn/first-2d-game.html', 'Your first 2D game'), nxt=('learn/hybrid-game.html', 'A hybrid 2.5D game'))

# ---------------------------------------------------------------- hybrid
tutorial('learn/hybrid-game.html', 'A hybrid 2.5D game', 'Make a hybrid 2.5D game in VICTUS: flat 2D characters on lit 3D islands with real shadows, the HD-2D look.',
         'Hybrid means 2D characters in a 3D world. The sprites are lit by the scene\'s sun and cast real shadows on the ground. It is the look made famous by HD-2D games, and in VICTUS it needs no code.',
         ['15 minutes', 'Hybrid 2D + 3D', 'No code', 'Video'], [
    ('watch', 'Watch it first', video(B, 'hybrid-game', 'Video: a tour of the Hybrid 2.5D template in VICTUS Studio, narrated: sprite settings, then a run to the flag',
          'About a minute, narrated, with captions: what makes the template hybrid, the sprite settings that matter in 3D, and a run from the start to the flag. Recorded straight from VICTUS Studio.')),
    ('create', 'Create the project', '''<ol class="do">
<li>On the start screen, press <strong>New Project</strong> and the <strong>Hybrid</strong> filter.</li>
<li>Pick <strong>Hybrid 2.5D</strong>, name it and press <strong>Create Project</strong>.</li>
</ol>''' + shot(B, 'launcher_hybrid', 'The New Project page filtered to Hybrid, with the Hybrid 2.5D template selected and its details on the right', 'The Hybrid filter. The panel on the right says what the template plays like.') +
     note('', 'From a terminal', '<p><code>victus new MyHybrid --template hybrid</code></p>')),
    ('look', 'What makes it hybrid', shot(B, 'studio_hybrid', 'The Hybrid 2.5D template in the Studio: a flat sprite player standing on a 3D grass island and casting a shadow', 'The player is a picture on a card. The sun lights it and its shadow falls on the 3D grass.') + '''
<p>The scene is a normal 3D scene: islands, trees, water and a sun. The player, slimes and coins are <strong>Sprites</strong>, the same component a 2D game uses. When a sprite sits in a 3D scene, VICTUS draws it as a card standing in the world.</p>'''),
    ('settings', 'The sprite settings', '<div class="two">' + crop(B, 'inspector_hybrid', 'The Player\'s Sprite settings in the Inspector, with the In 3D scenes section', None, 335, 800) + '''<div>
<p>Select <strong>Player</strong> and open <strong>In 3D scenes</strong> under its Sprite:</p>
<ul class="do">
<li><strong>Facing</strong>: <em>Upright</em> turns the card toward the camera around its vertical axis (characters), <em>Full</em> turns it fully (coins, effects), <em>None</em> keeps the object's own rotation (signs, posters).</li>
<li><strong>Cast Shadows</strong>: the card's shadow on the ground.</li>
<li><strong>Alpha Cutoff</strong>: pixels more transparent than this are cut out, so the shadow has the character's shape.</li>
</ul><p>Just above that section, <strong>Unlit</strong> keeps the picture's own colours instead of lighting it with the sun.</p></div></div>'''),
    ('play', 'Press Play', '<p>Press Play, click the viewport, press <kbd>Space</kbd>. Run with <kbd>A</kbd> <kbd>D</kbd>, jump with <kbd>Space</kbd> (twice to double jump), stomp the slimes, collect coins and reach the flag. It plays like the 2D platformer; the camera and the world are 3D.</p>' +
     shot(B, 'play_hybrid', 'The Hybrid 2.5D game in play mode with its title screen, Paper Path', 'Paper Path, the hybrid template\'s game.')),
    ('own', 'Make your own hybrid scene', '''<ol class="do">
<li>Start from any 3D scene, for example the <strong>3D adventure</strong> lesson.</li>
<li>Add a sprite: <strong>Entity › Sprite</strong>, then drag a character picture onto its <strong>Texture</strong>.</li>
<li>Set <strong>Facing</strong> to <em>Upright</em> and keep <strong>Cast Shadows</strong> on.</li>
<li><strong>Make it a... › Player</strong>. It now runs and jumps on your 3D level.</li>
</ol>''' + note('tip', 'Pixel art?', '<p>For crisp pixels, right-click the picture in Assets, choose <strong>Import Settings...</strong> and set <strong>Filter</strong> to <em>nearest</em>.</p>')),
], prev=('learn/first-3d-game.html', 'Your first 3D game'), nxt=('learn/ship-your-game.html', 'Ship your game'))

# ---------------------------------------------------------------- ship
tutorial('learn/ship-your-game.html', 'Ship your game', 'Export a VICTUS game as a standalone folder that runs without VICTUS installed.',
         'One menu item turns your project into a folder you can zip and send to anyone. They start the game; they never see the Studio.',
         ['5 minutes', 'Windows, macOS, Linux'], [
    ('export', 'Export from the Studio', '''<ol class="do">
<li>Save your scene (<kbd>Ctrl</kbd>+<kbd>S</kbd>).</li>
<li>Choose <strong>File › Export Game</strong>, or the export button next to Undo and Redo.</li>
<li>Check the game name and folder. The dialog suggests a folder next to your project, named after it with <em>Export</em> on the end. Folders inside the project are refused.</li>
<li>Press <strong>Export</strong>. The Studio keeps working while it builds.</li>
</ol>''' + crop(B, 'export_dialog', 'The Export Game dialog with Game name, Folder and a line saying no problems were found', 'Export is blocked while the project has errors, with a button that shows them.', 620, 335)),
    ('share', 'Share it', '''<p>When it finishes, the dialog shows how many files were written and where. Share the <strong>whole folder</strong>: zip it and send it. Players run the program inside.</p>
<p>The export runs on the kind of computer you built it on: export on Windows for Windows players, on macOS for Mac players.</p>'''),
    ('cli', 'Export from a terminal', code('''
victus check MyGame                                  # find problems first
victus export MyGame --out MyGame-export
./MyGame-export/MyGame                               # run it''') + f'''
<p>The game's files are packed into <code>game/game.vpak</code> and compressed. To stop anyone swapping in other files, sign the pack: <code>victus pack keygen --out mygame.key</code> once, then export with <code>--sign-key mygame.key</code>. Keep the key private.</p>
<p>Android packaging is described in <a href="{BLOB}docs/ANDROID.md">Android</a>.</p>'''),
    ('credits', 'Credits and licences', f'''<p>Assets installed from the Asset Store are listed in <code>CREDITS.md</code> at the top of your project, and export copies it next to the game. Credits marked <em>attribution required</em> must appear in your game. See <a href="{BLOB}docs/THIRD_PARTY_AND_LICENSES.md">third-party licences</a> for the engine's own.</p>'''),
], prev=('learn/hybrid-game.html', 'A hybrid 2.5D game'), nxt=(courses.COURSES[0][0], courses.COURSES[0][2]))

# ---------------------------------------------------------------- long courses
courses.build(tutorial, code, note, shot, B, BLOB)

# ---------------------------------------------------------------- docs index
docs = [
    ('Start here', [
        ('README.md', 'README', 'What VICTUS is, quickstart and status'),
        ('docs/GETTING_STARTED.md', 'Getting started', 'Build, test, create, run and export'),
        ('docs/USER_GUIDE.md', 'User guide', 'Every Studio feature and behaviour, in plain words'),
        ('docs/KNOWN_LIMITATIONS.md', 'Known limitations', 'What does not work yet, honestly'),
    ]),
    ('Make games', [
        ('docs/SCRIPT_API.md', 'Script API', 'Luau scripting reference'),
        ('docs/ANIMATION.md', 'Animation', 'State machines, blend spaces, IK, retargeting'),
        ('docs/CHARACTERS.md', 'Characters', 'Orion, Nova and the starter rigs'),
        ('docs/PHOTO_MESH.md', 'Photo to mesh', 'Turn a photo into a 3D model without AI'),
        ('docs/SEQUENCER.md', 'Sequencer', 'Cutscenes and timelines'),
        ('docs/AI.md', 'AI', 'Navmeshes, crowds and behaviour trees'),
        ('docs/PLUGINS.md', 'Plugins', 'Native plugins with a versioned C ABI'),
    ]),
    ('Ship', [
        ('docs/PLATFORM_SUPPORT.md', 'Platform support', 'What runs where'),
        ('docs/ANDROID.md', 'Android', 'Packaging for phones'),
        ('docs/DIAGNOSTICS.md', 'Diagnostics', 'Crash reports and problem bundles'),
        ('docs/RELEASE_PROCESS.md', 'Release process', 'How VICTUS itself is released'),
    ]),
    ('How it works', [
        ('docs/ARCHITECTURE.md', 'Architecture', 'Modules and how they fit together'),
        ('docs/PERFORMANCE_STRATEGY.md', 'Performance', 'Budgets and how they are measured'),
        ('docs/TECHNOLOGY_DECISIONS.md', 'Decision records', 'Why each choice was made'),
        ('CHANGELOG.md', 'Changelog', 'What changed, release by release'),
    ]),
]
groups = ''.join('<h2 class="group-title">' + g + '</h2><div class="doc-list">' + ''.join(
    f'<a href="{BLOB}{p}">{t}<span>{d}</span></a>' for p, t, d in items) + '</div>' for g, items in docs)
(ROOT / 'docs').mkdir(exist_ok=True)
(ROOT / 'docs/index.html').write_text(head('Documentation · VICTUS', 'Every VICTUS document, grouped by what you want to do.', '../', 'docs/index.html') + f'''
<div class="wrap" style="padding-block: var(--space-12) var(--space-20)">
  <div class="section-head"><div class="eyebrow">Reference</div><h1>Documentation</h1>
  <p>The step-by-step lessons live on this site. The full reference lives with the code on GitHub, so it always matches the version you build.</p></div>
  {groups}
</div>
''' + foot('../'))
print('ok')

# ---------------------------------------------------------------- home
base = ''
types = [
    ('learn/first-2d-game.html', 'vp_2d', '2D', 'Side-scrolling platformer', 'Run, double jump, stomp slimes and reach the flag. Sprites, 2D lights and Box2D physics.', 'A bright 2D platformer level with hills, clouds, coins and an orange player'),
    ('learn/first-3d-game.html', 'vp_3d', '3D', 'Third-person adventure', 'An animated robot crosses islands over lava. Physically based lighting, shadows and Jolt physics.', 'A 3D robot standing on grassy islands above glowing lava'),
    ('learn/hybrid-game.html', 'vp_hybrid', 'Hybrid 2.5D', '2D characters, 3D world', 'Flat sprite characters on lit 3D islands, casting real shadows. The HD-2D look, without code.', 'A flat sprite character standing in a 3D meadow with trees, casting a shadow on the grass'),
]
cards = ''.join(f'''<a class="type" href="{p}"><img src="assets/img/{img}.webp" width="960" height="540" alt="{html.escape(alt)}" loading="lazy" decoding="async">
<div class="body"><span class="tag">{tag}</span><h3>{h}</h3><p>{d}</p><span class="go">Start the lesson</span></div></a>''' for p, img, tag, h, d, alt in types)
path = ''.join(f'<li><a href="{p}">{t}</a><p>{d}</p></li>' for p, t, d in [
    ('learn/install.html', 'Install VICTUS', 'Get the code and build the Studio.'),
    ('learn/studio-tour.html', 'Tour the Studio', 'Five areas, each with one job.'),
    ('learn/first-2d-game.html', 'Make a 2D game', 'A platformer in seven steps.'),
    ('learn/first-3d-game.html', 'Make a 3D game', 'The same steps, one dimension up.'),
    ('learn/hybrid-game.html', 'Make a hybrid game', '2D characters in a 3D world.'),
    ('learn/ship-your-game.html', 'Ship it', 'One folder your friends can run.'),
] + [(p, t, d) for p, _, t, d in courses.COURSES])
facts = ''.join(f'<div><h3>{h}</h3><p>{d}</p></div>' for h, d in [
    ('Behaviours instead of code', 'Player, Enemy, Coin, Hazard, Moving Platform, Door and more. One click in the Inspector, working the moment you press Play.'),
    ('Lessons that check your work', 'Getting Started ticks each step off when the Studio sees it done, and can do any step for you while you watch.'),
    ('Code when you want it', 'Luau scripts with hot reload and a debugger, node-based visual scripting, or C++ and native plugins.'),
    ('Real rendering', 'Clustered PBR, cascaded shadows, baked lightmaps, volumetric fog and clouds, water, particles, on Vulkan, Metal and D3D12 through SDL_GPU.'),
    ('Physics, AI, animation', 'Jolt and Box2D, navmeshes and behaviour trees, state machines, IK, retargeting and blend shapes.'),
    ('One-click export', 'File › Export Game writes a folder that runs without VICTUS. Compressed and optionally signed packs.'),
])
home = head('VICTUS · Learn to make 2D, 3D and hybrid games', 'Step-by-step lessons for VICTUS Studio, with real screenshots: install, then make a 2D, 3D or hybrid 2.5D game without code, then ship it.', base, 'index.html') + f'''
<section class="hero">
  <div class="wrap">
    <div>
      <div class="eyebrow">Open-source game engine</div>
      <h1>Make a game <em>today</em>. 2D, 3D, or both.</h1>
      <p class="lede">VICTUS Studio walks you from an empty scene to a game your friends can play, one checked step at a time. No code needed to start.</p>
      <div class="actions">
        <a class="btn btn-primary" href="learn/install.html">Start the first lesson</a>
        <a class="btn btn-ghost" href="{REPO}">View the source</a>
      </div>
    </div>
    <div class="hero-shot">
      <div class="frame"><div class="bar"><span></span><span></span><span></span></div><img class="zoom" src="assets/img/studio_hybrid-800.webp" srcset="assets/img/studio_hybrid-800.webp 800w, assets/img/studio_hybrid.webp 1600w" sizes="(max-width: 900px) 100vw, 560px" width="1600" height="900" alt="VICTUS Studio editing a hybrid 2.5D scene: a sprite character on a 3D island with trees and a shadow" data-full="assets/img/studio_hybrid.webp"></div>
      <img class="vix" src="assets/img/vix.svg" alt="Vix, the VICTUS mascot drone" width="150" height="150">
    </div>
  </div>
</section>

<section class="band" id="pick">
  <div class="wrap">
    <div class="section-head"><div class="eyebrow">Pick your game</div><h2>Three kinds of game, one Studio</h2>
    <p>Each lesson starts from a template that already plays, then builds the same game from nothing. Every screenshot and video on this site is a real capture from VICTUS, not a mock-up.</p></div>
    <div class="types">{cards}</div>
  </div>
</section>

<section>
  <div class="wrap">
    <div class="section-head"><div class="eyebrow">The learning path</div><h2>From nothing to a shipped game</h2>
    <p>Follow it in order the first time. Each page stands on its own after that.</p></div>
    <ol class="path">{path}</ol>
  </div>
</section>

<section class="band">
  <div class="wrap split">
    <div>
      <div class="eyebrow">Inside the Studio</div>
      <h2>Start with a picture, not a blank page</h2>
      <p>The New Project page shows a preview of all seven templates. Filter by 2D, 3D, Hybrid or No code, read what each one plays like, name it and press Create.</p>
      <p>Three templates are complete games made only from Behaviours. The others show scripting, a 60-joint character rig, a 576-entity simulation and a networked arena.</p>
      <a class="btn btn-ghost" href="learn/studio-tour.html">Take the Studio tour</a>
    </div>
    <div class="frame"><div class="bar"><span></span><span></span><span></span></div><img class="zoom" src="assets/img/launcher-800.webp" srcset="assets/img/launcher-800.webp 800w, assets/img/launcher.webp 1600w" sizes="(max-width: 900px) 100vw, 640px" width="1600" height="900" alt="The New Project page with seven template previews and a details panel" loading="lazy" data-full="assets/img/launcher.webp"></div>
  </div>
</section>

<section class="band" id="vix">
  <div class="wrap split">
    <div>
      <div class="eyebrow">Meet Vix</div>
      <h2>The mascot, ready to drop into a scene</h2>
      <p>Vix is the VICTUS mascot, a small scout drone whose fins are the two arms of the logo. It ships in the VICTUS Library as an animated 3D character, free to use under CC0: hover, bounce, wave, think, celebrate, droop, shake, fly and turn, ten clips in all.</p>
      <p>The Hello Vix sample puts it on a stage with a camera and a light: Vix hovers, and pressing 1 or 2 makes it wave or celebrate through an animation controller.</p>
      <a class="btn btn-ghost" href="https://github.com/FAHTHIZ/VICTUS/blob/main/samples/hello_vix/README.md">Open the Hello Vix sample</a>
    </div>
    <figure style="margin: 0">
      <div class="frame"><img class="zoom" style="display: block; width: 100%; height: auto" src="assets/img/vix-3d.webp" width="512" height="512" alt="Vix, a white drone with an orange V for fins and one cyan eye, hovering on its thruster" loading="lazy" data-full="assets/img/vix-3d-clips.webp"></div>
      <figcaption style="margin-top: var(--space-3); color: var(--muted); font-size: var(--text-sm)">Preview rendered offline by the asset's build script, not an engine capture. Click for one frame from each clip.</figcaption>
    </figure>
  </div>
</section>

<section>
  <div class="wrap">
    <div class="section-head"><div class="eyebrow">What you get</div><h2>Easy to start, deep when you need it</h2></div>
    <div class="facts">{facts}</div>
    <p style="margin-top: var(--space-8); color: var(--muted); font-size: var(--text-sm)">VICTUS is in active development and there is no prebuilt download yet: you build it from source, which the first lesson walks through. What works and what does not is listed in <a href="{BLOB}docs/KNOWN_LIMITATIONS.md">Known limitations</a>.</p>
  </div>
</section>
''' + foot(base)
(ROOT / 'index.html').write_text(home)
(ROOT / '.nojekyll').write_text('')
print('home ok')
