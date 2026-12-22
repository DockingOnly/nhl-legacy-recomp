#include "cards.h"

namespace nhllegacy::hut {

using tdf::Type;
using tdf::Value;

int CardLevel(int rating) { return rating <= 64 ? 1 : rating <= 74 ? 2 : 3; }

Fields CardFields(const Card& c, i64 uid) {
  std::vector<Value> boosts;
  for (const auto& [id, value] : c.boosts)
    boosts.push_back(Fields{tdf::I("ABVL", value), tdf::I("ATID", id)});
  const auto five = [](const std::array<int, 5>& a) { return std::vector<i64>(a.begin(), a.end()); };
  // A player card with no level has no art, and HUT's entry ends on "An Error has occurred"
  // (docs/hut/slice.md, runs a1 and a2).
  const int level = c.level || !c.IsPlayer() ? c.level : CardLevel(c.rating);
  return {
      tdf::List("AIAT", Type::Struct, std::move(boosts)),
      tdf::Ints("ATTR", five(c.attributes)),
      tdf::I("CAID", c.totw),
      tdf::I("CDST", c.state),
      tdf::I("CDTP", c.deck),
      tdf::I("CID", c.cid),
      tdf::I("CTCY", c.captaincy),
      tdf::I("DBID", c.dbid),
      tdf::I("FORM", c.form),
      tdf::I("FREE", c.free),
      tdf::I("FTNS", c.career),
      tdf::I("GRAD", level),
      tdf::I("INJG", c.injury_games),
      tdf::I("INJT", c.injury_type),
      tdf::I("JERS", c.jersey),
      tdf::I("MORL", c.training_slots),
      tdf::I("OWNR", c.owners),
      tdf::I("POSI", c.position),
      tdf::I("PRIC", c.price),
      tdf::I("PTID", c.original_team),
      tdf::I("RARE", c.rare),
      tdf::I("RTNG", c.rating),
      tdf::I("SCAP", c.salary),
      tdf::Ints("STAT", five(c.stats)),
      tdf::Strings("STRD", c.strings),
      tdf::I("SUB", c.sub),
      tdf::I("TIME", c.issued),
      tdf::I("TMID", c.team),
      tdf::I("TRDR", c.training_duration),
      tdf::Ints("TRNG", five(c.training)),
      tdf::I("TRUD", c.training_used),
      tdf::I("UID", uid),
      tdf::I("USRE", c.contract),
  };
}

Field CardList(tdf::Tag tag, const std::vector<const Card*>& cards, i64 uid) {
  std::vector<Fields> out;
  out.reserve(cards.size());
  for (const Card* c : cards) out.push_back(CardFields(*c, uid));
  return tdf::Structs(tag, std::move(out));
}

void UpdateCard(Card& c, const Fields& data) {
  const auto number = [&](tdf::Tag tag, auto& member) {
    const Field* f = tdf::Find(data, tag);
    if (const i64* v = f ? f->value.Get<i64>() : nullptr)
      member = static_cast<std::remove_reference_t<decltype(member)>>(*v);
  };
  const auto five = [&](tdf::Tag tag, std::array<int, 5>& member) {
    const Field* f = tdf::Find(data, tag);
    const auto* list = f ? f->value.Get<tdf::ListValue>() : nullptr;
    if (!list) return;
    for (std::size_t k = 0; k < member.size() && k < list->items.size(); ++k)
      if (const i64* v = list->items[k].Get<i64>()) member[k] = static_cast<int>(*v);
  };
  number("DBID", c.dbid);
  number("CDTP", c.deck);
  number("SUB", c.sub);
  number("POSI", c.position);
  number("RTNG", c.rating);
  number("GRAD", c.level);
  number("RARE", c.rare);
  number("FREE", c.free);
  number("CAID", c.totw);
  number("TMID", c.team);
  number("PTID", c.original_team);
  number("JERS", c.jersey);
  number("CTCY", c.captaincy);
  number("USRE", c.contract);
  number("FTNS", c.career);
  number("INJT", c.injury_type);
  number("INJG", c.injury_games);
  number("FORM", c.form);
  number("MORL", c.training_slots);
  number("TRUD", c.training_used);
  number("TRDR", c.training_duration);
  number("CDST", c.state);
  number("PRIC", c.price);
  number("SCAP", c.salary);
  number("OWNR", c.owners);
  number("TIME", c.issued);
  five("ATTR", c.attributes);
  five("STAT", c.stats);
  five("TRNG", c.training);
  if (const Field* f = tdf::Find(data, "STRD"))
    if (const auto* list = f->value.Get<tdf::ListValue>(); list && !list->items.empty()) {
      c.strings.clear();
      for (const Value& v : list->items)
        if (const auto* text = v.Get<std::string>()) c.strings.push_back(*text);
    }
  if (const Field* f = tdf::Find(data, "AIAT"))
    if (const auto* list = f->value.Get<tdf::ListValue>()) {
      c.boosts.clear();
      for (const Value& v : list->items)
        if (const auto* pair = v.Get<Fields>())
          c.boosts.emplace_back(static_cast<int>(tdf::Int(*pair, "ATID")),
                                static_cast<int>(tdf::Int(*pair, "ABVL")));
    }
}

}  // namespace nhllegacy::hut
