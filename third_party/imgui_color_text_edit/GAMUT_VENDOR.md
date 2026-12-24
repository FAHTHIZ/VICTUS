# ImGuiColorTextEdit (vendored)
- Upstream: https://github.com/goossens/ImGuiColorTextEdit (actively maintained fork of BalazsJako/ImGuiColorTextEdit)
- Commit: 22dd074d789c425fa9538b639a91e3577e1cdc01 (2026-12-14), supports Dear ImGui 1.93.0
- License: MIT (LICENSE), Copyright (c) 2024-2026 Johan A. Goossens
- Files: `TextEditor.{h,cpp}`, `TextEditorLanguages.h`, `languages/TextEditor{C,Glsl,Json,Lua,Markdown}.h`.
- Modifications: `TextEditorLanguages.h` trimmed to the languages above (upstream registers 16).
  TextDiff, dtl and the example are not vendored.
- Used by: the Studio Script Editor (ADR-0978).
