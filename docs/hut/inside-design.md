# The server inside the game: a design (W1-D)

Written 2026-12-20 for M7 ([M7-PLAN.md](../M7-PLAN.md), wave 1). Static work only: the SDK
0.13 source (`E:\Dev\rexglue-sdk-0.13-src`), our hooks, the Python server, and the spike's logs
(`out/hut-spike/server-*.log`, `out/build/win-amd64/RelWithDebInfo/logs/nhllegacy_9xx.log`).
Nothing here was run.

**The user's call:** the server lives in the game, in C++, listening on loopback (127.0.0.1)
in a host thread of `nhllegacy.exe`. This doc designs that.

## The choices in short

| Point | Choice | How sure |
|---|---|---|
| Transport | Winsock listeners on 127.0.0.1, one host thread, `WSAPoll` loop | High: the SDK maps the game's sockets 1:1 to Winsock |
| Ports | 42124, 5077 and 8008 are the game's; Blaze's port is ours. Listen on free ports and move the game's `connect` to them in the hook we have | High for the mechanism; the remap needs one live run |
| Start | Bind and listen in `OnTitleLaunch`, before `title.Launch`, then start the thread | High: the first connect (5077) comes ~0.5 s after the title starts |
| Stop | `NhllegacyApp::OnStop`, after `App::OnStop`; the join is bounded | High |
| Versions | The hooks see the versions **after** the server has answered. Force the two checks to "current" in the hooks instead | High on the timing (logs); medium that nothing else reads them |
| Other modes | Blaze error replies for every component we don't serve, as the baseline; a gate on the menu if those aren't clean | Low: never run with the LIVE layer on |
| Tests | A host-only test exe (`hut-tests`) under ctest, replaying recorded sessions byte for byte | High |
| Estimate | 8-12 working days for the server inside the game (codec included) | Medium |

## 1. The transport

### How the SDK turns the game's socket calls into Winsock

From `src/xam/xam_net.cpp`, `src/xam/socket_object.cpp`, `src/base/socket_win.cpp` and
`src/kernel/object/object.cpp`. Our SDK patches (`patches/rexglue-sdk-0.13/`) don't touch any
of them; the `-blur` copy's files are identical.

| Guest call | What the SDK does |
|---|---|
| `NetDll_WSAStartup` | Real `WSAStartup` (ref-counted). `WSACleanup` does nothing. |
| `NetDll_socket` | A `SocketObject` in the title's object table (handles `F8xxxxxx`), holding a real Winsock socket. Nagle off. `WSAEventSelect` ties it to a manual-reset host event, which makes the host socket non-blocking. |
| `NetDll_ioctlsocket(FIONBIO)` | Only sets the object's `nonblocking` flag. `FIONREAD` is a real ioctl. |
| `NetDll_connect` | Real `connect`. Blocking guest sockets wait for it (`WaitConnected`); non-blocking ones return -1 with `WSAEWOULDBLOCK`. |
| `NetDll_send` / `recv` | Real `send` / `recv`. On would-block, a blocking guest socket waits on its event (`WaitToRetry`); a non-blocking one returns -1. |
| `NetDll_select` | Pins the sockets, then loops: `WSAPoll`-style check (`PollSockets`), else waits on the sockets' events (`WaitHostSockets`) until the guest's timeout. |
| `NetDll_closesocket` | Marks the object closed and sets its event (wakes any waiter), then closes it. |
| `WSARecvFrom` overlapped | A `std::jthread` per pending receive (`StartReceive`). UDP only in our case. |

Every wait a guest thread does inside these calls goes through `WaitGuest(...)` with an
alertable host wait. On a user APC it calls `KernelThread::CheckStop()`, so a guest thread
waiting in `recv` or `select` is stopped like any other when the title stops.

### What the game does with them (spike logs)

`nhllegacy_959.log` and others, lines with `[net]`:

- Every socket is made non-blocking right after `socket`: `ioctlsocket(…, 8004667E)` is
  `FIONBIO`.
- `connect` returns -1 (would block), then the game polls `select` and reads with `recv`; a
  `recv` with nothing there returns -1. The game never blocks in `recv` or `connect`.
