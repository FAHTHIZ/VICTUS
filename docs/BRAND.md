# Brand

This page describes the Gamut name, mark, colours and how to use them. All brand files are plain SVG with no fonts, scripts or external images, and are licensed with the repository (Apache-2.0). They live in [`assets/brand/`](../assets/brand/).

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="../assets/brand/gamut-logo-dark.svg">
    <img src="../assets/brand/gamut-logo-light.svg" alt="Gamut logo" width="420">
  </picture>
</p>

## The mark

The mark is an abstract, faceted glass hexagonal cube with a luminous amber core: amber ribbons fold over each other around a dark central cavity, and the cube's glass facets catch the light around them. It contains no letters, initials or glyphs: the mark is a signature, not a letter. It is the sole identity mark for Gamut.

The owner-supplied logo sheet, [`docs/branding/GAMUT-LOGO-SHEET.png`](branding/GAMUT-LOGO-SHEET.png) (1536 x 1024), is the single source of truth. The mark is never redrawn or approximated: [`tools/brand/identity_mark.py`](../tools/brand/identity_mark.py) cuts every variant pixel for pixel from the sheet, then only resamples, pads to a square with clear space, or removes the background into an alpha channel. All other files that show the mark (logos, icons, favicons, the Studio start screen, the README hero, the website) embed those exact pixels.

<p align="center">
  <img src="../assets/brand/identity/gamut_identitymark_1024.png" alt="The Gamut identity mark on black" width="260">
  <img src="../assets/brand/identity/gamut_identitymark_whitebg.png" alt="The Gamut identity mark on white" width="260">
</p>

Usage rules from the sheet:

- Do not alter, recolour or add effects to the mark.
- Use the provided dark or light variant to suit the background.
- Keep clear space around the mark; place no text or objects inside it.
- Do not place the mark inside shapes or containers (the provided app icons are the only exception).
- Minimum digital size 16 px; 24 px recommended; 32 px and up ideal.

To refresh everything after the sheet changes:

```bash
python3 tools/brand/identity_mark.py      # cut the mark, variants, icons, favicons, Studio mark from the sheet
python3 tools/brand/gamut_mark.py --png   # logos, stacked logos, avatar, social preview, website og image
python3 tools/brand/sheets.py --png       # Vix sheets, Vix lockups, Studio splash, README hero
python3 tools/brand/embed_icon.py         # default window icon compiled into the player
```

## Identity files

These are the files listed on the sheet, in [`assets/brand/identity/`](../assets/brand/identity/):

| File | Use |
|---|---|
| [`gamut_identitymark_1024.png`](../assets/brand/identity/gamut_identitymark_1024.png), [`.webp`](../assets/brand/identity/gamut_identitymark_1024.webp), [`.svg`](../assets/brand/identity/gamut_identitymark_1024.svg) | Primary mark on black, 1024 x 1024. The SVG wraps the exact raster (no vector redraw) |
| [`gamut_identitymark_transparent.png`](../assets/brand/identity/gamut_identitymark_transparent.png) | Primary mark with alpha, for dark backgrounds |
| [`gamut_identitymark_whitebg.png`](../assets/brand/identity/gamut_identitymark_whitebg.png) | The sheet's light-background variant on white |
| [`gamut_identitymark_light_transparent.png`](../assets/brand/identity/gamut_identitymark_light_transparent.png) | Light-background variant with alpha, for light UIs |
| [`gamut_identitymark_native.png`](../assets/brand/identity/gamut_identitymark_native.png) | Primary mark at the sheet's native resolution (no resampling) |
| [`gamut_mark_mono_light.png`](../assets/brand/identity/gamut_mark_mono_light.png), [`gamut_mark_mono_dark.png`](../assets/brand/identity/gamut_mark_mono_dark.png), [`gamut_mark_amber_solid.png`](../assets/brand/identity/gamut_mark_amber_solid.png), [`gamut_mark_outline.png`](../assets/brand/identity/gamut_mark_outline.png) | Mono and special variants |
| [`gamut_app_icon_light.png`](../assets/brand/identity/gamut_app_icon_light.png), [`gamut_app_icon_dark.png`](../assets/brand/identity/gamut_app_icon_dark.png) | App icons: the mark on a white or ink rounded tile |

