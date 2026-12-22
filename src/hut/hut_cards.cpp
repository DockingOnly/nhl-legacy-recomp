// The collection: moving, selling and using cards, and the sticker book's search and counts.
//
// Every change goes to the save before the reply. A card the player doesn't have, or one whose
// player isn't in the roster (the game was never told about it), is NO_CARD_EXISTS; one that is
// up for sale is CARD_ESCROWED. AuctionHolds can remove cards from the save, so every handler asks
// it before it takes a pointer to one.

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "hut_auction.h"
#include "replies.h"

namespace nhllegacy::hut {

namespace {

// CDST for a card in use on the team: 100 the badge, 101 and 102 the kits, 103 the puck, 104 the arena.
bool ActiveState(i64 state) { return state >= 100 && state <= 104; }

void SetState(PlayerSave& player, Card& card, int state) {
  if (ActiveState(state))
    for (Card& c : player.cards)
      if (c.state == state) c.state = 1;
  card.state = state;
}

bool Held(HutContext& ctx, const Session& session, const std::vector<i64>& cids) {
  return std::any_of(cids.begin(), cids.end(), [&](i64 cid) { return cid > 0 && AuctionHolds(ctx, session, cid); });
}

int InDeck(const PlayerSave& player, int deck) {
  return static_cast<int>(std::count_if(player.cards.begin(), player.cards.end(),
                                        [&](const Card& c) { return c.available && c.deck == deck; }));
}

// 0 when the card may go to `deck`, else the error.
u32 Refusal(const PlayerSave& player, const Card& card, i64 deck) {
  if (deck < kDeckNone || deck > kDeckGeneral) return kErrInvalidParam;
  if (deck == card.deck) return 0;
  if (deck == kDeckEscrow && InDeck(player, kDeckEscrow) >= kMaxEscrow) return kErrEscrowFull;
  if ((deck == kDeckUnassigned || deck == kDeckNone) &&
      InDeck(player, kDeckUnassigned) + InDeck(player, kDeckNone) >= kMaxUnassigned)
    return kErrUnassignedFull;
  return 0;
}

unsigned Place(Card& card, int deck) {
  if (card.deck == deck) return kNothing;
  const unsigned changed = kGeneral | ChangedBy(card.deck) | ChangedBy(deck);
  card.deck = deck;
  return changed;
}

// Puts the card in `deck`; with `swap`, that card takes the first one's old place. 0 or the error.
u32 Move(PlayerSave& player, i64 cid, i64 deck, i64 swap, unsigned& changed) {
  Card* card = UsableCard(player, cid);
  Card* other = swap > 0 ? UsableCard(player, swap) : nullptr;
  if (!card || (swap > 0 && !other) || card == other) return kErrNoCardExists;
  if (other && other->deck == deck) {  // the piles keep their sizes
    if (deck < kDeckNone || deck > kDeckGeneral) return kErrInvalidParam;
    const int from = card->deck;
    changed = Place(*card, static_cast<int>(deck)) | Place(*other, from);
    return 0;
  }
  if (const u32 error = Refusal(player, *card, deck)) return error;
  const int from = card->deck;
  changed = Place(*card, static_cast<int>(deck));
  if (other) changed |= Place(*other, from);
  return 0;
}

Reply MoveCard(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const i64 cid = tdf::Int(request, "CID"), deck = tdf::Int(request, "DECK"), swap = tdf::Int(request, "SWAP");
  if (Held(ctx, session, {cid, swap})) return Reply::Error(kErrCardEscrowed);
  unsigned changed = kNothing;
  if (const u32 error = Move(player, cid, deck, swap, changed)) return Reply::Error(error);
  // A card already there (a won bid comes this way) changes no version, so the next deckInfo still
  // looks new to the game.
  Bump(player, changed);
  if (changed) ctx.Commit(session);
  // The place in the pile: after the others. Only the two piles deckInfo sends have places here.
  const bool pile = deck == kDeckEscrow || deck == kDeckUnassigned;
  return Fields{tdf::I("CID", cid), tdf::I("DECK", deck),
                tdf::I("POS", pile ? std::max(InDeck(player, static_cast<int>(deck)) - 1, 0) : 0),
                Version(player, changed)};
}

// HUT's entry places a new deck with one of these, and other screens a few cards at once. What can
// be done is done: the reply has no room to say which couldn't.
Reply AssignCards(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const auto list = StructsOf(request, "LIST");
  unsigned changed = kNothing;
  u32 error = 0;
  int done = 0;
  for (const Fields* entry : list) {
    if (Held(ctx, session, {tdf::Int(*entry, "CID")})) {
      error = kErrCardEscrowed;
      continue;
    }
    Card* card = UsableCard(player, tdf::Int(*entry, "CID"));
    const i64 deck = tdf::Int(*entry, "DTYP", card ? card->deck : 0);
    const u32 refused = card ? Refusal(player, *card, deck) : kErrNoCardExists;
    if (refused) {
      error = refused;
      continue;
    }
    changed |= Place(*card, static_cast<int>(deck)) | kGeneral;
    const i64 state = tdf::Int(*entry, "CSTT", 1);
    if (ActiveState(state)) SetState(player, *card, static_cast<int>(state));
    ++done;
  }
  if (!done && error) return Reply::Error(error);
  if (error)
    ctx.Log(LogLevel::kWarning, "HUT: assignCards placed " + std::to_string(done) + " of " + std::to_string(list.size()));
  Bump(player, changed);
  ctx.Commit(session);
  return Fields{Version(player)};
}

Reply ViewCards(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const std::vector<i64> ids = IntsOf(request, "CARD");
  std::vector<const Card*> cards;
  for (const i64 cid : ids)
    if (const Card* c = UsableCard(player, cid); c && cards.size() < 64) cards.push_back(c);
  if (cards.empty() && !ids.empty()) return Reply::Error(kErrNoCardExists);
  return Fields{CardList("CDAT", cards, kUserId)};
}

Reply DiscardCard(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const i64 cid = tdf::Int(request, "CID");
  if (Held(ctx, session, {cid})) return Reply::Error(kErrCardEscrowed);
  const Card* card = UsableCard(player, cid);
  if (!card) return Reply::Error(kErrNoCardExists);
  // Our own price: the request's CRED is only what the game showed.
  const i64 coins = card->free ? 0 : std::max(card->price, 0);
  const unsigned changed = kGeneral | ChangedBy(card->deck);
  DeleteCard(player, cid);
  AddCredits(player, coins);
  Bump(player, changed);
  ctx.Commit(session);
  return Fields{tdf::I("CID", cid), tdf::I("CRED", player.credits), Version(player, changed)};
}

Reply StickerBookCard(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const i64 cid = tdf::Int(request, "CID"), swap = tdf::Int(request, "SWAP");
  if (Held(ctx, session, {cid, swap})) return Reply::Error(kErrCardEscrowed);
  unsigned changed = kNothing;
  if (const u32 error = Move(player, cid, kDeckStickerBook, swap, changed)) return Reply::Error(error);
  Bump(player, changed);
  ctx.Commit(session);
  // The game takes CRED as the balance whenever VGEN is sent.
  return Fields{tdf::I("CRED", player.credits), Version(player, changed)};
}

// --- using a card on another ----------------------------------------------------------------------------

bool IsContract(const Card& c) { return c.sub == 201 || c.sub == 202; }
bool IsTraining(const Card& c) { return (c.sub >= 51 && c.sub <= 62) || (c.sub >= 71 && c.sub <= 83); }
bool IsHealing(const Card& c) { return (c.sub >= 211 && c.sub <= 214) || (c.sub >= 219 && c.sub <= 222); }

// What the consumable does to the player's card (its SUB says which kind, STAT[3] how much). 0, or the
// error when it has no use there.
u32 Use(const Card& from, Card& to) {
  const int amount = from.stats[3];
  if (!to.IsPlayer()) return kErrCardMismatch;
  const bool goalie = to.position == kGoalie;

  if (from.sub == 201 || from.sub == 202) {  // a contract: games for a bronze, silver or gold card
    const int level = std::clamp(to.level ? to.level : CardLevel(to.rating), 1, 3);
    if (from.stats[level] <= 0) return kErrCardMismatch;
    to.contract += from.stats[level];
    return 0;
  }
  if (from.sub >= 51 && from.sub <= 62) {  // training: 51-55 and 56 (all) a goalie's, 57-61 and 62 a skater's
    const bool for_goalie = from.sub <= 56;
    if (for_goalie != goalie) return kErrCardMismatch;
    const int which = from.sub - (for_goalie ? 51 : 57);
    to.training.fill(which == 5 ? amount : 0);
    if (which < 5) to.training[static_cast<std::size_t>(which)] = amount;
    ++to.training_used;
    return 0;
  }
  if (from.sub >= 71 && from.sub <= 78) {  // a new position: from, to
    static constexpr int kFrom[] = {kRightWing, kCenter, kLeftWing, kCenter, kRightWing, kLeftWing, kRightDefense, kLeftDefense};
    static constexpr int kTo[] = {kCenter, kRightWing, kCenter, kLeftWing, kLeftWing, kRightWing, kLeftDefense, kRightDefense};
    const int k = from.sub - 71;
    if (to.position != kFrom[k]) return kErrCardMismatch;
    to.position = to.sub = kTo[k];
    return 0;
  }
  switch (from.sub) {
    case 79:  // captain
    case 80:  // alternate
      if (goalie) return kErrCardMismatch;
      to.captaincy = from.sub - 78;
      to.training.fill(amount);
      return 0;
    case 81:
      to.team = amount;
      return 0;
    case 82:
      to.training_duration += amount;
      return 0;
    case 83:
      if (amount < 0 || amount > 99) return kErrCardMismatch;
      to.jersey = amount;
      return 0;
    case 211:  // torso
    case 212:  // arms
    case 213:  // legs
    case 214:  // any
      if (to.injury_games <= 0 || (from.sub != 214 && to.injury_type != from.sub - 210)) return kErrCardMismatch;
      to.injury_games = std::max(to.injury_games - amount, 0);
      if (!to.injury_games) to.injury_type = 0;
      return 0;
    default:
      return kErrNoApplyingCard;  // 219-222 too: fitness and morale, which we found no meaning for
  }
}

Reply ApplyCard(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const i64 cid = tdf::Int(request, "CID");
  const std::vector<i64> targets = IntsOf(request, "CIDT");
  if (Held(ctx, session, {cid}) || Held(ctx, session, targets)) return Reply::Error(kErrCardEscrowed);
  const Card* found = UsableCard(player, cid);
  if (!found) return Reply::Error(kErrNoApplyingCard);
  const Card from = *found;

  if (from.sub == 241) {  // coins
    const unsigned changed = kGeneral | ChangedBy(from.deck);
    DeleteCard(player, cid);
    AddCredits(player, std::max(from.stats[3], 0));
    Bump(player, changed);
    ctx.Commit(session);
    return Fields{tdf::Structs("CDAT", {}), tdf::I("CID", cid), tdf::I("UID", kUserId)};
  }
  // All of them or none.
  std::vector<Card> after;
  std::set<i64> seen;
  for (const i64 target : targets) {
    if (target <= 0 || !seen.insert(target).second) continue;
    const Card* to = UsableCard(player, target);
    if (!to) return Reply::Error(kErrNoAppliedCard);
    after.push_back(*to);
    if (const u32 error = Use(from, after.back())) return Reply::Error(error);
  }
  if (after.empty()) return Reply::Error(kErrNoAppliedCard);
  for (const Card& c : after) *player.FindCard(c.cid) = c;
  const unsigned changed = kGeneral | ChangedBy(from.deck);
  DeleteCard(player, cid);
  Bump(player, changed);
  ctx.Commit(session);
  std::vector<const Card*> out;
  for (const Card& c : after) out.push_back(&c);
  return Fields{CardList("CDAT", out, kUserId), tdf::I("CID", cid), tdf::I("UID", kUserId)};
}

Reply ConsumeCard(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const i64 cid = tdf::Int(request, "CID");
  if (Held(ctx, session, {cid})) return Reply::Error(kErrCardEscrowed);
  const Card* card = UsableCard(player, cid);
  if (!card) return Reply::Error(kErrNoCardExists);
  if (card->IsPlayer()) return Reply::Error(kErrCardMismatch);  // a player isn't used up
  const unsigned changed = kGeneral | ChangedBy(card->deck);
  DeleteCard(player, cid);
  Bump(player, changed);
  ctx.Commit(session);
  return Fields{Version(player, changed)};
}

Reply ActivateCard(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const i64 cid = tdf::Int(request, "CID"), state = tdf::Int(request, "ATYP");
  if (Held(ctx, session, {cid})) return Reply::Error(kErrCardEscrowed);
  Card* card = UsableCard(player, cid);
  if (!card) return Reply::Error(kErrNoCardExists);
  if (ActiveState(state) && card->state != state) {
    SetState(player, *card, static_cast<int>(state));
    ctx.Commit(session);
  }
  return Fields{tdf::I("CID", cid)};
}

// "Remove" takes the captain's or alternate's letter off; the card itself stays.
Reply RemoveCard(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const i64 cid = tdf::Int(request, "CID");
  if (Held(ctx, session, {cid})) return Reply::Error(kErrCardEscrowed);
  Card* card = UsableCard(player, cid);
  if (!card) return Reply::Error(kErrNoCardExists);
  if (card->captaincy && card->captaincy == tdf::Int(request, "RCT", 1)) {
    card->captaincy = 0;
    card->training.fill(0);  // the letter's bonus
    ctx.Commit(session);
  }
  return Fields{CardList("CDAT", {card}, kUserId), tdf::I("UID", kUserId)};
}

Reply ApplySalaryCap(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const i64 id = tdf::Int(request, "PID"), salary = tdf::Int(request, "SAL");
  Card* card = UsableCard(player, id);
  if (!card) return Reply::Error(kErrNoCardExists);
  if (salary < 0 || salary > kMaxCredits) return Reply::Error(kErrInvalidParam);
  card->salary = static_cast<int>(salary);
  ctx.Commit(session);
  return Fields{tdf::I("PID", id), tdf::I("SAL", salary), tdf::I("UID", kUserId)};
}

// After a match: each dressed player's new totals. The request holds more than it means (see
// notes-replies.md): FTNS is always 50, and MORL says who played, not the training places a card's
// MORL holds. So neither is kept.
Reply ChangePlayers(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const Upkeep upkeep = LoadUpkeep(ctx.recipe);
  std::vector<const Card*> out;
  for (const Fields* data : StructsOf(request, "CARD")) {
    Card* card = UsableCard(player, tdf::Int(*data, "CID"));
    if (!card || !card->IsPlayer() || std::find(out.begin(), out.end(), card) != out.end()) continue;
    const std::vector<i64> stats = IntsOf(*data, "STAT");
    const int games = card->stats[0];
    // Totals, games first, so they never go down; plus-minus can be under 0.
    if (!stats.empty() && stats[0] >= games)
      for (std::size_t k = 0; k < stats.size() && k < card->stats.size(); ++k)
        card->stats[k] = static_cast<int>(std::clamp<i64>(stats[k], -1'000'000, 1'000'000));
    // The career left is FTNS less the games played.
    const int played = std::max(card->stats[0] - games, 0);
    if (!upkeep.career) card->career += played;
    else if (upkeep.career_games != 1) card->career = std::max(card->career - played * (upkeep.career_games - 1), 0);
    if (upkeep.injuries) {
      card->injury_type = static_cast<int>(std::clamp<i64>(tdf::Int(*data, "INJT", card->injury_type), 0, 255));
      card->injury_games = static_cast<int>(std::clamp<i64>(tdf::Int(*data, "INJG", card->injury_games), 0, 255));
      if (card->injury_type == 5 && !upkeep.goalie_fatigue) card->injury_type = card->injury_games = 0;
    } else {
      card->injury_type = card->injury_games = 0;
    }
    if (const i64 left = tdf::Int(*data, "TRDR", card->training_duration); left != card->training_duration) {
      card->training_duration = static_cast<int>(std::clamp<i64>(left, 0, 1'000'000));
      if (card->training_duration == 0) card->training.fill(0);
    }
    out.push_back(card);
  }
  ctx.Commit(session);
  return Fields{CardList("PLRS", out, kUserId), tdf::I("VAL", 0)};
}

// --- the sticker book -------------------------------------------------------------------------------------

bool Between(int value, int low, int high) { return value >= low && value <= high; }

// The search's CTYP: a kind of card, or several.
bool OfKind(const Card& c, i64 kind) {
  if (Between(static_cast<int>(kind), 130, 135)) return c.IsPlayer() && c.position == kind - 130;
  // The top bits of a special player's DBID say which set he is from.
  if (Between(static_cast<int>(kind), 137, 143)) return c.IsPlayer() && ((c.dbid >> 28) & 7) == kind - 136;
  if (Between(static_cast<int>(kind), 110, 113)) return c.sub == kind + 35;
  switch (kind) {
    case 0: return true;
    case 1:
    case 136: return c.IsPlayer();
    case 2: return c.sub == 6;
    case 3: return c.sub == 7;
    case 4: return c.sub == 10;
    case 5: return c.sub == 9;
    case 6: return IsHealing(c) || IsContract(c) || IsTraining(c);
    case 10: return c.sub == 8;
    case 15: return c.sub == 240;
    case 100: return Between(c.sub, 6, 10);
    case 101: return c.sub == 13;
    case 102: return c.sub == 11;
    case 103: return c.sub == 12;
    case 104: return c.sub == 30;
    case 105: return c.sub == 31;
    case 121: return IsHealing(c);
    case 122: return IsContract(c);
    case 123: return IsTraining(c);
    default: return false;
  }
}

// In the collection: placed, and not with the auction house.
bool Collected(const Card& c) { return c.available && !Unplaced(c) && c.deck != kDeckEscrow; }

int LeagueOf(const HutContext& ctx, const Card& c) {
  const CatalogTeam* team = ctx.catalog ? ctx.catalog->Team(c.team) : nullptr;
  return team ? team->league : ctx.catalog ? -1 : 0;
}

Reply StickerBookSearch(HutContext& ctx, Session& session, const Fields& request) {
  const PlayerSave& player = ctx.Player(session);
  // The roster has no nationalities to go by, so such a search finds nobody, as the auction house's.
  if (tdf::Int(request, "NAT", -1) > 0 || tdf::Int(request, "COUN", -1) > 0)
    return Fields{tdf::Structs("SRES", {})};
  const i64 kind = tdf::Int(request, "CTYP"), team = tdf::Int(request, "TEAM", -1), position = tdf::Int(request, "POS", -1),
            league = tdf::Int(request, "LEAG", -1), level = tdf::Int(request, "LEV", 10), state = tdf::Int(request, "STAT"),
            captaincy = tdf::Int(request, "CTCY", -1);
  std::vector<const Card*> found;
  for (const Card& c : player.cards) {
    if (!Collected(c) || !OfKind(c, kind)) continue;
    if (team >= 0 && c.team != team) continue;
    if (position >= 0 && (!c.IsPlayer() || c.position != position)) continue;
    if (league >= 0 && LeagueOf(ctx, c) != league) continue;
    if (Between(static_cast<int>(level), 1, 3) && (c.level ? c.level : CardLevel(c.rating)) != level) continue;
    if (captaincy > 0 && c.captaincy != captaincy) continue;
    if (state == 255 ? !ActiveState(c.state) : ((state >= 2 && state <= 6) || ActiveState(state)) && c.state != state) continue;
    if (state == 1 && c.state > 1) continue;  // free: 0 and 1 are both
    found.push_back(&c);
  }
  // The same order every time, or the pages would overlap.
  std::sort(found.begin(), found.end(), [](const Card* a, const Card* b) {
    return a->rating != b->rating ? a->rating > b->rating : a->cid < b->cid;
  });
  const i64 most = tdf::Int(request, "NUMR", 100);
  const std::size_t start = static_cast<std::size_t>(std::clamp<i64>(tdf::Int(request, "STRT"), 0, static_cast<i64>(found.size())));
  const std::size_t count = std::min<std::size_t>(most >= 1 && most <= 100 ? static_cast<std::size_t>(most) : 100, found.size() - start);
  return Fields{CardList("SRES", {found.begin() + static_cast<std::ptrdiff_t>(start),
                                  found.begin() + static_cast<std::ptrdiff_t>(start + count)}, kUserId)};
}

Reply StickerBookStats(HutContext& ctx, Session& session) {
  i64 players = 0, bronze = 0, silver = 0, gold = 0, manager = 0, coach = 0, goalie_coach = 0, physio = 0, fitness = 0,
      kits = 0, arenas = 0, badges = 0, pucks = 0;
  for (const Card& c : ctx.Player(session).cards) {
    if (!Collected(c)) continue;
    if (c.IsPlayer()) {
      ++players;
      ++(CardLevel(c.rating) == 1 ? bronze : CardLevel(c.rating) == 2 ? silver : gold);
      continue;
    }
    switch (c.sub) {
      case 6: ++manager; break;
      case 7: ++coach; break;
      case 8: ++goalie_coach; break;
      case 9: ++physio; break;
      case 10: ++fitness; break;
      case 11: ++kits; break;
      case 12: ++arenas; break;
      case 13: ++badges; break;
      case 30: ++pucks; break;
      default: break;
    }
  }
  return Fields{tdf::Struct("STAT", {
      tdf::I("BADG", badges), tdf::I("BALL", pucks), tdf::I("BPLY", bronze), tdf::I("FITN", fitness),
      tdf::I("GOAL", goalie_coach), tdf::I("GPLY", gold), tdf::I("HEAD", coach), tdf::I("KITC", kits),
      tdf::I("LIVT", 0), tdf::I("MNGR", manager), tdf::I("OFFT", 0), tdf::I("ONLT", 0), tdf::I("PHYS", physio),
      tdf::I("PLYT", 0), tdf::I("SPLY", silver), tdf::I("STAD", arenas),
      tdf::I("STAF", manager + coach + goalie_coach + physio + fitness), tdf::I("TPLY", players), tdf::I("TROP", 0),
  })};
}

// The counts' TYPE: which cards one counts.
bool CountedAs(const Card& c, int type) {
  const int level = c.level ? c.level : CardLevel(c.rating);
  switch (type) {
    case 1: return c.IsPlayer();
    case 2:
    case 3:
    case 4: return c.IsPlayer() && level == type - 1;
    case 10: return Between(c.sub, 6, 10);
    case 11: return c.sub == 6;
    case 12: return c.sub == 7;
    case 13: return c.sub == 8;
    case 14: return c.sub == 9;
    case 15: return c.sub == 10;
    case 20: return c.sub == 12;
    case 30: return c.sub == 30;
    case 40: return c.sub == 11;
    case 45: return c.sub == 13;
    case 47: return c.sub == 31;
    case 60: return IsContract(c) || IsTraining(c) || IsHealing(c);
    default: return false;  // stars, trophies and the special sets: we have none
  }
}

// The collection's counts. A row the game doesn't expect on a page makes it drop the ones after it,
// so each page gets exactly its own (notes-replies.md).
Reply StickerBookStats2(HutContext& ctx, Session& session, const Fields& request) {
  const Fields nothing = {tdf::Structs("STAT", {}), tdf::Structs("TTLS", {})};
  if (!ctx.recipe.Bool("rewards.collection.counts", true)) return nothing;
  const PlayerSave& player = ctx.Player(session);
  std::vector<Fields> rows;
  const auto count = [&](int type, i64 league, i64 team) {
    return static_cast<i64>(std::count_if(player.cards.begin(), player.cards.end(), [&](const Card& c) {
      return Collected(c) && CountedAs(c, type) && (league < 0 || LeagueOf(ctx, c) == league) && (team < 0 || c.team == team);
    }));
  };
  const auto row = [&](i64 page, i64 id, int type, i64 value) {
    rows.push_back({tdf::I("CTTP", page), tdf::I("CTVL", id), tdf::I("TYPE", type), tdf::I("VALU", value)});
  };
  std::vector<i64> leagues;
  if (ctx.catalog)
    for (const CatalogTeam& t : ctx.catalog->teams)
      if (t.league >= 0 && leagues.size() < 13 && std::find(leagues.begin(), leagues.end(), t.league) == leagues.end())
        leagues.push_back(t.league);
  std::sort(leagues.begin(), leagues.end());

  std::vector<Fields> teams;
  switch (tdf::Int(request, "CONT")) {
    case 1:  // the front page
      for (const int type : {1, 10, 20, 30, 40, 45, 50}) row(1, 2, type, count(type, -1, -1));
      break;
    case 5:  // new cards
      for (const int type : {1, 10, 11, 12, 13, 14, 15, 20, 30, 40, 41, 42, 45, 47, 60, 61, 62, 63, 64, 65, 80})
        row(1, 2, type, count(type, -1, -1));
      break;
    case 2:  // the leagues, then what belongs to none
      for (const i64 league : leagues)
        for (const int type : {2, 3, 4, 5, 6, 40, 45}) row(1, league, type, count(type, league, -1));
      if (!leagues.empty())
        for (const int type : {10, 11, 12, 13, 14, 15, 20, 30, 51, 52, 53, 54, 60, 70, 71, 72, 73, 74, 75, 76, 80})
          row(1, leagues.front(), type, count(type, -1, -1));
      break;
    case 3:
      for (const i64 league : leagues)
        for (const int type : {2, 3, 4, 5, 6, 40, 45, 48}) row(3, league, type, count(type, league, -1));
      break;
    case 4: {  // one league's teams, and how much of each there is to collect
      const i64 league = tdf::Int(request, "VALU");
      if (!ctx.catalog) break;
      for (const CatalogTeam& t : ctx.catalog->teams) {
        if (t.league != league || teams.size() == 32) continue;
        const TeamCollection team = CollectedOf(ctx, player, t.index);
        row(4, t.index, 1, team.have);
        for (const int type : {40, 45}) row(4, t.index, type, count(type, -1, t.index));
        // RWRD counts packs. With it, and ULCK 0, the game asks for the reward when the counts are equal.
        teams.push_back({tdf::I("RWRD", team.total > 0 ? 1 : 0), tdf::I("TCTJ", 0), tdf::I("TCTL", 0),
                         tdf::I("TCTP", team.total), tdf::I("TEAM", t.index), tdf::I("ULCK", team.paid)});
      }
      break;
    }
    default: break;
  }
  return Fields{tdf::Structs("STAT", std::move(rows)), tdf::Structs("TTLS", std::move(teams))};
}

}  // namespace

TeamCollection CollectedOf(const HutContext& ctx, const PlayerSave& player, i64 team) {
  TeamCollection out;
  if (!ctx.catalog || !ctx.catalog->Team(static_cast<int>(team))) return out;
  for (const CatalogCard& c : ctx.catalog->cards) {
    if (c.team != team) continue;
    ++out.total;
    out.have += std::any_of(player.cards.begin(), player.cards.end(), [&](const Card& own) {
      return Collected(own) && own.IsPlayer() && own.dbid == c.dbid;
    });
  }
  if (const auto state = player.sections.find("collection"); state != player.sections.end()) {
    const std::vector<i64> paid = IntsOf(state->second, "PAID"), when = IntsOf(state->second, "WHEN");
    const auto k = static_cast<std::size_t>(std::find(paid.begin(), paid.end(), team) - paid.begin());
    // The first saves have no times.
    if (k < paid.size()) out.paid = k < when.size() ? when[k] : player.created;
  }
  return out;
}

void RegisterHutCards(Dispatcher& d, HutContext& ctx) {
  const auto add = [&](u16 command, const char* name, Reply (*handler)(HutContext&, Session&, const Fields&)) {
    d.Add(kCardHouse, command, std::string("card house ") + name,
          [&ctx, handler](Session& s, const Fields& in) { return handler(ctx, s, in); });
  };
  add(0x130, "moveCard", MoveCard);
  add(0x133, "assignCards", AssignCards);
  add(0x192, "viewCards", ViewCards);
  add(0x193, "discardCard", DiscardCard);
  add(0x194, "consumeCard", ConsumeCard);
  add(0x195, "applyCard", ApplyCard);
  add(0x196, "changePlayers", ChangePlayers);
  add(0x197, "stickerBookCard", StickerBookCard);
  add(0x199, "applySalaryCap", ApplySalaryCap);
  add(0x19B, "removeCard", RemoveCard);
  add(0x320, "stickerBookStats2", StickerBookStats2);
  add(0x322, "stickerBookSearch", StickerBookSearch);
  add(0x323, "activateCard", ActivateCard);
  d.Add(kCardHouse, 0x321, "card house stickerBookStats",
        [&ctx](Session& s, const Fields&) { return StickerBookStats(ctx, s); });
}

}  // namespace nhllegacy::hut
