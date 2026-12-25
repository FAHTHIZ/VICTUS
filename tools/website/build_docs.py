"""Renders the repository's Markdown documentation into website/docs/ (ADR-0486).

Called by build_pages.py. Each document in DOCS becomes website/docs/<slug>.html with the site's
header, a sidebar of every document, an "on this page" list and a search box (website/docs/
search.json). Links between rendered documents stay on the site; links to anything else in the
repository go to GitHub, and images load from raw.githubusercontent.com so the site carries no
copies. Needs markdown-it-py (pip install markdown-it-py) and Pygments.
"""
from __future__ import annotations

import html
import json
import pathlib
import posixpath
import re

from markdown_it import MarkdownIt
from pygments import highlight
from pygments.formatters import HtmlFormatter
from pygments.lexers import get_lexer_by_name
from pygments.util import ClassNotFound

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
RAW = 'https://raw.githubusercontent.com/FenXtD/gamut/main/'

# (group, [(source, title, summary)]). Very large logs (decision records, changelog) stay on GitHub.
DOCS = [
    ('Start here', [
        ('README.md', 'Overview', 'What Gamut is, quickstart, templates and status'),
        ('docs/GETTING_STARTED.md', 'Getting started', 'Build, test, create, run and export'),
        ('docs/USER_GUIDE.md', 'User guide', 'Every Studio feature and Behaviour, in plain words'),
        ('docs/KNOWN_LIMITATIONS.md', 'Known limitations', 'The maturity of every subsystem, honestly'),
        ('docs/PLATFORM_SUPPORT.md', 'Platform support', 'What has been built and run where'),
        ('docs/FIRST_HOUR_COMPARISON.md', 'The first hour', 'The first hour in Gamut next to other engines'),
        ('docs/UNREAL_EDITOR_PARITY.md', 'Unreal editor parity', 'A row-by-row check for people coming from Unreal'),
        ('docs/ENGINE_CRITIQUE.md', 'Engine critique', 'What still stops people from using Gamut, ranked'),
    ]),
    ('The journey', [
        ('docs/journey/README.md', 'The journey', 'Eleven chapters from install to shipping'),
        ('docs/journey/01-setup.md', '1. Setting up', 'Build, templates and a tour of the Studio'),
        ('docs/journey/02-first-game-without-code.md', '2. A game without code', 'A 2D platformer from Behaviours alone'),
        ('docs/journey/03-going-3d.md', '3. Going 3D', 'Third-person, first-person and horror'),
        ('docs/journey/04-first-scripts.md', '4. Your first scripts', 'Luau, input, a dash and a boss'),
        ('docs/journey/05-game-systems.md', '5. Game systems', 'Attributes, abilities, inventory, dialogue, AI, saves'),
        ('docs/journey/06-worlds-and-content.md', '6. Worlds and content', 'Import, terrain, foliage, water, light, streaming'),
        ('docs/journey/07-feel-and-polish.md', '7. Feel and polish', 'Effects, shake, cameras, audio, menus'),
        ('docs/journey/08-multiplayer.md', '8. Multiplayer', 'Hosting, authority and a freeze tag game'),
        ('docs/journey/09-testing-and-performance.md', '9. Testing and performance', 'Playtests, captures and the profiler'),
        ('docs/journey/10-shipping.md', '10. Shipping', 'Desktop, Android and web, signing and CI'),
        ('docs/journey/11-recipes-for-big-games.md', '11. Recipes for big games', 'Blueprints for six kinds of big game'),
    ]),
    ('Make games', [
        ('docs/SCRIPT_API.md', 'Script API', 'The versioned Luau API and its rules'),
        ('docs/SCRIPT_REFERENCE.md', 'Luau script reference', 'Every global, library, entity method and callback'),
        ('docs/ANIMATION.md', 'Animation', 'Clips, state machines, blend spaces, IK, retargeting'),
        ('docs/SEQUENCER.md', 'Sequencer', 'Cutscenes and keyed timelines'),
        ('docs/DIALOGUE.md', 'Dialogue', 'The .vdlg screenplay format and Conversation'),
        ('docs/AI.md', 'Gameplay AI', 'Navmeshes, crowds, behaviour trees, perception'),
        ('docs/CHARACTERS.md', 'Characters', 'Mannequin M and the starter rigs'),
        ('docs/DIGITAL_HUMANS.md', 'Digital humans', 'MIMIC humans, eyes, expression, lip sync'),
        ('docs/GROOM.md', 'Groom', 'Strand hair on characters'),
        ('docs/VEGETATION.md', 'Vegetation', 'Procedural trees and foliage'),
        ('docs/PHOTO_MESH.md', 'Photo to mesh', 'A 3D model from one photo'),
        ('docs/PLUGINS.md', 'Plugins', 'Native plugins with a versioned C ABI'),
        ('library/README.md', 'Gamut Library', 'First-party CC0 characters, props and animations'),
    ]),
    ('Ship', [
        ('docs/ANDROID.md', 'Android', 'Packaging the player for phones'),
        ('docs/WEB.md', 'Web', 'The experimental WebAssembly and WebGL 2 export'),
        ('docs/REMOTE_COMPUTE.md', 'Remote compute', 'GPU jobs on remote providers'),
        ('docs/RELEASE_READINESS.md', 'Release readiness', 'What still blocks a first release'),
        ('docs/DIAGNOSTICS.md', 'Diagnostics', 'Crash reports and problem bundles'),
        ('docs/HARDWARE_VALIDATION.md', 'Hardware validation', 'How results on real devices are recorded'),
        ('docs/RELEASE_PROCESS.md', 'Release process', 'How Gamut itself is released'),
    ]),
    ('How it works', [
        ('docs/ARCHITECTURE.md', 'Architecture', 'Modules and how they fit together'),
        ('docs/PERFORMANCE_STRATEGY.md', 'Performance', 'Budgets and how they are measured'),
        ('docs/VISIBILITY_AND_RESIDENCY.md', 'Visibility and residency', 'Culling, streaming and memory'),
        ('docs/VAST.md', 'VAST', 'Virtualised geometry'),
        ('docs/TECHNOLOGY_REGISTRY.md', 'Technology registry', 'Named Gamut technologies and their status'),
        ('docs/ENGINE_OWNERSHIP_AND_RESEARCH.md', 'Engine ownership', 'Which parts Gamut owns, and why'),
        ('docs/ENGINE_COMPONENT_MATRIX.md', 'Component matrix', 'Every engine component and its status'),
        ('docs/STUDIO_REDESIGN.md', 'Studio design', 'How the Studio is laid out'),
        ('docs/COLLABORATION.md', 'Collaboration', 'Plans for multi-user editing'),
        ('docs/THIRD_PARTY_AND_LICENSES.md', 'Third-party licences', 'Every dependency and its licence'),
    ]),
    ('Project', [
        ('ROADMAP.md', 'Roadmap', 'What comes next'),
        ('CONTRIBUTING.md', 'Contributing', 'Build, test and commit conventions'),
        ('docs/BRAND.md', 'Brand', 'Name, identity mark and colours'),
        ('docs/NAMING.md', 'Naming', 'The study behind the name'),
    ]),
]
EXTERNAL = [  # too large to render usefully; read on GitHub
    ('docs/TECHNOLOGY_DECISIONS.md', 'Decision records', 'Why each choice was made (the ADRs)'),
    ('CHANGELOG.md', 'Changelog', 'What changed'),
]


