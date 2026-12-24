# MIMIC visual baseline

Status: acceptance target set by the owner on 2026-12-23. Not met.

The owner gave this image as the bar for MIMIC: "If my engine's MIMIC system can produce exact
results like this, or better than this, then we're chilling." Every MIMIC session works toward it.
A row below is ticked only with a render made by Gamut (the review tool or the engine renderer)
committed next to this file.

![Baseline reference](images/mimic/baseline_reference.jpg)

The reference is an AI-generated still image, so no engine can reproduce it pixel for pixel.
The target is matching quality: a Gamut character, built from MIMIC controls (no hand-made
meshes), posed and lit in a Gamut scene, that reads as the same character at the same fidelity.

## Where MIMIC stands (2026-12-23)

Closest attempt with existing controls (`mimic_look preset=slim_female slider=face_character:-1 hair=bob
groom=sweep:-1,fringe:0.7,layers:0.8,frizz:0.4,volume:0.5,frame:0.6 hair_rgb=0.02,0.02,0.025 tone=0.25 face=lower_lip:1,upper_lip:0.8`):

![Attempt 2026-12-23](images/mimic/baseline_attempt_2026-12-23.jpg)

Honest assessment: the engine cannot produce the baseline today. With the face character slider
(ADR-0639) the face reads feminine, but it is realistic, not stylised, and has no makeup or lid fold; the hair reads as a helmet with a straight
fringe, not a layered bob with wispy bangs, and the card edges show light fringing; there is no
makeup, jewellery, eyewear, clothing, hand pose or night lighting.

### Nova relic (2026-12-24)

The Nova relic (ADR-0674..0681), rendered with `mimic_look relic=nova pose=relic corr=0 bg=city light=portrait w=400 h=500 ss=2 dist=2.0 ty=-0.22 size=1024 exposure=0.55` (the lower exposure matches the photo's dim night light; the skin's hue already matched):

![Nova relic 2026-12-24](images/mimic/nova_relic_2026-12-24.jpg)

Compared with the reference: the outfit pieces (cropped moto jacket with notched lapels, patch and shoulder strap, halter top with straps to the choker, two buckled under-bust straps, low-rise pants and belt, fingerless glove, choker, chain, earring, glasses) and the hand-at-glasses pose are all there. The head is turned 14 degrees towards her right, as in the photo; with that turn the landmark likeness score (`tools/anatomy/fit/likeness.py`, head-and-hand framing) is 3.1% of the eye spacing (eyes 2.5, brows 1.3, nose 3.5, lips 1.7, oval 4.5), against 8.4% with the face square to the camera. The halter is a push-up (`detail.cleavage 1`, ADR-0680) whose V opens onto the cleavage. Her head is 15% larger than life (`head_size 1`, ADR-0681), as in the stylised reference. The render has soft key-light shadows (the fringe on the forehead, the top on the belly). Her bust sits 2.5 cm higher (`detail.bust_height 1`, ADR-0682), and her skin is a pale, cool porcelain (`look.tone 0.12`, `look.warmth 0.4`). The hair highlights break into fibres. The bob falls untucked over both temples to the jaw. The lenses are near-clear (alpha 0.05) so the smoky lids and grey-brown iris read through them. Still different: the halter cups merge into one smooth front instead of the reference's defined cleavage, and the waist is less stylised.

## Gap checklist

Each row: what the baseline shows, what MIMIC has, what is missing, and who owns it.

### Body and face (MIMIC, this session)
- [ ] Feminine stylised face: larger eyes, narrow jaw and chin, small nose, fuller lips, high
      cheekbones. Have: 21 face shapes (ADR-0629, 0631, 0636, 0679) and the face character slider
      (ADR-0639, 2026-12-23: a feminine face is now possible). Missing: lid fold and double-lid crease, larger eye-size range, stylisation
      controls beyond realistic MHR space, per-side controls.
- [ ] Slim athletic torso with visible abdominal definition and navel. Have: presets, sliders,
      measurement solve. Missing: muscle definition detail (normal map or displacement), navel detail
      review.
- [ ] Bust shape under a crop top. Have: bust girth. Missing: clothing interaction.
- [ ] Hand pose touching the hair. Have: seven pose presets, IK only in the animation module.
      Missing: a Creator pose editor with finger poses.

### Hair (MIMIC groom, ADR-0622, 0637, 0638)
- [ ] Layered jaw-length bob with wispy bangs, flyaways and strand separation. Have: Bob style,
      sweep -1 for bangs, fringe cut, layers, frizz, an outer layer and face framing (ADR-0640).
      Missing: a full temple in front of the ear, wispy tapered bang tips, clumping,
      flyaway strands, strand rendering (cards only), alpha fringing fix.
- [ ] Jet black hair with a soft blue-grey sheen. Have: RGB atlas, Kajiya-style review shading.
      Missing: dual-lobe specular tuned for black hair, engine hair shading match.

### Skin, eyes and makeup (MIMIC materials)
- [ ] Smooth, slightly glossy skin with soft subsurface. Have: baked albedo, ORM, AO, clearcoat and
      transmission profiles (ADR-0619). Missing: the engine skin profile on imported MIMIC skin, sheen.
- [ ] Makeup: eyeliner, eyeshadow, lipstick, blush, heavy lashes. Have: nothing. Missing: a makeup
      layer in the Look (colour, opacity, shape per zone), lash length and density controls.
- [ ] Eyes with glossy cornea and catchlights. Have: eyeballs, cornea part. Missing: cornea refraction.

### Accessories (missing system)
- [ ] Glasses with thin metal frame and lenses, earrings, choker with buckle, pendant necklace.
      Have: eight sockets on the skeleton. Missing: a head and neck accessory system (fitted to the
      MIMIC head measurements, skinned or socketed, with metal and glass materials).

### Clothing (wardrobe, branch `wip/mimic-wardrobe`, ADR-0660 reserved)
- [ ] Cropped leather biker jacket with collar, patch and zip; leather harness crop top with
      straps and buckles; belts with buckles; fingerless leather gloves. Have: the parked wardrobe
      prototype. Missing: leather material, hardware (buckles, rings, rivets), folds and wrinkles,
      layering and fit to any identity.

### Rendering (shared engine; interface request)
- [ ] Night city backdrop with bokeh, cool key, warm rim light, shallow depth of field, filmic
      grade. Owner: engine-renderer. MIMIC can only provide the character and a review scene.

## How to check progress

1. Build the review tool (`tools/anatomy/review/README.md`).
2. Render the attempt command above, update the face and groom values, and commit a new dated
   attempt image here when a row changes.
3. For engine renders use `gamut_mimic_gpu_tests` (ADR-0628) locally or on Kaggle (M10).
