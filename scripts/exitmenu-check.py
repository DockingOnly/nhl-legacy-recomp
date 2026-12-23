"""Check the menu patches (src/nhllegacy_exitmenu.cpp) against the game data.

The main menu's items come from an EA APT movie (mainmenuitems.big in boot.big): ActionScript
bytecode in file "0" (Apt Data), strings in file "1" (Apt constant file). The game relocates the
bytecode in place after loading (sub_82482170: pointer operands are file offsets until then), and
the C++ hook patches the movie just before that. This script:

  1. reads mainmenuitems.big out of game/extracted (read-only; nothing is written next to it),
  2. assembles the patch from the description below and checks it matches the byte tables in
     src/nhllegacy_exitmenu.cpp (so the two can't drift),
  3. checks the original bytes at every patch site and the signature hash the hook uses,
  4. applies the patch, walks the whole top-level action block the way the game's relocator
     does (same operand sizes and alignment) and disassembles it, asserting that every
     instruction boundary, function size and jump target outside the patched function is
     unchanged, that the new function decodes as intended, and that every pointer it adds
     points at the intended string,
  5. prints the patched region (and writes the listing to --out, if given: use the scratchpad),
  6. does 3 and 4 for the two HUT movies whose online items are cut (futmenuitems.big and
     fcc_tutorial.big in cache.big), with the cuts as the C++ has them, and checks which items go.

Usage:
  python scripts/exitmenu-check.py [--game game/extracted] [--out <dir>] [--emit-cpp]

--emit-cpp prints the C++ byte tables for the current assembly (to paste after a change).

(Until 2026-12-14 the same patch went into the in-match pause menu, offlinepause.big; it moved to
the main menu, and the pause menu is the game's own again. See git history for that version.)
"""

import argparse
import mmap
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CPP = ROOT / 'src' / 'nhllegacy_exitmenu.cpp'

# ---------------------------------------------------------------------------------------------
# Archives
# ---------------------------------------------------------------------------------------------


def refpack(src: bytes) -> bytes:
    flags = src[0]
    assert src[1] == 0xFB, src[:2].hex()
    i = 2
    i += 4 if flags & 0x80 else 3  # uncompressed size
    if flags & 0x01:
        i += 4 if flags & 0x80 else 3
    out = bytearray()
    n = len(src)
    while i < n:
        b0 = src[i]
        if b0 < 0x80:
            b1 = src[i + 1]; i += 2
            lit = b0 & 3; out += src[i:i + lit]; i += lit
            cnt = ((b0 >> 2) & 7) + 3; dist = ((b0 & 0x60) << 3) + b1 + 1
        elif b0 < 0xC0:
            b1, b2 = src[i + 1], src[i + 2]; i += 3
            lit = b1 >> 6; out += src[i:i + lit]; i += lit
            cnt = (b0 & 0x3F) + 4; dist = ((b1 & 0x3F) << 8) + b2 + 1
        elif b0 < 0xE0:
            b1, b2, b3 = src[i + 1], src[i + 2], src[i + 3]; i += 4
            lit = b0 & 3; out += src[i:i + lit]; i += lit
            cnt = ((b0 & 0x0C) << 6) + b3 + 5; dist = ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1
        elif b0 < 0xFC:
            lit = ((b0 & 0x1F) << 2) + 4; i += 1; out += src[i:i + lit]; i += lit
            continue
        else:
            lit = b0 & 3; i += 1; out += src[i:i + lit]; i += lit
            break
        s = len(out) - dist
        for k in range(cnt):
            out.append(out[s + k])
    return bytes(out)


def eb_entries(data):
    """(name, offset, size) of each file in an EA 'EB' v3 archive (see vp6-check.py)."""
    count = int.from_bytes(data[4:8], 'big')
    shift = data[10]
    names_at, name_len = int.from_bytes(data[12:16], 'big'), data[20]
    for k in range(count):
        e = 0x30 + 16 * k
        offset = int.from_bytes(data[e:e + 4], 'big') << shift
        size = int.from_bytes(data[e + 8:e + 12], 'big')
        n = names_at + 2 + k * name_len
        yield bytes(data[n:n + name_len - 1]).split(b'\0')[0].decode('ascii', 'replace'), offset, size


def bigf_files(d: bytes) -> dict:
    """Files of a BIGF archive (big-endian count at +8, entries from +16), RefPack unpacked."""
    assert d[:4] == b'BIGF'
    count = int.from_bytes(d[8:12], 'big')
    p, out = 16, {}
    for _ in range(count):
        off, size = struct.unpack('>II', d[p:p + 8]); p += 8
        e = d.index(b'\0', p); name = d[p:e].decode('latin1'); p = e + 1
        b = d[off:off + size]
        out[name] = refpack(b) if len(b) > 2 and b[1] == 0xFB else b
    return out


