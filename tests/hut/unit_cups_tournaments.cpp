// The single-player cups (hut_tournaments.cpp), through the dispatcher as the game asks.

#include <fstream>
#include <iterator>
#include <set>

#include "check.h"
#include "fixtures.h"
#include "hut_tournaments.h"

using namespace nhllegacy::hut;
using hut_test::Fixture;

namespace {

constexpr u16 kHut = 0x864;
constexpr i64 kPond = 1, kBlades = 2, kSkates = 3, kBarn = 4, kMidnight = 5, kWinter = 6, kHometown = 7;
constexpr i64 kMyTeam = 44;  // not a team of the test catalog

std::vector<Fields> ListOf(const Fields& in, tdf::Tag tag) {
  std::vector<Fields> out;
  if (const Field* f = tdf::Find(in, tag))
    if (const auto* list = f->value.Get<tdf::ListValue>())
      for (const tdf::Value& v : list->items) out.push_back(*v.Get<Fields>());
  return out;
}

struct Cups : Fixture {
  Cups() {
    SignIn();
    RegisterHutTournaments(d, ctx);
    Player().credits = 1000;
  }
  Reply Enter(i64 cup) { return Call(kHut, 0x392, {tdf::I("TID", cup), tdf::I("TMID", kMyTeam), tdf::I("UID", kUserId)}); }
  bool Eligible(i64 cup) {
    return tdf::Int(Call(kHut, 0x38C, {tdf::I("TID", cup), tdf::I("UID", kUserId)}).fields, "ELBL") != 0;
  }
  Fields Info(i64 category, i64 cup) {
    const Reply r = Call(kHut, 0x38A, {tdf::I("NUMT", 8), tdf::I("PAGE", 0), tdf::I("TYPE", category), tdf::I("UID", kUserId)});
    for (const Fields& c : ListOf(r.fields, "TNLT"))
      if (tdf::Int(c, "TID") == cup) return c;
    return {};
  }
  // The match's two reports, in the order the game sends them; the coins the prize added.
  i64 Play(i64 cup, bool win, bool cup_won, i64 stat = 2) {
    const TournamentPrize prize = TakeTournamentPrize(
        ctx, session, {tdf::I("CRED", 300), tdf::I("PGMR", cup_won ? 3 : win ? 1 : 2), tdf::I("STAT", 2),
                       tdf::I("TID", win ? cup : 0)});
    Player().credits += prize.granted;
    TournamentMatchFinished(ctx, session, Finish(cup, win, cup_won, stat));
    return prize.granted;
  }
  static Fields Finish(i64 cup, bool win, bool cup_won, i64 stat = 2) {
    return {tdf::I("SCAW", win ? 2 : 5), tdf::I("SCHO", 4), tdf::I("STAT", stat), tdf::I("TRID", cup),
            tdf::I("UWNG", win), tdf::I("UWNT", cup_won)};
  }
};

// The bracket must be one the game can read: the right length, the player in the first game of each
// round up to the current one and nowhere else, everything decided up to it and nothing after.
void CheckBracket(const Reply& r, int teams, int round) {
  CHECK_EQ(r.error, 0u);
  CHECK_EQ(tdf::Int(r.fields, "TPGS"), i64{round});
  const auto games = ListOf(r.fields, "TNGL");
  CHECK_EQ(games.size(), static_cast<std::size_t>(teams - 1));
  std::size_t at = 0;
  for (int n = 0, count = teams / 2; count > 0; ++n, count /= 2) {
    for (int k = 0; k < count; ++k, ++at) {
      const Fields& g = games[at];
      CHECK_EQ(tdf::Int(g, "ID"), static_cast<i64>(at) + 1);
      CHECK_EQ(tdf::Int(g, "USRA"), n <= round && k == 0 ? kUserId : 0);
      CHECK_EQ(tdf::Int(g, "USRB"), i64{0});
      CHECK_EQ(tdf::Int(g, "TMPL") != 0, n < round);
      CHECK_EQ(tdf::Int(g, "TEMA") >= 0, n <= round);
      CHECK_EQ(tdf::Int(g, "TEMB") >= 0, n <= round);
      if (n <= round && k == 0) CHECK_EQ(tdf::Int(g, "TEMA"), kMyTeam);
      if (n < round) CHECK(tdf::Int(g, "SCRA") != tdf::Int(g, "SCRB"));
      if (n > 0 && n <= round) {  // both sides won the game they came from
        const std::size_t before = at - k - 2 * count + 2 * k;
        for (int side = 0; side < 2; ++side) {
          const Fields& from = games[before + side];
          const bool a = tdf::Int(from, "SCRA") > tdf::Int(from, "SCRB");
          CHECK_EQ(side ? tdf::Int(g, "TEMB") : tdf::Int(g, "TEMA"), a ? tdf::Int(from, "TEMA") : tdf::Int(from, "TEMB"));
        }
      }
    }
  }
}

}  // namespace

