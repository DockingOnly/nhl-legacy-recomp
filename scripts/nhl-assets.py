"""Asset tools for modders: the game's archives, and its textures to and from PNG.

Paths are the ones the mods folder takes (src/nhllegacy_mods.cpp): an archive is a folder, a
file in it is at its name in the archive (its folders, then its name), and a BIGF archive inside
one (most .big entries: menus, APT movies) is a folder of its files. What `extract` writes can be
copied into mods\\<your mod>\\ as it is; keep only the files you change.

    python scripts/nhl-assets.py list ARCHIVE [PATTERN]
        The files of a game archive (cache.big, nocacherender.big, ...), with their sizes and
        kinds. PATTERN (* and ?) picks some; a BIGF entry's files are listed under it.
    python scripts/nhl-assets.py extract ARCHIVE [PATTERN ...] [-o DIR] [--raw]
        Writes DIR\\ARCHIVE\\<name> for each file (default DIR: extracted-assets). A BIGF entry
        becomes a folder of its files, RefPack unpacked; --raw writes it as one file instead.
    python scripts/nhl-assets.py topng FILE [-o PNG]
        A texture to PNG: an XPR2 (an APT movie's picture, such as a BIGF file "14") or the
        textures of an .rx2 (RenderWare 4, LZX packed; one PNG each, -0, -1, ... when several).
        A cube map (the arena reflections in rendering/enviro) is its six faces side by side,
        +X -X +Y -Y +Z -Z.
    python scripts/nhl-assets.py frompng PNG ORIGINAL [-o FILE] [--texture N]
        The PNG back into ORIGINAL's format, size and texture format (DXT1, DXT3, DXT5, DXN or
        8888; tiled or linear, 2D or a cube map), its mips made from it, everything else in
        ORIGINAL kept. For an .rx2, --texture N picks which (default 0). Every .rx2 texture in
        the game reads (29,171 in 16,260 files).
    python scripts/nhl-assets.py unpack FILE [-o OUT]     an .rx2's chunklzx unpacked (RW4 bytes)
    python scripts/nhl-assets.py pack FILE [-o OUT]       RW4 bytes as chunklzx, as the game reads

--game names the game folder (default: game/extracted in this checkout). An ARCHIVE is a name in
it, or a path.

The formats (also in src/nhllegacy_mods.cpp):
- EB (the game folder's .big): big-endian; count +4, offset shift +10, name table +12 (size +16),
  name length +20, folder name length +21, folder count +22 (u16), archive size +28. Entries from
  0x30, 16 bytes: offset >> shift, 0, size, a hash of the name. A name is a u16 folder index and
  the file name; the folder names follow the names, 16-byte aligned.
- BIGF: 'BIGF', size (little-endian) +4, count and table end (big-endian) +8, +12; entries from
  +16: offset, size, name, NUL. Files 64-byte aligned. Some are RefPack packed (byte 1 is 0xFB).
- chunklzx (.rx2 and others): 'chunklzx', big-endian u32 version (2), unpacked size, chunk size
  (256 KB), chunk count, alignment (16), 0. Each chunk: u32 0, u32 n, u32 3 (LZX), then n - 4
  bytes of XMem blocks (u16 packed size; 0xFF first: u16 unpacked size, then it), one a 32 KB
  frame, the chunk's last in the 0xFF form, and a zero byte. The blocks start at the alignment:
  zeros pad before a chunk's 12 bytes, which end where its blocks begin. Four zero bytes end the
  file (all 16,358 of the game's). The packer here (lzx.compress_frames)
  writes each chunk as one LZX verbatim block, as the game's are one aligned-offset block: a
  little bigger than the game's own files.
- RW4 (.rx2 unpacked): a RenderWare arena, its header then its GPU data. The header's dictionary
  locates each texture's fetch constant and texels (see the textures section below).
- XPR2 (APT pictures): one TX2D, DXT5 or 8888, tiled, one level.
"""

import argparse
import fnmatch
import io
import mmap
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from importlib import import_module  # noqa: E402

