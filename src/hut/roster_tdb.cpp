#include "roster_tdb.h"

#include <algorithm>
#include <map>
#include <unordered_map>

#include "squad.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace nhllegacy::hut {

namespace {

u32 Be16(const u8* p) { return static_cast<u32>(p[0]) << 8 | p[1]; }
u32 Be32(const u8* p) { return Be16(p) << 16 | Be16(p + 2); }

std::string NameText(u32 name) {
  std::string out;
  for (int shift = 24; shift >= 0; shift -= 8) {
    const char c = static_cast<char>(name >> shift);
    out += c >= 0x20 && c < 0x7F ? c : '?';
  }
  return out;
}

std::string Hex(u32 value) {
  static constexpr char kDigits[] = "0123456789ABCDEF";
  std::string out = "0x";
  for (int shift = 28; shift >= 0; shift -= 4) out += kDigits[value >> shift & 15];
  return out;
}

constexpr u32 kMaxRecordSize = 4096;
constexpr u32 kFieldSize = 16;

void ReadFields(const u8* p, u32 count, std::vector<TdbField>& out) {
  out.reserve(count);
  for (u32 k = 0; k < count; ++k, p += kFieldSize)
    out.push_back({Be32(p + 8), Be32(p), Be32(p + 4), Be32(p + 12)});
}

}  // namespace

// --- a table ---------------------------------------------------------------------------------------

const TdbField* TdbTable::Find(u32 field) const {
  for (const TdbField& f : fields)
    if (f.name == field) return &f;
  return nullptr;
}

bool TdbTable::Live(u32 row) const {
  if (row >= count) return false;
  const u8* record = records + static_cast<std::size_t>(row) * record_size;
  return !(record[deleted_bit / 8] >> (7 - deleted_bit % 8) & 1);
}

i64 TdbTable::Number(u32 row, const TdbField& f) const {
  const u8* record = records + static_cast<std::size_t>(row) * record_size;
  u64 value = 0;
  for (u32 at = f.bit_offset / 8; at <= (f.bit_offset + f.bits - 1) / 8; ++at)
    value = value << 8 | record[at];
  value >>= 7 - (f.bit_offset + f.bits - 1) % 8;
  value &= (u64{1} << f.bits) - 1;
  if (f.type == 2 && value >> (f.bits - 1)) return static_cast<i64>(value) - (i64{1} << f.bits);
  return static_cast<i64>(value);
}

std::string TdbTable::Text(u32 row, const TdbField& f) const {
  const char* text = reinterpret_cast<const char*>(records) +
                     static_cast<std::size_t>(row) * record_size + f.bit_offset / 8;
  return std::string(text, std::find(text, text + f.bits / 8, '\0'));
}

std::string CheckTable(const TdbTable& t) {
  const std::string name = "table " + NameText(t.name);
  if (!t.record_size || t.record_size > kMaxRecordSize)
    return name + " has records of " + std::to_string(t.record_size) + " bytes";
  const u32 bits = t.record_size * 8;
  if (t.deleted_bit >= bits) return name + "'s deleted bit is outside its records";
  for (const TdbField& f : t.fields) {
    if (!f.bits || f.bits > bits || f.bit_offset > bits - f.bits)
      return name + "'s field " + NameText(f.name) + " is outside its records";
    if (f.type == 0 ? (f.bit_offset % 8 || f.bits % 8) : (f.type == 2 || f.type == 3) && f.bits > 32)
      return name + "'s field " + NameText(f.name) + " isn't laid out as its type is";
  }
  return "";
}

// --- a database file -------------------------------------------------------------------------------

std::string ReadTdbFile(std::span<const u8> file, std::vector<TdbTable>& out) {
  out.clear();
  if (file.size() < 0x18 || file[0] != 'D' || file[1] != 'B') return "not a TDB database";
  const u64 size = file.size(), tables = Be32(&file[0x10]);
  const u64 data = 0x18 + tables * 8;
  if (data > size) return "the table list runs past the end";
  for (u64 k = 0; k < tables; ++k) {
    TdbTable t;
    t.name = Be32(&file[0x18 + k * 8]);
    const u64 at = data + Be32(&file[0x1C + k * 8]);
    if (at + 40 > size) return "table " + NameText(t.name) + " is past the end";
    const u8* head = &file[at];
    t.record_size = Be32(head + 8);
    t.deleted_bit = Be32(head + 12);
    const u32 capacity = Be16(head + 20), fields = head[28];
    t.count = Be16(head + 22);
    const u64 records = at + 40 + fields * kFieldSize;
    if (records > size || t.count > capacity || records + u64{capacity} * t.record_size > size)
      return "table " + NameText(t.name) + " runs past the end";
    ReadFields(head + 40, fields, t.fields);
    t.records = file.data() + records;
    out.push_back(std::move(t));
  }
  return "";
}

