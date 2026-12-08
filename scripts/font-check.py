"""Finds launches whose menu text differs from the other launches (garbage glyphs).

Reads the capture folders of a fonts run (scripts/matrix/fonts.psd1, route scripts/routes/fonts.txt).
Each launch has two screenshots of every screen, 1 s apart (<screen>-01.png, -02.png). For each
screen:

- Animation mask: 8x8 blocks that change between a launch's two shots in at least 10% of the
  launches (and at least 2), plus a one-block border. Each launch also skips the blocks that
  changed between its own two shots (the main menu's left column sometimes cycles to a news
  panel). Garbage glyphs come from a bad font texture and stay put for the whole launch, so
  neither mask hides them.
- Reference: the per-pixel median of every launch's shots.
- A launch fails the screen if any unmasked block is off from the reference by more than
  --limit on average (0-255, worst colour channel) in both of its shots, unless another launch
  shows the same there (within --limit). Garbage glyphs are random and don't repeat, but some UI
  varies between launches and then stays put: the PLAY menu's description opens on page 1/2 in
  some launches and 2/2 in others. Those blocks are listed as alternate states, with a sheet each.
- Don't mix window shots and background (frontbuffer) shots in one check: they differ by about 4
  everywhere (the presenter's gamma).

The main and PLAY menus show a featured match whose teams can change between days (seen:
MTL-CAR, BOS-MTL); a run that crosses midnight may fail every launch on one side of it.

Writes report.md, the reference and mask images, and a reference | launch | diff sheet for each
failure into captures/<stamp>-font-check/. Exit code 1 if any launch failed or is missing shots.

Use: python scripts/font-check.py captures/<stamp>-matrix-fonts.md
     python scripts/font-check.py captures/20261205-2*-fonts-launch-*
"""
import argparse
import datetime
import glob
import os
import re
import sys

import numpy as np
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
B = 8  # block size


def capture_dirs(args):
    dirs = []
    for a in args:
        if a.endswith('.md'):
            text = open(a, encoding='utf-8').read()
            for name in re.findall(r'\|\s*`([^`|]+)`\s*\|\s*$', text, re.M):
                dirs.append(os.path.join(ROOT, 'captures', name))
        else:
            dirs.extend(d for d in sorted(glob.glob(a)) if os.path.isdir(d))
    return dirs


def load(path):
    return np.asarray(Image.open(path).convert('RGB'), dtype=np.int16)


