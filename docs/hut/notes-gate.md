# Notes: keeping the other online items off EA's servers

With HUT on the player is signed in, so the menus' other online items no longer stop at "You must be signed in to Xbox Live and the EA servers..." (`OSDK_SIGNIN_REQUIRED`). `src/nhllegacy_online_gate.cpp` gives them that popup back. This is option B of inside-design.md section 6. From the recompiled code and the menus' scripts; its first run (`hut-in-c3`, 2026-12-22) refused HUT's own login and crashed; both causes are fixed in the code, and **the fixes haven't run yet**. Marks: H read in the code, M a reading of it, L a guess.

## A live run must check

Run with `--nhllegacy.net_log=true` and read the `[net] gate:` lines. Most important first. 1-3 passed in `hut-in-c4` (2026-12-22), and My Leagues is refused the same way; 4-9 haven't been run here.

1. PLAY > HUT opens, and so does FEATURED > HUT: `HUT's login goes on (last main menu item TXT_HUT)`. If it says `login refused` instead, the trace hook doesn't see the pick, and HUT is locked out.
2. One gated item (Online Versus Play): the popup shows, OK returns to the menu, the menu takes input. The line is `login refused`.
3. HUT opens again right after that, with no new sign-in at the server.
4. HUT when it asks to reset the rosters first: it asks for a second login (trace `enterCardsModeRosterReset()`).
5. Every other route in the table. EASHL and Download Rosters ask the online pass check first, which could show something else.
6. Offer Code Entry: two lines, `told that nobody is signed in`, then `login refused`.
7. My Highlights and the rest of the Media Hub open as before, with no gate line.
8. Redeem Coins opens. Its redeem choice enters HUT, with a `HUT's login goes on` line.
9. HUT off: no gate line, and the popups as before.

## The check

Every item below ends in the script function `gLoginMenuAction` > `Login.executeAfterLogin` > `Login.checkLogin`, which always calls the native `OSDK_LoginAdaptor.StartLogin`, signed in or not. **HUT's own entry does too.** (H)

| What | Where | |
|---|---|---|
| StartLogin's thunk; the adaptor's vtable `821913B0` +0x1C | `832697C8`; `83273F90` | H |
| The only caller in the scripts is checkLogin; in native code, the thunk | | H |
| The main menu's own logins use other slots: boot +0x2C, silent +0x24 | `83274108`, `83274048` | H |
| StartLogin is given the controller, not the item | `83273F90` | H |
| With no LIVE sign-in the login fails with `OSDK_SIGNIN_REQUIRED` | `82E82B80` | H |
| The failure's callback sends `EVENT_LOGIN_FAILURE` with "reason, 0 or 1, message" | `832C10B8` | H |
| Raising an event: copies both texts to one pending place, sent later | `832972F0`, `83276298` | H |
| Its first argument is the object the login adaptor holds at +4 (vtable +0x14, `82E68648`), not the adaptor. With the adaptor it crashed on a null read in `83276298` (`hut-in-c3`) | `832C10B8` | H |

## Which item was picked

The script traces its steps, and the retail game still makes every text: opcode 0x26's handler `82486E28` calls the print callback in `83D95460` with "AptTrace: %s" and the text. `825AE8C8` sets that to `825AEF38`, but `829862B0` replaces it with an empty function (`833FBEA0`) at startup, so in the retail game nothing reads the text. The hook on `82486E28` puts `825AEF38` back. (H; that this is why `hut-in-c3` saw no pick: M)

| Trace | Means |
|---|---|
| `main menu callback: screenName=<item>, menuAction=...` | an item of the main menu or its submenus was picked |
| `mainMenuItems::enterCardsModeRosterReset()` | HUT, after a roster reset |
| `[PuckRedemptionScreen] enterHUT()` | HUT, from Redeem Coins |
| `...::_EnterHutLink screenId = ...` | HUT, from a news link (our server sends none) |

From HUT's trace to StartLogin the script runs straight through: HUT passes "no background", so no screen loads in between (H). So the trace marks the next login as HUT's, StartLogin uses the mark up, and the next main menu pick clears one left over.

