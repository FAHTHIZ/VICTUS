#!/usr/bin/env python3
"""Delete superseded per-commit GitHub Actions caches.

CI cache keys end in the commit SHA (ccache-<lane>-<sha>, gradle-home-...-<sha>), so every
push adds a new entry per lane and the repository soon exceeds the 10 GB limit, at which
point GitHub evicts by age and can drop the newest cache of a rarely-run lane. Keep the
newest entries of each lane (the prefix before the trailing SHA) and delete the rest.

Usage: prune_caches.py [--keep N] [--dry-run]   (needs gh with actions:write)
"""
import argparse
import json
import re
import subprocess
import sys

SHA = re.compile(r"-[0-9a-f]{40}$")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--keep", type=int, default=1, help="entries to keep per lane")
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()
    out = subprocess.run(
        ["gh", "cache", "list", "--limit", "1000", "--json", "id,key,ref,sizeInBytes,createdAt"],
        check=True, capture_output=True, text=True).stdout
    lanes: dict[tuple[str, str], list[dict]] = {}
    for c in json.loads(out):
        if SHA.search(c["key"]):
            lanes.setdefault((c["ref"], SHA.sub("", c["key"])), []).append(c)
    freed = 0
    for (_, lane), caches in sorted(lanes.items()):
        caches.sort(key=lambda c: c["createdAt"], reverse=True)
        for c in caches[args.keep:]:
            freed += c["sizeInBytes"]
            print(f"delete {c['key']} ({c['sizeInBytes'] >> 20} MB, {c['createdAt']})")
            if not args.dry_run:
                subprocess.run(["gh", "cache", "delete", str(c["id"])], check=False)
    print(f"{'would free' if args.dry_run else 'freed'} {freed >> 20} MB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
