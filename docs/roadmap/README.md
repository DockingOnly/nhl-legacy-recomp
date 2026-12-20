# Live roadmap

The roadmap as a page: [NHL Legacy roadmap](https://claude.ai/artifact/HViG4ZSAYKhyfonuhZ47FW)
(artifact slug `859478a7-2289-448d-bf0d-aad16a986b19`). It draws everything from
`roadmap.json`, so it changes when the data changes, and nowhere else.

- `roadmap.json`: the status of every milestone, item, side track, decision and risk. It's the
  only file to edit when work closes.
- `index.html`: the page. It reads `roadmap.json` from its own folder and works out every figure,
  bar and position itself. Nothing in it is specific to this game except its `<title>`.
- `../../scripts/roadmap.py`: checks the file, prints a summary, and makes the common updates.

`ROADMAP.md` still holds the reasoning (why each milestone, how it's tested, what was learned).
`roadmap.json` holds where things stand. When an item closes, update both.

## When work closes

```powershell
python scripts/roadmap.py set m4.padtest done          # today's date and HEAD's commit
python scripts/roadmap.py set m4.heavy doing           # counts half
python scripts/roadmap.py move m4.hdr M7               # carry it, with "from M4" on the new item
python scripts/roadmap.py add M4 m4.hdr10 "HDR10 output" --w 0.5
python scripts/roadmap.py set M4 done                  # close a milestone (warns about open items)
python scripts/roadmap.py set M5 active                # start the next one
python scripts/roadmap.py                              # check the file and print the summary
```

Each change stamps `updated` and `commit`, then checks the whole file before writing it. Then
commit `roadmap.json` and republish it to the artifact. From a Claude session that's
`publish_files` with slug `859478a7-2289-448d-bf0d-aad16a986b19`, the version from
`get_artifact`, and only `{"as": "roadmap.json", "path": "<repo>/docs/roadmap/roadmap.json"}`.
Republish `index.html` only when the page itself changes.

To look at it locally: `python -m http.server` in this folder, then open
`http://localhost:8000`. Opened as a file, the browser won't let it read `roadmap.json`.

## How the figures are worked out

The page and `roadmap.py` use the same rules:

- An item counts its weight `w` (1 unless set) when `done`, half when `doing`, nothing when
  `todo`. `moved` and `dropped` items don't count at all.
- A milestone with `status: done` counts 100%, whatever its items say.
- A group's figure (the headline "% of the way to 1.0") weighs each milestone by the middle of its
  `effort` range. The rink's zones are sized the same way.
- "Left to 1.0" is each milestone's effort range times the part not yet done, added up.
- "Next" is the first `planned` milestone after the last `active` one.
- The forecast scales the plan by the pace so far. Work done is every milestone's effort times
  its progress, in every group (low, middle and high ends of the ranges). Time runs from
  `project.started` to `updated`, both days counted, so the figures change only when the file
  does. The pace is the middle of work done per calendar week, shown as "N× the plan's pace".
- A group's forecast is its weeks left times days/7 over work done. The short end puts the low
  weeks left over the high work done, the long end the other way round. Each group starts when
  the one before it ends, which gives the "done around" dates. Side tracks take time without
  counting as work, so the pace errs slow.
- Nothing is forecast until a milestone has closed.

## The format (`dock-roadmap/1`)

```jsonc
{
  "format": "dock-roadmap/1",
  "project": {
    "name": "…", "aim": "one sentence", "repo": "owner/name",  // repo: links commits and docs
    "plan": "ROADMAP.md", "accent": "#ff575c",                 // the project's Dock UI accent
    "surface": "rink",                                         // "rink" draws hockey markings; anything else, plain ice
    "started": "YYYY-MM-DD"
  },
  "updated": "YYYY-MM-DD", "commit": "abc1234",                // set by roadmap.py
  "groups": [                                                  // the first group is drawn as the rink
    {"id": "v1", "name": "Road to 1.0", "target": "1.0"},      // target: the label at the far net
    {"id": "after", "name": "…", "target": "…", "plan": "docs/…"}  // later groups: strips under it
  ],
  "milestones": [{
    "id": "M4", "group": "v1", "name": "PC features", "goal": "…",
    "effort": [3, 4],                                          // part-time weeks: [low, high] or [n]
    "effort_label": "2–4 days", "effort_note": "…",           // optional
    "status": "done | active | planned | waiting",
    "started": "…", "closed": "…", "outcome": "Go",            // outcome: optional, e.g. a spike's answer
    "waiting_on": "test hardware",                             // with status waiting
    "on_hold": true,                                           // listed, but left out of its group's figures
    "done_when": "the test that closes it",
    "items": [
      {"id": "m4.menu", "text": "…", "status": "done | doing | todo | moved | dropped",
       "date": "…", "ref": "commit or doc", "w": 1.5,
       "from": "M3",                                           // carried in from another milestone
       "to": "M7",                                             // with status moved
       "tag": "stretch", "note": "…"}
    ]
  }],
  "metrics":   [{"label": "…", "value": 11, "of": 11, "date": "…"}],   // or "unit" instead of "of"
  "tracks":    [{"id": "…", "name": "…", "kind": "Spike", "goal": "…", "status": "…",
                 "outcome": "Go", "started": "…", "closed": "…", "doc": "docs/…", "note": "…",
                 "items": []}],                                         // side work, not in the figures
  "decisions": [{"id": "…", "question": "…", "status": "open | decided", "date": "…",
                 "answer": "…", "open": "what's still undecided"}],
  "risks":     [{"risk": "…", "plan": "…"}]
}
```

Every section after `milestones` is optional: the page leaves out what isn't there. Item ids must
be unique across the file; `roadmap.py` checks that, the statuses, dates and `from`/`to` links.

## Starting one for another project

Copy `docs/roadmap/` (both files) and `scripts/roadmap.py`, change the `<title>` in `index.html`,
and write a new `roadmap.json`: the project's name, its Dock UI accent, `surface` (`rink` only for
hockey), its groups and milestones. Run `python scripts/roadmap.py` until it reports no problems,
then create a new artifact from the two files and put its link at the top of the copied README.
