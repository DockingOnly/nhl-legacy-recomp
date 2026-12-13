"""Check the pause menu Exit Game patch (src/nhllegacy_exitmenu.cpp) against the game data.

The offline pause menu is an EA APT movie (offlinepause.big in cache.big): ActionScript bytecode
in file "0" (Apt Data), strings in file "1" (Apt constant file). The game relocates the bytecode
in place after loading (sub_82482170: pointer operands are file offsets until then), and the
C++ hook patches the movie just before that. This script:

  1. reads offlinepause.big out of game/extracted (read-only; nothing is written next to it),
  2. assembles the patch from the description below and checks it matches the byte tables in
     src/nhllegacy_exitmenu.cpp (so the two can't drift),
  3. checks the original bytes at every patch site and the signature hash the hook uses,
  4. applies the patch, walks the whole top-level action block the way the game's relocator
     does (same operand sizes and alignment) and disassembles it, asserting that every
     instruction boundary, function size and jump target outside the patched function is
     unchanged, that the new function decodes as intended, and that every pointer it adds
     points at the intended string,
  5. prints the patched region (and writes the listing to --out, if given: use the scratchpad).

Usage:
  python scripts/exitmenu-check.py [--game game/extracted] [--out <dir>] [--emit-cpp]

--emit-cpp prints the C++ byte tables for the current assembly (to paste after a change).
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
       0xB8: 'opB8'}                                                     # aligned int32
JUMPS = (0x99, 0x9D)
ONE = {0x00: 'End', 0x07: 'Stop', 0x0A: 'Add', 0x0B: 'Sub', 0x12: 'Not', 0x17: 'Pop',
       0x1C: 'GetVar', 0x1D: 'SetVar', 0x26: 'Trace', 0x3B: 'Delete2', 0x3C: 'DefLocal',
       0x3D: 'CallFunc', 0x3E: 'Return', 0x40: 'NewObject', 0x41: 'DefLocal2', 0x42: 'InitArray',
       0x43: 'InitObject', 0x47: 'Add2', 0x48: 'Less2', 0x49: 'Eq2', 0x4C: 'Dup', 0x4E: 'GetMember',
       0x4F: 'SetMember', 0x50: 'Inc', 0x52: 'CallMethod', 0x53: 'NewMethod',
       0x59: 'Push0', 0x5A: 'Push1', 0x5B: 'CallFuncPop', 0x5D: 'CallMethodPop',
       0x71: 'PushGlobal', 0x73: 'PushFalse', 0x74: 'PushTrue', 0x75: 'PushUndefined'}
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
        elif op in (0x83, 0x8F, 0x94):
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
MOVIE_SIZE = 0x3971            # offlinepause Apt Data, unpacked
TOPLEVEL = 0x78                # its only action block: 0x78 .. End at 0x2CF2
FUNC = 0x2494                  # DefFunc 'OverrideExitMenuItem' (demo only; deleted in retail)
FUNC_BODY = 0x24B0
FUNC_SIZE = 348
CALL_SITE = 0x2CE5             # retail path: "delete OverrideExitMenuItem"
EMPTY_STR = 0x38F0             # a "" that other functions use too: stays
# String space (file offsets in the Apt Data; the strings are text ids for the localizer hook in
# the C++ file, and the native's name). Two slots only demo-only code uses:
#   0x3894..0x38AB: "DisableItemsForDemo\0" plus 4 bytes (the name of a demo-only function the
#                   retail script deletes; the other pointers into it are 0-parameter lists)
#   0x38E5..0x38EF: padding after "OverrideExitMenuItem\0" plus two "" only that function's own
#                   headers used; the "" at 0x38F0 (other functions' too) stays and ends a string
# 46 bytes of text don't fit in 24 + 11, so the message id and the method name are concatenated
# at run time (Add2, as the movie's own traces do): "PC_EXIT_GAME" + "_MSG" and
# "Exit" (constant 101) + "ToDashboard".
IDS_AT = 0x3894
IDS_SLOT = 24
LABEL_ID = 'PC_EXIT_GAME'
MSG_TAIL = '_MSG'
MSG_ID = LABEL_ID + MSG_TAIL
LABEL_AT = IDS_AT
MSG_TAIL_AT = IDS_AT + len(LABEL_ID) + 1
IDS = (LABEL_ID + '\0' + MSG_TAIL + '\0').encode().ljust(IDS_SLOT, b'\0')
METHOD_TAIL_AT = 0x38E5
METHOD_TAIL = b'ToDashboard'   # 11 bytes up to 0x38EF; its NUL is the "" at 0x38F0
EXIT_CONST = 101               # 'Exit'
METHOD = 'ExitToDashboard'
assert len(IDS) == IDS_SLOT and METHOD_TAIL_AT + len(METHOD_TAIL) == EMPTY_STR
FILLER = 0x75                  # PushUndefined: one byte for the relocator, never executed

ORIG_CALL = bytes.fromhex('a301b53b17')  # PushConstW 437 'OverrideExitMenuItem'; Delete2; Pop
NEW_CALL = bytes.fromhex('59a301b55b')   # Push0; PushConstW 437; CallFuncPop (= the demo path)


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


def assemble_body(movie, consts):
    """New body of OverrideExitMenuItem (exactly FUNC_SIZE bytes at FUNC_BODY):

      objOfflinePauseMenu.arrRootMenu.push({name: "PC_EXIT_GAME", MenuCallback: function() {
        var popObj = {title: 'PleaseConfirm', message: "PC_EXIT_GAME" + "_MSG",
                      strID: 'QuitConfirm', nButtons: 2, defaultBtn: 1, btnLabel0: 'Yes',
                      callbackFunction0: function() {
                        _global.ION_GameSetup["Exit" + "ToDashboard"](); },
                      param0: undefined, btnLabel1: 'No', callbackFunction1: _ReturnToMenu,
                      param1: true};
        _global.EA_ZONE.gStdPopup.showByObj(popObj);
      }});
      return undefined;

    The popup is the function's own 2-button quit popup (0x25A0-0x25DA) with _QuitGame swapped
    for the exit function; the push is the TXT_IN_GAME_MANUAL item's (0x2A55-0x2A60)."""
    popup = movie[0x25A0:0x25DB]
    assert popup.hex() == ('a2cea2cfa2d0a2d1a2d2a2d3a2d4a2dcb502a2dd5aa2dea2dfa2e2aee3a2fe75'
                           'a2e0a2e1a2e4aee5a2f874b50b433caece5a71af01afffa301005d'), popup.hex()
    push = movie[0x2A56:0x2A61]
    assert push.hex() == '5aae2aa301604ea301515d', push.hex()
    i = popup.index(bytes.fromhex('aee3'))  # callbackFunction0: _QuitGame
    assert consts[0xE3] == '_QuitGame'
    j = popup.index(bytes.fromhex('a2d2'))  # message: 'AreYouSureQuitHelp'
    assert j == 8 and popup[6:8].hex() == 'a2d1' and consts[0xD2] == 'AreYouSureQuitHelp'

    a = Asm(FUNC_BODY)
    a.raw('a258')                        # PushConst 88 'name'
    a.aligned(0xA1, LABEL_AT)            # PushStr "PC_EXIT_GAME"
    a.raw('a25e')                        # PushConst 94 'MenuCallback'

    def menu_callback(a):
        a.raw(popup[:j])
        a.aligned(0xA1, LABEL_AT)        # PushStr "PC_EXIT_GAME"
        a.aligned(0xA1, MSG_TAIL_AT)     # PushStr "_MSG"
        a.raw('47')                      # Add2 -> "PC_EXIT_GAME_MSG"
        a.raw(popup[j + 2:i])

        def exit_fn(a):
            a.raw('5971af4b')            # Push0; PushGlobal; GetNamedMember 75 'ION_GameSetup'
            a.raw(f'a2{EXIT_CONST:02x}')   # PushConst 101 'Exit'
            a.aligned(0xA1, METHOD_TAIL_AT)  # PushStr "ToDashboard"
            a.raw('47')                  # Add2 -> "ExitToDashboard"
            a.raw('5217')                # CallMethod; Pop

        a.deffunc(exit_fn)
        a.raw(popup[i + 2:])

    a.deffunc(menu_callback)
    a.raw('b50243')                      # PushByte 2; InitObject
    a.raw(push)                          # Push1; objOfflinePauseMenu.arrRootMenu.push(item), pop
    a.raw('753e')                        # PushUndefined; Return
    assert len(a.b) <= FUNC_SIZE, f'body is {len(a.b)} bytes, budget {FUNC_SIZE}'
    used = len(a.b)
    a.b += bytes([FILLER]) * (FUNC_SIZE - used)
    return bytes(a.b), used