// --- the roster ------------------------------------------------------------------------------------

namespace {

struct RatingName {
  std::string_view name, field;
};
// By rating id: the order the match's boosts (AIAT) and the overall tables use.
constexpr RatingName kSkaterRatings[] = {
    {"overall", "FUWe"},       {"acceleration", "ckxF"},  {"aggression", "oskO"},
    {"agility", "pyYq"},       {"balance", "YqOX"},       {"bodychecking", "oisw"},
    {"defawareness", "OTvp"},  {"deking", "iCvN"},        {"discipline", "ShqX"},
    {"durability", "seUB"},    {"endurance", "kIjD"},     {"faceoffs", "KrwV"},
    {"fightingskill", "gUBy"}, {"handeye", "ujcW"},       {"offawareness", "VlLd"},
    {"passing", "oRUd"},       {"poise", "fRaZ"},         {"puckcontrol", "YqXz"},
    {"shotblocking", "zRrS"},  {"slapaccuracy", "KQBB"},  {"slapshotpower", "DCvJ"},
    {"speed", "bEdA"},         {"stickchecking", "TUty"}, {"strength", "POYr"},
    {"wristaccuracy", "ObeE"}, {"wristshotpower", "Hvje"}};
constexpr RatingName kGoalieRatings[] = {
    {"overall", "FUWe"},     {"aggression", "oskO"},        {"agility", "pyYq"},
    {"positioning", "fdgB"}, {"breakaway", "Nhuq"},         {"durability", "seUB"},
    {"endurance", "kIjD"},   {"5hole", "nMNR"},             {"gsh", "DTrq"},
    {"gsl", "ejux"},         {"passing", "oRUd"},           {"poise", "fRaZ"},
    {"pokecheck", "UqhP"},   {"puckplayfrequency", "LMNx"}, {"reboundcontrol", "SiKH"},
    {"shotrecover", "oLxj"}, {"speed", "bEdA"},             {"ssh", "vcIl"},
    {"ssl", "mshm"},         {"vision", "miXH"}};
static_assert(std::size(kSkaterRatings) == kRatings);
constexpr int kGoalieRatingCount = std::size(kGoalieRatings);
constexpr int kRatingBase = 36;  // what a stored 0 means

std::span<const RatingName> RatingNames(bool goalie) {
  if (goalie) return kGoalieRatings;
  return kSkaterRatings;
}

// The roster's line slots, in LINE's order (squad.h). Overtime's twelve have no place in LINE.
constexpr std::string_view kLineFields[kSquadLines] = {
    "aAvX", "ctKP", "pfiv", "PGhZ", "PufE", "Adsx", "IkTY", "CLEN", "TbGw", "pOUV", "lxRC", "mxhB",
    "opNr", "bSAb", "BvDt", "OQOd", "Sxps", "Jmcc", "iXft", "OsHB", "tIqR", "sKFN", "jxQx", "Plxr",
    "BnOW", "MykP", "NYLL", "Onyv", "pPkW", "FMkb", "XBWz", "EGLX", "yoNB", "Auad", "ajIB", "BcVZ",
    "aRgN", "BWVK", "bjni", "AAai", "tmxm", "EMLM", "WZZk", "FGkk", "bNDE", "rrTM", "kQGw", "oOKP",
    "GtFK", "VSQu", "WPGf", "Imzy", "sNcy", "uklz", "XUMR", "pxVU", "vBOv", "AkyJ", "uAxS"};

// A table by name with its fields looked up once. The first thing that's missing goes to `why`,
// and everything asked for after that is a harmless stand-in.
class Source {
 public:
  Source(std::span<const TdbTable> tables, std::string_view name, std::string& why) : why_(why) {
    for (const TdbTable& t : tables)
      if (t.name == TdbName(name)) table_ = &t;
    if (!table_) Missing("table " + std::string(name) + " is missing");
    else if (const std::string wrong = CheckTable(*table_); !wrong.empty()) Missing(wrong);
  }
  const TdbField* Field(std::string_view name, bool text = false) {
    const TdbField* f = table_ ? table_->Find(TdbName(name)) : nullptr;
    if (table_ && (!f || (f->type == 0) != text || (f->type != 0 && f->type != 2 && f->type != 3)))
      Missing("table " + NameText(table_->name) + " has no field " + std::string(name));
    return f;
  }
  const TdbTable& operator*() const { return *table_; }
  const TdbTable* operator->() const { return table_; }

