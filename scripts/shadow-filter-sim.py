#!/usr/bin/env python3
# Simulates the game's 16-tap shadow filter at 1x, 2x and 3x render resolution: as the SDK samples
# it with neither fix ('before'), with gpu.d3d12.draw_resolution_guest_texel_offsets (SDK patch
# 0010, 'console': one host texel per console texel) and with nhllegacy.shadow_detail (SDK patch
# 0012, 'detail': the map-size constant scaled, so the weights follow the host texels).
#   python scripts/shadow-filter-sim.py out/interp/shadow-filter-sim.png
# Panels left to right: 1x, 2x before, 2x console, 2x detail, 3x before, 3x console, 3x detail.
#
# The game's 16-tap shadow filter (ps 074E9B385595E074): taps at +-0.5/+-1.5 console texels,
# point sampled, weights (1-f),1,1,f per axis with f = frac(coord*768 + 0.5) (c253.x=768,
# c254.y=0.5), sum / 9. Offsets get the SDK's +1.5/1024 rounding. Occluder: a skater blob and a
# stick, rasterized at texel centres into a map of 768*s per side (a region of it).
import numpy as np
from PIL import Image
R = 20.0            # region size in console texels
SUB = 16            # receiver samples per console texel
def occluded(x, y):  # x, y in console texel units
    blob = ((x - 8.0) / 4.0) ** 2 + ((y - 10.0) / 6.0) ** 2 <= 1.0
    # stick: 0.35 console texels wide, at 20 degrees
    a = np.deg2rad(20.0); d = np.abs((x - 12.0) * np.sin(a) - (y - 6.0) * np.cos(a))
    t = (x - 12.0) * np.cos(a) + (y - 6.0) * np.sin(a)
    stick = (d <= 0.175) & (t >= 0) & (t <= 7.0)
    return blob | stick
def mapfn(s):
    n = int(R * s) + 8
    j = np.arange(n)
    cx = (j + 0.5) / s
    X, Y = np.meshgrid(cx, cx)
    return occluded(X, Y)
def filt(s, mode):
    m = mapfn(s)
    u = (np.arange(int(R * SUB)) + 0.5) / SUB
    U, V = np.meshgrid(u, u)
    g = s if mode == 'detail' else 1  # host texels per console texel the weights follow
    fu = np.mod(U * g + 0.5, 1.0); fv = np.mod(V * g + 0.5, 1.0)
    ks = [-1.5, -0.5, 0.5, 1.5]
    wu = [1 - fu, 1, 1, fu]; wv = [1 - fv, 1, 1, fv]
    acc = np.zeros_like(U)
    for i, kx in enumerate(ks):
        for jj, ky in enumerate(ks):
            px = U + kx + 1.5 / 1024; py = V + ky + 1.5 / 1024
            if mode == 'detail':  # offsets in host texels (scaled_texture_offsets off)
                hx = np.floor(U * s + kx + 1.5 / 1024).astype(int)
                hy = np.floor(V * s + ky + 1.5 / 1024).astype(int)
            elif mode == 'console' and s > 1:
                hx = (np.floor(px) * s + s // 2).astype(int); hy = (np.floor(py) * s + s // 2).astype(int)
            else:
                hx = np.floor(px * s).astype(int); hy = np.floor(py * s).astype(int)
            hx = np.clip(hx, 0, m.shape[1] - 1); hy = np.clip(hy, 0, m.shape[0] - 1)
            acc += wu[i] * wv[jj] * m[hy, hx]
    return 1.0 - acc / 9.0
def img(a):
    return Image.fromarray((np.clip(a, 0, 1) * 200 + 55).astype(np.uint8))
names = ['1x', '2x before', '2x console', '2x detail', '3x before', '3x console', '3x detail']
panels = [filt(1, 'before'), filt(2, 'before'), filt(2, 'console'), filt(2, 'detail'),
          filt(3, 'before'), filt(3, 'console'), filt(3, 'detail')]
w = panels[0].shape[1]
out = Image.new('L', (w * len(panels) + 10 * (len(panels) - 1), w), 255)
for i, p in enumerate(panels):
    out.paste(img(p), (i * (w + 10), 0))
import sys
out.save(sys.argv[1] if len(sys.argv) > 1 else 'shadow-filter-sim.png')
# Discontinuity measure: largest jump between neighbouring receiver samples. A continuous filter
# moves at most about 2/9 per texel its weights follow: ~0.014 per sample at SUB=16 when that is
# a console texel, 2 and 3 times that at 2x and 3x detail. Jumps counts steps over 0.05 times that
# factor.
for name, p in zip(names, panels):
    g = int(name[0]) if 'detail' in name else 1
    j = max(np.abs(np.diff(p, axis=0)).max(), np.abs(np.diff(p, axis=1)).max())
    big = (np.abs(np.diff(p, axis=1)) > 0.05 * g).sum() + (np.abs(np.diff(p, axis=0)) > 0.05 * g).sum()
    print(f'{name:10s} largest step {j:.3f}, jumps: {big}')
