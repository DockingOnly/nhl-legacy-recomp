"""Check the game's VP6 movie frames against ffmpeg's decode of the same streams.

Run the game with --nhllegacy.vp6_dump_dir=<dir>; it writes each movie it decodes as a .y4m file
(a<n>-... for a movie's video, c<n>-... for its alpha). This script finds which of the game's VP6
streams each dump came from (by its first 30 frames), decodes that stream with ffmpeg, and
compares every frame. Alpha dumps are matched against the movie's alpha chunks alone, and only
their Y plane (the alpha) is compared.

The game's decoder does its IDCT in VMX floats, so it is not bit-exact with ffmpeg: expect
differences of 1-5 on a small share of pixels (more where rounding adds up over a long run of
inter frames: one chroma block in the attract video reaches 10). Corrupt macroblocks, the bug
seen in other ports, show up as blocks with large differences, so a movie passes when no 8x8
luma (4x4 chroma) block in any frame differs by more than --block-limit at any pixel.

Usage:
  python scripts/vp6-check.py <dump dir> [--game game/extracted] [--report out.md]
"""

import argparse
import itertools
import mmap
import re
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
# Archives that hold VP6 streams (found by scanning every archive for MVhd chunks).
# How many of a dump's first frames pick its stream.
MATCH_FRAMES = 30
ARCHIVES = ['cacheboot.big', 'cachemovie.big', 'nocache.big']


def big_entries(data) -> list[tuple[str, int, int]]:
    """(name, offset, size) of every file in an EA 'EB' v3 archive (all fields big-endian).

    Header: 'EB', version, file count (+4), offset shift (+10), name table offset (+12) and
    size (+16), name length (+20). Entries start at 0x30, 16 bytes each: offset >> shift,
    0, size, hash. The name table holds one fixed-length name per entry, in entry order, from
    two bytes after its start.
    """
    count = int.from_bytes(data[4:8], 'big')
    shift = data[10]
    names_at, name_len = int.from_bytes(data[12:16], 'big'), data[20]
    out = []
    for k in range(count):
        e = 0x30 + 16 * k
        offset = int.from_bytes(data[e:e + 4], 'big') << shift
        size = int.from_bytes(data[e + 8:e + 12], 'big')
        n = names_at + 2 + k * name_len
        name = bytes(data[n:n + name_len - 1]).split(b'\0')[0].decode('ascii', 'replace')
        out.append((name, offset, size))
    return out


def extract_streams(game: Path, cache: Path) -> list[Path]:
    """Copies each VP6 movie (a file starting with an MVhd chunk) out of the archives once.

    Files are named <archive>-<offset>-<name>, e.g. nocache-6300ae20-environment_15_half.vp6.
    (An earlier version scanned for MVhd chunks and ran two movies together when the first had
    no audio end chunk, so 10 of the 49 movies were never matched; its cache list was streams.txt.)

    A movie with an alpha stream (ALhd, AL0K, AL0F chunks) also gets <name>.alpha.vp6: those
    chunks alone, renamed MVhd, MV0K, MV0F. ffmpeg ignores alpha chunks, but decodes this as a
    plain VP6 movie, and the game decodes alpha with a player of its own (player C), so its dumps
    match these streams like any other. (Cache list before alpha streams: movies.txt.)
    """
    cache.mkdir(parents=True, exist_ok=True)
    done = cache / 'streams-alpha.txt'
    if done.exists():
        return [cache / n for n in done.read_text().split()]
    names = []
    for archive in ARCHIVES:
        with open(game / archive, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
            for name, offset, size in big_entries(m):
                if m[offset:offset + 4] != b'MVhd' or m[offset + 8:offset + 12] != b'vp60':
                    continue
                file = f'{archive.split(".")[0]}-{offset:x}-{name}'
                movie = m[offset:offset + size]
                (cache / file).write_bytes(movie)
                names.append(file)
                alpha = alpha_stream(movie)
                if alpha:
                    (cache / (file[:-4] + '.alpha.vp6')).write_bytes(alpha)
                    names.append(file[:-4] + '.alpha.vp6')
    done.write_text('\n'.join(names))
    return [cache / n for n in names]


def alpha_stream(movie: bytes) -> bytes:
    """A movie's alpha chunks as a VP6 movie of their own (empty if it has none)."""
    out, i = bytearray(), 0
    while i + 8 <= len(movie):
        tag, size = movie[i:i + 4], int.from_bytes(movie[i + 4:i + 8], 'little')
        if size < 8:
            break
        if tag in (b'ALhd', b'AL0K', b'AL0F'):
            out += b'MV' + tag[2:] + movie[i + 4:i + size]
        i += size
    return bytes(out)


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


def match_stream(sample: list, streams: list[Path]) -> tuple[Path | None, float]:
    """The stream whose frames best match the dump's first frames (mean abs luma difference).

    sample holds (frame number, Y) pairs. Several frames, because some movies start alike: the
    _full arena clips share their first two frames exactly.
    """
    h, w = sample[0][1].shape
    last = max(n for n, _ in sample)
    best, best_err = None, float('inf')
    for s in streams:
        if stream_size(s) != (w, h):
            continue
        refs = [f[0] for f in ffmpeg_frames(s, w, h, last + 1)]
        pairs = [(refs[n], y) for n, y in sample if n < len(refs)]
        if len(pairs) < len(sample):
            continue
        err = sum(float(np.abs(r.astype(np.int16) - y).mean()) for r, y in pairs) / len(pairs)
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
    head = list(itertools.islice(frames, MATCH_FRAMES))
    if not head:
        return {'dump': dump.name, 'error': 'no frames'}
    h, w = head[0][1].shape
    stream, err = match_stream([(n, y) for n, y, _, _ in head], streams)
    if stream is None or err > 8:
        return {'dump': dump.name, 'error': f'no matching {w}x{h} stream (best mean diff {err:.1f})'}
    refs = list(ffmpeg_frames(stream, w, h))
    # The alpha is the Y plane: the game's alpha decode leaves U and V as they were (ffmpeg's are
    # flat 128), so only Y is compared.
    alpha = stream.name.endswith('.alpha.vp6')
    r = {'dump': dump.name, 'stream': stream.name, 'size': f'{w}x{h}', 'ref_frames': len(refs),
         'frames': 0, 'exact': 0, 'max_diff': 0, 'min_psnr': 99.0, 'bad_frames': [],
         'missing': 0}
    for number, *planes in itertools.chain(head, frames):
        if number >= len(refs):
            r['missing'] += 1
            continue
        r['frames'] += 1
        diffs = [np.abs(g.astype(np.int16) - f.astype(np.int16)) for g, f in zip(planes, refs[number])]
        if alpha:
            diffs = diffs[:1]
        m = max(int(d.max()) for d in diffs)
        r['exact'] += m == 0
        r['max_diff'] = max(r['max_diff'], m)
        r['min_psnr'] = min(r['min_psnr'], psnr(diffs[0]))
        bad = int((block_max(diffs[0]) > block_limit).sum())
        bad += sum(int((block_max(d, 4) > block_limit).sum()) for d in diffs[1:])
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
        if r.get('error') == 'no frames':
            # The game opened the movie and closed it before its first frame: nothing to check.
            lines.append(f'| {r["dump"]} | empty: closed before its first frame | | | | | | | skip |')
        elif 'error' in r:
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
    lines += ['', f'{len(dumps) - failed} of {len(dumps)} movies pass (empty dumps count as passing).']
    if a.report:
        a.report.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print(lines[-1])
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
