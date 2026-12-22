#include "save_import.h"

#include <charconv>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <system_error>

namespace nhllegacy::hut {
namespace {

// --- the JSON Python writes ------------------------------------------------------------------

struct Json {
  enum class Kind { kNull, kNumber, kString, kObject, kArray } kind = Kind::kNull;
  i64 number = 0;  // true and false are 1 and 0; fractions are cut off
  std::string text;
  std::vector<std::string> keys;  // an object's, beside `items`
  std::vector<Json> items;

  const Json* Find(std::string_view key) const {
    for (std::size_t i = 0; i < keys.size(); ++i)
      if (keys[i] == key) return &items[i];
    return nullptr;
  }
  i64 Number(std::string_view key, i64 fallback = 0) const {
    const Json* v = Find(key);
    return v && v->kind == Kind::kNumber ? v->number : fallback;
  }
  std::string Text(std::string_view key) const {
    const Json* v = Find(key);
    return v && v->kind == Kind::kString ? v->text : std::string();
  }
};

class Parser {
 public:
  explicit Parser(std::string_view text) : text_(text) {}
  bool Parse(Json& out) { return Value(out, 0); }

 private:
  char Peek() {
    while (at_ < text_.size() && std::string_view(" \t\r\n").find(text_[at_]) != std::string_view::npos) ++at_;
    return at_ < text_.size() ? text_[at_] : '\0';
  }
  bool Eat(char c) {
    if (Peek() != c) return false;
    ++at_;
    return true;
  }
  bool Word(std::string_view word) {
    if (text_.substr(at_, word.size()) != word) return false;
    at_ += word.size();
    return true;
  }

  bool Value(Json& out, int depth) {
    if (depth > 16) return false;
    const char c = Peek();
    if (c == '{' || c == '[') {
      const bool object = c == '{';
      const char end = object ? '}' : ']';
      out.kind = object ? Json::Kind::kObject : Json::Kind::kArray;
      ++at_;
      if (Eat(end)) return true;
      do {
        if (object) {
          std::string key;
          if (Peek() != '"' || !String(key) || !Eat(':')) return false;
          out.keys.push_back(std::move(key));
        }
        if (!Value(out.items.emplace_back(), depth + 1)) return false;
      } while (Eat(','));
      return Eat(end);
    }
    if (c == '"') {
      out.kind = Json::Kind::kString;
      return String(out.text);
    }
    if (Word("null")) return true;
    out.kind = Json::Kind::kNumber;
    if (Word("true")) return out.number = 1, true;
    if (Word("false")) return true;
    const auto [end, error] = std::from_chars(text_.data() + at_, text_.data() + text_.size(), out.number);
    if (error != std::errc{}) return false;
    at_ = static_cast<std::size_t>(end - text_.data());
    while (at_ < text_.size() && std::string_view("0123456789.eE+-").find(text_[at_]) != std::string_view::npos) ++at_;
    return true;
  }

  bool Hex4(u32& out) {
    if (at_ + 4 > text_.size()) return false;
    const auto [end, error] = std::from_chars(text_.data() + at_, text_.data() + at_ + 4, out, 16);
    if (error != std::errc{} || end != text_.data() + at_ + 4) return false;
    at_ += 4;
    return true;
  }

  bool String(std::string& out) {
    for (++at_; at_ < text_.size(); ) {
      char c = text_[at_++];
      if (c == '"') return true;
      if (c != '\\') {
        out += c;
        continue;
      }
      if (at_ >= text_.size()) return false;
      switch (c = text_[at_++]) {
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'r': out += '\r'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'u': {
          u32 code = 0, low = 0;
          if (!Hex4(code)) return false;
          if (code >= 0xD800 && code < 0xDC00 && Word("\\u") && Hex4(low))
            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
          const int extra = code < 0x80 ? 0 : code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
          static constexpr u8 kLead[] = {0, 0xC0, 0xE0, 0xF0};
          out += static_cast<char>(kLead[extra] | (code >> (6 * extra)));
          for (int i = extra - 1; i >= 0; --i) out += static_cast<char>(0x80 | ((code >> (6 * i)) & 0x3F));
          break;
        }
        default: out += c;
      }
    }
    return false;
  }

