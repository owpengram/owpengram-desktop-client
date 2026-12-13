#!/usr/bin/env python3
"""Builds the OwpenGram built-in default chat backgrounds of the desktop client.

The sources are the brand wallpaper set (brand/wallpapers, next to this repo):

  Telegram/Resources/OwpenGram/art/background.tgv
      the `grid` pattern document (brand/wallpapers/patterns/grid.tgv), the same
      file the server serves for "01 Daylight grid" / "14 Night grid"; the qrc
      alias art/background.tgv points here instead of Telegram's doodles.
  Telegram/Resources/OwpenGram/art/bg_thumbnail.png
      the grid as a black-on-transparent 320x480 thumbnail (the default paper in
      the background gallery), same format as Telegram's art/bg_thumbnail.png.
  Telegram/Resources/night.tdesktop-theme
      only the embedded background is replaced: "14 Night grid" rendered to a
      1440x2960 JPEG (background.jpg). colors.tdesktop-theme is copied byte for
      byte, so the palette stays upstream's. Re-run after an upstream merge that
      touches this file (take theirs, then run this script).

The light default colours and intensity live in code:
Data::WallPaper::ConstructDefault() in Telegram/SourceFiles/data/data_wall_paper.cpp.

Requirements: Python 3.10+, Pillow, numpy.
Usage: python scripts/owpengram_default_background.py [--brand PATH_TO_brand/wallpapers]
"""

from __future__ import annotations

import argparse
import importlib.util
import io
import os
import shutil
import sys
import zipfile

from PIL import Image

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RESOURCES = os.path.join(REPO, 'Telegram', 'Resources')
ART = os.path.join(RESOURCES, 'OwpenGram', 'art')
NIGHT_THEME = os.path.join(RESOURCES, 'night.tdesktop-theme')
DEFAULT_BRAND = os.path.normpath(os.path.join(REPO, '..', 'brand', 'wallpapers'))

THUMBNAIL = (320, 480)
NIGHT_KEY = 'grid-night'
JPEG_QUALITY = 90


def load_generator(brand):
    path = os.path.join(brand, 'src', 'generate_wallpapers.py')
    spec = importlib.util.spec_from_file_location('owpg_generate_wallpapers', path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


def thumbnail(mask):
    w, h = THUMBNAIL
    scaled = mask.resize((w, round(mask.height * w / mask.width)), Image.LANCZOS)
    alpha = scaled.crop((0, 0, w, h))
    return Image.merge('RGBA', [Image.new('L', THUMBNAIL, 0)] * 3 + [alpha])


def night_background(gen, mask):
    entry = next(e for e in gen.ENTRIES if e.key == NIGHT_KEY)
    image = gen.composite(entry, mask, None, (gen.W, gen.H))
    out = io.BytesIO()
    image.save(out, 'JPEG', quality=JPEG_QUALITY, optimize=True, progressive=False)
    return out.getvalue()


def replace_theme_background(path, background):
    with zipfile.ZipFile(path) as source:
        colors = source.read('colors.tdesktop-theme')
    out = io.BytesIO()
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as target:
        info = zipfile.ZipInfo('colors.tdesktop-theme', date_time=(2026, 12, 13, 0, 0, 0))
        info.compress_type = zipfile.ZIP_DEFLATED
        target.writestr(info, colors)
        info = zipfile.ZipInfo('background.jpg', date_time=(2026, 12, 13, 0, 0, 0))
        info.compress_type = zipfile.ZIP_STORED
        target.writestr(info, background)
    with open(path, 'wb') as f:
        f.write(out.getvalue())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--brand', default=DEFAULT_BRAND, help='path to brand/wallpapers')
    args = ap.parse_args()

    gen = load_generator(args.brand)
    mask = gen.PATTERNS['grid']().mask()

    os.makedirs(ART, exist_ok=True)
    shutil.copyfile(
        os.path.join(args.brand, 'patterns', 'grid.tgv'),
        os.path.join(ART, 'background.tgv'))
    thumbnail(mask).save(os.path.join(ART, 'bg_thumbnail.png'), optimize=True)

    background = night_background(gen, mask)
    replace_theme_background(NIGHT_THEME, background)
    print(f'background.tgv, bg_thumbnail.png, night.tdesktop-theme '
          f'(background.jpg {len(background) // 1024} KB) written')


if __name__ == '__main__':
    main()
