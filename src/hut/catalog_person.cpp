#include "catalog_person.h"

#include <algorithm>
#include <numeric>
#include <tuple>
#include <vector>

namespace nhllegacy::hut {

namespace {

// U+00C0-U+017F without their accents, two bytes of UTF-8 each; '.' is dropped.
constexpr std::string_view kLatin1 =
    "aaaaaaaceeeeiiii"
    "dnooooo.ouuuuypsaaaaaaaceeeeiiii"
    "dnooooo.ouuuuypy";
constexpr std::string_view kLatinA =
    "aaaaaaccccccccdd"
    "ddeeeeeeeeeegggg"
    "gggghhhhiiiiiiii"
    "iiiijjkkklllllll"
    "lllnnnnnnnnnoooo"
    "oooorrrrrrssssss"
    "ssttttttuuuuuuuu"
    "uuuuwwyyyzzzzzzs";
static_assert(kLatin1.size() == 64 && kLatinA.size() == 128);

struct Key {
  int month, day;
  std::string last;
  bool operator<(const Key& o) const {
    return std::tie(month, day, last) < std::tie(o.month, o.day, o.last);
  }
};

}  // namespace

std::string FoldName(std::string_view name) {
  std::string out;
  for (std::size_t k = 0; k < name.size(); ++k) {
    const u8 c = static_cast<u8>(name[k]);
    if (c >= 'A' && c <= 'Z') {
      out += static_cast<char>(c + 32);
    } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
      out += static_cast<char>(c);
    } else if (c >= 0xC3 && c <= 0xC5 && k + 1 < name.size()) {
      const u32 code = (c & 0x1Fu) << 6 | (static_cast<u8>(name[++k]) & 0x3F);
      const char plain = code < 0x100 ? kLatin1[code - 0xC0] : kLatinA[code - 0x100];
      if (plain != '.') out += plain;
    } else if (c >= 0x80) {
      out += static_cast<char>(c);  // another script: compared as it is
    }
  }
  return out;
}

void IndexPeople(Catalog& catalog) {
  std::vector<Key> keys;
  keys.reserve(catalog.cards.size());
  for (const CatalogCard& c : catalog.cards)
    keys.push_back({c.birth_month, c.birth_day, FoldName(c.last_name)});
  catalog.by_person.resize(catalog.cards.size());
  std::iota(catalog.by_person.begin(), catalog.by_person.end(), 0);
  std::stable_sort(catalog.by_person.begin(), catalog.by_person.end(),
                   [&](int a, int b) { return keys[a] < keys[b]; });
}

const CatalogCard* FindPerson(const Catalog& catalog, const Card& card) {
  if (card.strings.size() < 2) return nullptr;
  const std::string first = FoldName(card.strings[0]), last = FoldName(card.strings[1]);
  const int position = card.sub;

  std::vector<const CatalogCard*> found;
  const auto consider = [&](const CatalogCard& c) {
    const bool same_id = c.dbid == card.GameId();
    // A card made without a birthday (none of ours) is only itself: its own id and name.
    if (card.birth_month || card.birth_day) {
      if (c.birth_month != card.birth_month || c.birth_day != card.birth_day) return;
    } else if (!same_id) {
      return;
    }
    if (FoldName(c.last_name) == last && (same_id || FoldName(c.first_name) == first))
      found.push_back(&c);
  };
  if (catalog.by_person.size() != catalog.cards.size() || !(card.birth_month || card.birth_day)) {
    for (const CatalogCard& c : catalog.cards) consider(c);
  } else {
    const Key key{card.birth_month, card.birth_day, last};
    for (auto it = std::lower_bound(catalog.by_person.begin(), catalog.by_person.end(), key,
                                    [&](int at, const Key& k) {
                                      const CatalogCard& c = catalog.cards[at];
                                      return Key{c.birth_month, c.birth_day, FoldName(c.last_name)} < k;
                                    });
         it != catalog.by_person.end(); ++it) {
      const CatalogCard& c = catalog.cards[*it];
      if (c.birth_month != key.month || c.birth_day != key.day || FoldName(c.last_name) != last) break;
      consider(c);
    }
  }

  // Twins share all but the first name, so one written the same goes before the other spellings.
  const auto exact = [&](const CatalogCard* c) { return FoldName(c->first_name) == first; };
  if (std::any_of(found.begin(), found.end(), exact))
    std::erase_if(found, [&](const CatalogCard* c) { return !exact(c); });

  // Two people with one name and birthday: his own id, else the only one who plays his position,
  // else the only one of his kind (a goalie or not).
  if (found.size() <= 1) return found.empty() ? nullptr : found.front();
  const auto only = [&](auto fits) -> const CatalogCard* {
    const CatalogCard* one = nullptr;
    for (const CatalogCard* c : found) {
      if (!fits(*c)) continue;
      if (one) return nullptr;
      one = c;
    }
    return one;
  };
  if (const auto* c = only([&](const CatalogCard& c) { return c.dbid == card.GameId(); })) return c;
  if (const auto* c = only([&](const CatalogCard& c) { return c.position == position; })) return c;
  return only([&](const CatalogCard& c) { return (c.position == kGoalie) == (position == kGoalie); });
}

}  // namespace nhllegacy::hut
