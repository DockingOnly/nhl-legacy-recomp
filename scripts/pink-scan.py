"""Scans capture folders' shots for the 3x pink texture garbage (ROADMAP M4, found 2026-12-17).

  python scripts/pink-scan.py <capture dir>...

Prints, per folder, the five shots with the most strongly pink pixels (red and blue high, green
low). Clean games score 0.00% everywhere; the 12-17 garbage shots score 0.05-0.12%. A screen, not
a proof: look at any shot above 0.00%.
"""
import sys, glob, os
from PIL import Image
import numpy as np
for d in sys.argv[1:]:
    res = []
    for f in sorted(glob.glob(os.path.join(d, '*.png'))):
        a = np.asarray(Image.open(f).convert('RGB').reduce(4), dtype=np.int16)
        r, g, b = a[..., 0], a[..., 1], a[..., 2]
        pink = (r > 180) & (b > 150) & (g < 110) & (r - g > 90)
        res.append((pink.mean(), os.path.basename(f)))
    res.sort(reverse=True)
    print(os.path.basename(d), len(res), 'top:', ' '.join(f'{n}={p*100:.2f}%' for p, n in res[:5]))
