#include "squad.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace nhllegacy::hut {

namespace {

const std::vector<std::string>& SlotNames() {
  static const std::vector<std::string> names = [] {
    std::vector<std::string> n;
    for (int l = 1; l <= 4; ++l)
      for (const char* p : {"lw", "c", "rw"}) n.push_back("l" + std::to_string(l) + p);
    for (int l = 1; l <= 3; ++l)
      for (const char* p : {"ld", "rd"}) n.push_back("l" + std::to_string(l) + p);
    for (int u = 1; u <= 2; ++u)
      for (const char* p : {"lw", "c", "rw", "ld", "rd"}) n.push_back("pp" + std::to_string(u) + p);
    for (const char* unit : {"pp4_", "pk4_"})
      for (int u = 1; u <= 2; ++u)
        for (const char* p : {"c", "lw", "ld", "rd"}) n.push_back(unit + std::to_string(u) + p);
    for (int u = 1; u <= 2; ++u)
      for (const char* p : {"c", "ld", "rd"}) n.push_back("pk3_" + std::to_string(u) + p);
    for (const char* s : {"g1", "g2", "x1", "x2", "s1", "s2", "s3", "s4", "s5"}) n.push_back(s);
    return n;
  }();
  return names;
}

// Half to even, as Python's round(), so squads match hut.py's.
int Mean(const std::vector<const Card*>& group) {
  if (group.empty()) return 0;
  double sum = 0;
  for (const Card* c : group) sum += c->rating;
  return static_cast<int>(std::nearbyint(sum / static_cast<double>(group.size())));
}

}  // namespace

int LineSlot(std::string_view name) {
  const auto& names = SlotNames();
  const auto it = std::find(names.begin(), names.end(), name);
  return it == names.end() ? -1 : static_cast<int>(it - names.begin());
}

std::string_view LineSlotName(int slot) {
  const auto& names = SlotNames();
  return slot >= 0 && slot < static_cast<int>(names.size()) ? names[slot] : std::string_view{};
}

void RateSquad(Squad& squad, const std::vector<const Card*>& dressed) {
  std::vector<const Card*> forwards, defense, goalies;
  for (const Card* c : dressed) {
    if (c->position == kGoalie) goalies.push_back(c);
    else if (c->position == kLeftDefense || c->position == kRightDefense) defense.push_back(c);
    else forwards.push_back(c);
  }
  squad.rating = Mean(dressed);
  squad.offense = Mean(forwards);
  squad.defense = Mean(defense);
  squad.goalie = Mean(goalies);
}

Squad BuildSquad(const std::vector<Card>& cards) {
  std::array<std::vector<const Card*>, 6> by_position;
  for (const Card& c : cards)
    if (c.IsPlayer() && c.available && c.position >= 0 && c.position < 6)
      by_position[c.position].push_back(&c);
  for (auto& group : by_position)
    std::stable_sort(group.begin(), group.end(),
                     [](const Card* a, const Card* b) { return a->rating > b->rating; });
  static constexpr std::array<int, 6> kDressed = {4, 4, 4, 3, 3, 2};

  Squad squad;
  std::vector<const Card*> order;
  const auto put = [&](const std::string& slot, const Card* card) {
    if (!card) return;
    auto it = std::find(order.begin(), order.end(), card);
    if (it == order.end()) it = order.insert(order.end(), card);
    squad.lines[LineSlot(slot)] = it - order.begin();
  };
  const auto nth = [&](int position, int n) -> const Card* {
    const auto& group = by_position[position];
    return n < static_cast<int>(group.size()) && n < kDressed[position] ? group[n] : nullptr;
  };

  for (int n = 0; n < 4; ++n) {
    const std::string line = "l" + std::to_string(n + 1);
    put(line + "lw", nth(kLeftWing, n));
    put(line + "c", nth(kCenter, n));
    put(line + "rw", nth(kRightWing, n));
  }
  for (int n = 0; n < 3; ++n) {
    const std::string line = "l" + std::to_string(n + 1);
    put(line + "ld", nth(kLeftDefense, n));
    put(line + "rd", nth(kRightDefense, n));
  }
  put("g1", nth(kGoalie, 0));
  put("g2", nth(kGoalie, 1));
  // The first two lines and pairs take the special teams: power play, 4 on 4 and penalty kill.
  for (int u = 0; u < 2; ++u) {
    const std::string n = std::to_string(u + 1);
    const Card *lw = nth(kLeftWing, u), *c = nth(kCenter, u), *rw = nth(kRightWing, u),
               *ld = nth(kLeftDefense, u), *rd = nth(kRightDefense, u);
    put("pp" + n + "lw", lw);
    put("pp" + n + "c", c);
    put("pp" + n + "rw", rw);
    put("pp" + n + "ld", ld);
    put("pp" + n + "rd", rd);
    for (const char* unit : {"pp4_", "pk4_"}) {
      put(unit + n + "c", c);
      put(unit + n + "lw", rw);
      put(unit + n + "ld", ld);
      put(unit + n + "rd", rd);
    }
    put("pk3_" + n + "c", c);
    put("pk3_" + n + "ld", ld);
    put("pk3_" + n + "rd", rd);
  }
  put("x1", nth(kLeftWing, 0));
  put("x2", nth(kCenter, 0));
  put("s1", nth(kLeftWing, 0));
  put("s2", nth(kCenter, 0));
  put("s3", nth(kRightWing, 0));
  put("s4", nth(kLeftDefense, 0));
  put("s5", nth(kRightDefense, 0));

  RateSquad(squad, order);
  std::size_t next = 0;
  for (const Card* c : order) squad.players[next++] = c->cid;
  int reserves = 0;
  for (int p = 0; p < kGoalie; ++p)
    for (std::size_t n = kDressed[p]; n < by_position[p].size() && reserves < 7; ++n, ++reserves)
      squad.players[next++] = by_position[p][n]->cid;
  return squad;
}

}  // namespace nhllegacy::hut
