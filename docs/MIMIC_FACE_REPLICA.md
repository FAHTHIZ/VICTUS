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
- 2026-12-24, ADR-0689: Mannequin F retired; Mannequin M is the one mannequin next to MIMIC.
- 2026-12-24, critique of the starting face (the old Nova face values on the bare body, T-pose,
  camera turned to the photo's head pose: yaw 12, pitch 18, roll -11, measured with MediaPipe's
  facial transformation matrix; the photo reads yaw -10, pitch 21, roll 13). Likeness
  (tools/anatomy/fit/likeness.py, % of the photo's eye spacing, lower is closer): 6.05 frontal,
  4.65 at the matched head pose. Harsh notes, worst first:
  1. Face outline: round and childlike; the photo is an oval with high, defined cheekbones and a
     narrow, tapered jaw and chin. The lower face is too short and the cheeks too full.
  2. Eyes: too big, too round, too wide open and too far apart. The photo's eyes are almond
     shaped with a heavy upper lid covering the top of the iris and a slight squint.
  3. Nose: a button tip with no visible bridge; the photo has a narrow straight bridge with a
     highlight down its length and a small defined tip.
  4. Lips: too wide, pale coral, centred; the photo's mouth is narrower with a fuller lower lip,
     deeper red, and a one-sided smirk.
  5. Skin: flat pink and waxy, no contour; the photo has warm cheek colour, specular highlights on
     the nose, cheekbones and lower lip, and soft shadow under the cheekbones.
  6. Glasses: the nose pads read as two white blocks; the photo's pads are invisible at this size.
- 2026-12-24: ADR-0690 adds `brow.height` and `brow.tail`; the replica uses height -0.7, tail 0.3,
  arch -0.4 to bring the brows down to the photo's low, straight line.
