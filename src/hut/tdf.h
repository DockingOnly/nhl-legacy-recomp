// nhllegacy - the local HUT server: the TDF codec.
//
// TDF is the tagged binary format of every Blaze request and reply (server/blaze/tdf.py is the
// Python original and the reference for this file). Each field is a 3-byte tag (four characters,
// 6 bits each, offset by 0x20), a type byte and a value. Structs end with a 0 byte. Integers are
// variable length: the first byte holds a continuation bit, a sign bit and 6 bits of value, later
// bytes 7 bits each.
//
// Plain C++23 and no SDK or rex headers, so it builds into the host-only test exe (tests/hut).
//
// The decoder faces a game that is not ours: anything malformed is an error (never a crash), and
// the work it does is bounded by the packet's size (every list or map element takes at least one
// byte, structs must end with their 0 byte, nesting stops at kMaxDepth, integers at 64 bits).
//
// The encoder writes struct members in tag order, because the game's decoder walks its member
// table in that order. Fields that are already in order are written as they are.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace nhllegacy::hut::tdf {

using u8 = std::uint8_t;
using u32 = std::uint32_t;
using i64 = std::int64_t;
using Bytes = std::vector<u8>;

// The wire types, numbered as on the wire.
enum class Type : u8 {
  Int = 0,
  String = 1,
  Blob = 2,
  Struct = 3,
  List = 4,
  Map = 5,
  Union = 6,
  IntList = 7,
  ObjectType = 8,
  ObjectId = 9,
  Float = 10,
};

// The name tdf.py's dump prints for a type ("int", "int list", "object id", ...).
std::string_view TypeName(Type type);

inline constexpr u8 kUnionUnset = 0x7F;  // a union's member byte when nothing is set
inline constexpr int kMaxDepth = 32;     // structs, unions, lists and maps inside each other
inline constexpr int kMaxVarintBytes = 10;  // 6 + 9 * 7 bits: a 64-bit value and its sign

// A small result: a value, or the reason it could not be made. No exceptions in the decoder.
template <class T>
class Expected {
 public:
  Expected(T value) : value_(std::move(value)), ok_(true) {}
  static Expected Fail(std::string message) {
    Expected e{T{}};
    e.ok_ = false;
    e.error_ = std::move(message);
    return e;
  }
  explicit operator bool() const { return ok_; }
  bool ok() const { return ok_; }
  T& operator*() { return value_; }
  const T& operator*() const { return value_; }
  T* operator->() { return &value_; }
  const T* operator->() const { return &value_; }
  const std::string& error() const { return error_; }

 private:
  T value_;
  bool ok_;
  std::string error_;
};

// Four characters packed as on the wire: 6 bits each, (character - 0x20), most significant first,
// in 24 bits. "UID" is padded with a space. Compares like the four-character string.
class Tag {
 public:
  constexpr Tag() = default;
  // From a literal of up to four characters, checked at compile time: Tag t = "UID";
  template <std::size_t N>
  consteval Tag(const char (&text)[N]) : packed_(Pack(text, N - 1)) {
    static_assert(N <= 5, "a TDF tag has at most four characters");
  }
  static constexpr Tag FromPacked(u32 packed) {
    Tag t;
    t.packed_ = packed & 0xFFFFFF;
    return t;
  }
  // From text known only at run time (upper-cased, padded or cut to four characters).
  static constexpr Tag Make(std::string_view text) { return FromPacked(Pack(text.data(), text.size())); }

  constexpr u32 packed() const { return packed_; }
  // The tag as text, without its trailing spaces ("UID").
  std::string Str() const;

  friend constexpr bool operator==(Tag a, Tag b) { return a.packed_ == b.packed_; }
  friend constexpr auto operator<=>(Tag a, Tag b) { return a.packed_ <=> b.packed_; }

 private:
  static constexpr u32 Pack(const char* text, std::size_t size) {
    u32 value = 0;
    for (std::size_t i = 0; i < 4; ++i) {
      char c = i < size ? text[i] : ' ';
      if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
      value = (value << 6) | ((static_cast<u32>(static_cast<unsigned char>(c)) - 0x20) & 0x3F);
    }
    return value;
  }
  u32 packed_ = 0;  // four spaces
};

struct Field;
using Fields = std::vector<Field>;
using Blob = Bytes;

struct ObjectTypeValue {  // an object type: (component, type)
  i64 component = 0, type = 0;
  bool operator==(const ObjectTypeValue&) const = default;
};
struct ObjectIdValue {  // an object id: (component, type, id)
  i64 component = 0, type = 0, id = 0;
  bool operator==(const ObjectIdValue&) const = default;
};

struct Value;

// A list: its element type, and the elements.
struct ListValue {
  u8 element = 0;  // a Type; kept as a byte so an empty list with an odd type still round trips
  std::vector<Value> items;
};
// A map: key and value types, and key, value, key, value ... (two Values per entry).
struct MapValue {
  u8 key = 0, value = 0;
  std::vector<Value> items;
};
// A union field: the active member, and its one field (none while it is unset).
struct UnionValue {
  u8 member = kUnionUnset;
  Fields inner;  // zero or one field
};
// An element of a list of unions (see IsUnionList): the member byte, then that member's struct
// fields and their 0 end byte. Nothing on the wire marks the element as a union, so the reader
// knows these lists by their tag.
struct UnionElement {
  u8 member = kUnionUnset;
  Fields fields;  // empty while unset
};