## The hooks (only with HUT on; else the original runs at once)

- `82486E28`: sets the print callback to `825AEF38`, then runs the original.
- `825AEF38`: reads the trace and returns, like the empty function.
- `83273F90`: HUT's login runs the original. Any other gets `EVENT_LOGIN_FAILURE` with `CANCELLED|0|OSDK_SIGNIN_REQUIRED`, as from the game. The connection component is never called, so the sign-in and Blaze stay (H). The reason is CANCELLED because PLATFORM and CONNECT also call the native `NotifyLoginFailed` (`832F4B80`), whose effect wasn't read; the popup is the same (H).
- `83269A98` (`IsAnyPassivelyLoggedIntoEA`): says no once after Offer Code Entry was picked.

The script's side of a failure (popup, OK, back to the menu) has no native call that signs out or disconnects, as far as was read. (M)

## The items

| Item | Script id | With HUT on | |
|---|---|---|---|
| Online Versus Play, Shootout, Team Play | `OnlineVersusPlay`, `OnlineShootout`, `OnlineTeamPlay` | gated | H |
| My Leagues, Search Leagues, Create New League | `TXT_MUD_MY_DYNASTIES`, `TXT_MUD_DYNASTY_SEARCH`, `TXT_MUD_CREATION` | gated | H |
| EA Sports Hockey League | `EA_SPORTS_HOCKEY_LEAGUE` | gated, after the lead profile, pro and online pass checks | H |
| Player Hub, Leaderboards, Lobby | `OSDK_AP_VIEW_HUB`, `Leaderboards`, `OSDK_LOBBY` | gated | H |
| Download Rosters | `DownloadRosters` | gated, after the online pass check. The menu's other items don't log in | H |
| News, FAQ, Terms, online settings | `News`, `FAQ`, `TermsAndConditions`, `GeneralSettings` | gated, if a menu shows them | H |
| Offer Code Entry | `TXT_FIRST_PARTY_CODE_REDEMPTION` | signed in, it skips the login and calls `BeginCodeRedemption` (`832F2300`); gated through `83269A98` | H |
| Media Hub: My Highlights, custom audio | `TXT_LOCAL_MEDIA`, `TXT_CUSTOM_AUDIO` | offline, not gated | H |
| X: Redeem Coins | none | the screen is offline, not gated; its redeem choice enters HUT and is let through | H |
| HUT, PLAY and FEATURED | `TXT_HUT` | let through | H |
| Game invites, and online extras in Be a Pro, Live the Life and the creation zone | none | gated: they use the same login | M |

The online pass check (`IsUserAuthorized`, `83282858`) needs `OSDK_TOLLBOOTH_ONLINE_PASS_ENABLED` from the server's settings; without it the pass is off (`82F3FA70`, `82F2BA38`), so it should let both items on to the login. (M)

Not covered: slider sets ("tuner sets", `TunerSetsManager.checkTunerSet`) skip StartLogin when the player is signed in, and would ask our server. Social sharing can't show: its native always says no (`82E68F20`). (H)

## Option E: the privilege ids

The game asks `XamUserCheckPrivilege` in two places: the wrapper `83067468` (answers "not signed in" itself first) and voice chat `830E1620`. The names are the Xbox SDK's, from memory.

| Id | Name | Asked by |
|---|---|---|
| 254 | multiplayer | `8255F980`, `83191AA8`, `82EC6580` (from `82E6D980`, `832BEDE0`), `82EC5D40` |
| 252, 251 | communications: all, friends | `830E1620`, `82597A70`, `82597DF0`, `82EC5D58`; 251 alone `825977A8` |
| 249, 248 | view profiles: all, friends | `82EC5D28` |
| 247, 246 | user content: all, friends | `82EC5D18`; 247 alone `832170E0` |
| 245 | buy content | `82EC5D38` |
| 244, 243 | presence: all, friends | `82EC5D68` |
| 220 | social network sharing | `82F25810` |

Option E doesn't fit: no call knows the menu item, and the login's own code asks for 254 (`82E6D980`; for some kinds of login only, M), failing with `OSDK_ERROR`. A "no" could stop the login HUT needs. It isn't used.
