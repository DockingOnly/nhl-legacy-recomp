#include <ctime>

#include "hut_auction.h"
#include "unit_replies.h"

using namespace hut_test;

TEST(replies_every_command_of_ours_is_there) {
  Fixture f;
  RegisterHutSession(f.d, f.ctx);
  RegisterHutSquads(f.d, f.ctx);
  RegisterHutCards(f.d, f.ctx);
  RegisterHutRewards(f.d, f.ctx);
  for (const int command : {0x65, 0x66, 0x67, 0x68, 0x6A, 0x12D, 0x12E, 0x12F, 0x130, 0x131, 0x132, 0x133, 0x137, 0x138,
                            0x192, 0x193, 0x194, 0x195, 0x196, 0x197, 0x198, 0x199, 0x19A, 0x19B, 0x2C3, 0x2C4, 0x2C5,
                            0x2C6, 0x2C7, 0x2C8, 0x2C9, 0x320, 0x321, 0x322, 0x323, 0x330, 0x3E8, 0x3E9, 0x3EA})
    CHECK_MSG(f.d.Has(kCardHouse, static_cast<u16>(command)), std::to_string(command));
}

TEST(replies_empty_requests_never_drop_the_connection) {
  for (const bool cards : {false, true})
    for (int command = 0x60; command < 0x400; ++command) {
      Replies f(cards);
      if (!f.d.Has(kCardHouse, static_cast<u16>(command))) continue;
      const u32 code = f.Send(static_cast<u16>(command)).error >> 16;
      for (const u32 bad : {0x4001u, 0x4005u, 0x8004u, 0x8006u, 0x800Eu, 0x012Cu})
        CHECK_MSG(code != bad, std::to_string(command));
    }
}

TEST(replies_login) {
  Replies f;
  const Reply& r = f.Send(0x65);
  CHECK_EQ(r.error, 0u);
  CHECK_EQ(tdf::Str(r.fields, "NAME"), f.session.gamertag);
  CHECK_EQ(Num(r.fields, "TNOW"), kNow);
  CHECK_EQ(Num(r.fields, "BNUS"), i64{0});
  CHECK_EQ(Num(r.fields, "TRBS"), i64{1});
  CHECK_EQ(Num(r.fields, "UID"), kUserId);

  SetField(f.Player().sections["store"], tdf::I("COND", 3));
  SetField(f.Player().sections["store"], tdf::I("DAY", kNow / 86400));
  SetField(f.Player().sections["store"], tdf::I("DLRW", 1));
  const Reply& again = f.Send(0x65);
  CHECK_EQ(Num(again.fields, "COND"), i64{3});
  CHECK_EQ(Num(again.fields, "DLRW"), i64{1});
}

TEST(replies_login_waits_for_a_save_that_cannot_be_read) {
  Replies f(false);
  f.Player() = PlayerSave{};
  f.save.ready = false;
  CHECK_EQ(f.Send(0x65).error >> 16, kErrBusy >> 16);  // any error the game has no name for lets it in
  CHECK_EQ(f.Player().created, i64{0});  // no new team in its place
  CHECK(f.Player().cards.empty() && f.Player().squads.empty());
  CHECK_EQ(f.save.commits, 0);
  f.save.ready = true;
  CHECK_EQ(f.Send(0x65).error, 0u);
  CHECK(!f.Player().cards.empty());
}

TEST(replies_a_squad_is_there_before_any_card) {
  Replies f;
  CHECK(f.Player().squads.empty());
  f.Send(0x65);
  CHECK_EQ(f.Player().squads.size(), std::size_t{1});
  CHECK(f.Player().active_squad > 0);
}

TEST(replies_gamer_info_comes_back_word_for_word) {
  Replies f;
  std::string flags(99, '0');
  flags[98] = '1';
  const Fields info = {tdf::S("LOGU", flags), tdf::S("NAME", "Another"), tdf::I("PLYW", 3), tdf::S("TMAB", "ANO")};
  const int before = f.save.commits;
  CHECK_EQ(f.Send(0x67, {tdf::Struct("INFO", info)}).error, 0u);
  CHECK_EQ(f.save.commits, before + 1);
  const Reply& r = f.Send(0x68);
  CHECK_EQ(tdf::Dump(Sub(r.fields, "INFO")), tdf::Dump(info));
  const Reply& user = f.Send(0x330);
  CHECK_EQ(tdf::Str(user.fields, "TMNM"), std::string("Another"));
  CHECK_EQ(tdf::Str(user.fields, "TMAB"), std::string("ANO"));
  f.Send(0x67);  // without INFO nothing is lost
  CHECK_EQ(tdf::Str(f.Player().gamer_info, "NAME"), std::string("Another"));
}

