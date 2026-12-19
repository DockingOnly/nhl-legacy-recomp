"""Builds Xbox 360 STFS (CON) packages from a folder, to test the save importer.

  stfs-pack.py pack <folder> <out> [--title-id 454109EC] [--content-type 1] [--profile-id HEX]
                    [--display-name TEXT] [--read-only] [--fragment] [--flip-active] [--seed N]
  stfs-pack.py gpd <out.gpd> --unlocked ID:FILETIME ... [--locked ID ...]

`pack` puts the folder's files (and subfolders) at the package root, the way a console stores a
save. The package is unsigned (a console would refuse it), but its hash tree is complete: every
data block's SHA-1 in a level 0 table, every level 0 table's in the level 1 table, the top
table's in the header, so a reader that checks them all can be tested.

The block layout is worked out by laying the blocks down in order (a hash table before each run
of 170 data blocks, the level 1 table after the first run), not with the formulas the importer
uses, so the two check each other. Options make the reader's harder cases:
  --read-only    one copy of each hash table (LIVE/PIRS style) instead of two;
  --fragment     data blocks allocated out of order, so every file follows its hash chain;
  --flip-active  the live copy of each hash table picked at random, the other filled with junk.

`gpd` writes a title database (XDBF) with achievement records, as a gamer profile holds for each
game played; pack it as 454109EC.gpd with --content-type 10000 --title-id FFFE07D1.
"""

import argparse
import hashlib
import os
import random
import struct
import sys
import time

BLOCK = 0x1000
PER_L0 = 170
PER_L1 = 170 * 170
HEADER_SIZE = 0x971A
END = 0xFFFFFF


def sha1(data):
    return hashlib.sha1(data).digest()


