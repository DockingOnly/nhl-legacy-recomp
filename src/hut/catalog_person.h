// nhllegacy - the local HUT server: who is who across rosters (FindPerson's index).

#pragma once

#include <string>
#include <string_view>

#include "catalog.h"

namespace nhllegacy::hut {

// A name without capitals, accents, spaces and punctuation, so two rosters' spellings compare.
std::string FoldName(std::string_view name);

// Makes catalog.by_person, which FindPerson needs to be quick.
void IndexPeople(Catalog& catalog);

}  // namespace nhllegacy::hut
