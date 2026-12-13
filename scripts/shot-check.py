"""Compares a smoke-test run's screenshots with reference images (tests/smoke.json).

  build <test> <capture dirs...>   make tests/reference/<test>/ from 3 or more good runs
  check <test> <capture dir>       compare one run with the reference; exit code 1 if it fails

Shots are background (frontbuffer) shots: autoplay.ps1 -Background. Window shots differ from them
by about 4 everywhere (the presenter's gamma), so never mix the two kinds.

exact shots (menus): the reference is the per-pixel median of every reference shot. Masked:
the shot's ignore rectangles, 8x8 blocks that change within a run's series in at least 10% of the
runs (animation), and blocks where at least 10% of the runs differ from the median by more than
the limit (states that vary between launches, such as which page of a description opens), each
grown by one block. A run fails the shot if any unmasked block is off by more than the limit
(mean over the block of the worst colour channel, 0-255), in every shot of its series. Blocks
that change within the run's own series are excused too (the ticker, a panel that cycles), but
only where some reference run showed motion: a flickering glitch in a still part still fails.

coarse shots (live play): each shot is cut into 16x9 cells, and each cell's mean colour must lie
within the range the reference runs showed, widened by a margin. The range leaves out reference
shots unlike most of the others (more than half their cells off the median by over 40: replays
and close-ups at a stoppage). A run fails the shot if more
than 10% of the cells are out of range in every shot of the series, or if the shot is much
flatter than any reference shot (a black or blank screen). moving: true also fails a series whose
shots are all the same (a frozen game).

A run that is missing a shot fails it. Exit codes: 0 pass, 1 a shot failed, 2 couldn't run. Writes report.md and a reference | run | difference sheet
for each failed shot into the output folder.

Use: python scripts/shot-check.py build boot captures/20261207-2*-fonts-launch-*
     python scripts/shot-check.py check boot captures/<stamp>-smoke-boot
"""
import argparse
import glob
import json
import os
import re
import sys

import numpy as np
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REF = os.path.join(ROOT, 'tests', 'reference')
B = 8  # block size
GX, GY = 16, 9  # coarse grid


def die(msg):
    """Can't run (bad input, no reference): exit code 2, so callers can tell it from a failed check."""
    print(msg, file=sys.stderr)
    sys.exit(2)


def load_tests():
    with open(os.path.join(ROOT, 'tests', 'smoke.json'), encoding='utf-8') as f:
        return {t['name']: t for t in json.load(f)['tests']}


def shot_files(d, name):
    """<name>.png, or the series <name>-01.png, <name>-02.png ..."""
    one = os.path.join(d, name + '.png')
    if os.path.exists(one):
        return [one]
    return sorted(p for p in glob.glob(os.path.join(d, name + '-*.png'))
                  if re.fullmatch(re.escape(name) + r'-\d+\.png', os.path.basename(p)))


def load(path):
    return np.asarray(Image.open(path).convert('RGB'), dtype=np.int16)