def fat_time(t):
    lt = time.localtime(t)
    date = ((max(lt.tm_year, 1980) - 1980) << 9) | (lt.tm_mon << 5) | lt.tm_mday
    tod = (lt.tm_hour << 11) | (lt.tm_min << 5) | (lt.tm_sec // 2)
    return date, tod


def le24(v):
    return struct.pack('<I', v)[:3]


def collect(folder):
    """Entries in table order (parents before children): (name, parent index, path or None)."""
    entries = []

    def walk(path, parent):
        for name in sorted(os.listdir(path)):
            full = os.path.join(path, name)
            if os.path.isdir(full):
                entries.append((name, parent, None, full))
                walk(full, len(entries) - 1)
            else:
                entries.append((name, parent, full, full))

    walk(folder, 0xFFFF)
    return entries


def pack(args):
    rng = random.Random(args.seed)
    entries = collect(args.folder)
    if not entries:
        sys.exit('nothing to pack')
    for name, _, _, _ in entries:
        if len(name.encode('ascii')) > 40:
            sys.exit(f'name too long for STFS: {name}')

    contents = [open(full, 'rb').read() if path else None for _, _, path, full in entries]
    dir_blocks = max(1, (len(entries) + 63) // 64)
    file_blocks = [((len(c) + BLOCK - 1) // BLOCK) if c is not None else 0 for c in contents]
    total = dir_blocks + sum(file_blocks)
    if total > PER_L1:
        sys.exit('this packer stops at two hash levels (28900 blocks, 113 MB)')

    order = list(range(total))
    if args.fragment:
        rng.shuffle(order)
    cursor = 0

    def take(n):
        nonlocal cursor
        blocks = order[cursor:cursor + n]
        cursor += n
        return blocks

    data = {}
    nxt = {}

    def chain(blocks, payload):
        for i, b in enumerate(blocks):
            data[b] = payload[i * BLOCK:(i + 1) * BLOCK].ljust(BLOCK, b'\0')
            nxt[b] = blocks[i + 1] if i + 1 < len(blocks) else END

    dir_chain = take(dir_blocks)
    starts = []
    for c, n in zip(contents, file_blocks):
        blocks = take(n)
        starts.append(blocks)
        if n:
            chain(blocks, c)

    table = bytearray()
    for (name, parent, path, full), c, blocks in zip(entries, contents, starts):
        raw = name.encode('ascii')
        contiguous = bool(blocks) and blocks == list(range(blocks[0], blocks[0] + len(blocks)))
        flags = len(raw) | (0x40 if contiguous else 0) | (0x80 if path is None else 0)
        date, tod = fat_time(os.path.getmtime(full))
        table += raw.ljust(40, b'\0') + bytes([flags])
        table += le24(len(blocks)) + le24(len(blocks)) + le24(blocks[0] if blocks else 0)
        table += struct.pack('>HIHHHH', parent, len(c) if c is not None else 0, date, tod, date, tod)
    chain(dir_chain, bytes(table))

    # Hash tables: level 0 for each run of 170 blocks, level 1 over them when there's more than one.
    copies = 1 if args.read_only else 2
    groups = (total + PER_L0 - 1) // PER_L0
    l0 = []
    for g in range(groups):
        t = bytearray(BLOCK)
        count = 0
        for i in range(PER_L0):
            b = g * PER_L0 + i
            if b >= total:
                break
            t[i * 24:i * 24 + 20] = sha1(data[b])
            t[i * 24 + 20:i * 24 + 24] = struct.pack('>I', 0x80000000 | nxt[b])  # in use, next
            count += 1
        struct.pack_into('>I', t, 0xFF0, count)
        l0.append(bytes(t))

    def active():
        return rng.randrange(2) if (args.flip_active and copies == 2) else 0

    l0_active = [active() for _ in l0]
    l1 = None
    l1_active = 0
    if groups > 1:
        t = bytearray(BLOCK)
        for g, table0 in enumerate(l0):
            t[g * 24:g * 24 + 20] = sha1(table0)
            info = (0x40000000 if l0_active[g] else 0) | min(PER_L0, total - g * PER_L0)
            t[g * 24 + 20:g * 24 + 24] = struct.pack('>I', info)
        struct.pack_into('>I', t, 0xFF0, total)
        l1 = bytes(t)
        l1_active = active()
        top, root_active = l1, l1_active
    else:
        top, root_active = l0[0], l0_active[0]

    def table_copies(table, live):
        junk = bytes(rng.randrange(256) for _ in range(BLOCK))
        if copies == 1:
            return [table]
        return [table, junk] if live == 0 else [junk, table]

    # Lay the blocks down: L0 table, its 170 data blocks; the L1 table comes after the first run.
    body = bytearray()
    for g in range(groups):
        if g == 1 and l1 is not None:
            for c in table_copies(l1, l1_active):
                body += c
        for c in table_copies(l0[g], l0_active[g]):
            body += c
        for b in range(g * PER_L0, min(total, (g + 1) * PER_L0)):
            body += data[b]

    header = bytearray(0xA000)
    header[0:4] = args.magic.encode('ascii').ljust(4)
    header[0x22C:0x234] = b'\xff' * 8  # first license: any profile
    struct.pack_into('>I', header, 0x340, HEADER_SIZE)
    struct.pack_into('>I', header, 0x344, int(args.content_type, 16))
    struct.pack_into('>I', header, 0x348, 1)
    struct.pack_into('>Q', header, 0x34C, len(body))
    struct.pack_into('>I', header, 0x360, int(args.title_id, 16))
    header[0x364:0x368] = bytes([2, 0, 1, 1])  # platform 360, disc 1 of 1
    header[0x36C:0x371] = bytes.fromhex('0102030405')
    struct.pack_into('>Q', header, 0x371, int(args.profile_id, 16))
    flags = (1 if copies == 1 else 0) | (2 if root_active else 0)
    descriptor = struct.pack('<BBBH', 0x24, 0, flags, dir_blocks) + le24(dir_chain[0])
    descriptor += sha1(top) + struct.pack('>II', total, 0)
    header[0x379:0x379 + 0x24] = descriptor
    name = (args.display_name or os.path.basename(os.path.normpath(args.folder))).encode('utf-16-be')
    header[0x411:0x411 + min(len(name), 0xFE)] = name[:0xFE]
    header[0x1691:0x1691 + 20] = 'NHL Legacy'.encode('utf-16-be')
    header[0x32C:0x340] = sha1(bytes(header[0x344:HEADER_SIZE]))
    with open(args.out, 'wb') as f:
        f.write(header)
        f.write(body)
    print(f'{args.out}: {len(entries)} entries, {total} blocks, {groups} level 0 tables, '
          f'{"read-only" if copies == 1 else "two copies"}'
          f'{", fragmented" if args.fragment else ""}{", flipped" if args.flip_active else ""}')


def gpd(args):
    records = []
    for item in args.unlocked:
        ident, filetime = item.split(':')
        records.append((int(ident), 0x20000 | 0x2, int(filetime)))
    for ident in args.locked:
        records.append((int(ident), 0x2, 0))
    entries = []
    blob = bytearray()
    for ident, flags, filetime in records:
        label = f'Achievement {ident}'.encode('utf-16-be') + b'\0\0'
        rec = struct.pack('>IIIIIQ', 0x1C, ident, ident, 10, flags, filetime) + label * 3
        entries.append((1, ident, len(blob), len(rec)))
        blob += rec
    sync = struct.pack('>QQ', 0, 0)
    entries.append((1, 0x100000000, len(blob), len(sync)))  # the achievements' sync list
    blob += sync
    table_len = len(entries) + 4
    out = struct.pack('>IIIIII', 0x58444246, 0x10000, table_len, len(entries), 1, 1)
    for ns, ident, offset, length in entries:
        out += struct.pack('>HQII', ns, ident, offset, length)
    out += bytes(18 * (table_len - len(entries)))
    out += struct.pack('>II', len(blob), 0xFFFFFFFF - len(blob))
    out += blob
    with open(args.out, 'wb') as f:
        f.write(out)
    print(f'{args.out}: {len(records)} achievements')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='command', required=True)
    p = sub.add_parser('pack')
    p.add_argument('folder')
    p.add_argument('out')
    p.add_argument('--title-id', default='454109EC')
    p.add_argument('--content-type', default='1')
    p.add_argument('--profile-id', default='E0000A1B2C3D4E5F')
    p.add_argument('--display-name')
    p.add_argument('--magic', default='CON ')
    p.add_argument('--read-only', action='store_true')
    p.add_argument('--fragment', action='store_true')
    p.add_argument('--flip-active', action='store_true')
    p.add_argument('--seed', type=int, default=1)
    p.set_defaults(func=pack)
    g = sub.add_parser('gpd')
    g.add_argument('out')
    g.add_argument('--unlocked', nargs='*', default=[])
    g.add_argument('--locked', nargs='*', default=[])
    g.set_defaults(func=gpd)
    args = parser.parse_args()
    args.func(args)


if __name__ == '__main__':
    main()
