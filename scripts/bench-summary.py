"""Summarise --nhllegacy.frame_log reports from a game log, for comparing benchmark runs.

    python scripts/bench-summary.py <log> [from_s]

Prints the game frame rate of each 5 s report, then a summary of the reports from from_s on
(default: the last 40%, the live play in bench-match.txt): mean frame rate, the slowest
report, late frames, the time the render thread waited for the GPU, and CPU per thread.
"""
import re, sys, statistics

log = open(sys.argv[1], encoding='utf-8', errors='replace').read().splitlines()
reports = []  # (fps, p99, max, late, ring_pct, threads)
cur = {}
for line in log:
    m = re.search(r'frames: game ([\d.]+)/s, mean [\d.]+ median [\d.]+ p99 ([\d.]+) max ([\d.]+) ms, (\d+) over', line)
    if m:
        cur = {'fps': float(m[1]), 'p99': float(m[2]), 'max': float(m[3]), 'late': int(m[4])}
        continue
    m = re.search(r'render thread waited (\d+) ms for the GPU \((\d+)%', line)
    if m and cur:
        cur['ring'] = int(m[2])
    m = re.search(r'frames: threads: (.*)', line)
    if m and cur:
        cur['threads'] = m[1]
        reports.append(cur)
        cur = {}
print(' '.join(f"{r['fps']:.0f}" for r in reports))
start = int(sys.argv[2]) // 5 if len(sys.argv) > 2 else int(len(reports) * 0.6)
tail = reports[start:]
if tail:
    fps = [r['fps'] for r in tail]
    print(f"from report {start}: {len(tail)} reports, game {statistics.mean(fps):.1f} fps "
          f"(slowest {min(fps):.1f}), p99 {statistics.median([r['p99'] for r in tail]):.2f} ms, "
          f"late {sum(r['late'] for r in tail)}, render thread waiting {statistics.mean([r.get('ring', 0) for r in tail]):.0f}%")
    print('threads (last report):', tail[-1]['threads'][:400])
