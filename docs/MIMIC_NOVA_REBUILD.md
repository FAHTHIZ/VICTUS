# MIMIC Nova rebuild: harsh critique, research and plan

Status: in progress (started 2026-12-24). This document replaces the "it's getting there" framing of
[MIMIC_REFERENCE_COMPARISON](MIMIC_REFERENCE_COMPARISON.md) with a blunt audit. The goal is not one
better Nova. The goal is a body, face, garment and hair pipeline in which a user can build a character
at the reference's level of detail. Nova is the test case.

Reference: `docs/images/mimic/baseline_reference.jpg`. Starting point: `docs/images/mimic/nova_relic_2026-12-24.jpg`.

## Verdict

Side by side, Nova at e1e45773 does not read as the reference character. Someone shown both would not
say they are the same person, the same outfit or the same art style. Every layer fails, and the
failures stack: a weak body makes the garments wrong, wrong garments hide nothing, and the render
flattens what is left.

## Body (clay render, outfit and hair hidden)

![Nova clay body before the rebuild: front, three-quarter, side](images/mimic/nova_rebuild_clay_before.jpg)

- The breasts are pointed cones on a flat chest. In profile the mound leaves the chest at a hard
  angle, rises in a straight line and ends in a tip. A real breast, and the reference, is a rounded
  volume: a full lower pole sitting on an inframammary fold, a sloped or full upper pole, and a wide
  base reaching to the mid-axillary line. The current shape is a height field pushed along +Z from a
  small footprint, so it can only make bumps, not volumes.
- Dark smudges sit on the inner breast in the clay render. The baked occlusion and the shape disagree.
- The ribcage is a straight tube. There is no taper from the ribcage to the natural waist, so the
  hourglass in the reference (narrow waist, flare to the hip) is missing.
- The shoulders are narrow and sloping. The recipe narrows them further (`proportion.shoulder_width`
  negative, `slider.shoulder_width -2`), and the arms are thinned hard (`upper_arm -7`, `forearm -16`).
  The result is a small, childlike upper body over heavy hips and thighs.
- No abdominal definition. The reference shows a soft linea alba groove, a slight rectus outline and
  oblique shadow above the low-rise waistband.
- Faceting: the mesh is MHR LOD1-derived (about 28k skin vertices) rendered without subdivision.
  Curved silhouettes (breast, shoulder, hip) show polygon edges.

## Face

- The face is a realistic adult MHR scan face. The reference is semi-real anime: large eyes (about
  0.19-0.20 of face width each), a tiny narrow nose with a soft tip, a short philtrum, a short lower
  face and a V-shaped jaw ending in a small pointed chin.
- Nova's nose is broad and bulbous, the philtrum is long, the eyes are small and deep, and the lower
  face is heavy. The face-shape controls are symmetric and several are at their limits, so the
  current control set cannot reach the target at all.
- The lids lack the heavy upper lash line and the visible double-lid crease that carry anime eyes.

## Clothing

- Every garment is an offset shell of the skin. That is painted-on clothing: zero ease, no folds,
  no thickness at edges, and it follows every skin dent.
- The halter top has no cups. In the reference the cups are structured, bridge across the cleavage
  with a V neckline and sit on two buckled under-bust straps. Here the top merges into one dark mass.
- The jacket has no lapels, collar stand or volume. It reads as a black skin suit on the arms.
- Buckles are flat decals floating on the surface with no strap passing through them.
- The waistband sits above a flat, featureless belly. There are no belt loops, belt or stitching.

## Hair

- The bob is made of chunky shard cards. The silhouette is spiky and noisy instead of the reference's
  soft, rounded mass with thin, tapered clumps at the ends.
- The bangs are separate thick spikes instead of fine wisps over the brow.
- Alpha fringing and grey-blue patches make black hair look like painted plastic.

## Rendering

- Heavy aliasing at silhouettes (glasses, hair, jacket edge).
- Skin is wrap-diffuse: no light bleeding through ears or soft terminator, so skin looks like matte paint.
- Leather has no grain, no creases and no clearcoat lobe; it reads as wet rubber.

## Research

### Base mesh and subdivision