- All of it runs on one guest thread, the same one that polls the sign-in state thousands of
  times a second. That looks like the game's main loop (a guess from the thread id and the poll
  counts). DirtySDK polls; it doesn't wait.

### Hazards for a loopback listener, and the answers

| Hazard | Finding | Design answer |
|---|---|---|
| A guest thread blocking in `recv` starves the server | It can't: the game's sockets are non-blocking. Even a blocking one waits on its own host event only, with no SDK lock held. | None needed. |
| `select` emulation spins or stalls | `select` pins the guest's sockets and waits on their events with the guest's timeout. It never looks at sockets it wasn't given. | None needed. |
| The server waits on the game while the game waits on the server | Only if the server thread waits for something from a guest thread (a version, the UI, input). | **Rule: the server thread never waits on the game, the UI or the SDK.** It reads what hooks published, or goes without. |
| Two `WSAStartup`/`WSACleanup` pairs | Winsock counts them; the SDK never cleans up. | The server calls its own pair. Safe. |
| The title stops while connected | `Unload` closes the guest's sockets; the server sees end-of-stream. | Drop the session. Nothing else. |
| The title restarts ("Restart" after a title exit) | `OnTitleLaunch` runs again (`TitleApp::RestartTitle`). | `Start` is idempotent; the server keeps running. |
| Slow replies | The game shows its "connecting" box until they come. DirtySDK has its own timeouts. | Replies are microseconds; the only slow part is the save write (see 4). |
| Windows Firewall prompt | It comes for listeners on public interfaces. The Python server binds `0.0.0.0`. | Bind `127.0.0.1` only, and drop any peer that isn't loopback. Believed to skip the prompt: check on the tester's clean PC. |

### The other way, set aside

Answering below the socket layer (hooking `socket`, `connect`, `send`, `recv`, `select`,
`ioctlsocket`, `closesocket` and the error calls, with handles of our own) is set aside by the
user's call. It would also mean copying Winsock's non-blocking semantics exactly, in about ten
hooks, for no gain over a loopback socket.

## 2. The ports, and when to listen

### Which ports the game uses

Counted from every spike log (`[net] connect(...)`) and every server log (`connected`):

| Port | What | Where the port comes from | Connects seen | Needed |
|---|---|---|---|---|
| 5077 | `digaprod`, HTTP `GET /?MessageId=100&...`, answered with an empty 200 | The game (title server `digaprod`; the `Host` header names port 5077) | 32 | Yes |
| 42124 | Redirector `getServerInstance`, plain TCP Blaze framing | The game (title server `gos-core`); the same port as NBA Jam's | 24 | Yes |
| 10041 | Blaze | **Us**: the redirector's reply names it | 29 | Yes, on any port |
| 8008 | The bug reporter's `POST /bugsentry/session/`, an empty 200 | The game (a URL with host `reports.tools.gos.ea.com:8008`, resolved to us) | 22 | Yes (harmless either way, but keep it quiet) |
| 42125, 42127, 42128 | NBA Jam's guesses | 42127 is only what our `XOnlineGetServiceInfo` answer names | **0** | No |

### Fixed ports or free ones

The game's three fixed ports could be taken on a player's PC (8008 is a common one), or by the
Python server left running.

**Recommended: listen on free ports (bind port 0) and move the game's connects there.**

- `NetDll_connect` is already hooked. When the server is ours and the address is 127.0.0.1, the
  hook swaps the port in the guest's `sockaddr` (42124, 5077 or 8008 to ours), calls the SDK's,
  and puts the guest's bytes back. The struct is on the calling guest thread's stack, so
  nothing races it.
- The redirector names the real Blaze port, so 10041 needs no remap.
- The startup log names the map (`hut: redirector 42124 -> 127.0.0.1:53817`, …) for anyone
  debugging with a packet capture.
- With the Python server (developer mode, see 7) there's no remap and the fixed ports are used.

Risk: the game might compare the peer's port after connecting. Nothing in the traces calls
`getpeername`. Low; one live run shows it.

### When the game connects

Four spike runs (`nhllegacy_945/946/958/959.log`), times from the title's first thread:

| Connect | When |
|---|---|
| 5077 (`digaprod`) | 0.46-0.63 s after the title starts |
| 42124 (redirector) | as the main menu loads (100 s in those routes, because of their waits) |
| 10041 (Blaze) | 30 ms after the redirector |
| 8008 | after the Blaze login |

