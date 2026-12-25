# MIMIC face replica

> Author's note: The face comes first, because people forgive a lot in a body and nothing in a face.

Decision (2026-12-24): the MIMIC body stays as the base. The Nova relic (recipe, outfit,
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
- 2026-12-24: replica recipe committed as `tools/anatomy/fit/replica_face.gbody`
  (comparison: `docs/images/mimic/face_replica_2026-12-24.jpg`). Likeness 2.07 (eyes 1.64, brows 1.51,
  nose 1.54, lips 1.99, oval 2.89). Lip colour was the cause of the pale coral mouth: makeup colours are
  linear albedo, so 0.6/0.2/0.2 displays as pink; 0.36/0.07/0.07 gives the photo's red. Nose pads now
  clear (ADR-0691). Still wrong, worst first: stringy wet-looking hair cards; purple cast shadow under
  the jaw; necklace chain kinks into a loop; skin lacks contour and specular; eyes too small.

## Full replica (face, hair, outfit, pose)

On 2026-12-24 the goal changed to finishing Nova as a whole: the face recipe plus hair, the
leather outfit and the hand-at-the-glasses pose, all as a `.gbody` recipe on generic controls.

Recipe: `tools/anatomy/fit/nova.gbody`. Render:
`mimic_look out.ppm recipe=tools/anatomy/fit/nova.gbody bg=city light=portrait dist=1.75 ty=-0.22 exposure=0.85`

Research for the outfit and materials:
- Cropped moto jackets: notched lapel collar, snap or zip closures, paneled body, buckle strap at
  the hem (e.g. https://shopakira.com/products/jourdan-studded-moto).
- Smooth black top-grain leather: albedo about #1A1612, roughness 0.35 to 0.52, a clear-coat sheen,
  fine isotropic grain normal at low strength (https://normalmap.ai/learn/leather-texture-seamless/);
  glossy leather roughness 0.2 to 0.4 (https://create.roblox.com/docs/en-us/art/modeling/material-reference).
- Bob with bangs as layered clumps: an inner shape layer, outer detail layers and thin wisps at the
  hairline (https://yelzkizi.org/hair-cards-in-blender-game-ready-hair/).

### Log

- 2026-12-24: halter tops (ADR-0774) for the plunging leather top; first full recipe (halter, two
  belts under the bust, shoulder straps, open cropped jacket with collar, gloves, leather trousers,
  pose: relaxed, head rolled 8 and pitched 10 degrees, right index fingertip reached to the glasses'
  hinge with the elbow down in front). Comparison: `docs/images/mimic/nova_full_2026-12-24.jpg`.
  Worst first: the halter's V edge is ragged and reads torn; the necklace chain kinks under the
  choker; belts and straps are black on black with no buckles, so they vanish; the fringe covers
  the right eye in the tilted pose; the jacket reads as a vest (no visible lapels, no rim light on
  the leather); no sleeve patch.
- 2026-12-24: ADR-0775: open garment edges faired along their chain and leather edges stood off the
  skin (the halter's V and cup edges are clean, no skin showing through); the necklace is draped
  under gravity with length constraints, so it hangs in a V to the pendant at the sternum instead of
  looping over the trapezius (`height_mm 60`). Crop top `neck 0.13 plunge 0.27`. Remaining, worst
  first: belts and straps vanish (no hardware); the jacket reads as a vest; fringe over the right
  eye; no sleeve patch; trousers out of frame.
- 2026-12-24: ADR-0776 metal hardware: buckles off-centre on the two bust belts and the hip belt,
  a slider on each shoulder strap; the trousers rise to `neck -0.06` with the hip belt at -0.085, and
  the comparison frames down to the hips (`dist 2.1 ty -0.3`). Remaining: the jacket reads as a
  vest; fringe over the right eye; no sleeve patch.
- 2026-12-24: Face-only harsh pass (ADR-0777). New review camera: `fov=9 dist=2.0 pitch=10 roll=-10
  yaw=14 exposure=0.5 keyrgb=1.3,1.4,1.6` (the old 24° lens enlarged forehead and nose). Fixed: the
  skin read orange because a late `look.warmth 0.55` overrode the tone, now 0.25; brows lower,
  straighter and denser (`height -0.8 arch -0.3 thickness 1.4 density 1.6`); glasses silver
  wire; fringe shortened to 0.8 with a centre-left part so both eyes show; `hair.shine 0.6`.
  Comparison: `docs/images/mimic/nova_face_2026-12-24.jpg`. Remaining, worst first: the face is
  wide and puffy with a blunt chin (photo: slim V taper, small pointed chin); the mouth pouts and
  the lips are orange-red and glossy (photo: dusty rose, slight smirk, defined cupid's bow); the
  nose tip is a soft blob with no highlight; the skin is matte with flushed cheeks; the eyes read
  sleepy (no double-lid crease, thin outer lash line); streaky hair cards on the crown.
- 2026-12-24: Face pass 2 (recipe only). `cheek_fullness` 1 to 0.3, `jaw_width -0.65 jaw_taper 0.5
  chin_width -0.4` (oval RMS 3.12 to 2.24 on the long-lens camera); lips `lip_color 0.38 0.12 0.12
  lipstick 0.75 gloss 0.15`, `upper_lip 0.35 mouth_width -0.25 mouth_corners 0.3`; `lid_fold 0.5`;
  `flush 0.15 blush 0.35`. Face reviews drop the recipe's `pose.*` lines (the head turn stacks on the
  review camera). Remaining: nose tip soft with no highlight; matte skin with no T-zone sheen; brows
  still sit high at the tail; streaky crown cards.
- 2026-12-24: ADR-0778 skin sheen: `look.sheen 0.6` puts soft highlights on the forehead, bridge,
  nose tip and cheekbone tops (the review tool now reflects a softbox around the key on skin).
  Remaining, worst first: the eyes are smaller and sleepier than the photo's large dark irises;
  brows still sit high at the tails; streaky crown cards; the nose is wider at the alae.
- 2026-12-24: Face pass 3 (recipe only): `eye_open 1`, `look.iris 0.05 0.035 0.028`. Long-lens
  RMS eyes 2.48 to 2.12, nose 2.38 to 1.67, oval 3.74 to 2.72 (lips 0.85 to 1.31). Remaining: lips
  sit slightly off, the brow tails high, streaky crown cards, nose wide at the alae.
- 2026-12-24: ADR-0779 review renderer: screen-space skin SSS (d'Eon six-Gaussian profile), dual
  GGX lobes, studio reflections on leather and glasses. ADR-0780 strand bundles: `hair.strands 1`
  turns the outer cards into thin ribbons; the fringe and outline now break into strands. Remaining:
  the crown silhouette is still too tall and spiky, gaze is down and away, lighting is not low-key.
- 2026-12-24: ADR-0781 `look.iris_size 1` with `face.eye_open 0.6`: the irises fill the lid opening
  like the photo; eyes RMS 2.27. Gaze toward the lens needs `eyeLookUp 0.15`, `eyeLookOut/In 0.3` in review.
- 2026-12-24: ADR-0782 review backdrop: defocused night city. Full-body critique next: the jacket
  reads as a catsuit (no open front, lapels or patch), the top is a vest, the belts are boxes, the waist is wide.
