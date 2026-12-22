#include "club_items.h"

#include <string>

namespace nhllegacy::hut {

namespace {

constexpr const char* kSection = "club";

// The items' card ids, away from the player's own, which count up from 1.
constexpr i64 kFirstItem = 800000001;
enum ItemKind : int { kJersey = 11, kLogo = 13 };  // SUB

i64 SavedTeam(const PlayerSave& player) {
  const auto it = player.sections.find(kSection);
  return it == player.sections.end() ? -1 : tdf::Int(it->second, "TEAM", -1);
}

std::string Upper(std::string text) {
  for (char& c : text)
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
  return text;
}

}  // namespace

std::vector<Card> ClubItems(const HutContext& ctx, const PlayerSave& player) {
  const i64 saved = SavedTeam(player);
  const CatalogTeam* team =
      ctx.catalog && saved >= 0 && saved < kNoTeam ? ctx.catalog->Team(static_cast<int>(saved)) : nullptr;
  if (!team) return {};
  // docs/hut/slice.md, "Names, logos and jerseys". STAT[0] is the item's number, STAT[3] its place.
  const struct {
    int kind, state, number, place;
  } items[] = {{kLogo, 100, team->index, 1},
               {kJersey, 101, team->jersey_home, 2},
               {kJersey, 102, team->jersey_away, 3}};
  std::vector<Card> out;
  for (const auto& item : items) {
    Card c;
    c.cid = kFirstItem + static_cast<i64>(out.size());
    c.dbid = static_cast<i32>(c.cid & 0xFFFFFF);
    c.deck = kDeckActive;
    c.sub = item.kind;
    c.state = item.state;
    c.level = 1;
    c.team = team->index;
    c.stats = {item.number, 0, 0, item.place, 0};
    out.push_back(std::move(c));
  }
  return out;
}

bool PickClub(HutContext& ctx, PlayerSave& player) {
  if (SavedTeam(player) >= 0 || !ctx.catalog) return false;
  std::vector<const CatalogTeam*> clubs;
  for (const CatalogTeam& t : ctx.catalog->teams)
    if (IsNhlClub(t.index, t.league)) clubs.push_back(&t);
  if (clubs.empty()) return false;

  const CatalogTeam* pick = nullptr;
  if (const std::string wanted = Upper(ctx.recipe.Str("store.new_player.club_team", "")); !wanted.empty()) {
    for (const CatalogTeam* t : clubs)
      if (Upper(t->abbreviation) == wanted) pick = t;
    if (!pick)
      ctx.Log(LogLevel::kWarning, "HUT: no NHL team is called " + wanted + " (club_team); picking one");
  }
  if (!pick) pick = clubs[ctx.random() % clubs.size()];
  player.sections[kSection] = {tdf::I("TEAM", pick->index)};
  ctx.Log(LogLevel::kInfo, "HUT: the player's club is " + pick->abbreviation);
  return true;
}

}  // namespace nhllegacy::hut
