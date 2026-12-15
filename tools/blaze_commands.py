"""Command and notification names of a Blaze component, with their numbers, from the game.

BlazeSDK components have a getCommandName(id) (and notification) function: a binary search
over compares that returns a name string. This walks the recompiled function for every id
it compares against, and every id behind a jump table (the recompiler's switch after a bctr).
Usage: python tools/blaze_commands.py 82FCDF90
"""
import glob
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BASE = 0x82000000


def function_lines(address: int) -> list[tuple[str | None, str | dict]]:
    for path in sorted((ROOT / "generated" / "default").glob("nhllegacy_recomp.*.cpp")):
        text = path.read_text(errors="replace")
        m = re.search(r"DEFINE_REX_FUNC\(sub_%08X\) \{\n(.*?)\n\}\n" % address, text, re.S)
        if m:
            out, label, case = [], None, None
            for line in m.group(1).splitlines():
                s = line.strip()
                if re.match(r"loc_[0-9A-F]{8}:", s):
                    label = s[4:12]
                elif s.startswith("// "):
                    out.append((label, s[3:]))
                    label = None
                elif s.startswith("switch (ctx.r"):
                    # bctr through a jump table: {"reg": n, case index: label}
                    out.append((None, {"reg": re.match(r"switch \(ctx\.r(\d+)", s)[1]}))
                elif c := re.match(r"case (\d+):", s):
                    case = int(c[1])
                elif (g := re.match(r"goto loc_([0-9A-F]{8});", s)) and case is not None:
                    out[-1][1][case] = g[1]
                    case = None
            return out
    raise SystemExit(f"no function {address:08X}")


def run(lines, value: int, image: bytes) -> str | None:
    labels = {lab: i for i, (lab, _) in enumerate(lines) if lab}
    regs, cmp, pc = {}, 0, 0
    for _ in range(400):
        if pc >= len(lines):
            return None
        ins = lines[pc][1]
        pc += 1
        if isinstance(ins, dict):
            target = ins.get(regs.get(ins["reg"], -1))
            if target is None:
                return None
            pc = labels[target]
            continue
        if m := re.match(r"clrlwi r(\d+),r4,16", ins):
            regs[m[1]] = value
        elif m := re.match(r"cmplwi cr6,r(\d+),(\d+)", ins):
            a, b = regs.get(m[1], 0) & 0xFFFFFFFF, int(m[2])
            cmp = (a > b) - (a < b)
        elif m := re.match(r"cmpwi cr6,r(\d+),(-?\d+)", ins):
            a, b = regs.get(m[1], 0), int(m[2])
            a = a - (1 << 32) if a & 0x80000000 else a
            cmp = (a > b) - (a < b)
        elif m := re.match(r"(beq|bne|bgt|blt|bge|ble) cr6,0x([0-9a-f]+)", ins):
            take = {"beq": cmp == 0, "bne": cmp != 0, "bgt": cmp > 0, "blt": cmp < 0,
                    "bge": cmp >= 0, "ble": cmp <= 0}[m[1]]
            if take:
                pc = labels[m[2].upper()]
        elif m := re.match(r"b 0x([0-9a-f]+)", ins):
            pc = labels.get(m[1].upper(), len(lines))
        elif m := re.match(r"lis r(\d+),(-?\d+)", ins):
            regs[m[1]] = (int(m[2]) << 16) & 0xFFFFFFFF
        elif m := re.match(r"addi r(\d+),r(\d+),(-?\d+)", ins):
            regs[m[1]] = (regs.get(m[2], 0) + int(m[3])) & 0xFFFFFFFF
        elif ins.startswith("blr"):
            a = regs.get("3", 0) - BASE
            if 0 <= a < len(image):
                return image[a:image.index(b"\0", a)].decode(errors="replace")
            return None
    return None


def main() -> None:
    image = (ROOT / "out" / "guest-image.bin").read_bytes()
    lines = function_lines(int(sys.argv[1], 16))
    # Every id up to 0x1000: jump-table ids aren't compared against one by one.
    for v in range(0x1000):
        name = run(lines, v, image)
        if name:  # unknown ids get the default, an empty string
            print(f"0x{v:04X} {name}")


if __name__ == "__main__":
    main()
