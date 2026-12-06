"""Check the game's VP6 movie frames against ffmpeg's decode of the same streams.

Run the game with --nhllegacy.vp6_dump_dir=<dir>; it writes each movie it decodes as a .y4m file.
This script finds which of the game's VP6 streams each dump came from (by its first frame),
decodes that stream with ffmpeg, and compares every frame.

The game's boot-intro decoder does its IDCT in VMX floats, so it is not bit-exact with ffmpeg:
expect differences of 1-3 on a small share of pixels. Corrupt macroblocks, the bug seen in other
ports, show up as 8x8 blocks with large differences, so a movie passes when no 8x8 luma block
in any frame differs by more than --block-limit at any pixel.

Usage:
  python scripts/vp6-check.py <dump dir> [--game game/extracted] [--report out.md]
"""

import argparse
import mmap
import re
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
# Archives that hold VP6 streams (found by scanning every archive for MVhd chunks).
ARCHIVES = ['cacheboot.big', 'cachemovie.big', 'nocache.big']
CHUNKS = {b'MVhd', b'MV0K', b'MV0F', b'ALhd', b'AL0K', b'AL0F', b'SCHl', b'SCCl', b'SCDl', b'SCEl'}


def extract_streams(game: Path, cache: Path) -> list[Path]:
    """Copies each EA VP6 stream (MVhd and the chunks after it) out of the archives once."""
    cache.mkdir(parents=True, exist_ok=True)
    done = cache / 'streams.txt'
    if done.exists():
        return [cache / n for n in done.read_text().split()]
    names = []
    for archive in ARCHIVES:
        with open(game / archive, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
            i = m.find(b'MVhd')
            while i != -1:
                if m[i + 8:i + 12] != b'vp60':
                    i = m.find(b'MVhd', i + 4)
                    continue
                j = i
                while j + 8 <= len(m):
                    tag, size = m[j:j + 4], int.from_bytes(m[j + 4:j + 8], 'little')
                    if tag not in CHUNKS or size < 8 or size > 0x400000:
                        break
                    j += size
                    if tag == b'SCEl':
                        break
                name = f'{archive.split(".")[0]}-{i:x}.vp6'
                (cache / name).write_bytes(m[i:j])
                names.append(name)
                i = m.find(b'MVhd', j)
    done.write_text('\n'.join(names))
    return [cache / n for n in names]


def stream_size(path: Path) -> tuple[int, int]:
    head = path.read_bytes()[:16]
    return int.from_bytes(head[12:14], 'little'), int.from_bytes(head[14:16], 'little')


def read_y4m(path: Path):
    """Yields (frame number, Y, U, V) from a dump. Frame numbers come from the Xn= parameter."""
    with open(path, 'rb') as f:
        header = f.readline().decode()
        w = int(re.search(r' W(\d+)', header).group(1))
        h = int(re.search(r' H(\d+)', header).group(1))
        size = w * h * 3 // 2
        index = 0
        while line := f.readline():
            m = re.search(rb'Xn=(\d+)', line)
            number = int(m.group(1)) if m else index
            data = f.read(size)
            if len(data) < size:
                break
            yield number, *split_planes(data, w, h)
            index += 1


def split_planes(data: bytes, w: int, h: int):
    a = np.frombuffer(data, np.uint8)
    y = a[:w * h].reshape(h, w)
    u = a[w * h:w * h * 5 // 4].reshape(h // 2, w // 2)
    v = a[w * h * 5 // 4:].reshape(h // 2, w // 2)
    return y, u, v


def ffmpeg_frames(stream: Path, w: int, h: int, count: int | None = None):
    """Yields (Y, U, V) for each frame of a stream, decoded by ffmpeg."""
    args = ['ffmpeg', '-v', 'error', '-i', str(stream), '-map', '0:v:0']
    if count:
        args += ['-frames:v', str(count)]
    args += ['-f', 'rawvideo', '-pix_fmt', 'yuv420p', '-']
    size = w * h * 3 // 2
    with subprocess.Popen(args, stdout=subprocess.PIPE) as p:
        while len(data := p.stdout.read(size)) == size:
            yield split_planes(data, w, h)


def match_stream(first_y: np.ndarray, number: int, streams: list[Path]) -> tuple[Path | None, float]:
    """The stream whose frame <number> is closest to the dump's first frame (mean abs difference)."""
    h, w = first_y.shape
    best, best_err = None, float('inf')
    for s in streams:
        if stream_size(s) != (w, h):
            continue
        ref = None
        for ref in ffmpeg_frames(s, w, h, number + 1):
            pass
        if ref is None:
            continue
        err = float(np.abs(ref[0].astype(np.int16) - first_y).mean())
        if err < best_err:
            best, best_err = s, err
    return best, best_err


def block_max(diff: np.ndarray, n: int = 8) -> np.ndarray:
    h, w = diff.shape
    return diff[:h - h % n, :w - w % n].reshape(h // n, n, w // n, n).max(axis=(1, 3))


def psnr(diff: np.ndarray) -> float:
    mse = float((diff.astype(np.float64) ** 2).mean())
    return 99.0 if mse == 0 else 10 * np.log10(255 * 255 / mse)


def check_dump(dump: Path, streams: list[Path], block_limit: int) -> dict:
    frames = read_y4m(dump)
    first = next(frames, None)
    if first is None:
        return {'dump': dump.name, 'error': 'no frames'}
    h, w = first[1].shape
    stream, err = match_stream(first[1], first[0], streams)
    if stream is None or err > 8:
        return {'dump': dump.name, 'error': f'no matching {w}x{h} stream (best mean diff {err:.1f})'}
    refs = list(ffmpeg_frames(stream, w, h))
    r = {'dump': dump.name, 'stream': stream.name, 'size': f'{w}x{h}', 'ref_frames': len(refs),
         'frames': 0, 'exact': 0, 'max_diff': 0, 'min_psnr': 99.0, 'bad_frames': [],
         'missing': 0}
    for number, *planes in [first, *frames]:
        if number >= len(refs):
            r['missing'] += 1
            continue
        r['frames'] += 1
        diffs = [np.abs(g.astype(np.int16) - f.astype(np.int16)) for g, f in zip(planes, refs[number])]
        m = max(int(d.max()) for d in diffs)
        r['exact'] += m == 0
        r['max_diff'] = max(r['max_diff'], m)
        r['min_psnr'] = min(r['min_psnr'], psnr(diffs[0]))
        bad = int((block_max(diffs[0]) > block_limit).sum())
        bad += int((block_max(diffs[1], 4) > block_limit).sum() + (block_max(diffs[2], 4) > block_limit).sum())
        if bad:
            r['bad_frames'].append((number, bad, m))
    r['ok'] = not r['bad_frames'] and r['frames'] > 0
    return r


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('dumps', type=Path)
    ap.add_argument('--game', type=Path, default=ROOT / 'game' / 'extracted')
    ap.add_argument('--cache', type=Path, default=ROOT / 'out' / 'vp6-streams')
    ap.add_argument('--block-limit', type=int, default=8,
                    help='largest pixel difference allowed in any 8x8 luma (4x4 chroma) block')
    ap.add_argument('--report', type=Path)
    a = ap.parse_args()

    streams = extract_streams(a.game, a.cache)
    dumps = sorted(a.dumps.glob('*.y4m'))
    if not dumps:
        print(f'No .y4m dumps in {a.dumps}')
        return 2
    lines = [f'# VP6 check: {a.dumps}', '',
             f'{len(streams)} streams in the game; a block fails if any pixel differs by more than {a.block_limit}.', '',
             '| Dump | Stream | Size | Frames | Exact | Max diff | Min Y PSNR | Bad frames | Result |',
             '|---|---|---|---|---|---|---|---|---|']
    failed = 0
    for d in dumps:
        r = check_dump(d, streams, a.block_limit)
        if 'error' in r:
            failed += 1
            lines.append(f'| {r["dump"]} | {r["error"]} | | | | | | | FAIL |')
        else:
            failed += not r['ok']
            bad = ', '.join(f'{n} ({b} blocks, max {m})' for n, b, m in r['bad_frames'][:5])
            if len(r['bad_frames']) > 5:
                bad += f', and {len(r["bad_frames"]) - 5} more'
            frames = f'{r["frames"]} of {r["ref_frames"]}' + (f', {r["missing"]} past the end' if r['missing'] else '')
            lines.append(f'| {r["dump"]} | {r["stream"]} | {r["size"]} | {frames} | {r["exact"]} | {r["max_diff"]} | '
                         f'{r["min_psnr"]:.1f} dB | {bad or "none"} | {"pass" if r["ok"] else "FAIL"} |')
        print(lines[-1], flush=True)
    lines += ['', f'{len(dumps) - failed} of {len(dumps)} movies pass.']
    if a.report:
        a.report.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print(lines[-1])
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