TEST(cups_lists) {
  Cups f;
  const auto categories = ListOf(f.Call(kHut, 0x391).fields, "TCTS");
  CHECK_EQ(categories.size(), std::size_t{2});
  std::set<i64> ids;
  for (const Fields& c : categories) {
    const Reply r = f.Call(kHut, 0x38A, {tdf::I("NUMT", 8), tdf::I("TYPE", tdf::Int(c, "ID"))});
    const auto cups = ListOf(r.fields, "TNLT");
    CHECK(!cups.empty() && cups.size() <= 8);
    CHECK_EQ(tdf::Int(r.fields, "TTAL"), static_cast<i64>(cups.size()));
    for (const Fields& cup : cups) {
      ids.insert(tdf::Int(cup, "TID"));
      CHECK(tdf::Int(cup, "NGMS") == 7 || tdf::Int(cup, "NGMS") == 15);
      CHECK_EQ(tdf::Int(cup, "TYPE"), i64{0});
      CHECK_EQ(tdf::Int(cup, "TGT", -1), i64{0});
      CHECK(tdf::Int(cup, "PLEN") >= 4);
      const std::string name = tdf::Str(cup, "TNME");
      CHECK(!name.empty() && name.size() <= 32);
      const auto rules = ListOf(cup, "TPRS");
      CHECK(!rules.empty() && rules.size() <= 4);
      for (const Fields& rule : rules) CHECK(tdf::Str(rule, "PNME").size() <= 32);
      CHECK_EQ(ListOf(cup, "TBNS").size(), std::size_t{tdf::Int(cup, "NGMS") == 7 ? 3u : 4u});
    }
  }
  CHECK_EQ(ids.size(), std::size_t{8});
  CHECK(ListOf(f.Call(kHut, 0x38A, {tdf::I("PAGE", 1), tdf::I("TYPE", 1)}).fields, "TNLT").empty());
  CHECK(ListOf(f.Call(kHut, 0x38A, {tdf::I("PAGE", -5), tdf::I("NUMT", 900), tdf::I("TYPE", 99)}).fields, "TNLT").empty());
}

TEST(cups_play_a_whole_8_team_cup) {
  Cups f;
  CheckBracket(f.Enter(kPond), 8, 0);
  CHECK_EQ(tdf::Int(f.Info(1, kPond), "PRGS"), i64{0});
  CHECK(f.Eligible(kPond));
  CHECK_EQ(tdf::Int(f.Info(1, kPond), "PRGS"), i64{1});
  CHECK_EQ(f.Play(kPond, true, false), i64{0});
  CheckBracket(f.Enter(kPond), 8, 1);
  CHECK_EQ(f.Play(kPond, true, false), i64{0});
  CheckBracket(f.Enter(kPond), 8, 2);
  CHECK_EQ(f.Play(kPond, true, true), i64{500});
  CHECK_EQ(f.Player().credits, i64{1500});
  // A second report of the same win pays nothing.
  CHECK_EQ(f.Play(kPond, true, true), i64{0});
  CHECK_EQ(tdf::Int(f.Info(1, kPond), "TWON"), i64{1});
  CHECK_EQ(tdf::Int(f.Info(1, kPond), "PRGS"), i64{0});
  CHECK_EQ(tdf::Int(f.Call(kHut, 0x390, {tdf::I("TID", kPond)}).fields, "TSTS"), i64{3});
  // It can be played again, for the prize again.
  CheckBracket(f.Enter(kPond), 8, 0);
  for (int k = 0; k < 3; ++k) CHECK_EQ(f.Play(kPond, true, k == 2), i64{k == 2 ? 500 : 0});
}

