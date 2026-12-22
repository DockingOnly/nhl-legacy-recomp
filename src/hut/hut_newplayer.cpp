// What a new player starts with, starting over (0x6C) and the daily reward (0x331).
//
// sections["store"] holds the daily reward, under the names of LoginResponse's members:
//   DAY   the last day paid (days since 1970)
//   COND  days in a row, 1 to the week's length: login's COND
//   DLRW  1 until the popup has shown the last payment: login's DLRW
//
// The club's team, whose logo and jerseys the player has, is in sections["club"] (club_items.h).

#include <algorithm>
#include <string>
#include <vector>

#include "club_items.h"
#include "register.h"
#include "store_packs.h"

namespace nhllegacy::hut {

namespace {

constexpr u16 kCardHouse = 0x864;
constexpr std::size_t kLoguSize = 99;   // GamerInfo's LOGU: 99 flags as '0' or '1'
constexpr std::size_t kLoguStarter = 98;  // "has had the starter pack" (sub_82F747A0)

void Set(Fields& fields, Field field) {
  for (Field& f : fields)
    if (f.tag == field.tag) {
      f = std::move(field);
      return;
    }
  fields.push_back(std::move(field));
}

// What each day in a row pays. The client shows seven at most, as 16-bit numbers.
std::vector<i64> DailyRewards(const Recipe& recipe) {
  std::vector<i64> out;
  for (double coins : recipe.Nums("store.daily.coins", {100, 100, 150, 150, 200, 200, 400}))
    if (out.size() < 7) out.push_back(static_cast<i64>(std::clamp(coins, 0.0, 65535.0)));
  return out;
}

i64 Today(HutContext& ctx) {
  const i64 seconds = ctx.now() - ctx.recipe.Int("store.daily.reset_hour_utc", 9) * 3600;
  return seconds >= 0 ? seconds / 86400 : 0;
}

void PayDailyReward(HutContext& ctx, const Session& session, PlayerSave& player) {
  const std::vector<i64> rewards = DailyRewards(ctx.recipe);
  if (std::none_of(rewards.begin(), rewards.end(), [](i64 r) { return r > 0; })) return;  // turned off: [0]
  Fields& state = player.sections["store"];
  const i64 today = Today(ctx), last = tdf::Int(state, "DAY", -1);
  if (today == last) return;
  if (today < last) {
    // The clock went back. A day or two is a time that was put right: wait for the day to come
    // round again. More, and it was wrong before: count from here, or nothing would be paid for
    // as long as it was off.
    if (last - today <= 2) return;
    Set(state, tdf::I("DAY", today));
    ctx.Commit(session);
    return;
  }
  const i64 days = static_cast<i64>(rewards.size());
  const i64 streak = last >= 0 && today == last + 1 ? tdf::Int(state, "COND") % days + 1 : 1;
  player.credits += rewards[streak - 1];
  ++player.version_general;
  Set(state, tdf::I("COND", streak));
  Set(state, tdf::I("DAY", today));
  Set(state, tdf::I("DLRW", 1));
  ctx.Log(LogLevel::kInfo, "HUT: daily reward, day " + std::to_string(streak) + ": " +
                               std::to_string(rewards[streak - 1]) + " coins");
  ctx.Commit(session);
}

// A team with a name and the starter flag set goes straight to HUT's hub. With no name, and a
// gamerGetInfo that answers an error, the game asks for one first (notes-store.md).
void NameTeam(HutContext& ctx, const Session& session, PlayerSave& player) {
  if (ctx.recipe.Bool("store.new_player.ask_name", false)) return;
  Fields& info = player.gamer_info;
  if (tdf::Str(info, "NAME").empty()) {
    // The naming screen's own rules: 13 characters, 3 for the short name.
    Set(info, tdf::S("NAME", session.gamertag.empty() ? "Player" : session.gamertag.substr(0, 13)));
    Set(info, tdf::S("TMAB", ctx.recipe.Str("store.new_player.abbreviation", "HUT").substr(0, 3)));
  }
  std::string flags = tdf::Str(info, "LOGU");
  if (flags.size() < kLoguSize) flags.resize(kLoguSize, '0');
  flags[kLoguStarter] = '1';
  Set(info, tdf::S("LOGU", std::move(flags)));
}

Reply ResetUser(HutContext& ctx, Session& session) {
  PlayerSave& player = ctx.Player(session);
  PlayerSave fresh;
  // Util's settings aren't HUT's. Ids and versions go on from the old ones, so nothing the client
  // still holds can be taken for a new card.
  fresh.settings = std::move(player.settings);
  fresh.next_card_id = player.next_card_id;
  fresh.version_escrow = player.version_escrow + 1;
  fresh.version_general = player.version_general + 1;
  fresh.version_unassigned = player.version_unassigned + 1;
  player = std::move(fresh);
  ctx.Log(LogLevel::kInfo, "HUT: the player starts over");
  SeedNewPlayer(ctx, session);
  if (player.created == 0) ctx.Commit(session);  // no catalog: seeded at the next login
  return Fields{tdf::I("NUM", 0)};
}

Reply DailyRewardsInfo(HutContext& ctx, Session& session) {
  Fields& state = ctx.Player(session).sections["store"];
  if (tdf::Int(state, "DLRW")) {
    Set(state, tdf::I("DLRW", 0));
    ctx.Commit(session);
  }
  return Fields{tdf::Ints("RWDS", DailyRewards(ctx.recipe))};
}

}  // namespace

void RegisterHutNewPlayer(Dispatcher& d, HutContext& ctx) {
  d.Add(kCardHouse, 0x6C, "card house resetUser", [&ctx](Session& s, const Fields&) { return ResetUser(ctx, s); });
  d.Add(kCardHouse, 0x331, "card house getDailyRewardsInfo",
        [&ctx](Session& s, const Fields&) { return DailyRewardsInfo(ctx, s); });
}

void SeedNewPlayer(HutContext& ctx, const Session& session) {
  PlayerSave& player = ctx.Player(session);
  if (player.created != 0) {
    if (PickClub(ctx, player)) ctx.Commit(session);  // a save from before clubs
    PayDailyReward(ctx, session, player);
    return;
  }
  if (!ctx.catalog || ctx.catalog->cards.empty()) return;
  const std::vector<const CatalogCard*> starter = DrawStarter(*ctx.catalog, ctx.recipe, ctx.random);
  if (starter.empty()) {
    ctx.Log(LogLevel::kWarning, "HUT: the catalog can't fill a starting squad");
    return;
  }

  const i64 now = ctx.now();
  player.created = std::max<i64>(now, 1);
  player.roster = ctx.catalog->roster_version;
  player.credits = ctx.recipe.Int("store.new_player.coins", 2000);
  for (const CatalogCard* from : starter) {
    Card card = MakeCard(*from, ctx.recipe, now);
    // In the collection, not the unassigned pile: with a squad built from them, the game goes
    // straight to HUT's menu (run a9).
    card.deck = kDeckStickerBook;
    card.free = true;
    if (!card.owners) card.owners = 1;
    player.AddCard(std::move(card));
  }
  // A visit before there was a catalog leaves the empty squads the game made itself.
  std::erase_if(player.squads, [](const Squad& s) {
    return std::none_of(s.players.begin(), s.players.end(), [](i64 cid) { return cid > 0; });
  });
  Squad squad = BuildSquad(player.cards);
  squad.id = player.next_squad_id++;
  player.active_squad = squad.id;
  player.squads.push_back(std::move(squad));
  NameTeam(ctx, session, player);
  PickClub(ctx, player);
  // The first day's reward is in the starting coins.
  Fields& state = player.sections["store"];
  Set(state, tdf::I("COND", 1));
  Set(state, tdf::I("DAY", Today(ctx)));
  Set(state, tdf::I("DLRW", 0));
  ++player.version_general;
  ctx.Log(LogLevel::kInfo, "HUT: a new player with " + std::to_string(player.cards.size()) + " cards and " +
                               std::to_string(player.credits) + " coins");
  ctx.Commit(session);
}

}  // namespace nhllegacy::hut
