#include "fixtures.h"

#include "check.h"

namespace hut_test {

using namespace nhllegacy::hut;

std::shared_ptr<const Catalog> MakeTestCatalog() {
  auto catalog = std::make_shared<Catalog>();
  catalog->roster_version = "test";
  catalog->teams = {{0, "Test Team A", "TTA", 0}, {1, "Test Team B", "TTB", 0}};
  int id = 1;
  for (int n = 0; n < 10; ++n) {
    for (int position = 0; position < 6; ++position, ++id) {
      CatalogCard c;
      c.dbid = 100 + id;
      c.position = position;
      c.rating = 91 - n * 4;
      c.level = CardLevel(c.rating);
      c.rare = n == 0;
      c.team = n % 2;
      c.jersey = id;
      c.first_name = "First" + std::to_string(id);
      c.last_name = "Last" + std::to_string(id);
      c.birth_month = 1 + id % 12;
      c.birth_day = 1 + id % 28;
      c.attributes.fill(c.rating);
      c.quick_sell = c.rating;
      c.market_price = c.rating * 10;
      catalog->cards.push_back(c);
    }
  }
  for (const CatalogTeam& team : catalog->teams) {
    CatalogOpponent o;
    o.team = team.index;
    o.name = team.name;
    o.abbreviation = team.abbreviation;
    std::vector<Card> cards;
    for (std::size_t k = 0; k < catalog->cards.size(); ++k) {
      if (catalog->cards[k].team != team.index) continue;
      Card c = MakeCard(catalog->cards[k], Recipe{}, 0);
      c.cid = static_cast<i64>(k) + 1;
      cards.push_back(c);
    }
    Squad squad = BuildSquad(cards);
    for (int slot = 0; slot < kSquadPlayers; ++slot) {
      if (slot >= kSquadDressed || !squad.players[slot]) {
        squad.players[slot] = 0;
        continue;
      }
      o.cards.push_back(static_cast<int>(squad.players[slot] - 1));
      squad.players[slot] = static_cast<i64>(o.cards.size());
    }
    squad.id = team.index + 1;
    squad.name = team.name;
    o.squad = squad;
    catalog->opponents.push_back(std::move(o));
  }
  return catalog;
}

Fixture::Fixture()
    : ctx{save, game, Recipe{}, [this] { return now; },
          [this](LogLevel, std::string_view text) { log.emplace_back(text); }, std::mt19937_64(1)},
      d([this](LogLevel, std::string_view text) { log.emplace_back(text); }) {
  ctx.blaze_port = 10041;
  ctx.catalog = MakeTestCatalog();
  session.connection = 1;
}

void Fixture::SignIn() {
  session.xuid = kXuid;
  session.gamertag = "TestPlayer";
}

void Fixture::GiveEveryCard() {
  for (const CatalogCard& c : ctx.catalog->cards)
    Player().AddCard(MakeCard(c, ctx.recipe, now)).deck = kDeckStickerBook;
}

Reply Fixture::Call(u16 component, u16 command, Fields request) {
  blaze::Frame frame;
  frame.header.component = component;
  frame.header.command = command;
  frame.header.id = 7;
  frame.body = tdf::Encode(request);
  notifications.clear();
  Reply reply;
  bool first = true;
  for (const blaze::Bytes& bytes : d.Handle(session, frame)) {
    blaze::FrameReader reader;
    reader.Feed(bytes);
    auto out = reader.Next();
    CHECK_MSG(out.has_value(), "the server made a frame that doesn't read back");
    if (!out) continue;
    if (!first) {
      notifications.push_back(std::move(*out));
      continue;
    }
    first = false;
    CHECK_EQ(out->header.id, frame.header.id);
    auto fields = tdf::Decode(out->body);
    CHECK_MSG(fields.ok(), fields.error());
    if (fields) reply.fields = std::move(*fields);
    if (out->header.type == blaze::kErrorReply)
      reply.error = static_cast<u32>(out->header.error) << 16;
  }
  return reply;
}

}  // namespace hut_test
