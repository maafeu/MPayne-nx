#!/usr/bin/env python3
"""Turn the PC build's shots (shots/NNNN.bmp) into PNGs and, with --sheet, a contact sheet of them.

usage: shots.py SHOTS_DIR [--sheet out.png] [--last N] [--scale 0.5]
"""
import glob
import os
import sys

from PIL import Image


def main():
    d = sys.argv[1]
    sheet = None
    last = 0
    scale = 0.5
    a = sys.argv[2:]
    if '--sheet' in a:
        sheet = a[a.index('--sheet') + 1]
    if '--last' in a:
        last = int(a[a.index('--last') + 1])
    if '--scale' in a:
        scale = float(a[a.index('--scale') + 1])
    files = sorted(glob.glob(os.path.join(d, '*.bmp')))
    if last:
        files = files[-last:]
    imgs = []
    for f in files:
        im = Image.open(f).convert('RGB')
        im.save(f[:-4] + '.png')
        imgs.append((os.path.basename(f)[:-4], im))
    if sheet and imgs:
        w, h = imgs[0][1].size
        tw, th = int(w * scale), int(h * scale)
        cols = min(4, len(imgs))
        rows = (len(imgs) + cols - 1) // cols
        out = Image.new('RGB', (cols * tw, rows * th), (40, 40, 40))
        for i, (_, im) in enumerate(imgs):
            out.paste(im.resize((tw, th)), ((i % cols) * tw, (i // cols) * th))
        out.save(sheet)
    print(len(imgs), 'shots', sheet or '')


if __name__ == '__main__':
    main()
