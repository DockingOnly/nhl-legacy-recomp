#!/usr/bin/env python3
"""Check, summarise and update the live roadmap (docs/roadmap/roadmap.json).

The page (docs/roadmap/index.html) draws everything from that file, so closing work is one
command here, a commit, and a republish of roadmap.json. The format is in docs/roadmap/README.md.

  python scripts/roadmap.py                      check the file and print a summary
  python scripts/roadmap.py set m4.padtest done  mark an item done (today, at HEAD)
  python scripts/roadmap.py set m4.heavy doing   or doing / todo / dropped
  python scripts/roadmap.py set M4 done          close a milestone (M5 active: start one)
  python scripts/roadmap.py add M4 m4.hdr10 "HDR10 output" --w 0.5
  python scripts/roadmap.py move m4.hdr M7       carry an item to another milestone
  python scripts/roadmap.py fmt                  rewrite the file in its standard layout

Progress is worked out the same way here and on the page: an item counts its weight `w`
(default 1) when done and half when doing; moved and dropped items don't count; a closed
milestone is 100%. A group's progress weighs each milestone by the midpoint of its effort.

The forecast scales the plan by the pace so far: the estimated weeks of work done (every
milestone's effort times its progress) against the days from project.started to `updated`.
"""
import argparse
import datetime as dt
import json
import math
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DATA = ROOT / "docs" / "roadmap" / "roadmap.json"

ITEM_STATUS = {"done", "doing", "todo", "moved", "dropped"}
MILESTONE_STATUS = {"done", "active", "planned", "waiting"}
TRACK_STATUS = MILESTONE_STATUS
DECISION_STATUS = {"open", "decided"}
DATE = re.compile(r"^\d{4}-\d{2}-\d{2}$")


# ---------- reading and writing ----------