TEST(replies_no_name_is_not_a_new_name) {
  // The game saves NAME and TMAB back as empty as it got them.
  Replies f;
  f.Send(0x67, {tdf::Struct("INFO", {tdf::S("NAME", ""), tdf::I("PLYW", 4), tdf::S("TMAB", "")})});
  Fields info = Sub(f.Send(0x68).fields, "INFO");
  CHECK_EQ(tdf::Str(info, "NAME"), std::string("Test Team"));
  CHECK_EQ(tdf::Str(info, "TMAB"), std::string("TST"));
  CHECK_EQ(Num(info, "PLYW"), i64{4});
  // Nobody ever had one: the scoreboard still gets a name.
  f.Player().gamer_info.clear();
  info = Sub(f.Send(0x68).fields, "INFO");
  CHECK(!tdf::Str(info, "NAME").empty() && tdf::Str(info, "NAME").size() <= 13);
  CHECK_EQ(tdf::Str(info, "TMAB").size(), std::size_t{3});
  CHECK(!tdf::Str(f.Send(0x330).fields, "TMNM").empty());
  f.ctx.recipe.Set("store.new_player.ask_name", "true");
  CHECK_EQ(f.Send(0x68).error, 0x00010000u);
}

TEST(replies_deck_info_piles) {
  Replies f;
  auto& cards = f.Player().cards;
  for (int k = 0; k < 45; ++k) cards[k].deck = k % 2 ? kDeckUnassigned : kDeckNone;
  for (int k = 45; k < 48; ++k) cards[k].deck = kDeckEscrow;
  for (const int k : {0, 45}) {  // two who aren't in the roster
    cards[k].dbid = 99999 + k;
    cards[k].strings = {"Nobody", "Here"};
    cards[k].available = false;
  }
  Card copy = cards[1];  // another of a waiting card's player, in the collection
  copy.deck = kDeckStickerBook;
  const i64 waiting_one = cards[1].cid, owned = f.Player().AddCard(copy).cid;

  const Reply& r = f.Send(0x12D);
  CHECK_EQ(r.error, 0u);
  const auto waiting = Cids(r.fields, "UCDL");
  CHECK_EQ(waiting.size(), std::size_t{40});
  CHECK(!waiting.empty() && waiting.front() == waiting_one);
  CHECK_EQ(Cids(r.fields, "ECDL").size(), std::size_t{2});
  CHECK_EQ(Num(r.fields, "ECNT"), i64{2});
  CHECK_EQ(Num(Sub(r.fields, "GEN"), "CRED"), i64{1000});
  const auto pairs = StructsOf(r.fields, "DUPU");
  CHECK_EQ(pairs.size(), std::size_t{1});
  if (!pairs.empty()) CHECK_EQ(Num(*pairs[0], "DCID"), owned);
  CHECK_EQ(Num(Sub(r.fields, "VER"), "VGEN"), f.Player().version_general);
  // Every time, not only when something changed.
  CHECK_EQ(Cids(f.Send(0x12D).fields, "ECDL").size(), std::size_t{2});
}

TEST(replies_deck_info_career) {
  Replies f;
  f.Player().sections["matches"] = {tdf::I("GAME", 9), tdf::I("WON", 5), tdf::I("LOST", 3), tdf::I("OTL", 1), tdf::I("WSTR", 2)};
  const auto stat = IntsOf(Sub(f.Send(0x12D).fields, "GEN"), "STAT");
  CHECK_EQ(stat.size(), std::size_t{15});
  if (stat.size() != 15) return;
  CHECK_EQ(stat[3], i64{9});
  CHECK_EQ(stat[5], i64{2});
  // HUT's menu writes "EST." from this as it gets it: the day on the player's own clock.
  const std::time_t created = kNow, date = stat[7];
  std::tm local{}, sent{};
  CHECK(!localtime_s(&local, &created) && !gmtime_s(&sent, &date));
  CHECK_EQ(sent.tm_mday, local.tm_mday);
  CHECK_EQ(sent.tm_hour, local.tm_hour);
  CHECK_EQ(stat[8], i64{5});
  CHECK_EQ(stat[9], i64{3});
  CHECK_EQ(stat[10], i64{1});
}