def block_mean(diff):
    d = diff.max(axis=2)
    h, w = (d.shape[0] // B) * B, (d.shape[1] // B) * B
    return d[:h, :w].reshape(h // B, B, w // B, B).mean(axis=(1, 3))


def dilate(m):
    out = m.copy()
    out[1:] |= m[:-1]; out[:-1] |= m[1:]
    out[:, 1:] |= out[:, :-1].copy(); out[:, :-1] |= out[:, 1:].copy()
    return out


def own_motion(imgs, motion):
    """Blocks that change within one run's series (grown by a block): a ticker or a panel that
    cycles in only some launches. A bad glyph or a broken draw stays put, so this doesn't hide it."""
    m = np.zeros(block_mean(imgs[0]).shape, bool)
    for i in range(len(imgs) - 1):
        m |= block_mean(np.abs(imgs[i] - imgs[i + 1])) > motion
    return dilate(m)


def ignore_mask(shape, rects):
    """Blocks touched by any ignore rectangle."""
    m = np.zeros((shape[0] // B, shape[1] // B), bool)
    for r in rects or []:
        x, y, w, h = (int(v) for v in r[:4])
        m[y // B:(y + h + B - 1) // B, x // B:(x + w + B - 1) // B] = True
    return m


def cells(img):
    """Mean colour of each cell of a GX x GY grid: shape (GY, GX, 3)."""
    h, w = (img.shape[0] // GY) * GY, (img.shape[1] // GX) * GX
    return img[:h, :w].reshape(GY, h // GY, GX, w // GX, 3).mean(axis=(1, 3))


def flatness(img):
    """Standard deviation of the luma: near 0 for a black or blank screen."""
    return float((img[..., :3] @ np.array([0.299, 0.587, 0.114])).std())


def overlay_blocks(img, mask, scale=4):
    out = img.astype(np.uint8).copy()
    mh, mw = mask.shape
    out[:mh * B, :mw * B][np.kron(mask, np.ones((B, B), bool))] //= scale
    return out


def sheet(ref, img, bad, path, cell=False):
    diff = np.clip(np.abs(img - ref).max(axis=2) * 4, 0, 255).astype(np.uint8)
    h, w = ref.shape[:2]
    out = Image.new('RGB', (w * 3, h))
    out.paste(Image.fromarray(ref.astype(np.uint8)), (0, 0))
    out.paste(Image.fromarray(img.astype(np.uint8)), (w, 0))
    out.paste(Image.fromarray(diff).convert('RGB'), (2 * w, 0))
    d = ImageDraw.Draw(out)
    bw, bh = (w // GX, h // GY) if cell else (B, B)
    for y, x in zip(*np.nonzero(bad)):
        for ox in (0, w, 2 * w):
            d.rectangle([ox + x * bw, y * bh, ox + x * bw + bw - 1, y * bh + bh - 1], outline=(255, 0, 0))
    for i, t in enumerate(('reference', 'this run', 'difference x4')):
        d.text((i * w + 6, 4), t, fill=(255, 255, 0))
    out.save(path)


def build(test, dirs, a):
    if len(dirs) < 3:
        die(f'Need at least 3 good runs to build a reference, got {len(dirs)}.')
    out = os.path.join(REF, test['name'])
    os.makedirs(out, exist_ok=True)
    meta = {'test': test['name'], 'runs': [os.path.basename(d) for d in dirs], 'shots': {}}
    for name, spec in test['shots'].items():
        runs = []
        for d in dirs:
            files = shot_files(d, name)
            if not files:
                die(f'{os.path.basename(d)} has no {name} shot; build from good runs only.')
            runs.append([load(p) for p in files])
        shape = runs[0][0].shape
        if any(i.shape != shape for r in runs for i in r):
            die(f'{name}: the shots differ in size.')
        allimgs = np.stack([i for r in runs for i in r])
        ref = np.median(allimgs, axis=0).astype(np.int16)
        Image.fromarray(ref.astype(np.uint8)).save(os.path.join(out, f'{name}.png'))
        info = {'mode': spec['mode'], 'size': [shape[1], shape[0]], 'shots_per_run': len(runs[0])}
        if spec['mode'] == 'exact':
            moving = [np.any([block_mean(np.abs(r[i] - r[i + 1])) > a.motion for i in range(len(r) - 1)], axis=0)
                      if len(r) > 1 else np.zeros(block_mean(ref).shape, bool)
                      for r in runs]
            varies = [np.minimum.reduce([block_mean(np.abs(i - ref)) for i in r]) > a.limit for r in runs]
            need = max(2, 0.1 * len(runs))
            anim = np.sum(moving, axis=0) >= need
            alt = np.sum(varies, axis=0) >= need
            mask = dilate(anim) | dilate(alt) | ignore_mask(shape, spec.get('ignore'))
            np.save(os.path.join(out, f'{name}-mask.npy'), mask)
            # Blocks that moved in any reference run: where a run's own motion is excused.
            maymove = dilate(dilate(np.any(moving, axis=0)))
            np.save(os.path.join(out, f'{name}-maymove.npy'), maymove)
            Image.fromarray(overlay_blocks(ref, mask)).save(os.path.join(out, f'{name}-mask.png'))
            # How far the reference runs themselves are off, outside the mask.
            worst = max(float(np.where(mask | (own_motion(r, a.motion) & maymove), 0,
                                       np.minimum.reduce([block_mean(np.abs(i - ref)) for i in r])).max())
                        for r in runs)
            info.update(masked=round(float(mask.mean()), 3), animation=round(float(anim.mean()), 3),
                        varies=round(float(alt.mean()), 3), worst_reference_block=round(worst, 1))
        else:
            c = np.stack([cells(i) for i in allimgs])
            # Drop shots unlike most of the others (a whistle or penalty cuts to replays and
            # close-ups): more than half their cells off from the median by over 40.
            off = (np.abs(c - np.median(c, axis=0)).max(axis=3) > 40).mean(axis=(1, 2))
            keep = off <= 0.5
            if keep.sum() < 3:
                die(f'{name}: only {int(keep.sum())} of {len(keep)} shots look alike; build from other runs.')
            c = c[keep]
            np.savez(os.path.join(out, f'{name}-cells.npz'), lo=c.min(axis=0), hi=c.max(axis=0))
            info.update(kept=f'{int(keep.sum())} of {len(keep)}',
                        min_flatness=round(min(flatness(i) for i, k in zip(allimgs, keep) if k), 1),
                        cell_range=round(float((c.max(axis=0) - c.min(axis=0)).mean()), 1))
        meta['shots'][name] = info
        print(f'{name}: {info}')
    with open(os.path.join(out, 'reference.json'), 'w', encoding='utf-8') as f:
        json.dump(meta, f, indent=2)
    print(f'Reference written to {out}')


def check(test, d, a):
    refdir = os.path.join(REF, test['name'])
    metapath = os.path.join(refdir, 'reference.json')
    if not os.path.exists(metapath):
        die(f'No reference for {test["name"]}: run  scripts/smoke.ps1 -Reference -Only {test["name"]}')
    with open(metapath, encoding='utf-8') as f:
        meta = json.load(f)
    out = a.out or os.path.join(d, 'check')
    os.makedirs(out, exist_ok=True)
    rows, fails = [], []
    for name, spec in test['shots'].items():
        files = shot_files(d, name)
        if name not in meta['shots'] or not os.path.exists(os.path.join(refdir, f'{name}.png')):
            rows.append(f'| {name} | {spec["mode"]} | - | FAIL: no reference (rebuild it) |'); fails.append(name); continue
        if not files:
            rows.append(f'| {name} | {spec["mode"]} | - | FAIL: missing |'); fails.append(name); continue
        ref = load(os.path.join(refdir, f'{name}.png'))
        imgs = [load(p) for p in files]
        if any(i.shape != ref.shape for i in imgs):
            rows.append(f'| {name} | {spec["mode"]} | - | FAIL: size {imgs[0].shape[1]}x{imgs[0].shape[0]} |')
            fails.append(name); continue
        if spec['mode'] == 'exact':
            # The ignore rectangles as smoke.json has them now, so widening one needs no rebuild.
            mask = np.load(os.path.join(refdir, f'{name}-mask.npy'))
            mask = mask | ignore_mask(ref.shape, spec.get('ignore'))
            maymove = np.load(os.path.join(refdir, f'{name}-maymove.npy'))
            per = [block_mean(np.abs(i - ref)) for i in imgs]
            blocks = np.minimum.reduce(per)
            blocks[mask | (own_motion(imgs, a.motion) & maymove)] = 0
            bad = blocks > a.limit
            worst = float(blocks.max())
            measure = f'worst block {worst:.1f} (limit {a.limit:g}), {100 * mask.mean():.0f}% masked'
            if bad.any():
                best = int(np.argmin([p[~mask].sum() for p in per]))
                sheet(ref, imgs[best], bad, os.path.join(out, f'{name}-FAIL.png'))
                rows.append(f'| {name} | exact | {measure} | FAIL: {int(bad.sum())} block(s) |'); fails.append(name)
            else:
                rows.append(f'| {name} | exact | {measure} | ok |')
        else:
            z = np.load(os.path.join(refdir, f'{name}-cells.npz'))
            lo, hi = z['lo'] - a.margin, z['hi'] + a.margin
            outs = [np.any((cells(i) < lo) | (cells(i) > hi), axis=2) for i in imgs]
            frac = min(float(o.mean()) for o in outs)
            flat = max(flatness(i) for i in imgs)
            minflat = meta['shots'][name]['min_flatness']
            reasons = []
            if frac > a.cells:
                reasons.append(f'{100 * frac:.0f}% of cells out of range')
            if flat < 0.5 * minflat:
                reasons.append(f'flat image (luma spread {flat:.1f}, reference at least {minflat:.1f})')
            if spec.get('moving') and len(imgs) > 1:
                change = max(float(np.abs(imgs[i] - imgs[i + 1]).mean()) for i in range(len(imgs) - 1))
                if change < a.frozen:
                    reasons.append(f'frozen (largest change between shots {change:.2f})')
            measure = f'{100 * frac:.0f}% cells out (limit {100 * a.cells:.0f}%), luma spread {flat:.1f}'
            if reasons:
                best = int(np.argmin([o.sum() for o in outs]))
                sheet(ref, imgs[best], outs[best], os.path.join(out, f'{name}-FAIL.png'), cell=True)
                rows.append(f'| {name} | coarse | {measure} | FAIL: {"; ".join(reasons)} |'); fails.append(name)
            else:
                rows.append(f'| {name} | coarse | {measure} | ok |')
    verdict = 'pass' if not fails else f'FAIL ({len(fails)} of {len(test["shots"])} shots)'
    rep = [f'# Shot check: {test["name"]}, {verdict}', '',
           f'Run `{os.path.basename(os.path.normpath(d))}` against the reference from {len(meta["runs"])} runs.', '',
           '| Shot | Mode | Measure | Result |', '|---|---|---|---|', *rows, '']
    if fails:
        rep += ['Sheets: `*-FAIL.png` (reference | this run | difference, failed blocks or cells in red).', '']
    with open(os.path.join(out, 'report.md'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(rep))
    print('\n'.join(rep))
    return not fails


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('action', choices=('build', 'check'))
    ap.add_argument('test', help='test name in tests/smoke.json')
    ap.add_argument('dirs', nargs='+', help='capture folders (globs work)')
    ap.add_argument('--limit', type=float, default=12, help='exact: block mean diff that fails (default 12)')
    ap.add_argument('--motion', type=float, default=6, help='exact: block change within a series that '
                    'counts as animation (default 6)')
    ap.add_argument('--margin', type=float, default=12, help='coarse: widen the reference cell range '
                    'by this much (default 12)')
    ap.add_argument('--cells', type=float, default=0.10, help='coarse: fraction of cells out of range '
                    'that fails (default 0.10)')
    ap.add_argument('--frozen', type=float, default=0.5, help='moving: mean change between shots below '
                    'which the game counts as frozen (default 0.5)')
    ap.add_argument('--out', help='check: output folder (default <capture dir>/check)')
    a = ap.parse_args()
    tests = load_tests()
    if a.test not in tests:
        die(f'No test {a.test!r} in tests/smoke.json ({", ".join(tests)}).')
    dirs = [d for p in a.dirs for d in (sorted(glob.glob(p)) or [p]) if os.path.isdir(d)]
    if not dirs:
        die('No capture folder found.')
    if a.action == 'build':
        build(tests[a.test], dirs, a)
    else:
        if len(dirs) != 1:
            die('check takes one capture folder.')
        sys.exit(0 if check(tests[a.test], dirs[0], a) else 1)


if __name__ == '__main__':
    main()
