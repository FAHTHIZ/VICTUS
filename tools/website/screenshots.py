#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Retakes website screenshots of the Studio, so they follow the Studio when it changes.

    VICTUS_EDITOR=build/rel/bin/victus_editor python3 tools/website/screenshots.py [NAME ...]

Each shot opens a fresh project in a virtual display (xvfb-run), writes a PNG and converts it to
website/assets/img/NAME.webp plus an 800 px wide NAME-800.webp. Needs xvfb-run and Pillow.
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
IMG = ROOT / 'website' / 'assets' / 'img'

# name: (project name, template, extra editor arguments)
SHOTS = {
    'studio_2d': ('g2d', 'nocode', ['--select', 'Player']),
    'lesson2d_5': ('l2d', '2d', ['--lesson', '2d', '--lesson-steps', '5']),
    'lesson3d_1': ('l3d', '3d', ['--lesson', '3d', '--lesson-steps', '1']),
    'lesson3d_5': ('l3d', '3d', ['--lesson', '3d', '--lesson-steps', '5']),
    'studio_3d': ('g3d', 'nocode3d', []),
    'studio_hybrid': ('ghy', 'hybrid', ['--select', 'Player']),
    's2_build': ('s2b', 'nocode', ['--select', 'Player']),
    's2_world': ('s2w', 'nocode3d', ['--layout', 'level-design']),
    's2_art': ('s2a', 'nocode3d', ['--layout', 'art']),
    's2_characters': ('s2c', 'nocode3d', ['--layout', 'characters']),
    's2_audio': ('s2u', 'nocode3d', ['--layout', 'audio']),
    's2_debug': ('s2d', 'nocode3d', ['--layout', 'debugging']),
}


def shoot(name: str, editor: str) -> None:
    project, template, extra = SHOTS[name]
    with tempfile.TemporaryDirectory() as work:
        png = Path(work) / f'{name}.png'
        cmd = ['xvfb-run', '-a', '-s', '-screen 0 1600x900x24', editor, '--new', str(Path(work) / project),
               '--template', template, '--data-dir', str(Path(work) / 'data'), '--width', '1600', '--height', '900',
               '--frames', '40', '--screenshot', str(png), *extra]
        env = dict(os.environ)
        env.setdefault('XDG_RUNTIME_DIR', tempfile.mkdtemp())
        subprocess.run(cmd, check=True, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        im = Image.open(png).convert('RGB')
        im.save(IMG / f'{name}.webp', quality=88, method=6)
        im.resize((800, round(im.height * 800 / im.width)), Image.LANCZOS).save(IMG / f'{name}-800.webp', quality=88, method=6)
        print(f'{name}: {im.width}x{im.height}')


def main() -> int:
    editor = os.environ.get('VICTUS_EDITOR', str(ROOT / 'build' / 'rel' / 'bin' / 'victus_editor'))
    names = sys.argv[1:] or list(SHOTS)
    for n in names:
        if n not in SHOTS:
            print(f'unknown shot {n} (known: {", ".join(SHOTS)})', file=sys.stderr)
            return 2
        shoot(n, editor)
    return 0


if __name__ == '__main__':
    sys.exit(main())
