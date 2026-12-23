#!/usr/bin/env python3
"""Window and program icons for the installer, from the app's launcher icon.

python installer/make_icons.py <out_dir>   (needs Pillow)
Writes icon.png (256, window icon), icon-64.png (header), icon.ico (Windows), icon.icns (macOS).
"""
import os
import sys

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', 'icon-512.png')


def main(out):
    os.makedirs(out, exist_ok=True)
    im = Image.open(SRC).convert('RGBA')
    im.resize((256, 256), Image.LANCZOS).save(os.path.join(out, 'icon.png'))
    im.resize((64, 64), Image.LANCZOS).save(os.path.join(out, 'icon-64.png'))
    im.save(os.path.join(out, 'icon.ico'), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
    big = Image.new('RGBA', (1024, 1024), (0, 0, 0, 0))
    big.paste(im.resize((824, 824), Image.LANCZOS), (100, 100))  # macOS icon grid leaves a margin
    big.save(os.path.join(out, 'icon.icns'))


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, 'build', 'icons'))
