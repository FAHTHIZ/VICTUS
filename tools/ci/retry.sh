#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Runs a command up to three times, 30 s apart. CI wraps CMake configure in it: FetchContent
# downloads ~24 pinned archives from GitHub, and a single 502/504 there failed whole jobs.
# Dependencies already fetched are kept, so a retry only downloads what is missing.
set -u
for attempt in 1 2 3; do
    "$@" && exit 0
    rc=$?
    [ "$attempt" -lt 3 ] || exit "$rc"
    echo "retry.sh: '$1' failed with exit code $rc (attempt $attempt of 3); retrying in 30 s" >&2
    sleep 30
done