def load_movie(game: Path, archive: str, name: str):
    with open(game / archive, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        for n, off, size in eb_entries(m):
            if n == name:
                files = bigf_files(bytes(m[off:off + size]))
                break
        else:
            raise SystemExit(f'{name} not found in {archive}')
    data, cfile = files['0'], files['1']
    assert data.startswith(b'Apt Data:1:7:4\x1a\0') and cfile.startswith(b'Apt constant file\x1a')
    _, count, _ = struct.unpack('>III', cfile[20:32])
    consts = []
    for i in range(count):
        t, v = struct.unpack('>II', cfile[32 + 8 * i:40 + 8 * i])
        consts.append(cfile[v:cfile.index(b'\0', v)].decode('latin1') if t == 1 else f'<{t}:{v}>')
    return data, consts


# ---------------------------------------------------------------------------------------------
# Bytecode. Operand sizes are the game relocator's (sub_82482170: a jump table over opcodes
# 0x77-0xB9, everything else is one byte); "aligned" operands start at the next multiple of 4.
# Names: standard Flash opcodes where the meaning is certain; EA ones by how this file uses them.
# ---------------------------------------------------------------------------------------------
U8 = {0xA2: 'PushConst', 0xAE: 'PushValueOfVar', 0xAF: 'GetNamedMember', 0xB0: 'CallNamedFuncPop?',
      0xB1: 'CallNamedFunc?', 0xB2: 'CallNamedMethodPop', 0xB3: 'CallNamedMethod?', 0xB5: 'PushByte',
      0xB9: 'PushReg'}
U16 = {0xA3: 'PushConstW', 0xB6: 'PushShort?'}
FOUR = {0x77: 'op77', 0xB4: 'PushFloat?', 0xB7: 'PushLong?'}           # 4 bytes, not aligned
PTR = {0x8B: 'SetTarget', 0x8C: 'GotoLabel', 0xA1: 'PushStr', 0xA4: 'GetStrVar?',
       0xA5: 'GetStrMember?', 0xA6: 'SetStrVar?', 0xA7: 'SetStrMember?'}   # aligned pointer
I32 = {0x81: 'GotoFrame', 0x87: 'SetReg', 0x99: 'Jump', 0x9D: 'JumpIfTrue', 0x9F: 'op9F',
       0xB8: 'opB8', 0x94: 'With'}                                       # aligned int32
JUMPS = (0x99, 0x9D)
ONE = {0x00: 'End', 0x07: 'Stop', 0x0A: 'Add', 0x0B: 'Sub', 0x12: 'Not', 0x17: 'Pop',
       0x1C: 'GetVar', 0x1D: 'SetVar', 0x26: 'Trace', 0x3B: 'Delete2', 0x3C: 'DefLocal',
       0x3D: 'CallFunc', 0x3E: 'Return', 0x40: 'NewObject', 0x41: 'DefLocal2', 0x42: 'InitArray',
       0x43: 'InitObject', 0x47: 'Add2', 0x48: 'Less2', 0x49: 'Eq2', 0x4C: 'Dup', 0x4E: 'GetMember',
       0x4F: 'SetMember', 0x50: 'Inc', 0x52: 'CallMethod', 0x53: 'NewMethod',
       0x59: 'Push0', 0x5A: 'Push1', 0x5B: 'CallFuncPop', 0x5D: 'CallMethodPop',
       0x71: 'PushGlobal', 0x73: 'PushTrue', 0x74: 'PushFalse', 0x75: 'PushUndefined'}
MAGIC = bytes.fromhex('9876543212345678')


def align4(p):
    return (p + 3) & ~3


def cstr(data, p):
    return data[p:data.index(b'\0', p)].decode('latin1')


def walk(data, consts, start, stop_at_end=True, end=None):
    """Instructions from start, as (offset, length, text, info). Walks into function bodies
    like the relocator does; stops after End (0x00) at the top level, or at end."""
    out = []
    p = start
    depth_ends = []
    while True:
        if end is not None and p >= end:
            break
        while depth_ends and p >= depth_ends[-1]:
            assert p == depth_ends[-1], f'function body overrun at {p:05x}'
            depth_ends.pop()
        op = data[p]
        ind = '    ' * len(depth_ends)
        info = {'op': op}
        if op in U8:
            v = data[p + 1]; n = 2
            t = f'{U8[op]} {v}' + (f' {consts[v]!r}' if op not in (0xB5, 0xB9) else '')
            info['arg'] = v
        elif op in U16:
            v = struct.unpack('>H', data[p + 1:p + 3])[0]; n = 3
            t = f'{U16[op]} {v}' + (f' {consts[v]!r}' if op == 0xA3 else '')
            info['arg'] = v
        elif op in FOUR:
            n = 5; t = f'{FOUR[op]} {data[p + 1:p + 5].hex()}'
        elif op in PTR:
            q = align4(p + 1); v = struct.unpack('>I', data[q:q + 4])[0]; n = q + 4 - p
            t = f'{PTR[op]} @{v:04x} {cstr(data, v)!r}'
            info['ptr'] = v
        elif op in I32:
            q = align4(p + 1); v = struct.unpack('>i', data[q:q + 4])[0]; n = q + 4 - p
            if op in JUMPS:
                info['target'] = q + 4 + v
                t = f'{I32[op]} -> {q + 4 + v:05x}'
            else:
                t = f'{I32[op]} {v}'
        elif op in (0x88, 0x96):
            q = align4(p + 1); cnt, ptr = struct.unpack('>II', data[q:q + 8]); n = q + 8 - p
            t = f'{"ConstantPool" if op == 0x88 else "PushData"} {cnt} @{ptr:04x}'
        elif op in (0x9B, 0x8E):
            q = align4(p + 1)
            if op == 0x9B:
                name, npar, parp, size = struct.unpack('>IIII', data[q:q + 16]); hdr = 16; rf = None
            else:
                name, npar, rf, parp, size = struct.unpack('>IIIII', data[q:q + 20]); hdr = 20
            assert data[q + hdr:q + hdr + 8] == MAGIC, f'no DefFunc magic at {q + hdr:05x}'
            n = q + hdr + 8 - p
            info.update(name=name, npar=npar, parp=parp, size=size, body=p + n)
            t = (f'{"DefFunc" if op == 0x9B else "DefFunc2"} {cstr(data, name)!r} nparams={npar} '
                 f'params@{parp:04x} size={size}' + (f' regs/flags={rf:08x}' if rf is not None else ''))
            depth_ends.append(p + n + size)
        elif op in ONE or op < 0x77 or 0xB9 < op:
            n = 1; t = ONE.get(op, f'op{op:02x}')
        elif op in (0x83, 0x8F):
            raise AssertionError(f'unhandled opcode {op:02x} at {p:05x}')
        else:
            n = 1; t = f'op{op:02x}'  # 0x78-0xB9 ops the relocator treats as one byte
        out.append((p, n, ind + t, info))
        p += n
        if op == 0 and not depth_ends and stop_at_end:
            break
    assert not depth_ends, 'block ended inside a function'
    return out


# ---------------------------------------------------------------------------------------------
# The patch
# ---------------------------------------------------------------------------------------------
ARCHIVE, MOVIE_NAME = 'boot.big', 'mainmenuitems.big'
MOVIE_SIZE = 0x8492            # mainmenuitems Apt Data, unpacked
TOPLEVEL = 0xE4                # its top-level action block: 0xE4 .. End at 0x6940
TOPLEVEL_END = 0x6940
FUNC = 0x1EF9                  # DefFunc2 'DisableItemsForDemo' (demo only; deleted in retail)
FUNC_BODY = 0x1F18
FUNC_SIZE = 348
CALL_SITE = 0x67E9             # retail path: "delete DisableItemsForDemo"
EMPTY_STR = 0x7FE8             # the NUL after "DisableItemsForDemo" (that function's own empty
                               # parameter list points here too): stays, used as "" below
# String space (file offsets in the Apt Data). Two names of demo-only functions the retail script
# deletes; only their own DefFunc2 headers and 0-parameter lists point at them (checked below):
#   0x801C..0x8035: "OverrideHutMenuItemForDemo" (26 chars; its NUL at 0x8036 stays)
#   0x803C..0x8059: "OverrideUnicornMenuItemForDemo" (30 chars; its NUL at 0x805A stays)
# Retail then defines two never-called functions with new names: harmless, as the deletes by the
# old names find nothing.
LABEL_ID = 'PC_EXIT_GAME'
MSG_ID = 'PC_EXIT_GAME_MSG'
METHOD = 'ExitToDashboard'
SPLICE = 'splice'
METHODS_AT, METHODS_SLOT = 0x801C, 26
LABELS_AT, LABELS_SLOT = 0x803C, 30
METHOD_AT = METHODS_AT
SPLICE_AT = METHODS_AT + len(METHOD) + 1
LABEL_AT = LABELS_AT
MSG_AT = LABELS_AT + len(LABEL_ID) + 1
METHODS = (METHOD + '\0' + SPLICE + '\0').encode().ljust(METHODS_SLOT, b'\0')
LABELS = (LABEL_ID + '\0' + MSG_ID + '\0').encode().ljust(LABELS_SLOT, b'\0')
assert len(METHODS) == METHODS_SLOT and len(LABELS) == LABELS_SLOT
# The root menu as the script leaves it before the call site (pushed unconditionally at
# 0x4477..0x4564): [invite (dynamic), PLAY, COMMUNITY, CUSTOMIZE, FEATURED header, HUT,
# rivalry (dynamic), Be a Pro, NHL 94]. Index 4 is just after CUSTOMIZE.
INSERT_AT = 4
FILLER = 0x75                  # PushUndefined: one byte for the relocator, never executed

ORIG_CALL = bytes.fromhex('a303ce3b17')  # PushConstW 974 'DisableItemsForDemo'; Delete2; Pop
NEW_CALL = bytes.fromhex('59a303ce5b')   # Push0; PushConstW 974; CallFuncPop (= the demo path)

# Constant pool indices the new code uses (checked against the movie in main()).
C = {'name': 0, 'MenuCallback': 7, 'objMainMenu': 44, 'title': 227, '': 68, 'EA_ZONE': 78,
     'gRestoreMenu': 285, 'gStdPopup': 320, 'message': 339, 'nButtons': 342, 'defaultBtn': 343,
     'btnLabel0': 344, 'TXT_CANCEL': 345, 'callbackFunction0': 346, 'showByObj': 349,
     'TXT_OK': 364, 'arrRootMenu': 413, 'ION_GameSetup': 854, 'btnLabel1': 785,
     'callbackFunction1': 791, 'DisableItemsForDemo': 974}


def k8(name):
    """PushConst (one-byte index)."""
    assert C[name] < 0x100
    return f'a2{C[name]:02x}'


def k16(name):
    """PushConstW (two-byte index)."""
    return f'a3{C[name]:04x}'


class Asm:
    def __init__(self, at):
        self.at = at
        self.b = bytearray()

    @property
    def pos(self):
        return self.at + len(self.b)

    def raw(self, h):
        self.b += bytes.fromhex(h) if isinstance(h, str) else h

    def aligned(self, op, value):
        self.b.append(op)
        while self.pos % 4:
            self.b.append(0)
        self.b += struct.pack('>I', value)

    def deffunc(self, body_fn):
        """DefFunc '' (0x9B) with no parameters; body_fn(asm) emits the body."""
        self.b.append(0x9B)
        while self.pos % 4:
            self.b.append(0)
        size_at = len(self.b) + 12
        self.b += struct.pack('>IIII', EMPTY_STR, 0, EMPTY_STR, 0) + MAGIC
        start = len(self.b)
        body_fn(self)
        struct.pack_into('>I', self.b, size_at, len(self.b) - start)


def assemble_body():
    """New body of DisableItemsForDemo (exactly FUNC_SIZE bytes at FUNC_BODY):

      objMainMenu.arrRootMenu.splice(4, 0, {name: "PC_EXIT_GAME", MenuCallback: function() {
        _global.EA_ZONE.gStdPopup.showByObj({title: '', message: "PC_EXIT_GAME_MSG",
            nButtons: 2, defaultBtn: 1,
            btnLabel0: 'TXT_OK', callbackFunction0: function() {
              _global.ION_GameSetup["ExitToDashboard"](); },
            btnLabel1: 'TXT_CANCEL', callbackFunction1: _global.gRestoreMenu});
      }});
      return undefined;

    The popup is built like the script's own (the roster reset one: title '', Cancel calls
    _global.gRestoreMenu); Cancel is the default button."""
    a = Asm(FUNC_BODY)
    a.raw(k8('name'))
    a.aligned(0xA1, LABEL_AT)                    # PushStr "PC_EXIT_GAME"
    a.raw(k8('MenuCallback'))

    def menu_callback(a):
        a.raw(k8('title') + k8(''))
        a.raw(k16('message'))
        a.aligned(0xA1, MSG_AT)                  # PushStr "PC_EXIT_GAME_MSG"
        a.raw(k16('nButtons') + 'b502')          # PushByte 2
        a.raw(k16('defaultBtn') + '5a')          # Push1
        a.raw(k16('btnLabel0') + k16('TXT_OK'))
        a.raw(k16('callbackFunction0'))

        def exit_fn(a):
            a.raw('5971' + k16('ION_GameSetup') + '4e')  # Push0; PushGlobal; ...; GetMember
            a.aligned(0xA1, METHOD_AT)           # PushStr "ExitToDashboard"
            a.raw('5217')                        # CallMethod; Pop

        a.deffunc(exit_fn)
        a.raw(k16('btnLabel1') + k16('TXT_CANCEL'))
        a.raw(k16('callbackFunction1') + '71' + k16('gRestoreMenu') + '4e')
        a.raw('b50843')                          # PushByte 8; InitObject
        a.raw(f'5a71af{C["EA_ZONE"]:02x}' + k16('gStdPopup') + '4e' + k16('showByObj') + '5d')

    a.deffunc(menu_callback)
    a.raw('b50243')                              # PushByte 2; InitObject -> the item
    a.raw(f'59b5{INSERT_AT:02x}b503ae{C["objMainMenu"]:02x}' + k16('arrRootMenu') + '4e')
    a.aligned(0xA1, SPLICE_AT)                   # PushStr "splice"
    a.raw('5d')                                  # CallMethodPop
    a.raw('753e')                                # PushUndefined; Return
    assert len(a.b) <= FUNC_SIZE, f'body is {len(a.b)} bytes, budget {FUNC_SIZE}'
    used = len(a.b)
    a.b += bytes([FILLER]) * (FUNC_SIZE - used)
    return bytes(a.b), used


def patch_list(movie):
    body, used = assemble_body()
    return [
        (CALL_SITE, ORIG_CALL, NEW_CALL),
        (FUNC_BODY, movie[FUNC_BODY:FUNC_BODY + FUNC_SIZE], body),
        (METHODS_AT, movie[METHODS_AT:METHODS_AT + METHODS_SLOT], METHODS),
        (LABELS_AT, movie[LABELS_AT:LABELS_AT + LABELS_SLOT], LABELS),
    ], used


# HUT's movies in cache.big: the C++ tables' prefix, the action block, and the names the cuts take out.
CUTS = [
    ('futmenuitems.big', 'HutMenu', 0x78, 0x1FEC,
     ['HUT_ONLINE_SEASONS', 'HUT_PAF_ONLINE_GAME', 'TXT_HUT_TUTORIAL_ONLINE_SEASONS', 'Leaderboards',
      'FUT_PAF_RECORDS']),
    ('fcc_tutorial.big', 'Tutorial', 0xEBC, 0x1D51, ['TUTORIAL_SEASONS', 'TUTORIAL_SEASONS']),
]
# What the cuts drop besides: the same for every item.
CUT_PLUMBING = {'name', 'screenID', 'id', 'push', 'ltxt', 'objFCCGameMenu', 'arrStats',
                'TUTORIAL_MENU_TYPE_SCREEN_ID'}


def check_cuts(game, tables):
    text = CPP.read_text(encoding='utf-8')
    for name, prefix, start, end, gone in CUTS:
        movie, consts = load_movie(game, 'cache.big', name)
        assert movie[start:start + 12] == tables[f'k{prefix}PoolOp'], name
        assert f'k{prefix}Hashed[] = {{{{0x{start:X}u, 0x{end:X}u}}}};' in text, name
        sig = fnv1a64([movie[start:end]])
        assert f'k{prefix}PoolOp, k{prefix}Hashed, 0x{sig:016X}ull, k{prefix}Edits}}' in text, name
        block = re.search(rf'k{prefix}Edits\[\] = \{{(.*?)\n\}};', text, re.S).group(1)
        edits = [(int(a, 16), int(b, 16), tables[t]) for a, b, t in
                 re.findall(r'\{0x(\w+)u, 0x(\w+)u, (\w+)\}', block)]
        patched = bytearray(movie)
        for a, b, new in edits:
            patched[a:b] = new.ljust(b - a, bytes([FILLER]))
        assert len(edits) == block.count('{') and len(patched) == len(movie)

        old, new = (walk(d, consts, start) for d in (movie, bytes(patched)))
        assert old[-1][0] == new[-1][0] == end - 1

        def cut(p):
            return any(a <= p < b for a, b, _ in edits)
        # The same instructions outside the cuts, and no jump into the middle of one.
        assert [i[:2] for i in old if not cut(i[0])] == [i[:2] for i in new if not cut(i[0])], name
        starts = {i[0] for i in new}
        for p, _, _, info in new:
            if 'target' in info:
                assert info['target'] in starts and not cut(info['target']), (name, hex(p))
        # A cut that jumps lands on its own end.
        for a, b, code in edits:
            assert code[0] != 0x99 or next(i[3]['target'] for i in new if i[0] == a) == b, hex(a)
        dropped = [t.split("'")[1] for p, _, t, _ in old if cut(p) and "'" in t]
        assert [t for t in dropped if t not in CUT_PLUMBING] == gone, (name, dropped)
        print(f'{name}: {len(edits)} edits, signature 0x{sig:016X}, without {", ".join(gone)}')


# The hook's signature: FNV-1a 64 over the pristine bytecode and the string area it rewrites.
SIG_RANGES = [(TOPLEVEL, TOPLEVEL_END + 1), (0x7FD4, 0x8060)]


def fnv1a64(chunks):
    h = 0xCBF29CE484222325
    for c in chunks:
        for x in c:
            h = ((h ^ x) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


# ---------------------------------------------------------------------------------------------
# C++ tables
# ---------------------------------------------------------------------------------------------
def cpp_array(name, data):
    lines = []
    for k in range(0, len(data), 16):
        lines.append('    ' + ' '.join(f'0x{x:02X},' for x in data[k:k + 16]))
    return f'constexpr u8 {name}[] = {{\n' + '\n'.join(lines) + '\n};'


def read_cpp_tables():
    text = CPP.read_text(encoding='utf-8')
    tables = {}
    for m in re.finditer(r'constexpr u8 (k\w+)\[\] = \{([^}]*)\};', text):
        tables[m.group(1)] = bytes(int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]{2})', m.group(2)))
    consts = {}
    for m in re.finditer(r'constexpr (?:u32|u64) (k\w+) = (0x[0-9A-Fa-f]+)(?:ull|u)?;', text):
        consts[m.group(1)] = int(m.group(2), 16)
    return tables, consts


# ---------------------------------------------------------------------------------------------
def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', default=str(ROOT / 'game' / 'extracted'))
    ap.add_argument('--out', help='directory for the listing (use the scratchpad)')
    ap.add_argument('--emit-cpp', action='store_true')
    args = ap.parse_args()
    game = Path(args.game)

    movie, consts = load_movie(game, ARCHIVE, MOVIE_NAME)
    assert len(movie) == MOVIE_SIZE, hex(len(movie))
    for k, v in C.items():
        assert consts[v] == k, (v, consts[v], k)

    # Original layout the patch depends on.
    assert cstr(movie, 0x7FD4) == 'DisableItemsForDemo' and movie[EMPTY_STR:EMPTY_STR + 4] == bytes(4)
    assert cstr(movie, METHODS_AT) == 'OverrideHutMenuItemForDemo' and movie[0x8036:0x803C] == bytes(6)
    assert cstr(movie, LABELS_AT) == 'OverrideUnicornMenuItemForDemo' and movie[0x805A:0x8060] == bytes(6)
    orig = walk(movie, consts, TOPLEVEL)
    orig_at = {p: (n, info) for p, n, _, info in orig}
    assert orig[-1][0] == TOPLEVEL_END and orig[-1][3]['op'] == 0
    # Every DefFunc header field (name, parameter list) and pointer operand, by its file offset.
    fields = {}
    for p, (n, info) in orig_at.items():
        if info['op'] in (0x9B, 0x8E):
            q = align4(p + 1)
            fields[q] = ('name', p, info)
            fields[q + (8 if info['op'] == 0x9B else 12)] = ('params', p, info)
        if 'ptr' in info:
            fields[align4(p + 1)] = ('operand', p, info)

    def pointers_into(lo, hi):
        out = []
        for v in range(lo, hi):
            out += [(h, v) for h in (m.start() for m in re.finditer(re.escape(struct.pack('>I', v)), movie))
                    if h % 4 == 0]
        return sorted(out)
    # Who points into the two rewritten slots: any aligned big-endian word in the file (pointer
    # operands are always aligned; unaligned matches are pieces of other fields). Allowed: the
    # function's own name (renamed) and 0-parameter lists (never read).
    seen = []
    for lo, size, owner in ((METHODS_AT, METHODS_SLOT, 0x21A5), (LABELS_AT, LABELS_SLOT, 0x2240)):
        for h, v in pointers_into(lo, lo + size):
            kind, p, info = fields[h]           # KeyError: something else points in there
            if kind == 'params':
                assert info['npar'] == 0, (hex(h), hex(v))
            else:
                assert kind == 'name' and p == owner and v == lo, (kind, hex(p), hex(v))
            seen.append((h, v, f'{kind} of the function at {p:05x}'))
    print('Pointers into the rewritten string slots:\n' +
          '\n'.join(f'  {h:05x} -> {v:04x}: {k}' for h, v, k in seen))
    assert len(seen) == 4
    f = orig_at[FUNC][1]
    assert f['op'] == 0x8E and f['size'] == FUNC_SIZE and f['body'] == FUNC_BODY
    assert cstr(movie, f['name']) == 'DisableItemsForDemo' and f['npar'] == 0
    assert movie[CALL_SITE:CALL_SITE + 5] == ORIG_CALL and CALL_SITE in orig_at
    # The call site is on the retail path: gIsDemo is false there (JumpIfTrue at 0x6767 lands
    # on "delete DISABLED_ITEMS" just before it).
    assert orig_at[0x6767][1]['target'] == 0x67E4 and CALL_SITE == 0x67E4 + 5
    # objMainMenu.arrRootMenu is a new Array at 0x31A5, and the nine root pushes (0x4477..0x4564)
    # are all before the call site at the top level (no branch into or around them). The other
    # top-level arrRootMenu use before the call site, at 0x6678, only reads it (DISABLED_ITEMS).
    root_pushes = [p for p, n, t, info in orig if t == "PushConstW 413 'arrRootMenu'"
                   and 0x4400 < p < 0x4600]
    assert len(root_pushes) == 9, [hex(p) for p in root_pushes]
    assert not [p for p, (n, info) in orig_at.items()
                if 'target' in info and root_pushes[0] - 0x20 < info['target'] <= root_pushes[-1]]
    names = [orig[i + 1][2] for i, (p, n, t, _) in enumerate(orig)
             if 0x4477 <= p < 0x4565 and t == "PushConst 0 'name'"]
    assert names == ["PushConst 68 ''", "PushConstW 447 'TXT_PLAY_ROOT'",
                     "PushConstW 449 'TXT_COMMUNITY'", "PushConstW 454 'TXT_CUSTOMIZATION'",
                     "PushConstW 729 'FUT_LiveTournaments'", "PushConstW 423 'TXT_HUT'",
                     "PushConst 68 ''", "PushConstW 440 'TXT_BE_A_PRO_MODE'",
                     "PushConstW 711 'TXT_CLASSIC_MODE'"], names
    assert names[INSERT_AT - 1].endswith("'TXT_CUSTOMIZATION'")

    patches, used = patch_list(movie)
    sig = fnv1a64(movie[a:b] for a, b in SIG_RANGES)

    body = patches[1][2][:used]
    pool = movie[TOPLEVEL:TOPLEVEL + 12]  # ConstantPool 992 @0x69B4 (a file offset until relocated)
    assert pool.hex() == '88000000000003e0000069b4', pool.hex()
    tables_now = {'kPoolOp': pool, 'kCallSiteNew': patches[0][2],
                  'kBodyCode': body, 'kMethodsNew': patches[2][2], 'kLabelsNew': patches[3][2]}
    consts_now = {'kMovieSize': MOVIE_SIZE, 'kCallSiteAt': CALL_SITE,
                  'kBodyAt': FUNC_BODY, 'kBodySize': FUNC_SIZE, 'kMethodsAt': METHODS_AT,
                  'kLabelsAt': LABELS_AT, 'kFiller': FILLER, 'kSignature': sig}
    if args.emit_cpp:
        for k, v in consts_now.items():
            print(f'constexpr u64 {k} = 0x{v:016X}ull;' if k == 'kSignature'
                  else f'constexpr u32 {k} = 0x{v:X}u;')
        for k, v in tables_now.items():
            print(cpp_array(k, v))
        ranges = ', '.join(f'{{0x{a:X}u, 0x{b:X}u}}' for a, b in SIG_RANGES)
        print(f'constexpr Range kSigRanges[] = {{{ranges}}};')
        return 0

    # The C++ tables must be exactly this patch.
    tables, cconsts = read_cpp_tables()
    for k, v in tables_now.items():
        assert tables.get(k) == v, f'{k} in {CPP.name} differs from the assembly (--emit-cpp)'
    for k, v in consts_now.items():
        assert cconsts.get(k) == v, f'{k} in {CPP.name} is {cconsts.get(k)}, expected {v:#x}'
    ranges = ', '.join(f'{{0x{a:X}u, 0x{b:X}u}}' for a, b in SIG_RANGES)
    cpp_text = CPP.read_text(encoding='utf-8')
    assert f'kSigRanges[] = {{{ranges}}};' in cpp_text, 'kSigRanges differs'
    # The localizer hook's ids are the strings the bytecode pushes.
    assert f'constexpr char kLabelId[] = "{LABEL_ID}";' in cpp_text, 'kLabelId differs'
    assert f'constexpr char kMessageId[] = "{MSG_ID}";' in cpp_text, 'kMessageId differs'
    print(f'{CPP.name}: tables match the assembly; signature 0x{sig:016X}')

    patched = bytearray(movie)
    for at, old, new in patches:
        assert len(old) == len(new) and patched[at:at + len(old)] == old
        patched[at:at + len(new)] = new
    patched = bytes(patched)
    assert fnv1a64(patched[a:b] for a, b in SIG_RANGES) != sig  # a second load won't repatch

    new = walk(patched, consts, TOPLEVEL)
    new_at = {p: (n, info) for p, n, _, info in new}
    # Outside the function body, the instruction stream is the same (boundaries, sizes, jumps).
    lo, hi = FUNC_BODY, FUNC_BODY + FUNC_SIZE

    def outside(at):
        return [(p, n) for p, (n, _) in at.items()
                if not lo <= p < hi and not CALL_SITE <= p < CALL_SITE + len(NEW_CALL)]
    assert outside(orig_at) == outside(new_at), 'instruction boundaries changed outside the patch'
    assert CALL_SITE + len(NEW_CALL) in new_at and CALL_SITE in new_at
    for p, (n, info) in new_at.items():
        if 'target' in info and not lo <= p < hi:
            assert orig_at[p][1]['target'] == info['target']
            assert info['target'] in new_at, f'jump at {p:05x} lands mid-instruction'
        if 'size' in info and not lo <= p < hi:
            assert orig_at[p][1]['size'] == info['size']
    assert new_at[FUNC][1]['size'] == FUNC_SIZE and lo in new_at and hi in new_at
    assert new[-1][0] == TOPLEVEL_END and new[-1][3]['op'] == 0

    # The call site now calls the function; the rest of the retail path is unchanged.
    seq = [(p, t.strip()) for p, n, t, _ in new if 0x67E4 <= p < 0x6816]
    print('Retail path after the gIsDemo test (0x67E4..0x6815):')
    for p, t in seq:
        print(f'  {p:05x}: {t}')
    assert [t for p, t in seq if p >= CALL_SITE][:3] == [
        'Push0', "PushConstW 974 'DisableItemsForDemo'", 'CallFuncPop']

    # The new body, instruction by instruction.
    body = [(p, n, t, info) for p, n, t, info in new if lo <= p < hi]
    texts = [t.strip() for _, _, t, _ in body]
    code = texts[:texts.index('Return') + 1]
    e = f'@{EMPTY_STR:04x}'
    expect = [
        "PushConst 0 'name'", f"PushStr @{LABEL_AT:04x} 'PC_EXIT_GAME'", "PushConst 7 'MenuCallback'",
        f"DefFunc '' nparams=0 params{e} size=*",
        "PushConst 227 'title'", "PushConst 68 ''",
        "PushConstW 339 'message'", f"PushStr @{MSG_AT:04x} 'PC_EXIT_GAME_MSG'",
        "PushConstW 342 'nButtons'", 'PushByte 2', "PushConstW 343 'defaultBtn'", 'Push1',
        "PushConstW 344 'btnLabel0'", "PushConstW 364 'TXT_OK'",
        "PushConstW 346 'callbackFunction0'",
        f"DefFunc '' nparams=0 params{e} size=*",
        'Push0', 'PushGlobal', "PushConstW 854 'ION_GameSetup'", 'GetMember',
        f"PushStr @{METHOD_AT:04x} 'ExitToDashboard'", 'CallMethod', 'Pop',
        "PushConstW 785 'btnLabel1'", "PushConstW 345 'TXT_CANCEL'",
        "PushConstW 791 'callbackFunction1'", 'PushGlobal', "PushConstW 285 'gRestoreMenu'",
        'GetMember', 'PushByte 8', 'InitObject',
        'Push1', 'PushGlobal', "GetNamedMember 78 'EA_ZONE'", "PushConstW 320 'gStdPopup'",
        'GetMember', "PushConstW 349 'showByObj'", 'CallMethodPop',
        'PushByte 2', 'InitObject',
        'Push0', f'PushByte {INSERT_AT}', 'PushByte 3', "PushValueOfVar 44 'objMainMenu'",
        "PushConstW 413 'arrRootMenu'", 'GetMember', f"PushStr @{SPLICE_AT:04x} 'splice'",
        'CallMethodPop',
        'PushUndefined', 'Return']
    assert len(code) == len(expect), (len(code), len(expect), code)
    for got, exp in zip(code, expect):
        assert re.fullmatch(re.escape(exp).replace(r'\*', r'\d+'), got), (got, exp)
    # Nested function sizes end exactly where intended.
    defs = [(p, n, info) for p, n, t, info in body if info['op'] == 0x9B]
    cb, ex = defs
    assert ex[2]['body'] + ex[2]['size'] == [p for p, _, t, _ in body
                                             if t.strip() == "PushConstW 785 'btnLabel1'"][0]
    assert cb[2]['body'] + cb[2]['size'] == [p for p, _, t, _ in body
                                             if t.strip() == 'PushByte 2'][-1]
    # Everything after Return is one-byte filler (walked by the relocator, never executed).
    ret = [p for p, _, t, _ in body if t.strip() == 'Return'][0]
    assert patched[ret + 1:hi] == bytes([FILLER]) * (hi - ret - 1)
    # Every pointer in the body is a file offset of the intended string; anonymous names are "".
    for p, n, t, info in body:
        if 'ptr' in info:
            assert cstr(patched, info['ptr']) in (LABEL_ID, MSG_ID, METHOD, SPLICE)
        if 'name' in info:
            assert cstr(patched, info['name']) == '' and info['npar'] == 0
    # The strings other code uses are untouched; the slots hold what the hook expects.
    assert patched[EMPTY_STR:EMPTY_STR + 4] == bytes(4) and cstr(patched, 0x7FD4) == 'DisableItemsForDemo'
    assert patched[0x8036:0x803C] == bytes(6) and patched[0x805A:0x8060] == bytes(6)
    assert cstr(patched, LABEL_AT) == LABEL_ID and cstr(patched, MSG_AT) == MSG_ID
    assert cstr(patched, METHOD_AT) == METHOD and cstr(patched, SPLICE_AT) == SPLICE

    listing = [f'{p:05x}: {t}' for p, n, t, _ in new if FUNC <= p <= ret]
    print(f'\nPatched DisableItemsForDemo (0x{FUNC:04X}, body 0x{lo:04X}..0x{hi:04X}, '
          f'{used} of {FUNC_SIZE} bytes used):')
    for line in listing:
        print('  ' + line)
    print(f'  ... {hi - ret - 1} filler bytes 0x{FILLER:02X} up to 0x{hi:04X}')
    print(f'\nSignature (FNV-1a 64 over {", ".join(f"{a:#x}..{b:#x}" for a, b in SIG_RANGES)}): '
          f'0x{sig:016X}')

    if args.out:
        out = Path(args.out)
        out.mkdir(parents=True, exist_ok=True)
        (out / 'mainmenuitems-patched.txt').write_text(
            '\n'.join(f'{p:05x}: {t}' for p, n, t, _ in new) + '\n', encoding='utf-8')
        print(f'\nFull listing: {out / "mainmenuitems-patched.txt"}')
    print()
    check_cuts(game, tables)
    print('\nOK')
    return 0


if __name__ == '__main__':
    sys.exit(main())
