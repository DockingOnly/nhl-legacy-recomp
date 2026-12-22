// Matches and what they pay, and the other rewards.
//
// The game works a match's coins out itself, from getConfig's table, and sends them in playGame.
// The order (slice.md): matchRegisterStart and playGame STAT 1 at the face-off; then playGame
// STAT 2 and matchRegisterFinish together. playGame holds no match id, so the save's list of
// matches is what keeps one from being paid twice.
//
// sections["matches"]: NEXT, the career counts, and LIST, the last matches (see Match).

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "hut_tournaments.h"
#include "replies.h"
#include "store_packs.h"

namespace nhllegacy::hut {

namespace {

constexpr char kSection[] = "matches";
constexpr std::size_t kKeptMatches = 50;

// playGame's PGMR.
enum Result : i64 { kNoResult = 0, kWon = 1, kLost = 2, kWonCup = 3, kLostOvertime = 4, kOutOfCup = 5 };
// matchRegisterFinish's STAT.
enum Finish : i64 { kQuit = 1, kFinished = 2, kNotValid = 3 };

struct Match {
  i64 id = 0;
  i64 start = 0, end = 0;  // times
  i64 cup = 0;             // the tournament's id
  bool registered = false;  // matchRegisterStart came
  bool kicked = false;      // playGame STAT 1 came
  bool paid = false;        // playGame STAT 2 came: its coins are in the balance
  bool finished = false;    // matchRegisterFinish came
  bool counted = false;     // it is in the career counts
  i64 result = 0, coins = 0;
  i64 score = 0, other_score = 0;
  std::vector<i64> dressed;  // who played: card ids
};

struct Matches {
  i64 next = 1;
  MatchRecord record;
  std::vector<Match> list;  // oldest first

