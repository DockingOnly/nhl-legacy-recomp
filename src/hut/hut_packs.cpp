// The store and its packs: CardHouse 0x191, 0x327, 0x328, 0x32A, 0x32B and 0x32D.
//
// How the client uses each reply: docs/hut/notes-store.md.

#include <algorithm>
#include <string>
#include <vector>

#include "register.h"
#include "store_packs.h"

namespace nhllegacy::hut {

namespace {

using tdf::Value;

constexpr u16 kCardHouse = 0x864;
constexpr int kFolder = 1;  // the folder's art is its id - 1

// The one refusal the store's screen recovers from: it shows its message and takes input again.
// After any other error (NOT_ENOUGH_CREDITS and UNASSIGNED_FULL too) the screen has no way on.
constexpr u32 kErrPackLimitReached = 0x00240864;

Fields VersionInfo(const PlayerSave& p) {
  return {tdf::I("VESC", p.version_escrow), tdf::I("VGEN", p.version_general),
          tdf::I("VUNA", p.version_unassigned)};
}

std::vector<PackType> Packs(HutContext& ctx) {
  std::vector<std::string> problems;
  std::vector<PackType> packs = LoadPacks(ctx.recipe, &problems);
  for (const std::string& p : problems) ctx.Log(LogLevel::kWarning, "HUT: " + p + "; the pack isn't sold");
  return packs;
}

Fields PackFields(const PackType& p) {
  return {
      tdf::I("ARTD", p.back), tdf::I("ASID", p.front), tdf::I("ATTR", 0),
      tdf::I("AVL", 1),  // sold for coins only
      tdf::I("CAT", 0), tdf::I("CCST", p.price), tdf::S("DCEX", ""), tdf::S("DIME", ""),
      tdf::I("DISC", 0), tdf::S("DSCR", p.text), tdf::I("END", 0), tdf::I("ENT", 0),
      tdf::I("FOLD", kFolder), tdf::I("ID", p.id),
      tdf::I("JPID", -1),  // no jumbo pack
      tdf::S("NAME", p.name),
      tdf::I("OVID", -1),  // takes no other pack's place
      tdf::I("PID", p.id), tdf::I("PREM", 0),
      tdf::I("PTID", 0),  // no parent
      tdf::I("QTY", 1), tdf::I("RWD", 0),
      tdf::I("SLTP", 0),  // no limit in time or number
      tdf::I("STRT", 0),
      tdf::I("STTE", 1),  // on sale
      tdf::I("UOPD", 0), tdf::I("UPCM", 0), tdf::I("UPDT", 0),
  };
}

Reply GetPackTypes(HutContext& ctx) {
  std::vector<Fields> packs;
  for (const PackType& p : Packs(ctx)) packs.push_back(PackFields(p));
  // A folder with no packs can't be opened.
  std::vector<Fields> folders;
  if (!packs.empty())
    folders.push_back({tdf::S("DESC", ctx.recipe.Str("store.folder.text", "Packs for coins.")),
                       tdf::I("ID", kFolder), tdf::S("NAME", ctx.recipe.Str("store.folder.name", "Packs")),
                       tdf::I("ORDR", 0)});
  return Fields{tdf::Structs("FLDS", std::move(folders)), tdf::I("FRPK", 0),
                tdf::Structs("PTPS", std::move(packs)), tdf::I("SVTM", ctx.now())};
}

Reply GetPackGroups(HutContext& ctx) {
  return Fields{tdf::Structs("PGPS", {{tdf::S("DESC", ctx.recipe.Str("store.folder.text", "Packs for coins.")),
                                       tdf::S("HDR", ctx.recipe.Str("store.folder.name", "Packs").substr(0, 32)),
                                       tdf::I("ID", kFolder), tdf::I("STAT", 1)}})};
}

// How many are left of each pack in PTIL. The client matches the answers by place, so there is one
// for each; no pack of ours runs out.
Reply PackQuantities(const Fields& request) {
  const Field* ids = tdf::Find(request, "PTIL");
  const auto* list = ids ? ids->value.Get<tdf::ListValue>() : nullptr;
  return Fields{tdf::Ints("PQTL", std::vector<i64>(list ? list->items.size() : 0, 999))};
}

Fields PackReply(const PlayerSave& player, i64 type, const std::vector<const Card*>& cards,
                 std::vector<Fields> duplicates) {
  Fields reply = {CardList("CDAT", cards, kUserId)};
  if (!cards.empty()) reply.push_back(tdf::Structs("DUPL", std::move(duplicates)));
  reply.push_back(tdf::I("NUM", static_cast<i64>(cards.size())));
  reply.push_back(tdf::I("PKTY", type));
  reply.push_back(tdf::Struct("VER", VersionInfo(player)));
  return reply;
}

// The copy of the card's player that is already in the collection or on the team; 0 when none.
i64 OwnedCopy(const PlayerSave& player, const Card& card) {
  for (const Card& c : player.cards)
    if (c.cid != card.cid && c.dbid == card.dbid && c.IsPlayer() && c.available && c.deck != kDeckNone &&
        c.deck != kDeckUnassigned && c.deck != kDeckEscrow)
      return c.cid;
  return 0;
}

Reply CreatePack(HutContext& ctx, Session& session, const Fields& request) {
  PlayerSave& player = ctx.Player(session);
  const i64 type = tdf::Int(request, "PTYP");
  const std::vector<PackType> packs = Packs(ctx);
  const auto pack = std::find_if(packs.begin(), packs.end(), [&](const PackType& p) { return p.id == type; });
  if (type == kStarterPack || pack == packs.end()) {
    // HUT's entry asks for the starter pack (PTYP 1) and hangs on an error. The starter cards are
    // in the save already (SeedNewPlayer), so it is empty.
    if (type != kStarterPack) ctx.Log(LogLevel::kWarning, "HUT: no pack " + std::to_string(type) + "; sent an empty one");
    ++player.version_general;
    ctx.Commit(session);
    return PackReply(player, type, {}, {});
  }

  const auto refuse = [&](const std::string& why) {
    ctx.Log(LogLevel::kInfo, "HUT: pack \"" + pack->name + "\" not sold: " + why);
    return Reply::Error(kErrPackLimitReached);
  };
  if (player.credits < pack->price)
    return refuse(std::to_string(player.credits) + " coins of " + std::to_string(pack->price));
  const std::size_t first = player.cards.size();
  if (const std::string why = DealPack(ctx, player, *pack); !why.empty()) return refuse(why);
  player.credits -= pack->price;
  ctx.Commit(session);

  std::vector<const Card*> cards;
  std::vector<Fields> duplicates;
  for (std::size_t k = first; k < player.cards.size(); ++k) {
    const Card& card = player.cards[k];
    cards.push_back(&card);
    if (const i64 owned = OwnedCopy(player, card))
      duplicates.push_back({tdf::I("CID", card.cid), tdf::I("DCID", owned)});
  }
  ctx.Log(LogLevel::kInfo, "HUT: pack \"" + pack->name + "\", " + std::to_string(cards.size()) + " cards, " +
                               std::to_string(duplicates.size()) + " duplicates, " +
                               std::to_string(player.credits) + " coins left");
  return PackReply(player, type, cards, std::move(duplicates));
}

}  // namespace

std::string DealPack(HutContext& ctx, PlayerSave& player, const PackType& pack) {
  if (!ctx.catalog) return "no card catalog yet";
  const auto unassigned = std::count_if(player.cards.begin(), player.cards.end(), [](const Card& c) {
    return c.available && (c.deck == kDeckUnassigned || c.deck == kDeckNone);
  });
  if (unassigned + pack.cards > kUnassignedMax) return std::to_string(unassigned) + " cards still wait for a place";
  // The client would build a squad from every card it holds, and crash past 28 (store_packs.h).
  if (!player.FindSquad(player.active_squad)) return "the player has no active squad";
  const std::vector<const CatalogCard*> drawn = DrawPack(*ctx.catalog, pack, ctx.random);
  if (static_cast<int>(drawn.size()) < pack.cards) return "the catalog has too few players";

  for (const CatalogCard* from : drawn) {
    Card card = MakeCard(*from, ctx.recipe, ctx.now());
    card.deck = kDeckUnassigned;
    if (!card.owners) card.owners = 1;
    player.AddCard(std::move(card));
  }
  ++player.version_general;
  ++player.version_unassigned;
  return "";
}

void RegisterHutPacks(Dispatcher& d, HutContext& ctx) {
  d.Add(kCardHouse, 0x191, "card house createPack",
        [&ctx](Session& s, const Fields& in) { return CreatePack(ctx, s, in); });
  d.Add(kCardHouse, 0x327, "card house storeGetPackGroups",
        [&ctx](Session&, const Fields&) { return GetPackGroups(ctx); });
  d.Add(kCardHouse, 0x328, "card house storeGetPackTypes",
        [&ctx](Session&, const Fields&) { return GetPackTypes(ctx); });
  d.Add(kCardHouse, 0x32A, "card house storePackQuantities",
        [](Session&, const Fields& in) { return PackQuantities(in); });
  // Comes after createPack, for packs that are limited in number. createPack did the work.
  d.Add(kCardHouse, 0x32B, "card house storeConsumePack", [](Session&, const Fields&) { return Reply(); });
  // Bought content: there is none.
  d.Add(kCardHouse, 0x32D, "card house storeCheckEntitlement",
        [](Session&, const Fields&) { return Reply(Fields{tdf::I("HAS", 0)}); });
}

}  // namespace nhllegacy::hut
