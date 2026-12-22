#include "unit_roster_fake.h"

#include <algorithm>

#include "check.h"
#include "squad.h"

namespace hut_test {

namespace {

void Add16(std::vector<u8>& out, u32 v) {
  out.push_back(static_cast<u8>(v >> 8));
  out.push_back(static_cast<u8>(v));
}
void Add32(std::vector<u8>& out, u32 v) {
  Add16(out, v >> 16);
  Add16(out, v & 0xFFFF);
}
void Put32(std::vector<u8>& out, std::size_t at, u32 v) {
  for (int k = 0; k < 4; ++k) out[at + k] = static_cast<u8>(v >> (24 - 8 * k));
}

// The real tables' field names; the bits are the real ones too where they matter (6-bit ratings).
const std::vector<std::string> kLineNames = {
    "aAvX", "ctKP", "pfiv", "PGhZ", "PufE", "Adsx", "IkTY", "CLEN", "TbGw", "pOUV", "lxRC", "mxhB",
    "opNr", "bSAb", "BvDt", "OQOd", "Sxps", "Jmcc", "iXft", "OsHB", "tIqR", "sKFN", "jxQx", "Plxr",
    "BnOW", "MykP", "NYLL", "Onyv", "pPkW", "FMkb", "XBWz", "EGLX", "yoNB", "Auad", "ajIB", "BcVZ",
    "aRgN", "BWVK", "bjni", "AAai", "tmxm", "EMLM", "WZZk", "FGkk", "bNDE", "rrTM", "kQGw", "oOKP",
    "GtFK", "VSQu", "WPGf", "Imzy", "sNcy", "uklz", "XUMR", "pxVU", "vBOv", "AkyJ", "uAxS"};
const std::vector<std::string> kSkater = {
    "FUWe", "ckxF", "oskO", "pyYq", "YqOX", "oisw", "OTvp", "iCvN", "ShqX",
    "seUB", "kIjD", "KrwV", "gUBy", "ujcW", "VlLd", "oRUd", "fRaZ", "YqXz",
    "zRrS", "KQBB", "DCvJ", "bEdA", "TUty", "POYr", "ObeE", "Hvje"};
const std::vector<std::string> kGoalieFields = {
    "FUWe", "oskO", "pyYq", "fdgB", "Nhuq", "seUB", "kIjD", "nMNR", "DTrq", "ejux",
    "oRUd", "fRaZ", "UqhP", "LMNx", "SiKH", "oLxj", "bEdA", "vcIl", "mshm", "miXH"};

}  // namespace

u32 FakeTable::RecordSize() const {
  u32 bits = 1;  // the deleted bit
  for (const auto& f : text) bits += f.second;
  for (const auto& f : number) bits += f.second;
  return (bits + 31) / 32 * 4;
}

std::vector<u8> FakeTable::Fields() const {
  std::vector<u8> out;
  u32 at = 0;
  const auto add = [&](const std::pair<std::string, u32>& f, u32 type) {
    Add32(out, type);
    Add32(out, at);
    Add32(out, hut::TdbName(f.first));
    Add32(out, f.second);
    at += f.second;
  };
  for (const auto& f : text) add(f, 0);
  for (const auto& f : number) add(f, 3);
  return out;
}

std::vector<u8> FakeTable::Records() const {
  const u32 size = RecordSize();
  std::vector<u8> out;
  for (const FakeRow& row : rows) {
    std::vector<u8> record(size);
    u32 at = 0;
    for (const auto& [field, bits] : text) {
      if (const auto it = row.text.find(field); it != row.text.end())
        std::copy(it->second.begin(), it->second.end(), record.begin() + at / 8);
      at += bits;
    }
    const auto put = [&](u32 value, u32 bits) {
      for (u32 k = 0; k < bits; ++k, ++at)
        if (value >> (bits - 1 - k) & 1) record[at / 8] |= static_cast<u8>(0x80 >> at % 8);
    };
    for (const auto& [field, bits] : number) {
      const auto it = row.number.find(field);
      put(it == row.number.end() ? 0 : static_cast<u32>(it->second), bits);
    }
    if (row.deleted) record[size - 1] |= 1;
    out.insert(out.end(), record.begin(), record.end());
  }
  out.insert(out.end(), spare_rows * size, 0xDB);
  return out;
}

FakeRoster::FakeRoster() {
  bio.name = "cPbu";
  bio.text = {{"PedH", 200}, {"RMbQ", 200}};
  bio.number = {{"BSXd", 8}, {"NYKk", 1}, {"aljv", 3}, {"pkRG", 1},
                {"tRVs", 7}, {"pLKJ", 4}, {"iwsK", 5}, {"zIBw", 14}};
  skater.name = "yvSd";
  for (const auto& f : kSkater) skater.number.emplace_back(f, 6);
  skater.number.emplace_back("zIBw", 14);
  goalie.name = "yuHm";
  for (const auto& f : kGoalieFields) goalie.number.emplace_back(f, 6);
  goalie.number.emplace_back("zIBw", 14);
  index.name = "caBZ";
  index.number = {{"BERR", 2}, {"qEfv", 14}, {"qFky", 14}};
  spot.name = "ulGe";
  spot.number = {{"BSXd", 8}, {"TWSX", 14}, {"tRVs", 7}, {"lcCm", 2}, {"jZSh", 1}};
  for (const auto& f : kLineNames) spot.number.emplace_back(f, 1);
  team.name = "ttOk";
  team.text = {{"JkmY", 400}, {"nnsx", 96}};
  team.number = {{"jjMx", 4}, {"NYKk", 1}, {"qEfv", 8}};
  jersey.name = "wgjx";
  jersey.number = {{"MSFy", 1}, {"gXCm", 8}, {"gZuU", 3}, {"xnYt", 5}};

  const struct {
    const char *name, *abbreviation;
    int index, league, active;
  } teams[] = {{"Testville Moose", "TMO", 0, 0, 1}, {"Sampleton Owls", "SOW", 1, 0, 1},
               {"Minor Mice", "MMI", 40, 1, 1},     {"Nowhereland", "NWL", 41, 8, 1},
               {"Unused", "UNU", 42, 13, 0}};
  for (const auto& t : teams) {
    FakeRow& r = team.Add();
    r.text = {{"JkmY", t.name}, {"nnsx", t.abbreviation}};
    r.number = {{"jjMx", t.league}, {"NYKk", t.active}, {"qEfv", t.index}};
  }

  Jersey(0, 6, 1);
  Jersey(0, 0, 1, false);
  Jersey(0, 0, 4);
  Jersey(0, 1, 5);
  Jersey(1, 1, 10);
  Jersey(1, 0, 9);
  Jersey(1, 2, 11);
  Jersey(40, 0, 2);
  Jersey(2, 0, 30);  // a row's number, no team's index
  Jersey(0, 1, 31);
  jersey.rows.back().deleted = true;

  // Four lines, three pairs, two goalies and a spare a club, 90 down to 71 by line.
  for (int club = 0; club < 2; ++club) {
    int id = 100 + club * 100;
    const auto unit = [&](int position, int rating, std::vector<std::string> lines, int line) {
      if (line < 2)
        for (const char* special : {"pp", "pp4_", "pk4_", "pk3_"})
          for (const char* suffix : {"lw", "c", "rw", "ld", "rd"})
            if (lines[0].substr(2) == suffix)
              lines.push_back(special + std::to_string(line + 1) + suffix);
      // The shorter units have no right wing; the first two lines' skaters shoot first.
      std::erase_if(lines, [](const std::string& l) { return hut::LineSlot(l) < 0; });
      Player(id, position, rating - club, club);
      Spot(club, id++, lines);
    };
    for (int line = 0; line < 4; ++line) {
      const std::string l = "l" + std::to_string(line + 1);
      unit(1, 88 - line * 4, {l + "lw"}, line);
      unit(0, 90 - line * 4, line ? std::vector<std::string>{l + "c"}
                                  : std::vector<std::string>{l + "c", "x1", "s1", "s2"}, line);
      unit(2, 86 - line * 4, line ? std::vector<std::string>{l + "rw"}
                                  : std::vector<std::string>{l + "rw", "x2", "s3", "s4", "s5"}, line);
    }
    for (int pair = 0; pair < 3; ++pair) {
      const std::string l = "l" + std::to_string(pair + 1);
      unit(3, 85 - pair * 5, {l + "ld"}, pair);
      unit(3, 84 - pair * 5, {l + "rd"}, pair);
      Bio(id - 1).number["pkRG"] = 1;
    }
    unit(4, 87, {"g1"}, 9);
    unit(4, 75, {"g2"}, 9);
    Player(id, 0, 60, club);
    Spot(club, id, {}, false);
  }
  spot.rows[1].number["lcCm"] = 1;  // club 0's first centre
  spot.rows[0].number["lcCm"] = 2;

  Player(300, 1, 66, 2);
  Spot(2, 300, {"l1lw"});
  Player(301, 0, 64, 3);
  Spot(3, 301, {"l1c"});
  Player(302, 4, 65, -1);
  Player(303, 0, 70, -1);
  Bio(303).number["NYKk"] = 0;
  Player(304, 0, 70, -1);
  Bio(304).deleted = true;
  Player(305, 0, 70, -1);
  index.rows.back().number["BERR"] = 1;
  Player(306, 0, 70, -1);
  skater.rows.pop_back();
  // A star is on the national team too, with another number.
  Spot(3, 101, {"l2c"});
  spot.rows.back().number["tRVs"] = 77;
}

void FakeRoster::Player(int id, int position, int rating, int team_row) {
  FakeRow& b = bio.Add();
  b.text = {{"PedH", "First" + std::to_string(id)}, {"RMbQ", "Last" + std::to_string(id)}};
  b.number = {{"BSXd", team_row + 1}, {"NYKk", 1},          {"aljv", position},
              {"tRVs", id % 98 + 1},  {"pLKJ", id % 12},    {"iwsK", id % 28},
              {"zIBw", id}};
  FakeTable& t = position == 4 ? goalie : skater;
  FakeRow& r = t.Add();
  for (const auto& f : t.number) r.number[f.first] = rating - 36;
  r.number["zIBw"] = id;
  FakeRow& i = index.Add();
  i.number = {{"qEfv", id + 5000}, {"qFky", id}};
}

void FakeRoster::Spot(int team_row, int id, const std::vector<std::string>& lines, bool dressed) {
  FakeRow& s = spot.Add();
  s.number = {{"BSXd", team_row}, {"TWSX", id + 5000}, {"tRVs", id % 98 + 1}, {"jZSh", dressed}};
  for (const std::string& l : lines) s.number[kLineNames[hut::LineSlot(l)]] = 1;
}

void FakeRoster::Jersey(int team_index, int slot, int number, bool is_default) {
  jersey.Add().number = {{"MSFy", is_default}, {"gXCm", team_index}, {"gZuU", slot}, {"xnYt", number}};
}

FakeRow& FakeRoster::Bio(int id) {
  return *std::find_if(bio.rows.begin(), bio.rows.end(),
                       [&](FakeRow& r) { return r.number["zIBw"] == id; });
}

std::vector<u8> FakeRoster::File() {
  std::vector<u8> out = {'D', 'B', 0, 8}, body;
  out.resize(0x10);
  const auto tables = Tables();
  Add32(out, static_cast<u32>(tables.size()));
  Add32(out, 0);
  for (const FakeTable* t : tables) {
    Add32(out, hut::TdbName(t->name));
    Add32(out, static_cast<u32>(body.size()));
    const u32 count = static_cast<u32>(t->rows.size());
    Add32(body, 0);
    Add32(body, 0);
    Add32(body, t->RecordSize());
    Add32(body, t->RecordSize() * 8 - 1);
    Add32(body, 0);
    Add16(body, count + t->spare_rows);
    Add16(body, count);
    Add32(body, 0);
    body.push_back(static_cast<u8>(t->text.size() + t->number.size()));
    body.resize(body.size() + 11);
    for (const auto& part : {t->Fields(), t->Records()}) body.insert(body.end(), part.begin(), part.end());
  }
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

std::shared_ptr<hut::RosterSnapshot> FakeRoster::Snapshot(std::string_view version) {
  const std::vector<u8> file = File();
  std::vector<hut::TdbTable> tables;
  CHECK_EQ(hut::ReadTdbFile(file, tables), std::string());
  std::string why;
  auto out = hut::DecodeRoster(tables, version, why);
  CHECK_EQ(why, std::string());
  return out;
}

const u8* FakeGuest::At(u32 address, u32 size) const {
  auto it = blocks_.upper_bound(address);
  if (it == blocks_.begin()) return nullptr;
  --it;
  const u32 offset = address - it->first;
  if (offset >= it->second.size() || size > it->second.size() - offset) return nullptr;
  return it->second.data() + offset;
}
void FakeGuest::Set32(u32 address, u32 value) {
  for (int k = 0; k < 4; ++k) Set8(address + k, static_cast<u8>(value >> (24 - 8 * k)));
}
void FakeGuest::Set8(u32 address, u8 value) { *const_cast<u8*>(At(address, 1)) = value; }

FakeGuest PutInGuest(FakeRoster& roster) {
  FakeGuest g;
  const auto words = [](std::size_t bytes) { return std::vector<u8>(bytes); };
  g.Put(0x83D93ADC, words(4));
  g.Set32(0x83D93ADC, 0x40001000);
  g.Put(0x40001000, words(4));
  g.Set32(0x40001000, 0x40002000);
  g.Put(0x40002000, words(16));
  g.Set32(0x40002008, 0x40003000);
  g.Put(0x40003000, words(16));
  g.Set32(0x4000300C, kFakeTdb);
  g.Put(kFakeTdb, words(32));
  // A table the card has no use for comes first, with nothing in it.
  u32 at = 0x40010000;
  g.Set32(kFakeTdb + 12, at);
  g.Put(at, words(84));
  g.Set32(at, hut::TdbName("none"));
  for (const FakeTable* t : roster.Tables()) {
    const u32 next = at + 0x10000, records = next + 0x40000000;
    g.Set32(at + 40, next);
    at = next;
    const u32 count = static_cast<u32>(t->rows.size());
    std::vector<u8> head(84);
    Put32(head, 0, hut::TdbName(t->name));
    Put32(head, 4, (count + t->spare_rows) << 16 | static_cast<u32>(t->text.size() + t->number.size()) << 8);
    Put32(head, 12, t->RecordSize());
    Put32(head, 56, records);
    Put32(head, 64, t->RecordSize() * 8 - 1);
    Put32(head, 76, count << 16);
    const std::vector<u8> fields = t->Fields();
    head.insert(head.end(), fields.begin(), fields.end());
    g.Put(at, std::move(head));
    g.Put(records, t->Records());
  }
  return g;
}

namespace {

// Made-up numbers. A skater's six parts and a goalie's three, `rows` ratings at most.
struct FakeColumns {
  std::vector<int> data, starts;
};
FakeColumns Columns(int parts, const std::vector<int>& shares, int first_id) {
  const int rows = 12;
  FakeColumns out;
  const auto column = [&](std::vector<int> cells) {
    cells.resize(rows);
    out.starts.push_back(static_cast<int>(out.data.size()));
    out.data.insert(out.data.end(), cells.begin(), cells.end());
  };
  for (int c = 0; c < parts; ++c) column({3 + c, 0, 1});
  std::vector<int> ranges;
  for (int c = 0; c < parts; ++c) ranges.insert(ranges.end(), {40, 100});
  column(ranges);
  for (int c = 0; c < parts; ++c) column({first_id + c * 2, 0, first_id + 1 + c * 2});
  column(shares);
  return out;
}

}  // namespace

hut::OverallTables FakeOverall() {
  const auto make = [](const FakeColumns& c, int parts) {
    const auto table = hut::MakeOverallTable(c.data, c.starts, parts);
    CHECK(table.has_value());
    return *table;
  };
  return {make(Columns(6, {25, 15, 15, 15, 15, 15}, 1), 6),
          make(Columns(6, {20, 20, 20, 20, 10, 10}, 2), 6), make(Columns(3, {50, 30, 20}, 3), 3)};
}

void PutOverall(FakeGuest& g) {
  g.Put(0x83BD8464, std::vector<u8>(4));
  g.Set32(0x83BD8464, 0x50000000);
  g.Put(0x50000000, std::vector<u8>(0x100));
  g.Set32(0x500000CC, 14);
  g.Set32(0x500000D4, 0x50001000);
  g.Put(0x50001000, std::vector<u8>(14 * 12));
  const auto put = [&](u32 id, const FakeColumns& c) {
    const u32 head = 0x50001000 + 12 * id, at = 0x50010000 + 0x2000 * id;
    std::vector<u8> starts, data;
    for (int v : c.starts) Add16(starts, static_cast<u32>(v) & 0xFFFF);
    for (int v : c.data) Add16(data, static_cast<u32>(v) & 0xFFFF);
    g.Set32(head, static_cast<u32>(c.starts.size()) << 16);
    g.Set32(head + 4, at);
    g.Set32(head + 8, at + 0x1000);
    g.Put(at, std::move(starts));
    g.Put(at + 0x1000, std::move(data));
  };
  put(9, Columns(6, {25, 15, 15, 15, 15, 15}, 1));
  put(6, Columns(6, {20, 20, 20, 20, 10, 10}, 2));
  put(13, Columns(3, {50, 30, 20}, 3));
}

}  // namespace hut_test