def block_mean(diff):
    """Mean over 8x8 blocks of the worst-channel abs diff. Edge pixels that don't fill a block
    are dropped."""
    d = diff.max(axis=2)
    h, w = (d.shape[0] // B) * B, (d.shape[1] // B) * B
    return d[:h, :w].reshape(h // B, B, w // B, B).mean(axis=(1, 3))


def dilate(m):
    out = m.copy()
    out[1:] |= m[:-1]; out[:-1] |= m[1:]
    out[:, 1:] |= out[:, :-1].copy(); out[:, :-1] |= out[:, 1:].copy()
    return out


def matched_elsewhere(d, i1, i2, bad, have, pairs, limit):
    """The bad blocks of launch d that some other launch shows too (within limit, any shot pair).
    Only the area around the bad blocks is compared."""
    seen = np.zeros_like(bad)
    if not bad.any():
        return seen
    ys, xs = np.nonzero(bad)
    by, bx = slice(ys.min(), ys.max() + 1), slice(xs.min(), xs.max() + 1)
    py, px = slice(by.start * B, by.stop * B), slice(bx.start * B, bx.stop * B)
    want = bad[by, bx]
    for e, (j1, j2) in zip(have, pairs):
        if e == d:
            continue
        near = np.minimum.reduce([block_mean(np.abs(x[py, px] - y[py, px]))
                                  for x in (i1, i2) for y in (j1, j2)])
        seen[by, bx] |= want & (near <= limit)
    return seen


def sheet(ref, img, bad, path):
    diff = np.clip(np.abs(img - ref).max(axis=2) * 4, 0, 255).astype(np.uint8)
    h, w = ref.shape[:2]
    out = Image.new('RGB', (w * 3, h))
    out.paste(Image.fromarray(ref.astype(np.uint8)), (0, 0))
    out.paste(Image.fromarray(img.astype(np.uint8)), (w, 0))
    out.paste(Image.fromarray(diff).convert('RGB'), (2 * w, 0))
    d = ImageDraw.Draw(out)
    for y, x in zip(*np.nonzero(bad)):
        for ox in (0, w, 2 * w):
            d.rectangle([ox + x * B, y * B, ox + x * B + B - 1, y * B + B - 1], outline=(255, 0, 0))
    for i, t in enumerate(('reference (median)', 'this launch', 'difference x4')):
        d.text((i * w + 6, 4), t, fill=(255, 255, 0))
    out.save(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('inputs', nargs='+', help='matrix index .md, or capture folder globs')
    ap.add_argument('--limit', type=float, default=12, help='block mean diff that fails (default 12)')
    ap.add_argument('--motion', type=float, default=6, help='block mean change between a pair that '
                    'counts as animation (default 6)')
    ap.add_argument('--out', help='output folder (default captures/<stamp>-font-check)')
    a = ap.parse_args()

    dirs = capture_dirs(a.inputs)
    if len(dirs) < 3:
        sys.exit(f'Need at least 3 launches to vote on a reference, got {len(dirs)}.')
    screens = sorted({re.sub(r'-0[12]\.png$', '', os.path.basename(p))
                      for d in dirs for p in glob.glob(os.path.join(d, '*-0[12].png'))})
    out = a.out or os.path.join(ROOT, 'captures', datetime.datetime.now().strftime('%Y%m%d-%H%M%S') + '-font-check')
    os.makedirs(out, exist_ok=True)
    label = {d: re.sub(r'^\d{8}-\d{6}-', '', os.path.basename(d)) for d in dirs}

    failed = {}  # dir -> list of reasons
    rows = []
    alternates = []  # blocks off from the reference that another launch shows too
    for s in screens:
        pairs, moving, have = [], [], []
        for d in dirs:
            p1, p2 = (os.path.join(d, f'{s}-0{i}.png') for i in (1, 2))
            if not (os.path.exists(p1) and os.path.exists(p2)):
                failed.setdefault(d, []).append(f'{s}: missing')
                continue
            i1, i2 = load(p1), load(p2)
            if pairs and i1.shape != pairs[0][0].shape:
                failed.setdefault(d, []).append(f'{s}: size {i1.shape[1]}x{i1.shape[0]}')
                continue
            moving.append(block_mean(np.abs(i1 - i2)) > a.motion)
            pairs.append((i1, i2)); have.append(d)
        if len(pairs) < 3:
            rows.append(f'| {s} | {len(pairs)} | - | - | too few launches |')
            continue
        votes = np.sum(moving, axis=0)
        mask = dilate(votes >= max(2, 0.1 * len(pairs)))
        ref = np.median(np.stack([i for p in pairs for i in p]), axis=0).astype(np.int16)
        Image.fromarray(ref.astype(np.uint8)).save(os.path.join(out, f'{s}-reference.png'))
        mimg = ref.astype(np.uint8).copy()
        mh, mw = mask.shape
        mimg[:mh * B, :mw * B][np.kron(mask, np.ones((B, B), bool))] //= 4
        Image.fromarray(mimg).save(os.path.join(out, f'{s}-mask.png'))

        worst_all, bad_runs = 0.0, []
        for d, (i1, i2), own in zip(have, pairs, moving):
            b1, b2 = block_mean(np.abs(i1 - ref)), block_mean(np.abs(i2 - ref))
            blocks = np.minimum(b1, b2)
            img = i1 if b1.sum() <= b2.sum() else i2
            blocks[mask | dilate(own)] = 0
            bad = blocks > a.limit
            seen = matched_elsewhere(d, i1, i2, bad, have, pairs, a.limit)
            if seen.any():
                alternates.append(f'- {s}, `{label[d]}`: {int(seen.sum())} block(s)')
                sheet(ref, img, seen, os.path.join(out, f'{s}-ALT-{label[d]}.png'))
                bad &= ~seen
                blocks[seen] = 0
            worst = float(blocks.max())
            worst_all = max(worst_all, worst)
            if bad.any():
                n = int(bad.sum())
                failed.setdefault(d, []).append(f'{s}: {n} block(s), worst {worst:.0f}')
                sheet(ref, img, bad, os.path.join(out, f'{s}-FAIL-{label[d]}.png'))
                bad_runs.append(label[d])
        rows.append(f'| {s} | {len(pairs)} | {100 * mask.mean():.0f}% | {worst_all:.1f} | '
                    f'{", ".join(bad_runs) if bad_runs else "none"} |')

    ok = [d for d in dirs if d not in failed]
    rep = [f'# Font check, {len(dirs)} launches', '',
           f'Limit: block mean diff over {a.limit:g} fails; animation: change over {a.motion:g} between a pair.',
           f'**{len(ok)} of {len(dirs)} launches clean.**', '',
           '| Screen | Launches | Masked as animation | Worst unmasked block | Failed |', '|---|---|---|---|---|', *rows, '']
    if failed:
        rep += ['## Failures', ''] + [f'- `{label[d]}`: {"; ".join(r)}' for d, r in failed.items()] + ['']
    if alternates:
        rep += ['## Alternate states', '',
                'Off from the reference, but another launch shows the same, so not failed (see `*-ALT-*.png`):',
                ''] + alternates + ['']
    rep += ['Check `*-mask.png` by eye: darkened blocks are masked, and no menu text should be dark.', '']
    open(os.path.join(out, 'report.md'), 'w', encoding='utf-8').write('\n'.join(rep))
    print('\n'.join(rep))
    print(f'Written to {out}')
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
