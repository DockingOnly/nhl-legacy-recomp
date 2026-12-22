// Keeping the catalog, and the player's cards, in step with the roster the game has loaded.

#include <algorithm>
#include <chrono>

#include "register.h"
#include "roster.h"

namespace nhllegacy::hut {

namespace {

// Puts the catalog's numbers for the card's player on it. What the player did with the card stays:
// its contract, training, injury and stats, whether it's rare, and a team, position, number or
// letter a card changed or the player took off. True when anything changed.
bool UpdateFrom(Card& card, const CatalogCard& from, const Recipe& recipe) {
  bool changed = false;
  const auto set = [&](auto& member, const auto& value) {
    if (member == value) return;
    member = value;
    changed = true;
  };
  set(card.available, true);
  set(card.dbid, from.dbid);
  set(card.rating, from.rating);
  set(card.level, from.level);
  set(card.attributes, from.attributes);
  set(card.price, QuickSellPrice(from.rating, card.rare, recipe));
  if (card.team == card.original_team) set(card.team, from.team);
  set(card.original_team, from.team);
  const auto follow = [&](int& member, int& roster, int now) {
    if (member == roster || roster < 0) set(member, now);
    set(roster, now);
  };
  follow(card.jersey, card.roster_jersey, from.jersey);
  follow(card.captaincy, card.roster_captaincy, from.captaincy);
  follow(card.position, card.roster_position, from.position);
  set(card.sub, card.position);
  return changed;
}

}  // namespace

void RefreshCatalog(HutContext& ctx, const Session& session) {
  bool rebuilt = false;
  const auto roster = ctx.game.Roster();
  if (roster && (!ctx.catalog || ctx.catalog->roster_version != roster->version ||
                 ctx.catalog->game_overall != roster->overall.has_value())) {
    const auto start = std::chrono::steady_clock::now();
    ctx.catalog = BuildCatalog(*roster, ctx.recipe);
    rebuilt = true;
    int tiers[4] = {};
    for (const CatalogCard& c : ctx.catalog->cards) ++tiers[c.level];
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - start).count();
    ctx.Log(LogLevel::kInfo,
            "hut: catalog: " + std::to_string(ctx.catalog->cards.size()) + " players (" +
                std::to_string(tiers[3]) + " gold, " + std::to_string(tiers[2]) + " silver, " +
                std::to_string(tiers[1]) + " bronze), " +
                std::to_string(ctx.catalog->opponents.size()) + " opponents, " + std::to_string(ms) +
                " ms");
    if (!ctx.catalog->game_overall)
      ctx.Log(LogLevel::kWarning,
              "hut: catalog: the game's overall tables can't be read, cards show our stand-in");
    const auto& teams = ctx.catalog->teams;
    if (std::none_of(teams.begin(), teams.end(),
                     [](const CatalogTeam& t) { return t.jersey_home || t.jersey_away; }))
      ctx.Log(LogLevel::kWarning, "hut: catalog: the roster has no team jerseys, matches use jersey 0");
  }
  if (!ctx.catalog) return;

  PlayerSave& player = ctx.Player(session);
  if (!rebuilt && player.roster == ctx.catalog->roster_version) return;
  bool changed = player.roster != ctx.catalog->roster_version;
  player.roster = ctx.catalog->roster_version;
  int missing = 0, players = 0;
  for (Card& card : player.cards) {
    if (!card.IsPlayer()) continue;
    ++players;
    if (const CatalogCard* from = FindPerson(*ctx.catalog, card)) {
      changed = UpdateFrom(card, *from, ctx.recipe) || changed;
      continue;
    }
    ++missing;
    if (card.available) {
      card.available = false;
      changed = true;
    }
  }
  if (!players) return;  // nothing worth a write yet
  if (missing)
    ctx.Log(LogLevel::kInfo, "hut: cards: " + std::to_string(missing) + " of " +
                                 std::to_string(players) +
                                 " wait for a roster that has their players");
  if (changed) ctx.Commit(session);
}

}  // namespace nhllegacy::hut
