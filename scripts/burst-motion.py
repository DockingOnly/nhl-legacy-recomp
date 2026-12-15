"""Camera motion frame by frame in an autoplay burst (`burst <name> <count> 1`).

    python scripts/burst-motion.py <capture dir> [name ...]

For each pair of frames in a row: the shift of the picture (phase correlation over the middle of
the frame, so the score bar and corners don't count), its size in pixels of a 1280-wide frame,
and the time between the two swaps. A camera that moves evenly gives shifts of about the same
size frame after frame; one that only moves every second or fourth frame shows as zeros between
bigger steps, and uneven game timing as sizes that wander with the frame times.

Per burst it prints the frames, then a summary over the frames where the camera pans (median
shift over 1 px): how many shifts are under a fifth of the median (held frames), and the spread
of the shift sizes (coefficient of variation; an even pan is well under 0.2).
"""
import glob, os, re, sys

import numpy as np
from PIL import Image


def load(path):
    im = Image.open(path).convert('L')
    w, h = im.size
    # The middle 70% x 60%: away from the score bar, the corners and the edges.
    box = (int(w * 0.15), int(h * 0.25), int(w * 0.85), int(h * 0.85))
    return np.asarray(im.crop(box), dtype=np.float32), w


def shift(a, b):
    win = np.outer(np.hanning(a.shape[0]), np.hanning(a.shape[1])).astype(np.float32)
    fa = np.fft.rfft2((a - a.mean()) * win)
    fb = np.fft.rfft2((b - b.mean()) * win)
    r = fa * np.conj(fb)
    r /= np.abs(r) + 1e-6
    c = np.fft.irfft2(r, s=a.shape)
    py, px = np.unravel_index(np.argmax(c), c.shape)
    peak = c[py, px]

    def sub(m, p, n):  # parabola through the peak and its neighbours
        l, r_ = m[(p - 1) % n], m[(p + 1) % n]
        d = l - 2 * peak + r_
        return 0.0 if d == 0 else 0.5 * (l - r_) / d

    dy = py + sub(c[:, px], py, c.shape[0])
    dx = px + sub(c[py, :], px, c.shape[1])
    if dy > a.shape[0] / 2: dy -= a.shape[0]
    if dx > a.shape[1] / 2: dx -= a.shape[1]
    return dx, dy, float(peak)


def main():
    d = sys.argv[1]
    names = sys.argv[2:] or sorted({re.sub(r'-\d{3}\.png$', '', os.path.basename(p))
                                    for p in glob.glob(os.path.join(d, '*-[0-9][0-9][0-9].png'))})
    for name in names:
        files = sorted(glob.glob(os.path.join(d, f'{name}-[0-9][0-9][0-9].png')))
        times = {}
        tp = os.path.join(d, f'{name}-times.txt')
        if os.path.exists(tp):
            for line in open(tp):
                i, t = line.split()
                times[int(i)] = float(t)
        if len(files) < 3:
            continue
        rows = []
        prev, w = load(files[0])
        prev_i = int(files[0][-7:-4])
        for f in files[1:]:
            cur, w = load(f)
            i = int(f[-7:-4])
            dx, dy, q = shift(prev, cur)
            scale = 1280.0 / w
            mag = float(np.hypot(dx, dy)) * scale
            dt = times.get(i, 0) - times.get(prev_i, 0)
            rows.append((i, dx * scale, dy * scale, mag, dt, q))
            prev, prev_i = cur, i
        print(f'== {name}: {len(rows)} pairs')
        print('  ' + ' '.join(f'{m:.1f}' for _, _, _, m, _, _ in rows))
        print('  ms: ' + ' '.join(f'{dt:.1f}' for *_, dt, _ in rows))
        mags = np.array([r[3] for r in rows])
        # Cuts (a jump of over 60 px) aren't camera motion.
        pan = mags[mags < 60]
        moving = pan[pan >= 0.5]
        if len(moving) >= 5:
            step = float(np.median(moving))
            held = int((pan < 0.5).sum())
            # The gaps between frames where the camera moved: 1 = every frame, 4 = 30 a second at 120.
            idx = [k for k, m in enumerate(mags) if 0.5 <= m < 60]
            gaps = np.diff(idx)
            gap = float(np.median(gaps)) if len(gaps) else float('nan')
            cv = float(moving.std() / moving.mean())
            print(f'  pan: moves on {len(moving)} of {len(pan)} frames (median gap {gap:.0f}), '
                  f'{held} held; step {step:.1f} px (cv {cv:.2f}), {step / gap:.1f} px per frame on average')
        else:
            print(f'  still: {len(moving)} of {len(pan)} frames move 0.5 px or more')


if __name__ == '__main__':
    main()