### Where it starts

- **In `NhllegacyApp::OnTitleLaunch`** (`src/main.cpp`), next to `StartBootArtBuild`, before
  `title.Launch`. It runs on the UI thread, after the disc and image are loaded and before any
  guest code runs.
- `hut::StartServer()` creates, binds and listens on all four sockets **on the calling thread**,
  then starts the server thread. So the ports answer before the first guest instruction. A
  connect that comes before the thread's first loop waits in the listen backlog.
- Nothing about the server needs the title, so `OnInit` would work too. `OnTitleLaunch` keeps it
  with the other per-title starts, and the settings are final by then.
- If a bind fails, it logs, starts nothing, and turns off the connect remap. The game then gets
  "connection refused" and shows its own message that it can't reach EA's servers (expected from
  the offline behaviour; check live once).

## 3. The code layout

### Rules for the files

- `src/hut/` is plain C++23. No `rex` headers, so it builds into the test exe with no SDK.
  Logging goes through a callback; time through a `Clock`.
- Only `src/hut/server.cpp` uses Winsock.
- One glue file, `src/nhllegacy_hut.cpp`, holds what touches the SDK: the settings, the log
  adapter, `StartServer` / `StopServer` for `main.cpp`, and the port map that
  `nhllegacy_online.cpp`'s connect hook asks for.

### Files

| File | What | Task |
|---|---|---|
| `src/hut/tdf.{h,cpp}` | The TDF codec: values, encode, decode (bounded, as `tdf.py`), dump | W2-C |
| `src/hut/blaze.{h,cpp}` | Framing (the 12-byte header), message types, component ids, framework errors | W2-C |
| `src/hut/dispatch.{h,cpp}` | The table by component and command, names for the log, the policy for what isn't served | W3-B |
| `src/hut/session.h` | One connection's state (the Python `Connection`): XUID, gamertag, user id, queued notifications | W3-B |
| `src/hut/server.{h,cpp}` | Listeners, the poll loop, Blaze and HTTP connections, start and stop | W3-B |
| `src/hut/core_redirector.cpp` | Redirector `getServerInstance` | W3-B |
| `src/hut/core_util.cpp` | Util: `preAuth`, `ping`, `fetchClientConfig`, `postAuth`, user settings | W3-B |
| `src/hut/core_auth.cpp` | Authentication `xboxLogin` and the UserSessions notifications (UserAuthenticated, UserAdded, UserUpdated, extended data) | W3-B |
| `src/hut/core_osdk.cpp` | OSDK settings and groups, dynamic messaging, the config sections | W3-B |
| `src/hut/unserved.cpp` | The error replies for components we don't serve (point 6) | W3-B, tuned in wave 5 |
| `src/hut/hut_session.cpp` | CardHouse `login`, `logout`, gamer info, `getConfig`, `getHutUserInfo`, `userReliabilityInfo`, `deckInfo` | W3-B (slice) |
| `src/hut/hut_squads.cpp` | `SquadSave`, `SquadList`, `SquadLoad`, `SquadLoadActive`, and later rename and delete | W3-B (slice) |
| `src/hut/hut_cards.cpp` | `stickerBookSearch`, then `applyCard`, `consumeCard`, `moveCard`, … | W3-B, W4-E |
| `src/hut/hut_packs.cpp` | The store, `createPack`, `discardCard` | W4-A (`createPack` in the slice) |
| `src/hut/hut_rewards.cpp` | `playGame`, `matchRegister*`, `playedGameReward`, `getGameRewards`, `staffBonus`, … | W3-B (slice), W4-B |
| `src/hut/hut_tournaments.cpp` | `tournament*`, `trnmnt*` | W4-C |
| `src/hut/hut_auction.cpp` | `is*` | W4-D |
| `src/hut/catalog.{h,cpp}` | The card catalog | W3-A |
| `src/hut/save.{h,cpp}` | The HUT save | W3-C |
| `src/hut/game_info.{h,cpp}` | What guest hooks publish for the server (point 5) | W3-D |
| `src/nhllegacy_hut.cpp` | The glue (above) | W3-B |
| `tests/hut/*.cpp`, `tests/hut/golden/` | The test exe and its sessions | W2-C, W3-B |

