# Brand

> Author's note: The logo has a specific shape, specific colours and specific feelings about being
> stretched. This page lists all three.

This page describes the Gamut name, identity mark, colours and how to use them. The identity mark is the only brand character: Gamut has no mascot. Brand files are licensed with the repository (Apache-2.0). They live in [`assets/brand/`](../assets/brand/).

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="../assets/brand/gamut-logo-dark.svg">
    <img src="../assets/brand/gamut-logo-light.svg" alt="Gamut logo" width="420">
  </picture>
</p>

## The mark

The mark is an abstract, faceted glass hexagonal cube with a luminous amber core: amber ribbons fold over each other around a dark central cavity, and the cube's glass facets catch the light around them. It contains no letters, initials or glyphs: the mark is a signature, not a letter. It is the sole identity mark for Gamut.

The original logo sheet, [`assets/brand/source/GAMUT-LOGO-SHEET.png`](../assets/brand/source/GAMUT-LOGO-SHEET.png) (1536 x 1024), is the single source of truth. The mark is never redrawn or approximated: [`tools/brand/identity_mark.py`](../tools/brand/identity_mark.py) cuts every variant pixel for pixel from the sheet, then only resamples, pads to a square with clear space, or removes the background into an alpha channel. All other files that show the mark (logos, icons, favicons, the Studio start screen, the README) embed those exact pixels.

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
python3 tools/brand/sheets.py --png       # README hero, Studio splash, game splash
python3 tools/brand/embed_icon.py         # default window icon compiled into the player
```

## Mascot

Hexo is Gamut's mascot: a small robot whose head is the mark's amber hexagon, with cyan eyes and
a cyan hex core (the accent colour of the Foundry showcase). Use it for community material, docs
illustrations, stickers and empty states; the mark stays the logo. Files in
[`assets/brand/mascot/`](../assets/brand/mascot/) at 1024, 512, 256 and 128 px, transparent.

<p align="center"><img src="../assets/brand/mascot/hexo-256.png" width="160" alt="Hexo, the Gamut mascot"></p>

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
| [`readme-hero.svg`](../assets/brand/readme-hero.svg), [`png/readme-hero.png`](../assets/brand/png/readme-hero.png) | README banner (1280 x 520), after the sheet's Engine About Screen: the mark large, GAMUT and REAL-TIME 3D ENGINE, on an ink panel so it reads in GitHub light and dark themes |
| [`studio-splash.svg`](../assets/brand/studio-splash.svg) | Gamut Studio splash (1280 x 720), after the sheet's Studio Splash: the mark centred over GAMUT STUDIO and a four-step loading bar |
| [`game-splash.svg`](../assets/brand/game-splash.svg) | Startup card for exported games (1280 x 720), after the sheet's Game Splash: the mark over MADE WITH GAMUT |
| [`png/`](../assets/brand/png/) | Rendered PNGs: the mark at 1024, 512 and 256 px, icon at 1024, 512 and 192 px, avatar at 512 px, Apple touch icon at 180 px, both logos, both stacked logos, the README hero, the Studio splash and the game splash |

The same files are used by the website (`website/assets/img/gamut-mark.svg`, `gamut-mark.png`, `favicon.svg`, `og.jpg`), by the Studio start screen (`editor/data/brand/gamut_mark.png`, 256 px, embedded at build time), by the player's default window icon (`engine/player/src/gamut_icon_png.inc`) and by the Windows executables (`assets/brand/gamut.ico`). The scripts above write all of them.

`sheets.py --png` and `gamut_mark.py --png` use `rsvg-convert` (package `librsvg2-bin`).

## Lockups

- Horizontal logo (`gamut-logo-*.svg`): the default, wherever there is width.
- Stacked logo (`gamut-logo-stacked-*.svg`): the mark centred over the wordmark. Use it where the space is square or taller than it is wide.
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

Gamut amber is the accent Studio uses (`kAccent` in `engine/ui/include/gamut/ui/style.hpp`, with light and deep amber as its hover and pressed states since ADR-1141), and Ink is the text colour on amber fills (`kTextOnAccent`), so the editor, the website and the logo read as one product. Studio's darkest surface is `#0E0F12`, one step above Ink, so the app icon still stands out on it. In Studio, amber marks only the primary action of a panel, keyboard focus, the selection and the active tab; check marks and sliders stay neutral. White text on Gamut amber is low contrast; use Ink text on amber.

Gamut has no mascot. The identity mark is the sole visual identity; do not add characters or other symbols next to it.
