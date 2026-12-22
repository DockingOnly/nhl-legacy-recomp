// nhllegacy - the HUT save: bringing over the Python server's (server/hut.py's hut.json), so the
// hand-made deck carries over.

#pragma once

#include <filesystem>

#include "save.h"

namespace nhllegacy::hut {

// Fills `save` from <folder>/hut.json, for a player with no file of their own yet (not even one
// kept aside: a reset stays a reset). The player is the one with this XUID, else the file's only
// one while the folder has no save at all. False, with `save` untouched, when there is nothing to
// bring over. hut.json is only read.
bool ImportPythonSave(const std::filesystem::path& folder, i64 xuid, PlayerSave& save);

}  // namespace nhllegacy::hut