def patch_list(movie, consts):
    body, used = assemble_body(movie, consts)
    return [
        (CALL_SITE, ORIG_CALL, NEW_CALL),
        (FUNC_BODY, movie[FUNC_BODY:FUNC_BODY + FUNC_SIZE], body),
        (IDS_AT, movie[IDS_AT:IDS_AT + IDS_SLOT], IDS),
        (METHOD_TAIL_AT, movie[METHOD_TAIL_AT:METHOD_TAIL_AT + len(METHOD_TAIL)], METHOD_TAIL),
    ], used


# The hook's signature: FNV-1a 64 over the pristine bytecode and the string slots it rewrites.
SIG_RANGES = [(TOPLEVEL, 0x2CF3), (0x3894, 0x3900)]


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

    movie, consts = load_movie(game, 'cache.big', 'offlinepause.big')
    assert len(movie) == MOVIE_SIZE, hex(len(movie))
    want = {42: 'objOfflinePauseMenu', 75: 'ION_GameSetup', 88: 'name', 94: 'MenuCallback',
            206: 'popObj', 207: 'title', 208: 'PleaseConfirm', 209: 'message',
            210: 'AreYouSureQuitHelp', 211: 'strID', 212: 'QuitConfirm', 220: 'nButtons',
            221: 'defaultBtn', 222: 'btnLabel0', 223: 'Yes', 224: 'btnLabel1', 225: 'No',
            226: 'callbackFunction0', 228: 'callbackFunction1', 229: '_ReturnToMenu', 248: 'param1',
            254: 'param0', 1: 'EA_ZONE', 255: 'gStdPopup', 256: 'showByObj', 337: 'push',
            352: 'arrRootMenu', 437: 'OverrideExitMenuItem', EXIT_CONST: 'Exit'}
    for k, v in want.items():
        assert consts[k] == v, (k, consts[k], v)

    # Original layout the patch depends on.
    assert cstr(movie, 0x38D0) == 'OverrideExitMenuItem' and movie[0x38E4:0x38F4] == bytes(16)
    assert cstr(movie, IDS_AT) == 'DisableItemsForDemo' and movie[0x38A7:0x38AC] == bytes(5)
    assert cstr(movie, 0x38AC) == 'EnableControllerSettingsMenuItem'
    orig = walk(movie, consts, TOPLEVEL)
    orig_at = {p: (n, info) for p, n, _, info in orig}
    # Who points into the two string slots: any aligned big-endian word in the file (pointer
    # operands are always aligned; unaligned matches are pieces of other fields).
    # Header fields of every DefFunc: name, and the parameter list (irrelevant with 0 parameters).
    fields = {}
    for p, (n, info) in orig_at.items():
        if info['op'] in (0x9B, 0x8E):
            q = align4(p + 1)
            fields[q] = ('name', p, info)
            fields[q + (8 if info['op'] == 0x9B else 12)] = ('params', p, info)

    def pointers_into(lo, hi):
        out = []
        for v in range(lo, hi):
            out += [(h, v) for h in (m.start() for m in re.finditer(re.escape(struct.pack('>I', v)), movie))
                    if h % 4 == 0]
        return sorted(out)
    for h, v in pointers_into(METHOD_TAIL_AT, EMPTY_STR):  # only the rewritten function's own
        assert FUNC <= h < FUNC_BODY + FUNC_SIZE, (hex(v), hex(h))
    seen = []
    for h, v in pointers_into(IDS_AT, IDS_AT + IDS_SLOT):
        kind, p, info = fields[h]           # KeyError: something else points in there
        if kind == 'params':
            assert info['npar'] == 0, (hex(h), hex(v))
        elif p == 0x22D7:                   # the demo-only function's own name
            assert v == IDS_AT and cstr(movie, v) == 'DisableItemsForDemo'
            kind = 'name of DisableItemsForDemo'
        else:                               # an anonymous function's "": must stay ""
            assert movie[v] == 0 and IDS[v - IDS_AT] == 0, (hex(h), hex(v))
            kind = f'"" name of the function at {p:05x}'
        seen.append((h, v, kind))
    print('Pointers into 0x3894..0x38AB:\n' + '\n'.join(f'  {h:05x} -> {v:04x}: {k}' for h, v, k in seen))
    assert len(seen) == 4
    f = orig_at[FUNC][1]
    assert f['op'] == 0x9B and f['size'] == FUNC_SIZE and f['body'] == FUNC_BODY
    assert cstr(movie, f['name']) == 'OverrideExitMenuItem' and f['npar'] == 0
    assert orig[-1][0] == 0x2CF2 and orig[-1][3]['op'] == 0
    assert movie[CALL_SITE:CALL_SITE + 5] == ORIG_CALL and CALL_SITE in orig_at

    patches, used = patch_list(movie, consts)
    sig = fnv1a64(movie[a:b] for a, b in SIG_RANGES)

    header = movie[FUNC:FUNC_BODY]  # the function's DefFunc header, with file-offset pointers
    body = patches[1][2][:used]
    pool = movie[TOPLEVEL:TOPLEVEL + 12]  # ConstantPool 439 @0x2CF4 (a file offset until relocated)
    assert pool.hex() == '88000000000001b700002cf4', pool.hex()
    tables_now = {'kPoolOp': pool, 'kFuncHeader': header, 'kCallSiteNew': patches[0][2], 'kBodyCode': body,
                  'kIdsNew': patches[2][2], 'kMethodTailNew': patches[3][2]}
    consts_now = {'kMovieSize': MOVIE_SIZE, 'kFuncHeaderAt': FUNC, 'kCallSiteAt': CALL_SITE,
                  'kBodyAt': FUNC_BODY, 'kBodySize': FUNC_SIZE, 'kIdsAt': IDS_AT,
                  'kMethodTailAt': METHOD_TAIL_AT, 'kFiller': FILLER, 'kSignature': sig}
    if args.emit_cpp:
        for k, v in consts_now.items():
            print(f'constexpr u64 {k} = 0x{v:016X}ull;' if k == 'kSignature'
                  else f'constexpr u32 {k} = 0x{v:X}u;')
        for k, v in tables_now.items():
            print(cpp_array(k, v))
        return 0

    # The C++ tables must be exactly this patch.
    tables, cconsts = read_cpp_tables()
    for k, v in tables_now.items():
        assert tables.get(k) == v, f'{k} in {CPP.name} differs from the assembly (--emit-cpp)'
    for k, v in consts_now.items():
        assert cconsts.get(k) == v, f'{k} in {CPP.name} is {cconsts.get(k)}, expected {v:#x}'
    ranges = ', '.join(f'{{0x{a:X}u, 0x{b:X}u}}' for a, b in SIG_RANGES)
    cpp_text = CPP.read_text(encoding='utf-8')
    assert f'kSigRanges[][2] = {{{ranges}}};' in cpp_text, 'kSigRanges differs'
    # The localizer hook's ids are the strings the bytecode builds.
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
    assert new[-1][0] == 0x2CF2 and new[-1][3]['op'] == 0

    # The call site now calls the function; the rest of the retail path is unchanged.
    seq = [(p, t.strip()) for p, n, t, _ in new if 0x2CD4 <= p < 0x2CF3]
    print('Retail path after the gIsDemo test (0x2CD4..0x2CF2):')
    for p, t in seq:
        print(f'  {p:05x}: {t}')
    assert [t for p, t in seq if p >= CALL_SITE][:3] == [
        'Push0', "PushConstW 437 'OverrideExitMenuItem'", 'CallFuncPop']

    # The new body, instruction by instruction.
    body = [(p, n, t, info) for p, n, t, info in new if lo <= p < hi]
    texts = [t.strip() for _, _, t, _ in body]
    code = texts[:texts.index('Return') + 1]
    expect = [
        "PushConst 88 'name'", "PushStr @3894 'PC_EXIT_GAME'", "PushConst 94 'MenuCallback'",
        "DefFunc '' nparams=0 params@38f0 size=*",
        "PushConst 206 'popObj'", "PushConst 207 'title'", "PushConst 208 'PleaseConfirm'",
        "PushConst 209 'message'", "PushStr @3894 'PC_EXIT_GAME'", "PushStr @38a1 '_MSG'", 'Add2',
        "PushConst 211 'strID'", "PushConst 212 'QuitConfirm'", "PushConst 220 'nButtons'",
        'PushByte 2', "PushConst 221 'defaultBtn'", 'Push1', "PushConst 222 'btnLabel0'",
        "PushConst 223 'Yes'", "PushConst 226 'callbackFunction0'",
        "DefFunc '' nparams=0 params@38f0 size=*",
        'Push0', 'PushGlobal', "GetNamedMember 75 'ION_GameSetup'",
        "PushConst 101 'Exit'", "PushStr @38e5 'ToDashboard'", 'Add2', 'CallMethod', 'Pop',
        "PushConst 254 'param0'", 'PushUndefined', "PushConst 224 'btnLabel1'", "PushConst 225 'No'",
        "PushConst 228 'callbackFunction1'", "PushValueOfVar 229 '_ReturnToMenu'",
        "PushConst 248 'param1'", 'PushTrue', 'PushByte 11', 'InitObject', 'DefLocal',
        "PushValueOfVar 206 'popObj'", 'Push1', 'PushGlobal', "GetNamedMember 1 'EA_ZONE'",
        "GetNamedMember 255 'gStdPopup'", "PushConstW 256 'showByObj'", 'CallMethodPop',
        'PushByte 2', 'InitObject', 'Push1', "PushValueOfVar 42 'objOfflinePauseMenu'",
        "PushConstW 352 'arrRootMenu'", 'GetMember', "PushConstW 337 'push'", 'CallMethodPop',
        'PushUndefined', 'Return']
    assert len(code) == len(expect), (len(code), len(expect), code)
    for got, exp in zip(code, expect):
        assert re.fullmatch(re.escape(exp).replace(r'\*', r'\d+'), got), (got, exp)
    # Nested function sizes end exactly where intended.
    defs = [(p, n, info) for p, n, t, info in body if info['op'] == 0x9B]
    cb, ex = defs
    assert ex[2]['body'] + ex[2]['size'] == [p for p, _, t, _ in body
                                             if t.strip() == "PushConst 254 'param0'"][0]
    assert cb[2]['body'] + cb[2]['size'] == [p for p, _, t, _ in body
                                             if t.strip() == 'PushByte 2'][-1]
    # Everything after Return is one-byte filler (walked by the relocator, never executed).
    ret = [p for p, _, t, _ in body if t.strip() == 'Return'][0]
    assert patched[ret + 1:hi] == bytes([FILLER]) * (hi - ret - 1)
    # Every pointer in the body is a file offset of the intended string; anonymous names are "".
    for p, n, t, info in body:
        if 'ptr' in info:
            assert cstr(patched, info['ptr']) in (LABEL_ID, MSG_TAIL, METHOD_TAIL.decode())
        if 'name' in info:
            assert cstr(patched, info['name']) == '' and info['npar'] == 0
    # The renamed demo function and the strings other functions use.
    # The concatenations build the intended strings (Add2 = first pushed + second pushed).
    assert cstr(patched, LABEL_AT) + cstr(patched, MSG_TAIL_AT) == MSG_ID
    assert consts[EXIT_CONST] + cstr(patched, METHOD_TAIL_AT) == METHOD
    # The strings other code uses are untouched.
    assert patched[0x38F0:0x3900] == bytes(16) and cstr(patched, 0x38D0) == 'OverrideExitMenuItem'
    assert cstr(patched, 0x38AC) == 'EnableControllerSettingsMenuItem'
    assert patched[0x3894:0x38AC] == IDS and cstr(patched, IDS_AT) == LABEL_ID

    listing = [f'{p:05x}: {t}' for p, n, t, _ in new if FUNC <= p < hi]
    print(f'\nPatched OverrideExitMenuItem (0x{FUNC:04X}, body 0x{lo:04X}..0x{hi:04X}, '
          f'{used} of {FUNC_SIZE} bytes used, {FUNC_SIZE - used - 0} filler):')
    shown = 0
    for line in listing:
        if line.endswith('PushUndefined') and shown and listing.index(line) > len(code) + 1:
            continue
        print('  ' + line)
        shown += 1
    print(f'  ... {hi - ret - 1} filler bytes 0x{FILLER:02X} up to 0x{hi:04X}')
    print(f'\nSignature (FNV-1a 64 over {", ".join(f"{a:#x}..{b:#x}" for a, b in SIG_RANGES)}): '
          f'0x{sig:016X}')

    # practicepause has the same functions but its own layout: not patched.
    practice, _ = load_movie(game, 'cache.big', 'practicepause.big')
    p = practice.find(b'OverrideExitMenuItem\0')
    print(f'\npracticepause: {len(practice):#x} bytes, OverrideExitMenuItem name at {p:#x} '
          f'(offlinepause {0x38D0:#x}): different layout, not patched.')
    assert len(practice) != MOVIE_SIZE

    if args.out:
        out = Path(args.out)
        out.mkdir(parents=True, exist_ok=True)
        (out / 'offlinepause-patched.txt').write_text(
            '\n'.join(f'{p:05x}: {t}' for p, n, t, _ in new) + '\n', encoding='utf-8')
        print(f'\nFull listing: {out / "offlinepause-patched.txt"}')
    print('\nOK')
    return 0


if __name__ == '__main__':
    sys.exit(main())
