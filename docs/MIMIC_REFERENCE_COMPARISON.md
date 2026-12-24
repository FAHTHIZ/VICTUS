# MIMIC body review against reference systems

> Author's note: This page compares MIMIC with the best human-body systems out there, and MIMIC
> mostly loses. That is the point: you can't fix a gap you won't write down.

A harsh, standing review of MIMIC's male and female bodies against the human-body systems artists
compare it with (MetaHuman, Daz Genesis 8/9, Character Creator, MHR), and against anatomy references.
It answers three questions: why MIMIC still looks worse, whether the vertex count is the cause, and
what is being done about each gap. Every comparison below uses published numbers with a URL. No
competitor mesh, texture or render is copied into this repository (see [Contributing](../CONTRIBUTING.md)); images here are
MIMIC's own renders.

Started 2026-12-23. Update the tables when a defect closes; keep the "still worse" column honest.

## Research log

| Date | Source | What it says | Licence / use |
|------|--------|--------------|---------------|
| 2026-12-23 | [Epic: MetaHuman LOD specifications](https://dev.epicgames.com/documentation/en-us/metahuman/platform-support-and-lod-specifications-for-metahumans) | LOD0 body about 30.5k vertices, head about 24k, 669 face blend shapes, 8 skin influences, pose correctives | Facts only |
| 2026-12-23 | [Epic community: MetaHuman living notebook](https://dev.epicgames.com/community/learning/tutorials/B3Yy/metahuman-living-notebook-ue5-6) | Body 60,816 triangles and head 48,004 triangles at LOD0 | Facts only |
| 2026-12-23 | [Daz forum: HD add-ons and subdivision levels](https://www.daz3d.com/forums/discussion/180391/guide-working-with-hd-addons-and-subdivision-levels) | Genesis 8 Female 16,556 vertices at base; 65,806 at SubD 1, 262,514 at SubD 2, 1,048,762 at SubD 3; HD detail is sculpted at SubD 3-4 | Facts only |
| 2026-12-23 | [Daz forum: Genesis 9 nipples](https://www.daz3d.com/forums/discussion/616136/genesis-9-nipples), [RenderHub forum](https://www.renderhub.com/forum/14368/why-is-genesis-9-so-bad) | Genesis 9 base about 25k vertices; the nipples and navel have no dedicated edge loops and rely on HD morphs, normal maps or geografts | User reports, not vendor data |
| 2026-12-23 | [Reallusion: CC avatar](https://www.reallusion.com/character-creator/cc-avatar.html), [CC5 manual](https://manual.reallusion.com/Character-Creator-5/Content/ENU/5.0/05-Character/CC3-Plus-Characters.htm) | CC3+ base 14,046 polygons (9,288 body); CC5 HD 70,732 at SubD 1 and 282,928 at SubD 2 | Facts only |
| 2026-12-23 | [three.ws MHR template notes](https://github.com/nirholas/three.ws/blob/main/docs/realism/mhr-template.md) | MHR LOD0 73,639 vertices | Facts only |
| 2026-12-23 | [Sanuki et al. via PMC, NAC reconstruction](https://pmc.ncbi.nlm.nih.gov/articles/PMC4115772/) | 600 breasts: mean areola 4 cm, nipple 1.3 cm wide, 0.9 cm projection | Facts only |
| 2026-12-23 | [Irigo et al., Gland Surgery](https://pmc.ncbi.nlm.nih.gov/articles/PMC5409895/) | Areola average 40 mm, clearly more pigmented than the breast skin, carrying areolar (Morgagni) tubercles | Facts only |
| 2026-12-23 | [PubMed 36404166](https://pubmed.ncbi.nlm.nih.gov/36404166/) | Visible Montgomery tubercles: 5.0 ± 5.2 per areola (0-25), independent of age, BMI and size | Facts only |
| 2026-12-23 | [Classic Human Anatomy in Motion](https://doctorlib.org/anatomy/classic-human-anatomy-motion/9.html) | Surface landmarks of the torso: inframammary crease, epigastric depression, linea alba furrow, navel position | Facts only |
| 2026-12-23 | [refimages: female anatomy reference](https://refimages.com/blog/female-anatomy-reference-for-artists) | Female landmarks artists check: rib cage, costal margin, ASIS dimples, greater trochanters | Facts only |
| 2026-12-24 | [Kreklau et al. 2018, BJOG](https://onlinelibrary.wiley.com/doi/full/10.1111/1471-0528.15387) | 657 women: labia majora about 80 mm, labia minora 42 mm long and 13-14 mm wide, glans 4.6 mm wide, clitoris-urethra 22.6 mm, introitus 27.9 mm, perineum 21.3 mm | Facts only |
| 2026-12-24 | [Lloyd et al. 2005, BJOG](https://obgyn.onlinelibrary.wiley.com/doi/full/10.1111/j.1471-0528.2004.00517.x) | 50 women: wide ranges (labia minora 20-100 mm long); genital skin darker than the surrounding skin in 41 | Facts only |
| 2026-12-23 | [Regensburg breast shape model (arXiv 2107.13463)](https://arxiv.org/pdf/2107.13463) | A statistical breast shape model from 3D scans; breast shape varies mainly by volume, ptosis and lateral spread | Facts only; no data used |

## Vertex counts: not the main reason

| System | Base (cage) mesh | What is rendered |
|--------|------------------|------------------|
| MIMIC | 27,989 skin vertices (with the toe, fingertip, navel and nipple refinements) | The same mesh, without subdivision |
| MetaHuman LOD0 | about 30.5k body + 24k head vertices ([Epic](https://dev.epicgames.com/documentation/en-us/metahuman/platform-support-and-lod-specifications-for-metahumans)) | LOD0 plus normal maps baked from scans and correctives |
| Genesis 8 Female | 16,556 vertices ([Daz forum](https://www.daz3d.com/forums/discussion/180391/guide-working-with-hd-addons-and-subdivision-levels)) | SubD 1-2 (65k-262k vertices), HD morphs sculpted at SubD 3-4 |
| Genesis 9 | about 25k vertices ([Daz forum](https://www.daz3d.com/forums/discussion/616136/genesis-9-nipples)) | Subdivided, HD morphs and normal maps |
| CC3+/CC5 | 14,046 polygons ([Reallusion](https://www.reallusion.com/character-creator/cc-avatar.html)) | CC5 HD: 70,732 at SubD 1 ([CC5 manual](https://manual.reallusion.com/Character-Creator-5/Content/ENU/5.0/05-Character/CC3-Plus-Characters.htm)) |

MIMIC's base mesh is as dense as, or denser than, everyone's cage. The gap is what is rendered on top
of the cage: the others subdivide it two to four times (about 65k-1M vertices), carry sculpted detail
at that level as HD morphs, and bake the rest into normal maps from scans. MIMIC renders its cage
directly, with procedural detail only. On the chest, the cage edges are about 1.5 cm long, so the
inframammary fold and the lower pole are drawn with three or four segments. That faceting is the
single most visible "low poly" symptom, and subdivision (not a denser cage) is the fix.

## Female body: region by region

Renders: `docs/images/mimic/foundation/review_female_turn.jpg` (average female, front, three-quarter,
side, back; 2026-12-23, before ADR-0652).

| Region | Still worse than the references | Cause | Status |
|--------|--------------------------------|-------|--------|
| Nipple-areola | The areola had no pigment, so the nipple read as a skin tag on a bare mound; a ridge ran from each nipple down to the fold | No pigment in the bake; the bust's distance gate trimmed the mound off one line of edges | **Fixed (ADR-0652)**: pigmented areola with a soft irregular border, 3-9 tubercles, nipple wrinkles; ridge gone (52-58° to 27-28°) ([areola.jpg](images/mimic/foundation/areola.jpg)) |
| Inframammary fold | A hard, blotchy ledge with visible facets instead of a soft crease that rolls under | 1.5 cm cage edges; the convex lower-pole profile ends with an infinite slope | Open: local refinement of the fold, or render subdivision (D8, D12) |
| Breast form | Reads as a dome attached to the chest; little upper-pole fullness into the axilla, no lateral tail, no ptosis or firmness control | One parametric mound per side | Partly fixed (ADR-0657): Breast ptosis slider ([ptosis.jpg](images/mimic/foundation/ptosis.jpg)); open: firmness, lateral fullness |
| Rib cage and abdomen | No costal margin, no epigastric hollow, no linea alba furrow; the torso is a smooth tube | Scan-mean averaging (D2) | Partly fixed (ADR-0654): costal margin, epigastric hollow and linea alba at 2-4 mm, faded by fat; still subtle |
| Waist and hips | Weak waist taper from the front; no ASIS dimples or iliac crest | Same | Partly fixed (ADR-0654): ASIS and inguinal groove; the waist taper is unchanged |
| Back | Flat sheet: the spinal furrow, scapulae and Venus dimples barely read under the default light | ADR-0645 features are 2-5 mm, too weak for a female soft-tissue layer | Partly fixed (ADR-0655): spinal furrow 4-7 mm, scapulae and dimples deeper; still soft under frontal light ([back_landmarks.jpg](images/mimic/foundation/back_landmarks.jpg)) |
| Buttocks | No intergluteal cleft depth, no gluteal fold; the buttocks merge into the thighs | MHR's surface; D9 scope | Partly fixed (ADR-0654, ADR-0656): a rounded lower cheek (up to 9 mm) and a fold that fat does not hide; no overhang, size or lift control ([buttocks.jpg](images/mimic/foundation/buttocks.jpg)) |
| External genitalia | A smooth, featureless groin (no labia, cleft, hood or anal verge) where Daz Genesis 8/9 and Character Creator offer anatomical add-ons with their own geometry, textures and morphs (MetaHuman ships none) | MHR's 15-50 mm groin edges; D9 scope | Partly fixed (ADR-0790): opt-in, adults only: refined to 0.6-10 mm edges and sculpted to published adult dimensions ([Kreklau 2018](https://onlinelibrary.wiley.com/doi/full/10.1111/1471-0528.15387), [Lloyd 2005](https://obgyn.onlinelibrary.wiley.com/doi/full/10.1111/j.1471-0528.2004.00517.x)) with pigment and mucosa in the bake. Still behind the add-ons: one parametric layout (no scan-based variation or HD sculpt), no pubic hair, no pose morphs, no internal geometry |
| Skin shading | An orange fringe on every silhouette from the back | Subsurface wrap in the review renderer | Open: check against the engine's skin shader |

## Male body: region by region

Renders: `docs/images/mimic/foundation/review_male_turn.jpg` (average male, same views).

| Region | Still worse than the references | Cause | Status |
|--------|--------------------------------|-------|--------|
| Chest | No pectoral mass or lower pectoral edge; the nipples are dots on a flat plane | Scan mean; no male chest sculpt | Partly fixed (ADR-0654): lower pectoral border and sternal furrow; still far from a sculpted pectoral |
| Abdomen | Soft and featureless; no rectus sheath, tendinous intersections or linea alba, even on the athletic preset | Same | Partly fixed (ADR-0654, ADR-0658): linea alba, linea semilunaris and three tendinous intersections, faded by fat ([abdomen.jpg](images/mimic/foundation/abdomen.jpg)); no oblique or serratus detail |
| Shoulders and arms | Tubular arms; the deltoid, biceps and triceps do not separate | Same | Open: D2 |
| Back | As for the female | Same | Open |
| Areola | Now pigmented, smaller and oval (ADR-0652) | | Fixed |

## Order of work

1. ADR-0652: areola pigment and the bust ridge (done).
2. The inframammary fold and chest faceting. Local refinement was tried and rejected (ADR-0653): it
   exposed 1-3 mm undulations in the bust's vertices. Fair the bust result first, then refine or
   subdivide.
3. D2 torso landmarks (done in part, ADR-0654): costal margin, linea alba, epigastric hollow, ASIS and iliac crest, pectoral
   edge, all faded by body fat.
4. Buttocks: gluteal fold and cleft depth.
5. D12: firmness, ptosis and lateral fullness controls.