- Character Creator 5's HD base keeps a game-resolution cage and adds subdivision levels with HD
  morphs for the sculpted detail ([Reallusion CC5 HD base](https://www.reallusion.com/character-creator/hd-character-base.html),
  [CC5 to UE5.7 build](https://magazine.reallusion.com/2025/12/04/building-a-custom-vampire-character-from-scratch-with-cc5-and-unreal-engine-5-7/672375890/)).
- Catmull-Clark subdivision gives a smooth limit surface from a quad cage, with creases for hard
  edges ([OpenSubdiv: subdivision surfaces](https://opensubdiv.org/docs/subdivision_surfaces.html),
  [OpenSubdiv intro](https://opensubdiv.org/docs/intro.html)), and can run adaptively on the GPU
  ([adaptive Catmull-Clark with compute tessellation](https://filmicworlds.com/blog/adaptive-catmull-clark-subdivision-with-compute-tessellation/)).
- Consequence for MIMIC: smooth the curved silhouettes with subdivision (or Loop on triangles) after
  shaping, and author big forms as volumes, not as per-vertex height fields.

### Breast form

- Big soft-tissue forms should be modelled as volumes (an ellipsoid or teardrop sitting on the chest)
  and merged into the chest surface with a smooth union. The fold appears where the volume meets the
  chest, and the upper pole blends with a wider radius. This is how sculptors block forms and what
  implicit-surface blending does; it cannot make cones.

### Anime / semi-real face proportions

- VTube Pro's face guide gives working numbers: eye line near 0.50 of head height for realistic anime,
  eye width about 0.19 of face width, the mouth about 0.66 of the way from eye line to chin, a short
  lower face, the lash line drawn heaviest, a double-lid crease 25-40 % of eye height above the lash
  line and a lid shadow on the sclera ([VTube Pro face creation](https://github.com/vtubepro/VTube-Pro-Public/blob/main/docs/FACE_CREATION.md)).

### Skin

- Separable subsurface scattering blurs irradiance in screen space with a skin profile
  ([Jimenez et al. 2015](https://www.cg.tuwien.ac.at/research/publications/2015/Jimenez_SSS_2015/Jimenez_SSS_2015-paper.pdf));
  pre-integrated skin gets most of the look from a curvature-indexed diffuse falloff
  ([MJP, an introduction to real-time subsurface scattering](https://therealmjp.github.io/posts/sss-intro/)).

### Leather

- Smooth black top-grain leather: roughness about 0.35-0.52, a clearcoat of 0.5-0.8, a fine grain
  normal at 0.15-0.3 strength, plus macro creases at bends ([normalmap.ai leather textures](https://normalmap.ai/learn/leather-texture-seamless/),
  [normalmap.ai leather normal maps](https://normalmap.ai/learn/leather-normal-map-pbr-guide/)).

### Garments

- Garments need ease and thickness: about 5-10 mm for fitted tops, 10-20 mm for jackets, and leather
  is 5-10 mm thick at hems and lapels ([Blender clothing skill notes](https://raw.githubusercontent.com/EL4CTEO/blender-skills/main/skills/blender-clothing/SKILL.md)).
- Layered garments are fitted inner to outer, each against the union of the body and the layers
  below it, with skin weights transferred from the body ([progressive layered draping, arXiv 2504.17614](https://arxiv.org/html/2504.17614v1));
  Character Creator conforms clothing the same way ([Reallusion conforming clothing](https://manual.reallusion.com/Character-Creator-4/Content/ENU/4.0/08_Cloth/Conforming_Clothing.htm)).
- A structured cup bridges the cleavage instead of following the skin into it: the garment surface is
  the convex hull of the body across the gap, not an offset of it.

### Hair

- Production real-time hair uses strands with a Marschner-style R/TT/TRT shading model and dual
  scattering for multiple scattering in dark hair ([Frostbite strand hair, SIGGRAPH 2019](https://advances.realtimerendering.com/s2019/hair_presentation_final.pdf),
  [dual scattering approximation](https://dl.acm.org/doi/10.1145/1399504.1360631)). For cards, the
  silhouette must come from clumps that taper to thin tips, not from wide flat shards.

## Plan (body first)

Each step is a focused commit to `main` with a before/after render and a test.

1. Breast as a volume: replace the height-field mound with an ellipsoid/teardrop volume merged into
   the chest by smooth union (round lower pole, real fold, full upper pole, wide base).
2. Torso shape: ribcage-to-waist taper and broader, squarer shoulders; retune Nova's recipe arms.
3. Smoothing: subdivide or Laplacian-smooth the curved torso so silhouettes stop faceting.
4. Abdomen: linea alba and soft rectus outline.
5. Face: anime/semi-real shaping controls (eye scale, nose width and length, philtrum, lower face, jaw V).
6. Garments: cups that bridge the cleavage with thickness; jacket with ease, collar and lapels;
   buckles with straps through them.
7. Hair: tapered clumps, thin bangs.
8. Render: pre-integrated skin, anti-aliasing, leather clearcoat and grain.

Progress is logged below with the commit that did each step.

## Log

- (this document) critique and research.
- ADR-0685, breast as a volume: ellipsoid-cap poles, a base that widens with volume, and cleavage and
  bust height that lift the whole mound (their peaked fields had drawn it into a cone). The landmark
  pass now measures fat on the torso before the bust, so breast volume no longer fades the back's
  landmarks. Measured at bust 0.5: the upper pole holds 0.78 of the apex projection 5 cm above it.

  ![Nova clay body after ADR-0685: front, three-quarter, side](images/mimic/nova_rebuild_clay_breast_volume.jpg)

  Still wrong: the inner faces of the breasts are flat where cleavage pushes them together, the
  chest is faceted, and the skin-offset jacket's lapel edge is now ragged over the fuller upper pole.
  The garment rebuild (plan step 6) replaces that edge.
- ADR-0686, face stylization: four "Stylize" face shapes (nose size, lower face length, V jaw, eye
  scale). The anatomical shapes are a few millimetres each, so no recipe could reach the reference's
  small nose, large eyes and short tapered lower face. Nova now uses them: nose tip 7.8 mm back,
  chin 7.4 mm higher, jaw 7.5 mm narrower per side, eyeballs 20 % larger. Top: before; bottom: after
  (reference | Nova | clay).

  ![Nova face before and after ADR-0686](images/mimic/nova_rebuild_face_stylize.jpg)

  Still wrong: the shrunken nose leaves a pinched bridge with grooves on either side; the lips are
  still too full and too red; the lash line is thin, so the eyes read small next to the reference's
  heavy upper lid line; the alae barely narrow. The hair (separate strands, ragged ends) is now the
  worst part of the portrait.
- 2026-12-24, ADR-0687: chest refinement. Root cause of the faceted bust and the saw-tooth jacket
  and cup edges: the bust stretches MHR's 15-36 mm chest triangles to 50-77 mm. Two midpoint passes
  over the front torso and breasts bring Nova's breast edges to p95 11.6 mm, longest 30.6 mm
  (skin 27,989 to 31,400 vertices); load and contact-pass speedups keep `generate()` at 44-48 ms.
  Harsh verdict on the clay close-up (images/mimic/nova_rebuild_chest_refined.jpg): the silhouette
  is smooth now, but the breasts still read conical with a hard inframammary crease, and the
  dark red shading patches in the cleavage and under the bust are still there; those are next.