  std::string_view text_;
  std::size_t at_ = 0;
};

// --- to the save -----------------------------------------------------------------------------

// hut.py's fields_to_json, the other way: the request fields it kept as JSON.
Fields ToFields(const Json& object) {
  Fields out;
  for (std::size_t i = 0; i < object.keys.size(); ++i) {
    const tdf::Tag tag = tdf::Tag::Make(object.keys[i]);
    const Json& v = object.items[i];
    switch (v.kind) {
      case Json::Kind::kNumber: out.push_back(tdf::I(tag, v.number)); break;
      case Json::Kind::kString: out.push_back(tdf::S(tag, v.text)); break;
      case Json::Kind::kObject: out.push_back(tdf::Struct(tag, ToFields(v))); break;
      case Json::Kind::kArray: {
        const Json::Kind of = v.items.empty() ? Json::Kind::kNumber : v.items.front().kind;
        if (of == Json::Kind::kObject) {
          std::vector<Fields> list;
          for (const Json& item : v.items) list.push_back(ToFields(item));
          out.push_back(tdf::Structs(tag, std::move(list)));
        } else if (of == Json::Kind::kString) {
          std::vector<std::string> list;
          for (const Json& item : v.items) list.push_back(item.text);
          out.push_back(tdf::Strings(tag, list));
        } else {
          std::vector<i64> list;
          for (const Json& item : v.items) list.push_back(item.number);
          out.push_back(tdf::Ints(tag, list));
        }
        break;
      }
      case Json::Kind::kNull: break;
    }
  }
  return out;
}

void Numbers(const Json& object, std::string_view key, std::vector<i64>& out, std::size_t size, i64 pad) {
  if (const Json* list = object.Find(key)) {
    out.clear();
    for (const Json& item : list->items) out.push_back(item.number);
  }
  out.resize(size, pad);
}

void Convert(const Json& user, PlayerSave& save) {
  save.created = user.Number("created", 1);
  save.credits = user.Number("credits");
  save.roster = user.Text("deck_seeded");  // the deck's roster name, when it had one
  if (const Json* v = user.Find("versions")) {
    save.version_escrow = v->Number("VESC", 1);
    save.version_general = v->Number("VGEN", 1);
    save.version_unassigned = v->Number("VUNA", 1);
  }
  if (const Json* info = user.Find("gamer_info")) save.gamer_info = ToFields(*info);
  if (const Json* cards = user.Find("cards"))
    for (const Json& json : cards->items) {
      Card card;
      UpdateCard(card, ToFields(json));  // the CardData members, all but the id
      card.cid = json.Number("CID");
      if (card.cid > 0) save.cards.push_back(std::move(card));
    }
  if (const Json* squads = user.Find("squads"))
    for (const Json& json : squads->items) {
      Squad s;
      s.id = json.Number("SQID");
      s.name = json.Text("NAME");
      Numbers(json, "PLRS", s.players, kSquadPlayers, 0);
      Numbers(json, "LINE", s.lines, kSquadLines, kNoCard);
      s.rating = static_cast<int>(json.Number("RTNG"));
      s.offense = static_cast<int>(json.Number("ROFF"));
      s.defense = static_cast<int>(json.Number("RDEF"));
      s.goalie = static_cast<int>(json.Number("RGK"));
      s.chemistry = static_cast<int>(json.Number("CHEM"));
      s.formation = static_cast<int>(json.Number("FORM"));
      s.manager = json.Number("MNGR");
      s.patent = json.Number("PTNT");
      s.salary = json.Number("SLRY");
      save.squads.push_back(std::move(s));
    }
  save.next_card_id = user.Number("next_card_id", 1);
  save.next_squad_id = user.Number("next_squad_id", 1);
  save.active_squad = user.Number("active_squad");
}

}  // namespace

bool ImportPythonSave(const std::filesystem::path& folder, i64 xuid, PlayerSave& save) {
  const std::string key = std::format("{:016X}", static_cast<u64>(xuid));
  std::error_code error;
  bool any_save = false;
  for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
    const std::u8string name = entry.path().filename().u8string();
    if (name.find(u8".hut") == std::u8string::npos) continue;  // hut.json has no ".hut"
    any_save = true;
    if (name.starts_with(std::u8string(key.begin(), key.end()))) return false;
  }

  std::ifstream file(folder / "hut.json", std::ios::binary);
  if (!file) return false;
  const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  Json root;
  if (!Parser(text).Parse(root)) return false;
  const Json* users = root.Find("users");
  if (!users) return false;
  std::string from = key;
  const Json* user = users->Find(key);
  if (!user && !any_save && users->items.size() == 1) from = users->keys[0], user = &users->items[0];
  if (!user) return false;

  Convert(*user, save);
  if (const Json* every = root.Find("util_settings"))
    if (const Json* mine = every->Find(from))
      for (std::size_t i = 0; i < mine->keys.size(); ++i) save.settings[mine->keys[i]] = mine->items[i].text;
  return true;
}

}  // namespace nhllegacy::hut
