#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Extracts the official Gamut identity mark, pixel for pixel, from the owner's brand sheet.

The brand sheet (assets/brand/source/GAMUT-LOGO-SHEET.png, 1536x1024) is the single source of truth
for the Gamut identity. This tool never redraws the mark: every output is cut directly from the
sheet's artwork and only resampled, padded or alpha-unpremultiplied. Re-run it whenever the sheet
changes:

    python3 tools/brand/identity_mark.py

Outputs (assets/brand/identity/):
    gamut_identitymark_1024.png         primary mark on the sheet's black, 1024x1024
    gamut_identitymark_1024.webp        same, WebP
    gamut_identitymark_1024.svg         SVG wrapper around the exact raster (no vector redraw)
    gamut_identitymark_transparent.png  primary mark with alpha (black unpremultiplied out)
    gamut_identitymark_whitebg.png      the sheet's light-background variant, 1024x1024
    gamut_identitymark_light_transparent.png   that variant with alpha (for light UIs)
    gamut_identitymark_native.png       primary mark at the sheet's native resolution
    gamut_mark_mono_light.png, gamut_mark_mono_dark.png,
    gamut_mark_amber_solid.png, gamut_mark_outline.png   special variants (transparent)
    gamut_app_icon_light.png, gamut_app_icon_dark.png    app-icon tiles from the sheet

