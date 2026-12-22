# The server in the game: notes and the live check

W3-B and W3-D, core lane, 2026-12-21; in the game since 2026-12-22 (below). The design is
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

2026-12-22, built-in server, no Python. Run labels are the `captures\` folders.

Seen:

- **Start and ports** (`hut-in-c4`): the `server on 127.0.0.1` line; 42124, 5077 and 8008 moved, Blaze's
  own port not. No firewall prompt on the dev PC (`hut-in-c1`, LOG.md).
- **HUT opens** from the main menu with no "sign in" message (`hut-in-c4`, `kit-m7-new`).
- **Roster and tuner checks:** no update prompt with the 2026-27 ROSTER save (`hut-in-c4`, `kit-m7-2627`) or the
  disc's roster (`kit-m7-new`), and they run again on the next visit (`hut-in-c4`, "the game says 1").
- **Other online items:** [notes-gate.md](notes-gate.md). HUT ONLINE SEASONS, on an unserved command,
  says "Error Loading Seasons Data" and HUT goes on (`hut-l2-team`).
- **Quit** after leaving HUT: `server stopped in` 8 to 43 ms (`hut-in-c4`, `c5`, `c6`, `kit-m7-new`).
- **120 fps:** matches held it (`hut-in-c5`, `kit-m7-2627`); so did HUT's menus (`kit-m7-2627`).
- **Quit inside HUT:** closing the window exits in 0.4 s, `server stopped in 18 ms` (`hut-f-quit`).
- **No server** (another program held `in-use.lock`): "The EA servers are not available at this time" when HUT
  is picked, then the menu takes input (`hut-f-nostart`).
- **Killed 3.6 s after a pack was bought:** the save holds the whole purchase, and the six cards wait at the
  next visit (`hut-f-kill2`, `hut-f-kill-relaunch`).
- **HUT off:** no `hut:` or `gate:` lines, and HUT says "must be signed in" (`hut-f-off`).

Not seen:

1. No firewall prompt on the tester's clean PC.
2. Without the app F4 answer: set `NHLLEGACY_HUT_NO_F4=1`; if all is the same, delete that branch in
   `XMsgInProcessCall`.
3. The notices of a server that didn't start: autoplay hides toasts (`--nhllegacy.test_toasts=true` and a
   `winshot` step show them).
4. Title restart: one `hut: server on` line in the whole log, and HUT opens again.
5. Frame times in HUT's menus with HUT off, to compare.
6. A kill in the middle of a write: the next start reads the last good copy (the unit tests do).
