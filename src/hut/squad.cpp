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
  static constexpr std::array<std::size_t, 6> kDressed = {4, 4, 4, 3, 3, 2};
  std::array<std::vector<const Card*>, 6> picked;
  std::vector<const Card*> spare;
  for (int p = 0; p < 6; ++p) {
    const auto& group = by_position[p];
    const std::size_t n = std::min(group.size(), kDressed[p]);
    picked[p].assign(group.begin(), group.begin() + static_cast<std::ptrdiff_t>(n));
    if (p != kGoalie) spare.insert(spare.end(), group.begin() + static_cast<std::ptrdiff_t>(n), group.end());
  }
  const auto is_defense = [](int position) { return position == kLeftDefense || position == kRightDefense; };
  for (int p = 0; p < kGoalie; ++p)
    while (picked[p].size() < kDressed[p] && !spare.empty()) {
      const auto best = std::max_element(spare.begin(), spare.end(), [&](const Card* a, const Card* b) {
        const bool a_fits = is_defense(a->position) == is_defense(p), b_fits = is_defense(b->position) == is_defense(p);
        return a_fits != b_fits ? b_fits : a->rating < b->rating;
      });
      picked[p].push_back(*best);
      spare.erase(best);
    }

  Squad squad;
  std::vector<const Card*> order;  // the skaters, by place
  const auto put = [&](const std::string& slot, const Card* card) {
    if (!card) return;
    auto it = std::find(order.begin(), order.end(), card);
    if (it == order.end()) it = order.insert(order.end(), card);
    squad.lines[LineSlot(slot)] = it - order.begin();
  };
  const auto nth = [&](int position, std::size_t n) -> const Card* {
    return n < picked[position].size() ? picked[position][n] : nullptr;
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

  for (std::size_t n = 0; n < order.size(); ++n) squad.players[n] = order[n]->cid;
  for (std::size_t n = 0; n < picked[kGoalie].size(); ++n) {
    squad.players[kSquadSkaters + n] = picked[kGoalie][n]->cid;
    squad.lines[LineSlot(n ? "g2" : "g1")] = static_cast<i64>(kSquadSkaters + n);
    order.push_back(picked[kGoalie][n]);
  }
  RateSquad(squad, order);
  std::size_t next = kSquadDressed;
  for (std::size_t n = 0; n < spare.size() && n < 7; ++n) squad.players[next++] = spare[n]->cid;
  return squad;
}

void ArrangeSquad(Squad& squad, const std::function<const Card*(i64)>& find) {
  squad.players.resize(kSquadPlayers, 0);
  squad.lines.resize(kSquadLines, kNoCard);
  std::array<const Card*, kSquadPlayers> who{};
  std::array<int, kSquadPlayers> from{};  // the place each came from
  for (int n = 0; n < kSquadPlayers; ++n) {
    const i64 cid = squad.players[n];
    const Card* card = cid > 0 ? find(cid) : nullptr;
    if (card && card->IsPlayer() && std::find(who.begin(), who.begin() + n, card) == who.begin() + n) who[n] = card;
    from[n] = n;
  }
  const auto is_goalie = [&](int n) { return who[n] && who[n]->position == kGoalie; };
  const auto is_skater = [&](int n) { return who[n] && who[n]->position != kGoalie; };
  const auto trade = [&](int a, int b) {
    std::swap(who[a], who[b]);
    std::swap(from[a], from[b]);
  };
  const auto empty_place = [&](int first, int last) {
    for (int n = first; n < last; ++n)
      if (!who[n]) return n;
    return -1;
  };
  for (int n = 0; n < kSquadSkaters; ++n) {
    if (!is_goalie(n)) continue;
    int to = -1;
    for (int g = kSquadSkaters; g < kSquadDressed && to < 0; ++g)
      if (!is_goalie(g)) to = g;
    if (to < 0) to = empty_place(kSquadDressed, kSquadPlayers);
    if (to < 0) who[n] = nullptr;
    else trade(n, to);
  }
  for (int g = kSquadSkaters; g < kSquadDressed; ++g) {
    if (!is_skater(g)) continue;
    int to = empty_place(0, kSquadSkaters);
    if (to < 0) to = empty_place(kSquadDressed, kSquadPlayers);
    if (to < 0) who[g] = nullptr;
    else trade(g, to);
  }

  std::array<int, kSquadPlayers> now{};
  for (int n = 0; n < kSquadPlayers; ++n) {
    squad.players[n] = who[n] ? who[n]->cid : 0;
    now[from[n]] = n;
  }
  const int g1 = LineSlot("g1"), g2 = LineSlot("g2");
  for (int k = 0; k < kSquadLines; ++k) {
    i64& slot = squad.lines[k];
    if (slot >= 0 && slot < kSquadPlayers) slot = now[slot];
    if (slot < 0 || slot >= kSquadDressed) slot = kNoCard;
    else if (k == g1 || k == g2 ? !is_goalie(static_cast<int>(slot)) : !is_skater(static_cast<int>(slot))) slot = kNoCard;
  }
  for (int g = 0; g < 2; ++g) {
    i64& slot = squad.lines[g ? g2 : g1];
    const i64 other = squad.lines[g ? g1 : g2];
    for (int n = kSquadSkaters; n < kSquadDressed && slot < 0; ++n)
      if (is_goalie(n) && n != other) slot = n;
  }
}

}  // namespace nhllegacy::hut
