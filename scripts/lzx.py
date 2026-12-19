"""LZX decompression for the game's chunked files (.rx2 textures and others: 'chunklzx').

A port of libmspack's lzxd.c (LGPL 2.1, Stuart Caie; the SDK carries it for XEX files) to
Python, cut down to what the Xbox 360's XMemCompress writes: a 128 KB window, 32 KB frames, no
reset interval, no E8 translation, no LZX DELTA. Slow (about 1 s for 160 KB) but only setup uses
it, on a few small files.

The container (worked out from the files; the game unpacks it in its stream reader,
sub_824A2320): 'chunklzx', then big-endian u32 version (2), total size, chunk size, chunk count,
alignment and a zero; then per chunk three u32 (0, n, 3 for LZX) and n - 4 compressed bytes,
which start at the alignment (zeros pad before the three words). A chunk is one LZX stream of XMem
blocks: a u16 compressed size (0xFF first: a u16 uncompressed size, then it), then that many
bytes; their bytes joined are the stream. (Until 2026-12-19 this read the words as (0, 0, n, 3)
before each chunk, which is right only where the chunks happen to line up, as in a file of one
chunk; scripts/nhl-assets.py has the writer.)

    python scripts/lzx.py IN OUT      unpack a chunklzx file
"""

import bisect
import heapq
import struct
import sys

