#include "replies.h"

#include <algorithm>

namespace nhllegacy::hut {

void Bump(PlayerSave& player, unsigned changed) {
  if (changed & kGeneral) ++player.version_general;
  if (changed & kUnassignedPile) ++player.version_unassigned;
  if (changed & kEscrowPile) ++player.version_escrow;
}

Field Version(const PlayerSave& player, unsigned sent) {
  return tdf::Struct("VER", {tdf::I("VESC", sent & kEscrowPile ? player.version_escrow : -1),
                             tdf::I("VGEN", sent & kGeneral ? player.version_general : -1),
                             tdf::I("VUNA", sent & kUnassignedPile ? player.version_unassigned : -1)});
}

void AddCredits(PlayerSave& player, i64 coins) {
  const i64 before = player.credits;
  coins = std::clamp(coins, -kMaxCredits, kMaxCredits);
  player.credits = std::clamp<i64>(before + coins, 0, kMaxCredits);
  if (player.credits != before) Bump(player, kGeneral);
}

unsigned ChangedBy(int deck) {
  return deck == kDeckNone || deck == kDeckUnassigned ? kUnassignedPile : deck == kDeckEscrow ? kEscrowPile : kNothing;
}

Card* UsableCard(PlayerSave& player, i64 cid) {
  Card* card = cid > 0 ? player.FindCard(cid) : nullptr;
  return card && card->available ? card : nullptr;
}

i64 OwnedCopy(const PlayerSave& player, const Card& card) {
  if (!card.IsPlayer()) return 0;
  for (const Card& c : player.cards)
    if (c.cid != card.cid && c.dbid == card.dbid && c.IsPlayer() && c.available && !Unplaced(c) &&
        c.deck != kDeckEscrow)
      return c.cid;
  return 0;
}

void DeleteCard(PlayerSave& player, i64 cid) {
  for (Squad& squad : player.squads) {
    for (std::size_t slot = 0; slot < squad.players.size(); ++slot) {
      if (squad.players[slot] != cid) continue;
      squad.players[slot] = 0;
      std::replace(squad.lines.begin(), squad.lines.end(), static_cast<i64>(slot), kNoCard);
    }
    if (squad.manager == cid) squad.manager = 0;
  }
  std::erase_if(player.cards, [&](const Card& c) { return c.cid == cid; });
}

std::vector<i64> IntsOf(const Fields& request, tdf::Tag tag) {
  std::vector<i64> out;
  const Field* f = tdf::Find(request, tag);
  if (const auto* list = f ? f->value.Get<tdf::ListValue>() : nullptr)
    for (const tdf::Value& v : list->items)
      if (const i64* n = v.Get<i64>()) out.push_back(*n);
  return out;
}

std::vector<const Fields*> StructsOf(const Fields& request, tdf::Tag tag) {
  std::vector<const Fields*> out;
  const Field* f = tdf::Find(request, tag);
  if (const auto* list = f ? f->value.Get<tdf::ListValue>() : nullptr)
    for (const tdf::Value& v : list->items)
      if (const Fields* s = v.Get<Fields>()) out.push_back(s);
  return out;
}

void SetField(Fields& fields, Field field) {
  for (Field& f : fields)
    if (f.tag == field.tag) {
      f = std::move(field);
      return;
    }
  fields.push_back(std::move(field));
}

}  // namespace nhllegacy::hut
