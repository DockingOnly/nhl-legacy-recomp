# M7 waves 2-5: who works on what

Seven lanes run side by side from one commit. Each has its own worktree and branch, and nobody
edits another lane's files. The shared code below is written, tested and frozen, so no lane waits for
another: what a lane needs from another is a call that already links, with a stand-in behind it.

## Files

| Lane | Branch | Files |
|---|---|---|
| Live | `m7-slice` | `server/*.py`, `tests/hut/golden/`, `tests/hut/make_golden.py`, `scripts/hut-run.ps1`, `scripts/routes/hut-*`, `docs/hut/slice.md` |
| Core | `m7-core` | `src/hut/server.*`, `core_*.cpp`, `unserved.cpp`, `dispatch.*`, `game_info.h`; `src/nhllegacy_hut.*`, `nhllegacy_online.cpp`, `nhllegacy_settings.*`, `main.cpp`, `CMakeLists.txt`; `tests/hut/replay.cpp`, `unit_core*.cpp`, `unit_server*.cpp` |
| Replies | `m7-replies` | `src/hut/hut_session.cpp`, `hut_squads.cpp`, `hut_cards.cpp`, `hut_rewards.cpp`, `cards.*`, `squad.*`; `assets/hut/recipe/rewards.toml`; `tests/hut/unit_replies*.cpp` |
| Catalog | `m7-catalog` | `src/hut/roster.*`, `catalog.*`, `catalog_refresh.cpp`, `recipe*.cpp`; `assets/hut/recipe/cards.toml`; `scripts/roster/build.py`, `rosters/README.md`; `tests/hut/unit_catalog*.cpp`, `unit_recipe*.cpp`, `unit_roster*.cpp` |
| Save | `m7-save` | `src/hut/save.cpp` (and new `save_*.cpp`); `launcher/`; `tests/hut/unit_save*.cpp` |
| Store | `m7-store` | `src/hut/hut_packs.cpp`, `hut_newplayer.cpp`; `assets/hut/recipe/store.toml`; `tests/hut/unit_store*.cpp` |
| Cups | `m7-cups` | `src/hut/hut_tournaments.cpp`, `hut_auction.cpp`; `assets/hut/recipe/tournaments.toml`, `auction.toml`; `tests/hut/unit_cups*.cpp` |

A lane may add files that start with its own prefix. What it learns goes in its own note,
`docs/hut/notes-<lane>.md`. `docs/LOG.md`, `ROADMAP.md`, `roadmap.json` and `docs/M7-PLAN.md` belong
to the lead: a lane sends its LOG text in its report.

**Frozen:** every header in `src/hut/` that isn't in the table, plus `register.cpp`, `tdf.*`,
`blaze.*`, `tests/hut/fixtures.*`, `check.*`, `main.cpp`, `CMakeLists.txt`. If the work can't go on
without a change there, make the smallest one that keeps every other lane compiling, in a commit
of its own that starts with `shared:`, and say so in the report. Don't wait for an answer.

## Commands (CardHouse, 0x864)

| File | Commands |
|---|---|
| `hut_session.cpp` | 0x65 login, 0x66 logout, 0x67 gamerSetInfo, 0x68 gamerGetInfo, 0x6A getConfig, 0x12D deckInfo, 0x198 staffBonus, 0x330 getHutUserInfo, 0x3EA userReliabilityInfo |
| `hut_squads.cpp` | 0x2C3 SquadLoad to 0x2C9 SquadSearch |
| `hut_cards.cpp` | 0x130 moveCard, 0x133 assignCards, 0x192 viewCards, 0x193 discardCard, 0x194 consumeCard, 0x195 applyCard, 0x196 changePlayers, 0x197 stickerBookCard, 0x199 applySalaryCap, 0x19B removeCard, 0x320-0x322 the sticker book, 0x323 activateCard |
| `hut_rewards.cpp` | 0x12E updateCredits, 0x12F completion, 0x131 playGame, 0x132 playedGameReward, 0x137 changePlayerInjury, 0x138 getPersistenceInfo, 0x19A SetSpecialReward, 0x3E8 matchRegisterStart, 0x3E9 matchRegisterFinish |
| `hut_packs.cpp` | 0x191 createPack, 0x327 storeGetPackGroups, 0x328 storeGetPackTypes, 0x32A storePackQuantities, 0x32B storeConsumePack, 0x32D storeCheckEntitlement |
| `hut_newplayer.cpp` | 0x6C resetUser, 0x331 getDailyRewardsInfo, `SeedNewPlayer` |
| `hut_tournaments.cpp` | 0x385, 0x387, 0x388, 0x38A-0x38D, 0x390-0x392, 0x394 |
| `hut_auction.cpp` | 0x2BD-0x2C2, 0x324-0x326, 0x32C |

Tiers and what each reply is read for: [commands.md](commands.md). A command marked "off" there gets
the fallback's error.

## Rules

- **EA's content never ships.** The catalog is built on the player's PC from their own game. The
  recipe is our own numbers. Logs, captures and dumps stay in `out\` and `captures\`; notes name
  only fields, functions and addresses.
- **`src/hut/` is plain C++23** with no SDK headers. Only `server.cpp` uses Winsock. The
  server's thread never waits on the game, the UI or the SDK, and never reads guest memory.
- **Handlers** change `ctx.Player(session)`, call `ctx.Commit(session)`, then reply. They send
  back `VER` from the save, or -1 for "unchanged"; an empty reply where the game reads `VER` zeroes
  it. Never send an error that drops the connection (`dispatch.h`).
- **State** a file keeps goes in `PlayerSave::sections["<file's area>"]`, as TDF fields.
- **Numbers** a player might want tuned come from the recipe, with a default in the code.
- **Only the live lane runs the game.** A lane that needs a live answer writes the question in its
  report and goes on with its best reading, marked as a guess.
- **Saves:** never move or change `PROFILE`, `BUILDYOURAI` or `HOCKEYCARD`.
- **`game/exefs` and `game/romfs` are never written to.**
- **No pushing, merging or publishing.** Commit on the lane's own branch. The lead merges.
- Stop only programs the lane itself started, by id.

## Building and testing

In the worktree, with no SDK and no game (seconds):

```
cmd //c "E:\Dev\devenv.cmd cmake -S tests/hut -B out/hut-tests -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=RelWithDebInfo"
cmd //c "E:\Dev\devenv.cmd cmake --build out/hut-tests"
ctest --test-dir out/hut-tests --output-on-failure
out/hut-tests/hut-tests.exe --replay tests/hut/golden 864     # only CardHouse's replies checked
```

(Those are Git Bash lines.) `tests/hut/fixtures.h` has a server with a made-up catalog and no
disk for handler tests. The recompiled game code, for reading, is in
`E:\Dev\nhl legacy recomp\generated\`; the message layouts are in
`E:\Dev\nhl legacy recomp\out\hut-spike\cardhouse.txt`.