TEST(cups_play_a_whole_16_team_cup) {
  Cups f;
  for (int round = 0; round < 4; ++round) {
    CheckBracket(f.Enter(kWinter), 16, round);
    CHECK(f.Eligible(kWinter));
    CHECK_EQ(f.Player().credits, i64{750});  // the fee, once
    CHECK_EQ(f.Play(kWinter, true, round == 3), i64{round == 3 ? 1500 : 0});
  }
  CHECK_EQ(f.Player().credits, i64{2250});
}

TEST(cups_prize_once_when_the_result_comes_first) {
  Cups f;
  f.Enter(kPond);
  f.Play(kPond, true, false);
  f.Play(kPond, true, false);
  TournamentMatchFinished(f.ctx, f.session, Cups::Finish(kPond, true, true));
  const Fields won = {tdf::I("PGMR", 3), tdf::I("STAT", 2), tdf::I("TID", kPond)};
  const TournamentPrize first = TakeTournamentPrize(f.ctx, f.session, won);
  CHECK_EQ(first.granted, i64{500});
  const TournamentPrize again = TakeTournamentPrize(f.ctx, f.session, won);
  CHECK_EQ(again.claimed, i64{500});
  CHECK_EQ(again.granted, i64{0});
}

TEST(cups_prize_needs_the_final) {
  Cups f;
  const Fields won = {tdf::I("PGMR", 3), tdf::I("STAT", 2), tdf::I("TID", kPond)};
  CHECK_EQ(TakeTournamentPrize(f.ctx, f.session, won).granted, i64{0});
  f.Enter(kPond);
  CHECK_EQ(TakeTournamentPrize(f.ctx, f.session, won).granted, i64{0});
  // A match outside the cups, and a kickoff.
  CHECK_EQ(TakeTournamentPrize(f.ctx, f.session, {tdf::I("PGMR", 1), tdf::I("STAT", 2)}).claimed, i64{0});
  CHECK_EQ(TakeTournamentPrize(f.ctx, f.session, {tdf::I("STAT", 1), tdf::I("TID", kPond)}).claimed, i64{0});
}

TEST(cups_a_loss_ends_the_run) {
  Cups f;
  f.Enter(kPond);
  f.Play(kPond, true, false);
  f.Play(kPond, false, false);
  CHECK_EQ(tdf::Int(f.Info(1, kPond), "PRGS"), i64{0});
  CheckBracket(f.Enter(kPond), 8, 0);
}

TEST(cups_a_quit_or_uncounted_match_is_played_again) {
  Cups f;
  f.Enter(kPond);
  f.Play(kPond, true, false);
  const std::string before = tdf::Dump(f.Enter(kPond).fields);
  TournamentMatchFinished(f.ctx, f.session, Cups::Finish(kPond, false, false, 1));
  TournamentMatchFinished(f.ctx, f.session, {tdf::I("STAT", 3), tdf::I("TRID", 0)});
  TournamentMatchFinished(f.ctx, f.session, {tdf::I("STAT", 2), tdf::I("TRID", 0), tdf::I("UWNG", 1)});
  CHECK_EQ(tdf::Dump(f.Enter(kPond).fields), before);
  // The recipe can make a quit the end of the run: the way to abandon a cup.
  f.ctx.recipe.Set("tournaments.quit_ends_run", "true");
  TournamentMatchFinished(f.ctx, f.session, Cups::Finish(kPond, false, false, 1));
  CheckBracket(f.Enter(kPond), 8, 0);
}

