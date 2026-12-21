"""Makes vectors.inc, the codec's test vectors, with server/blaze/tdf.py (the reference).

    python tests/hut/make_vectors.py

Each vector is a packet body in hex and the text tdf.dump prints for it; the C++ tests decode the
body, dump it and encode it again, and want all three to match. The error vectors are bodies the
Python decoder refuses, with its message. Nothing here is EA's: tags and values are made up.
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "server"))

from blaze import tdf  # noqa: E402
from blaze.tdf import (BLOB, INT, INT_LIST, OBJECT_ID, OBJECT_TYPE, STRING, STRUCT, UNION_UNSET,  # noqa: E402
                       Field, blob, i, lst, mp, s, struct, union)


def tag(t: str) -> bytes:
    return tdf.encode_tag(t)


def raw(t: str, kind: int, payload: bytes) -> bytes:
    return tag(t) + bytes([kind]) + payload


v = tdf.encode_varint

ints = [0, 1, -1, 63, 64, -64, 65, 1000, -1000, 2**31, 2**32, 2**62, 2**63 - 1, -(2**63)]
VECTORS = {
    "ints": [i(f"I{n:03d}", value) for n, value in enumerate(ints)],
    "strings": [s("S001", ""), s("S002", "abc"), s("S003", "h\u00e9llo w\u00f6rld"), s("S004", "it's"),
                s("S005", 'say "hi"'), s("S006", "it's \"both\""), s("S007", "tab\there\nnl"),
                s("S008", "back\\slash")],
    "blobs": [blob("B001", b""), blob("B002", b"\x00\x01\xff\x7f")],
    "structs": [struct("ST01", [i("AAAA", 5), struct("INNR", [s("KEY", "k"), i("VAL", -3)]),
                                s("ZZZZ", "end")]),
                struct("ST02", [])],
    "lists": [lst("L001", INT, [1, 2, 3, -4, 70000]), lst("L002", INT, []),
              lst("L003", STRING, ["a", "b b", ""]),
              lst("L004", STRUCT, [[i("ONE", 1)], [i("ONE", 2), s("TWO", "x")], []]),
              lst("L005", BLOB, [b"", b"ab"]),
              lst("L006", INT_LIST, [[1, 2], [], [-3]]),
              lst("L007", OBJECT_ID, [(0, 0, 0), (1, 2, 3)]),
              lst("L008", STRUCT, [])],
    "maps": [mp("M001", INT, STRING, [(1, "a"), (2, "b")]), mp("M002", STRING, STRING, []),
             mp("M003", STRING, STRUCT, [("k", [i("AAA", 1), s("BBB", "two")]), ("e", [])]),
             mp("M004", STRING, INT, [("x", -1), ("y", 2**40)])],
    "unions": [union("U001", 0, struct("VALU", [s("GTAG", "Name"), i("XUID", -5)])),
               Field("U002", tdf.UNION, None, UNION_UNSET),
               union("U003", 3, i("NUM", 7)), union("U004", 1, s("TXT", "t"))],
    "unionlist": [lst("HNET", STRUCT, [(0, [struct("VALU", [i("IP", 1), i("PORT", 2)])]),
                                       (UNION_UNSET, None), (1, [])])],
    "ids": [Field("IL01", INT_LIST, [1, -2, 300]), Field("IL02", INT_LIST, []),
            Field("OI01", OBJECT_ID, (3, -4, 5)), Field("OT01", OBJECT_TYPE, (1, 2))],
}
VECTORS = {name: tdf.encode(fields) for name, fields in VECTORS.items()}

# Floats the Python encoder can't write (big-endian single precision).
VECTORS["floats"] = (raw("FLT1", 10, bytes.fromhex("3fc00000")) + raw("FLT2", 10, bytes.fromhex("3dcccccd")) +
                     raw("FLT3", 10, bytes.fromhex("00000000")) + raw("FLT4", 10, bytes.fromhex("c0490fdb")) +
                     raw("FLT5", 10, bytes.fromhex("42f6e979")))
# Lists inside lists (the decoder takes them; the Python encoder can't write the inner type byte).
VECTORS["nestedlists"] = raw("NEST", 4, bytes([4]) + v(2) + bytes([0]) + v(2) + v(1) + v(2) +
                             bytes([0]) + v(1) + v(-9))
VECTORS["empty"] = b""


def depth(n: int) -> bytes:
    """n structs inside each other, each with one field that holds the next."""
    return b"".join(raw("DEEP", 3, b"") for _ in range(n)) + b"\0" * n


# Structs 32 deep are fine, 33 are too many.
VECTORS["depth32"] = depth(32)

ERRORS = {
    "tag_cut": tag("ABC")[:2],
    "tag_only": tag("ABC"),
    "int_no_value": tag("ABC") + bytes([0]),
    "int_continues": tag("ABC") + bytes([0, 0x80]),
    "string_short": raw("ABC", 1, v(5) + b"ab"),
    "blob_short": raw("ABC", 2, v(4) + b"ab"),
    "string_count_negative": raw("ABC", 1, v(-1)),
    "struct_no_end": raw("ABC", 3, b""),
    "struct_field_then_nothing": raw("ABC", 3, raw("DEF", 0, v(1))),
    "list_count_large": raw("ABC", 4, bytes([0]) + v(1000) + v(1)),
    "list_ends": raw("ABC", 4, bytes([0]) + v(3) + v(1) + v(2)),
    "map_count_large": raw("ABC", 5, bytes([1, 1]) + v(50) + b"\1a\0"),
    "int_list_count_large": raw("ABC", 7, v(9) + v(1)),
    "depth33": depth(33),
    "varint_11_bytes": raw("ABC", 0, bytes([0x80] * 10 + [0x01])),
    "unknown_field_type": raw("ABC", 11, v(1)),
    "unknown_element_type": raw("ABC", 4, bytes([99]) + v(1) + b"\1"),
    "float_cut": raw("ABC", 10, b"\x3f\xc0"),
    "union_no_field": raw("ABC", 6, bytes([2])),
    "object_id_short": raw("ABC", 9, v(1) + v(2)),
    "union_list_ends": raw("HNET", 4, bytes([3]) + v(1) + bytes([0]) + raw("ABC", 0, v(1))),
    "nested_lists_deep": raw("ABC", 4, bytes([4]) + v(1)) * 40,
}
messages = {}
for name, body in ERRORS.items():
    try:
        tdf.decode(body)
    except ValueError as error:
        messages[name] = str(error)
    else:
        sys.exit(f"error vector {name} decodes in Python")
for name, body in VECTORS.items():
    tdf.decode(body)


def cpp_string(text: str) -> str:
    return 'R"DUMP(' + text + ')DUMP"'


out = ["// Made by tests/hut/make_vectors.py from server/blaze/tdf.py. Do not edit.", "",
       "struct Vector {", "  const char* name;", "  const char* hex;", "  const char* dump;", "};",
       "inline const Vector kVectors[] = {"]
for name, body in VECTORS.items():
    out.append(f'    {{"{name}", "{body.hex()}", {cpp_string(tdf.dump(tdf.decode(body)))}}},')
out += ["};", "", "struct ErrorVector {", "  const char* name;", "  const char* hex;", "  const char* message;", "};",
        "inline const ErrorVector kErrorVectors[] = {"]
for name, body in ERRORS.items():
    out.append(f'    {{"{name}", "{body.hex()}", {cpp_string(messages[name])}}},')
out += ["};", ""]
(Path(__file__).parent / "vectors.inc").write_text("\n".join(out), encoding="utf-8", newline="\n")
print(f"{len(VECTORS)} vectors, {len(ERRORS)} error vectors")
