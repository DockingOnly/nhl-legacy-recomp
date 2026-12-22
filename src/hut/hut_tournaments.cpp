// The single-player cups: knockouts of 8 or 16 teams against the CPU. The game asks for the
// categories, a category's cups, and the bracket (trnmntEnter, sent on entry and again after every
// match); it draws what it gets, so the whole bracket is made and kept here.
// docs/hut/notes-cups.md says what each member does.

#include "hut_tournaments.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

#include "register.h"

namespace nhllegacy::hut {

namespace {

constexpr u32 kErrNotEnoughCredits = 0x00050864;
constexpr u32 kErrNoTournamentData = 0x00600864;
constexpr u32 kErrNotEligible = 0x00620864;

constexpr i64 kUserTeam = -2;   // in a saved bracket: the player's side
constexpr i64 kUndecided = -1;  // on the wire too: "???"
constexpr std::size_t kMaxBlob = 20000;  // what the game's own buffer holds

// --- the recipe ------------------------------------------------------------------------------

struct Cup {
  std::string key;
  i64 id = 0;
  std::string name;
  i64 category = 1;
  i64 teams = 8;       // 8 or 16: the sizes the game counts rounds for
  i64 difficulty = 1;  // DFLT
  i64 prize = 0;
  i64 fee = 0;
  i64 unlock = 0;  // the cup to win first
  i64 max_player = 0, max_squad = 0, same_team = 0;  // eligibility; 0 = no such rule
  i64 art = 1;
  i64 period = 5;
  std::vector<double> bonus;

  int Rounds() const { return teams == 16 ? 4 : 3; }
};

// The same cups as assets/hut/recipe/tournaments.toml (unit_cups.cpp compares them).
const std::vector<Cup>& BuiltInCups() {
  static const std::vector<Cup> cups = {
      {.key = "pond", .id = 1, .name = "Frozen Pond Cup", .difficulty = 0, .prize = 500},
      {.key = "blades", .id = 2, .name = "Bronze Blades Cup", .prize = 800, .max_player = 64},
      {.key = "skates", .id = 3, .name = "Silver Skates Cup", .prize = 1000, .fee = 100, .max_player = 74},
      {.key = "barn", .id = 4, .name = "Old Barn Cup", .difficulty = 2, .prize = 1500, .fee = 250},
      {.key = "midnight", .id = 5, .name = "Midnight Cup", .difficulty = 3, .prize = 2500, .fee = 400,
       .unlock = 4},
      {.key = "winter", .id = 6, .name = "Long Winter Cup", .category = 2, .teams = 16, .prize = 1500,
       .fee = 250},
      {.key = "hometown", .id = 7, .name = "Hometown Cup", .category = 2, .teams = 16, .difficulty = 2,
       .prize = 2500, .fee = 250, .same_team = 8},
      {.key = "lights", .id = 8, .name = "Northern Lights Cup", .category = 2, .teams = 16,
       .difficulty = 3, .prize = 4000, .fee = 500, .unlock = 6},
  };
  return cups;
}

std::vector<Cup> Cups(const Recipe& recipe) {
  std::vector<Cup> cups = BuiltInCups();
  for (const std::string& key : recipe.Children("tournaments.cups"))
    if (std::none_of(cups.begin(), cups.end(), [&](const Cup& c) { return c.key == key; })) {
      cups.emplace_back();
      cups.back().key = key;
    }
  std::vector<Cup> out;
  for (Cup& c : cups) {
    const std::string at = "tournaments.cups." + c.key + ".";
    if (!recipe.Bool(at + "enabled", true)) continue;
    const auto number = [&](const char* name, i64& value, i64 low, i64 high) {
      value = std::clamp(recipe.Int(at + name, value), low, high);
    };
    number("id", c.id, 0, 0x7FFFFFFF);
    if (c.id <= 0 || std::any_of(out.begin(), out.end(), [&](const Cup& o) { return o.id == c.id; }))
      continue;
    // The game keeps 32 characters of a name.
    c.name = recipe.Str(at + "name", c.name.empty() ? c.key : c.name).substr(0, 32);
    number("category", c.category, 1, 0x7FFFFFFF);
    number("teams", c.teams, 0, 64);
    if (c.teams != 16) c.teams = 8;
    number("difficulty", c.difficulty, 0, 3);
    number("prize", c.prize, 0, 1000000);
    number("fee", c.fee, 0, 1000000);
    number("unlock", c.unlock, 0, 0x7FFFFFFF);
    number("max_player_rating", c.max_player, 0, 99);
    number("max_squad_rating", c.max_squad, 0, 99);
    number("same_team_players", c.same_team, 0, kSquadDressed);
    number("art", c.art, 0, 0x7FFFFFFF);
    // Under 4 the game plays 5.
    c.period = std::clamp<i64>(
        recipe.Int(at + "period_minutes", recipe.Int("tournaments.period_minutes", 5)), 4, 20);
    c.bonus = c.teams == 16 ? recipe.Nums("tournaments.round_bonus_16", {1.0, 1.1, 1.25, 1.5})
                            : recipe.Nums("tournaments.round_bonus_8", {1.0, 1.2, 1.5});
    out.push_back(std::move(c));
  }
  std::sort(out.begin(), out.end(), [](const Cup& a, const Cup& b) { return a.id < b.id; });
  return out;
}

std::optional<Cup> FindCup(const Recipe& recipe, i64 id) {
  for (Cup& c : Cups(recipe))
    if (c.id == id) return c;
  return std::nullopt;
}

// --- what is kept ----------------------------------------------------------------------------

struct Game {
  i64 a = kUndecided, b = kUndecided;  // team ids, or kUserTeam
  i64 score_a = 0, score_b = 0;
  bool overtime = false, played = false;
};

struct Run {
  i64 cup = 0;
  i64 round = 0;
  i64 team = 0;             // the player's team id, as the game last sent it
  bool entered = false;     // the fee is paid and a match may follow
  bool prize_paid = false;  // the final's prize went out before its result came in
  std::vector<Game> games;  // the rounds one after the other; the player is in each round's first
};

struct Record {
  i64 wins = 0;
  bool owed = false;  // won, and the prize not paid yet
};

struct State {
  std::vector<Run> runs;
  std::map<i64, Record> records;
  Fields blobs;  // tournamentSaveData's, one field per TYPE and CLNT

