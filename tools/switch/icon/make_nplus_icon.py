#!/usr/bin/env python3
"""nplus-nx (2026-11-29): the NRO icon, drawn here (no game artwork): 256x256, "N+" on a dark tile with "nx" below.
  python tools/switch/icon/make_nplus_icon.py  ->  tools/switch/icon/nplus_icon.jpg
"""
import os
from PIL import Image, ImageDraw, ImageFont

out = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'nplus_icon.jpg')
img = Image.new('RGB', (256, 256), (24, 26, 32))
d = ImageDraw.Draw(img)
d.rectangle([10, 10, 245, 245], outline=(200, 200, 205), width=4)


def font(size):
    for name in ('arialbd.ttf', 'DejaVuSans-Bold.ttf', 'arial.ttf'):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


big, small = font(120), font(40)
for text, f, y in (('N+', big, 50), ('nx', small, 185)):
    w = d.textlength(text, font=f)
    d.text(((256 - w) / 2, y), text, font=f, fill=(235, 235, 240))
img.save(out, quality=92)
print(out)
