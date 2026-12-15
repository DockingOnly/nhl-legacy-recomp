#!/usr/bin/env python3
"""Lists the game's shadow-filter pixel shaders in a shader dump and the constant holding the
shadow map's size in each, and checks a run's log against it.

    python scripts/shadow-ucode-scan.py [--dump out/shaderdump] [--log captures/<run>/nhllegacy.log]

A shadow-filter shader has 16 point fetches of tf15 at offsets of +-0.5 and +-1.5 texels on each
axis, from one coordinate register. Its weights are frac(coord * size + 0.5), and the size (768)
is a float literal the coordinate is multiplied by: in a vector mul or mad with a broadcast
constant, in two scalar mulsc, or in maxs (into the previous-scalar register) then muls_prev.
Candidates in the compiler's literal range (c224 and up) are the size; lower ones are the game's
own constants read where the register was reused.

With --log, each shader nhllegacy.shadow_detail marked ("shadow detail: shader") and each
constant the GPU scaled ("texture size constant", SDK patch 0012) is matched with the dump:
OK when the scaled component is the shader's literal candidate.
"""
import argparse, glob, os, re

tap = re.compile(r'tfetch2D \S+, r(\d+)\.([xyzw_]{2}), tf15,.*OffsetX=(-?[\d.]+), OffsetY=(-?[\d.]+)')


def scan(path):
    lines = open(path).read().splitlines()
    taps = [m for l in lines for m in [tap.search(l)]
            if m and m.group(3) in ('-1.5', '-0.5', '0.5', '1.5') and m.group(4) in ('-1.5', '-0.5', '0.5', '1.5')]
    if len(taps) != 16:
        return None
    reg, comps = taps[0].group(1), set(taps[0].group(2).replace('_', ''))
    found, prev_from_coord = [], False
    for l in lines:
        body = re.sub(r'^/\*.*?\*/', '', l).strip()
        scalar = body.startswith('+')
        body = re.sub(r'^\(!?p0\)\s*', '', body.lstrip('+').strip())
        m = re.match(r'(\w+)\s+(\S+),\s*(.*)$', body)
        if not m:
            continue
        op, dst, srcs = m.group(1), m.group(2), [s.strip() for s in m.group(3).split(',')]
        if op == 'maxs' and len(srcs) == 1 and re.match(r'r%s\.([xyzw])\1$' % reg, srcs[0]) and srcs[0][-1] in comps:
            prev_from_coord = True
            continue
        if op.startswith('muls_prev') and prev_from_coord:
            c = re.match(r'c(\d+)\.([xyzw])', srcs[0])
            if c:
                found.append((int(c.group(1)), c.group(2)))
            prev_from_coord = False
            continue
        if scalar:
            prev_from_coord = False
        if op in ('mul', 'mad') and len(srcs) >= 2:
            for t, c in ((srcs[0], srcs[1]), (srcs[1], srcs[0])):
                mt = re.match(r'r%s\.([xyzw]{4})$' % reg, t)
                mc = re.match(r'c(\d+)\.([xyzw])\2\2\2$', c)
                if mt and mc:
                    mask = dst.split('.')[1]
                    read = {mt.group(1)[k] for k in range(4) if mask[k] != '_'}
                    if comps <= read:
                        found.append((int(mc.group(1)), mc.group(2)))
        if op == 'mulsc' and len(srcs) == 2:
            mc = re.match(r'c(\d+)\.([xyzw])$', srcs[0])
            mt = re.match(r'r%s\.([xyzw])$' % reg, srcs[1])
            if mc and mt and mt.group(1) in comps:
                found.append((int(mc.group(1)), mc.group(2)))
    literal = sorted({f for f in found if f[0] >= 224})
    return reg, ''.join(sorted(comps)), literal


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dump', default='out/shaderdump')
    ap.add_argument('--log')
    a = ap.parse_args()
    shaders = {}
    for f in sorted(glob.glob(os.path.join(a.dump, 'shader_*.ucode.frag'))):
        r = scan(f)
        if r:
            shaders[os.path.basename(f)[7:23]] = r
    marked, scaled = set(), {}
    if a.log:
        for l in open(a.log, errors='replace'):
            m = re.search(r'shadow detail: shader ([0-9A-F]{16})', l)
            if m:
                marked.add(m.group(1))
            m = re.search(r'Shader ([0-9A-F]{16}): texture size constant c(\d+)\.([xyzw]) (\S+) times (\d+)', l)
            if m:
                scaled.setdefault(m.group(1), []).append((int(m.group(2)), m.group(3), m.group(4), m.group(5)))
    ok = bad = 0
    for h, (reg, comps, literal) in shaders.items():
        lit = ' '.join(f'c{c}.{k}' for c, k in literal) or '?'
        line = f'{h} r{reg}.{comps} size {lit}'
        if a.log:
            s = scaled.get(h)
            if s:
                got = {(c, k) for c, k, _, _ in s}
                good = len(literal) == 1 and got == set(literal)
                ok += good
                bad += not good
                line += '  scaled ' + ' '.join(f'c{c}.{k}={v}x{x}' for c, k, v, x in s) + ('  OK' if good else '  CHECK')
            else:
                line += '  marked, not drawn scaled' if h in marked else '  not seen'
        print(line)
    print(f'{len(shaders)} shadow-filter shaders in {a.dump}')
    if a.log:
        extra = sorted(marked - set(shaders))
        print(f'log: {len(marked)} marked, {len(scaled)} scaled: {ok} OK, {bad} to check; '
              f'{len(extra)} marked but not in the dump{": " + " ".join(extra) if extra else ""}')


main()