## Files

| File | Use |
|---|---|
| [`gamut-logo-light.svg`](../assets/brand/gamut-logo-light.svg) | Mark and wordmark for light backgrounds |
| [`gamut-logo-dark.svg`](../assets/brand/gamut-logo-dark.svg) | Mark and wordmark for dark backgrounds |
| [`gamut-mark.svg`](../assets/brand/gamut-mark.svg) | The mark on its own, transparent background |
| [`gamut-mark-flat.svg`](../assets/brand/gamut-mark-flat.svg) | The mark on its own (same pixels as `gamut-mark.svg`; kept for existing links) |
| [`gamut-mark-mono.svg`](../assets/brand/gamut-mark-mono.svg) | Mono light variant, for one-colour UI |
| [`gamut-mark-mono-light.svg`](../assets/brand/gamut-mark-mono-light.svg), [`gamut-mark-mono-dark.svg`](../assets/brand/gamut-mark-mono-dark.svg) | Mono light (paper) and mono dark (ink) variants |
| [`gamut-mark-amber-solid.svg`](../assets/brand/gamut-mark-amber-solid.svg) | Amber solid variant |
| [`gamut-mark-outline.svg`](../assets/brand/gamut-mark-outline.svg) | Outline variant |
| [`gamut-wordmark.svg`](../assets/brand/gamut-wordmark.svg) | The GAMUT wordmark on its own (uses `currentColor`) |
| [`gamut-icon-light.svg`](../assets/brand/gamut-icon-light.svg) | App icon on a white rounded square |
| [`gamut-icon.svg`](../assets/brand/gamut-icon.svg) | App icon: the mark on an ink rounded square |
| [`gamut-avatar.svg`](../assets/brand/gamut-avatar.svg) | Full-bleed square for avatars that get cropped to a circle (GitHub, social accounts) |
| [`favicon.svg`](../assets/brand/favicon.svg), [`favicon.ico`](../assets/brand/favicon.ico) | Browser tab icon: the dark app icon, so it reads on light and dark browser chrome |
| [`social-preview.svg`](../assets/brand/social-preview.svg), [`social-preview.png`](../assets/brand/social-preview.png) | 1280 x 640 repository social preview (also the website's `og.jpg`). Its text uses system sans fonts, so ship the PNG |
| [`gamut-logo-stacked-light.svg`](../assets/brand/gamut-logo-stacked-light.svg), [`gamut-logo-stacked-dark.svg`](../assets/brand/gamut-logo-stacked-dark.svg) | Stacked logo: the mark centred over the wordmark, for square spaces (stickers, title cards, booth panels) |
| [`gamut-vix-lockup-light.svg`](../assets/brand/gamut-vix-lockup-light.svg), [`gamut-vix-lockup-dark.svg`](../assets/brand/gamut-vix-lockup-dark.svg) | Vix beside the logo, separated by a rule. The only approved way to show Vix and the logo together |
| [`readme-hero.svg`](../assets/brand/readme-hero.svg) | README banner (1280 x 420): logo, one line of copy and Vix waving, on an ink panel so it reads in GitHub light and dark themes |
| [`studio-splash.svg`](../assets/brand/studio-splash.svg) | Gamut Studio splash (1280 x 720): logo, STUDIO, Vix building and a four-step loading bar. Studio does not show a splash yet; this is the artwork for it |
| [`vix/`](../assets/brand/vix/) | Vix, the mascot: views, poses, small variant, character sheet and do/don't panel (see below) |
| [`png/`](../assets/brand/png/) | Rendered PNGs: icon at 1024, 512 and 192 px, avatar at 512 px, Apple touch icon at 180 px, both logos, both stacked logos, both Vix lockups, the README hero, the Studio splash, Vix at 512 px, the small Vix at 64 px, the character sheet and the do/don't panel |

The same files are used by the website (`website/assets/img/gamut-mark.svg`, `gamut-mark.png`, `favicon.svg`, `og.jpg`), by the Studio start screen (`editor/data/brand/gamut_mark.png`, 256 px, embedded at build time), by the player's default window icon (`engine/player/src/gamut_icon_png.inc`) and by the Windows executables (`assets/brand/gamut.ico`). The scripts above write all of them.

Vix, the lockups, the splash and the README hero are generated by two scripts, so the character stays consistent across every file. Edit the scripts, not the SVGs, then re-render and copy Vix to the docs and the website:

```bash
python3 tools/brand/vix.py           # assets/brand/vix/*.svg (views, poses, small variant)
python3 tools/brand/sheets.py --png  # character sheet, do/don't, lockups, splash, README hero, and their PNGs
cp assets/brand/vix/vix.svg docs/images/brand/vix.svg
cp assets/brand/vix/vix.svg website/assets/img/vix.svg
```

`sheets.py --png` uses `rsvg-convert` (package `librsvg2-bin`) when it is installed and the `cairosvg` Python package otherwise; both give the same result for these files, which use no fonts or filters.

## Lockups

- Horizontal logo (`gamut-logo-*.svg`): the default, wherever there is width.
- Stacked logo (`gamut-logo-stacked-*.svg`): the mark centred over the wordmark. Use it where the space is square or taller than it is wide.
- Vix lockup (`gamut-vix-lockup-*.svg`): Vix on the left, a thin slate rule, then the horizontal logo. Vix and the mark never touch or overlap, and Vix never replaces the mark next to the wordmark.
- The clear space and minimum sizes below apply to every lockup.

## Wordmark

Write the name as Gamut in running text. The engine's editor is Gamut Studio.

The wordmark is drawn as paths, not set in a font. Its letters share one stroke width and cut their corners at 45 degrees, echoing the facets of the mark. Use GAMUT in capitals in the wordmark, headers and titles, and Gamut in running text. Use the provided files rather than typing the name in another typeface next to the mark.

## Clear space and size

- Keep clear space around the mark equal to a quarter of its height on every side; never place text or objects in that area.
- Smallest sizes: the mark at 16 px (minimum), 24 px recommended, 32 px or larger ideal; the full logo at 96 px wide.
- Below 24 px use `favicon.svg` or the app icon rather than the bare mark.
- Use the light logo on light backgrounds and the dark logo on dark ones. On photographs or busy backgrounds, use the app icon or place the logo on a solid ink panel.

## Colours

| Role | Name | Hex |
|---|---|---|
| Primary, the core and accents | Gamut amber | `#F7A33A` |
| Highlight face of the core | Light amber | `#FFC766` |
| Shadow faces of the core | Deep amber | `#D9661A` |
| Dark backgrounds, app icon | Ink | `#0A0B0D` |
| Raised surfaces on dark | Graphite | `#1A1C20` |
| Glass, borders | Slate glass | `#2B2D33` |
| Wordmark on light | Ink text | `#16181D` |
| Wordmark on dark, light backgrounds | Paper | `#F4F1EC` |

Gamut amber is the accent Studio uses (`kAccent` in `engine/ui/include/gamut/ui/style.hpp`), and Ink matches Studio's darkest surface, so the editor, the website and the logo read as one product. White text on Gamut amber is low contrast; use Ink text on amber.

## Vix, the mascot

<p align="center"><img src="../assets/brand/vix/vix.svg" alt="Vix, the Gamut mascot" width="200" /></p>

Vix is a small scout drone and the Gamut mascot. Its two fins are the two arms of the mark: four flat pixel steps on one side and the solid slab with its ember depth face on the other, so Vix always wears the V. Its body is a paper-white shell that narrows to a point, with an ink visor, one eye, a small antenna, four chest lights and a thruster plume. The name is short for the V in Gamut and sounds like the fox (vixen) the fins resemble.

Vix is a character, not the logo. Use Vix for illustrations, lessons, onboarding, empty states, error pages, release notes and merchandise. Use the mark wherever the product itself is identified: app icons, headers, favicons, social previews, the Studio start screen.

<p align="center"><img src="../assets/brand/png/vix-character-sheet.png" alt="Vix character sheet: front, three-quarter and side views, small sizes, six expressions and the palette" width="900" /></p>

### Files

| File | Use |
|---|---|
| [`vix/vix.svg`](../assets/brand/vix/vix.svg) | Vix, front view, neutral. The default illustration. Copies: `docs/images/brand/vix.svg`, `website/assets/img/vix.svg` |
| [`vix/vix-three-quarter.svg`](../assets/brand/vix/vix-three-quarter.svg), [`vix/vix-side.svg`](../assets/brand/vix/vix-side.svg) | Turnaround: three-quarter and side (profile, facing right) |
| [`vix/vix-happy.svg`](../assets/brand/vix/vix-happy.svg) | Happy: eye closed in a smile, hands up. Success, welcome, "your game runs" |
| [`vix/vix-thinking.svg`](../assets/brand/vix/vix-thinking.svg) | Thinking: eye glancing up, antenna bent, thought bubbles. Tips, hints, loading |
| [`vix/vix-building.svg`](../assets/brand/vix/vix-building.svg) | Building: focused eye, turning a bolt on a pixel block. Lessons, work in progress, export |
| [`vix/vix-sad.svg`](../assets/brand/vix/vix-sad.svg) | Sad: fins and antenna droop, one tear, weak thruster. Empty states, "nothing here yet" |
| [`vix/vix-error.svg`](../assets/brand/vix/vix-error.svg) | Error: orange X eye, one chest light, a puff of smoke. Crash reports, failed builds, 404 |
| [`vix/vix-celebrating.svg`](../assets/brand/vix/vix-celebrating.svg) | Celebrating: star eye, hands raised, pixel confetti. Releases, a finished lesson, first export |
| [`vix/vix-small.svg`](../assets/brand/vix/vix-small.svg) | Small variant for 16 to 64 px (see below) |
| [`vix/vix-character-sheet.svg`](../assets/brand/vix/vix-character-sheet.svg) | Character sheet: turnaround, small sizes, expressions, palette, rules |
| [`vix/vix-dos-and-donts.svg`](../assets/brand/vix/vix-dos-and-donts.svg) | Do and don't panel |

All Vix files are 512 x 512 (the sheets are larger), drawn by `tools/brand/vix.py` and `tools/brand/sheets.py`. They are plain SVG: no fonts (sheet labels are drawn as stroked paths), no scripts and no external images.

### Colours

Vix now uses the brand palette. It used to be cyan and violet, from before the current identity; that made it look like a different product next to the orange mark. The fins are Gamut orange with an Ember depth face, the shell is Paper shaded to a warm grey, and the outline and visor are Ink.

One colour is Vix's own: Signal cyan (`#5FE0F2`, with a near-white core `#E9FCFF`), used only for the eye, its glow, a tear and a few confetti pixels. A cool eye on a warm body reads as alive at a glance and keeps the eye the focus of every expression; it is the one thing kept from the original Vix. Do not use Signal cyan anywhere else in the identity.

| Part | Colour |
|---|---|
| Fins, chest lights, antenna tip, plume | Gamut orange `#F57A2E`, Ember `#9A3412` for the slab's depth face |
| Shell and hands | Paper `#F4F1EC` shading through `#E4DDD2` to `#C9BFB0` |
| Outline, visor | Ink `#131417` |
| Antenna stem core, wrench | Slate `#A3A9B5` (so they still read on Ink backgrounds) |
| Eye | Signal `#5FE0F2`, core `#E9FCFF` |

### Construction

- The fins are the mark's own paths, scaled 5.4 times on the 512 px canvas, centred on the body and tucked behind it. Do not redraw them, swap them or change the number of steps.
- The outline is Ink, 7 px at 512 px (scale it with the drawing). The small variant uses 16 px.
- One eye and no mouth: the eye shape, the fins, the antenna, the tilt and the thruster carry every emotion.
- The hands float, Rayman-style, and never attach to the body; they can hold tools.
- The four chest lights stand for the four ways to build. They can show progress (two lit while building) or trouble (one lit on error).
- Vix hovers: always give it a soft ground shadow and a plume, never legs.

### Small sizes

Use `vix-small.svg` from 16 to 64 px: it drops the antenna, hands, plume, chest lights and gradients, makes the body bigger relative to the fins, and doubles the outline. Above 64 px use the full Vix. Below 16 px, or as an app icon, use the mark, not Vix.

### Do and don't

<p align="center"><img src="../assets/brand/png/vix-dos-and-donts.png" alt="Vix do and don't panel" width="900" /></p>

Do:

- Put Vix on Paper, white or Ink, with room around it.
- Use the expressions to tell users how things are going: happy for success, thinking for hints, building for work in progress, sad for empty states, error for failures, celebrating for milestones.
- Pair Vix with the logo only through the Vix lockup, with the rule between them.
- Switch to the small variant below 64 px.

Don't:

- Recolour the fins: they are the mark.
- Add a second eye, a mouth, eyebrows, legs or arms.
- Stretch, squash or skew Vix; scale it evenly.
- Drop the Ink outline, or Vix disappears on dark backgrounds.
- Use Vix in place of the mark, next to the wordmark or as an app icon.
- Put Vix straight on photographs or busy backgrounds; use a solid Paper or Ink panel.

### 3D Vix

<p align="center"><img src="../library/characters/gamut_vix.png" alt="Vix rendered in 3D, hovering on its thruster" width="320" /></p>

Vix also ships as an animated 3D character in the Gamut Library (CC0, like every library asset): [`library/characters/gamut_vix.glb`](../library/characters/gamut_vix.glb), listed in the Studio Asset Store under Characters as "Vix (Gamut Mascot)". It is built from the same drawing as the 2D Vix, so the two stay in step: the shell is the 2D outline turned on a lathe, and the fins are the mark's polygons extruded, with the slab's depth face in Ember on its sides. Clips, sizes and rebuild commands are in the [library README](../library/README.md#characters) (ADR-0341).

The node tree, with every moving part on its own node so clips animate it without a skin:

```
Vix                      root, ground-contact pivot, faces +Z, clip metadata in extras.gamut
  Body                   shell and visor
    Eye                  emissive pill, scaled for blinks and squints
    Fin_Steps, Fin_Slab  the two arms of the mark, pivoted at their feet
    Antenna > Antenna_Tip
    Hand_R > Socket_Hand_R, Hand_L
    Light_1 .. Light_4   chest build lights
    Plume                thruster flame, scaled for thrust
    Socket_Head
```

Materials use the palette above. The 3D shell is glossy plastic with a clearcoat (`KHR_materials_clearcoat`); everything that glows is emissive (`KHR_materials_emissive_strength`), so it blooms in the engine.

| Material | Colour | Finish |
|---|---|---|
| `Vix_Shell` (shell, hands) | Paper `#F4F1EC` | Roughness 0.32, clearcoat 0.6 |
| `Vix_Visor` | Ink `#131417` | Roughness 0.08, full clearcoat |
| `Vix_Eye` | Signal `#5FE0F2` | Emissive, strength 6 |
| `Vix_Fin`, `Vix_Fin_Depth` | Gamut orange `#F57A2E`, Ember `#9A3412` | Roughness 0.38 with a light clearcoat; 0.45 |
| `Vix_Light`, `Vix_Tip` | Gamut orange | Emissive, strength 3 and 1.5 |
| `Vix_Graphite` (cuffs, antenna stem) | Graphite `#1C1E22` | Metallic 0.7, roughness 0.32 |
| `Vix_Plume` | Flame gradient, orange to near white | Emissive texture, strength 5 |

The ten clips map to the 2D expressions: `Idle_Hover` (front view), `Happy_Bounce` (happy), `Thinking`, `Sad_Droop` (sad), `Error_Shake` (error), `Celebrate` (celebrating), plus `Wave`, `Fly_Forward`, `Turn_Left` and `Turn_Right` for moving Vix around a scene. The 3D model has no Ink outline; on screen, light and the shell's shading separate it from the background. For flat artwork keep using the SVGs.

The [Hello Vix sample](../samples/hello_vix/README.md) is the shortest way to see it move: one scene with an animation controller that loops `Idle_Hover` and plays `Wave` and `Celebrate` on a key press (ADR-0342).

<p align="center"><img src="../library/characters/gamut_vix_clips.png" alt="One frame from each of the ten Vix clips" width="900" /></p>

