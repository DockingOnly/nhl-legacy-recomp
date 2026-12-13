"""Long game frames in a --nhllegacy.frame_csv recording: python scripts/long-frames.py <csv> [from_s]

Lists each game frame that took over 1.4x the median after from_s (default 70 s), and the gaps
between them, to see whether hitches come at a regular period.
"""
import csv, statistics, sys
rows = list(csv.DictReader(open(sys.argv[1])))
start = float(sys.argv[2]) * 1000 if len(sys.argv) > 2 else 70000
sw = [float(r['ms']) for r in rows if r['event'] == 'swap']
iv = [(sw[i], sw[i] - sw[i - 1]) for i in range(1, len(sw)) if sw[i] > start]
med = statistics.median(d for t, d in iv)
longs = [(t, d) for t, d in iv if d > med * 1.4]
print(f"{len(iv)} frames after {start/1000:.0f} s, median {med:.2f} ms, {len(longs)} long")
prev = None
for t, d in longs[:30]:
    print(f"  {t/1000:8.2f} s  {d:6.1f} ms" + (f"  (+{(t-prev)/1000:.2f} s)" if prev else ""))
    prev = t
