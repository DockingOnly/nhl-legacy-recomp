"""Lines up autoplay shots with the GPU time reports around them.

Run the game with --gpu.xenos.gpu_time_log=true and a short --gpu.xenos.gpu_time_log_ms (1000),
then:
    python scripts/gpu-by-shot.py captures/<run>            # every shot
    python scripts/gpu-by-shot.py captures/<run> s041 s042  # only these shots

Each row is the GPU report that ended next after the shot was taken (the second the shot falls in),
with the host GPU's busy share and its work by kind, in ms of GPU time per second, then per frame
(when the log has it): GPU busy time and the span from a frame's first list to its swap, in ms,
with how many frames went over 8.33 ms.
"""
import re
import sys
from datetime import datetime
from pathlib import Path

TS = re.compile(r'^(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d{3}) ')
GPU = re.compile(r'GPU time: lists ran (\d+) ms in ([\d.]+) s \((\d+)%\).*?draws (\d+), render '
                 r'targets (\d+), textures (\d+), uploads (\d+), primitives (\d+), resolves (\d+), '
                 r'swap (\d+)')
DETAIL = re.compile(r'GPU time detail: dumps (\d+), transfers (\d+), clears (\d+), readback (\d+) '
                    r'ms; (\d+) resolves.*?([\d.]+) Mpixels, (\d+) draws')
REPLAY = re.compile(r'GPU time: replayed commands: (.*)')
FRAMES = re.compile(r'GPU time: (\d+) frames; busy median ([\d.]+) p90 ([\d.]+) p99 ([\d.]+) max '
                    r'([\d.]+) ms, (\d+) over 8.33; first list to swap median ([\d.]+) p90 ([\d.]+) '
                    r'p99 ([\d.]+) max ([\d.]+) ms, (\d+) over')
SHOT = re.compile(r'autoplay [\d.]+s shot (\S+)')


def when(line):
    m = TS.match(line)
    return datetime.strptime(m.group(1), '%Y-%m-%d %H:%M:%S.%f') if m else None


def main():
    run = Path(sys.argv[1])
    want = set(sys.argv[2:])
    reports, shots = [], []
    for line in (run / 'nhllegacy.log').read_text(encoding='utf-8', errors='replace').splitlines():
        t = when(line)
        if not t:
            continue
        if m := GPU.search(line):
            busy, secs, pct, draws, rts, tex, upl, prim, res, swap = m.groups()
            reports.append({'t': t, 'secs': float(secs), 'pct': int(pct), 'draws': int(draws),
                            'tex': int(tex), 'upl': int(upl), 'res': int(res)})
        elif (m := DETAIL.search(line)) and reports:
            d, tr, cl, rb, nres, mpx, tdraws = m.groups()
            reports[-1].update(dumps=int(d), transfers=int(tr), clears=int(cl), readback=int(rb),
                               nres=int(nres), mpx=float(mpx), tdraws=int(tdraws))
        elif (m := REPLAY.search(line)) and reports:
            r = m.group(1)
            dm = re.search(r'DrawIndexedInstanced (\d+)', r)
            reports[-1]['indexed'] = int(dm.group(1)) if dm else 0
        elif (m := FRAMES.search(line)) and reports:
            g = m.groups()
            reports[-1].update(fmed=float(g[1]), fp90=float(g[2]), fmax=float(g[4]), fover=int(g[5]),
                               smed=float(g[6]), smax=float(g[9]), sover=int(g[10]))
        elif m := SHOT.search(line):
            shots.append((t, m.group(1)))
    print(f'{"shot":<16} {"busy":>5} {"draws":>6} {"xfer":>5} {"dump":>5} {"tex":>4} {"upl":>4} '
          f'{"resl":>4} {"rdbk":>4} {"resolves":>8} {"Mpx":>6} {"idx/s":>6} | frame busy med p90 max '
          f'over | span med max over')
    for t, name in shots:
        if want and name not in want:
            continue
        r = next((r for r in reports if r['t'] >= t), None)
        if not r:
            continue
        k = 1.0 / r['secs']
        print(f'{name:<16} {r["pct"]:>4}% {r["draws"] * k:>6.0f} {r.get("transfers", 0) * k:>5.0f} '
              f'{r.get("dumps", 0) * k:>5.0f} {r["tex"] * k:>4.0f} {r["upl"] * k:>4.0f} '
              f'{r["res"] * k:>4.0f} {r.get("readback", 0) * k:>4.0f} {r.get("nres", 0) * k:>8.0f} '
              f'{r.get("mpx", 0) * k:>6.0f} {r.get("indexed", 0) * k:>6.0f} |'
              + (f' {r["fmed"]:>5.2f} {r["fp90"]:>5.2f} {r["fmax"]:>5.2f} {r["fover"]:>3} |'
                 f' {r["smed"]:>5.2f} {r["smax"]:>6.2f} {r["sover"]:>3}' if 'fmed' in r else ''))


if __name__ == '__main__':
    main()
