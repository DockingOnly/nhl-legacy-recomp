#include "save_format.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>

namespace nhllegacy::hut {
namespace {

using tdf::Bytes;
using tdf::ListValue;
using tdf::Tag;
using tdf::Type;
using tdf::Value;

constexpr std::size_t kHeader = 20;

constexpr std::array<u32, 256> CrcTable() {
  std::array<u32, 256> table{};
  for (u32 n = 0; n < 256; ++n) {
    u32 c = n;
    for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    table[n] = c;
  }
  return table;
}
constexpr auto kCrc = CrcTable();

u64 Get(std::span<const u8> data, std::size_t at, int bytes) {
  u64 v = 0;
  for (int i = bytes - 1; i >= 0; --i) v = (v << 8) | data[at + i];
  return v;
}

void Put(Bytes& out, std::size_t at, u64 v, int bytes) {
  for (int i = 0; i < bytes; ++i) out[at + i] = static_cast<u8>(v >> (8 * i));
}

// --- every member, named once for writing and reading ----------------------------------------

template <class C, class F>
void CardMembers(C& c, F&& f) {
  f("CID", c.cid), f("DBID", c.dbid), f("CDTP", c.deck), f("SUB", c.sub), f("POSI", c.position);
  f("RTNG", c.rating), f("GRAD", c.level), f("RARE", c.rare), f("FREE", c.free), f("CAID", c.totw);
  f("TMID", c.team), f("PTID", c.original_team), f("JERS", c.jersey), f("CTCY", c.captaincy);
  f("USRE", c.contract), f("FTNS", c.career), f("INJT", c.injury_type), f("INJG", c.injury_games);
  f("FORM", c.form), f("MORL", c.training_slots), f("TRUD", c.training_used);
  f("TRDR", c.training_duration), f("CDST", c.state), f("PRIC", c.price), f("SCAP", c.salary);
  f("OWNR", c.owners), f("TIME", c.issued), f("ATTR", c.attributes), f("STAT", c.stats);
  f("TRNG", c.training), f("AIAT", c.boosts), f("STRD", c.strings), f("BMON", c.birth_month);
  f("BDAY", c.birth_day), f("AVAL", c.available), f("RPOS", c.roster_position);
  f("RJER", c.roster_jersey), f("RCAP", c.roster_captaincy);
}

template <class S, class F>
void SquadMembers(S& s, F&& f) {
  f("SQID", s.id), f("NAME", s.name), f("PLRS", s.players), f("LINE", s.lines), f("RTNG", s.rating);
  f("ROFF", s.offense), f("RDEF", s.defense), f("RGK", s.goalie), f("CHEM", s.chemistry);
  f("FORM", s.formation), f("MNGR", s.manager), f("PTNT", s.patent), f("SLRY", s.salary);
}

// Everything but the two lists of records.
template <class P, class F>
void PlayerMembers(P& p, F&& f) {
  f("CRTD", p.created), f("RSTR", p.roster), f("CRED", p.credits), f("VESC", p.version_escrow);
  f("VGEN", p.version_general), f("VUNA", p.version_unassigned), f("GAMR", p.gamer_info);
  f("NCID", p.next_card_id), f("NSID", p.next_squad_id), f("ACTV", p.active_squad);
}

struct Writer {
  Fields& out;

  template <class T>
    requires std::is_integral_v<T>
  void operator()(Tag tag, const T& v) { out.push_back(tdf::I(tag, static_cast<i64>(v))); }
  void operator()(Tag tag, const std::string& v) { out.push_back(tdf::S(tag, v)); }
  void operator()(Tag tag, const Fields& v) { out.push_back(tdf::Struct(tag, v)); }
  void operator()(Tag tag, const std::vector<i64>& v) { out.push_back(tdf::Ints(tag, v)); }
  void operator()(Tag tag, const std::vector<std::string>& v) { out.push_back(tdf::Strings(tag, v)); }
  void operator()(Tag tag, const std::array<int, 5>& v) {
    out.push_back(tdf::Ints(tag, std::vector<i64>(v.begin(), v.end())));
  }
  void operator()(Tag tag, const std::vector<std::pair<int, int>>& v) {
    std::vector<i64> flat;
    for (const auto& [id, boost] : v) flat.push_back(id), flat.push_back(boost);
    out.push_back(tdf::Ints(tag, flat));
  }
};

// A member the file doesn't have keeps its default.
struct Reader {
  const Fields& in;

