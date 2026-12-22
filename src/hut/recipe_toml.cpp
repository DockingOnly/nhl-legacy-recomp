// The recipe files' reader. It takes the part of TOML the recipe uses and says what is wrong with
// the rest, with its line, rather than guess: a player may edit these files.

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <set>
#include <stdexcept>
#include <utility>

#include "recipe.h"

namespace nhllegacy::hut {

namespace {

struct TomlError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

bool IsDigit(char c) { return c >= '0' && c <= '9'; }
bool IsBare(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || IsDigit(c) || c == '_' || c == '-';
}

class Reader {
 public:
  explicit Reader(std::string_view text) : text_(text) {
    if (text_.starts_with("\xEF\xBB\xBF")) at_ = 3;
  }

  std::vector<std::pair<std::string, std::vector<std::string>>> Read() {
    for (;;) {
      SkipBlank();
      if (End()) return std::move(out_);
      if (Peek() == '[') ReadTable();
      else ReadPair();
      SkipSpace();
      if (Peek() == '#') SkipComment();
      if (!End() && !Newline()) Fail("unexpected " + Quoted() + " after the value; one key a line");
    }
  }

  int line() const { return line_; }

 private:
  [[noreturn]] void Fail(const std::string& what) const { throw TomlError(what); }

  bool End() const { return at_ >= text_.size(); }
  char Peek(std::size_t ahead = 0) const {
    return at_ + ahead < text_.size() ? text_[at_ + ahead] : '\0';
  }
  std::string Quoted() const {
    if (End()) return "end of file";
    const unsigned char c = static_cast<unsigned char>(Peek());
    if (c == '\n' || c == '\r') return "end of line";
    if (c >= 0x20 && c < 0x7F) return std::string("'") + Peek() + "'";
    char hex[8];
    std::snprintf(hex, sizeof(hex), "0x%02X", c);
    return hex;
  }

  void SkipSpace() {
    while (Peek() == ' ' || Peek() == '\t') ++at_;
  }
  void SkipComment() {
    while (!End() && Peek() != '\n') ++at_;
  }
  bool Newline() {
    if (Peek() == '\r' && Peek(1) == '\n') ++at_;
    if (Peek() != '\n') return false;
    ++at_;
    ++line_;
    return true;
  }
  // Spaces, comments and ends of lines.
  void SkipBlank() {
    do {
      SkipSpace();
      if (Peek() == '#') SkipComment();
    } while (Newline());
  }

  // a.b."c d"
  std::string ReadKey() {
    std::string key;
    for (;;) {
      SkipSpace();
      std::string part;
      if (Peek() == '"' || Peek() == '\'') {
        part = ReadString();
        if (part.find('.') != std::string::npos) Fail("a key can't have a dot inside quotes");
      } else {
        while (IsBare(Peek())) part += text_[at_++];
      }
      if (part.empty()) Fail("a key was expected, not " + Quoted());
      key += part;
      SkipSpace();
      if (Peek() != '.') return key;
      ++at_;
      key += '.';
    }
  }

  void ReadTable() {
    ++at_;
    if (Peek() == '[') Fail("[[lists of tables]] can't be used in a recipe; name each table");
    const std::string key = ReadKey();
    if (Peek() != ']') Fail("']' was expected after the table's name, not " + Quoted());
    ++at_;
    if (values_.contains(key)) Fail("\"" + key + "\" is already a value, so it can't be a table");
    CheckParents(key);
    if (!headers_.insert(key).second) Fail("the table [" + key + "] is here twice");
    AddTables(key);
    tables_.insert(key);
    table_ = key + ".";
  }

  void ReadPair() {
    const std::string key = table_ + ReadKey();
    if (Peek() != '=') Fail("'=' was expected after the key, not " + Quoted());
    ++at_;
    SkipSpace();
    if (tables_.contains(key)) Fail("\"" + key + "\" is already a table, so it can't be a value");
    CheckParents(key);
    if (!values_.insert(key).second) Fail("the key \"" + key + "\" is here twice");
    AddTables(key);
    out_.emplace_back(key, Peek() == '[' ? ReadArray() : std::vector<std::string>{ReadValue()});
  }

  void CheckParents(const std::string& key) const {
    for (std::size_t dot = key.find('.'); dot != std::string::npos; dot = key.find('.', dot + 1))
      if (values_.contains(key.substr(0, dot)))
        Fail("\"" + key.substr(0, dot) + "\" is already a value, so it can't be a table");
  }
  void AddTables(const std::string& key) {
    for (std::size_t dot = key.find('.'); dot != std::string::npos; dot = key.find('.', dot + 1))
      tables_.insert(key.substr(0, dot));
  }

  std::vector<std::string> ReadArray() {
    ++at_;
    std::vector<std::string> items;
    for (;;) {
      SkipBlank();
      if (Peek() == ']') break;
      if (Peek() == '[') Fail("a list inside a list can't be used in a recipe");
      items.push_back(ReadValue());
      SkipBlank();
      if (Peek() == ',') {
        ++at_;
        continue;
      }
      if (Peek() != ']') Fail("',' or ']' was expected in the list, not " + Quoted());
    }
    ++at_;
    return items;
  }

