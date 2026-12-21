"""Render the Windows installer's wizard images from the app icon.

Run from anywhere: python scripts/windows-installer/make_wizard_images.py
Writes wizard-large-<scale>.bmp (Finished page, 164x314 at 100%) and
wizard-small-<scale>.bmp (page header, 55x55 at 100%) next to this file.
The .bmp files are committed; re-run only when the icon changes.
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
ART = HERE.parent.parent / 'Telegram' / 'Resources' / 'OwpenGram' / 'art'
ICON = Image.open(ART / 'icon512@2x.png').convert('RGBA')

TOP = (1, 199, 227)
BOTTOM = (0, 112, 178)
SCALES = {100: 1.0, 150: 1.5, 200: 2.0}


def font(size):
    for name in ('segoeuib.ttf', 'arialbd.ttf', 'DejaVuSans-Bold.ttf'):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def large(scale):
    w, h = round(164 * scale), round(314 * scale)
    image = Image.new('RGB', (w, h))
    draw = ImageDraw.Draw(image)
    for y in range(h):
        t = y / (h - 1)
        draw.line([(0, y), (w, y)], fill=tuple(
            round(a + (b - a) * t) for a, b in zip(TOP, BOTTOM)))
    side = round(112 * scale)
    icon = ICON.resize((side, side), Image.LANCZOS)
    top = round(h * 0.30) - side // 2
    image.paste(icon, ((w - side) // 2, top), icon)
    text = 'OwpenGram'
    f = font(round(19 * scale))
    box = draw.textbbox((0, 0), text, font=f)
    draw.text(((w - (box[2] - box[0])) // 2 - box[0], top + side + round(14 * scale)),
              text, font=f, fill=(255, 255, 255))
    return image


def small(scale):
    side = round(55 * scale)
    image = Image.new('RGB', (side, side), (255, 255, 255))
    icon = ICON.resize((side, side), Image.LANCZOS)
    image.paste(icon, (0, 0), icon)
    return image


for percent, scale in SCALES.items():
    large(scale).save(HERE / f'wizard-large-{percent}.bmp')
    small(scale).save(HERE / f'wizard-small-{percent}.bmp')
print('written to', HERE)
