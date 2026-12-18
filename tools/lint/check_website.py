#!/usr/bin/env python3
"""Checks website/: every local link and image exists, every image has alt text, and every
repository link (github.com/FAHTHIZ/VICTUS/blob/main/...) names a file that is in the repo."""
from __future__ import annotations

import html.parser
import pathlib
import sys
import urllib.parse

ROOT = pathlib.Path(__file__).resolve().parents[2]
SITE = ROOT / "website"
BLOB = "https://github.com/FAHTHIZ/VICTUS/blob/main/"


class Page(html.parser.HTMLParser):
    def __init__(self) -> None:
        super().__init__()
        self.refs: list[tuple[str, str]] = []
        self.ids: set[str] = set()
        self.missing_alt = 0

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        a = {k: v or "" for k, v in attrs}
        if "id" in a:
            self.ids.add(a["id"])
        for key in ("href", "src", "data-full", "poster"):
            if key in a:
                self.refs.append((tag, a[key]))
        if "srcset" in a:
            for part in a["srcset"].split(","):
                self.refs.append((tag, part.strip().split(" ")[0]))
        if tag == "img" and "alt" not in a:
            self.missing_alt += 1


def main() -> int:
    problems: list[str] = []
    pages = sorted(SITE.rglob("*.html"))
    parsed = {}
    for page in pages:
        p = Page()
        p.feed(page.read_text(encoding="utf-8"))
        parsed[page] = p
    for page, p in parsed.items():
        rel = page.relative_to(ROOT)
        if p.missing_alt:
            problems.append(f"{rel}: {p.missing_alt} image(s) without alt text")
        for tag, ref in p.refs:
            if ref.startswith(BLOB):
                target = ROOT / urllib.parse.unquote(ref[len(BLOB):].split("#")[0])
                if not target.exists():
                    problems.append(f"{rel}: repository link to a missing file: {ref}")
                continue
            if ref.startswith(("http://", "https://", "mailto:", "data:")):
                continue
            path, _, frag = ref.partition("#")
            target = (page.parent / urllib.parse.unquote(path)).resolve() if path else page
            if not target.exists():
                problems.append(f"{rel}: <{tag}> points at a missing file: {ref}")
            elif frag and target in parsed and frag not in parsed[target].ids:
                problems.append(f"{rel}: link to a missing anchor: {ref}")
    for p in problems:
        print(p)
    print(f"check_website: {len(pages)} pages, {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
