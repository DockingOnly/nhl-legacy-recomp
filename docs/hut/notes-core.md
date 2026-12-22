# The server in the game: notes and the live check

W3-B and W3-D, core lane, 2026-12-21. Nothing here has run in the game yet: the unit tests, the
golden replay and the RelWithDebInfo build are what was checked. The design is
[inside-design.md](inside-design.md).

## What runs

| Part | File |
|---|---|
| Sockets and thread | `src/hut/server.*` |
| Replies that aren't HUT's | `src/hut/core_{redirector,util,auth,osdk}.cpp`, `unserved.cpp` |
| Start, stop, recipe, roster publishing | `src/nhllegacy_hut.*` |
| LIVE sign-in, port remap, roster and tuner checks | `src/nhllegacy_online.cpp` |

| Setting | Default | What it does |
|---|---|---|
| `nhllegacy.hut` | false | The LIVE sign-in and the server. Off: every hook passes through |
| `nhllegacy.hut_server` | `internal` | Or the IPv4 address of a PC running `server/nhl_server.py`; ports aren't moved then |
| `nhllegacy.net_log` | false | The `[net]` lines, and one line per request to the server |

`online`, `online_server` and `online_keep_xuid` are gone. The profile always keeps its own XUID.

## Differences from the design

- **HTTP** replies once the header is in, closes its own side, then reads the body off for up to 5 s.
  Closing at once with bytes unread makes Windows reset the connection, and the reply can be lost.
- **A handler that throws** gets `ERR_COMPONENT_NOT_FOUND`, like an unserved command, not `ERR_SYSTEM`.
- **`FirstTimeFlag`** reads as "0" until the game saves it, as the Python server does.
- **A title restart** clears what was sent to each notice listener, so the sign-in happens again.
- **The roster** is also published with `hut_server` set to an address. Harmless, and it lets the
  roster reader be tested against the Python server.
- **Tracing** (`NHL_TRACE`, `CountCall`) was deleted, not kept under `net_log`.
- **Free ports** that equal one of the game's own three are passed over.
- **Fairness:** 16 frames of one connection, then the others' turn. A connection that says nothing
  for 60 s is dropped, so it can't hold one of the 64 places.

## Live check

Use a copy of the saves (`--app.user_root=<copy>`), no Python server running, and
`--nhllegacy.hut=true --nhllegacy.net_log=true` unless a step says otherwise.

1. **Start.** The log has, before the title's own lines:
   `hut: server on 127.0.0.1: redirector 42124 -> N, title 5077 -> N, reports 8008 -> N, Blaze N; saves in <copy>\hut`.
   No Windows Firewall prompt (the tester's clean PC matters most).
2. **Port remap.** `[net] connect(...)` lines name the game's port and the moved one, and succeed.
   Look for all of 42124, 5077 and 8008, and Blaze's own port with no move.
3. **HUT opens.** From the main menu, with no "sign in" or "EA servers" message. This needs the other
   lanes' replies merged; before that, expect to stop where their stand-ins do.
4. **Roster and tuner checks.** No update prompt, once with the disc roster and once with the 2026-27
   roster save. Log: `[net] roster check: ... answered 1`, `[net] tuner file slot ... answered 0`,
   and `hut: roster '...' published in N ms`. "Not read" is expected until the catalog lane's reader
   is merged. Leave HUT and open it again: the check runs again.
5. **Enumerators.** `NtClose` now frees the guest page of a title-server enumerator, which used to
   leak. If the game crashes just after a `title servers` line, suspect this first
   (`src/nhllegacy_online.cpp`, `__imp__NtClose`).
6. **Without the app F4 answer.** Set `NHLLEGACY_HUT_NO_F4=1` in the game's environment and do steps
   2-4 again. If all is the same, delete that branch in `XMsgInProcessCall`.
7. **Failed start.** There is no switch for this. Temporarily return an error from
   `StartHutServer`'s `Start` call, or skip it and say so. Expected: a notice "HUT isn't available this
   session", the game's own message when HUT is picked, and no hang.
8. **Other online modes** (`scripts/routes/online-*.txt`). Each should end on a message, not a crash.
   Each unserved command logs `hut: ... isn't served` once. Note any screen after which HUT no longer
   opens: that screen took the error as a lost connection.
9. **Quit with HUT open.** The quit takes its usual 2.5 s or so. Log: `hut: server stopped in N ms`, N
   under about 100. "left behind" is a failure.
10. **Title restart.** Exit the title, then Restart. One `hut: server on` line in the whole log, and HUT
    opens again.
11. **Frame times** in HUT's menus with `frame_log`, at 60 and at 120 fps, HUT on and off.
12. **Kill during a save.** End the process right after a change (a line-up edit). The next start reads
    the last good copy and says so.
13. **HUT off** (the default). Menus as before, no `hut:` lines, no `hut` folder made.

## `scripts/hut-run.ps1`

- Replace `--nhllegacy.online=true --nhllegacy.online_keep_xuid=true` with `--nhllegacy.hut=true`.
- For a Python run add `--nhllegacy.hut_server=127.0.0.1`.
- Add an internal mode that starts no Python and checks no ports.
- Add `--nhllegacy.net_log=true` if the `[net]` lines are wanted: they are off by default now.
- In an internal run HUT's save is in `<Saves>\hut`, not `-HutSaves`.
