// The replies that aren't HUT's: login, config, settings, and what nothing answers.
// The goldens (--replay) hold them byte for byte; these cover what the goldens don't.

#include <algorithm>

#include "check.h"
#include "fixtures.h"

using namespace nhllegacy::hut;
using hut_test::Fixture;

namespace {

struct Core : Fixture {
  Core() {
    RegisterRedirector(d, ctx);
    RegisterUtil(d, ctx);
    RegisterAuth(d, ctx);
    RegisterOsdk(d, ctx);
    RegisterUnserved(d, ctx);
  }
  Reply Login(i64 xuid, const char* gamertag) {
    return Call(blaze::kAuthentication, 0xAA, {tdf::S("GTAG", gamertag), tdf::I("XUID", xuid)});
  }
  std::map<std::string, std::string> Config(const char* section) {
    return TextMap(Call(blaze::kUtil, 0x1, {tdf::S("CFID", section)}), "CONF");
  }
  std::string RosterVersion() { return Config("OSDK_ROSTER")["CRC"]; }
  static std::map<std::string, std::string> TextMap(const Reply& r, tdf::Tag tag) {
    std::map<std::string, std::string> out;
    const Field* f = tdf::Find(r.fields, tag);
    const auto* map = f ? f->value.Get<tdf::MapValue>() : nullptr;
    CHECK(map != nullptr);
    for (std::size_t k = 0; map && k + 1 < map->items.size(); k += 2)
      out[*map->items[k].Get<std::string>()] = *map->items[k + 1].Get<std::string>();
    return out;
  }
  static const Fields& Sub(const Fields& fields, tdf::Tag tag) {
    static const Fields none;
    const Field* f = tdf::Find(fields, tag);
    const Fields* s = f ? f->value.Get<Fields>() : nullptr;
    CHECK(s != nullptr);
    return s ? *s : none;
  }
  static std::size_t Count(const Fields& fields, tdf::Tag tag) {
    const Field* f = tdf::Find(fields, tag);
    const auto* l = f ? f->value.Get<tdf::ListValue>() : nullptr;
    CHECK(l != nullptr);
    return l ? l->items.size() : 0;
  }
};

}  // namespace

TEST(core_redirector_names_blazes_real_port) {
  Core f;
  f.ctx.blaze_port = 53817;
  const Reply r = f.Call(blaze::kRedirector, 0x1);
  CHECK_EQ(r.error, 0u);
  const Field* address = tdf::Find(r.fields, "ADDR");
  const auto* u = address ? address->value.Get<tdf::UnionValue>() : nullptr;
  CHECK(u && u->member == 0 && u->inner.size() == 1);
  if (!u || u->inner.empty()) return;
  const Fields* value = u->inner[0].value.Get<Fields>();
  CHECK(value != nullptr);
  if (!value) return;
  CHECK_EQ(tdf::Str(*value, "HOST"), std::string("127.0.0.1"));
  CHECK_EQ(tdf::Int(*value, "IP"), i64{0x7F000001});
  CHECK_EQ(tdf::Int(*value, "PORT"), i64{53817});
  CHECK_EQ(tdf::Int(r.fields, "SECU", -1), i64{0});
}

TEST(core_pre_auth_and_post_auth) {
  Core f;
  const Reply pre = f.Call(blaze::kUtil, 0x7);
  CHECK_EQ(tdf::Str(pre.fields, "INST"), std::string("nhl-2016-xbl2"));
  CHECK_EQ(Core::Count(pre.fields, "CIDS"), std::size_t{30});
  const Reply post = f.Call(blaze::kUtil, 0x8);
  CHECK_EQ(post.error, 0u);
  CHECK_EQ(post.fields.size(), std::size_t{4});
  CHECK_EQ(tdf::Int(Core::Sub(post.fields, "TELE"), "LOC"), i64{0x656E5553});
}

