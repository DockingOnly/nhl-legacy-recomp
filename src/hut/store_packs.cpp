#include "store_packs.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>

namespace nhllegacy::hut {

namespace {

using Random = std::mt19937_64;

double Unit(Random& random) { return static_cast<double>(random() >> 11) * 0x1p-53; }  // [0, 1)

template <class T>
void Shuffle(std::vector<T>& items, Random& random) {
  for (std::size_t n = items.size(); n > 1; --n) std::swap(items[n - 1], items[random() % n]);
}

// An index into `weights`, or -1 when they add up to nothing.
int PickWeighted(const std::vector<double>& weights, Random& random) {
  double total = 0;
  for (double w : weights) total += w;
  if (!(total > 0)) return -1;
  double at = Unit(random) * total;
  int last = -1;
  for (std::size_t k = 0; k < weights.size(); ++k) {
    if (weights[k] <= 0) continue;
    last = static_cast<int>(k);
    if ((at -= weights[k]) < 0) break;
  }
  return last;
}

class Drawer {
 public:
  Drawer(const Catalog& catalog, double falloff, Random& random)
      : catalog_(catalog), falloff_(falloff), random_(random) {}

  // A player of the tier not drawn yet; null when there is none. position -1: any.
  const CatalogCard* Pick(int tier, int position, bool rare_only, int max_rating = 99) {
    std::vector<const CatalogCard*> pool;
    std::vector<double> weights;
    for (const CatalogCard& c : catalog_.cards) {
      if (c.level != tier || (position >= 0 && c.position != position) || (rare_only && !c.rare) ||
          c.rating > max_rating || used_.contains(c.dbid))
        continue;
      static constexpr int kFloor[] = {0, 50, 65, 75};
      pool.push_back(&c);
      weights.push_back(std::pow(falloff_, std::max(0, c.rating - kFloor[std::clamp(tier, 0, 3)])));
    }
    const int k = PickWeighted(weights, random_);
    if (k < 0) return nullptr;
    used_.insert(pool[k]->dbid);
    return pool[k];
  }

  // The tiers from the wanted one outwards, the lower first.
  static std::array<int, 3> Nearest(int tier) {
    std::array<int, 3> tiers = {1, 2, 3};
    std::stable_sort(tiers.begin(), tiers.end(),
                     [&](int a, int b) { return std::abs(a - tier) < std::abs(b - tier); });
    return tiers;
  }