It then refreshes every derived file that shows the mark (PNG exports, editor start screen,
window/executable icons, favicons, website) so the whole repository uses the exact mark.
"""
from __future__ import annotations

import base64
import io
import pathlib
import sys

import numpy as np
from PIL import Image, ImageFilter

ROOT = pathlib.Path(__file__).resolve().parents[2]
SHEET = ROOT / "assets/brand/source/GAMUT-LOGO-SHEET.png"
OUT = ROOT / "assets/brand/identity"
PNG = ROOT / "assets/brand/png"
SHEET_SIZE = (1536, 1024)

# Search windows on the 1536x1024 sheet (x0, y0, x1, y1); the tight box is found inside each.
PRIMARY = (60, 296, 500, 683)          # "PRIMARY LOGO (IDENTITY MARK)"
LIGHT_1024 = (560, 555, 705, 700)      # "USAGE ON LIGHT BACKGROUNDS", 1024px column
MONO = {                               # "MONO & SPECIAL VARIANTS"
    "mono_light": (950, 893, 1050, 992),
    "mono_dark": (1098, 893, 1196, 992),
    "amber_solid": (1247, 893, 1336, 992),
    "outline": (1385, 893, 1478, 992),
}


def load_sheet() -> np.ndarray:
    im = Image.open(SHEET).convert("RGB")
    if im.size != SHEET_SIZE:
        sys.exit(f"{SHEET} must be the full-resolution {SHEET_SIZE} sheet, got {im.size}")
    return np.asarray(im)


def tight(a: np.ndarray, box, mask_fn, pad: int = 0):
    x0, y0, x1, y1 = box
    region = a[y0:y1, x0:x1].astype(int)
    ys, xs = np.where(mask_fn(region))
    return (x0 + xs.min() - pad, y0 + ys.min() - pad, x0 + xs.max() + 1 + pad, y0 + ys.max() + 1 + pad)


def square(img: Image.Image, bg, margin: float) -> Image.Image:
    """Centres img on a square canvas; margin is the clear space as a fraction of the side."""
    w, h = img.size
    side = int(round(max(w, h) / (1.0 - 2.0 * margin)))
    canvas = Image.new(img.mode, (side, side), bg)
    canvas.paste(img, ((side - w) // 2, (side - h) // 2))
    return canvas


def upscale(img: Image.Image, size: int) -> Image.Image:
    big = img.resize((size, size), Image.LANCZOS)
    # A light unsharp mask restores the edge contrast the 2-3x resample softens; no recolouring.
    return big.filter(ImageFilter.UnsharpMask(radius=1.6, percent=60, threshold=2))


def unpremultiply_black(rgb: Image.Image) -> Image.Image:
    """Inverts 'composited over black': alpha = max channel, colour = rgb / alpha."""
    a = np.asarray(rgb.convert("RGB")).astype(np.float32) / 255.0
    alpha = a.max(axis=2)
    alpha = np.clip((alpha - 0.02) / 0.98, 0.0, 1.0)  # the sheet's black has a little noise
    safe = np.maximum(alpha, 1e-4)[..., None]
    col = np.clip(a / safe, 0.0, 1.0)
    out = np.dstack([col, alpha]) * 255.0
    return Image.fromarray(out.round().astype(np.uint8), "RGBA")


def unpremultiply_white(rgb: Image.Image) -> Image.Image:
    """Inverts 'composited over white': alpha = 1 - min channel, colour = (rgb - (1 - alpha)) / alpha."""
    a = np.asarray(rgb.convert("RGB")).astype(np.float32) / 255.0
    alpha = np.clip(((1.0 - a.min(axis=2)) - 0.02) / 0.98, 0.0, 1.0)
    safe = np.maximum(alpha, 1e-4)[..., None]
    col = np.clip((a - (1.0 - alpha[..., None])) / safe, 0.0, 1.0)
    out = np.dstack([col, alpha]) * 255.0
    return Image.fromarray(out.round().astype(np.uint8), "RGBA")


def svg_wrap(img: Image.Image, title: str) -> str:
    buf = io.BytesIO()
    img.save(buf, "PNG", optimize=True)
    data = base64.b64encode(buf.getvalue()).decode()
    w, h = img.size
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}" '
            f'role="img" aria-label="{title}"><title>{title}</title>'
            f'<image width="{w}" height="{h}" href="data:image/png;base64,{data}"/></svg>\n')


def main() -> None:
    a = load_sheet()
    sheet = Image.fromarray(a)
    OUT.mkdir(parents=True, exist_ok=True)
    PNG.mkdir(parents=True, exist_ok=True)

    # Primary mark: everything brighter than the sheet's black inside the panel.
    box = tight(a, PRIMARY, lambda r: r.max(axis=2) > 30, pad=6)
    native = sheet.crop(box)
    # Kill the rest of the panel (labels, rules) so only the mark sits on pure black.
    native_sq = square(native, (0, 0, 0), 0.06)
    native_sq.save(OUT / "gamut_identitymark_native.png", optimize=True)
    mark1024 = upscale(native_sq, 1024)
    mark1024.save(OUT / "gamut_identitymark_1024.png", optimize=True)
    mark1024.save(OUT / "gamut_identitymark_1024.webp", quality=95, method=6)
    (OUT / "gamut_identitymark_1024.svg").write_text(svg_wrap(mark1024.resize((512, 512), Image.LANCZOS), "Gamut"))
    transparent = unpremultiply_black(mark1024)
    transparent.save(OUT / "gamut_identitymark_transparent.png", optimize=True)

    # Light-background variant: the sheet's own artwork on white.
    lbox = tight(a, LIGHT_1024, lambda r: r.min(axis=2) < 235, pad=6)
    lc = np.asarray(sheet.crop(lbox)).copy()
    lc[lc.min(axis=2) > 228] = 255  # the panel's off-white paper -> pure white, so tiles show no box
    light = square(Image.fromarray(lc), (255, 255, 255), 0.06)
    light1024 = upscale(light, 1024)
    light1024.save(OUT / "gamut_identitymark_whitebg.png", optimize=True)
    unpremultiply_white(light1024).save(OUT / "gamut_identitymark_light_transparent.png", optimize=True)

    # Special variants (drawn on black on the sheet): cut, unpremultiply, square.
    for name, wbox in MONO.items():
        vbox = tight(a, wbox, lambda r: r.max(axis=2) > 40, pad=4)
        crop = square(sheet.crop(vbox), (0, 0, 0), 0.04)
        unpremultiply_black(upscale(crop, 512)).save(OUT / f"gamut_mark_{name}.png", optimize=True)

    # App icon tiles, as on the sheet ("App Icon (Light)" / "App Icon (Dark)"): the exact mark,
    # at full resolution, centred on a rounded tile. The sheet's own tiles are only ~90px, so the
    # tile is rebuilt around the high-resolution mark rather than upscaled from them.
    from PIL import ImageDraw
    whitebg = Image.open(OUT / "gamut_identitymark_whitebg.png").convert("RGB")
    for name, art, tile_rgb in (("light", whitebg, (255, 255, 255)), ("dark", mark1024, (10, 11, 13))):
        tile = Image.new("RGB", (1024, 1024), tile_rgb)
        inner = art.resize((860, 860), Image.LANCZOS)
        if name == "dark":
            tile.paste(Image.new("RGB", (860, 860), tile_rgb), (82, 82))
            tile.paste(unpremultiply_black(inner), (82, 82), unpremultiply_black(inner))
        else:
            tile.paste(inner, (82, 82))
        icon = tile.convert("RGBA")
        mask = Image.new("L", (4096, 4096), 0)
        ImageDraw.Draw(mask).rounded_rectangle((0, 0, 4095, 4095), radius=int(4096 * 0.22), fill=255)
        icon.putalpha(mask.resize((1024, 1024), Image.LANCZOS))
        if name == "dark":  # the sheet's dark tile has a faint graphite rim
            rim = Image.new("RGBA", (4096, 4096), (0, 0, 0, 0))
            ImageDraw.Draw(rim).rounded_rectangle((6, 6, 4089, 4089), radius=int(4096 * 0.22), outline=(43, 45, 51, 255), width=14)
            icon.alpha_composite(rim.resize((1024, 1024), Image.LANCZOS))
        icon.save(OUT / f"gamut_app_icon_{name}.png", optimize=True)

    derive(mark1024, transparent)
    print(f"identity mark extracted from {SHEET.relative_to(ROOT)} (box {box}) -> {OUT.relative_to(ROOT)}")


def derive(mark1024: Image.Image, transparent: Image.Image) -> None:
    """Refreshes every repository file that displays the mark."""
    for size in (1024, 512, 256):
        transparent.resize((size, size), Image.LANCZOS).save(PNG / f"gamut-mark-{size}.png", optimize=True)
    icon_dark = Image.open(OUT / "gamut_app_icon_dark.png").convert("RGBA")
    icon_light = Image.open(OUT / "gamut_app_icon_light.png").convert("RGBA")
    for size in (1024, 512, 192):
        icon_dark.resize((size, size), Image.LANCZOS).save(PNG / f"gamut-icon-{size}.png", optimize=True)
    icon_light.resize((512, 512), Image.LANCZOS).save(PNG / "gamut-icon-light-512.png", optimize=True)
    # Apple touch icons are square (iOS rounds them itself): use the mark on black.
    mark1024.resize((180, 180), Image.LANCZOS).save(PNG / "apple-touch-icon.png", optimize=True)
    mark1024.resize((512, 512), Image.LANCZOS).save(PNG / "gamut-avatar-512.png", optimize=True)

    # Editor start screen mark (transparent, drawn on the dark launcher sidebar).
    transparent.resize((256, 256), Image.LANCZOS).save(ROOT / "editor/data/brand/gamut_mark.png", optimize=True)

    # Window / executable icons and favicons.
    sizes = [(256, 256), (128, 128), (64, 64), (48, 48), (32, 32), (16, 16)]
    icon_dark.save(ROOT / "assets/brand/gamut.ico", sizes=sizes)
    # Favicons use the dark app tile so the mark reads on light and dark browser chrome alike.
    icon_dark.save(ROOT / "assets/brand/favicon.ico", sizes=[(64, 64), (48, 48), (32, 32), (16, 16)])

    # SVG entry points keep their file names but now wrap the exact raster.
    mark_svg = svg_wrap(transparent.resize((512, 512), Image.LANCZOS), "Gamut")
    fav_svg = svg_wrap(icon_dark.resize((128, 128), Image.LANCZOS), "Gamut")
    (ROOT / "assets/brand/gamut-mark.svg").write_text(mark_svg)
    (ROOT / "assets/brand/favicon.svg").write_text(fav_svg)
    web = ROOT / "website/assets/img"
    if web.is_dir():
        (web / "gamut-mark.svg").write_text(mark_svg)
        (web / "favicon.svg").write_text(fav_svg)
        transparent.resize((512, 512), Image.LANCZOS).save(web / "gamut-mark.png", optimize=True)
    sq = {"gamut-mark-mono-light.svg": "mono_light", "gamut-mark-mono-dark.svg": "mono_dark",
          "gamut-mark-amber-solid.svg": "amber_solid", "gamut-mark-outline.svg": "outline"}
    for svg_name, variant in sq.items():
        img = Image.open(OUT / f"gamut_mark_{variant}.png").resize((256, 256), Image.LANCZOS)
        (ROOT / "assets/brand" / svg_name).write_text(svg_wrap(img, f"Gamut ({variant.replace('_', ' ')})"))
    (ROOT / "assets/brand/gamut-icon.svg").write_text(svg_wrap(icon_dark.resize((512, 512), Image.LANCZOS), "Gamut"))
    (ROOT / "assets/brand/gamut-icon-light.svg").write_text(svg_wrap(icon_light.resize((512, 512), Image.LANCZOS), "Gamut"))


if __name__ == "__main__":
    main()