TEST(core_ping_is_the_clock) {
  Core f;
  f.now = 1234567;
  CHECK_EQ(tdf::Int(f.Call(blaze::kUtil, 0x2).fields, "STIM"), i64{1234567});
}

TEST(core_config_is_the_discs_until_the_game_publishes) {
  Core f;
  CHECK_EQ(f.RosterVersion(), std::string("34MbVi3Cn22f0H2Y7K2fSUql4BtuKH2v7P3A2uNP5t48SYOI1S1Tv3"));
  auto crcs = f.Config("OSDK_CUSTOM_DATA");
  CHECK_EQ(crcs.size(), std::size_t{2});
  CHECK_EQ(crcs["OSDK_CUSTOMDATAFILE_CRC_1"], std::string("16906773452154923379"));
  CHECK_EQ(crcs["OSDK_CUSTOMDATAFILE_CRC_4"], std::string("2011949121255525806"));

  f.game.SetRosterVersion("23qADY3C");
  f.game.SetTunerCrc(1, 18446744073709551615u);
  f.game.SetTunerCrc(2, 0);  // no such file
  CHECK_EQ(f.RosterVersion(), std::string("23qADY3C"));
  crcs = f.Config("OSDK_CUSTOM_DATA");
  CHECK_EQ(crcs.size(), std::size_t{2});
  CHECK_EQ(crcs["OSDK_CUSTOMDATAFILE_CRC_1"], std::string("18446744073709551615"));
  CHECK_EQ(crcs["OSDK_CUSTOMDATAFILE_CRC_4"], std::string("2011949121255525806"));

  CHECK_EQ(f.Config("OSDK_CORE").size(), std::size_t{0});
}

TEST(core_login_sets_the_session_and_notifies) {
  Core f;
  const Reply r = f.Login(hut_test::kXuid, "Gordie");
  CHECK_EQ(f.session.xuid, hut_test::kXuid);
  CHECK_EQ(f.session.gamertag, std::string("Gordie"));
  const Fields& persona = Core::Sub(Core::Sub(r.fields, "SESS"), "PDTL");
  CHECK_EQ(tdf::Str(persona, "DSNM"), std::string("Gordie"));
  CHECK_EQ(tdf::Int(persona, "XREF"), hut_test::kXuid);
  CHECK_EQ(tdf::Int(persona, "LAST"), hut_test::kNow);
  std::vector<int> order;
  for (const auto& n : f.notifications) {
    CHECK_EQ(n.header.component, blaze::kUserSessions);
    CHECK_EQ(n.header.type, blaze::kNotify);
    order.push_back(n.header.command);
  }
  CHECK(order == (std::vector<int>{0x8, 0x2, 0x5, 0x1}));

  f.Login(5, "");
  CHECK_EQ(f.session.gamertag, std::string("Player"));
}

TEST(core_user_settings_are_kept_per_player) {
  Core f;
  f.Login(1, "One");
  CHECK_EQ(tdf::Str(f.Call(blaze::kUtil, 0xA, {tdf::S("KEY", "cust")}).fields, "DATA", "?"), std::string());
  const Reply saved = f.Call(blaze::kUtil, 0xB, {tdf::S("DATA", "abc"), tdf::S("KEY", "cust")});
  CHECK_EQ(saved.error, 0u);
  CHECK(saved.fields.empty());
  CHECK_EQ(f.save.commits, 1);  // on disk before the reply
  const Reply loaded = f.Call(blaze::kUtil, 0xA, {tdf::S("KEY", "cust")});
  CHECK_EQ(tdf::Str(loaded.fields, "DATA"), std::string("abc"));
  CHECK_EQ(tdf::Str(loaded.fields, "KEY"), std::string("cust"));
  f.Call(blaze::kUtil, 0xB, {tdf::S("DATA", "x"), tdf::S("KEY", "a")});
  const auto all = Core::TextMap(f.Call(blaze::kUtil, 0xC), "SMAP");
  CHECK(all == (std::map<std::string, std::string>{{"FirstTimeFlag", "0"}, {"a", "x"}, {"cust", "abc"}}));
  CHECK_EQ(f.save.Player(1).settings.size(), std::size_t{2});  // the default isn't saved

  f.Login(2, "Two");  // the XUID is the save's key
  CHECK_EQ(Core::TextMap(f.Call(blaze::kUtil, 0xC), "SMAP").size(), std::size_t{1});
  CHECK_EQ(tdf::Str(f.Call(blaze::kUtil, 0xA, {tdf::S("KEY", "FirstTimeFlag")}).fields, "DATA"), std::string("0"));
  f.Login(1, "Renamed");
  f.Call(blaze::kUtil, 0xB, {tdf::S("DATA", "1"), tdf::S("KEY", "FirstTimeFlag")});
  CHECK_EQ(Core::TextMap(f.Call(blaze::kUtil, 0xC), "SMAP")["FirstTimeFlag"] == "1", true);
}