menu = import_module('exitmenu-check')   # refpack
art = import_module('make-boot-art')     # tiled_index, XPR2 textures
lzx = import_module('lzx')               # decompress, xmem_stream

ROOT = Path(__file__).resolve().parent.parent
DXT1, DXT3, DXT5, DXN, K8888 = 0x12, 0x13, 0x14, 0x31, 0x06   # Xenos texture formats
BLOCK_BYTES = {DXT1: 8, DXT3: 16, DXT5: 16, DXN: 16, K8888: 4}
BLOCK_SIDE = {DXT1: 4, DXT3: 4, DXT5: 4, DXN: 4, K8888: 1}     # texels a block is wide and high
ENDIAN = {DXT1: 1, DXT3: 1, DXT5: 1, DXN: 1, K8888: 2}         # 8in16, or 8in32 for 8888
FORMAT_NAMES = {DXT1: 'DXT1', DXT3: 'DXT3', DXT5: 'DXT5', DXN: 'DXN (a normal map)', K8888: '8888'}
PILLOW_FORMAT = {DXT1: 'DXT1', DXT3: 'DXT3', DXT5: 'DXT5', DXN: 'BC5'}


# --- archives ------------------------------------------------------------------------------------

def eb_files(m) -> list[tuple[str, int, int]]:
    """(name with its folder, offset, size) of each file of an EB archive."""
    if bytes(m[:2]) != b'EB':
        raise SystemExit('not an EB archive')
    count, shift = int.from_bytes(m[4:8], 'big'), m[10]
    names_at, name_len, folder_len = int.from_bytes(m[12:16], 'big'), m[20], m[21]
    folder_count = int.from_bytes(m[22:24], 'big')
    folders_at = (names_at + count * name_len + 15) & ~15
    folders = [bytes(m[folders_at + i * folder_len:folders_at + (i + 1) * folder_len])
               .split(b'\0')[0].decode('latin1') for i in range(folder_count)]
    out = []
    for k in range(count):
        e = 0x30 + 16 * k
        offset = int.from_bytes(m[e:e + 4], 'big') << shift
        size = int.from_bytes(m[e + 8:e + 12], 'big')
        at = names_at + k * name_len
        folder = folders[int.from_bytes(m[at:at + 2], 'big')]
        name = bytes(m[at + 2:at + name_len]).split(b'\0')[0].decode('latin1')
        out.append((f'{folder}/{name}' if folder else name, offset, size))
    return out


def bigf_files(data: bytes) -> list[tuple[str, bytes]]:
    """(name, bytes as stored) of each file of a BIGF archive."""
    count = int.from_bytes(data[8:12], 'big')
    p, out = 16, []
    for _ in range(count):
        off, size = struct.unpack('>II', data[p:p + 8])
        p += 8
        e = data.index(b'\0', p)
        out.append((data[p:e].decode('latin1'), data[off:off + size]))
        p = e + 1
    return out


def is_refpack(data: bytes) -> bool:
    return len(data) >= 5 and data[1] == 0xFB and (data[0] & 0x3E) == 0x10


def unrefpack(data: bytes) -> bytes:
    return menu.refpack(data) if is_refpack(data) else data


def open_archive(game: Path, name: str):
    path = Path(name) if Path(name).is_file() else game / name
    if not path.is_file():
        raise SystemExit(f'{name}: not in {game}')
    f = open(path, 'rb')
    return path, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)


def kind(data: bytes) -> str:
    head = bytes(data[:8])
    for magic, what in ((b'BIGF', 'BIGF archive'), (b'chunklzx', 'chunklzx (LZX packed)'),
                        (b'XPR2', 'XPR2 texture'), (b'MVhd', 'VP6 movie'), (b'ABKC', 'audio bank'),
                        (b'Apt Data', 'APT movie'), (b'Apt cons', 'APT constants'),
                        (b'\x89RW4', 'RenderWare 4'), (b'<', 'XML or text')):
        if head.startswith(magic):
            return what
    return 'RefPack packed' if is_refpack(head + b'\0' * 5) else ''


