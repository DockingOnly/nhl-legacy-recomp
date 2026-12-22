// The player's squads, and the CPU opponents that SquadSearch offers.
//
// The game keeps a squad's players by their place, so a reply never closes a gap: 0-17 are
// skaters, 18 and 19 the goalies, and an empty place goes out as a card with id 0.

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

#include "club_items.h"
#include "hut_auction.h"
#include "replies.h"

namespace nhllegacy::hut {

namespace {

constexpr i64 kMaxSquads = 19;      // ids 1 to 19: the game has 20 places and 0 means a new one
constexpr std::size_t kNameMax = 64;
constexpr i64 kMaxOpponentSquad = 127;      // a signed 8 bits in the game
constexpr i64 kOpponentFirstCard = 900001;  // far over any card id of the player's

bool HasPlayers(const Squad& squad) {
  return std::any_of(squad.players.begin(), squad.players.end(), [](i64 cid) { return cid > 0; });
}

// Can stand in a squad: it isn't in the trade pile.
bool CanPlay(const Card& c) { return c.available && c.IsPlayer() && c.deck != kDeckEscrow; }

i64 FreeSquadId(const PlayerSave& player) {
  for (i64 id = 1; id <= kMaxSquads; ++id)
    if (std::none_of(player.squads.begin(), player.squads.end(), [&](const Squad& s) { return s.id == id; }))
      return id;
  return 0;
}

// The ids come back cut to 8 bits.
Squad* OwnSquad(PlayerSave& player, i64 id) {
  for (Squad& s : player.squads)
    if ((s.id & 0xFF) == (id & 0xFF)) return &s;
  return nullptr;
}

void Rate(Squad& squad, PlayerSave& player) {
  std::vector<const Card*> dressed;
  for (int n = 0; n < kSquadDressed; ++n)
    if (const Card* c = squad.players[n] > 0 ? player.FindCard(squad.players[n]) : nullptr) dressed.push_back(c);
  RateSquad(squad, dressed);
}

// The squad as it can go out now. Someone who can't play (his player isn't in the roster, or the
// auction house has him) keeps his place in the save, and the best card left stands in for him.
Squad Playable(const Squad& saved, PlayerSave& player) {
  Squad squad = saved;
  squad.players.resize(kSquadPlayers, 0);
  bool changed = false;
  for (int n = 0; n < kSquadPlayers; ++n) {
    i64& place = squad.players[n];
    if (place <= 0) continue;
    const Card* card = player.FindCard(place);
    if (card && CanPlay(*card)) continue;
    changed = true;
    place = 0;
    if (n >= kSquadDressed) continue;
    const int position = card && card->IsPlayer() ? card->position : n < kSquadSkaters ? kCenter : kGoalie;
    const Card* best = nullptr;
    const auto better = [&](const Card& c) {
      if (!best) return true;
      const bool fits = c.position == position, best_fits = best->position == position;
      return fits != best_fits ? fits : c.rating > best->rating;
    };
    for (const Card& c : player.cards) {
      if (!CanPlay(c) || Unplaced(c) || (c.position == kGoalie) != (position == kGoalie)) continue;
      if (std::find(saved.players.begin(), saved.players.end(), c.cid) != saved.players.end()) continue;
      if (std::find(squad.players.begin(), squad.players.end(), c.cid) != squad.players.end()) continue;
      if (better(c)) best = &c;
    }
    if (best) place = best->cid;
  }
  ArrangeSquad(squad, [&](i64 cid) { return player.FindCard(cid); });
  if (changed || (squad.rating == 0 && HasPlayers(squad))) Rate(squad, player);
  return squad;
}

Fields SquadFields(const Squad& saved, PlayerSave& player) {
  static const Card kNobody;
  const Squad squad = Playable(saved, player);
  std::vector<const Card*> players;
  for (const i64 cid : squad.players) players.push_back(cid > 0 ? player.FindCard(cid) : &kNobody);
  while (!players.empty() && players.back() == &kNobody) players.pop_back();
  return {
      tdf::I("CHEM", squad.chemistry), tdf::I("FORM", squad.formation), tdf::Ints("LINE", squad.lines),
      tdf::S("NAME", squad.name),      CardList("PLRS", players, kUserId), tdf::I("RDEF", squad.defense),
      tdf::I("RGK", squad.goalie),     tdf::I("ROFF", squad.offense),   tdf::I("RTNG", squad.rating),
      tdf::I("SQID", squad.id),        tdf::I("UID", kUserId),
  };
}

Reply SquadList(HutContext& ctx, Session& session) {
  PlayerSave& player = ctx.Player(session);
  if (EnsureActiveSquad(ctx, player)) ctx.Commit(session);
  std::vector<Fields> squads;
  for (const Squad& s : player.squads)
    squads.push_back({tdf::I("CHEM", s.chemistry), tdf::I("FORM", s.formation), tdf::I("RTNG", s.rating),
                      tdf::I("SQID", s.id), tdf::S("SQNM", s.name)});
  return Fields{tdf::I("ACTV", player.active_squad), tdf::Structs("SQDS", std::move(squads))};
}

// SquadLoadActive's ACTV: the club's badge and two kits, five cards at most (club_items.h). A badge
// or kit card of the player's own that is in use (activateCard) goes instead of the club's.
std::vector<Card> ActiveItems(const HutContext& ctx, const PlayerSave& player) {
  std::vector<Card> items = ClubItems(ctx, player);
  for (Card& item : items) {
    const auto own = std::find_if(player.cards.begin(), player.cards.end(), [&](const Card& c) {
      return c.available && c.state == item.state && c.sub == item.sub;
    });
    if (own == player.cards.end()) continue;
    const int place = item.stats[3];
    item = *own;
    item.stats[3] = place;
  }
  return items;
}

Reply SquadLoadActive(HutContext& ctx, Session& session) {
  PlayerSave& player = ctx.Player(session);
  if (EnsureActiveSquad(ctx, player)) ctx.Commit(session);
  const std::vector<Card> items = ActiveItems(ctx, player);
  std::vector<const Card*> active;
  for (const Card& c : items) active.push_back(&c);
  const Squad* squad = player.FindSquad(player.active_squad);
  return Fields{
      // Not the players: with them here HUT's entry ends on an error (slice.md, run a1).
      CardList("ACTV", active, kUserId),
      tdf::Struct("SQAD", squad ? SquadFields(*squad, player) : Fields{tdf::I("UID", kUserId)}),
      tdf::I("TUID", kUserId),
  };
}

// The game's own first save has every line slot at -1, which shows an empty lines screen (slice.md,
// run a8). Such a squad gets lines from its dressed players.
void MakeLines(Squad& squad, PlayerSave& player) {
  if (std::any_of(squad.lines.begin(), squad.lines.end(), [](i64 slot) { return slot >= 0; })) return;
  std::vector<Card> dressed;
  for (int n = 0; n < kSquadDressed; ++n)
    if (const Card* c = squad.players[n] > 0 ? player.FindCard(squad.players[n]) : nullptr) {
      dressed.push_back(*c);
      dressed.back().available = true;
    }
  if (dressed.empty()) return;
  const Squad made = BuildSquad(dressed);
  squad.lines = made.lines;
  std::copy_n(made.players.begin(), kSquadDressed, squad.players.begin());
  // Those the lines have no room for: a third goalie, or one with no slot of his own.
  for (const Card& c : dressed) {
    if (std::find(squad.players.begin(), squad.players.end(), c.cid) != squad.players.end()) continue;
    const auto place = std::find(squad.players.begin() + kSquadDressed, squad.players.end(), i64{0});
    if (place != squad.players.end()) *place = c.cid;
  }
}

Reply SquadSave(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const std::vector<i64> sent = IntsOf(request, "PLRS");
  // Asked first: it can take sold cards out of the save.
  for (const i64 cid : sent)
    if (cid > 0 && AuctionHolds(ctx, session, cid)) return Reply::Error(kErrCardEscrowed);
  const i64 id = tdf::Int(request, "SQID");
  const bool copy = tdf::Int(request, "COPY") != 0;
  Squad* existing = id != 0 && !copy ? OwnSquad(player, id) : nullptr;

  Squad squad;
  if (copy)  // a copy starts as the squad in use; what the request holds goes over it
    if (const Squad* active = player.FindSquad(player.active_squad)) squad = *active;
  if (existing) squad.name = existing->name;
  const bool sent_players = std::any_of(sent.begin(), sent.end(), [&](i64 cid) { return cid > 0 && player.FindCard(cid); });
  if (sent_players || !copy) {
    // Empty places hold anything (0, -1, 0xBEBE...): an id that isn't one of the player's is one.
    squad.players.assign(kSquadPlayers, 0);
    for (std::size_t n = 0; n < sent.size() && n < squad.players.size(); ++n)
      if (sent[n] > 0 && player.FindCard(sent[n])) squad.players[n] = sent[n];
    squad.lines = IntsOf(request, "LINE");
    squad.lines.resize(kSquadLines, kNoCard);
    squad.rating = static_cast<int>(tdf::Int(request, "RTNG"));
    squad.offense = static_cast<int>(tdf::Int(request, "ROFF"));
    squad.defense = static_cast<int>(tdf::Int(request, "RDEF"));
    squad.goalie = static_cast<int>(tdf::Int(request, "RGK"));
    squad.chemistry = static_cast<int>(tdf::Int(request, "CHEM"));
    squad.formation = static_cast<int>(tdf::Int(request, "FORM"));
    squad.manager = tdf::Int(request, "MNGR");
    squad.patent = tdf::Int(request, "PTNT");
    squad.salary = tdf::Int(request, "SLRY");
  }
  if (const std::string name = tdf::Str(request, "NAME"); !name.empty()) squad.name = name.substr(0, kNameMax);
  if (HasPlayers(squad)) {
    MakeLines(squad, player);  // first: arranging fills the goalies' slots
    ArrangeSquad(squad, [&](i64 cid) { return player.FindCard(cid); });
    // Its very first save says the team is worth nothing.
    if (squad.rating <= 0 || squad.offense <= 0 || squad.defense <= 0 || squad.goalie <= 0) Rate(squad, player);
  }

  if (existing) {
    squad.id = existing->id;
    *existing = std::move(squad);
  } else {
    const bool wanted = id >= 1 && id <= kMaxSquads && !OwnSquad(player, id);
    squad.id = wanted ? id : FreeSquadId(player);
    if (squad.id == 0) return Reply::Error(kErrInvalidParam);
    if (!player.FindSquad(player.active_squad) || (HasPlayers(squad) && !copy)) player.active_squad = squad.id;
    player.next_squad_id = std::max(player.next_squad_id, squad.id + 1);
    player.squads.push_back(squad);
  }
  const i64 saved = existing ? existing->id : player.squads.back().id;
  ctx.Commit(session);
  return Fields{tdf::I("SQID", saved)};
}

Reply SquadRename(HutContext& ctx, Session& session, const Fields& request) {
  Squad* squad = OwnSquad(ctx.Player(session), tdf::Int(request, "SQID"));
  const std::string name = tdf::Str(request, "NAME");
  if (!squad || name.empty()) return Reply::Error(kErrInvalidParam);
  squad->name = name.substr(0, kNameMax);
  ctx.Commit(session);
  return {};
}

Reply SquadDelete(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const Squad* squad = OwnSquad(player, tdf::Int(request, "SQID"));
  if (!squad) return Reply::Error(kErrInvalidParam);
  if (player.squads.size() == 1) return Reply::Error(kErrDeleteLastSquad);
  std::erase_if(player.squads, [id = squad->id](const Squad& s) { return s.id == id; });
  EnsureActiveSquad(ctx, player);  // the game loads the active squad next
  ctx.Commit(session);
  return {};
}

// --- opponents ---------------------------------------------------------------------------------------

// The 20 dressed, by place; empty when the squad isn't one the game takes. It says "does not have a
// valid roster" to a gap, or to anyone but a goalie at 18 and 19 (slice.md, run b2).
std::vector<const CatalogCard*> Dressed(const Catalog& catalog, const CatalogOpponent& o) {
  std::vector<const CatalogCard*> out;
  if (o.squad.id < 1 || o.squad.id > kMaxOpponentSquad || o.squad.players.size() < kSquadDressed) return out;
  for (int n = 0; n < kSquadDressed; ++n) {
    const i64 place = o.squad.players[n];
    if (place < 1 || place > static_cast<i64>(o.cards.size())) return {};
    const int index = o.cards[place - 1];
    if (index < 0 || index >= static_cast<int>(catalog.cards.size())) return {};
    const CatalogCard& card = catalog.cards[index];
    if (card.dbid == 0 || (card.position == kGoalie) != (n >= kSquadSkaters)) return {};
    out.push_back(&card);
  }
  return out;
}

bool Contains(const std::string& text, const std::string& part) {
  const auto same = [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); };
  return std::search(text.begin(), text.end(), part.begin(), part.end(), same) != text.end();
}

// Up to MAXN opponents near the player's own rating (TOR), another few each time: the pick is from
// twice as many as asked for, plus a few.
Reply SquadSearch(HutContext& ctx, const Fields& request) {
  std::vector<Fields> results;
  if (ctx.catalog) {
    const i64 rating = tdf::Int(request, "TOR");
    const std::string name = tdf::Str(request, "NAME");
    std::vector<const CatalogOpponent*> found;
    for (const CatalogOpponent& o : ctx.catalog->opponents)
      if ((name.empty() || Contains(o.name, name)) && !Dressed(*ctx.catalog, o).empty()) found.push_back(&o);
    std::shuffle(found.begin(), found.end(), ctx.random);
    std::stable_sort(found.begin(), found.end(), [&](const CatalogOpponent* a, const CatalogOpponent* b) {
      return std::llabs(a->squad.rating - rating) < std::llabs(b->squad.rating - rating);
    });
    // The game has team ids for 10 (0x222E0 + n).
    const std::size_t want = static_cast<std::size_t>(std::clamp<i64>(tdf::Int(request, "MAXN", 3), 1, 10));
    found.resize(std::min(found.size(), want * 2 + 2));
    std::shuffle(found.begin(), found.end(), ctx.random);
    found.resize(std::min(found.size(), want));
    for (const CatalogOpponent* o : found)
      results.push_back({
          tdf::I("LOGO", o->team), tdf::I("OID", kOpponentUserId), tdf::I("RDEF", o->squad.defense),
          tdf::I("RGK", o->squad.goalie), tdf::I("ROFF", o->squad.offense), tdf::I("RTNG", o->squad.rating),
          tdf::I("SQID", o->squad.id), tdf::S("TABR", o->abbreviation), tdf::S("TMNM", o->name),
          tdf::I("TOPT", 0),
      });
  }
  if (results.empty()) ctx.Log(LogLevel::kWarning, "HUT: no opponent to offer");
  return Fields{tdf::Structs("RTLT", std::move(results))};
}

Reply OpponentSquad(HutContext& ctx, i64 id) {
  const CatalogOpponent* opponent = nullptr;
  std::vector<const CatalogCard*> dressed;
  if (ctx.catalog) {
    for (const CatalogOpponent& o : ctx.catalog->opponents) {
      auto cards = Dressed(*ctx.catalog, o);
      // The one asked for, else the first: SQID 0 is the Team of the Week, which isn't made.
      if (cards.empty() || (opponent && o.squad.id != (id & 0xFF))) continue;
      opponent = &o;
      dressed = std::move(cards);
      if (o.squad.id == (id & 0xFF)) break;
    }
  }
  if (!opponent) return Reply::Error(kErrEmptyResult);

  std::vector<Card> cards;
  for (const CatalogCard* from : dressed) {
    Card c = MakeCard(*from, ctx.recipe, ctx.now());
    c.cid = kOpponentFirstCard + static_cast<i64>(cards.size());
    c.deck = kDeckNone;
    cards.push_back(std::move(c));
  }
  std::vector<const Card*> players;
  for (const Card& c : cards) players.push_back(&c);
  const Squad& s = opponent->squad;
  std::vector<i64> lines = s.lines;
  lines.resize(kSquadLines, kNoCard);
  for (i64& slot : lines)
    if (slot < 0 || slot >= kSquadDressed) slot = kNoCard;
  return Fields{
      tdf::I("CHEM", s.chemistry), tdf::I("FORM", s.formation), tdf::Ints("LINE", lines),
      // The jerseys: a team, and the number of that team's own.
      tdf::I("JEAA", opponent->jersey_away), tdf::I("JEHA", opponent->jersey_home),
      tdf::I("JERA", opponent->team), tdf::I("JERH", opponent->team),
      tdf::I("LOGO", opponent->team), tdf::S("NAME", opponent->name.substr(0, kNameMax)),
      CardList("PLRS", players, kOpponentUserId), tdf::I("RDEF", s.defense), tdf::I("RGK", s.goalie),
      tdf::I("ROFF", s.offense), tdf::I("RTNG", s.rating), tdf::I("SQID", s.id),
      tdf::S("TMAB", opponent->abbreviation.substr(0, 8)),
      // With the player's own id the game would keep it as his squad.
      tdf::I("UID", kOpponentUserId),
  };
}

Reply SquadLoad(HutContext& ctx, Session& session, const Fields& request) {
  const i64 id = tdf::Int(request, "SQID");
  if (tdf::Int(request, "UID") != kUserId) return OpponentSquad(ctx, id);
  // His own: he picked another squad to use.
  PlayerSave& player = ctx.Player(session);
  bool changed = EnsureActiveSquad(ctx, player);
  const Squad* squad = OwnSquad(player, id);
  if (squad && squad->id != player.active_squad) {
    player.active_squad = squad->id;
    changed = true;
  }
  if (changed) ctx.Commit(session);
  if (!squad) squad = player.FindSquad(player.active_squad);
  if (!squad) return Reply::Error(kErrEmptyResult);
  return SquadFields(*squad, player);
}

}  // namespace