TEST(cups_entering_again_changes_nothing) {
  Cups f;
  const std::string first = tdf::Dump(f.Enter(kPond).fields);
  const int commits = f.save.commits;
  CHECK_EQ(tdf::Dump(f.Enter(kPond).fields), first);
  CHECK_EQ(f.save.commits, commits);
  // Two cups side by side keep their own places.
  f.Enter(kWinter);
  f.Play(kPond, true, false);
  CheckBracket(f.Enter(kWinter), 16, 0);
  CheckBracket(f.Enter(kPond), 8, 1);
}

TEST(cups_progress_survives_the_save) {
  Cups f;
  f.Enter(kPond);
  f.Eligible(kPond);
  f.Play(kPond, true, false);
  const std::string before = tdf::Dump(f.Enter(kPond).fields);
  auto& section = f.Player().sections["tournaments"];
  auto read = tdf::Decode(tdf::Encode(section));
  CHECK_MSG(read.ok(), read.error());
  Cups g;
  g.Player().sections["tournaments"] = *read;
  CHECK_EQ(tdf::Dump(g.Enter(kPond).fields), before);
}

TEST(cups_fees_and_locks) {
  Cups f;
  f.Player().credits = 240;
  CHECK_EQ(f.Enter(kBarn).error, 0x00050000u);  // the fee is 250
  f.Player().credits = 250;
  CHECK_EQ(f.Enter(kBarn).error, 0u);
  CHECK_EQ(f.Player().credits, i64{250});  // looking is free
  f.Player().credits = 249;
  CHECK(!f.Eligible(kBarn));
  CHECK_EQ(f.Player().credits, i64{249});
  f.Player().credits = 250;
  const i64 version = f.Player().version_general;
  CHECK(f.Eligible(kBarn));
  CHECK_EQ(f.Player().credits, i64{0});
  CHECK(f.Player().version_general > version);
  CHECK(f.Eligible(kBarn));  // paid
  CHECK_EQ(f.Player().credits, i64{0});

  CHECK_EQ(tdf::Int(f.Info(1, kMidnight), "LOCK"), i64{1});
  CHECK_EQ(f.Enter(kMidnight).error, 0x00620000u);
  for (int k = 0; k < 3; ++k) f.Play(kBarn, true, k == 2);
  CHECK_EQ(tdf::Int(f.Info(1, kMidnight), "LOCK"), i64{0});
  CHECK_EQ(f.Enter(kMidnight).error, 0u);
}

TEST(cups_eligibility_rules) {
  Cups f;
  f.GiveEveryCard();
  PlayerSave& p = f.Player();
  const auto use = [&](auto keep) {
    std::vector<Card> cards;
    for (const Card& c : p.cards)
      if (keep(c)) cards.push_back(c);
    p.squads = {BuildSquad(cards)};
    p.squads[0].id = p.active_squad = 1;
  };
  CHECK(!f.Eligible(kSkates));  // no squad
  CHECK(f.Eligible(kPond));     // no rule
  use([](const Card&) { return true; });
  CHECK(!f.Eligible(kSkates));
  CHECK(!f.Eligible(kBlades));
  CHECK(f.Eligible(kHometown));
  use([](const Card& c) { return c.rating <= 74; });
  CHECK(f.Eligible(kSkates));
  CHECK(!f.Eligible(kBlades));
  use([](const Card& c) { return c.rating <= 64; });
  CHECK(f.Eligible(kBlades));
  f.ctx.recipe.Set("tournaments.cups.pond.max_squad_rating", "56");
  CHECK(!f.Eligible(kPond));
  CHECK(!f.Eligible(999));
}