FRAME = 0x8000
WINDOW_BITS = 17
NUM_CHARS = 256
PRIMARY_LENGTHS = 7
SECONDARY_LENGTHS = 249
MIN_MATCH = 2
POSITION_SLOTS = {15: 30, 16: 32, 17: 34, 18: 36, 19: 38, 20: 42, 21: 50}
EXTRA_BITS = [0, 0, 0, 0] + [i // 2 - 1 for i in range(4, 36)]
POSITION_BASE = [0]
for _i in range(1, 51):
    POSITION_BASE.append(POSITION_BASE[-1] + (1 << (EXTRA_BITS[_i - 1] if _i - 1 < 36 else 17)))
VERBATIM, ALIGNED, UNCOMPRESSED = 1, 2, 3
TABLE_BITS = 16


class LzxError(Exception):
    pass


class Bits:
    """MSB-first bits from 16-bit little-endian words, as LZX stores them; zeros past the end."""

    def __init__(self, data: bytes):
        self.data = data
        self.pos = 0
        self.buf = 0
        self.count = 0

    def ensure(self, n: int) -> None:
        while self.count < n:
            word = self.data[self.pos] | (self.data[self.pos + 1] << 8) \
                if self.pos + 1 < len(self.data) else 0
            self.pos += 2
            self.buf = (self.buf << 16) | word
            self.count += 16

    def peek(self, n: int) -> int:
        self.ensure(n)
        return (self.buf >> (self.count - n)) & ((1 << n) - 1)

    def remove(self, n: int) -> None:
        self.count -= n
        self.buf &= (1 << self.count) - 1

    def read(self, n: int) -> int:
        if n == 0:
            return 0
        v = self.peek(n)
        self.remove(n)
        return v

    def byte(self) -> int:
        b = self.data[self.pos] if self.pos < len(self.data) else 0
        self.pos += 1
        return b


class Huffman:
    """A canonical Huffman code from its lengths; decodes with one 16-bit lookup."""

    def __init__(self, lengths: list[int], allow_empty: bool = False):
        self.empty = not any(lengths)
        if self.empty:
            if allow_empty:
                return
            raise LzxError('empty Huffman tree')
        table = [None] * (1 << TABLE_BITS)
        code = 0
        for length in range(1, TABLE_BITS + 1):
            for sym, l in enumerate(lengths):
                if l != length:
                    continue
                span = 1 << (TABLE_BITS - length)
                start = code * span
                if start + span > len(table):
                    raise LzxError('Huffman lengths overflow')
                table[start:start + span] = [(sym, length)] * span
                code += 1
            code <<= 1
        self.table = table

    def decode(self, bits: Bits) -> int:
        entry = self.table[bits.peek(TABLE_BITS)]
        if entry is None:
            raise LzxError('bad Huffman code')
        bits.remove(entry[1])
        return entry[0]


def read_lengths(bits: Bits, lens: list[int], first: int, last: int) -> None:
    pretree = Huffman([bits.read(4) for _ in range(20)])
    x = first
    while x < last:
        z = pretree.decode(bits)
        if z == 17:
            y = bits.read(4) + 4
            lens[x:x + y] = [0] * y
            x += y
        elif z == 18:
            y = bits.read(5) + 20
            lens[x:x + y] = [0] * y
            x += y
        elif z == 19:
            y = bits.read(1) + 4
            z = pretree.decode(bits)
            z = (lens[x] - z) % 17
            lens[x:x + y] = [z] * y
            x += y
        else:
            lens[x] = (lens[x] - z) % 17
            x += 1


def decompress(data: bytes, out_size: int, window_bits: int = WINDOW_BITS) -> bytes:
    """One LZX stream (frames of 32 KB) into out_size bytes."""
    window_size = 1 << window_bits
    num_main = NUM_CHARS + (POSITION_SLOTS[window_bits] << 3)
    bits = Bits(data)
    out = bytearray(out_size)   # the output is the window: a match reaches back at most window_size
    pos = 0
    r0 = r1 = r2 = 1
    main_lens = [0] * num_main
    length_lens = [0] * SECONDARY_LENGTHS
    block_type, block_remaining, block_length = None, 0, 0
    main = length = aligned = None
    if bits.read(1):   # E8 translation: XMem never asks for it
        bits.read(16)
        bits.read(16)
        raise LzxError('E8 translation is not supported')

    while pos < out_size:
        frame_end = min(pos + FRAME, out_size)
        while pos < frame_end:
            if block_remaining == 0:
                if block_type == UNCOMPRESSED and block_length & 1:
                    bits.byte()
                block_type = bits.read(3)
                block_remaining = block_length = (bits.read(16) << 8) | bits.read(8)
                if block_type == ALIGNED:
                    aligned = Huffman([bits.read(3) for _ in range(8)])
                if block_type in (VERBATIM, ALIGNED):
                    read_lengths(bits, main_lens, 0, 256)
                    read_lengths(bits, main_lens, 256, num_main)
                    main = Huffman(main_lens)
                    read_lengths(bits, length_lens, 0, SECONDARY_LENGTHS)
                    length = Huffman(length_lens, allow_empty=True)
                elif block_type == UNCOMPRESSED:
                    if bits.count == 0:
                        bits.ensure(16)
                    bits.count = bits.buf = 0
                    r0, r1, r2 = struct.unpack('<3I', bytes(bits.byte() for _ in range(12)))
                else:
                    raise LzxError(f'bad block type {block_type}')

            run = min(block_remaining, frame_end - pos)
            block_remaining -= run
            if block_type == UNCOMPRESSED:
                for _ in range(run):
                    out[pos] = bits.byte()
                    pos += 1
                continue
            target = pos + run
            while pos < target:
                sym = main.decode(bits)
                if sym < NUM_CHARS:
                    out[pos] = sym
                    pos += 1
                    continue
                sym -= NUM_CHARS
                match_length = sym & PRIMARY_LENGTHS
                if match_length == PRIMARY_LENGTHS:
                    if length.empty:
                        raise LzxError('length symbol with an empty tree')
                    match_length += length.decode(bits)
                match_length += MIN_MATCH
                slot = sym >> 3
                if slot == 0:
                    offset = r0
                elif slot == 1:
                    offset, r1 = r1, r0
                    r0 = offset
                elif slot == 2:
                    offset, r2 = r2, r0
                    r0 = offset
                else:
                    extra = 17 if slot >= 36 else EXTRA_BITS[slot]
                    offset = POSITION_BASE[slot] - 2
                    if extra >= 3 and block_type == ALIGNED:
                        if extra > 3:
                            offset += bits.read(extra - 3) << 3
                        offset += aligned.decode(bits)
                    elif extra:
                        offset += bits.read(extra)
                    r2, r1, r0 = r1, r0, offset
                if offset > pos or pos + match_length > out_size:
                    raise LzxError('match outside the output')
                src = pos - offset
                if offset >= match_length:
                    out[pos:pos + match_length] = out[src:src + match_length]
                else:
                    for k in range(match_length):
                        out[pos + k] = out[src + k]
                pos += match_length
            # a match may run past the run: it counts against the block
            over = pos - target
            if over > 0:
                if over > block_remaining:
                    raise LzxError('match ran past its block')
                block_remaining -= over
        if pos != frame_end:
            raise LzxError('decoded past the frame')
        # each frame starts on a 16-bit boundary
        if bits.count > 0:
            bits.ensure(16)
        bits.remove(bits.count & 15)
    return bytes(out)


class BitWriter:
    """MSB-first bits in 16-bit little-endian words, as LZX reads them."""

    def __init__(self):
        self.out, self.buf, self.count = bytearray(), 0, 0

    def write(self, value: int, n: int) -> None:
        self.buf = (self.buf << n) | (value & ((1 << n) - 1))
        self.count += n
        while self.count >= 16:
            self.count -= 16
            self.out += struct.pack('<H', (self.buf >> self.count) & 0xFFFF)
        self.buf &= (1 << self.count) - 1

    def align(self) -> None:
        """To the next 16-bit boundary (the rest of the word zeros)."""
        if self.count:
            self.write(0, 16 - self.count)


def huffman_lengths(freqs: list[int], limit: int) -> list[int]:
    """Code lengths of a complete Huffman code for the symbols with a count, none over limit
    (counts halved until it fits). Two symbols at least, so the code is complete."""
    freqs = list(freqs)
    used = [i for i, f in enumerate(freqs) if f]
    for extra in range(len(freqs)):
        if len(used) >= 2:
            break
        if not freqs[extra]:
            freqs[extra] = 1
            used.append(extra)
    while True:
        heap = [(freqs[i], i, [i]) for i in used]
        heapq.heapify(heap)
        lengths = [0] * len(freqs)
        tie = len(freqs)
        while len(heap) > 1:
            w1, _, a = heapq.heappop(heap)
            w2, _, b = heapq.heappop(heap)
            for sym in a + b:
                lengths[sym] += 1
            heapq.heappush(heap, (w1 + w2, tie, a + b))
            tie += 1
        if max(lengths) <= limit:
            return lengths
        freqs = [(f + 1) // 2 if f else 0 for f in freqs]


def canonical_codes(lengths: list[int]) -> list[int]:
    """The codes Huffman (above) gives these lengths: by length, then by symbol."""
    codes, code = [0] * len(lengths), 0
    for length in range(1, max(lengths) + 1):
        for sym, l in enumerate(lengths):
            if l == length:
                codes[sym] = code
                code += 1
        code <<= 1
    return codes


def write_lengths(bits: BitWriter, old: list[int], new: list[int]) -> None:
    """new[] as read_lengths reads it over old[]: a pretree, then a code per length (17 and 18
    for runs of zeros, otherwise the difference from the old length)."""
    ops, x = [], 0
    while x < len(new):
        run = 0
        while x + run < len(new) and new[x + run] == 0 and run < 51:
            run += 1
        if run >= 20:
            ops.append((18, run - 20, 5))
            x += run
        elif run >= 4:
            ops.append((17, run - 4, 4))
            x += run
        else:
            ops.append(((old[x] - new[x]) % 17, 0, 0))
            x += 1
    freqs = [0] * 20
    for z, _, _ in ops:
        freqs[z] += 1
    lengths = huffman_lengths(freqs, 15)
    codes = canonical_codes(lengths)
    for l in lengths:
        bits.write(l, 4)
    for z, extra, n in ops:
        bits.write(codes[z], lengths[z])
        if n:
            bits.write(extra, n)
    old[:] = new


def tokenize(data: bytes, chain: int = 24) -> list[list]:
    """Each 32 KB frame of data as literals (ints) and matches ((length, offset)): matches reach
    back at most the window (into earlier frames too) and never past their frame's end."""
    window = (1 << WINDOW_BITS) - 3
    head: dict = {}
    prev: dict = {}
    frames = []
    pos = 0
    for start in range(0, len(data), FRAME):
        end = min(start + FRAME, len(data))
        out = []
        while pos < end:
            best_len, best_off = 0, 0
            limit = min(257, end - pos)
            if limit >= 3:
                cand = head.get(data[pos:pos + 3])
                tries = chain
                while cand is not None and tries and pos - cand <= window:
                    if data[cand + best_len] == data[pos + best_len]:
                        n, step = 3, 32
                        while n < limit:
                            k = min(step, limit - n)
                            if data[cand + n:cand + n + k] == data[pos + n:pos + n + k]:
                                n += k
                            elif k == 1:
                                break
                            else:
                                step = max(1, k // 2)
                        if n > best_len:
                            best_len, best_off = n, pos - cand
                            if n >= limit:
                                break
                    cand = prev.get(cand)
                    tries -= 1
            if best_len >= 3:
                out.append((best_len, best_off))
                stop = pos + best_len
            else:
                out.append(data[pos])
                stop = pos + 1
            while pos < stop:
                key = data[pos:pos + 3]
                prev[pos] = head.get(key)
                head[key] = pos
                old = pos - window - 1
                if old >= 0:
                    prev.pop(old, None)
                pos += 1
        frames.append(out)
    return frames


def compress_frames(data: bytes, window_bits: int = WINDOW_BITS) -> list[bytes]:
    """data as one LZX stream (what decompress() reads), as its frames' bytes. Like the game's own
    files: one verbatim block for all of it (theirs are aligned-offset blocks), its trees first;
    the bits realigned to 16 at each 32 KB frame's end. Matches stay in their frame."""
    num_main = NUM_CHARS + (POSITION_SLOTS[window_bits] << 3)
    if not data:
        return []
    r0 = 1
    frames_syms = []
    main_freq, length_freq = [0] * num_main, [0] * SECONDARY_LENGTHS
    for tokens in tokenize(data):
        syms = []
        for t in tokens:
            if isinstance(t, int):
                syms.append((t, None, 0, 0))
                main_freq[t] += 1
                continue
            length, offset = t
            if offset == r0:
                slot, extra, extra_bits = 0, 0, 0
            else:
                formatted = offset + 2
                slot = bisect.bisect_right(POSITION_BASE, formatted) - 1
                extra_bits = EXTRA_BITS[slot]
                extra = formatted - POSITION_BASE[slot]
                r0 = offset
            header = min(length - MIN_MATCH, PRIMARY_LENGTHS)
            sym = NUM_CHARS + (slot << 3) + header
            more = length - MIN_MATCH - PRIMARY_LENGTHS if header == PRIMARY_LENGTHS else None
            syms.append((sym, more, extra, extra_bits))
            main_freq[sym] += 1
            if more is not None:
                length_freq[more] += 1
        frames_syms.append(syms)
    main_lens = huffman_lengths(main_freq, 16)
    length_lens = huffman_lengths(length_freq, 16)
    main_codes, length_codes = canonical_codes(main_lens), canonical_codes(length_lens)
    bits = BitWriter()
    bits.write(0, 1)                    # no E8 translation
    bits.write(VERBATIM, 3)
    bits.write(len(data) >> 8, 16)
    bits.write(len(data) & 0xFF, 8)
    old = [0] * num_main
    part = old[:256]
    write_lengths(bits, part, main_lens[:256])
    part = old[256:]
    write_lengths(bits, part, main_lens[256:])
    write_lengths(bits, [0] * SECONDARY_LENGTHS, length_lens)
    frames = []
    for syms in frames_syms:
        for sym, more, extra, extra_bits in syms:
            bits.write(main_codes[sym], main_lens[sym])
            if more is not None:
                bits.write(length_codes[more], length_lens[more])
            if extra_bits:
                bits.write(extra, extra_bits)
        bits.align()
        frames.append(bytes(bits.out))
        bits.out = bytearray()
    return frames


def xmem_stream(payload: bytes) -> bytes:
    """The LZX bytes of one XMem chunk: its blocks' bytes, without their size words."""
    out, i = bytearray(), 0
    while i + 2 <= len(payload):
        if payload[i] == 0xFF:
            csize = struct.unpack('>H', payload[i + 3:i + 5])[0]
            i += 5
        else:
            csize = struct.unpack('>H', payload[i:i + 2])[0]
            i += 2
        if csize == 0:
            break
        out += payload[i:i + csize]
        i += csize
    return bytes(out)


def unchunk(data: bytes) -> bytes:
    """A 'chunklzx' file unpacked; any other file as it is."""
    if data[:8] != b'chunklzx':
        return data
    _version, total, chunk, count, align = struct.unpack('>5I', data[8:28])
    pos, out = 0x20, bytearray()
    for _ in range(count):
        start = pos + 12
        if align:
            start = (start + align - 1) // align * align
        n, method = struct.unpack('>2I', data[start - 8:start])
        if method != 3:
            raise LzxError(f'chunk method {method}: only LZX (3) is known')
        out += decompress(xmem_stream(data[start:start + n - 4]), min(chunk, total - len(out)))
        pos = start + n - 4
    if len(out) != total:
        raise LzxError(f'unpacked {len(out)} bytes of {total}')
    return bytes(out)


if __name__ == '__main__':
    src, dst = sys.argv[1:3]
    with open(src, 'rb') as f:
        unpacked = unchunk(f.read())
    with open(dst, 'wb') as f:
        f.write(unpacked)
    print(f'{len(unpacked)} bytes')