### Interfaces, in short

Names are proposals.

- **`tdf.h`**
  - `enum class Type` with the wire types of `tdf.py` (int, string, blob, struct, list, map,
    union, int list, object type, object id, float).
  - `Tag`: four characters packed as on the wire, made at compile time from `"UID"`.
  - `Value`: a variant of integer, string, blob, struct (`Fields`), list (element type plus
    values), map (key and value types plus pairs), union (member plus one field), object type,
    object id, float.
  - `Field { Tag; Type; Value }`, `using Fields = std::vector<Field>`.
  - `Expected<Fields> Decode(span<const u8>)`, `void Encode(const Fields&, vector<u8>&)`,
    `std::string Dump(const Fields&)`.
  - Builders as in Python: `I`, `S`, `B`, `Struct`, `List`, `Map`, `Union`. Readers: `Find`,
    `Int(fields, tag, default)`, `Str(...)`.
  - **The encoder writes struct members in tag order.** The game's decoder walks its member
    table in that order (hut.py's `ordered()`), and every Python reply reviewed here is already
    sorted, so the golden test still matches. An unsorted Python reply would show as a golden
    failure, and that's a Python bug.
- **`blaze.h`**
  - `Header { length, component, command, error, type, id }`, all 16-bit.
  - `FrameReader`: `Feed(bytes)`, `Next() -> optional<Frame>`, with a size cap and an error
    state.
  - `EncodeFrame(header, body)`.
  - Constants: `kReply 0x1000`, `kNotify 0x2000`, `kErrorReply 0x3000`; the component ids from
    nhl_server.py; the framework errors the game names (`ERR_SYSTEM`, `ERR_COMPONENT_NOT_FOUND`,
    `ERR_COMMAND_NOT_FOUND`, `ERR_TIMEOUT`, `ERR_DISCONNECTED`, `ERR_CANCELED`; their numbers
    still to be read from the game).
- **`dispatch.h`**
  - `struct Reply { Fields fields; u32 error = 0; }`; a non-zero error makes an error reply.
  - `using Handler = std::function<Reply(Session&, const Fields& request)>`.
  - `Dispatcher::Add(component, command, name, Handler)`; `Dispatcher::Handle(Session&, Frame)
    -> frames to send`: the reply, then the session's queued notifications (Python's order).
  - Each reply file has one entry point, e.g. `void RegisterSquads(Dispatcher&, HutContext&)`.
  - A handler that throws gets `ERR_SYSTEM` and a log line, never a dead thread.
- **`HutContext`**: the save store, the catalog, the recipe, the `Clock`, the `GameInfo`, the
  advertised Blaze address. One per server; used only on the server thread.
- **`server.h`**
  - `ServerOptions { host 127.0.0.1; ports (0 = free); clock; log callback; HutContext }`.
  - `Server::Start(options) -> Expected<PortMap>`: binds synchronously.
  - `Server::Stop()`: idempotent, bounded.
  - `PortMap::For(u16 game_port) -> u16`: for the connect hook. Read-only after `Start`.

## 4. Threading and shutdown

### The threads

- **One server thread.** It owns every socket, every session, the dispatcher and the save. The
  Python server is one asyncio thread too, so the order of requests across connections is the
  same as the reference.
- **The loop:** non-blocking sockets and `WSAPoll` with a 50 ms timeout, then a look at an
  atomic stop flag. Idle cost is nil. `poll()` is the same call on Linux, for M14 later.
- **Output** is buffered per connection and written as the socket takes it; the server never
  blocks on a send. A connection whose unsent data passes a cap (8 MB) is dropped.
- **Input** goes through `FrameReader` with a cap per frame; a bad frame drops that connection
  only.
- The thread is named (`SetThreadDescription`, "nhllegacy hut server") for crash dumps.

### What the server thread never does

- **No SDK calls** that could run on or wait for the UI thread: no `IInputSystem::GetState`
  (the exit deadlock), no prompts, no UI. Dock UI's `ShowNotice` is documented as safe from any
  thread, but the server doesn't need it: the glue shows a start failure from the UI thread.
- **No guest memory and no guest calls.** Guest memory is freed by `App::OnStop` and changes
  under the game. Whatever the server needs from the game, a hook copies out on a guest thread
  first (point 5).
