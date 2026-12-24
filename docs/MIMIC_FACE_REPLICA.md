# MIMIC face replica

Owner decision (2026-12-24): the MIMIC body stays as the base. The Nova relic (recipe, outfit,
display pose, library build) is removed (ADR-0688). Work now goes into the face, until it is a
one-to-one replica of the reference portrait; the body, hair, outfit and pose come after that. Until
then the character is shown in the T-pose (the MIMIC rest pose), bare, with no garments.

Reference: `docs/images/mimic/baseline_reference.jpg` (a stylised portrait: small nose, large
almond eyes with a smoky lid, full short lower face, tapered jaw, glasses, black bob with bangs).

## Rules

- Evidence per claim: every change is judged on a side-by-side render (reference crop, colour
  render, clay render) and, where it applies, the landmark likeness score
  (`tools/anatomy/fit/likeness.py`).
- Everything is procedural or derived from MHR v1.2.2 (Apache-2.0) and MakeHuman CC0 data; no
  MetaHuman or other proprietary meshes, no AGPL MakeHuman code.
- Face controls stay generic (new `FaceShape` entries, look fields); a replica is a `.gbody` recipe,
  not engine code.

## Research kept from the Nova rebuild

- Character Creator HD base (dense head topology, sculpted detail):
  https://www.reallusion.com/character-creator/hd-character-base.html
- Separable subsurface scattering for skin:
  https://www.cg.tuwien.ac.at/research/publications/2015/Jimenez_SSS_2015/Jimenez_SSS_2015-paper.pdf ;
  https://therealmjp.github.io/posts/sss-intro/
- Stylised face creation workflow (proportions first, then features):
  https://github.com/vtubepro/VTube-Pro-Public/blob/main/docs/FACE_CREATION.md
- Hair rendering (strand shading and cards): https://advances.realtimerendering.com/s2019/hair_presentation_final.pdf

## Log

- 2026-12-24, ADR-0688: Nova relic removed; this document replaces MIMIC_NOVA_REBUILD.md. The
  body work of that rebuild stays in MIMIC (breast volume ADR-0685, face stylization controls
  ADR-0686, chest refinement ADR-0687).
