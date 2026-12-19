---
name: victus-tutorial-video
description: Make or update a narrated VICTUS Studio tutorial video (screen recording driven by a demo timeline, voice-over, captions, poster) and put it on the website. Use when adding a lesson video, re-recording one after the Studio changed, or writing a demo timeline.
---

# Narrated VICTUS tutorial videos

The Studio can drive itself from a timeline and record its own window, so videos are reproducible: change the Studio, run the script again, get the same video with the new UI.

## Pieces

| Piece | Where | What it does |
|---|---|---|
| Demo timeline | `victus_editor --demo FILE` (ADR-0396) | Timed actions: `lesson 2d\|3d`, `step`, `play`, `stop`, `select NAME`, `save`, `key NAME down\|up`, `tap NAME`, `notify TEXT`, `pointer on\|off`, `quit`. Authoring (ADR-0490): `create KIND NAME`, `rename`, `move`/`scale`/`rotate X Y Z`, `add COMP`, `set COMP {json}` (`"@textures/x.png"` = asset ID), `role LABEL`, `import FILE`, `spawn PATH`, `delete`, `duplicate`, `parent NAME\|none`, `camera X Y Z DIST [YAW PITCH]`, `panel NAME`, `scene 2d\|3d NAME`, `chapter TITLE \| SUB`, `caption TEXT`, `code PATH\|off` |
| Frame recording | `--record PATH --record-every 2` | Raw RGBA on a fixed 60 fps clock (30 fps video); skipped frames repeat, so audio never drifts |
| Pointer | ADR-0400 | Glides to each pressed control (`kit::mark_anchor` names) and ripples on click |
| One clip | `tools/website/record_demo.sh DEMO OUT.mp4 [TEMPLATE] [W] [H]` | Xvfb + ffmpeg around the two above |
| Narrated video | `tools/website/build_video.py SPEC.json VOICE_DIR OUT_STEM` (ADR-0398) | Lays segments end to end (0.6 s gaps, 2.5 s tail), loudness -16 LUFS, writes `.mp4`, `.vtt`, `.jpg` poster, `.demo` |
| Specs | `tools/website/demos/*.json` | `title`, `template`, `voice`, `poster` (seconds), `segments[]` of `{text, actions: [[seconds_into_segment, "verb args"]], hold}`; optional `assets` (folder `import` reads), `width`, `height` |
| Screenshots | `tools/website/screenshots.py [NAME ...]` | Retakes the Studio screenshots on the site |

## Steps

1. Write the spec. One segment per idea, two or three sentences. Put each action at the moment the words describe it; actions are relative to the segment start.
2. Voice each segment into `VOICE_DIR/seg_NN.wav` (any TTS or a person). Missing files give a silent video timed at 2.6 words a second, which is good for a first check.
3. Build on a machine with a Vulkan driver (Mesa lavapipe works: `mesa-vulkan-drivers`), Xvfb and ffmpeg:
   `VICTUS_EDITOR=build/rel/bin/victus_editor python3 tools/website/build_video.py SPEC VOICE_DIR OUT`
   On software Vulkan, 3D records about 12 times slower than real time; run it in the background.
4. Check it: pull frames at key moments (`ffmpeg -ss T -i OUT.mp4 -frames:v 1 f.png`) and look at them; listen to the start, middle and end; make sure the last word is not cut off.
5. Copy `OUT.mp4`, `OUT.vtt` and `OUT.jpg` to `website/assets/video/`, add a `video(B, name, title, caption)` step in `tools/website/build_pages.py`, run it, then `python3 tools/lint/check_website.py`.

## Courses from an empty project (ADR-0491)

- Start from `empty2d` or `empty` and build everything with authoring verbs; put the files you import in `tools/website/demos/assets/` (also the starter-pack zip).
- A segment lasts at least as long as its last action plus 0.8 s, and at least `hold` seconds; use `hold` for play-throughs.
- Tune play-throughs with a quick copy of the spec whose texts are one word each (same actions, short segments), then record the real one.
- After recording, copy `OUT.demo` to `tools/website/demos/NAME.demo`; `tools/website/video_courses.py` reads chapter times from it.

## Lessons learned

- TTS can swallow a brand name before another capitalised word ("VICTUS Studio"); rephrase ("Welcome to VICTUS.").
- Never cut audio with `-shortest`; let the video run 2.5 s past the last word.
- Read what the viewer sees, not what the code does: say which key to hold and where the goal is.
- Recording a lesson is the best usability test there is. Watch for anything covered, clipped, off-screen or pointing the wrong way, and fix it in the Studio before publishing (ADR-0397, ADR-0399, ADR-0400).
