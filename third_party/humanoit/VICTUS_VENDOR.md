# Humanoit (adapted code, no files vendored)

Upstream: https://github.com/azakhary/humanoit, commit `7c9c8984a696cb7cc65d9bc0a5bf421b79cc6da4` (2026-12-21).
License: MIT for original Humanoit code (`LICENSE` here, Copyright (c) 2026 Avetis Zakharyan and Humanoit contributors).
Humanoit's `LICENSES.md` excludes its models, rig data, textures, artwork, media and third-party
components from the MIT grant. VICTUS uses none of them.

Adapted into VICTUS (rewritten in C++, not copied verbatim):

| VICTUS file | Humanoit source | Modifications |
|---|---|---|
| `engine/human/src/skin.cpp` (ADR-0584) | `src/skin/spectrum.js` (`integrate`, `spectralGain`) | C++ port; parameters normalised to 0..1 / -1..1; input validation and clamping; the band table is built once; result applied to a linear base albedo rather than an editor swatch |

The hemoglobin molar extinction tables in that file are Scott Prahl's compilation (Oregon Medical
Laser Center, https://omlc.org/spectra/hemoglobin/summary.html, data of Gratzer and Kollias). The
CIE colour-matching fit is Wyman, Sloan and Shirley (JCGT 2013) and the melanin absorption laws are
from Donner and Jensen (2006); these are published scientific results, not code.