  template <class T>
  const T* Get(Tag tag) const {
    const Field* f = tdf::Find(in, tag);
    return f ? f->value.Get<T>() : nullptr;
  }
  template <class T>
    requires std::is_integral_v<T>
  void operator()(Tag tag, T& v) {
    if (const i64* n = Get<i64>(tag)) v = static_cast<T>(*n);
  }
  void operator()(Tag tag, std::string& v) {
    if (const auto* s = Get<std::string>(tag)) v = *s;
  }
  void operator()(Tag tag, Fields& v) {
    if (const auto* s = Get<Fields>(tag)) v = *s;
  }
  void operator()(Tag tag, std::vector<i64>& v) {
    const auto* list = Get<ListValue>(tag);
    if (!list) return;
    v.clear();
    for (const Value& item : list->items)
      if (const i64* n = item.Get<i64>()) v.push_back(*n);
  }
  void operator()(Tag tag, std::vector<std::string>& v) {
    const auto* list = Get<ListValue>(tag);
    if (!list) return;
    v.clear();
    for (const Value& item : list->items)
      if (const auto* s = item.Get<std::string>()) v.push_back(*s);
  }
  void operator()(Tag tag, std::array<int, 5>& v) {
    std::vector<i64> list;
    (*this)(tag, list);
    for (std::size_t k = 0; k < v.size() && k < list.size(); ++k) v[k] = static_cast<int>(list[k]);
  }
  void operator()(Tag tag, std::vector<std::pair<int, int>>& v) {
    std::vector<i64> flat;
    (*this)(tag, flat);
    v.clear();
    for (std::size_t k = 0; k + 1 < flat.size(); k += 2)
      v.emplace_back(static_cast<int>(flat[k]), static_cast<int>(flat[k + 1]));
  }
};

template <class T, class Members>
void ReadRecords(const Fields& body, Tag tag, std::vector<T>& out, Members members) {
  const Field* f = tdf::Find(body, tag);
  const auto* list = f ? f->value.Get<ListValue>() : nullptr;
  if (!list) return;
  out.reserve(list->items.size());
  for (const Value& item : list->items)
    if (const auto* fields = item.Get<Fields>()) members(out.emplace_back(), Reader{*fields});
}

Fields Body(const PlayerSave& p) {
  Fields body;
  PlayerMembers(p, Writer{body});

  std::vector<Fields> cards(p.cards.size());
  for (std::size_t i = 0; i < p.cards.size(); ++i) {
    cards[i].reserve(40);
    CardMembers(p.cards[i], Writer{cards[i]});
  }
  body.push_back(tdf::Structs("CARD", std::move(cards)));

  std::vector<Fields> squads(p.squads.size());
  for (std::size_t i = 0; i < p.squads.size(); ++i) SquadMembers(p.squads[i], Writer{squads[i]});
  body.push_back(tdf::Structs("SQDS", std::move(squads)));

  std::vector<std::pair<Value, Value>> settings, sections;
  for (const auto& [name, value] : p.settings) settings.emplace_back(name, value);
  for (const auto& [name, fields] : p.sections) sections.emplace_back(name, fields);
  body.push_back(tdf::Map("SETT", Type::String, Type::String, std::move(settings)));
  body.push_back(tdf::Map("SECT", Type::String, Type::Struct, std::move(sections)));
  return body;
}

PlayerSave FromBody(const Fields& body) {
  PlayerSave p;
  PlayerMembers(p, Reader{body});
  ReadRecords(body, "CARD", p.cards, [](Card& c, Reader r) { CardMembers(c, r); });
  ReadRecords(body, "SQDS", p.squads, [](Squad& s, Reader r) { SquadMembers(s, r); });
  for (Squad& s : p.squads) {  // handlers index these by slot
    s.players.resize(kSquadPlayers, 0);
    s.lines.resize(kSquadLines, kNoCard);
  }
  const auto entries = [&](Tag tag, auto&& add) {
    const Field* f = tdf::Find(body, tag);
    const auto* map = f ? f->value.Get<tdf::MapValue>() : nullptr;
    if (!map) return;
    for (std::size_t i = 0; i + 1 < map->items.size(); i += 2)
      if (const auto* name = map->items[i].Get<std::string>()) add(*name, map->items[i + 1]);
  };
  entries("SETT", [&](const std::string& name, const Value& v) {
    if (const auto* text = v.Get<std::string>()) p.settings[name] = *text;
  });
  entries("SECT", [&](const std::string& name, const Value& v) {
    if (const auto* fields = v.Get<Fields>()) p.sections[name] = *fields;
  });
  return p;
}

}  // namespace

u32 SaveChecksum(std::span<const u8> file) {
  u32 c = 0xFFFFFFFFu;
  // Bytes 4-15 (version and size) and the body; not the magic, not the checksum itself.
  for (std::size_t i = 4; i < file.size(); ++i) {
    if (i == 16) i = kHeader;
    if (i >= file.size()) break;
    c = kCrc[(c ^ file[i]) & 0xFF] ^ (c >> 8);
  }
  return c ^ 0xFFFFFFFFu;
}

Bytes EncodeSave(const PlayerSave& save) {
  Bytes file(kHeader);
  tdf::Encode(Body(save), file);
  if (!tdf::Decode(std::span<const u8>(file).subspan(kHeader)))
    throw std::logic_error("the save would not read back");
  std::memcpy(file.data(), "NHUT", 4);
  Put(file, 4, kSaveVersion, 4);
  Put(file, 8, file.size() - kHeader, 8);
  Put(file, 16, SaveChecksum(file), 4);
  return file;
}

SaveRead DecodeSave(std::span<const u8> file, PlayerSave& save) {
  if (file.size() < kHeader || std::memcmp(file.data(), "NHUT", 4) != 0) return SaveRead::kDamaged;
  if (Get(file, 8, 8) != file.size() - kHeader) return SaveRead::kDamaged;
  if (Get(file, 16, 4) != SaveChecksum(file)) return SaveRead::kDamaged;
  const u64 version = Get(file, 4, 4);
  if (version > kSaveVersion) return SaveRead::kNewer;
  if (version == 0) return SaveRead::kDamaged;
  const auto body = tdf::Decode(file.subspan(kHeader));
  if (!body) return SaveRead::kDamaged;
  save = FromBody(*body);
  return SaveRead::kOk;
}

}  // namespace nhllegacy::hut
