#!/usr/bin/env python3
"""Late game frames at camera cuts, from a --nhllegacy.frame_csv recording.

    python scripts/cut-frames.py <csv> [from_s] [--list N] [--limit MS]

A cut is a `cut` event (src/nhllegacy_hooks.cpp: the main camera turned over 12 degrees, moved
over 4 units or changed its lens by over a quarter between two changes). A frame is late when its
swap interval is over 1.5x the median of the frames around it (the 120 frames before and after,
so 60 and 120 fps stretches are judged by their own rate). A cut's frames are the ones whose swap
ends within 4.5 median frames after it.

Prints how many cuts there were, how many had a late frame, the late frames at cuts and away from
them, and (with --list) the worst N cuts with their frame times and the render thread's GPU waits
(`gpuwait`) in that window.

--limit MS lists every frame over MS milliseconds and how long after the last cut it started, for M4's target (2026-12-17): at 120
fps no cut frame over 16.7 ms (a cut may hold the picture one extra refresh, never two), not
counting first sight (the match opening and its first stoppage cut); at 60 no late cut frames.
"""
import csv
import statistics
import sys

args = [a for a in sys.argv[1:] if not a.startswith('--')]
list_n = 0
if '--list' in sys.argv:
    list_n = int(sys.argv[sys.argv.index('--list') + 1])
    if str(list_n) in args:
        args.remove(str(list_n))
limit_ms = 0.0
if '--limit' in sys.argv:
    limit_ms = float(sys.argv[sys.argv.index('--limit') + 1])
    args.remove(sys.argv[sys.argv.index('--limit') + 1])
path = args[0]
start_ms = float(args[1]) * 1000 if len(args) > 1 else 0.0

swaps, cuts, waits = [], [], []
REASON = {'1': 'turn', '2': 'move', '3': 'lens', '4': 'odd'}
for r in csv.DictReader(open(path)):
    t = float(r['ms'])
    if t < start_ms:
        continue
    if r['event'] == 'swap':
        swaps.append(t)
    elif r['event'] == 'cut':
        cuts.append((t, REASON.get(r['a'], r['a']), 'step' if r['b'] == '1' else 'live'))
    elif r['event'] == 'gpuwait':
        waits.append((t, float(r['dur_ms'])))

iv = [swaps[i] - swaps[i - 1] for i in range(1, len(swaps))]  # iv[i-1] ends at swaps[i]
med = []
for i in range(len(iv)):
    w = iv[max(0, i - 120):i + 121]
    med.append(statistics.median(w))
late = [iv[i] > 1.5 * med[i] for i in range(len(iv))]

at_cut = [False] * len(iv)
rows = []
j0 = 0
for t, why, kind in cuts:
    while j0 < len(swaps) and swaps[j0] < t:
        j0 += 1
    worst, frames = 0.0, []
    j = j0
    while j < len(swaps) and j >= 1:
        m = med[j - 1]
        if swaps[j] - t > 4.5 * m:
            break
        at_cut[j - 1] = True
        frames.append(iv[j - 1])
        worst = max(worst, iv[j - 1] / m)
        j += 1
    gw = sum(d for wt, d in waits if t <= wt <= t + 50)
    rows.append((worst, t, why, kind, frames, gw))

n_late = sum(late)
late_at_cut = sum(1 for i in range(len(iv)) if late[i] and at_cut[i])
cuts_late = sum(1 for r in rows if r[0] > 1.5)
print(f'{path}: {len(iv)} frames, {len(cuts)} cuts ({sum(1 for c in cuts if c[2] == "live")} '
      f'in live play, {sum(1 for c in cuts if c[2] == "step")} stepped)')
print(f'  cuts with a late frame: {cuts_late} of {len(cuts)}')
print(f'  late frames: {n_late}, at cuts {late_at_cut}, elsewhere {n_late - late_at_cut}')
if list_n:
    print(f'  worst {list_n} cuts (time, why, kind, frame ms after the cut, GPU wait ms in 50 ms):')
    for worst, t, why, kind, frames, gw in sorted(rows, reverse=True)[:list_n]:
        print(f'    {t / 1000:8.2f} s {why:4s} {kind:4s} x{worst:4.2f}  '
              + ' '.join(f'{f:.1f}' for f in frames) + (f'  wait {gw:.1f}' if gw else ''))
if limit_ms:
    # Every frame over the limit, at a cut or not: a first-sight frame can end well past the cut
    # window above (it starts at the cut and runs 40-60 ms).
    over = [i for i in range(len(iv)) if iv[i] > limit_ms]
    print(f'  frames over {limit_ms:g} ms: {len(over)} (time, ms, ms from the last cut to the '
          f'frame start)')
    cut_t = [c[0] for c in cuts]
    for i in over:
        end, start = swaps[i + 1], swaps[i]
        k = max((j for j in range(len(cut_t)) if cut_t[j] <= end), default=None)
        since = f'{start - cut_t[k]:7.0f}' if k is not None else '  no cut'
        print(f'    {end / 1000:8.2f} s {iv[i]:5.1f} ms  {since}')
