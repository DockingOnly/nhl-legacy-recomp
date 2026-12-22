// Entering HUT: login, the deck, the settings table, and who the player is.
//
// An error here ends the visit, and login's NO_PLAYER_INFO starts the game's own new-user path,
// which crashes (notes-store.md). So these answer whatever the save looks like.

#include <algorithm>
#include <array>
#include <ctime>
#include <string>
#include <vector>

#include "hut_auction.h"
#include "replies.h"

namespace nhllegacy::hut {

namespace {

// The game's settings table (getConfig's CFGL): 144 numbers by place. The numbers are our own; the
// places we know no use for stay 0. A recipe key can be set by name, or any place by number with
// [config] (rewards.config.27 = 200). What reads each: notes-replies.md.
constexpr int kConfigSize = 144;

struct ConfigEntry {
  int index;
  const char* key;  // in rewards.toml
  i64 value;
};
constexpr ConfigEntry kConfig[] = {
    // A match's coins: so many for each one, up to so many of them.
    {27, "coins.finish.each", 220}, {28, "coins.finish.most", 1},
    {29, "coins.goals.each", 30}, {30, "coins.goals.most", 6},
    {31, "coins.shots.each", 2}, {32, "coins.shots.most", 45},
    {33, "coins.hits.each", 2}, {34, "coins.hits.most", 25},
    {35, "coins.faceoffs.each", 2}, {36, "coins.faceoffs.most", 25},
    {37, "coins.attack_time.each", 1}, {38, "coins.attack_time.most", 40},
    {39, "coins.power_play.each", 2}, {40, "coins.power_play.most", 25},
    {41, "coins.passing.each", 3}, {42, "coins.passing.most", 25},
    {43, "coins.goals_against.each", -20}, {44, "coins.goals_against.most", 6},
    {45, "coins.penalty_minutes.each", -3}, {46, "coins.penalty_minutes.most", 20},
    {47, "coins.icing.each", -4}, {48, "coins.icing.most", 15},
    {49, "coins.offsides.each", -4}, {50, "coins.offsides.most", 15},
    // Difficulty, in tenths.
    {82, "coins.difficulty.amateur", 5}, {83, "coins.difficulty.semi_pro", 7},
    {84, "coins.difficulty.pro", 9}, {85, "coins.difficulty.all_star", 12},
    {86, "coins.difficulty.superstar", 15},
    {138, "coins.home_crowd", 0},
    {141, "coins.bonus_window_percent", 100},
    {103, "collection.consumables_shown", 50}, {104, "collection.consumables_shown", 50},
    {124, "menu.news_ms", 4000},
    // How often, in percent, the goalie picked to start does. At 0 the two change places.
    {125, "match.picked_goalie_percent", 100},
};

std::vector<i64> Config(const Recipe& recipe) {
  std::vector<i64> table(kConfigSize, 0);
  for (const ConfigEntry& e : kConfig) table[e.index] = recipe.Int(std::string("rewards.") + e.key, e.value);
  AddAuctionConfig(recipe, table);  // 52 to 79
  const Upkeep upkeep = LoadUpkeep(recipe);
  if (upkeep.injuries) table[97] = recipe.Int("rewards.upkeep.most_injured", 2);  // 0: nobody new gets hurt
  if (upkeep.goalie_fatigue) {
    table[126] = recipe.Int("rewards.upkeep.goalie_starts", 4);
    table[127] = recipe.Int("rewards.upkeep.goalie_starts_most", 10);
    table[129] = recipe.Int("rewards.upkeep.goalie_rating_lost", 1);
  }
  for (int k = 0; k < kConfigSize; ++k) table[k] = recipe.Int("rewards.config." + std::to_string(k), table[k]);
  return table;
}

// Everything HUT's entry needs in the save before the first card goes out.
// False when the player's save can't be read now; nothing is made up in its place.
bool Refresh(HutContext& ctx, const Session& session) {
  if (!ctx.save.Ready(session.xuid)) return false;
  RefreshCatalog(ctx, session);
  SeedNewPlayer(ctx, session);
  bool changed = AuctionTick(ctx, session);  // cards and coins come and go with it
  changed |= EnsureActiveSquad(ctx, ctx.Player(session));
  if (changed) ctx.Commit(session);
  return true;
}

// The saved GamerInfo, never without a name: NAME (13 characters) and TMAB (3) are the player's side
// on the scoreboard, and the game saves them back as empty as it got them (slice.md, run b4).
Fields TeamInfo(const HutContext& ctx, const PlayerSave& player) {
  Fields info = player.gamer_info;
  if (ctx.recipe.Bool("store.new_player.ask_name", false)) return info;
  if (tdf::Str(info, "NAME").empty()) SetField(info, tdf::S("NAME", "Ultimate Team"));
  if (tdf::Str(info, "TMAB").empty()) SetField(info, tdf::S("TMAB", "HUT"));
  return info;
}

Reply Login(HutContext& ctx, Session& session) {
  // The one time an error is right: it ends the visit, and the next one tries the save again. It has
  // to be one the game has a name for (0x82F95520): it takes any other for a login that worked.
  if (!Refresh(ctx, session)) return Reply::Error(kErrBusy);
  const PlayerSave& player = ctx.Player(session);
  Fields reply = {
      tdf::S("ABBR", ""),
      tdf::I("BNUS", 0),  // anything else gives a free pack
      tdf::I("CONS", 0),
      tdf::S("NAME", session.gamertag),
      tdf::I("RWRD", 0),
      tdf::I("TNOW", ctx.now()),
      tdf::I("TRBS", 1),  // last year's team has been dealt with: nothing to bring over
      tdf::I("UID", kUserId),
  };
  // The daily reward (hut_newplayer.cpp): the days in a row, and whether today's was just given.
  if (const auto store = player.sections.find("store"); store != player.sections.end())
    for (const tdf::Tag tag : {tdf::Tag("COND"), tdf::Tag("DLRW")})
      if (const i64 value = tdf::Int(store->second, tag)) reply.push_back(tdf::I(tag, value));
  return reply;
}

Reply GamerGetInfo(HutContext& ctx, Session& session) {
  const PlayerSave& player = ctx.Player(session);
  // The error opens the naming screen, which has no way on yet (notes-store.md), so only on request.
  if (player.created != 0 && tdf::Str(player.gamer_info, "NAME").empty() &&
      ctx.recipe.Bool("store.new_player.ask_name", false))
    return Reply::Error(kErrNoPlayerInfo);
  Fields reply = {tdf::I("CONS", 0), tdf::I("UID", kUserId)};
  if (Fields info = TeamInfo(ctx, player); !info.empty()) reply.push_back(tdf::Struct("INFO", std::move(info)));
  return reply;
}

Reply GamerSetInfo(HutContext& ctx, Session& session, const Fields& request) {
  const Field* info = tdf::Find(request, "INFO");
  if (const Fields* fields = info ? info->value.Get<Fields>() : nullptr) {
    // Word for word: LOGU above all, whose last flags say what the player has been given. But no
    // name isn't a new name.
    Fields& saved = ctx.Player(session).gamer_info;
    Fields info = *fields;
    for (const tdf::Tag tag : {tdf::Tag("NAME"), tdf::Tag("TMAB")})
      if (const std::string name = tdf::Str(saved, tag); !name.empty() && tdf::Str(info, tag).empty())
        SetField(info, tdf::S(tag, name));
    saved = std::move(info);
    ctx.Commit(session);
  }
  return {};
}

// The PC's own time of day as if it were UTC, for a date the game writes out as it gets it.
i64 LocalSeconds(i64 utc) {
  const std::time_t at = utc;
  std::tm local{};
  if (localtime_s(&local, &at)) return utc;
  const i64 out = _mkgmtime64(&local);
  return out < 0 ? utc : out;
}

// GEN's STAT, by place: the career the team's page shows.
std::vector<i64> Career(const PlayerSave& player) {
  const MatchRecord r = LoadRecord(player);
  std::vector<i64> out(15, 0);
  out[3] = r.played;
  out[4] = r.cups;
  out[5] = r.win_streak;
  out[6] = r.loss_streak;
  out[7] = LocalSeconds(player.created);  // "EST." on HUT's menu
  out[8] = r.won;
  out[9] = r.lost;
  out[10] = r.overtime;
  out[11] = r.cups;
  return out;
}

Reply DeckInfo(HutContext& ctx, Session& session) {
  Refresh(ctx, session);
  const PlayerSave& player = ctx.Player(session);

  std::vector<const Card*> unassigned, escrow;
  std::vector<Fields> duplicates;
  i64 waiting = 0;
  for (const Card& c : player.cards) {
    if (!c.available) continue;
    if (c.deck == kDeckEscrow) {
      if (escrow.size() < kMaxEscrow) escrow.push_back(&c);
      continue;
    }
    if (!Unplaced(c)) continue;
    if (unassigned.size() == kMaxUnassigned) {
      ++waiting;  // they come when the first ones have a place
      continue;
    }
    unassigned.push_back(&c);
    if (const i64 owned = OwnedCopy(player, c)) duplicates.push_back({tdf::I("CID", c.cid), tdf::I("DCID", owned)});
  }
  if (waiting) ctx.Log(LogLevel::kInfo, "HUT: " + std::to_string(waiting) + " more new cards wait for room");

  Fields general = {tdf::I("CRED", player.credits)};
  if (player.created) general.push_back(tdf::Ints("STAT", Career(player)));
  Fields reply = {tdf::Struct("GEN", std::move(general)), CardList("UCDL", unassigned, kUserId),
                  tdf::I("UID", kUserId), Version(player)};
  if (!duplicates.empty()) reply.push_back(tdf::Structs("DUPU", std::move(duplicates)));
  if (!escrow.empty()) {
    reply.push_back(CardList("ECDL", escrow, kUserId));
    reply.push_back(tdf::I("ECNT", static_cast<i64>(escrow.size())));
  }
  return reply;
}

Reply UserInfo(HutContext& ctx, Session& session) {
  const Fields info = TeamInfo(ctx, ctx.Player(session));
  return Fields{tdf::S("TMAB", tdf::Str(info, "TMAB")), tdf::S("TMNM", tdf::Str(info, "NAME")),
                tdf::I("UID", kUserId)};
}

Reply Reliability(HutContext& ctx, Session& session) {
  const MatchRecord r = LoadRecord(ctx.Player(session));
  return Fields{
      tdf::I("DISC", 0),  // over 0: "you left your last match"
      tdf::I("MFI", r.finished), tdf::I("MST", r.started), tdf::I("OID", kUserId),
      // A percentage the match's coins are multiplied by, so 0 pays nothing.
      tdf::I("REL", std::clamp<i64>(ctx.recipe.Int("rewards.coins.reliability", 100), 0, 100)),
      tdf::I("UID", kUserId),
  };
}

}  // namespace

void RegisterHutSession(Dispatcher& d, HutContext& ctx) {
  d.Add(kCardHouse, 0x65, "card house login", [&ctx](Session& s, const Fields&) { return Login(ctx, s); });
  d.Add(kCardHouse, 0x66, "card house logout", [](Session&, const Fields&) { return Reply(); });
  d.Add(kCardHouse, 0x67, "card house gamerSetInfo",
        [&ctx](Session& s, const Fields& in) { return GamerSetInfo(ctx, s, in); });
  d.Add(kCardHouse, 0x68, "card house gamerGetInfo",
        [&ctx](Session& s, const Fields&) { return GamerGetInfo(ctx, s); });
  d.Add(kCardHouse, 0x6A, "card house getConfig",
        [&ctx](Session&, const Fields&) { return Reply(Fields{tdf::Ints("CFGL", Config(ctx.recipe))}); });
  d.Add(kCardHouse, 0x12D, "card house deckInfo", [&ctx](Session& s, const Fields&) { return DeckInfo(ctx, s); });
  // Bonuses from staff cards, which only the menus show. There are no staff cards.
  d.Add(kCardHouse, 0x198, "card house staffBonus", [](Session&, const Fields&) { return Reply(); });
  d.Add(kCardHouse, 0x330, "card house getHutUserInfo", [&ctx](Session& s, const Fields&) { return UserInfo(ctx, s); });
  d.Add(kCardHouse, 0x3EA, "card house userReliabilityInfo",
        [&ctx](Session& s, const Fields&) { return Reliability(ctx, s); });
}

}  // namespace nhllegacy::hut