- **No waiting on the game.** If a value isn't published yet, the reply goes without it.
- Logging (`REXLOG_*`) is fine from host threads; the audio log thread does it.

### Stopping

- `StopServer()` goes in `NhllegacyApp::OnStop`, **after** `App::OnStop()`. By then the guest
  threads are stopped, so no new connects come.
- It sets the stop flag, joins the thread (at most one poll period, plus a save write in
  progress, which takes milliseconds), closes the sockets and calls `WSACleanup`.
- Nothing waits without a bound, so `RequestShutdown(0)` and its ~2.5 s title stop stay as they
  are.
- A process that dies some other way leaves only the save's temp file, which the next start
  ignores (see below).

### The save, off the game's thread

- Every save write happens on the server thread, which is never the game's thread. Saving
  inside the request, before the reply goes, means what the game shows is already on disk.
- How (W3-C owns it): write `<file>.tmp`, flush, keep the old file as `<file>.bak`, then rename
  over the file (`MoveFileExW` with replace and write-through). A version number inside.
- The path is worked out on the UI thread at `Start` (the user folder and saves root), and the
  XUID comes from `xboxLogin` on the wire. The server needs no SDK call for either.
- If writes ever get slow (a big collection), a saver thread with a "dirty" flag can take them.
  Not needed for the slice.

## 5. What the server needs from the game

### The finding: the hooks see the versions too late

The plan expected the roster and tuner hooks to hand their values to the OSDK replies. The logs
say they can't, in the same session:

| Run | Server sends | Hook runs |
|---|---|---|
| 958 | `OSDK_CUSTOM_DATA` at 21:55:39.99, 40.90, 41.49, 42.15 | tuner CRCs at 21:55:42.16 |
| 958 | `OSDK_ROSTER` at 21:56:04.530 | roster check 21:56:04.544, local version 21:56:04.559 |
| 959 | `OSDK_ROSTER` at 22:02:37.795 | roster check 22:02:37.809, local version 22:02:37.826 |

- `sub_82A08100` builds the local roster version only inside the check, after the server's
  `OSDK_ROSTER` reply has come back. The tuner CRCs are read the same way, in `sub_831443E8`,
  after `OSDK_CUSTOM_DATA`.
- So the first session can never use them. A later session could reuse the last run's values,
  but a roster changed in between (an M5 roster save loaded) would prompt once.
- How sure: high on the order (two runs, both servers' logs and the game's agree to the
  millisecond).

### Recommended: force the two checks, on the guest thread

- **Roster:** hook `sub_831E74F8` (already hooked for logging). With HUT on, call the original,
  then return 1 ("current").
- **Tuner files:** hook `sub_831443E8` (already hooked). With HUT on, call the original, then
  return 0 ("no update needed").
- No value crosses threads, and edited or downloaded rosters never prompt.
- The server still sends `OSDK_ROSTER` and `OSDK_CUSTOM_DATA`: the last values a hook saw (from
  `GameInfo`), else the disc's.
- Risk: something else reads the version (HUT itself, or the roster download screen in Roster
  Management). Medium confidence that nothing does; W1-B and the live check say.
- Fallback if forcing breaks something: call `sub_82A08100` ourselves on a guest thread before
  the Blaze login (for example from the `NetDll_connect` hook on the Blaze port) and publish the
  string. That needs the roster database pointer the check passes in (r3), which W1-C may find.

This changes W3-D: it becomes "force the checks and publish the values", about half a day.

### How values cross to the server thread

- `GameInfo`: a small struct behind a mutex (or an atomic `shared_ptr` to an immutable copy).
  Hooks on guest threads write; the server reads a copy when it builds a reply. Neither side
  waits for the other.
- It holds: the last local roster version, the tuner CRCs by slot, and later anything the
  catalog needs to know from the game (W1-C).
- **The catalog**, if W1-C picks reading the roster from guest memory: a hook copies what's
  needed into host memory on a guest thread at a known point (after the roster loads), and
  hands the copy over through `GameInfo`. The server thread never reads guest memory.
- The XUID and gamertag come in `xboxLogin`; no hook needed.

## 6. The other online modes

### What's known

