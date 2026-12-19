"""The narrated video courses (ADR-0491): one page per course plus an index at learn/videos.html.

Each course is recorded by tools/website/build_video.py from tools/website/demos/<name>.json. The
recorded timeline (<name>.demo, kept next to the JSON) gives the chapter times; the JSON gives the
transcript, one paragraph per narrated segment. Pages show the video, a chapter list whose
timestamps seek the player, the full transcript, and the free starter pack the courses import.
"""
import html, json, pathlib, re

DEMOS = pathlib.Path(__file__).resolve().parent / 'demos'
PACK = 'assets/downloads/victus-starter-pack.zip'

# (name, page, short label, title, summary, level chips)
VIDEOS = [
    ('course-2d', 'learn/video-2d.html', '2D platformer',
     'Make a 2D platformer from an empty project',
     'Sprites, ground and walls, a player that runs and double jumps, one-way platforms, coins, spikes, a stompable slime, a spring, '
     'a moving lift, a checkpoint and a goal, clouds that drift by a short Luau script, music, and a full play-through.',
     ['Beginner', 'No template', 'One tiny script']),
    ('course-25d', 'learn/video-25d.html', 'Hybrid 2.5D game',
     'Make a hybrid 2.5D game from an empty project',
     'Flat sprite characters on lit 3D islands: the Environment component, cube islands with physics, a sprite player on a 3D character controller, '
     'a side-view camera, spinning coins, slimes, procedural trees, paper clouds and real shadows.',
     ['Beginner', 'No template', 'No code']),
    ('course-3d', 'learn/video-3d.html', '3D game',
     'Make a 3D game from an empty project',
     'An animated hero imported from the VICTUS Library, top-down movement with a following camera, Library props with colliders, '
     'spinning crystals, a lava hazard, a rolling enemy, a lift up to a terrace, and a treasure chest goal.',
     ['Beginner', 'No template', 'No code']),
]


def _count(n):
    words = ['No narrated courses', 'One narrated course', 'Two narrated courses', 'Three narrated courses']
    return words[n] if n < len(words) else f'{n} narrated courses'


def _stamp(t):
    m, s = divmod(int(t), 60)
    return f'{m}:{s:02d}'


def chapters(name):
    """[(seconds, title, subtitle)] from the recorded timeline's `chapter` lines."""
    demo = DEMOS / f'{name}.demo'
    out = []
    if not demo.exists():
        return out
    for line in demo.read_text().splitlines():
        m = re.match(r'\s*([0-9.]+)\s+chapter\s+(.*)$', line)
        if m:
            title, _, sub = m.group(2).partition('|')
            out.append((float(m.group(1)), title.strip(), sub.strip()))
    return out


def transcript(name):
    spec = json.loads((DEMOS / f'{name}.json').read_text())
    return [s['text'] for s in spec['segments']]


def length(name):
    demo = DEMOS / f'{name}.demo'
    if not demo.exists():
        return 0.0
    times = [float(l.split()[0]) for l in demo.read_text().splitlines() if l.strip() and l.split()[0].replace('.', '', 1).isdigit()]
    return max(times) if times else 0.0


def published(root):
    """The courses whose video is on the site; the others are still being recorded."""
    return [v for v in VIDEOS if (root / 'assets' / 'video' / f'{v[0]}.mp4').exists()]