bool EnsureActiveSquad(HutContext& ctx, PlayerSave& player) {
  if (player.FindSquad(player.active_squad)) return false;
  if (!player.squads.empty()) {
    const auto it = std::find_if(player.squads.begin(), player.squads.end(), HasPlayers);
    player.active_squad = (it != player.squads.end() ? *it : player.squads.front()).id;
    return true;
  }
  std::vector<Card> cards;
  bool any = false;
  for (const Card& c : player.cards) {
    any |= c.available && c.IsPlayer();
    if (CanPlay(c) && !Unplaced(c)) cards.push_back(c);
  }
  if (!any) return false;
  Squad squad = BuildSquad(cards);
  squad.id = FreeSquadId(player);
  squad.name = "Squad " + std::to_string(squad.id);
  player.active_squad = squad.id;
  player.next_squad_id = std::max(player.next_squad_id, squad.id + 1);
  player.squads.push_back(std::move(squad));
  ctx.Log(LogLevel::kInfo, "HUT: the player had no squad; made one");
  return true;
}

void RegisterHutSquads(Dispatcher& d, HutContext& ctx) {
  d.Add(kCardHouse, 0x2C3, "card house SquadLoad", [&ctx](Session& s, const Fields& in) { return SquadLoad(ctx, s, in); });
  d.Add(kCardHouse, 0x2C4, "card house SquadSave", [&ctx](Session& s, const Fields& in) { return SquadSave(ctx, s, in); });
  d.Add(kCardHouse, 0x2C5, "card house SquadList", [&ctx](Session& s, const Fields&) { return SquadList(ctx, s); });
  d.Add(kCardHouse, 0x2C6, "card house SquadRename", [&ctx](Session& s, const Fields& in) { return SquadRename(ctx, s, in); });
  d.Add(kCardHouse, 0x2C7, "card house SquadLoadActive", [&ctx](Session& s, const Fields&) { return SquadLoadActive(ctx, s); });
  d.Add(kCardHouse, 0x2C8, "card house SquadDelete", [&ctx](Session& s, const Fields& in) { return SquadDelete(ctx, s, in); });
  d.Add(kCardHouse, 0x2C9, "card house SquadSearch", [&ctx](Session&, const Fields& in) { return SquadSearch(ctx, in); });
}

}  // namespace nhllegacy::hut