- **With the LIVE layer off** (as shipped today), every online item shows the game's own
  "must be signed in" message, and OK goes back to the main menu: GM Connected (3 items),
  Online Versus, EASHL, Online Team Play, Online Shootout, View Player Hub, Leaderboards,
  Lobby. 11 launches, no hang, no crash (LOG.md, 2026-12-10, `captures/online-20261210.md`).
- **With it on**, none of them has been run. The Blaze login happens as the main menu loads,
  so when a player picks EASHL the game is signed in to LIVE and to Blaze, and its requests
  reach us. Components it will likely want (a guess from the component list): game manager
  (0x4), clubs (0xB) and NHL clubs (0x88D), stats (0x7), sports seasons and cups (0x815,
  0x816), rooms (0x15), arena (0x8CC).
- **Empty replies crash.** The spike's crashes were all the game calling through something an
  empty reply left out. Today the Python server answers every unknown command empty.
- **Leaving a component out of preAuth's list doesn't work.** With CardHouse missing, HUT hung
  on its loading message, and pressing A crashed it.

### Options

| Option | How | For | Against | Verdict |
|---|---|---|---|---|
| A. Blaze errors | Every command of a component we don't serve gets an error reply (`ERR_COMPONENT_NOT_FOUND` or `ERR_SYSTEM`). Matchmaking (`startMatchmaking`) the same. | One rule in `unserved.cpp`. BlazeSDK hands errors to the caller, which usually shows a service message. | Some screens may treat an error as "lost connection" and sign out of Blaze, which would also end HUT until restart. Unknown per screen. | **Baseline.** Better than empty replies in every case. |
| B. Gate at the menu | Find the function behind the "must be signed in" message and its callers for each online item. For every item but HUT, make it see "not signed in". | The game's own message, proven clean offline. | Needs reading the front end: about a day. The check reads several things (LIVE state, Blaze state), so the hook point matters. | **If A isn't clean.** The best result. |
| C. Out of preAuth's list | Leave those components out. | Nothing to write. | Seen to hang and crash for HUT. | No. |
| D. LIVE only around HUT | Turn the layer on when HUT is picked, off when it's left. | Other modes stay as shipped. | The Blaze login runs as the menu loads and the HUT gate checks it at once, on the press. Turning LIVE on at the press is too late; turning it off may bring the game's "signed out" handling. Would need the game to log in on demand. | No, unless B's reading finds an easy on-demand login. A guess. |
| E. Privileges | `XamUserCheckPrivilege` says no to multiplayer for everything but HUT. | Cheap to try: one hook exists. | Not known which privileges HUT itself asks for, or whether the others ask at all. | **Try first**, as a live experiment: log the privilege ids each menu asks for. |

**Recommended:** A in W3-B (from the first C++ build, so no unknown command is answered empty),
E as a cheap live probe, and B if the wave 5 routes show A's messages aren't clean. D is set
aside.

Also on the list for wave 5, beyond the M2 routes: Offer Code Entry and EA Sports Media Hub
(CUSTOMIZE), and Roster Management's download. They may go online too (a guess).

## 7. Settings

### Today