TEST(cups_bad_requests) {
  Cups f;
  CHECK_EQ(f.Enter(999).error, 0x00600000u);
  CHECK_EQ(f.Call(kHut, 0x392).error, 0x00600000u);
  f.ctx.catalog = nullptr;  // before the roster is known
  CHECK_EQ(f.Enter(kPond).error, 0x00600000u);
  TournamentMatchFinished(f.ctx, f.session, Cups::Finish(kPond, true, true));  // no run
  CHECK_EQ(tdf::Int(f.Info(1, kPond), "TWON"), i64{0});
}

TEST(cups_a_recipe_that_changes_a_cups_size_starts_it_again) {
  Cups f;
  f.Enter(kPond);
  f.Play(kPond, true, false);
  f.ctx.recipe.Set("tournaments.cups.pond.teams", "16");
  CheckBracket(f.Enter(kPond), 16, 0);
}

TEST(cups_offline_blobs) {
  Cups f;
  const auto load = [&](i64 client) {
    const Reply r = f.Call(kHut, 0x388, {tdf::I("CLNT", client), tdf::I("TYPE", 0)});
    CHECK_EQ(r.error, 0u);
    const Field* data = tdf::Find(r.fields, "DATA");
    return data ? *data->value.Get<tdf::Blob>() : tdf::Blob{9};
  };
  CHECK(load(0).empty());
  f.Call(kHut, 0x387, {tdf::I("CLNT", 0), tdf::B("DATA", {1, 2, 3}), tdf::I("TYPE", 0)});
  f.Call(kHut, 0x387, {tdf::I("CLNT", 1), tdf::B("DATA", {4}), tdf::I("TYPE", 0)});
  f.Call(kHut, 0x387, {tdf::I("CLNT", 0), tdf::B("DATA", {5, 6}), tdf::I("TYPE", 0)});
  f.Call(kHut, 0x387, {tdf::I("CLNT", 1), tdf::B("DATA", tdf::Blob(20001)), tdf::I("TYPE", 0)});
  CHECK(load(0) == (tdf::Blob{5, 6}));
  CHECK(load(1) == (tdf::Blob{4}));
}

TEST(cups_every_command_answers) {
  Cups f;
  f.Enter(kPond);
  for (u16 command : {0x385, 0x387, 0x388, 0x38A, 0x38C, 0x38D, 0x390, 0x391, 0x394}) {
    CHECK(f.d.Has(kHut, command));
    CHECK_EQ(f.Call(kHut, command).error, 0u);
  }
  CHECK_EQ(tdf::Str(f.Call(kHut, 0x38B, {tdf::I("TID", kPond)}).fields, "NAME"), std::string("Frozen Pond Cup"));
  const auto brackets = ListOf(f.Call(kHut, 0x38D, {tdf::I("TID", kPond)}).fields, "TAGM");
  CHECK_EQ(brackets.size(), std::size_t{1});
  CHECK_EQ(ListOf(brackets[0], "TRGL").size(), std::size_t{7});
  CHECK(f.Call(kHut, 0x394, {tdf::I("NUMT", 1)}).fields.empty());
}

// The recipe file and the numbers in the code say the same.
TEST(cups_recipe_file) {
  std::ifstream file(HUT_REPO_ROOT "/assets/hut/recipe/tournaments.toml", std::ios::binary);
  const std::string text{std::istreambuf_iterator<char>(file), {}};
  CHECK(!text.empty());
  Cups with, without;
  const std::string error = AddRecipeToml(with.ctx.recipe, "tournaments", text);
  if (error.ends_with("isn't written yet")) return;  // the catalog lane's stand-in
  CHECK_EQ(error, std::string());
  CHECK_EQ(with.ctx.recipe.Children("tournaments.cups").size(), std::size_t{8});
  CHECK_EQ(tdf::Dump(with.Call(kHut, 0x391).fields), tdf::Dump(without.Call(kHut, 0x391).fields));
  for (i64 category : {1, 2}) {
    const Fields list = {tdf::I("NUMT", 8), tdf::I("TYPE", category)};
    CHECK_EQ(tdf::Dump(with.Call(kHut, 0x38A, list).fields), tdf::Dump(without.Call(kHut, 0x38A, list).fields));
  }
}
