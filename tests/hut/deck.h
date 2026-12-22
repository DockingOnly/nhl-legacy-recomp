// hut-tests: the made-up deck a golden session starts with (<session>.deck.json, as nhl_server.py
// --replay --deck reads it).

#pragma once

#include <string>

#include "fixtures.h"

namespace hut_test {

// Gives the player the deck's cards and makes a catalog of the deck: its players, its opponent
// (squad 101) and the player's team's kits. False when the file can't be read.
bool LoadDeck(const std::string& path, Fixture& f);

}  // namespace hut_test
