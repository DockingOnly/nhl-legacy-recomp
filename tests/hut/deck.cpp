#include "deck.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>

#include "catalog.h"
#include "squad.h"

namespace hut_test {

using namespace nhllegacy::hut;

namespace {

// Objects, lists, whole numbers and plain text: all a deck holds.
struct Json {
  i64 number = 0;
  std::string text;
  std::vector<Json> items;
  std::map<std::string, Json> members;

  const Json& operator[](const std::string& key) const {
    static const Json kNone;
    const auto it = members.find(key);
    return it == members.end() ? kNone : it->second;
  }
};

struct Parser {
  const std::string& in;
  std::size_t at = 0;

  char Next() {
    while (at < in.size() && std::isspace(static_cast<unsigned char>(in[at]))) ++at;
    return at < in.size() ? in[at] : '\0';
  }
  std::string Text() {
    const std::size_t start = ++at;
    at = std::min(in.find('"', at), in.size());
    return in.substr(start, at++ - start);
  }
  Json Value() {
    Json v;
    const char c = Next();
    if (c == '"') {
      v.text = Text();
    } else if (c == '[' || c == '{') {
      ++at;
      for (char n = Next(); n != ']' && n != '}' && n != '\0'; n = Next()) {
        if (n == ',') {
          ++at;
        } else if (c == '[') {
          v.items.push_back(Value());
        } else {
          const std::string key = Text();
          if (Next() == ':') ++at;
          v.members[key] = Value();
        }
      }
      ++at;
    } else {
      const std::size_t start = at;
      while (at < in.size() && (std::isdigit(static_cast<unsigned char>(in[at])) || in[at] == '-')) ++at;
      if (at == start) at = in.size();  // not a deck
      else v.number = std::atoll(in.substr(start, at - start).c_str());
    }
    return v;
  }
};

CatalogCard Player(const Json& j) {
  CatalogCard c;
  c.dbid = static_cast<i32>(j["DBID"].number);
  c.position = static_cast<int>(j["POSI"].number);
  c.rating = static_cast<int>(j["RTNG"].number);
  c.level = CardLevel(c.rating);
  c.team = static_cast<int>(j["TMID"].number);
  c.jersey = static_cast<int>(j["JERS"].number);
  for (std::size_t k = 0; k < 5 && k < j["ATTR"].items.size(); ++k)
    c.attributes[k] = static_cast<int>(j["ATTR"].items[k].number);
  if (j["STRD"].items.size() == 2) {
    c.first_name = j["STRD"].items[0].text;
    c.last_name = j["STRD"].items[1].text;
  }
  return c;
}

void Jerseys(CatalogOpponent& o, const Json& pair) {
  if (pair.items.size() != 2) return;
  o.jersey_home = static_cast<int>(pair.items[0].number);
  o.jersey_away = static_cast<int>(pair.items[1].number);
}

}  // namespace

bool LoadDeck(const std::string& path, Fixture& f) {
  std::ifstream in(path, std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(in)), {});
  if (text.empty()) return false;
  const Json deck = Parser{text}.Value();

  auto catalog = std::make_shared<Catalog>();
  catalog->roster_version = "deck";
  PlayerSave& fresh = f.save.fresh;
  fresh.created = kNow;  // not a new player: no starter cards
  f.ctx.recipe.SetList("store.daily.coins", {"0"});
  for (const Json& j : deck["cards"].items) {
    catalog->cards.push_back(Player(j));
    Card c = MakeCard(catalog->cards.back(), f.ctx.recipe, 0);
    c.deck = kDeckStickerBook;
    c.contract = static_cast<int>(j["USRE"].number);
    c.career = static_cast<int>(j["FTNS"].number);
    fresh.AddCard(c);
  }

  // The player's own team is there for its kits: it has no players, so it is never an opponent.
  CatalogOpponent own;
  own.team = static_cast<int>(deck["team"]["index"].number);
  Jerseys(own, deck["team"]["jerseys"]);
  const Json& other = deck["opponent"];
  CatalogOpponent opponent;
  opponent.name = other["name"].text;
  opponent.abbreviation = other["abbr"].text;
  Jerseys(opponent, other["jerseys"]);
  Squad& squad = opponent.squad;
  squad.id = 101;
  squad.players.clear();
  squad.lines.assign(kSquadLines, kNoCard);
  std::vector<Card> cards;
  for (const bool goalies : {false, true})
    for (const Json& j : other["cards"].items) {
      if ((j["POSI"].number == kGoalie) != goalies) continue;
      for (const Json& slot : j["slots"].items)
        if (const int at = LineSlot(slot.text); at >= 0) squad.lines[at] = static_cast<i64>(cards.size());
      catalog->cards.push_back(Player(j));
      opponent.cards.push_back(static_cast<int>(catalog->cards.size()) - 1);
      opponent.team = catalog->cards.back().team;
      cards.push_back(MakeCard(catalog->cards.back(), f.ctx.recipe, 0));
      squad.players.push_back(static_cast<i64>(cards.size()));
    }
  std::vector<const Card*> dressed;
  for (const Card& c : cards) dressed.push_back(&c);
  RateSquad(squad, dressed);
  if (deck["team"]["jerseys"].items.size() == 2) catalog->opponents.push_back(own);
  if (!cards.empty()) catalog->opponents.push_back(opponent);
  f.ctx.catalog = std::move(catalog);
  return true;
}

}  // namespace hut_test