TEST(replies_config) {
  Replies f;
  auto table = IntsOf(f.Send(0x6A).fields, "CFGL");
  CHECK_EQ(table.size(), std::size_t{144});
  if (table.size() != 144) return;
  CHECK(table[27] > 0 && table[28] > 0);  // finishing pays
  CHECK(table[29] > 0 && table[43] < 0);  // goals for, goals against
  for (int k = 82; k <= 86; ++k) CHECK(table[k] > 0);
  CHECK_EQ(table[125], i64{100});  // the goalie picked is the one who plays
  CHECK_EQ(table[97], i64{0});     // nobody gets hurt
  CHECK_EQ(table[129], i64{0});
  std::vector<i64> auction(144, 0);
  AddAuctionConfig(f.ctx.recipe, auction);
  for (int k = 52; k < 80; ++k) CHECK_EQ(table[k], auction[k]);

  f.ctx.recipe.Set("rewards.coins.goals.each", "77");
  f.ctx.recipe.Set("rewards.config.143", "31");
  f.ctx.recipe.Set("rewards.config.60", "7200");  // over the auction house's too
  f.ctx.recipe.Set("rewards.upkeep.injuries", "true");
  f.ctx.recipe.Set("rewards.upkeep.goalie_fatigue", "true");
  table = IntsOf(f.Send(0x6A).fields, "CFGL");
  CHECK_EQ(table[29], i64{77});
  CHECK_EQ(table[143], i64{31});
  CHECK_EQ(table[60], i64{7200});
  CHECK(table[97] > 0);
  CHECK(table[126] > 0 && table[127] > 0 && table[129] > 0);
}

TEST(replies_reliability_staff_logout) {
  Replies f;
  const Reply& r = f.Send(0x3EA);
  CHECK_EQ(Num(r.fields, "REL"), i64{100});
  CHECK_EQ(Num(r.fields, "DISC"), i64{0});
  CHECK_EQ(Num(r.fields, "OID"), kUserId);
  CHECK_EQ(f.Send(0x198).error, 0u);
  CHECK_EQ(f.Send(0x66).error, 0u);
}

TEST(replies_recipe_file_says_what_the_code_does) {
  // rewards.toml holds the code's own defaults, so the file and no file play the same.
  std::string text;
  if (std::FILE* in = std::fopen(HUT_REPO_ROOT "/assets/hut/recipe/rewards.toml", "rb")) {
    char buffer[4096];
    for (std::size_t n; (n = std::fread(buffer, 1, sizeof buffer, in)) > 0;) text.append(buffer, n);
    std::fclose(in);
  }
  CHECK(!text.empty());
  Replies plain, with_file;
  CHECK_EQ(AddRecipeToml(with_file.ctx.recipe, "rewards", text), std::string());
  CHECK_EQ(with_file.ctx.recipe.Int("rewards.coins.finish.each", -1), i64{220});
  CHECK(with_file.ctx.recipe.Num("rewards.coins.scale", 0) == 1.0);
  CHECK_EQ(with_file.ctx.recipe.Int("rewards.coins.most_per_match", 7), i64{0});
  const Upkeep a = LoadUpkeep(plain.ctx.recipe), b = LoadUpkeep(with_file.ctx.recipe);
  CHECK(!a.contracts && !a.career && !a.injuries && !a.goalie_fatigue);
  CHECK(!b.contracts && !b.career && !b.injuries && !b.goalie_fatigue);
  CHECK_EQ(a.contract_games, b.contract_games);
  CHECK_EQ(a.career_games, b.career_games);
  const auto same = [&](u16 command, const Fields& request = {}) {
    CHECK_EQ(tdf::Dump(plain.Send(command, request).fields), tdf::Dump(with_file.Send(command, request).fields));
  };
  same(0x6A);
  same(0x3EA);
  // The numbers behind the switches agree too.
  for (Replies* f : {&plain, &with_file}) {
    f->ctx.recipe.Set("rewards.upkeep.injuries", "true");
    f->ctx.recipe.Set("rewards.upkeep.goalie_fatigue", "true");
  }
  same(0x6A);
  same(0x19A, {tdf::I("RWRD", 0x200), tdf::I("PARM", 5000)});
  same(0x19A, {tdf::I("RWRD", 0x1000), tdf::I("PARM", 0),
               tdf::Structs("SMRW", {{tdf::I("SMID", 1), tdf::Ints("SMRA", {0, -1, -1, -1})}})});
  same(0x320, {tdf::I("CONT", 4)});
  same(0x19A, {tdf::I("RWRD", 0x800), tdf::I("PARM", 1)});
}