 private:
  void Missing(std::string what) {
    if (why_.empty()) why_ = std::move(what);
  }
  const TdbTable* table_ = nullptr;
  std::string& why_;
};

// A table's rows by game_id.
std::unordered_map<i64, u32> RowsByPlayer(const TdbTable& table, const TdbField& game_id) {
  std::unordered_map<i64, u32> out;
  out.reserve(table.count);
  for (u32 r = 0; r < table.count; ++r)
    if (table.Live(r)) out.try_emplace(table.Number(r, game_id), r);
  return out;
}

}  // namespace

int RatingId(bool goalie, std::string_view name) {
  const auto names = RatingNames(goalie);
  for (std::size_t k = 0; k < names.size(); ++k)
    if (names[k].name == name) return static_cast<int>(k);
  return -1;
}

std::shared_ptr<RosterSnapshot> DecodeRoster(std::span<const TdbTable> tables,
                                             std::string_view version, std::string& why) {
  why.clear();
  Source bio(tables, "cPbu", why), skater(tables, "yvSd", why), goalie(tables, "yuHm", why),
      index(tables, "caBZ", why), spot(tables, "ulGe", why), team(tables, "ttOk", why);

  const TdbField *b_id = bio.Field("zIBw"), *b_first = bio.Field("PedH", true),
                 *b_last = bio.Field("RMbQ", true), *b_position = bio.Field("aljv"),
                 *b_hand = bio.Field("pkRG"), *b_jersey = bio.Field("tRVs"),
                 *b_team = bio.Field("BSXd"), *b_active = bio.Field("NYKk"),
                 *b_month = bio.Field("pLKJ"), *b_day = bio.Field("iwsK");
  const TdbField *i_table = index.Field("BERR"), *i_index = index.Field("qEfv"),
                 *i_player = index.Field("qFky");
  const TdbField *s_team = spot.Field("BSXd"), *s_player = spot.Field("TWSX"),
                 *s_jersey = spot.Field("tRVs"), *s_captain = spot.Field("lcCm"),
                 *s_dressed = spot.Field("jZSh");
  std::array<const TdbField*, kSquadLines> s_lines{};
  for (int k = 0; k < kSquadLines; ++k) s_lines[k] = spot.Field(kLineFields[k]);
  const TdbField *t_index = team.Field("qEfv"), *t_name = team.Field("JkmY", true),
                 *t_abbreviation = team.Field("nnsx", true), *t_league = team.Field("jjMx"),
                 *t_active = team.Field("NYKk");
  const TdbField *sk_id = skater.Field("zIBw"), *gk_id = goalie.Field("zIBw");
  std::vector<const TdbField*> skater_ratings, goalie_ratings;
  for (const RatingName& r : RatingNames(false)) skater_ratings.push_back(skater.Field(r.field));
  for (const RatingName& r : RatingNames(true)) goalie_ratings.push_back(goalie.Field(r.field));
  if (!why.empty()) return nullptr;
  // stockteamjerseys only dresses the teams: a roster without it is still a roster.
  std::string no_jerseys;
  Source jersey(tables, "wgjx", no_jerseys);
  const TdbField *j_team = jersey.Field("gXCm"), *j_default = jersey.Field("MSFy"),
                 *j_slot = jersey.Field("gZuU"), *j_number = jersey.Field("xnYt");

  auto out = std::make_shared<RosterSnapshot>();
  out->version = version;

  // Teams. Other tables name a team by its row.
  std::vector<int> team_of_row(team->count, -1);
  for (u32 r = 0; r < team->count; ++r) {
    if (!team->Live(r)) continue;
    RosterTeam t;
    t.index = team_of_row[r] = static_cast<int>(team->Number(r, *t_index));
    t.name = team->Text(r, *t_name);
    t.abbreviation = team->Text(r, *t_abbreviation);
    t.league = static_cast<int>(team->Number(r, *t_league));
    t.active = team->Number(r, *t_active) != 0;
    out->teams.push_back(std::move(t));
  }
  std::stable_sort(out->teams.begin(), out->teams.end(),
                   [](const RosterTeam& a, const RosterTeam& b) { return a.index < b.index; });
  // A team's own pick is its default row for home (0) and away (1), as the game takes it
  // (sub_82F72000, sub_82F72070). `teamid` is the team's index: the game looks it up with the same
  // number it dresses the team by. (Row and index are the same in every roster so far.)
  if (no_jerseys.empty()) {
    std::unordered_map<i64, int> picks[2];
    for (u32 r = 0; r < jersey->count; ++r) {
      if (!jersey->Live(r) || !jersey->Number(r, *j_default)) continue;
      const i64 slot = jersey->Number(r, *j_slot);
      if (slot == 0 || slot == 1)
        picks[slot].try_emplace(jersey->Number(r, *j_team),
                                static_cast<int>(jersey->Number(r, *j_number)));
    }
    for (RosterTeam& t : out->teams) {
      if (const auto it = picks[0].find(t.index); it != picks[0].end()) t.jersey_home = it->second;
      if (const auto it = picks[1].find(t.index); it != picks[1].end()) t.jersey_away = it->second;
    }
  }
  const auto team_index = [&](i64 row) {
    return row >= 0 && row < static_cast<i64>(team_of_row.size()) ? team_of_row[row] : -1;
  };

  // exhibitionplayers: who can be on a roster or in a match, and the index rosters name him by.
  std::unordered_map<i64, i32> player_of_index;
  player_of_index.reserve(index->count);
  std::unordered_map<i64, bool> playable;
  for (u32 r = 0; r < index->count; ++r) {
    if (!index->Live(r) || index->Number(r, *i_table) != 0) continue;
    const i64 player = index->Number(r, *i_player);
    player_of_index.try_emplace(index->Number(r, *i_index), static_cast<i32>(player));
    playable.try_emplace(player, false);
  }

  const auto skater_rows = RowsByPlayer(*skater, *sk_id), goalie_rows = RowsByPlayer(*goalie, *gk_id);
  for (u32 r = 0; r < bio->count; ++r) {
    if (!bio->Live(r) || !bio->Number(r, *b_active)) continue;
    RosterPlayer p;
    p.game_id = static_cast<i32>(bio->Number(r, *b_id));
    p.position = static_cast<int>(bio->Number(r, *b_position));
    const auto known = playable.find(p.game_id);
    if (known == playable.end() || known->second || p.game_id <= 0 || p.position > 4) continue;
    const auto& rows = p.Goalie() ? goalie_rows : skater_rows;
    const auto row = rows.find(p.game_id);
    if (row == rows.end()) continue;
    p.first_name = bio->Text(r, *b_first);
    p.last_name = bio->Text(r, *b_last);
    if (p.first_name.empty() && p.last_name.empty()) continue;
    known->second = true;  // one card a player, even if the table held him twice
    p.right_handed = bio->Number(r, *b_hand) == 1;
    p.jersey = static_cast<int>(bio->Number(r, *b_jersey));
    p.team = team_index(bio->Number(r, *b_team) - 1);
    p.birth_month = static_cast<int>(bio->Number(r, *b_month)) + 1;
    p.birth_day = static_cast<int>(bio->Number(r, *b_day)) + 1;
    const TdbTable& ratings = p.Goalie() ? *goalie : *skater;
    const auto& fields = p.Goalie() ? goalie_ratings : skater_ratings;
    for (std::size_t k = 0; k < fields.size(); ++k)
      p.ratings[k] = kRatingBase + static_cast<int>(ratings.Number(row->second, *fields[k]));
    out->players.push_back(std::move(p));
  }
  std::sort(out->players.begin(), out->players.end(),
            [](const RosterPlayer& a, const RosterPlayer& b) { return a.game_id < b.game_id; });

  for (u32 r = 0; r < spot->count; ++r) {
    if (!spot->Live(r)) continue;
    RosterSpot s;
    s.team = team_index(spot->Number(r, *s_team));
    const auto player = player_of_index.find(spot->Number(r, *s_player));
    if (s.team < 0 || player == player_of_index.end() || !playable[player->second]) continue;
    s.game_id = player->second;
    s.jersey = static_cast<int>(spot->Number(r, *s_jersey));
    s.captaincy = static_cast<int>(spot->Number(r, *s_captain));
    s.dressed = spot->Number(r, *s_dressed) != 0;
    for (int k = 0; k < kSquadLines; ++k)
      if (spot->Number(r, *s_lines[k])) s.lines |= u64{1} << k;
    out->spots.push_back(s);
  }
  std::stable_sort(out->spots.begin(), out->spots.end(),
                   [](const RosterSpot& a, const RosterSpot& b) { return a.team < b.team; });

  if (out->players.empty() || out->teams.empty()) {
    why = "the roster has no players or no teams";
    return nullptr;
  }
  return out;
}