def matches(name: str, patterns: list[str]) -> bool:
    return not patterns or any(fnmatch.fnmatch(name.lower(), p.lower().replace('\\', '/'))
                               for p in patterns)


def cmd_list(a) -> None:
    path, m = open_archive(a.game, a.archive)
    files = eb_files(m)
    shown = 0
    for name, off, size in files:
        data = m[off:off + size]
        inner = bigf_files(bytes(data)) if bytes(data[:4]) == b'BIGF' else []
        hit = matches(name, a.pattern) or any(matches(f'{name}/{n}', a.pattern) for n, _ in inner)
        if not hit:
            continue
        shown += 1
        print(f'{size:>12,}  {name}  {kind(data)}')
        for n, d in inner:
            print(f'{len(d):>12,}    {name}/{n}  {kind(unrefpack(d)) or ""}'
                  f'{" (RefPack)" if is_refpack(d) else ""}')
    print(f'{shown} of {len(files)} files in {path.name}')


def cmd_extract(a) -> None:
    path, m = open_archive(a.game, a.archive)
    out = Path(a.out) / path.name
    written = 0
    for name, off, size in eb_files(m):
        data = bytes(m[off:off + size])
        if data[:4] == b'BIGF' and not a.raw:
            inner = [(n, d) for n, d in bigf_files(data)
                     if matches(name, a.pattern) or matches(f'{name}/{n}', a.pattern)]
            for n, d in inner:
                target = out.joinpath(*name.split('/'), *n.replace('\\', '/').split('/'))
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(unrefpack(d))
                written += 1
            continue
        if not matches(name, a.pattern):
            continue
        target = out.joinpath(*name.split('/'))
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        written += 1
    print(f'{written} files written under {out}')


# --- chunklzx ------------------------------------------------------------------------------------

def unchunk(data: bytes) -> bytes:
    """A chunklzx file unpacked; any other file as it is."""
    return lzx.unchunk(data)


def chunk(data: bytes, chunk_size: int = 0x40000, align: int = 16) -> bytes:
    """data as chunklzx, as the game's files are: chunks of 256 KB, each an LZX stream of 32 KB
    frames (lzx.compress_frames), each frame an XMem block, the chunk's last in the 0xFF form."""
    chunks = [data[i:i + chunk_size] for i in range(0, len(data), chunk_size)] or [b'']
    out = bytearray(b'chunklzx' + struct.pack('>6I', 2, len(data), chunk_size, len(chunks),
                                              align, 0))
    for c in chunks:
        frames = lzx.compress_frames(c)
        body = bytearray()
        for k, packed in enumerate(frames):
            if k == len(frames) - 1:
                usize = len(c) - k * lzx.FRAME
                body += b'\xFF' + struct.pack('>HH', usize, len(packed))
            else:
                body += struct.pack('>H', len(packed))
            body += packed
        body += b'\0'                    # as the game's: one zero after the last block
        out += b'\0' * (-(len(out) + 12) % align)
        out += struct.pack('>3I', 0, len(body) + 4, 3) + body
    out += b'\0' * 4                     # as every one of the game's files ends
    return bytes(out)


# --- textures ------------------------------------------------------------------------------------
#
# An RW4 file (an .rx2 unpacked) is a RenderWare arena: its header, then its GPU data, the file's
# last n bytes (n the u32 at 0x54). The header's dictionary (count at 0x20, offset at 0x30) has an
# entry of 6 u32 per object: offset, 0, size, alignment, type index, type. A raster (0x20003) is a
# 0x38-byte object in the header holding the texture's Xenos fetch constant at +0x1C; its base
# address field is the index of the dictionary entry of its texels (type 0x10031, a block of the
# GPU data: offset in it, size), and its mip address field is the mips' offset from the base. Each
# level is a tiled surface, its size a power of 2 rounded up to 32x32 blocks and 4 KB; the levels of
# 16 texels or less share one (the packed mip tail), each at its own place in it. This is
# GetGuestTextureLayout and GetPackedMipOffset in the SDK (src/xenos/texture_layout.cpp).

