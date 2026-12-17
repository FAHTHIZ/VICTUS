# Brand

This page describes the VICTUS name, mark, colours and how to use them. All brand files are plain SVG with no fonts, scripts or external images, and are licensed with the repository (Apache-2.0). They live in [`assets/brand/`](../assets/brand/).

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="../assets/brand/victus-logo-dark.svg">
    <img src="../assets/brand/victus-logo-light.svg" alt="VICTUS logo" width="420">
  </picture>
</p>

## The mark

The mark is a V made of two different kinds of shape. The left arm is four flat, pixel-like steps; the right arm is a solid slab with visible depth. Flat 2D and solid 3D meet at the bottom of one letter, the way 2D and 3D share one runtime in the engine.

The four steps also stand for the four ways to build a game in VICTUS, from the first step to the last: Behaviours, visual scripting, Luau, and C++ with native plugins. Each step leads to the next without leaving the same V.

The mark is drawn on a 51 x 39 unit grid:

- Each step is 12 units wide and 9 units tall, and each step moves 4 units to the right.
- The slab is 12 units wide, mirrors the overall slope of the steps, and meets the last step at the bottom centre.
- The depth faces are offset by 3 units down and to the right.

Do not redraw, rotate, skew, outline or add effects to the mark, and do not change the number of steps.

## Files

| File | Use |
|---|---|
| [`victus-logo-light.svg`](../assets/brand/victus-logo-light.svg) | Mark and wordmark for light backgrounds |
| [`victus-logo-dark.svg`](../assets/brand/victus-logo-dark.svg) | Mark and wordmark for dark backgrounds |
| [`victus-mark.svg`](../assets/brand/victus-mark.svg) | The mark on its own, transparent background |
| [`victus-mark-mono.svg`](../assets/brand/victus-mark-mono.svg) | Single-colour mark (uses `currentColor`), for print, stamps and one-colour UI |
| [`victus-icon.svg`](../assets/brand/victus-icon.svg) | App icon: the mark on an ink rounded square |
| [`victus-avatar.svg`](../assets/brand/victus-avatar.svg) | Full-bleed square for avatars that get cropped to a circle (GitHub, social accounts) |
| [`favicon.svg`](../assets/brand/favicon.svg), [`favicon.ico`](../assets/brand/favicon.ico) | Browser tab icon; the mark is cropped tighter so the steps survive at 16 px |
| [`social-preview.svg`](../assets/brand/social-preview.svg), [`social-preview.png`](../assets/brand/social-preview.png) | 1280 x 640 repository social preview. Its text uses system sans fonts, so ship the PNG |
| [`png/`](../assets/brand/png/) | Rendered PNGs: icon at 1024, 512 and 192 px, avatar at 512 px, Apple touch icon at 180 px, and both logos |

The same files are used by the website (`website/assets/img/victus-mark.svg`, `website/assets/img/favicon.svg`, `website/assets/img/og.jpg`) and by the Studio start screen (`editor/data/brand/victus_mark.png`, embedded at build time). When the mark changes, re-render those copies from `assets/brand/`:

```bash
rsvg-convert -w 1280 -h 640 assets/brand/social-preview.svg -o assets/brand/social-preview.png
rsvg-convert -w 1024 assets/brand/victus-icon.svg -o assets/brand/png/victus-icon-1024.png
cp assets/brand/victus-mark.svg assets/brand/favicon.svg website/assets/img/
```

`editor/data/brand/victus_mark.png` is the mark rendered 150 px wide and centred on a transparent 160 x 160 canvas.

## Wordmark

Write the name as VICTUS, in capitals, in running text and in the wordmark. The engine's editor is VICTUS Studio.

The wordmark is drawn as paths, not set in a font. Its letters share one stroke width and cut their corners at 45 degrees, echoing the steps in the mark. Use the provided files rather than typing the name in another typeface next to the mark.

## Clear space and size

- Keep clear space around the logo equal to the height of one step (9 units on the mark's grid, about a quarter of the mark's height) on every side.
- Smallest sizes: the full logo at 96 px wide, the mark at 16 px tall, the app icon at 16 px.
- Below 24 px use `favicon.svg` or the app icon rather than the bare mark.
- Use the light logo on light backgrounds and the dark logo on dark ones. On photographs or busy backgrounds, use the app icon or place the logo on a solid ink panel.

## Colours

| Role | Name | Hex |
|---|---|---|
| Primary, the mark and accents | VICTUS orange | `#F57A2E` |
| Depth face of the mark | Ember | `#9A3412` |
| Bottom face of the mark | Deep ember | `#7C2D12` |
| Dark backgrounds, app icon | Ink | `#131417` |
| Raised surfaces on dark | Graphite | `#1C1E22` |
| Wordmark on light | Ink text | `#16181D` |
| Wordmark on dark, light backgrounds | Paper | `#F4F1EC` |
| Secondary text on dark | Slate | `#A3A9B5` |

VICTUS orange is the same accent Studio uses (`kAccent` in `engine/ui/include/victus/ui/style.hpp`), and Ink matches Studio's darkest surface, so the editor, the website and the logo read as one product. White text on VICTUS orange is low contrast; for orange buttons or badges with white text use Ember (`#C2410C` or darker), or use Ink text on orange.

## Vix, the mascot

<p align="center"><img src="images/brand/vix.svg" alt="Vix, the VICTUS mascot" width="160" /></p>

Vix is a small scout drone with a V-shaped body. Vix is a character, not the logo: use Vix for illustrations, lessons and friendly empty states, and use the mark wherever the product itself is identified (icons, headers, social previews, the Studio start screen).

- Source: [`images/brand/vix.svg`](images/brand/vix.svg) (512 x 512).
- Keep the proportions and the single eye. Minimum size: 32 px; below 64 px drop the antenna and side lights.
- Vix's cyan and violet predate the current palette and are kept for the character only.
