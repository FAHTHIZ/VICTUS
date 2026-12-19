#!/usr/bin/env bash
# Records a Studio demo timeline (ADR-0396) to an MP4 on a headless machine.
#   tools/website/record_demo.sh DEMO OUT.mp4 [TEMPLATE] [WIDTH] [HEIGHT]
# Needs Xvfb, ffmpeg and a Vulkan driver (Mesa lavapipe works). The Studio runs on a fixed 60 fps
# clock and writes every second frame through a fifo, so the video plays at real speed however
# slowly the frames are drawn.
set -euo pipefail
demo=$1 out=$2 template=${3:-2d} w=${4:-1280} h=${5:-720}
editor=${VICTUS_EDITOR:-build/rel/bin/victus_editor}
# Files the timeline's `import` and `code` verbs read (ADR-0490); default: the demo's folder.
extra=()
if [[ -n ${VICTUS_DEMO_ASSETS:-} ]]; then extra=(--demo-assets "$VICTUS_DEMO_ASSETS"); fi
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-$work/xdg}
mkdir -p -m 700 "$XDG_RUNTIME_DIR"
mkfifo "$work/frames"
ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgba -s "${w}x${h}" -r 30 -i "$work/frames" \
    -c:v libx264 -pix_fmt yuv420p -crf 22 -movflags +faststart "$out" &
enc=$!
xvfb-run -a -s "-screen 0 ${w}x${h}x24" "$editor" --new "$work/project" --template "$template" \
    --data-dir "$work/data" --width "$w" --height "$h" --demo "$demo" --record "$work/frames" --record-every 2 "${extra[@]}"
wait "$enc"
echo "wrote $out"