def log2_ceil(v: int) -> int:
    return max(v - 1, 0).bit_length()


def align(v: int, a: int) -> int:
    return (v + a - 1) // a * a


RASTER, GPU_BLOCK = 0x20003, 0x10031   # RW4 dictionary types


def texture_constant(words) -> dict:
    """A texture's fetch constant (rex/xenos/fetch.h)."""
    w0, w1, w2, _w3, w4, w5 = words
    t = {'fmt': w1 & 0x3F, 'endian': (w1 >> 6) & 3, 'w': (w2 & 0x1FFF) + 1,
         'h': ((w2 >> 13) & 0x1FFF) + 1, 'pitch': ((w0 >> 22) & 0x1FF) << 5,
         'tiled': w0 >> 31, 'stacked': (w1 >> 10) & 1, 'dimension': (w5 >> 9) & 3,
         'entry': w1 >> 12, 'mip': (w5 >> 12) << 12, 'packed': (w5 >> 11) & 1,
         'max_level': (w4 >> 6) & 15}
    if not t['mip']:
        t['max_level'] = 0
    t['max_level'] = min(t['max_level'], max(t['w'], t['h']).bit_length() - 1)
    return t


def unsupported(t: dict) -> str | None:
    """Why the tool can't read or write a texture, or None."""
    if t['dimension'] not in (1, 3) or t['stacked']:
        return 'not a 2D texture or a cube map (a volume or an array)'
    if t['fmt'] not in BLOCK_BYTES:
        return f'format {t["fmt"]:#x} (only DXT1, DXT3, DXT5, DXN and 8888 are known)'
    if t['endian'] != ENDIAN[t['fmt']]:
        return 'not in the byte order its format has'
    return None


def packed_offset(w: int, h: int, level: int, side: int = 4) -> tuple[int, int] | None:
    """Where a level is in the packed mip tail, in blocks of side x side texels
    (GetPackedMipOffset), or None if it isn't in it."""
    lw, lh = log2_ceil(w), log2_ceil(h)
    size = min(lw, lh)
    if size > 4 + level:
        return None
    base = max(size - 4, 0)
    packed = level - base
    if packed < 3:
        x, y = (0, 16 >> packed) if lw > lh else (16 >> packed, 0)
    else:
        offset = (1 << ((lw if lw > lh else lh) - base)) >> (packed - 2)
        x, y = (offset, 0) if lw > lh else (0, offset)
    return x // side, y // side