def slug_of(src: str) -> str:
    if src == 'README.md':
        return 'overview'
    if src == 'library/README.md':
        return 'library'
    if src == 'docs/journey/README.md':
        return 'journey'
    if src.startswith('docs/journey/'):
        return 'journey-' + pathlib.Path(src).stem.lower()
    return pathlib.Path(src).stem.lower().replace('_', '-')


def anchor(text: str) -> str:
    """GitHub-style heading anchors, so #links written for GitHub keep working."""
    t = re.sub(r'<[^>]+>', '', text).strip().lower()
    t = re.sub(r'[^\w\- ]', '', t)
    return t.replace(' ', '-')


def _fence(md, code, lang):
    try:
        lexer = get_lexer_by_name(lang or 'text')
    except ClassNotFound:
        lexer = get_lexer_by_name('text')
    return highlight(code, lexer, HtmlFormatter(nowrap=True))


def build(head, foot, site_root: pathlib.Path, blob: str):
    out_dir = site_root / 'docs'
    out_dir.mkdir(parents=True, exist_ok=True)
    rendered = {src: slug_of(src) for _, items in DOCS for src, _, _ in items}
    md = MarkdownIt('commonmark', {'html': True, 'linkify': False, 'typographer': False}).enable(['table', 'strikethrough'])

    def fence_rule(_self, tokens, idx, options, env):
        t = tokens[idx]
        lang = (t.info or '').strip().split(' ')[0]
        return '<div class="code"><pre><code>' + _fence(md, t.content, lang) + '</code></pre></div>\n'
    md.add_render_rule('fence', fence_rule)
    md.add_render_rule('code_block', fence_rule)

    def fix_link(src: str, href: str, image: bool) -> str:
        if not href or href.startswith(('#', 'http://', 'https://', 'mailto:')):
            return href
        path, _, frag = href.partition('#')
        if path.endswith('.html') and path[:-5] in rendered.values():
            return href  # already rewritten (raw HTML pass)
        target = posixpath.normpath(posixpath.join(posixpath.dirname(src), path))
        if image:
            return RAW + target
        if target in rendered:
            return rendered[target] + '.html' + ('#' + frag if frag else '')
        if not (REPO_ROOT / target).exists():
            return blob + target  # check_website reports it
        kind = 'tree' if (REPO_ROOT / target).is_dir() else 'blob'
        return blob.replace('/blob/', f'/{kind}/') + target + ('#' + frag if frag else '')

    sidebar_groups = []
    for group, items in DOCS:
        links = ''.join(f'<a href="{slug_of(s)}.html" data-doc="{slug_of(s)}">{html.escape(t)}</a>' for s, t, _ in items)
        sidebar_groups.append(f'<div class="dgroup"><h4>{group}</h4>{links}</div>')
    ext = ''.join(f'<a href="{blob}{s}">{html.escape(t)} <span aria-hidden="true">&#8599;</span></a>' for s, t, _ in EXTERNAL)
    sidebar_groups.append(f'<div class="dgroup"><h4>On GitHub</h4>{ext}</div>')
    sidebar = ''.join(sidebar_groups)

    index = []
    order = [(s, t, d) for _, items in DOCS for s, t, d in items]
    for i, (src, title, summary) in enumerate(order):
        text = (REPO_ROOT / src).read_text(encoding='utf-8')
        if src == 'README.md':  # the centred logo block is GitHub decoration
            text = text[text.index('## About'):]
        tokens = md.parse(text)
        toc, seen = [], {}
        for k, tok in enumerate(tokens):
            if tok.type == 'heading_open':
                inline = tokens[k + 1]
                a = anchor(inline.content)
                n = seen.get(a, 0)
                seen[a] = n + 1
                if n:
                    a = f'{a}-{n}'
                tok.attrSet('id', a)
                if tok.tag in ('h2', 'h3'):
                    toc.append((tok.tag, a, re.sub(r'[`*_]', '', inline.content)))
            for t in [tok] + (tok.children or []):
                if t.type == 'link_open':
                    t.attrSet('href', fix_link(src, t.attrGet('href') or '', False))
                elif t.type == 'image':
                    t.attrSet('src', fix_link(src, t.attrGet('src') or '', True))
                    t.attrSet('loading', 'lazy')
        body = md.renderer.render(tokens, md.options, {})
        # Raw <img> and <a> tags inside the Markdown (README tables, centred figures).
        body = re.sub(r'(<img[^>]*\ssrc=")([^"]+)"', lambda m: m.group(1) + fix_link(src, m.group(2), True) + '"', body)
        body = re.sub(r'(<a[^>]*\shref=")([^"]+)"', lambda m: m.group(1) + fix_link(src, m.group(2), False) + '"', body)
        body = re.sub(r'(<source[^>]*\ssrcset=")([^"]+)"', lambda m: m.group(1) + fix_link(src, m.group(2), True) + '"', body)
        body = re.sub(r'<img(?![^>]*\salt=)', '<img alt=""', body)
        body = re.sub(r'<table>', '<div class="table-scroll"><table>', body).replace('</table>', '</table></div>')
        # The first h1 is the page title; drop it from the body so it is not shown twice.
        body = re.sub(r'^\s*<h1[^>]*>.*?</h1>', '', body, count=1, flags=re.S)
        toc_html = ''.join(f'<li class="{tag}"><a href="#{a}">{html.escape(t)}</a></li>' for tag, a, t in toc[:80])
        prev = order[i - 1] if i else None
        nxt = order[i + 1] if i + 1 < len(order) else None
        pager = '<nav class="pager" aria-label="Next and previous">'
        if prev:
            pager += f'<a href="{slug_of(prev[0])}.html"><span>Previous</span>{html.escape(prev[1])}</a>'
        if nxt:
            pager += f'<a class="next" href="{slug_of(nxt[0])}.html"><span>Next</span>{html.escape(nxt[1])}</a>'
        pager += '</nav>'
        slug = slug_of(src)
        page = head(f'{title} · Gamut documentation', summary, '../', 'docs/index.html') + f'''
<div class="wrap docs-layout" data-current="{slug}">
  <aside class="docs-side" aria-label="Documentation">
    <label class="dsearch"><span class="sr">Search the documentation</span><input type="search" placeholder="Search the docs" data-search="search.json" autocomplete="off"></label>
    <div class="dresults" hidden></div>
    <nav class="dnav">{sidebar}</nav>
  </aside>
  <article class="article prose">
    <header>
      <div class="eyebrow">Documentation</div>
      <h1>{html.escape(title)}</h1>
      <p>{html.escape(summary)}.</p>
      <div class="meta"><a class="chip" href="{blob}{src}">View the source on GitHub</a></div>
    </header>
    {body}
    {pager}
  </article>
  <aside class="toc docs-toc" aria-label="On this page"><h4>On this page</h4><ol>{toc_html}</ol></aside>
</div>
''' + foot('../')
        (out_dir / f'{slug}.html').write_text(page, encoding='utf-8')
        plain = re.sub(r'\s+', ' ', re.sub(r'<[^>]+>', ' ', body))
        index.append({'u': f'{slug}.html', 't': title, 'd': summary,
                      'h': [[a, html.unescape(t)] for _, a, t in toc],
                      'x': html.unescape(plain)})
    (out_dir / 'search.json').write_text(json.dumps(index, separators=(',', ':')), encoding='utf-8')

    groups = ''.join('<h2 class="group-title">' + g + '</h2><div class="doc-list">' + ''.join(
        f'<a href="{slug_of(s)}.html">{html.escape(t)}<span>{html.escape(d)}</span></a>' for s, t, d in items) + '</div>'
        for g, items in DOCS)
    groups += '<h2 class="group-title">On GitHub</h2><div class="doc-list">' + ''.join(
        f'<a href="{blob}{s}">{html.escape(t)}<span>{html.escape(d)}</span></a>' for s, t, d in EXTERNAL) + '</div>'
    (out_dir / 'index.html').write_text(head('Documentation · Gamut', 'Every Gamut document, searchable, grouped by what you want to do.', '../', 'docs/index.html') + f'''
<div class="wrap" style="padding-block: var(--space-12) var(--space-20)">
  <div class="section-head"><div class="eyebrow">Reference</div><h1>Documentation</h1>
  <p>Every guide and reference from the repository, rendered here and rebuilt with the site, so it matches the code on <code>main</code>.</p>
  <label class="dsearch big"><span class="sr">Search the documentation</span><input type="search" placeholder="Search all {len(order)} documents, for example &quot;Collider2D&quot; or &quot;export&quot;" data-search="search.json" autocomplete="off"></label>
  <div class="dresults" hidden></div></div>
  {groups}
</div>
''' + foot('../'), encoding='utf-8')
    return [slug_of(s) for s, _, _ in order]