 private:
  const Catalog& catalog_;
  double falloff_;
  Random& random_;
  std::set<i32> used_;
};

std::vector<PackType> BuiltIn() {
  std::vector<PackType> packs(4);
  packs[0] = {101, "Pond Pack", "6 players, mostly bronze.", 500, 6, {82, 16, 2}, {0, 0, 0}, 0.005, 0, 0.85, 1, 1};
  packs[1] = {102, "Farm Team Pack", "8 players, at least 4 silver or better.", 1500, 8, {35, 55, 10}, {0, 4, 0}, 0.015, 0, 0.85, 2, 2};
  packs[2] = {103, "Big Club Pack", "8 players, at least 3 gold.", 4000, 8, {10, 50, 40}, {0, 0, 3}, 0.04, 0, 0.85, 3, 3};
  packs[3] = {104, "Marquee Pack", "10 players, at least 6 gold and 1 rare.", 9000, 10, {0, 30, 70}, {0, 0, 6}, 0.02, 1, 0.85, 4, 3};
  return packs;
}
// The recipe's names for them.
constexpr const char* kBuiltInKeys[] = {"pond", "farm", "club", "marquee"};

}  // namespace

std::vector<PackType> LoadPacks(const Recipe& recipe, std::vector<std::string>* problems) {
  const std::vector<PackType> built_in = BuiltIn();
  const std::vector<std::string> names = recipe.Children("store.packs");
  if (names.empty()) return built_in;
  std::vector<PackType> packs;
  std::set<int> ids;
  for (const std::string& name : names) {
    PackType p;
    for (std::size_t k = 0; k < built_in.size(); ++k)
      if (name == kBuiltInKeys[k]) p = built_in[k];
    const std::string at = "store.packs." + name + ".";
    if (!recipe.Bool(at + "sold", true)) continue;
    p.id = static_cast<int>(recipe.Int(at + "id", p.id));
    p.name = recipe.Str(at + "name", p.name.empty() ? name : p.name);
    p.text = recipe.Str(at + "text", p.text);
    p.price = static_cast<int>(std::clamp<i64>(recipe.Int(at + "price", p.price), 0, 99'999'999));
    p.cards = static_cast<int>(std::clamp<i64>(recipe.Int(at + "cards", p.cards), 0, kUnassignedMax + 1));
    const auto three = [&](const char* key, auto& out) {
      const std::vector<double> v = recipe.Nums(at + key, {});
      if (v.size() != 3) return;
      for (int k = 0; k < 3; ++k)
        out[k] = static_cast<std::remove_reference_t<decltype(out[0])>>(std::clamp(v[k], 0.0, 1e6));
    };
    three("odds", p.odds);
    three("guarantee", p.guarantee);
    p.rare = std::clamp(recipe.Num(at + "rare", p.rare), 0.0, 1.0);
    p.rare_guarantee = static_cast<int>(std::clamp<i64>(recipe.Int(at + "rare_guarantee", p.rare_guarantee), 0, kUnassignedMax));
    p.falloff = std::clamp(recipe.Num(at + "falloff", p.falloff), 0.5, 1.0);
    p.front = static_cast<int>(std::clamp<i64>(recipe.Int(at + "front", p.front), 0, 9));
    p.back = static_cast<int>(std::clamp<i64>(recipe.Int(at + "back", p.back), 0, 6));
    // The client's own text limits.
    p.name.resize(std::min<std::size_t>(p.name.size(), 127));
    p.text.resize(std::min<std::size_t>(p.text.size(), 511));

    std::string problem;
    // 1-86 are in the client's table of Microsoft offers, and 777 is what it opens a pack card with.
    if (p.id <= 86 || p.id > 32767 || p.id == 777) problem = "id must be 87 to 32767, and not 777";
    else if (ids.contains(p.id)) problem = "another pack has its id";
    else if (p.price <= 0) problem = "price must be over 0";
    else if (p.cards < 1 || p.cards > kUnassignedMax) problem = "cards must be 1 to 40";
    else if (!(p.odds[0] + p.odds[1] + p.odds[2] > 0)) problem = "odds need three numbers, not all 0";
    if (!problem.empty()) {
      if (problems) problems->push_back("store.packs." + name + ": " + problem);
      continue;
    }
    ids.insert(p.id);
    packs.push_back(std::move(p));
  }
  return packs;
}

std::vector<const CatalogCard*> DrawPack(const Catalog& catalog, const PackType& pack, Random& random) {
  // Each card's tier: by the odds, then the worst cards raised until the guarantees hold.
  const std::vector<double> odds(pack.odds.begin(), pack.odds.end());
  std::vector<int> tiers;
  for (int k = 0; k < pack.cards; ++k) tiers.push_back(1 + std::max(0, PickWeighted(odds, random)));
  std::sort(tiers.begin(), tiers.end());
  for (int tier = 3; tier >= 2; --tier) {
    int have = static_cast<int>(std::count_if(tiers.begin(), tiers.end(), [&](int t) { return t >= tier; }));
    for (std::size_t k = tiers.size(); k-- > 0 && have < pack.guarantee[tier - 1];)
      if (tiers[k] < tier) {
        tiers[k] = tier;
        ++have;
      }
    std::sort(tiers.begin(), tiers.end());
  }
  std::vector<bool> rare;
  for (int k = 0; k < pack.cards; ++k) rare.push_back(Unit(random) < pack.rare);
  int rares = static_cast<int>(std::count(rare.begin(), rare.end(), true));
  for (std::size_t k = rare.size(); k-- > 0 && rares < pack.rare_guarantee;)  // the best cards first
    if (!rare[k]) {
      rare[k] = true;
      ++rares;
    }

  // Positions come out of a bag with a team's mix: 10 skaters to a goalie.
  std::vector<int> bag;
  const auto next_position = [&] {
    if (bag.empty()) {
      bag = {kCenter, kCenter, kLeftWing, kLeftWing, kRightWing, kRightWing,
             kLeftDefense, kLeftDefense, kRightDefense, kRightDefense, kGoalie};
      Shuffle(bag, random);
    }
    const int position = bag.back();
    bag.pop_back();
    return position;
  };

  Drawer drawer(catalog, pack.falloff, random);
  std::vector<const CatalogCard*> out;
  for (std::size_t k = tiers.size(); k-- > 0;) {
    const int position = next_position();
    const CatalogCard* card = nullptr;
    for (int tier : Drawer::Nearest(tiers[k])) {
      if (rare[k]) card = drawer.Pick(tier, position, true);
      if (!card && rare[k]) card = drawer.Pick(tier, -1, true);
      if (!card) card = drawer.Pick(tier, position, false);
      if (!card) card = drawer.Pick(tier, -1, false);
      if (card) break;
    }
    if (card) out.push_back(card);
  }
  return out;
}

std::vector<const CatalogCard*> DrawStarter(const Catalog& catalog, const Recipe& recipe, Random& random) {
  static constexpr std::array<int, 6> kCards = {5, 5, 5, 4, 4, 3};  // 4 4 4 3 3 2 dressed, and a spare each
  std::vector<int> positions;
  for (int p = 0; p < 6; ++p) positions.insert(positions.end(), kCards[p], p);
  static_assert(5 + 5 + 5 + 4 + 4 + 3 <= kNoSquadMaxPlayers);
  Shuffle(positions, random);

  const i64 gold = recipe.Int("store.new_player.gold", 1);
  const i64 silver = recipe.Int("store.new_player.silver", 5);
  const int max_rating = static_cast<int>(recipe.Int("store.new_player.max_rating", 80));
  Drawer drawer(catalog, std::clamp(recipe.Num("store.new_player.falloff", 0.9), 0.5, 1.0), random);
  std::vector<const CatalogCard*> out;
  for (std::size_t k = 0; k < positions.size(); ++k) {
    const i64 n = static_cast<i64>(k);
    const int wanted = n < gold ? 3 : n < gold + silver ? 2 : 1;
    const CatalogCard* card = nullptr;
    for (int tier : Drawer::Nearest(wanted))
      if (!card) card = drawer.Pick(tier, positions[k], false, max_rating);
    for (int tier : Drawer::Nearest(wanted))  // a full squad matters more than the cap
      if (!card) card = drawer.Pick(tier, positions[k], false);
    if (!card) return {};
    out.push_back(card);
  }
  return out;
}

}  // namespace nhllegacy::hut