  std::string ReadValue() {
    if (Peek() == '"' || Peek() == '\'') return ReadString();
    if (Peek() == '{') Fail("{inline tables} can't be used in a recipe; use a [table]");
    std::string word;
    while (IsBare(Peek()) || Peek() == '+' || Peek() == '.' || Peek() == ':') word += text_[at_++];
    if (word.empty()) Fail("a value was expected, not " + Quoted());
    if (word == "true" || word == "false") return word;
    return Number(word);
  }

  // The number as std::from_chars reads it: no '+', no '_'.
  std::string Number(const std::string& word) const {
    const std::string wrong =
        "\"" + word + "\" isn't a number, true or false (text needs quotes around it)";
    std::string out;
    std::size_t k = 0;
    if (word[0] == '+' || word[0] == '-') {
      if (word[0] == '-') out = "-";
      k = 1;
    }
    const auto digits = [&] {
      const std::size_t first = out.size();
      for (; k < word.size() && (IsDigit(word[k]) || word[k] == '_'); ++k) {
        if (IsDigit(word[k])) out += word[k];
        else if (out.size() == first || k + 1 >= word.size() || !IsDigit(word[k + 1])) Fail(wrong);
      }
      if (out.size() == first) Fail(wrong);
      return out.size() - first;
    };
    const std::size_t start = out.size();
    if (digits() > 1 && out[start] == '0') Fail("\"" + word + "\" can't start with a 0");
    bool whole = true;
    if (k < word.size() && word[k] == '.') {
      whole = false;
      out += word[k++];
      digits();
    }
    if (k < word.size() && (word[k] == 'e' || word[k] == 'E')) {
      whole = false;
      out += word[k++];
      if (k < word.size() && (word[k] == '+' || word[k] == '-')) out += word[k++];
      digits();
    }
    if (k != word.size()) Fail(wrong);
    const char* end = out.data() + out.size();
    i64 n = 0;
    double d = 0;
    if (whole ? std::from_chars(out.data(), end, n).ec != std::errc()
              : std::from_chars(out.data(), end, d).ec != std::errc() || !std::isfinite(d))
      Fail("\"" + word + "\" is too big");
    return out;
  }

  std::string ReadString() {
    const char quote = Peek();
    if (Peek(1) == quote && Peek(2) == quote) Fail("text over several lines can't be used in a recipe");
    ++at_;
    std::string out;
    for (;;) {
      if (End() || Peek() == '\n' || Peek() == '\r') Fail("the text has no closing quote");
      const char c = text_[at_++];
      if (c == quote) return out;
      if (c == '\\' && quote == '"') out += Escape();
      else out += c;
    }
  }

  std::string Escape() {
    const char c = End() ? '\0' : text_[at_++];
    switch (c) {
      case 'b': return "\b";
      case 't': return "\t";
      case 'n': return "\n";
      case 'f': return "\f";
      case 'r': return "\r";
      case '"': return "\"";
      case '\\': return "\\";
      case 'u':
      case 'U': break;
      default: Fail("the text has a \\ that starts nothing known (write \\\\ for a backslash)");
    }
    const std::size_t size = c == 'u' ? 4 : 8;
    const std::string_view hex = text_.substr(std::min(at_, text_.size()), size);
    u32 code = 0;
    const auto [end, error] = std::from_chars(hex.data(), hex.data() + hex.size(), code, 16);
    if (hex.size() != size || error != std::errc() || end != hex.data() + size || code > 0x10FFFF ||
        (code >= 0xD800 && code < 0xE000))
      Fail("the text has a \\u without a character's code");
    at_ += size;
    std::string out;
    if (code < 0x80) {
      out += static_cast<char>(code);
    } else if (code < 0x800) {
      out += static_cast<char>(0xC0 | code >> 6);
      out += static_cast<char>(0x80 | (code & 0x3F));
    } else {
      if (code < 0x10000) {
        out += static_cast<char>(0xE0 | code >> 12);
      } else {
        out += static_cast<char>(0xF0 | code >> 18);
        out += static_cast<char>(0x80 | (code >> 12 & 0x3F));
      }
      out += static_cast<char>(0x80 | (code >> 6 & 0x3F));
      out += static_cast<char>(0x80 | (code & 0x3F));
    }
    return out;
  }

  std::string_view text_;
  std::size_t at_ = 0;
  int line_ = 1;
  std::string table_;  // the current table, with its dot
  std::set<std::string> headers_, tables_, values_;
  std::vector<std::pair<std::string, std::vector<std::string>>> out_;
};

}  // namespace

std::string AddRecipeToml(Recipe& recipe, std::string_view name, std::string_view text) {
  Reader reader(text);
  try {
    // All or nothing: a file with a mistake changes no number.
    for (auto& [key, values] : reader.Read())
      recipe.SetList(std::string(name) + "." + key, std::move(values));
  } catch (const TomlError& e) {
    return std::string(name) + ".toml, line " + std::to_string(reader.line()) + ": " + e.what();
  }
  return "";
}

}  // namespace nhllegacy::hut
