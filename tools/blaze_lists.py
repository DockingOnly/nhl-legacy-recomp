"""Element types of Blaze TDF list members, read from the game's class constructors.

tools/blaze_tdf.py reads each class's member table, which says a member is a list but not of
what. The constructors say:

- A list of structs is built by sub_824C4878(list, allocator, name, element size, 1), then its
  own vtable is stored over it. That vtable's entry 12 constructs one element in place: it
  either stores the element class's vtable itself or branches to the element's constructor.
- Any other list (integers, strings, ...) uses a different base constructor; its vtable is
  reported, and lists sharing a vtable share an element type.

Each class's vtable starts 0x14 before its getFullName entry (blaze_tdf finds that entry), and
its constructor is the function that stores that vtable at 0 of the object.

    python tools/blaze_lists.py [Blaze::CardHouse:: ...]

Prints `Class.TAG: list<Element>` per list member, or `list<? vtable XXXXXXXX>`.
"""

from __future__ import annotations

import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import blaze_tdf as b  # noqa: E402

STRUCT_VECTOR_CTOR = 0x824C4878
FN = re.compile(r"DEFINE_REX_FUNC\(sub_([0-9A-F]{8})\) \{\n(.*?)\n\}\n", re.S)


def functions() -> dict[int, list[str]]:
    """Every generated function's instructions (the // comments)."""
    out = {}
    for path in sorted(b.GENERATED.glob("nhllegacy_recomp.*.cpp")):
        for m in FN.finditer(path.read_text(errors="replace")):
            out[int(m[1], 16)] = [l.strip()[3:] for l in m[2].splitlines()
                                  if l.strip().startswith("// ")]
    return out


def constants(ins: list[str]):
    """Yield (instruction, regs) with regs the constants known before it (lis/addi/ori/mr)."""
    regs: dict[str, int] = {}
    for s in ins:
        yield s, regs
        if m := re.match(r"lis r(\d+),(-?\d+)$", s):
            regs[m[1]] = (int(m[2]) << 16) & 0xFFFFFFFF
        elif m := re.match(r"(?:addi|ori) r(\d+),r(\d+),(-?\d+)$", s):
            if m[2] in regs:
                regs[m[1]] = (regs[m[2]] + int(m[3])) & 0xFFFFFFFF
            else:
                regs.pop(m[1], None)
        elif m := re.match(r"li r(\d+),(-?\d+)$", s):
            regs[m[1]] = int(m[2]) & 0xFFFFFFFF
        elif m := re.match(r"mr r(\d+),r(\d+)$", s):
            if m[2] in regs:
                regs[m[1]] = regs[m[2]]
            else:
                regs.pop(m[1], None)
        elif m := re.match(r"\w+ r(\d+),", s):
            if not s.startswith(("st", "cmp")):
                regs.pop(m[1], None)


def main() -> None:
    prefixes = sys.argv[1:] or ["Blaze::"]
    image = b.Image(b.IMAGE)
    tiny = b.tiny_functions()
    data = image.data
    vtables: dict[int, str] = {}  # vtable -> class
    tables = b.classes(image, tiny)
    for o in range(0, len(data) - 20, 4):
        f = int.from_bytes(data[o:o + 4], "big")
        if f in tiny and (full := image.string(tiny[f])) in tables:
            vtables.setdefault(b.BASE + o - 0x14, full)
    funcs = functions()

    # Constructors: functions storing a class vtable at 0 of the object.
    ctor_of: dict[str, int] = {}
    class_of_ctor: dict[int, str] = {}
    for address, ins in funcs.items():
        for s, regs in constants(ins):
            if (m := re.match(r"stw r(\d+),0\(r(\d+)\)$", s)) and regs.get(m[1]) in vtables:
                name = vtables[regs[m[1]]]
                ctor_of.setdefault(name, address)
                class_of_ctor.setdefault(address, name)
                break

    def element(vector_vtable: int) -> str:
        fn = image.word(vector_vtable + 12 * 4)
        ins = funcs.get(fn, [])
        for s, regs in constants(ins):
            if (m := re.match(r"stw r(\d+),0\(r4\)$", s)) and regs.get(m[1]) in vtables:
                return vtables[regs[m[1]]]
            if m := re.match(r"b 0x([0-9a-f]+)$", s):
                target = int(m[1], 16)
                if target in class_of_ctor:
                    return class_of_ctor[target]
                # A constructor that starts with a prologue call: look one level in.
                for s2, regs2 in constants(funcs.get(target, [])):
                    if (m2 := re.match(r"stw r(\d+),0\(r(\d+)\)$", s2)) and \
                            regs2.get(m2[1]) in vtables:
                        return vtables[regs2[m2[1]]]
        return f"? element fn {fn:08X}"

    json_path = b.ROOT / "out" / "hut-spike" / "blaze-tdf.json"
    members = json.loads(json_path.read_text()) if json_path.exists() else {}
    for name in sorted(tables):
        if not name.startswith(tuple(prefixes)) or name not in ctor_of:
            continue
        lists = {m["offset"]: m["tag"] for m in members.get(name, []) if m["type"] == "list"}
        if not lists:
            continue
        pending: dict[int, tuple[int, int]] = {}  # offset -> (base ctor, element size)
        found: dict[int, str] = {}
        last_r3 = None
        for s, regs in constants(funcs[ctor_of[name]]):
            if m := re.match(r"addi r3,r(\d+),(\d+)$", s):
                last_r3 = int(m[2])
            elif m := re.match(r"bl 0x([0-9a-f]+)$", s):
                if last_r3 is not None:
                    pending[last_r3] = (int(m[1], 16), regs.get("7", 0))
                last_r3 = None
            elif (m := re.match(r"stw r(\d+),(\d+)\(r\d+\)$", s)) and int(m[2]) in lists:
                off, vt = int(m[2]), regs.get(m[1])
                if vt is None or off in found:
                    continue
                base, size = pending.get(off, (0, 0))
                if base == STRUCT_VECTOR_CTOR:
                    found[off] = f"list<{element(vt)}> ({size} bytes)"
                else:
                    found[off] = f"list<? vtable {vt:08X}>"
        for off, tag in sorted(lists.items(), key=lambda kv: kv[1]):
            print(f"{name}.{tag}: {found.get(off, 'list<? (not found in the constructor)>')}")


if __name__ == "__main__":
    main()