def build(head, foot, root, blob, repo):
    base = '../'
    cards = []
    videos = published(root)
    for i, (name, page, label, title, summary, chips) in enumerate(videos):
        v = f'{base}assets/video/{name}'
        chs = chapters(name)
        mins = round(length(name) / 60)
        ch_html = ''.join(
            f'<li><button type="button" class="seek" data-t="{t:.2f}"><span class="ts">{_stamp(t)}</span>'
            f'<span class="ct">{html.escape(ti)}</span>{f"<span class=cs>{html.escape(su)}</span>" if su else ""}</button></li>'
            for t, ti, su in chs)
        tr_html = ''.join(f'<p>{html.escape(p)}</p>' for p in transcript(name))
        chip_html = ''.join(f'<span class="chip">{c}</span>' for c in ([f'{mins} minutes'] if mins else []) + chips)
        prev = videos[i - 1] if i > 0 else None
        nxt = videos[i + 1] if i + 1 < len(videos) else None
        pager = '<nav class="pager" aria-label="Next and previous">'
        pager += f'<a href="{base}{prev[1]}"><span>Previous course</span>{html.escape(prev[3])}</a>' if prev else f'<a href="{base}learn/videos.html"><span>Back</span>All video courses</a>'
        if nxt:
            pager += f'<a class="next" href="{base}{nxt[1]}"><span>Next course</span>{html.escape(nxt[3])}</a>'
        pager += '</nav>'
        others = ''.join(f'<a href="{base}{p}"{" aria-current=\"page\"" if p == page else ""}>{html.escape(l)}</a>' for _, p, l, *_ in videos)
        body = head(title + ' · VICTUS video course', summary, base, page) + f'''
<div class="wrap vcourse">
  <header class="vhead">
    <div class="eyebrow">Video course {i + 1} of {len(videos)}</div>
    <h1>{html.escape(title)}</h1>
    <p class="lede">{html.escape(summary)}</p>
    <div class="meta">{chip_html}</div>
  </header>
  <div class="vgrid">
    <figure class="video"><div class="frame"><video id="course-video" controls preload="metadata" playsinline width="1280" height="720" poster="{v}.jpg" aria-label="{html.escape(title)}, narrated">
      <source src="{v}.mp4" type="video/mp4"><track kind="captions" src="{v}.vtt" srclang="en" label="English" default>
      <a href="{v}.mp4">Download the video</a></video></div>
      <figcaption>Recorded in the real VICTUS Studio from an empty project: every click, value and play-through is the engine running, not an edit. Captions are on; press C to toggle them in most browsers.</figcaption>
    </figure>
    <aside class="chapters" aria-label="Chapters">
      <h2>Chapters</h2>
      <ol>{ch_html}</ol>
      <a class="btn btn-primary pack" href="{base}{PACK}" download>Download the starter pack</a>
      <p class="hint">The pictures, sounds and script used in the courses. Free under Apache-2.0.</p>
    </aside>
  </div>
  <section class="vbelow">
    <div>
      <h2>Follow along</h2>
      <ol class="follow">
        <li>Build VICTUS Studio from source: <a href="{base}learn/install.html">Install VICTUS</a>.</li>
        <li>Download the <a href="{base}{PACK}">starter pack</a> and unzip it anywhere.</li>
        <li>In the Studio, <strong>New Project</strong>, choose <strong>{'Empty 2D' if name == 'course-2d' else 'Empty 3D'}</strong>, and create it.</li>
        <li>Pause the video at each chapter and do the same steps. Every value shown in the Inspector is also spoken.</li>
      </ol>
      <p>Prefer reading? The written lessons cover the same ground with screenshots: <a href="{base}learn/first-2d-game.html">2D</a>, <a href="{base}learn/hybrid-game.html">hybrid 2.5D</a> and <a href="{base}learn/first-3d-game.html">3D</a>. Every component named in the video is described in the <a href="{base}docs/user-guide.html">User guide</a>.</p>
      {f'<h3>All courses</h3><div class="others-row">{others}</div>' if len(videos) > 1 else ''}
    </div>
    <details class="transcript" open>
      <summary>Transcript</summary>
      {tr_html}
    </details>
  </section>
  {pager}
</div>
''' + foot(base)
        out = root / page
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(body)
        cards.append((name, page, label, title, summary, chips, mins, len(chs)))

    grid = ''.join(f'''<a class="vcard" href="{base}{page}"><div class="thumb"><img src="{base}assets/video/{name}.jpg" width="1280" height="720" alt="" loading="lazy" decoding="async"><span class="dur">{mins} min</span></div>
<div class="body"><span class="tag">Course {k + 1}</span><h3>{html.escape(title)}</h3><p>{html.escape(summary)}</p><span class="go">{nch} chapters · Watch</span></div></a>'''
                   for k, (name, page, label, title, summary, chips, mins, nch) in enumerate(cards))
    index = head('Video courses · VICTUS', 'Narrated video courses that build a complete 2D, 2.5D and 3D game in VICTUS Studio from an empty project.', base, 'learn/videos.html') + f'''
<div class="wrap vindex">
  <header class="vhead">
    <div class="eyebrow">Video courses</div>
    <h1>Watch a whole game being made</h1>
    <p class="lede">{_count(len(videos))} that start{'s' if len(videos) == 1 else ''} from an empty project, with no template and nothing prepared off screen. Every course ends with a game you can play from start to finish.</p>
    <div class="actions"><a class="btn btn-primary" href="{base}{PACK}" download>Download the starter pack</a><a class="btn btn-ghost" href="{base}learn/install.html">Install VICTUS first</a></div>
  </header>
  <div class="vcards">{grid}</div>
  <p class="fineprint">How these are made: a timeline of Studio actions (<a href="{blob}tools/website/demos">tools/website/demos</a>) drives the real editor on a fixed 60 fps clock while it records, and the narration is laid over it. Re-run <code>tools/website/build_video.py</code> and you get the same video from the same engine.</p>
</div>
''' + foot(base)
    (root / 'learn/videos.html').write_text(index)