`--nhllegacy.online` (the LIVE layer), `--nhllegacy.online_server` (where lookups go,
127.0.0.1), `--nhllegacy.online_keep_xuid` (the profile's own XUID), `--nhllegacy.net_log`.

### Proposed

| Setting | Default | What |
|---|---|---|
| `nhllegacy.hut` | the user's call in wave 5 | The player's switch. On: the LIVE layer, the profile's own XUID, and the server inside the game. |
| `nhllegacy.hut_server` | `internal` | Developer: `internal`, or an IPv4 address for the Python server (no listeners, no port remap, fixed ports). Replaces `online_server`. |
| `nhllegacy.net_log` | off | Kept: every lookup, connect, request summary, and the call counts. |
| `online`, `online_keep_xuid` | | Go. `online` becomes what `hut` turns on. The online-style XUID spins forever after Start, so keeping the profile's XUID is no longer a choice. |

- **The launcher** gets a HUT row on its settings page in wave 5 (as planned), writing
  `nhllegacy.hut`. Maybe a "reset HUT" button, which moves the save to `.bak`.
- **What the player sees with HUT on:**
  - the game's "connecting to EA's servers" box for a moment as the main menu loads;
  - the main menu ticker's message, ours (today "Playing on a local server.");
  - HUT's menus, with their progress saved on this PC;
  - the other online items ending on a message (point 6).
- **If the server can't start** (a bind fails): one toast, from the UI thread, saying HUT isn't
  available this session; the game shows its own message when HUT is picked.

### The spike's hooks in `src/nhllegacy_online.cpp`

| Hook | Fate | Why |
|---|---|---|
| `XamUserGetSigninState`, `GetSigninInfo`, `CheckPrivilege` | Stay | The LIVE sign-in. `CheckPrivilege` may also serve option E. |
| `XamUserGetXUID` | Goes (or passes through) | Only did something for the online-style XUID. |
| XNet: link status, title address, server-to-address, `XNetConnect`, connect status, keys, logon title id and machine id, `XNetDnsLookup`, `XNetQosServiceLookup` | Stay | What a signed-in console reports; DirtySDK needs them. |
| `XMsgInProcessCall` (app FC, `XOnlineGetServiceInfo`) | Stays | DirtySDK fails without it. |
| Title server enumerator (`XamCreateEnumeratorHandle`, `XamGetPrivateEnumStructureFromHandle`, `XamEnumerate`, `NtClose`) | Stays | How the game finds the redirector and `digaprod`. |
| `XNotifyGetNext` LIVE notices | Stays | Part of the sign-in. Its log line goes under `net_log`. |
| `NetDll_connect` | Stays, grows | The port remap. Its log line under `net_log`. |
| `sub_831E74F8`, `sub_831443E8` | Stay, change | Force the checks and publish the values (point 5). |
| `sub_82A08100` | Stays | Publishes the local roster version to `GameInfo`. |
| `sub_82F23D80` | Goes | Logging only. |
| `sub_82E621E0` (the allocation helper) | Goes | Logging only. |
| `XMsgInProcessCall` app F4 E_NOTIMPL answer | Goes after one live run without it | "Changed nothing" in the spike, but every later run had it. Removing it changes what the game reads. |
| `NHL_TRACE` (30 imports) and `CountCall` | Go, or only with `net_log` | Cost on the hot path: `XNotifyGetNext` runs ~50,000 times a second, and each call takes a mutex and a map update while online. |

## 8. Tests

### The golden test

- **Recording** (`server/nhl_server.py`, owned by W2-C):
  - `--record DIR`: for each Blaze packet in and out, one line in `DIR/session.jsonl`: a global
    sequence number, the connection number, the local port, the direction, and the packet's
    bytes in hex (header and body, as framed). HTTP requests and replies as whole messages.
  - `--clock SECONDS`: every `time.time()` in nhl_server.py and hut.py goes through one `now()`
    that returns this fixed value. Without it, `ping`'s `STIM`, `login`'s `TNOW` and the login
    times differ on every run.
  - `--replay FILE --write FILE`: feeds a recorded session's requests to the handlers with no
    game and no sockets, from an empty store, and writes the replies. So golden replies can be
    made again after a Python change, and from scrubbed requests.
  - Two fixes for determinism: the preAuth component list must not grow from requests seen
    (`extra_components`) during a recording, and the advertised Blaze port is a fixed `10041`
    in recordings.
- **Scrubbing:** a recorded session holds the tester's XUID and gamertag. A small script
  replaces them with fixed values in the requests, then `--replay` makes the replies. Only
  scrubbed sessions go in `tests/hut/golden/`.
- **What's committed:** sessions with no EA content: login, OSDK, squads of made-up card ids.
  Sessions with catalog cards (real player ids and ratings) stay in `out\hut-golden\`, and the
  test runs them when they're there and skips them when not.
- **The C++ side:** the test feeds each request to the `Dispatcher` in sequence order (one
  shared `HutContext`, an empty save in a temp folder, a fixed `Clock`, Blaze port 10041) and
  compares every frame out with the recording, byte for byte. On a mismatch it prints both as
  `Dump` trees.

### The checker

- W2-D's `tools/hut_check.py` checks replies against `out/hut-spike/blaze-tdf.json`.
- The test exe writes every reply it made to `out/hut-tests/replies.jsonl` (the same format as
  `--record`). A second ctest entry runs the checker on it when Python is found.
- `blaze-tdf.json` is EA's layout data and stays in `out\`, so that test skips when it's
  missing.

### How they run

- `CMakeLists.txt` has no tests today. Add `enable_testing()` and a host-only exe, the way
  `nhllegacy-import` and `movie-interp-test` are built:
  `add_executable(hut-tests tests/hut/*.cpp src/hut/*.cpp)` with `ws2_32` and no SDK.
- No framework: a few assert macros in `tests/hut/check.h`. (The SDK's Catch2 is in its source
  tree, not in the installed package the build uses.)
- `add_test(hut-unit …)`, `add_test(hut-golden … tests/hut/golden)`, and
  `add_test(hut-check …)` when Python is there. Run with `ctest -C RelWithDebInfo -R hut`.
- **Unit tests** (W2-C): TDF round trips of every type, the decoder's limits (depth, early end,
  64-bit integers), framing across split reads. **Server tests** (W3-B): start on free ports,
  a client connects, sends a `preAuth` frame, gets the reply; `Stop` returns within 200 ms with a
  client connected.

## 9. Estimate

Working days, for one agent at a time. M5 and M6 went faster than their plans.

| Part | Days | Task |
|---|---|---|
| TDF codec and framing, with unit tests | 2 | W2-C |
| Recording, `--clock` and `--replay` in nhl_server.py, the scrub script | 1 | W2-C |
| Transport: listeners, poll loop, HTTP, start and stop, port remap in the connect hook | 1.5 | W3-B |
| Glue and settings (`nhllegacy_hut.cpp`, `hut`, `hut_server`), hook cleanup | 1 | W3-B |
| Non-HUT replies: redirector, Util, login and notifications, OSDK, unserved errors | 1.5 | W3-B |
| The slice's HUT replies: session, squads, deck, card search, packs, the match and rewards | 2-3 | W3-B (depends on what the slice adds) |
| Golden harness and the server tests | 1 | W3-B |
| Live integration in the lane: slice replayed with no Python, exit, restart, 60 and 120 fps | 1-2 | W3-B |
| **Total** | **11-13** | |

Without the slice's unknowns and with the codec already done in wave 2, W3-B alone is 8-10
days. The save (W3-C, ~1 day) and the forced checks (W3-D, ~0.5 day) are on top.

## Open questions

1. **Replies over 64 KB.** The header's length is 16 bits. Public Blaze 3 servers use a flag
   in the type field for a longer length (an extra 16 bits); whether 3.19 does, and how big a
   frame the game takes, is unknown. A collection of a few hundred cards in `deckInfo` could pass
   64 KB (37 members a card). Read the game's frame decoder (W2-C or W1-B), or page the replies.
2. **The framework errors' numbers** and which ones each online screen shows cleanly (point 6).
3. **Does anything but the roster check read `ROSTER_VER`** or the tuner CRCs (point 5)?
4. **Util user settings** (`userSettingsSave`, e.g. a first-time flag) are kept in memory only
   by Python. Should they go in the HUT save? A guess: yes, or the first-time screens may come
   back every run.
5. **Import the Python save.** W2-A's hand-made deck lives in `out/hut/hut.json`. W3-C could
   read it once, so the slice's deck carries over to the C++ server.
6. **The firewall prompt** on a loopback-only listener, on a clean PC.
7. **Whether the app F4 answer can go** without changing anything.

## What must be checked live

1. The port remap: the game reaches the redirector, `digaprod` and the bug reporter on free
   ports.
2. With the server failing to start (ports refused): the game's message when HUT is picked, and
   no hang.
3. The forced roster and tuner checks: no prompt, with the disc roster and with the 2026-27
   roster save, and HUT opens.
4. One run without the app F4 answer.
5. The other online modes with the LIVE layer on: each `scripts/routes/online-*.txt` route, the
   requests each sends, then each with option A's errors. The privilege probe (option E).
6. Exit with HUT open: the quit takes the usual ~2.5 s; then a title exit and "Restart"
   (`OnTitleLaunch` a second time, the server already running).
7. Frame times in HUT's menus at 60 and 120 fps (`frame_log`), with the server on its thread.
8. A kill during a save: the next start reads the last good copy.
9. No Windows Firewall prompt on the tester's clean PC.
