// What the tests of the session, squad, card and reward replies share.

#pragma once

#include <algorithm>
#include <cstdio>
#include <deque>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "fixtures.h"
#include "replies.h"

namespace hut_test {

using namespace nhllegacy::hut;

// The whole server, with a player it knows: a card of everyone, or none, and no daily reward to
// change the coins.
struct Replies : Fixture {
  explicit Replies(bool with_cards = true) {
    ctx.recipe.SetList("store.daily.coins", {"0"});
    RegisterAll(d, ctx);
    SignIn();
    Player().created = kNow;
    Player().credits = 1000;
    SetField(Player().gamer_info, tdf::S("NAME", "Test Team"));
    SetField(Player().gamer_info, tdf::S("TMAB", "TST"));
    if (with_cards) GiveEveryCard();
  }
  // The reply lives as long as the fixture, so a test may hold on to a part of it.
  const Reply& Send(u16 command, Fields request = {}) {
    return replies.emplace_back(Call(kCardHouse, command, std::move(request)));
  }
  std::deque<Reply> replies;
  Squad& MakeSquad() {
    EnsureActiveSquad(ctx, Player());
    return *Player().FindSquad(Player().active_squad);
  }
  // A card that isn't a player, in the collection.
  Card& AddItem(int sub, std::vector<int> stats = {}) {
    Card c;
    c.sub = sub;
    c.dbid = 5000 + sub;
    c.deck = kDeckStickerBook;
    for (std::size_t k = 0; k < stats.size() && k < 5; ++k) c.stats[k] = stats[k];
    return Player().AddCard(c);
  }
};

inline i64 Num(const Fields& fields, tdf::Tag tag, i64 fallback = -999) { return tdf::Int(fields, tag, fallback); }
inline const Fields& Sub(const Fields& fields, tdf::Tag tag) {
  static const Fields none;
  const Field* f = tdf::Find(fields, tag);
  const Fields* s = f ? f->value.Get<Fields>() : nullptr;
  return s ? *s : none;
}
// One of a list's numbers; -999 past its end.
inline i64 At(const std::vector<i64>& list, std::size_t n) { return n < list.size() ? list[n] : -999; }
inline std::vector<i64> Cids(const Fields& reply, tdf::Tag tag) {
  std::vector<i64> out;
  for (const Fields* card : StructsOf(reply, tag)) out.push_back(tdf::Int(*card, "CID"));
  return out;
}

}  // namespace hut_test