def surface(at: int, w: int, h: int, bpb: int, side: int = 4, tiled: bool = True) -> dict:
    """A surface of w x h texels at 'at': its size in blocks and bytes. A tiled one is 32 blocks
    wide at a time; a linear one's rows are 256 bytes at a time (the name bars on jerseys)."""
    pitch = align(align(w, side) // side, 32)
    if not tiled:
        pitch = align(pitch * bpb, 256) // bpb
    rows = align(align(h, side) // side, 32)
    return {'at': at, 'pitch': pitch, 'rows': rows, 'bytes': align(pitch * rows * bpb, 4096),
            'tiled': tiled}


def texture_levels(t: dict) -> tuple[list[dict], int]:
    """Each level of a texture: its size, surface and place in it (in blocks); and the bytes all
    its levels take. 'at' counts from the texture's base. A cube map's level holds its six faces,
    one surface each ('faces' of them, 'bytes' apart), as GetGuestTextureLayout lays them out."""
    w, h, bpb, side = t['w'], t['h'], BLOCK_BYTES[t['fmt']], BLOCK_SIDE[t['fmt']]
    packed_level = max(log2_ceil(min(w, h)) - 4, 0) if t['packed'] else 99
    pw, ph = 1 << log2_ceil(w), 1 << log2_ceil(h)

    def level(n: int, s: dict) -> dict:
        x, y = packed_offset(w, h, n, side) if n >= packed_level else (0, 0)
        return {'level': n, 'w': max(w >> n, 1), 'h': max(h >> n, 1), 'x': x, 'y': y, **s}

    faces = 6 if t['dimension'] == 3 else 1
    base = surface(0, t['pitch'], h, bpb, side, bool(t['tiled'])) | {'faces': faces}
    out = [level(0, base)]
    end = base['bytes'] * faces
    if t['max_level']:
        if t['mip'] != end:
            raise SystemExit(f'a texture\'s mips are at {t["mip"]:#x}, its base takes '
                             f'{base["bytes"]:#x}: an RW4 layout this tool does not know')
        surfaces, at = {}, end
        for n in range(1, min(t['max_level'], packed_level) + 1) if packed_level else (0,):
            surfaces[n] = surface(at, max(pw >> n, 1), max(ph >> n, 1), bpb, side,
                                  bool(t['tiled'])) | {'faces': faces}
            at += surfaces[n]['bytes'] * faces
        for n in range(1, t['max_level'] + 1):
            out.append(level(n, surfaces[min(n, packed_level)]))
        end = at
    return out, end


def rw4_textures(rw4: bytes) -> list[dict]:
    """The textures of an RW4 file, each with 'at' (its base in the file), 'levels', and
    'unsupported' (why the tool leaves it alone, or None)."""
    if rw4[:4] != b'\x89RW4':
        raise SystemExit('not a picture: neither a menu picture (XPR2) nor an .rx2 (RenderWare 4)')
    count, dictionary = struct.unpack_from('>I', rw4, 0x20)[0], struct.unpack_from('>I', rw4, 0x30)[0]
    data_at = len(rw4) - int.from_bytes(rw4[0x54:0x58], 'big')
    entries = [struct.unpack_from('>6I', rw4, dictionary + 24 * k) for k in range(count)]
    out = []
    for offset, _, _size, _, _, kind in entries:
        if kind != RASTER:
            continue
        t = texture_constant(struct.unpack_from('>6I', rw4, offset + 0x1C))
        t['unsupported'] = unsupported(t)
        if t['entry'] >= count or entries[t['entry']][5] != GPU_BLOCK:
            raise SystemExit(f'a raster at {offset:#x} names entry {t["entry"]}, which is no block '
                             f'of texels: an RW4 layout this tool does not know')
        block_at, _, block_size = entries[t['entry']][:3]
        t['at'] = data_at + block_at
        if t['unsupported'] is None:
            t['levels'], size = texture_levels(t)
            if size != block_size or t['at'] + size > len(rw4):
                raise SystemExit(f'a {t["w"]}x{t["h"]} texture takes {size:#x} bytes by its '
                                 f'layout, {block_size:#x} by the file: an RW4 layout this tool '
                                 f'does not know')
        out.append(t)
    return out


def swap16(data: bytes) -> bytes:
    return np.frombuffer(data, np.uint8).reshape(-1, 2)[:, ::-1].tobytes()


def dds(fmt: int, w: int, h: int, linear: bytes) -> bytes:
    fourcc = {DXT1: b'DXT1', DXT3: b'DXT3', DXT5: b'DXT5', DXN: b'ATI2'}[fmt]
    return (b'DDS ' + struct.pack('<7I', 124, 0x81007, h, w, len(linear), 0, 1) + b'\0' * 44
            + struct.pack('<2I4s5I', 32, 4, fourcc, 0, 0, 0, 0, 0)
            + struct.pack('<5I', 0x1000, 0, 0, 0, 0) + linear)


def level_index(lv: dict, bpb: int, side: int = 4) -> np.ndarray:
    """The byte offset of each of a level's blocks (rows, then columns) from its surface."""
    bw, bh = align(lv['w'], side) // side, align(lv['h'], side) // side
    if not lv['tiled']:
        y, x = np.mgrid[lv['y']:lv['y'] + bh, lv['x']:lv['x'] + bw]
        return ((y * lv['pitch'] + x) * bpb).reshape(-1)
    tiled = art.tiled_index(lv['pitch'], lv['rows'], bpb.bit_length() - 1)
    return tiled[lv['y']:lv['y'] + bh, lv['x']:lv['x'] + bw].reshape(-1) * bpb


CUBE_FACES = '+X -X +Y -Y +Z -Z'   # a cube map's PNG: its faces left to right, in this order


def decode_level(rw4: bytes, t: dict, lv: dict, face: int = 0) -> Image.Image:
    bpb, side = BLOCK_BYTES[t['fmt']], BLOCK_SIDE[t['fmt']]
    data = np.frombuffer(rw4, np.uint8)
    at = t['at'] + lv['at'] + face * lv['bytes'] + level_index(lv, bpb, side)
    blocks = data[at[:, None] + np.arange(bpb)]
    if t['fmt'] == K8888:   # 8in32 A R G B, as the menu pictures' (make-boot-art.py)
        rgba = blocks[:, ::-1][:, [2, 1, 0, 3]].reshape(lv['h'], lv['w'], 4)
        return Image.fromarray(np.ascontiguousarray(rgba), 'RGBA')
    bw, bh = align(lv['w'], 4), align(lv['h'], 4)
    img = Image.open(io.BytesIO(dds(t['fmt'], bw, bh, swap16(blocks.tobytes()))))
    img = img.convert('RGB' if t['fmt'] == DXN else 'RGBA').convert('RGBA')
    return img.crop((0, 0, lv['w'], lv['h']))


def encode_level(img: Image.Image, fmt: int) -> bytes:
    """A level's blocks, linear and in the format's byte order (DXT by Pillow's encoder); padded
    to whole blocks by repeating its last row and column."""
    w, h = img.size
    px = np.asarray(img.convert('RGBA'))
    if fmt == K8888:
        return np.ascontiguousarray(px[..., [2, 1, 0, 3]].reshape(-1, 4)[:, ::-1]).tobytes()
    px = np.pad(px, ((0, align(h, 4) - h), (0, align(w, 4) - w), (0, 0)), mode='edge')
    padded = Image.fromarray(px, 'RGBA')
    if fmt == DXN:
        padded = padded.convert('RGB')
    buf = io.BytesIO()
    padded.save(buf, format='DDS', pixel_format=PILLOW_FORMAT[fmt])
    data = buf.getvalue()
    start = 148 if data[84:88] == b'DX10' else 128
    size = (align(w, 4) // 4) * (align(h, 4) // 4) * BLOCK_BYTES[fmt]
    return swap16(data[start:start + size])


def decode_texture(rw4: bytes, t: dict) -> Image.Image:
    """A texture's base level; a cube map's six faces side by side (CUBE_FACES)."""
    faces = t['levels'][0]['faces']
    if faces == 1:
        return decode_level(rw4, t, t['levels'][0])
    strip = Image.new('RGBA', (t['w'] * faces, t['h']))
    for f in range(faces):
        strip.paste(decode_level(rw4, t, t['levels'][0], f), (t['w'] * f, 0))
    return strip


def store_texture(rw4: bytearray, t: dict, img: Image.Image) -> None:
    """img as the texture's base, and its mips made from it (Lanczos); for a cube map, its six
    faces side by side (CUBE_FACES)."""
    w, h, faces = t['w'], t['h'], t['levels'][0]['faces']
    if img.size != (w * faces, h):
        raise SystemExit(f'the PNG is {img.size[0]}x{img.size[1]}; the texture is {w}x{h}'
                         + (f', a cube map: its {faces} faces side by side, {w * faces}x{h}'
                            if faces > 1 else ''))
    bpb, side = BLOCK_BYTES[t['fmt']], BLOCK_SIDE[t['fmt']]
    img = img.convert('RGBA')
    data = np.frombuffer(rw4, np.uint8)   # a view: writes go to rw4
    for f in range(faces):
        face = img.crop((w * f, 0, w * (f + 1), h))
        for lv in t['levels']:
            level = face if lv['level'] == 0 else face.resize((lv['w'], lv['h']), Image.LANCZOS)
            blocks = np.frombuffer(encode_level(level, t['fmt']), np.uint8).reshape(-1, bpb)
            at = t['at'] + lv['at'] + f * lv['bytes'] + level_index(lv, bpb, side)
            data[at[:, None] + np.arange(bpb)] = blocks


def cmd_topng(a) -> None:
    src = Path(a.file)
    data = src.read_bytes()
    out = Path(a.out) if a.out else src.with_suffix('.png')
    if data[:4] == b'XPR2':
        art.decode_texture(data).save(out)
        print(f'{out} ({"x".join(map(str, art.texture_info(data)[:2]))})')
        return
    rw4 = unchunk(data)
    textures = rw4_textures(rw4)
    if not textures:
        raise SystemExit(f'{src}: no textures in it')
    for k, t in enumerate(textures):
        if t['unsupported']:
            print(f'texture {k}: {t["w"]}x{t["h"]}, left out: {t["unsupported"]}')
            continue
        path = out if len(textures) == 1 else out.with_name(f'{out.stem}-{k}{out.suffix}')
        decode_texture(rw4, t).save(path)
        cube = f', a cube map: faces {CUBE_FACES} left to right' if t['dimension'] == 3 else ''
        print(f'{path} ({t["w"]}x{t["h"]} {FORMAT_NAMES[t["fmt"]]}, '
              f'{len(t["levels"]) - 1} mip levels{cube})')


def cmd_frompng(a) -> None:
    original = Path(a.original).read_bytes()
    img = Image.open(a.png)
    out = Path(a.out) if a.out else Path(a.png).with_suffix(Path(a.original).suffix)
    if original[:4] == b'XPR2':
        w, h, fmt = art.texture_info(original)
        if img.size != (w, h):
            raise SystemExit(f'the PNG is {img.size[0]}x{img.size[1]}; the texture is {w}x{h}')
        out.write_bytes(original[:art.HEADER] + art.encode_texture(img.convert('RGBA'), fmt))
    else:
        rw4 = bytearray(unchunk(original))
        textures = rw4_textures(bytes(rw4))
        if not 0 <= a.texture < len(textures):
            raise SystemExit(f'{a.original} has {len(textures)} textures (0 to '
                             f'{len(textures) - 1})')
        if textures[a.texture]['unsupported']:
            raise SystemExit(f'texture {a.texture}: {textures[a.texture]["unsupported"]}')
        store_texture(rw4, textures[a.texture], img)
        out.write_bytes(chunk(bytes(rw4)) if original[:8] == b'chunklzx' else bytes(rw4))
    print(f'{out}')


def cmd_unpack(a) -> None:
    data = unchunk(Path(a.file).read_bytes())
    out = Path(a.out) if a.out else Path(a.file).with_suffix('.rw4')
    out.write_bytes(data)
    print(f'{out} ({len(data):,} bytes)')


def cmd_pack(a) -> None:
    data = chunk(Path(a.file).read_bytes())
    out = Path(a.out) if a.out else Path(a.file).with_suffix('.rx2')
    out.write_bytes(data)
    print(f'{out} ({len(data):,} bytes)')


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--game', type=Path, default=ROOT / 'game' / 'extracted')
    sub = p.add_subparsers(dest='cmd', required=True)
    s = sub.add_parser('list')
    s.add_argument('archive')
    s.add_argument('pattern', nargs='*')
    s = sub.add_parser('extract')
    s.add_argument('archive')
    s.add_argument('pattern', nargs='*')
    s.add_argument('-o', '--out', default='extracted-assets')
    s.add_argument('--raw', action='store_true')
    s = sub.add_parser('topng')
    s.add_argument('file')
    s.add_argument('-o', '--out')
    s = sub.add_parser('frompng')
    s.add_argument('png')
    s.add_argument('original')
    s.add_argument('-o', '--out')
    s.add_argument('--texture', type=int, default=0)
    for name in ('unpack', 'pack'):
        s = sub.add_parser(name)
        s.add_argument('file')
        s.add_argument('-o', '--out')
    a = p.parse_args()
    {'list': cmd_list, 'extract': cmd_extract, 'topng': cmd_topng, 'frompng': cmd_frompng,
     'unpack': cmd_unpack, 'pack': cmd_pack}[a.cmd](a)


if __name__ == '__main__':
    main()