  Run* Find(i64 cup) {
    for (Run& r : runs)
      if (r.cup == cup) return &r;
    return nullptr;
  }
  void Drop(i64 cup) {
    std::erase_if(runs, [&](const Run& r) { return r.cup == cup; });
  }
  i64 Wins(i64 cup) const {
    const auto it = records.find(cup);
    return it == records.end() ? 0 : it->second.wins;
  }
};

std::vector<const Fields*> StructsOf(const Fields& in, tdf::Tag tag) {
  std::vector<const Fields*> out;
  if (const Field* f = tdf::Find(in, tag))
    if (const auto* list = f->value.Get<tdf::ListValue>())
      for (const tdf::Value& v : list->items)
        if (const Fields* s = v.Get<Fields>()) out.push_back(s);
  return out;
}

State Load(PlayerSave& player) {
  State s;
  const Fields& in = player.sections["tournaments"];
  for (const Fields* r : StructsOf(in, "RUNS")) {
    Run run;
    run.cup = tdf::Int(*r, "TID");
    run.round = tdf::Int(*r, "RND");
    run.team = tdf::Int(*r, "TEAM");
    run.entered = tdf::Int(*r, "PAID") != 0;
    run.prize_paid = tdf::Int(*r, "PRZP") != 0;
    for (const Fields* g : StructsOf(*r, "GAMS"))
      run.games.push_back({tdf::Int(*g, "A", kUndecided), tdf::Int(*g, "B", kUndecided),
                           tdf::Int(*g, "SA"), tdf::Int(*g, "SB"), tdf::Int(*g, "OT") != 0,
                           tdf::Int(*g, "DONE") != 0});
    s.runs.push_back(std::move(run));
  }
  for (const Fields* r : StructsOf(in, "RECS"))
    s.records[tdf::Int(*r, "TID")] = {tdf::Int(*r, "WINS"), tdf::Int(*r, "OWED") != 0};
  if (const Field* f = tdf::Find(in, "BLOB"))
    if (const Fields* blobs = f->value.Get<Fields>()) s.blobs = *blobs;
  return s;
}

void Store(PlayerSave& player, const State& s) {
  std::vector<Fields> runs, records;
  for (const Run& r : s.runs) {
    std::vector<Fields> games;
    for (const Game& g : r.games)
      games.push_back({tdf::I("A", g.a), tdf::I("B", g.b), tdf::I("DONE", g.played),
                       tdf::I("OT", g.overtime), tdf::I("SA", g.score_a), tdf::I("SB", g.score_b)});
    runs.push_back({tdf::Structs("GAMS", std::move(games)), tdf::I("PAID", r.entered),
                    tdf::I("PRZP", r.prize_paid), tdf::I("RND", r.round), tdf::I("TEAM", r.team),
                    tdf::I("TID", r.cup)});
  }
  for (const auto& [cup, r] : s.records)
    records.push_back({tdf::I("OWED", r.owed), tdf::I("TID", cup), tdf::I("WINS", r.wins)});
  player.sections["tournaments"] = {tdf::Struct("BLOB", s.blobs),
                                    tdf::Structs("RECS", std::move(records)),
                                    tdf::Structs("RUNS", std::move(runs))};
}

// --- the bracket -----------------------------------------------------------------------------

std::size_t RoundStart(i64 teams, i64 round) {
  i64 start = 0;
  for (i64 games = teams / 2; round > 0; --round, games /= 2) start += games;
  return static_cast<std::size_t>(start);
}

i64 Pick(HutContext& ctx, i64 low, i64 high) {  // both ends included
  return low + static_cast<i64>(ctx.random() % static_cast<u64>(high - low + 1));
}

int TeamRating(const HutContext& ctx, i64 team) {
  if (ctx.catalog)
    for (const CatalogOpponent& o : ctx.catalog->opponents)
      if (o.team == team) return o.squad.rating;
  return 70;
}

// Empty when there is no catalog to take teams from.
std::vector<i64> PickOpponents(HutContext& ctx, std::size_t count, i64 user_team) {
  if (!ctx.catalog) return {};
  std::vector<i64> pool;
  const auto add = [&](i64 team) {
    if (team != user_team && std::find(pool.begin(), pool.end(), team) == pool.end()) pool.push_back(team);
  };
  for (const CatalogOpponent& o : ctx.catalog->opponents) add(o.team);
  if (pool.size() < count)
    for (const CatalogTeam& t : ctx.catalog->teams)
      if (t.league == 0) add(t.index);
  if (pool.empty()) return {};
  for (std::size_t k = pool.size(); k > 1; --k)
    std::swap(pool[k - 1], pool[static_cast<std::size_t>(Pick(ctx, 0, static_cast<i64>(k) - 1))]);
  const std::size_t distinct = pool.size();
  while (pool.size() < count) pool.push_back(pool[pool.size() % distinct]);  // a very small roster
  pool.resize(count);
  return pool;
}

// Plays the round's games that have no result, and puts the winners in the next round.
void FinishRound(HutContext& ctx, const Cup& cup, Run& run) {
  const std::size_t start = RoundStart(cup.teams, run.round);
  const std::size_t count = static_cast<std::size_t>(cup.teams >> (run.round + 1));
  for (std::size_t k = 0; k < count; ++k) {
    Game& g = run.games[start + k];
    if (!g.played) {
      const double edge = TeamRating(ctx, g.b) - TeamRating(ctx, g.a);
      const double chance = 1.0 / (1.0 + std::pow(10.0, edge / 20.0));
      const i64 loser = Pick(ctx, 0, 3);
      const i64 margin = Pick(ctx, 1, 3);
      const bool a_wins = static_cast<double>(Pick(ctx, 0, 9999)) < chance * 10000;
      g.score_a = a_wins ? loser + margin : loser;
      g.score_b = a_wins ? loser : loser + margin;
      g.overtime = margin == 1 && Pick(ctx, 0, 2) == 0;
      g.played = true;
    }
    if (run.round + 1 >= cup.Rounds()) continue;
    Game& next = run.games[start + count + k / 2];
    (k % 2 ? next.b : next.a) = g.score_a > g.score_b ? g.a : g.b;
  }
}

// The run of a cup, if it still fits the cup (a recipe may have changed its size).
Run* RunOf(State& s, const Cup& cup) {
  Run* run = s.Find(cup.id);
  if (!run) return nullptr;
  if (run->games.size() == static_cast<std::size_t>(cup.teams - 1) && run->round >= 0 &&
      run->round < cup.Rounds())
    return run;
  s.Drop(cup.id);
  return nullptr;
}

std::vector<Fields> GameList(const Cup& cup, const Run& run) {
  std::vector<Fields> out;
  const auto team = [&](i64 id) { return id == kUserTeam ? run.team : id; };
  for (const Game& g : run.games)
    out.push_back({tdf::I("ID", static_cast<i64>(out.size()) + 1), tdf::I("OT", g.overtime),
                   tdf::I("SCRA", g.score_a), tdf::I("SCRB", g.score_b), tdf::I("TEMA", team(g.a)),
                   tdf::I("TEMB", team(g.b)), tdf::I("TID", cup.id), tdf::I("TMPL", g.played),
                   tdf::I("USRA", g.a == kUserTeam ? kUserId : 0),
                   tdf::I("USRB", g.b == kUserTeam ? kUserId : 0)});
  return out;
}

// --- the cup list ----------------------------------------------------------------------------

// The lines under the trophy room's eligibility heading: 32 characters each, four fit.
std::vector<std::string> Rules(const Cup& c) {
  std::vector<std::string> out;
  if (c.max_player) out.push_back("Players rated " + std::to_string(c.max_player) + " or less");
  if (c.max_squad) out.push_back("Squad rated " + std::to_string(c.max_squad) + " or less");
  if (c.same_team) out.push_back(std::to_string(c.same_team) + " players from one team");
  if (out.empty()) out.push_back("Open to every squad");
  if (c.fee) out.push_back("Entry fee: " + std::to_string(c.fee) + " coins");
  return out;
}

bool SquadFits(PlayerSave& player, const Cup& c) {
  if (!c.max_player && !c.max_squad && !c.same_team) return true;
  const Squad* squad = player.FindSquad(player.active_squad);
  if (!squad) return false;
  i64 count = 0, total = 0, best = 0, most = 0;
  std::map<int, i64> teams;
  for (std::size_t k = 0; k < kSquadDressed && k < squad->players.size(); ++k) {
    const Card* card = squad->players[k] > 0 ? player.FindCard(squad->players[k]) : nullptr;
    if (!card) continue;
    ++count;
    total += card->rating;
    best = std::max<i64>(best, card->rating);
    most = std::max(most, ++teams[card->team]);
  }
  if (!count) return false;
  return (!c.max_player || best <= c.max_player) && (!c.max_squad || total <= c.max_squad * count) &&
         most >= c.same_team;
}

bool Locked(const Cup& c, const State& s) { return c.unlock && !s.Wins(c.unlock) && !s.Wins(c.id); }

Fields CupInfo(const Cup& c, State& s, i64 now) {
  std::vector<Fields> bonuses, rules;
  for (int round = 0; round < c.Rounds() && round < static_cast<int>(c.bonus.size()); ++round) {
    const double times = std::clamp(c.bonus[static_cast<std::size_t>(round)], 0.0, 30.0);
    bonuses.push_back({tdf::I("BNUS", std::lround(times * 1000)), tdf::I("ID", round + 1),
                       tdf::I("NMGM", round + 1)});
  }
  for (const std::string& line : Rules(c))
    rules.push_back({tdf::I("PID", static_cast<i64>(rules.size()) + 1), tdf::S("PNME", line)});
  const Run* run = RunOf(s, c);
  return {tdf::I("ASET", c.art),
          tdf::I("DFLT", c.difficulty),
          tdf::I("DTST", now),  // shown as a plain date; the cups have no end, so today's
          tdf::I("LOCK", Locked(c, s)),
          tdf::I("NGMS", c.teams - 1),
          tdf::I("PLEN", c.period),
          tdf::I("PRGS", run && (run->entered || run->round > 0)),
          tdf::I("PRPK", 0),
          tdf::I("PRZE", c.prize),
          tdf::Structs("TBNS", std::move(bonuses)),
          tdf::I("TGT", 0),  // against the CPU; 1 is matchmaking
          tdf::I("TID", c.id),
          tdf::S("TIMG", ""),
          tdf::S("TNME", c.name),
          tdf::Structs("TPRS", std::move(rules)),
          tdf::I("TWON", s.Wins(c.id) > 0),
          tdf::I("TYPE", 0)};  // anything else, and the game never sees an 8-team cup won
}

}  // namespace

// --- a match ---------------------------------------------------------------------------------

void TournamentMatchFinished(HutContext& ctx, const Session& session, const Fields& request) {
  const auto cup = FindCup(ctx.recipe, tdf::Int(request, "TRID"));
  const i64 stat = tdf::Int(request, "STAT");  // 1 the player quit, 2 played, 3 not counted
  if (!cup || stat == 3) return;
  PlayerSave& player = ctx.Player(session);
  State s = Load(player);
  Run* run = RunOf(s, *cup);
  if (!run) {
    ctx.Log(LogLevel::kWarning,
            "hut: a match of cup " + std::to_string(cup->id) + ", which has no run");
    return;
  }
  const bool quit = stat == 1 || tdf::Int(request, "QUIT") || tdf::Int(request, "QTSF");
  if (quit && !ctx.recipe.Bool("tournaments.quit_ends_run", false)) return;
  if (quit || !tdf::Int(request, "UWNG")) {
    s.Drop(cup->id);
    Store(player, s);
    return;
  }

  Game& g = run->games[RoundStart(cup->teams, run->round)];
  const i64 one = tdf::Int(request, "SCHO"), two = tdf::Int(request, "SCAW");
  g.score_a = std::max({one, two, i64{1}});
  g.score_b = std::min({one, two, g.score_a - 1});
  g.overtime = tdf::Int(request, "OT") != 0;
  g.played = true;
  if (run->round + 1 >= cup->Rounds() || tdf::Int(request, "UWNT")) {
    Record& record = s.records[cup->id];
    ++record.wins;
    if (!run->prize_paid) record.owed = true;
    s.Drop(cup->id);
  } else {
    FinishRound(ctx, *cup, *run);
    ++run->round;
  }
  Store(player, s);
}

TournamentPrize TakeTournamentPrize(HutContext& ctx, const Session& session, const Fields& request) {
  TournamentPrize out;
  if (tdf::Int(request, "STAT") != 2 || tdf::Int(request, "PGMR") != 3) return out;
  const auto cup = FindCup(ctx.recipe, tdf::Int(request, "TID"));
  if (!cup) return out;
  out.claimed = cup->prize;
  PlayerSave& player = ctx.Player(session);
  State s = Load(player);
  // The result (matchRegisterFinish) may come before or after this; either way the prize goes
  // out once.
  if (const auto it = s.records.find(cup->id); it != s.records.end() && it->second.owed) {
    it->second.owed = false;
  } else {
    Run* run = RunOf(s, *cup);
    if (!run || run->prize_paid || run->round + 1 < cup->Rounds()) return out;
    run->prize_paid = true;
  }
  out.granted = cup->prize;
  Store(player, s);
  return out;
}

// --- the commands ----------------------------------------------------------------------------

void RegisterHutTournaments(Dispatcher& d, HutContext& ctx) {
  constexpr u16 kCardHouse = 0x864;

  d.Add(kCardHouse, 0x391, "trnmntCategories", [&ctx](Session&, const Fields&) {
    const auto cups = Cups(ctx.recipe);
    std::map<i64, std::string> names = {{1, "8-Team Cups"}, {2, "16-Team Cups"}};
    for (const std::string& key : ctx.recipe.Children("tournaments.categories")) {
      const std::string at = "tournaments.categories." + key + ".";
      if (const i64 id = ctx.recipe.Int(at + "id", 0); id > 0) names[id] = ctx.recipe.Str(at + "name", key);
    }
    std::vector<Fields> out;
    for (const auto& [id, name] : names)
      if (std::any_of(cups.begin(), cups.end(), [&, id = id](const Cup& c) { return c.category == id; }))
        out.push_back({tdf::S("DESC", name.substr(0, 128)), tdf::I("ID", id),
                       tdf::S("NAME", name.substr(0, 128))});
    return Reply({tdf::Structs("TCTS", std::move(out))});
  });

  d.Add(kCardHouse, 0x38A, "trnmntsList", [&ctx](Session& session, const Fields& request) {
    auto cups = Cups(ctx.recipe);
    const i64 category = tdf::Int(request, "TYPE");
    std::erase_if(cups, [&](const Cup& c) { return c.category != category; });
    const i64 total = static_cast<i64>(cups.size());
    const i64 size = std::clamp<i64>(tdf::Int(request, "NUMT", 8), 1, 8);  // 8 a page is the game's most
    const i64 page = std::clamp<i64>(tdf::Int(request, "PAGE"), 0, 1000);
    State s = Load(ctx.Player(session));
    std::vector<Fields> out;
    for (i64 k = page * size; k < (page + 1) * size && k < total; ++k)
      out.push_back(CupInfo(cups[static_cast<std::size_t>(k)], s, ctx.now()));
    return Reply({tdf::Structs("TNLT", std::move(out)), tdf::I("TTAL", total)});
  });

  // Entry, and the bracket's refresh: the same request comes again after every match.
  d.Add(kCardHouse, 0x392, "trnmntEnter", [&ctx](Session& session, const Fields& request) {
    const auto cup = FindCup(ctx.recipe, tdf::Int(request, "TID"));
    if (!cup) return Reply::Error(kErrNoTournamentData);
    PlayerSave& player = ctx.Player(session);
    State s = Load(player);
    if (Locked(*cup, s)) return Reply::Error(kErrNotEligible);
    const i64 team = tdf::Int(request, "TMID");
    Run* run = RunOf(s, *cup);
    const bool changed = !run || run->team != team;
    if (!run) {
      if (player.credits < cup->fee) return Reply::Error(kErrNotEnoughCredits);
      const auto opponents = PickOpponents(ctx, static_cast<std::size_t>(cup->teams - 1), team);
      if (opponents.empty()) return Reply::Error(kErrNoTournamentData);
      Run fresh;
      fresh.cup = cup->id;
      fresh.games.resize(static_cast<std::size_t>(cup->teams - 1));
      fresh.games[0].a = kUserTeam;
      for (std::size_t k = 0; k < opponents.size(); ++k) {
        Game& g = fresh.games[(k + 1) / 2];
        (k % 2 ? g.a : g.b) = opponents[k];
      }
      s.runs.push_back(std::move(fresh));
      run = &s.runs.back();
    }
    run->team = team;
    Fields reply = {tdf::Structs("TNGL", GameList(*cup, *run)), tdf::I("TPGS", run->round)};
    if (changed) {
      Store(player, s);
      ctx.Commit(session);
    }
    return Reply(std::move(reply));
  });

  // Sent from the lineup screen before each match. The first time, it takes the fee: the bracket
  // can be looked at for nothing.
  d.Add(kCardHouse, 0x38C, "trnmntEligibility", [&ctx](Session& session, const Fields& request) {
    const i64 id = tdf::Int(request, "TID");
    const auto cup = FindCup(ctx.recipe, id);
    PlayerSave& player = ctx.Player(session);
    bool fits = cup && SquadFits(player, *cup);
    if (fits) {
      State s = Load(player);
      if (Run* run = RunOf(s, *cup); run && !run->entered) {
        fits = player.credits >= cup->fee;
        if (fits) {
          if (cup->fee) {
            player.credits -= cup->fee;
            ++player.version_general;
          }
          run->entered = true;
          Store(player, s);
          ctx.Commit(session);
        }
      }
    }
    return Reply({tdf::I("ELBL", fits), tdf::I("TID", id)});
  });

  // On every visit to HUT's menu; an empty reply is enough there.
  d.Add(kCardHouse, 0x394, "trnmntsUpcoming", [](Session&, const Fields&) { return Reply(); });

  // The offline saves: a blob the server only keeps.
  const auto blob_tag = [](const Fields& request) {
    return tdf::Tag::Make("B" + std::to_string(tdf::Int(request, "TYPE") & 7) +
                          std::to_string(tdf::Int(request, "CLNT") & 7));
  };
  d.Add(kCardHouse, 0x387, "tournamentSaveData", [&ctx, blob_tag](Session& session, const Fields& request) {
    const Field* data = tdf::Find(request, "DATA");
    const tdf::Blob* blob = data ? data->value.Get<tdf::Blob>() : nullptr;
    if (blob && blob->size() <= kMaxBlob) {
      PlayerSave& player = ctx.Player(session);
      State s = Load(player);
      const tdf::Tag tag = blob_tag(request);
      std::erase_if(s.blobs, [&](const Field& f) { return f.tag == tag; });
      Field kept = tdf::B("DATA", *blob);
      kept.tag = tag;
      s.blobs.push_back(std::move(kept));
      Store(player, s);
      ctx.Commit(session);
    }
    return Reply();
  });
  d.Add(kCardHouse, 0x388, "tournamentLoadData", [&ctx, blob_tag](Session& session, const Fields& request) {
    const State s = Load(ctx.Player(session));
    const Field* kept = tdf::Find(s.blobs, blob_tag(request));
    const tdf::Blob* blob = kept ? kept->value.Get<tdf::Blob>() : nullptr;
    return Reply({tdf::B("DATA", blob ? *blob : tdf::Blob{})});
  });

  // Nothing in the game was found to send the rest; each says what is true and no more.
  d.Add(kCardHouse, 0x385, "tournamentList", [&ctx](Session&, const Fields&) {
    return Reply({tdf::I("TNOW", ctx.now()), tdf::Structs("TRNS", {})});
  });
  d.Add(kCardHouse, 0x38B, "trnmntDetails", [&ctx](Session&, const Fields& request) {
    const auto cup = FindCup(ctx.recipe, tdf::Int(request, "TID"));
    if (!cup) return Reply::Error(kErrNoTournamentData);
    return Reply({tdf::I("ASID", cup->art), tdf::I("DFLT", cup->difficulty), tdf::S("NAME", cup->name),
                  tdf::I("NGMS", cup->teams - 1), tdf::I("PRTM", cup->period), tdf::I("PRZE", cup->prize),
                  tdf::I("TID", cup->id)});
  });
  d.Add(kCardHouse, 0x38D, "trnmntGames", [&ctx](Session& session, const Fields& request) {
    const auto cup = FindCup(ctx.recipe, tdf::Int(request, "TID"));
    State s = Load(ctx.Player(session));
    const Run* run = cup ? RunOf(s, *cup) : nullptr;
    std::vector<Fields> brackets;
    if (run) brackets.push_back({tdf::Structs("TRGL", GameList(*cup, *run))});
    return Reply({tdf::Structs("TAGM", std::move(brackets))});
  });
  d.Add(kCardHouse, 0x390, "trnmntStatus", [&ctx](Session& session, const Fields& request) {
    const auto cup = FindCup(ctx.recipe, tdf::Int(request, "TID"));
    State s = Load(ctx.Player(session));
    const Run* run = cup ? RunOf(s, *cup) : nullptr;
    const i64 wins = cup ? s.Wins(cup->id) : 0;
    return Reply({tdf::I("TPGS", run ? run->round : 0), tdf::I("TSTS", run ? 1 : wins ? 3 : 0),
                  tdf::I("TWON", wins > 0)});
  });
}

}  // namespace nhllegacy::hut