// --- the game's memory -----------------------------------------------------------------------------

namespace {

constexpr u32 kDatagateHolder = 0x83D93ADC;
constexpr u32 kWorth2 = 0x83BD8464;
constexpr u32 kMaxTables = 2048;

// The guest's data: the heaps from 64 KB up, the image, and physical memory's first two views.
// From 0xE0000000 up the host address isn't base + address in every build, so those are refused.
constexpr u32 kGuestLow = 0x10000, kGuestHigh = 0xE0000000;

bool Load32(const GuestMemory& memory, u32 address, u32& out) {
  const u8* p = address % 4 ? nullptr : memory.At(address, 4);
  if (p) out = Be32(p);
  return p != nullptr;
}

}  // namespace

const u8* LiveGuestMemory::At(u32 address, u32 size) const {
  if (address < kGuestLow || address >= kGuestHigh || size > kGuestHigh - address) return nullptr;
  const u8* const start = base_ + address;
#ifdef _WIN32
  const u8* const end = start + size;
  for (const u8* p = start; p < end;) {
    MEMORY_BASIC_INFORMATION info;
    if (!VirtualQuery(p, &info, sizeof(info)) || info.State != MEM_COMMIT ||
        (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
      return nullptr;
    p = static_cast<const u8*>(info.BaseAddress) + info.RegionSize;
  }
#endif
  return start;
}

std::shared_ptr<RosterSnapshot> ReadGuestRoster(const GuestMemory& memory, std::string_view version,
                                                std::string& why) {
  u32 at = 0;
  const auto fail = [&](std::string what) {
    why = std::move(what);
    return nullptr;
  };
  if (!Load32(memory, kDatagateHolder, at)) return fail("the game isn't in memory yet");
  if (!at) return fail("no roster is loaded yet");
  const struct {
    const char* name;
    u32 offset;
  } steps[] = {{"manager", 0}, {"database", 8}, {"tables", 12}};
  for (const auto& step : steps) {
    const u32 from = at;
    if (!Load32(memory, from + step.offset, at) || !at)
      return fail(std::string("the roster's ") + step.name + " can't be found (from " + Hex(from) + ")");
  }
  const u32 tdb = at;
  const auto loading = [&] {
    const u8* busy = memory.At(tdb + 24, 1);
    return !busy || *busy;
  };
  if (loading()) return fail("a roster is being loaded or saved");

  std::vector<TdbTable> tables;
  u32 seen = 0;
  if (!Load32(memory, tdb + 12, at)) return fail("the roster's table list can't be read");
  while (at) {
    const u8* head = at % 4 ? nullptr : memory.At(at, 84);
    if (!head || ++seen > kMaxTables)
      return fail("the roster's table list is broken at " + Hex(at));
    TdbTable t;
    t.name = Be32(head);
    // Only what a card needs is looked into: other tables may be empty or laid out otherwise.
    static constexpr u32 kNeeded[] = {TdbName("cPbu"), TdbName("yvSd"), TdbName("yuHm"),
                                      TdbName("caBZ"), TdbName("ulGe"), TdbName("ttOk")};
    static constexpr u32 kJerseys = TdbName("wgjx");  // welcome, but nothing fails without it
    const u32 next = Be32(head + 40);
    if (t.name == kJerseys ||
        std::find(std::begin(kNeeded), std::end(kNeeded), t.name) != std::end(kNeeded)) {
      const u32 capacity = Be16(head + 4), fields = head[6], records = Be32(head + 56);
      t.record_size = Be32(head + 12);
      t.deleted_bit = Be32(head + 64);
      t.count = Be16(head + 76);
      const u8* descriptors = memory.At(at + 84, fields * kFieldSize);
      if (!descriptors || t.count > capacity || !t.record_size || t.record_size > kMaxRecordSize) {
        if (t.name == kJerseys) {
          at = next;
          continue;
        }
        return fail("table " + NameText(t.name) + " at " + Hex(at) + " doesn't look like a table");
      }
      ReadFields(descriptors, fields, t.fields);
      if (t.count) {
        t.records = memory.At(records, t.count * t.record_size);
        if (!t.records && t.name == kJerseys) {
          at = next;
          continue;
        }
        if (!t.records)
          return fail("table " + NameText(t.name) + "'s rows at " + Hex(records) + " can't be read");
      }
      tables.push_back(std::move(t));
    }
    at = next;
  }
  auto out = DecodeRoster(tables, version, why);
  if (out && loading()) return fail("a roster load started while it was read");
  return out;
}

// --- the game's overall ----------------------------------------------------------------------------

std::optional<OverallTable> MakeOverallTable(std::span<const int> data, std::span<const int> starts,
                                             int parts) {
  // Columns: each part's weights, then the parts' (low, high) pairs, then each part's rating ids
  // (0: no rating), then the shares.
  if (static_cast<int>(starts.size()) < 2 * parts + 2) return std::nullopt;
  const int rows = starts[1] - starts[0];
  bool good = rows > 0 && rows <= 64;
  const auto cell = [&](int column, int row) {
    const i64 at = i64{starts[column]} + row;
    if (at >= 0 && at < static_cast<i64>(data.size())) return data[at];
    good = false;
    return 0;
  };
  OverallTable out;
  int shares = 0;
  for (int c = 0; good && c < parts; ++c) {
    OverallTable::Part part;
    part.low = cell(parts, 2 * c);
    part.high = cell(parts, 2 * c + 1);
    part.share = cell(2 * parts + 1, c);
    int total = 0;
    for (int r = 0; r < rows; ++r) {
      const int id = cell(parts + 1 + c, r), weight = cell(c, r);
      if (!id) continue;
      good = good && id > 0 && id < kRatings && weight >= 0;
      total += weight;
      part.weights.emplace_back(id, weight);
    }
    good = good && total > 0 && part.low >= 0 && part.low < part.high && part.high <= 200 &&
           part.share >= 0;
    shares += part.share;
    out.parts.push_back(std::move(part));
  }
  // A full set of parts makes 100, give or take EA's own rounding.
  if (!good || shares < 90 || shares > 110) return std::nullopt;
  return out;
}

std::optional<OverallTables> ReadGuestOverall(const GuestMemory& memory) {
  u32 worth = 0, count = 0, tables = 0;
  if (!Load32(memory, kWorth2, worth) || !worth || !Load32(memory, worth + 0xCC, count) ||
      !Load32(memory, worth + 0xD4, tables))
    return std::nullopt;
  const auto s16 = [](const u8* p) { return static_cast<int>(static_cast<std::int16_t>(Be16(p))); };
  const auto read = [&](u32 id, int parts) -> std::optional<OverallTable> {
    const u8* head = id < count && count < 256 ? memory.At(tables + 12 * id, 12) : nullptr;
    if (!head) return std::nullopt;
    const int columns = s16(head);
    if (columns < 2 * parts + 2 || columns > 64) return std::nullopt;
    const u8* p = memory.At(Be32(head + 4), columns * 2);
    if (!p) return std::nullopt;
    std::vector<int> starts;
    for (int c = 0; c < columns; ++c) starts.push_back(s16(p + 2 * c));
    // The data runs at least to the end of the last column we read.
    const int rows = starts[1] - starts[0];
    int size = 0;
    for (int c = 0; c < 2 * parts + 2; ++c) {
      const int used = c == parts ? 2 * parts : c == 2 * parts + 1 ? parts : rows;
      if (starts[c] < 0 || used < 0) return std::nullopt;
      size = std::max(size, starts[c] + used);
    }
    p = memory.At(Be32(head + 8), size * 2);
    if (!p) return std::nullopt;
    std::vector<int> data;
    for (int k = 0; k < size; ++k) data.push_back(s16(p + 2 * k));
    return MakeOverallTable(data, starts, parts);
  };
  auto forward = read(9, 6), defense = read(6, 6), goalie = read(13, 3);
  if (!forward || !defense || !goalie) return std::nullopt;
  for (const auto& part : goalie->parts)
    for (const auto& [id, weight] : part.weights)
      if (id >= kGoalieRatingCount) return std::nullopt;
  return OverallTables{std::move(*forward), std::move(*defense), std::move(*goalie)};
}

}  // namespace nhllegacy::hut
