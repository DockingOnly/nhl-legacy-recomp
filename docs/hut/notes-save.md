# The HUT save (M7 W3-C)

`src/hut/save*.cpp`, tested by `tests/hut/unit_save.cpp`. The launcher's side is `launcher/HutSave.cs`.

## Where

`OpenSaveFolder` takes the folder itself. It must be `<user folder>\hut`, where the user folder is
`app.user_root` (`%APPDATA%\NHLLegacyRecomp`, or `user\` in a portable copy): the launcher's Reset
HUT and problem report look there.

Per player, `<XUID, 16 hex digits>.hut`, `.hut.bak` (the one before) and `.hut.tmp` (being written).

## Format

- Header, 20 bytes little-endian, the same for every version: `NHUT`, u32 version, u64 body size,
  u32 CRC-32 of the version, size and body.
- Body: TDF. `CRTD RSTR CRED VESC VGEN VUNA GAMR NCID NSID ACTV`, `CARD` and `SQDS` (lists of
  structs), `SETT` (map, text to text), `SECT` (map, name to struct).
- Version 1. A member missing from a file keeps its default.

**A new member of `PlayerSave`, `Card` or `Squad`** needs its line in `save_format.cpp` and a higher
`kSaveVersion`, or it is not saved, or an older build drops it. State in `PlayerSave::sections`
needs neither.

A section nested deeper than the decoder reads (32) is refused at the commit, not written.

## Writing and loading

- A commit writes and flushes `.tmp`, renames the save to `.bak`, renames `.tmp` to the save. A
  kill between the two renames leaves only the `.bak`, which is loaded (that one commit is lost).
- Loading: the save, else the `.bak`, else a new save. Damaged files are renamed
  `.damaged-<date>`, never deleted.
- A newer version's file, or one that can't be opened, is left as it is, and no new team is made up in
  its place: `login` waits up to 2 s for it, then answers an error and the player gets a notice. The
  next visit tries the file again (`SaveStore::Ready`). The error has to be one the game has a name
  for, so it's BUSY (`0x00630864`): `0x82F95520` calls any other `NO_INFO`, which the login script
  (`CardsLoginHelper.OnActionComplete`) takes for success. HUT then opened on the empty save in memory
  and crashed (`hut-l2-held`, 2026-12-22; the file was untouched).
  With BUSY (`hut-l2-held2`): two tries with the file held each ended on "The server is temporarily
  unavailable", OK gave the menu back, both files stayed the same to the byte, and the first try
  after the release opened the old team. The notice itself isn't in the shots.
- A commit that fails is told to the player once, tried again with every later commit, and once more
  when the server stops.
- One game at a time: the server holds `hut\in-use.lock` open while it runs. A second copy waits 3 s,
  then starts without HUT and says why. Windows lets go of it however the game ends.
- A commit of 1,000 cards took about 9 ms here (230 KB).
- Log lines name no file, path or XUID, since game logs go into problem reports.

## The Python save

For a player with no file at all (a reset leaves files, so it stays a reset), `hut.json` in the hut
folder is read once: the player with this XUID, else its only player while the folder has no save.
Matches and opened packs are not carried over. To carry the slice's deck over, copy its `hut.json`
there.
