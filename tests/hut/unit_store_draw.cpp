// What packs hold: store.toml against the built-in numbers, and the odds over many draws.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "check.h"
#include "fixtures.h"
#include "store_packs.h"

using namespace nhllegacy::hut;
using hut_test::Fixture;

namespace {

std::string Trim(const std::string& s) {
  const auto a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// Enough TOML for store.toml, so its numbers are checked whatever state the recipe reader is in.
Recipe StoreRecipe() {
  Recipe recipe;
  std::ifstream in(std::string(HUT_REPO_ROOT) + "/assets/hut/recipe/store.toml");
  CHECK_MSG(in.good(), "store.toml doesn't open");
  std::string line, table;
  while (std::getline(in, line)) {
    line = Trim(line);
    if (line.empty() || line[0] == '#') continue;
    if (line[0] == '[') {
      table = line.substr(1, line.find(']') - 1);
      continue;
    }
    const auto eq = line.find('=');
    const std::string key = "store." + table + "." + Trim(line.substr(0, eq));
    std::string value = Trim(line.substr(eq + 1));
    if (value[0] == '"') {
      recipe.Set(key, value.substr(1, value.rfind('"') - 1));
    } else if (value[0] == '[') {
      std::vector<std::string> items;
      std::stringstream list(value.substr(1, value.find(']') - 1));
      for (std::string item; std::getline(list, item, ',');) items.push_back(Trim(item));
      recipe.SetList(key, items);
    } else {
      recipe.Set(key, value);
    }
  }
  return recipe;
}

// 60 players at each position and tier, one in five rare, so no draw runs out.
Catalog BigCatalog() {
  Catalog catalog;
  int id = 1;
  for (int tier = 1; tier <= 3; ++tier)
    for (int position = 0; position < 6; ++position)
      for (int n = 0; n < 60; ++n) {
        CatalogCard c;
        c.dbid = id++;
        c.position = position;
        c.rating = (tier == 1 ? 50 : tier == 2 ? 65 : 75) + n % (tier == 3 ? 20 : 10);
        c.level = tier;
        c.rare = n % 5 == 0;
        catalog.cards.push_back(c);
      }
  return catalog;
}

// The mean of max(X, floor) for X binomial(n, p): what a guarantee does to a count.
double MeanAtLeast(int n, double p, int floor) {
  double mean = 0;
  for (int k = 0; k <= n; ++k) {
    const double ways = std::exp(std::lgamma(n + 1.0) - std::lgamma(k + 1.0) - std::lgamma(n - k + 1.0));
    mean += ways * std::pow(p, k) * std::pow(1 - p, n - k) * std::max(k, floor);
  }
  return mean;
}

bool Same(const PackType& a, const PackType& b) {
  return a.id == b.id && a.name == b.name && a.text == b.text && a.price == b.price && a.cards == b.cards &&
         a.odds == b.odds && a.guarantee == b.guarantee && a.rare == b.rare &&
         a.rare_guarantee == b.rare_guarantee && a.falloff == b.falloff && a.front == b.front && a.back == b.back;
}

}  // namespace

TEST(store_recipe_file_is_the_built_in_packs) {
  const auto built_in = LoadPacks(Recipe{});
  std::vector<std::string> problems;
  const auto file = LoadPacks(StoreRecipe(), &problems);
  CHECK(problems.empty());
  CHECK_EQ(file.size(), std::size_t{4});
  CHECK_EQ(built_in.size(), file.size());
  for (std::size_t k = 0; k < file.size() && k < built_in.size(); ++k) CHECK(Same(file[k], built_in[k]));
}

TEST(store_bad_packs_are_left_out) {
  Recipe r;
  const auto pack = [&](const std::string& name, const char* id, const char* price, const char* cards) {
    r.Set("store.packs." + name + ".id", id);
    r.Set("store.packs." + name + ".price", price);
    r.Set("store.packs." + name + ".cards", cards);
    r.SetList("store.packs." + name + ".odds", {"1", "1", "1"});
  };
  pack("microsoft", "80", "10", "5");
  pack("card", "777", "10", "5");
  pack("free", "200", "0", "5");
  pack("huge", "201", "10", "41");
  pack("good", "202", "10", "40");
  pack("twin", "202", "10", "5");
  std::vector<std::string> problems;
  const auto packs = LoadPacks(r, &problems);
  CHECK_EQ(packs.size(), std::size_t{1});
  CHECK_EQ(packs[0].id, 202);
  CHECK_EQ(packs[0].name, std::string("good"));
  CHECK_EQ(problems.size(), std::size_t{5});
}

TEST(store_pack_odds_hold_over_many_draws) {
  const Catalog catalog = BigCatalog();
  std::mt19937_64 random(7);
  constexpr int kPacks = 20000;
  for (const PackType& pack : LoadPacks(StoreRecipe())) {
    const double total = pack.odds[0] + pack.odds[1] + pack.odds[2];
    double gold = 0, silver_up = 0, rare = 0;
    std::map<int, int> positions;
    int bad = 0;
    for (int n = 0; n < kPacks; ++n) {
      const auto cards = DrawPack(catalog, pack, random);
      std::set<i32> ids;
      std::map<int, int> in_pack;
      int g = 0, s = 0, r = 0;
      for (const CatalogCard* c : cards) {
        ids.insert(c->dbid);
        ++in_pack[c->position];
        ++positions[c->position];
        g += c->level == 3;
        s += c->level >= 2;
        r += c->rare;
      }
      bool ok = static_cast<int>(cards.size()) == pack.cards && ids.size() == cards.size() &&
                g >= pack.guarantee[2] && s >= pack.guarantee[1] && r >= pack.rare_guarantee;
      for (const auto& [position, count] : in_pack) ok &= count <= (position == kGoalie ? 1 : 2);
      bad += !ok;
      gold += g;
      silver_up += s;
      rare += r;
    }
    CHECK_EQ(bad, 0);  // size, no player twice, guarantees, positions
    const double want_gold = MeanAtLeast(pack.cards, pack.odds[2] / total, pack.guarantee[2]);
    const double want_silver = MeanAtLeast(pack.cards, (pack.odds[1] + pack.odds[2]) / total, pack.guarantee[1]);
    CHECK_MSG(std::abs(gold / kPacks - want_gold) < 0.04, pack.name + ": gold " + std::to_string(gold / kPacks) +
                                                              ", not " + std::to_string(want_gold));
    CHECK_MSG(std::abs(silver_up / kPacks - want_silver) < 0.04,
              pack.name + ": silver or better " + std::to_string(silver_up / kPacks) + ", not " +
                  std::to_string(want_silver));
    CHECK(rare / kPacks >= pack.rare * pack.cards);  // the ordinary draws find rare ones too
    // 1 card in 11 is a goalie, 2 in 11 each other position.
    const double all = static_cast<double>(kPacks) * pack.cards;
    CHECK(std::abs(positions[kGoalie] / all - 1.0 / 11) < 0.01);
    CHECK(std::abs(positions[kCenter] / all - 2.0 / 11) < 0.01);
    if (std::getenv("HUT_STORE_TABLE"))
      std::printf("%s: bronze %.2f silver %.2f gold %.2f rare %.2f\n", pack.name.c_str(),
                  pack.cards - silver_up / kPacks, (silver_up - gold) / kPacks, gold / kPacks, rare / kPacks);
  }
}

TEST(store_better_cards_are_rarer) {
  const Catalog catalog = BigCatalog();
  PackType pack;
  pack.cards = 1;
  pack.odds = {0, 0, 1};
  pack.falloff = 0.9;
  std::mt19937_64 random(3);
  std::map<int, int> ratings;
  for (int n = 0; n < 20000; ++n) ++ratings[DrawPack(catalog, pack, random)[0]->rating];
  const double ratio = static_cast<double>(ratings[85]) / ratings[75];
  CHECK(std::abs(ratio - std::pow(0.9, 10)) < 0.08);
  CHECK(ratings[94] > 0);
}

TEST(store_pack_from_a_small_catalog) {
  const auto catalog = hut_test::MakeTestCatalog();
  std::mt19937_64 random(1);
  PackType pack;
  pack.cards = 40;
  pack.odds = {0, 0, 1};  // 30 gold players only: the rest come from the next tier
  const auto cards = DrawPack(*catalog, pack, random);
  CHECK_EQ(cards.size(), std::size_t{40});
  std::set<i32> ids;
  int gold = 0;
  for (const CatalogCard* c : cards) ids.insert(c->dbid), gold += c->level == 3;
  CHECK_EQ(ids.size(), std::size_t{40});
  CHECK_EQ(gold, 30);
  pack.cards = 40;
  CHECK(DrawPack(Catalog{}, pack, random).empty());
}

TEST(store_starter_always_dresses_a_squad) {
  const Catalog big = BigCatalog();
  const auto small = hut_test::MakeTestCatalog();
  const Recipe recipe = StoreRecipe();
  std::mt19937_64 random(5);
  for (int n = 0; n < 2000; ++n) {
    const auto cards = DrawStarter(n % 2 ? big : *small, recipe, random);
    CHECK(cards.size() <= std::size_t{kNoSquadMaxPlayers});
    std::array<int, 6> positions{};
    std::set<i32> ids;
    int gold = 0, silver = 0;
    for (const CatalogCard* c : cards) {
      ++positions[c->position];
      ids.insert(c->dbid);
      gold += c->level == 3;
      silver += c->level == 2;
    }
    CHECK_EQ(ids.size(), std::size_t{26});
    CHECK(positions == (std::array<int, 6>{5, 5, 5, 4, 4, 3}));
    if (n % 2) {
      CHECK_EQ(gold, 1);
      CHECK_EQ(silver, 5);
    }
  }
  Catalog no_goalies = big;
  std::erase_if(no_goalies.cards, [](const CatalogCard& c) { return c.position == kGoalie; });
  CHECK(DrawStarter(no_goalies, recipe, random).empty());
}