  Match& Add(i64 now) {
    if (list.size() >= kKeptMatches) list.erase(list.begin());
    Match m;
    m.id = next++;
    m.start = now;
    ++record.started;
    list.push_back(std::move(m));
    return list.back();
  }
  Match* Find(i64 id) {
    for (Match& m : list)
      if (m.id == id) return &m;
    return nullptr;
  }
};

Matches Load(const PlayerSave& player) {
  Matches out;
  const auto section = player.sections.find(kSection);
  if (section == player.sections.end()) return out;
  const Fields& in = section->second;
  out.next = std::max<i64>(tdf::Int(in, "NEXT", 1), 1);
  MatchRecord& r = out.record;
  r.played = tdf::Int(in, "GAME");
  r.won = tdf::Int(in, "WON");
  r.lost = tdf::Int(in, "LOST");
  r.overtime = tdf::Int(in, "OTL");
  r.win_streak = tdf::Int(in, "WSTR");
  r.loss_streak = tdf::Int(in, "LSTR");
  r.cups = tdf::Int(in, "CUPS");
  r.started = tdf::Int(in, "MST");
  r.finished = tdf::Int(in, "MFI");
  for (const Fields* f : StructsOf(in, "LIST")) {
    Match m;
    m.id = tdf::Int(*f, "ID");
    m.start = tdf::Int(*f, "STRT");
    m.end = tdf::Int(*f, "END");
    m.cup = tdf::Int(*f, "TID");
    const i64 flags = tdf::Int(*f, "FLAG");
    m.registered = flags & 1;
    m.kicked = flags & 2;
    m.paid = flags & 4;
    m.finished = flags & 8;
    m.counted = flags & 16;
    m.result = tdf::Int(*f, "PGMR");
    m.coins = tdf::Int(*f, "COIN");
    m.score = tdf::Int(*f, "SCHO");
    m.other_score = tdf::Int(*f, "SCAW");
    m.dressed = IntsOf(*f, "ACID");
    out.list.push_back(std::move(m));
  }
  return out;
}

void Store(PlayerSave& player, const Matches& s) {
  std::vector<Fields> list;
  for (const Match& m : s.list)
    list.push_back({tdf::Ints("ACID", m.dressed), tdf::I("COIN", m.coins), tdf::I("END", m.end),
                    tdf::I("FLAG", (m.registered ? 1 : 0) | (m.kicked ? 2 : 0) | (m.paid ? 4 : 0) |
                                       (m.finished ? 8 : 0) | (m.counted ? 16 : 0)),
                    tdf::I("ID", m.id), tdf::I("PGMR", m.result), tdf::I("SCAW", m.other_score),
                    tdf::I("SCHO", m.score), tdf::I("STRT", m.start), tdf::I("TID", m.cup)});
  const MatchRecord& r = s.record;
  player.sections[kSection] = {
      tdf::I("CUPS", r.cups), tdf::I("GAME", r.played), tdf::Structs("LIST", std::move(list)),
      tdf::I("LOST", r.lost), tdf::I("LSTR", r.loss_streak), tdf::I("MFI", r.finished), tdf::I("MST", r.started),
      tdf::I("NEXT", s.next), tdf::I("OTL", r.overtime), tdf::I("WON", r.won), tdf::I("WSTR", r.win_streak)};
}

// Puts a result in the career counts, once.
void Count(MatchRecord& r, Match& m, i64 result) {
  if (m.counted || result < kWon || result > kOutOfCup) return;
  m.counted = true;
  m.result = result;
  ++r.played;
  if (result == kWon || result == kWonCup) {
    ++r.won;
    ++r.win_streak;
    r.loss_streak = 0;
    if (result == kWonCup) ++r.cups;
    return;
  }
  ++(result == kLostOvertime ? r.overtime : r.lost);
  ++r.loss_streak;
  r.win_streak = 0;
}

// Takes a game off the contracts of those who played. The game never sends USRE back, so this is
// the server's to do.
void WearContracts(PlayerSave& player, const Match& m, int games) {
  for (const i64 cid : m.dressed)
    if (Card* c = player.FindCard(cid); c && c->IsPlayer()) c->contract = std::max(c->contract - games, 0);
}

Reply PlayGame(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  Matches s = Load(player);
  const i64 stage = tdf::Int(request, "STAT");
  Match* last = s.list.empty() ? nullptr : &s.list.back();
  // CRED is the balance, at the face-off too: the game keeps it whenever VGEN is sent.
  const auto reply = [&] {
    return Fields{tdf::I("BNUS", 0),  // anything else: a free pack
                  tdf::I("CRED", player.credits),
                  tdf::I("TRPH", 0),  // a trophy card
                  Version(player, kGeneral)};
  };

  if (stage == 1) {
    // The game sends this right after matchRegisterStart, without waiting for its answer.
    Match& m = last && last->registered && !last->kicked && !last->paid && !last->finished ? *last : s.Add(ctx.now());
    m.kicked = true;
    m.cup = tdf::Int(request, "TID", m.cup) ? tdf::Int(request, "TID") : m.cup;
    m.dressed.clear();
    for (const i64 cid : IntsOf(request, "ACID"))
      if (player.FindCard(cid) && std::find(m.dressed.begin(), m.dressed.end(), cid) == m.dressed.end())
        m.dressed.push_back(cid);
    Store(player, s);
    ctx.Commit(session);
    return reply();
  }
  if (stage != 2) return reply();

  // One payment for each match. With no match at all (the save was reset in between) it counts as one.
  if (last && last->paid) {
    ctx.Log(LogLevel::kWarning, "HUT: match " + std::to_string(last->id) + " is over already; not paid again");
    return reply();
  }
  Match& m = last ? *last : s.Add(ctx.now());

  // The game has added a won cup's prize to its number: that part isn't scaled, and is paid once.
  const TournamentPrize prize = TakeTournamentPrize(ctx, session, request);
  i64 earned = std::max<i64>(tdf::Int(request, "CRED") - prize.claimed, 0);
  const double scale = std::clamp(ctx.recipe.Num("rewards.coins.scale", 1.0), 0.0, 1000.0);
  earned = static_cast<i64>(std::llround(static_cast<double>(std::min(earned, kMaxCredits)) * scale));
  if (const i64 most = ctx.recipe.Int("rewards.coins.most_per_match", 0); most > 0) earned = std::min(earned, most);
  const i64 result = tdf::Int(request, "PGMR");
  m.paid = true;
  m.coins = std::min(earned, kMaxCredits) + prize.granted;
  m.end = ctx.now();
  Count(s.record, m, result);
  if (const Upkeep upkeep = LoadUpkeep(ctx.recipe); upkeep.contracts && m.counted)
    WearContracts(player, m, upkeep.contract_games);
  Store(player, s);
  AddCredits(player, m.coins);
  Bump(player, kGeneral);  // the career counts come in deckInfo's GEN as well
  ctx.Commit(session);
  ctx.Log(LogLevel::kInfo, "HUT: match " + std::to_string(m.id) + ", result " + std::to_string(result) + ": " +
                               std::to_string(m.coins) + " coins, balance " + std::to_string(player.credits));
  return reply();
}

Reply RegisterStart(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  Matches s = Load(player);
  Match* last = s.list.empty() ? nullptr : &s.list.back();
  // In case playGame STAT 1 came first.
  Match& m = last && last->kicked && !last->registered && !last->paid && !last->finished ? *last : s.Add(ctx.now());
  m.registered = true;
  m.cup = std::max<i64>(tdf::Int(request, "TID"), 0);
  const i64 id = m.id;
  Store(player, s);
  ctx.Commit(session);
  return Fields{tdf::I("ID", id)};
}

Reply RegisterFinish(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  Matches s = Load(player);
  const Fields done = {tdf::I("NUM", 0)};
  // The game keeps the ID of the last start it had an answer for, so 0 or an old one may come.
  Match* m = s.Find(tdf::Int(request, "ID"));
  if ((!m || m->finished) && !s.list.empty()) m = &s.list.back();
  if (!m || m->finished) return done;

  const i64 stage = tdf::Int(request, "STAT");
  m->finished = true;
  m->end = ctx.now();
  m->score = tdf::Int(request, "SCHO");
  m->other_score = tdf::Int(request, "SCAW");
  if (stage == kFinished) ++s.record.finished;
  // playGame STAT 2 said who won already, unless it never came.
  if (stage == kQuit) Count(s.record, *m, kLost);
  else if (stage == kFinished && !m->paid)
    Count(s.record, *m, tdf::Int(request, "UWNT")   ? kWonCup
                        : tdf::Int(request, "UWNG") ? kWon
                        : tdf::Int(request, "OT")   ? kLostOvertime
                                                    : kLost);
  Store(player, s);
  TournamentMatchFinished(ctx, session, request);
  Bump(player, kGeneral);
  ctx.Commit(session);
  return done;
}

// CMD 0 with TRST 1 adds CRED, which may be negative. 2 and 3 are the two ends of a purchase with
// real money and CMD 1 the penalty for leaving online matches: none of them moves a coin here.
Reply UpdateCredits(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  if (tdf::Int(request, "CMD") == 0 && tdf::Int(request, "TRST") <= 1) {
    const i64 change = std::clamp(tdf::Int(request, "CRED"), -kMaxCredits, kMaxCredits);
    if (player.credits + change < 0) return Reply::Error(kErrNotEnoughCredits);
    AddCredits(player, change);
    if (change) ctx.Commit(session);
  }
  return Fields{tdf::I("CRED", player.credits), tdf::I("PENT", 1)};
}

// An injury found outside changePlayers.
Reply ChangePlayerInjury(HutContext& ctx, Session& session, const Fields& request) {
  if (!LoadUpkeep(ctx.recipe).injuries) return {};
  PlayerSave& player = ctx.Player(session);
  bool changed = false;
  for (const Fields* entry : StructsOf(request, "INJ")) {
    Card* card = UsableCard(player, tdf::Int(*entry, "CID"));
    if (!card || !card->IsPlayer()) continue;
    card->injury_type = static_cast<int>(std::clamp<i64>(tdf::Int(*entry, "INJT"), 0, 255));
    card->injury_games = static_cast<int>(std::clamp<i64>(tdf::Int(*entry, "INJG"), 0, 255));
    changed = true;
  }
  if (changed) ctx.Commit(session);
  return {};
}

// The reward for every player of a team: a pack among the new cards, once. The game ignores the reply
// and asks at each opening of the league's page while ULCK is 0, so a pack that has no room now comes
// at a later one. sections["collection"]: PAID the teams, WHEN the time of each.
void TeamReward(HutContext& ctx, const Session& session, PlayerSave& player, i64 team) {
  const TeamCollection collected = CollectedOf(ctx, player, team);
  if (!collected.Complete() || collected.paid) return;
  const i64 id = ctx.recipe.Int("rewards.collection.team_pack", 103);
  const std::vector<PackType> packs = LoadPacks(ctx.recipe);
  const auto pack = std::find_if(packs.begin(), packs.end(), [&](const PackType& p) { return p.id == id; });
  const std::string why = pack == packs.end() ? "the store has no pack " + std::to_string(id) : DealPack(ctx, player, *pack);
  if (!why.empty()) {
    ctx.Log(LogLevel::kWarning, "HUT: the pack for collecting team " + std::to_string(team) + " waits: " + why);
    return;
  }
  Fields& state = player.sections["collection"];
  std::vector<i64> paid = IntsOf(state, "PAID"), when = IntsOf(state, "WHEN");
  paid.push_back(team);
  when.resize(paid.size(), player.created);
  when.back() = std::max<i64>(ctx.now(), 1);
  SetField(state, tdf::Ints("PAID", paid));
  SetField(state, tdf::Ints("WHEN", when));
  ctx.Commit(session);
  ctx.Log(LogLevel::kInfo, "HUT: team " + std::to_string(team) + " collected: pack \"" + pack->name + "\"");
}

// A scenario's reward: once for each difficulty it was played at.
i64 ScenarioReward(HutContext& ctx, PlayerSave& player, const Fields& request, bool claim) {
  const i64 each = std::max<i64>(ctx.recipe.Int("rewards.other.scenario", 100), 0);
  const auto section = player.sections.find("collection");
  std::vector<i64> paid = section != player.sections.end() ? IntsOf(section->second, "SCEN") : std::vector<i64>{};
  const std::size_t before = paid.size();
  for (const Fields* entry : StructsOf(request, "SMRW")) {
    const i64 id = tdf::Int(*entry, "SMID");
    const std::vector<i64> played = IntsOf(*entry, "SMRA");
    for (std::size_t k = 0; k < played.size() && k < 4; ++k) {
      if (played[k] < 0 || id < 0 || id > 100000 || paid.size() >= 1000) continue;
      const i64 key = id * 4 + static_cast<i64>(k);
      if (std::find(paid.begin(), paid.end(), key) == paid.end()) paid.push_back(key);
    }
  }
  const i64 coins = static_cast<i64>(paid.size() - before) * each;
  if (claim && coins) SetField(player.sections["collection"], tdf::Ints("SCEN", paid));
  return coins;
}

Reply SetSpecialReward(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const i64 kind = tdf::Int(request, "RWRD"), parameter = tdf::Int(request, "PARM");
  i64 coins = 0;
  bool give = true;
  switch (kind) {
    case 0x200: {  // coins earned in the other modes: the game keeps what isn't granted for the next time
      const i64 most = std::max<i64>(ctx.recipe.Int("rewards.other.outside_hut_most", 1000), 0);
      coins = std::clamp<i64>(parameter, 0, most);
      break;
    }
    case 0x800:
      TeamReward(ctx, session, player, parameter);
      break;
    case 0x1000:  // PARM 1 only asks whether there is something to claim
      give = parameter == 0;
      coins = ScenarioReward(ctx, player, request, give);
      break;
    default:  // 0x400, last year's team: RET 0, there was none. The others are gifts from the shop
      break;
  }
  if (give && coins > 0) {
    AddCredits(player, coins);
    ctx.Commit(session);
    ctx.Log(LogLevel::kInfo, "HUT: special reward " + std::to_string(kind) + ": " + std::to_string(coins) + " coins");
  }
  return Fields{tdf::I("COIN", coins), tdf::I("RET", 0)};
}

}  // namespace

MatchRecord LoadRecord(const PlayerSave& player) { return Load(player).record; }

Upkeep LoadUpkeep(const Recipe& recipe) {
  const auto games = [&](const char* key) { return static_cast<int>(std::clamp<i64>(recipe.Int(key, 1), 0, 100)); };
  return {recipe.Bool("rewards.upkeep.contracts", false), recipe.Bool("rewards.upkeep.career", false),
          recipe.Bool("rewards.upkeep.injuries", false), recipe.Bool("rewards.upkeep.goalie_fatigue", false),
          games("rewards.upkeep.contract_games"), games("rewards.upkeep.career_games")};
}

void RegisterHutRewards(Dispatcher& d, HutContext& ctx) {
  const auto add = [&](u16 command, const char* name, Reply (*handler)(HutContext&, Session&, const Fields&)) {
    d.Add(kCardHouse, command, std::string("card house ") + name,
          [&ctx, handler](Session& s, const Fields& in) { return handler(ctx, s, in); });
  };
  add(0x12E, "updateCredits", UpdateCredits);
  add(0x131, "playGame", PlayGame);
  add(0x137, "changePlayerInjury", ChangePlayerInjury);
  add(0x19A, "SetSpecialReward", SetSpecialReward);
  add(0x3E8, "matchRegisterStart", RegisterStart);
  add(0x3E9, "matchRegisterFinish", RegisterFinish);
  // The game reads nothing from these two. playedGameReward credits the owner of a downloaded squad.
  d.Add(kCardHouse, 0x12F, "card house completion", [](Session&, const Fields&) { return Reply(); });
  d.Add(kCardHouse, 0x132, "card house playedGameReward", [](Session&, const Fields&) { return Reply(); });
  // EST 0: no team from last year to bring over.
  d.Add(kCardHouse, 0x138, "card house getPersistenceInfo", [](Session&, const Fields&) {
    return Reply(Fields{tdf::I("EST", 0), tdf::I("NMTR", 0), tdf::I("VLUE", 0)});
  });
}

}  // namespace nhllegacy::hut