TEST(core_osdk_settings_and_messages) {
  Core f;
  CHECK_EQ(Core::Count(f.Call(blaze::kOsdkSettings, 0x1).fields, "LSIN"), std::size_t{5});
  CHECK_EQ(Core::Count(f.Call(blaze::kOsdkSettings, 0x2).fields, "LGRP"), std::size_t{6});
  // The game shows the first message without looking whether there is one.
  CHECK_EQ(Core::Count(f.Call(blaze::kDynamicMessaging, 0x1, {tdf::S("MODE", "MAINMENU")}).fields, "MSGS"),
           std::size_t{1});
  CHECK_EQ(tdf::Int(f.Call(blaze::kDynamicMessaging, 0x2).fields, "CMRI"), i64{600});
}

TEST(core_known_commands_get_an_empty_reply) {
  Core f;
  const std::pair<int, int> empty[] = {{0x1, 0x1E},   {0x7, 0x3},     {0x7, 0xF},    {0x9, 0x5},
                                       {0xA, 0x1},    {0xF, 0x2},     {0x15, 0xA},   {0x19, 0x6},
                                       {0x7802, 0x8}, {0x7802, 0x14}, {0x8CB, 0x70}, {0x8DC, 0x3}};
  for (const auto& [component, command] : empty) {
    const Reply r = f.Call(static_cast<u16>(component), static_cast<u16>(command));
    CHECK_EQ(r.error, 0u);
    CHECK(r.fields.empty());
  }
  CHECK(f.log.empty());
}

TEST(core_a_reply_that_cannot_be_encoded_is_an_error) {
  Core f;
  f.d.Add(0x1234, 1, "bad", [](Session& s, const Fields&) -> Reply {
    s.Notify(1, 1, {});
    return Fields{Field{"NAME", tdf::Type::String, tdf::Value(5)}};
  });
  CHECK_EQ(f.Call(0x1234, 1).error, kErrComponentNotFound);
  CHECK(f.notifications.empty());
  CHECK_EQ(f.log.size(), std::size_t{1});
}

TEST(core_everything_else_gets_an_error) {
  Core f;
  // Sports Cups and Seasons (their empty replies crashed), a served component's other command, a
  // component nobody knows.
  const std::pair<int, int> unknown[] = {{0x815, 0x1}, {0x816, 0x3}, {0x9, 0x6}, {0x1, 0x46}, {0x8D1, 0x1},
                                         {0x7802, 0x9}, {0x1234, 0x1}};
  for (const auto& [component, command] : unknown)
    CHECK_EQ(f.Call(static_cast<u16>(component), static_cast<u16>(command)).error, kErrComponentNotFound);
  const std::size_t lines = f.log.size();
  CHECK_EQ(lines, std::size(unknown));
  f.Call(0x815, 0x1);  // one line per command
  CHECK_EQ(f.log.size(), lines);
}