// What a field or a list element holds. Which alternative is used follows the wire type:
// Int i64, String std::string, Blob Blob, Struct Fields, List ListValue, Map MapValue, Union
// UnionValue, IntList std::vector<i64>, ObjectType, ObjectId, Float float; UnionElement for the
// elements of a union list (wire type Struct).
struct Value {
  using Variant = std::variant<i64, std::string, Blob, Fields, ListValue, MapValue, UnionValue,
                               std::vector<i64>, ObjectTypeValue, ObjectIdValue, float,
                               UnionElement>;
  Variant v;

  // Defined after Field (the variant's members need it complete).
  Value();
  Value(Variant variant);
  template <class T>
    requires(std::is_integral_v<T> && !std::is_same_v<T, bool>)
  Value(T number);
  Value(bool flag);
  Value(const char* text);
  Value(std::string text);
  Value(Blob blob);
  Value(Fields fields);
  Value(ListValue list);
  Value(MapValue map);
  Value(UnionValue u);
  Value(std::vector<i64> ints);
  Value(ObjectTypeValue o);
  Value(ObjectIdValue o);
  Value(float number);
  Value(UnionElement e);

  template <class T>
  const T* Get() const { return std::get_if<T>(&v); }
  template <class T>
  T* Get() { return std::get_if<T>(&v); }
};

struct Field {
  Tag tag;
  Type type = Type::Int;
  Value value;
};

inline Value::Value() = default;
inline Value::Value(Variant variant) : v(std::move(variant)) {}
template <class T>
  requires(std::is_integral_v<T> && !std::is_same_v<T, bool>)
Value::Value(T number) : v(static_cast<i64>(number)) {}
inline Value::Value(bool flag) : v(static_cast<i64>(flag)) {}
inline Value::Value(const char* text) : v(std::string(text)) {}
inline Value::Value(std::string text) : v(std::move(text)) {}
inline Value::Value(Blob blob) : v(std::move(blob)) {}
inline Value::Value(Fields fields) : v(std::move(fields)) {}
inline Value::Value(ListValue list) : v(std::move(list)) {}
inline Value::Value(MapValue map) : v(std::move(map)) {}
inline Value::Value(UnionValue u) : v(std::move(u)) {}
inline Value::Value(std::vector<i64> ints) : v(std::move(ints)) {}
inline Value::Value(ObjectTypeValue o) : v(o) {}
inline Value::Value(ObjectIdValue o) : v(o) {}
inline Value::Value(float number) : v(number) {}
inline Value::Value(UnionElement e) : v(std::move(e)) {}

// Lists of unions on the wire have element type Struct, and each element is the union's member
// byte, then that member's fields and their 0 end byte. These are the tags known to hold one.
// (GameManager's HNET: list<NetworkAddress>.)
bool IsUnionList(Tag tag);

// --- decoding ------------------------------------------------------------------------------

// A packet body: fields to the end of the data. Errors carry tdf.py's messages ("TDF ends
// early", "TDF count N with M bytes left", "TDF nested too deep", "TDF integer too long",
// "unknown TDF type N at P", "TDF struct without its end", "TDF integer too large").
Expected<Fields> Decode(std::span<const u8> data);

// --- encoding ------------------------------------------------------------------------------

// Appends the fields to `out`, structs' members in tag order. Throws std::logic_error when a
// field's value doesn't fit its type (a programming error, never a data error).
void Encode(const Fields& fields, Bytes& out);
Bytes Encode(const Fields& fields);

// A signed variable-length integer, as the wire has it.
void EncodeVarint(i64 value, Bytes& out);

// --- text ----------------------------------------------------------------------------------

// The readable tree tdf.py's dump prints (same lines, no trailing newline; "" for no fields).
std::string Dump(const Fields& fields);

// --- building and reading ------------------------------------------------------------------

Field I(Tag tag, i64 value);
Field S(Tag tag, std::string value);
Field B(Tag tag, Blob value);
Field F(Tag tag, float value);
Field Struct(Tag tag, Fields fields);
Field IntList(Tag tag, std::vector<i64> values);
Field ObjType(Tag tag, i64 component, i64 type);
Field ObjId(Tag tag, i64 component, i64 type, i64 id);
// A list of any element type: the elements as Values.
Field List(Tag tag, Type element, std::vector<Value> items);
Field Ints(Tag tag, const std::vector<i64>& values);            // list<int>
Field Strings(Tag tag, const std::vector<std::string>& values);  // list<string>
Field Structs(Tag tag, std::vector<Fields> values);             // list<struct>
Field Map(Tag tag, Type key, Type value, std::vector<std::pair<Value, Value>> entries);
Field Union(Tag tag, u8 member, Field inner);
Field UnionUnset(Tag tag);

const Field* Find(const Fields& fields, Tag tag);
// A member's integer or text value, or the default when it is missing or another type.
i64 Int(const Fields& fields, Tag tag, i64 fallback = 0);
std::string Str(const Fields& fields, Tag tag, std::string fallback = {});

}  // namespace nhllegacy::hut::tdf
