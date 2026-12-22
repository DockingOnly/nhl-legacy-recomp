// nhllegacy - the local HUT server: what is in a pack, and what a new player starts with. The
// numbers are the recipe's (store.toml); the reasons are in docs/hut/notes-store.md.

#pragma once

#include <array>
#include <random>
#include <string>
#include <vector>

#include "cards.h"
#include "catalog.h"
#include "common.h"
#include "recipe.h"

namespace nhllegacy::hut {

struct HutContext;
struct PlayerSave;

// The client's pile of unassigned cards is 40 entries, and it drops the rest without a word
// (sub_82FA0CB0). deckInfo's UCDL fills the same pile.
inline constexpr int kUnassignedMax = 40;
// With no active squad the client builds one from every player card it has, on a stack array of 28
// ids with no check (sub_82FDB688; run a5's crash was 30). A starter set stays under it, so it's
// safe even where the squad isn't known yet.
inline constexpr int kNoSquadMaxPlayers = 28;

inline constexpr int kStarterPack = 1;  // PTYP at HUT's entry (CardsCreateStarterPack)

// A pack in the store.
struct PackType {
  int id = 0;        // PID, the PTYP createPack gets back; also StorePackTypeData's ID
  std::string name;  // the screen shows our text as it is
  std::string text;
  int price = 0;  // coins, over 0
  int cards = 0;
  std::array<double, 3> odds{};    // bronze, silver, gold: each card's tier, as weights
  std::array<int, 3> guarantee{};  // at least this many cards of the tier or a better one
  double rare = 0;                 // the chance that a card is drawn from its tier's rare ones
  int rare_guarantee = 0;
  // Within a tier, each point of rating makes a card this much less likely (1: all the same).
  double falloff = 0.9;
  int front = 1, back = 1;  // the art: packs_players (1-9), packs_backgrounds (0-6)
};

// The recipe's packs in its order, or the built-in ones when it has none. A pack the client can't
// show or sell safely is left out, and `problems` says why.
std::vector<PackType> LoadPacks(const Recipe& recipe, std::vector<std::string>* problems = nullptr);

// The pack's cards: no player twice, and positions spread as on a team. Fewer than `pack.cards`
// only when the catalog has too few. When a tier has nobody left, the nearest one is used.
std::vector<const CatalogCard*> DrawPack(const Catalog& catalog, const PackType& pack,
                                         std::mt19937_64& random);

// Draws the pack and adds its cards to the player's new ones; the caller commits. "", or why it can't
// be done now: then the save is as it was. In hut_packs.cpp.
std::string DealPack(HutContext& ctx, PlayerSave& player, const PackType& pack);

// A new player's cards, enough to dress a full squad with one spare at each position (26). Empty
// when the catalog can't fill it.
std::vector<const CatalogCard*> DrawStarter(const Catalog& catalog, const Recipe& recipe,
                                            std::mt19937_64& random);

}  // namespace nhllegacy::hut
