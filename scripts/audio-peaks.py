"""Levels per channel in a REX_AUDIO_DUMP file (raw interleaved float32, 48 kHz).

  python scripts/audio-peaks.py <dump.raw> [--channels 6] [--skip 0] [--seconds 0]

Prints, per channel, the RMS, the peak, and the peaks of 10 ms windows at the 50th, 99th and
99.9th percentile. Transients (a 10 ms window at least 4 times its surrounding second's median
and above -30 dBFS: hits, whistles, horns) are counted and their median level given, which is
how check_volume runs are compared: checks are the loudest short sounds on the front and centre
channels in live play. A 6-channel dump needs the device opened at 6 channels: SDL_AUDIO_DRIVER=
dummy with SDL_AUDIO_CHANNELS=6.
"""

import argparse
import sys

import numpy as np

NAMES6 = ["FL", "FR", "C", "LFE", "SL", "SR"]


def db(x):
    return 20 * np.log10(np.maximum(x, 1e-9))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dump")
    ap.add_argument("--channels", type=int, default=6)
    ap.add_argument("--skip", type=float, default=0, help="seconds to skip at the start")
    ap.add_argument("--seconds", type=float, default=0, help="seconds to read (0: all)")
    a = ap.parse_args()

    data = np.fromfile(a.dump, dtype="<f4")
    data = data[: len(data) - len(data) % a.channels].reshape(-1, a.channels)
    rate = 48000
    data = data[int(a.skip * rate):]
    if a.seconds:
        data = data[: int(a.seconds * rate)]
    if not len(data):
        sys.exit("no samples")
    names = NAMES6 if a.channels == 6 else ["L", "R"][: a.channels]
    win = rate // 100
    n = len(data) // win
    print(f"{len(data) / rate:.1f} s, {a.channels} channels")
    print(f"{'ch':4} {'rms':>7} {'peak':>7} {'p50':>7} {'p99':>7} {'p99.9':>7} {'hits':>5} {'hit med':>8}")
    for c in range(a.channels):
        x = data[: n * win, c].reshape(n, win)
        peaks = np.abs(x).max(axis=1)
        rms = np.sqrt(np.mean(data[:, c].astype(np.float64) ** 2))
        # Transients: a window well above its surrounding second's median.
        hits = []
        for i in range(n):
            lo, hi = max(0, i - 50), min(n, i + 50)
            med = np.median(peaks[lo:hi])
            if peaks[i] > 4 * med and peaks[i] > 10 ** (-30 / 20) and (not hits or i - hits[-1] > 10):
                hits.append(i)
        hit_med = db(np.median(peaks[hits])) if hits else float("nan")
        print(f"{names[c]:4} {db(rms):7.1f} {db(peaks.max()):7.1f} {db(np.percentile(peaks, 50)):7.1f} "
              f"{db(np.percentile(peaks, 99)):7.1f} {db(np.percentile(peaks, 99.9)):7.1f} {len(hits):5} {hit_med:8.1f}")


if __name__ == "__main__":
    main()