def load(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def dumps(o, level=0):
    """JSON with leaf objects (no nested objects) on one line: one item per line in diffs."""
    pad, inner = "  " * level, "  " * (level + 1)
    leaf = lambda v: not isinstance(v, (dict, list)) or (
        isinstance(v, list) and all(not isinstance(x, (dict, list)) for x in v))
    if isinstance(o, dict):
        if all(leaf(v) for v in o.values()) and level > 1:
            return json.dumps(o, ensure_ascii=False)
        body = ",\n".join(f"{inner}{json.dumps(k)}: {dumps(v, level + 1)}" for k, v in o.items())
        return "{\n" + body + "\n" + pad + "}" if o else "{}"
    if isinstance(o, list):
        if leaf(o):
            return json.dumps(o, ensure_ascii=False)
        return "[\n" + ",\n".join(inner + dumps(v, level + 1) for v in o) + "\n" + pad + "]"
    return json.dumps(o, ensure_ascii=False)


def save(data, path, stamp=True):
    if stamp:
        data["updated"] = dt.date.today().isoformat()
        head = git_head()
        if head:
            data["commit"] = head
    errors = check(data)
    if errors:
        sys.exit("Not saved:\n  " + "\n  ".join(errors))
    path.write_text(dumps(data) + "\n", encoding="utf-8", newline="\n")


def git_head():
    try:
        return subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT,
                              capture_output=True, text=True, check=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return None


# ---------- the model ----------

def counted(items):
    return [i for i in items if i.get("status") in ("done", "doing", "todo")]


def progress(m):
    if m.get("status") == "done":
        return 1.0
    items = counted(m.get("items", []))
    total = sum(i.get("w", 1) for i in items)
    if not total:
        return 0.0
    got = sum(i.get("w", 1) * (1 if i["status"] == "done" else 0.5)
              for i in items if i["status"] != "todo")
    return got / total


def mid(m):
    return (m["effort"][0] + m["effort"][-1]) / 2


def group_stats(data, gid):
    ms = [m for m in data["milestones"] if m["group"] == gid]
    counted = [m for m in ms if not m.get("on_hold")]  # on hold: listed, not in the figures
    total = sum(mid(m) for m in counted)
    done = sum(mid(m) * progress(m) for m in counted)
    left_lo = sum(m["effort"][0] * (1 - progress(m)) for m in counted)
    left_hi = sum(m["effort"][-1] * (1 - progress(m)) for m in counted)
    return ms, (done / total if total else 0), left_lo, left_hi


def rnd(x):
    return int(math.floor(x + 0.5))  # as JavaScript's Math.round, so the page agrees


def as_of(data):
    return dt.date.fromisoformat(data.get("updated") or dt.date.today().isoformat())


def pace(data):
    """Estimated weeks of work done against calendar time, or None before a milestone closes.

    Work done counts every milestone in every group (effort times progress); time runs from
    project.started to `updated`, both days counted. Side tracks take time without counting
    as work, so the pace errs slow.
    """
    ms = data["milestones"]
    if not any(m["status"] == "done" for m in ms):
        return None
    start = data["project"].get("started") or min(
        (m["started"] for m in ms if m.get("started")), default=None)
    if not start:
        return None
    days = (as_of(data) - dt.date.fromisoformat(start)).days + 1
    elo = sum(m["effort"][0] * progress(m) for m in ms)
    ehi = sum(m["effort"][-1] * progress(m) for m in ms)
    emid = sum(mid(m) * progress(m) for m in ms)
    if days < 1 or elo <= 0:
        return None
    return {"start": start, "days": days, "wks": days / 7, "elo": elo, "ehi": ehi,
            "emid": emid, "x": emid / (days / 7)}


def forecast(p, left_lo, left_hi):
    """Plan weeks left -> calendar weeks at the pace so far. The short end divides the low
    estimate of what's left by the high estimate of what's done, the long end the other way."""
    return left_lo * p["wks"] / p["ehi"], left_hi * p["wks"] / p["elo"]


def duration(lo, hi):
    if hi <= 0:
        return "none"
    if rnd(hi * 7) < 14:
        a = max(1, rnd(lo * 7))
        b = max(a, rnd(hi * 7))
        return f"{a if a == b else f'{a}-{b}'} day{'' if b == 1 else 's'}"
    a = max(1, rnd(lo))
    b = max(a, rnd(hi))
    return f"{a if a == b else f'{a}-{b}'} weeks"


def find(data, ident):
    for m in data["milestones"] + data.get("tracks", []):
        if m["id"] == ident:
            return m, None
        for i in m.get("items", []):
            if i["id"] == ident:
                return m, i
    return None, None


# ---------- checks ----------

def check(data):
    e = []
    if data.get("format") != "dock-roadmap/1":
        e.append('format must be "dock-roadmap/1"')
    for k in ("name", "accent"):
        if not data.get("project", {}).get(k):
            e.append(f"project.{k} is missing")
    groups = {g["id"] for g in data.get("groups", [])}
    if not groups:
        e.append("no groups")
    mids = [m["id"] for m in data.get("milestones", [])]
    if len(mids) != len(set(mids)):
        e.append("milestone ids repeat")
    seen = set()

    def dates(obj, where, *keys):
        for k in keys:
            v = obj.get(k)
            if v is not None and not (isinstance(v, str) and DATE.match(v)):
                e.append(f"{where}: {k} {v!r} is not YYYY-MM-DD")

    def items(owner, where):
        for i in owner.get("items", []):
            w = f"{where} {i.get('id', '?')}"
            if not i.get("id") or not i.get("text"):
                e.append(f"{w}: needs id and text")
            if i.get("id") in seen:
                e.append(f"{w}: id used twice")
            seen.add(i.get("id"))
            s = i.get("status")
            if s not in ITEM_STATUS:
                e.append(f"{w}: status {s!r} not one of {sorted(ITEM_STATUS)}")
            if s == "done" and not i.get("date"):
                e.append(f"{w}: done needs a date")
            if s == "moved" and i.get("to") not in mids:
                e.append(f"{w}: moved needs `to`, a milestone id")
            if i.get("from") and i["from"] not in mids:
                e.append(f"{w}: from {i['from']!r} is not a milestone")
            if not isinstance(i.get("w", 1), (int, float)) or i.get("w", 1) <= 0:
                e.append(f"{w}: w must be a positive number")
            dates(i, w, "date")

    for m in data.get("milestones", []):
        w = m.get("id", "?")
        for k in ("id", "group", "name", "effort", "status"):
            if k not in m:
                e.append(f"{w}: {k} is missing")
        if m.get("group") not in groups:
            e.append(f"{w}: group {m.get('group')!r} unknown")
        if m.get("status") not in MILESTONE_STATUS:
            e.append(f"{w}: status {m.get('status')!r} not one of {sorted(MILESTONE_STATUS)}")
        eff = m.get("effort")
        if not (isinstance(eff, list) and 1 <= len(eff) <= 2
                and all(isinstance(x, (int, float)) and x > 0 for x in eff)):
            e.append(f"{w}: effort must be [weeks] or [low, high]")
        if m.get("status") == "done" and not m.get("closed"):
            e.append(f"{w}: done needs a closed date")
        if m.get("status") == "active" and not m.get("started"):
            e.append(f"{w}: active needs a started date")
        dates(m, w, "started", "closed")
        items(m, w)
    for t in data.get("tracks", []):
        w = f"track {t.get('id', '?')}"
        if t.get("status") not in TRACK_STATUS:
            e.append(f"{w}: status {t.get('status')!r} not one of {sorted(TRACK_STATUS)}")
        dates(t, w, "started", "closed")
        items(t, w)
    for d in data.get("decisions", []):
        if d.get("status") not in DECISION_STATUS:
            e.append(f"decision {d.get('id')}: status not one of {sorted(DECISION_STATUS)}")
        dates(d, f"decision {d.get('id')}", "date")
    for x in data.get("metrics", []):
        if not x.get("label") or "value" not in x:
            e.append(f"metric {x}: needs label and value")
    dates(data, "file", "updated")
    return e


# ---------- commands ----------

def summary(data):
    p = data["project"]
    print(f"{p['name']}: updated {data.get('updated')} at {data.get('commit')}")
    pc = pace(data)
    if pc:
        print(f"\nPace: {pc['elo']:.0f}-{pc['ehi']:.0f} estimated weeks of work done in {pc['days']} days"
              f" ({pc['start']} to {as_of(data)}), {pc['x']:.1f}x the plan's pace")
    cl = ch = 0.0
    for g in data["groups"]:
        ms, pct, lo, hi = group_stats(data, g["id"])
        line = f"\n{g['name']}: {pct:.0%} by effort, about {lo:.0f}-{hi:.0f} weeks left by the plan"
        if pc and ms:
            flo, fhi = forecast(pc, lo, hi)
            cl, ch = cl + flo, ch + fhi
            d0 = as_of(data) + dt.timedelta(days=rnd(cl * 7))
            d1 = as_of(data) + dt.timedelta(days=rnd(ch * 7))
            line += f"; {duration(flo, fhi)} at the pace so far, done about {d0} to {d1}"
        print(line)
        for m in ms:
            items = counted(m.get("items", []))
            n_done = sum(1 for i in items if i["status"] == "done")
            print(f"  {m['id']:<4} {m['name']:<22} {m['status']:<8} {progress(m):>4.0%}"
                  f"  {n_done}/{len(items)} items")
    for t in data.get("tracks", []):
        items = counted(t.get("items", []))
        n_done = sum(1 for i in items if i["status"] == "done")
        print(f"\nTrack: {t['name']} ({t['status']}{', ' + t['outcome'] if t.get('outcome') else ''})"
              f": {n_done}/{len(items)} items")
    opened = [d for d in data.get("decisions", []) if d["status"] == "open"]
    if opened:
        print(f"\nOpen decisions: {len(opened)}")


def cmd_set(data, ident, status, date, ref, note):
    owner, item = find(data, ident)
    if not owner:
        sys.exit(f"No milestone, track or item {ident!r}")
    today = date or dt.date.today().isoformat()
    if item is None:  # a milestone or track
        if status not in MILESTONE_STATUS:
            sys.exit(f"A milestone's status is one of {sorted(MILESTONE_STATUS)}")
        owner["status"] = status
        if status == "active":
            owner.setdefault("started", today)
        if status == "done":
            owner.setdefault("started", today)
            owner["closed"] = today
            left = [i["id"] for i in counted(owner.get("items", [])) if i["status"] != "done"]
            if left:
                print(f"Note: {owner['id']} closed with open items: {', '.join(left)}. "
                      "Move them (move ID MILESTONE) or drop them.")
        if note:
            owner["outcome"] = note
        return f"{owner['id']} {status}"
    if status not in ITEM_STATUS - {"moved"}:
        sys.exit(f"An item's status is one of {sorted(ITEM_STATUS - {'moved'})}; use move to carry it")
    item["status"] = status
    if status in ("done", "dropped"):
        item["date"] = today
    else:
        item.pop("date", None)
    if ref:
        item["ref"] = ref
    elif status == "done" and git_head():
        item.setdefault("ref", git_head())
    if note:
        item["note"] = note
    if status in ("doing", "done") and owner.get("status") == "planned" and owner in data["milestones"]:
        print(f"Note: {owner['id']} is still planned; `set {owner['id']} active` starts it.")
    return f"{item['id']} {status}"


def cmd_add(data, owner_id, ident, text, w, frm, tag):
    owner, item = find(data, owner_id)
    if not owner or item is not None:
        sys.exit(f"No milestone or track {owner_id!r}")
    if find(data, ident)[0]:
        sys.exit(f"{ident!r} already exists")
    new = {"id": ident, "text": text, "status": "todo"}
    if w is not None and w != 1:
        new["w"] = w
    if frm:
        new["from"] = frm
    if tag:
        new["tag"] = tag
    owner.setdefault("items", []).append(new)
    return f"added {ident} to {owner_id}"


def cmd_move(data, ident, to, date):
    owner, item = find(data, ident)
    if item is None:
        sys.exit(f"No item {ident!r}")
    dest = next((m for m in data["milestones"] if m["id"] == to), None)
    if not dest:
        sys.exit(f"No milestone {to!r}")
    item["status"], item["to"], item["date"] = "moved", to, date or dt.date.today().isoformat()
    base = re.sub(r"^[^.]+\.", "", ident)
    new_id = f"{to.lower()}.{base}"
    while find(data, new_id)[0]:
        new_id += "-2"
    dest.setdefault("items", []).append({"id": new_id, "text": item["text"], "status": "todo",
                                         **{k: item[k] for k in ("w", "tag") if k in item},
                                         "from": owner["id"]})
    return f"moved {ident} to {to} as {new_id}"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--file", type=Path, default=DATA)
    sub = ap.add_subparsers(dest="cmd")
    sub.add_parser("check")
    sub.add_parser("fmt")
    s = sub.add_parser("set")
    s.add_argument("id")
    s.add_argument("status")
    s.add_argument("--date")
    s.add_argument("--ref", help="commit or document that closed it (default: HEAD)")
    s.add_argument("--note")
    a = sub.add_parser("add")
    a.add_argument("owner", help="milestone or track id")
    a.add_argument("id")
    a.add_argument("text")
    a.add_argument("--w", type=float)
    a.add_argument("--from", dest="frm")
    a.add_argument("--tag")
    mv = sub.add_parser("move")
    mv.add_argument("id")
    mv.add_argument("to")
    mv.add_argument("--date")
    args = ap.parse_args()

    data = load(args.file)
    if args.cmd in (None, "check"):
        errors = check(data)
        if errors:
            print("Problems:\n  " + "\n  ".join(errors))
            sys.exit(1)
        summary(data)
        return
    if args.cmd == "fmt":
        save(data, args.file, stamp=False)
        print(f"Wrote {args.file}")
        return
    if args.cmd == "set":
        msg = cmd_set(data, args.id, args.status, args.date, args.ref, args.note)
    elif args.cmd == "add":
        msg = cmd_add(data, args.owner, args.id, args.text, args.w, args.frm, args.tag)
    else:
        msg = cmd_move(data, args.id, args.to, args.date)
    save(data, args.file)
    print(f"{msg}. Commit docs/roadmap/roadmap.json, then republish it (docs/roadmap/README.md).")


if __name__ == "__main__":
    main()
