# Template previews

> Author's note: These are the pictures on the New Project cards. They are real frames from the
> templates, so if a card looks wrong, the template probably is.

The pictures on the Studio's New Project cards. Each one is a frame of the template running in the
engine, captured on Mesa lavapipe with:

```sh
gamut new p_<id> --template <id>
gamut run p_<id> --frames 90 --width 960 --height 540 --screenshot <id>.png
```

then cropped to 16:9 where the template's help panel covered the game (the 2D template's is
taken with its Controls Panel set to hidden in a copy of the project instead), and saved as a 480 x 270
JPEG (quality 82). They are embedded in `gamut_editor_core` at build time (editor/CMakeLists.txt).
Retake them when a template changes how it looks. Same licence as the rest of the repository.
