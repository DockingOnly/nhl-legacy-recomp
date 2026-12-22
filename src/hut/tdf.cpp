// nhllegacy - the local HUT server: the TDF codec. See tdf.h.

#include "tdf.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cstring>
#include <stdexcept>

namespace nhllegacy::hut::tdf {

namespace {

constexpr u8 kStructType = static_cast<u8>(Type::Struct);
// The most items memory is reserved for up front: a count comes from the message, unchecked.
constexpr std::size_t kReserveMax = 1024;

// --- decoding --------------------------------------------------------------------------------

class Reader {
 public:
  explicit Reader(std::span<const u8> data) : data_(data) {}

  const std::string& error() const { return error_; }

  bool TopFields(Fields& out) { return ReadFields(true, out); }

 private:
  struct Nest {
    Reader& r;
    bool ok;
    explicit Nest(Reader& reader) : r(reader), ok(++reader.depth_ <= kMaxDepth) {
      if (!ok) r.Fail("TDF nested too deep");
    }
    ~Nest() { --r.depth_; }
  };

  bool Fail(std::string message) {
    if (error_.empty()) error_ = std::move(message);
    return false;
  }

  std::size_t Left() const { return data_.size() - at_; }

  bool Byte(u8& out) {
    if (at_ >= data_.size()) return Fail("TDF ends early");
    out = data_[at_++];
    return true;
  }

  bool Take(std::size_t n, std::span<const u8>& out) {
    if (n > Left()) return Fail("TDF ends early");
    out = data_.subspan(at_, n);
    at_ += n;
    return true;
  }

  bool Varint(i64& out) {
    u8 b;
    if (!Byte(b)) return false;
    const bool negative = (b & 0x40) != 0;
    std::uint64_t value = b & 0x3F;
    int shift = 6, size = 1;
    bool lost = false;  // bits that don't fit 64
    while (b & 0x80) {
      if (++size > kMaxVarintBytes) return Fail("TDF integer too long");
      if (!Byte(b)) return false;
      const std::uint64_t part = b & 0x7F;
      if (part != 0) {
        if (shift >= 64 || ((part << shift) >> shift) != part) lost = true;
        else value |= part << shift;
      }
      shift += 7;
    }
    // A signed 64-bit value: magnitude up to 2^63 (only as a negative one).
    constexpr std::uint64_t kLimit = std::uint64_t{1} << 63;
    if (lost || value > kLimit || (value == kLimit && !negative)) return Fail("TDF integer too large");
    out = negative ? static_cast<i64>(std::uint64_t{0} - value) : static_cast<i64>(value);
    return true;
  }

  // A list or map length: each element takes at least a byte, so a count larger than what is
  // left is malformed (and would otherwise run on and on).
  bool Count(std::size_t& out) {
    i64 n;
    if (!Varint(n)) return false;
    if (n < 0 || static_cast<std::uint64_t>(n) > Left()) {
      return Fail("TDF count " + std::to_string(n) + " with " + std::to_string(Left()) + " bytes left");
    }
    out = static_cast<std::size_t>(n);
    return true;
  }

  // `tag` is the field's tag when `kind` is the field's own type (lists of unions are known by
  // it); nested values carry no tag.
  bool ReadValue(u8 kind, Tag tag, Value& out) {
    switch (static_cast<Type>(kind)) {
      case Type::Int: {
        i64 n;
        if (!Varint(n)) return false;
        out = Value(n);
        return true;
      }
      case Type::String: {
        std::size_t n;
        std::span<const u8> raw;
        if (!Count(n) || !Take(n, raw)) return false;
        while (!raw.empty() && raw.back() == 0) raw = raw.first(raw.size() - 1);
        out = Value(std::string(reinterpret_cast<const char*>(raw.data()), raw.size()));
        return true;
      }
      case Type::Blob: {
        std::size_t n;
        std::span<const u8> raw;
        if (!Count(n) || !Take(n, raw)) return false;
        out = Value(Blob(raw.begin(), raw.end()));
        return true;
      }
      case Type::Struct: {
        Nest nest(*this);
        if (!nest.ok) return false;
        Fields fields;
        if (!ReadFields(false, fields)) return false;
        out = Value(std::move(fields));
        return true;
      }
      case Type::List: {
        ListValue list;
        std::size_t n;
        if (!Byte(list.element) || !Count(n)) return false;
        Nest nest(*this);
        if (!nest.ok) return false;
        list.items.reserve(std::min(n, kReserveMax));
        const bool unions = list.element == kStructType && IsUnionList(tag);
        for (std::size_t i = 0; i < n; ++i) {
          Value item;
          if (unions ? !ReadUnionElement(item) : !ReadValue(list.element, Tag{}, item)) return false;
          list.items.push_back(std::move(item));
        }
        out = Value(std::move(list));
        return true;
      }
      case Type::Map: {
        MapValue map;
        std::size_t n;
        if (!Byte(map.key) || !Byte(map.value) || !Count(n)) return false;
        Nest nest(*this);
        if (!nest.ok) return false;
        map.items.reserve(std::min(n, kReserveMax) * 2);
        for (std::size_t i = 0; i < n; ++i) {
          Value k, v;
          if (!ReadValue(map.key, Tag{}, k) || !ReadValue(map.value, Tag{}, v)) return false;
          map.items.push_back(std::move(k));
          map.items.push_back(std::move(v));
        }
        out = Value(std::move(map));
        return true;
      }
      case Type::Union: {
        UnionValue u;
        if (!Byte(u.member)) return false;
        if (u.member != kUnionUnset) {
          Nest nest(*this);
          if (!nest.ok) return false;
          Field inner;
          if (!ReadField(inner)) return false;
          u.inner.push_back(std::move(inner));
        }
        out = Value(std::move(u));
        return true;
      }
      case Type::IntList: {
        std::size_t n;
        if (!Count(n)) return false;
        std::vector<i64> ints(n);
        for (auto& v : ints) {
          if (!Varint(v)) return false;
        }
        out = Value(std::move(ints));
        return true;
      }
      case Type::ObjectType: {
        ObjectTypeValue o;
        if (!Varint(o.component) || !Varint(o.type)) return false;
        out = Value(o);
        return true;
      }
      case Type::ObjectId: {
        ObjectIdValue o;
        if (!Varint(o.component) || !Varint(o.type) || !Varint(o.id)) return false;
        out = Value(o);
        return true;
      }
      case Type::Float: {
        std::span<const u8> raw;
        if (!Take(4, raw)) return false;
        const std::uint32_t bits = (std::uint32_t{raw[0]} << 24) | (std::uint32_t{raw[1]} << 16) |
                                   (std::uint32_t{raw[2]} << 8) | raw[3];
        out = Value(std::bit_cast<float>(bits));
        return true;
      }
    }
    return Fail("unknown TDF type " + std::to_string(kind) + " at " + std::to_string(at_ - 1));
  }

  bool ReadUnionElement(Value& out) {
    UnionElement e;
    if (!Byte(e.member)) return false;
    if (e.member != kUnionUnset) {
      Nest nest(*this);
      if (!nest.ok) return false;
      if (!ReadFields(false, e.fields)) return false;
    }
    out = Value(std::move(e));
    return true;
  }

  bool ReadField(Field& out) {
    std::span<const u8> raw;
    u8 kind;
    if (!Take(3, raw) || !Byte(kind)) return false;
    out.tag = Tag::FromPacked((u32{raw[0]} << 16) | (u32{raw[1]} << 8) | raw[2]);
    out.type = static_cast<Type>(kind);
    return ReadValue(kind, out.tag, out.value);
  }

  // A struct's fields up to its 0 end byte, or (top) every field to the end.
  bool ReadFields(bool top, Fields& out) {
    for (;;) {
      if (at_ >= data_.size()) return top ? true : Fail("TDF struct without its end");
      if (!top && data_[at_] == 0) {
        ++at_;
        return true;
      }
      Field f;
      if (!ReadField(f)) return false;
      out.push_back(std::move(f));
    }
  }

  std::span<const u8> data_;
  std::size_t at_ = 0;
  int depth_ = 0;
  std::string error_;
};

// --- encoding --------------------------------------------------------------------------------

[[noreturn]] void BadValue(const char* what) { throw std::logic_error(std::string("TDF encode: ") + what); }

template <class T>
const T& Need(const Value& value, const char* what) {
  const T* p = value.Get<T>();
  if (!p) BadValue(what);
  return *p;
}

void EncodeFieldList(const Fields& fields, Bytes& out);

void EncodeValue(u8 kind, const Value& value, Bytes& out) {
  switch (static_cast<Type>(kind)) {
    case Type::Int:
      EncodeVarint(Need<i64>(value, "an int field without an integer"), out);
      return;
    case Type::String: {
      const auto& s = Need<std::string>(value, "a string field without a string");
      EncodeVarint(static_cast<i64>(s.size() + 1), out);
      out.insert(out.end(), s.begin(), s.end());
      out.push_back(0);
      return;
    }
    case Type::Blob: {
      const auto& b = Need<Blob>(value, "a blob field without a blob");
      EncodeVarint(static_cast<i64>(b.size()), out);
      out.insert(out.end(), b.begin(), b.end());
      return;
    }
    case Type::Struct:
      if (const auto* e = value.Get<UnionElement>()) {  // an element of a list of unions
        out.push_back(e->member);
        if (e->member != kUnionUnset) {
          EncodeFieldList(e->fields, out);
          out.push_back(0);
        }
        return;
      }
      EncodeFieldList(Need<Fields>(value, "a struct field without fields"), out);
      out.push_back(0);
      return;
    case Type::List: {
      const auto& list = Need<ListValue>(value, "a list field without a list");
      out.push_back(list.element);
      EncodeVarint(static_cast<i64>(list.items.size()), out);
      for (const auto& item : list.items) EncodeValue(list.element, item, out);
      return;
    }
    case Type::Map: {
      const auto& map = Need<MapValue>(value, "a map field without a map");
      if (map.items.size() % 2 != 0) BadValue("a map with an odd number of items");
      out.push_back(map.key);
      out.push_back(map.value);
      EncodeVarint(static_cast<i64>(map.items.size() / 2), out);
      for (std::size_t i = 0; i < map.items.size(); i += 2) {
        EncodeValue(map.key, map.items[i], out);
        EncodeValue(map.value, map.items[i + 1], out);
      }
      return;
    }
    case Type::Union: {
      const auto& u = Need<UnionValue>(value, "a union field without a union");
      out.push_back(u.member);
      if (u.member != kUnionUnset) {
        if (u.inner.size() != 1) BadValue("a set union without its one field");
        EncodeFieldList(u.inner, out);
      }
      return;
    }
    case Type::IntList: {
      const auto& ints = Need<std::vector<i64>>(value, "an int list field without integers");
      EncodeVarint(static_cast<i64>(ints.size()), out);
      for (i64 v : ints) EncodeVarint(v, out);
      return;
    }
    case Type::ObjectType: {
      const auto& o = Need<ObjectTypeValue>(value, "an object type field without one");
      EncodeVarint(o.component, out);
      EncodeVarint(o.type, out);
      return;
    }
    case Type::ObjectId: {
      const auto& o = Need<ObjectIdValue>(value, "an object id field without one");
      EncodeVarint(o.component, out);
      EncodeVarint(o.type, out);
      EncodeVarint(o.id, out);
      return;
    }
    case Type::Float: {
      const auto bits = std::bit_cast<std::uint32_t>(Need<float>(value, "a float field without a float"));
      for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<u8>(bits >> shift));
      return;
    }
  }
  BadValue("an unknown type");
}

void EncodeOne(const Field& f, Bytes& out) {
  const u32 tag = f.tag.packed();
  out.push_back(static_cast<u8>(tag >> 16));
  out.push_back(static_cast<u8>(tag >> 8));
  out.push_back(static_cast<u8>(tag));
  out.push_back(static_cast<u8>(f.type));
  EncodeValue(static_cast<u8>(f.type), f.value, out);
}

void EncodeFieldList(const Fields& fields, Bytes& out) {
  const auto by_tag = [](const Field& a, const Field& b) { return a.tag < b.tag; };
  if (std::is_sorted(fields.begin(), fields.end(), by_tag)) {
    for (const auto& f : fields) EncodeOne(f, out);
    return;
  }
  std::vector<const Field*> order;
  order.reserve(fields.size());
  for (const auto& f : fields) order.push_back(&f);
  std::stable_sort(order.begin(), order.end(), [](const Field* a, const Field* b) { return a->tag < b->tag; });
  for (const Field* f : order) EncodeOne(*f, out);
}

// --- text ------------------------------------------------------------------------------------

// Python's repr of a string or bytes: single quotes unless there is a ' and no ".
std::string Quote(std::string_view s, bool bytes) {
  const bool single = s.find('\'') == std::string_view::npos || s.find('"') != std::string_view::npos;
  const char quote = single ? '\'' : '"';
  std::string out = bytes ? "b" : "";
  out += quote;
  for (unsigned char c : s) {
    if (c == '\\') out += "\\\\";
    else if (c == static_cast<unsigned char>(quote)) { out += '\\'; out += quote; }
    else if (c == '\t') out += "\\t";
    else if (c == '\n') out += "\\n";
    else if (c == '\r') out += "\\r";
    else if (c < 0x20 || c == 0x7F || (bytes && c >= 0x80)) {
      static constexpr char kHex[] = "0123456789abcdef";
      out += "\\x";
      out += kHex[c >> 4];
      out += kHex[c & 15];
    } else out += static_cast<char>(c);
  }
  out += quote;
  return out;
}

std::string FloatRepr(float f) {
  const double d = f;
  char buf[64];
  const auto r = std::to_chars(buf, buf + sizeof buf, d);
  std::string s(buf, r.ptr);
  if (s.find_first_of(".en") == std::string::npos) s += ".0";  // Python: 1.0, not 1
  return s;
}

std::string HexOf(const Blob& b) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string s;
  s.reserve(b.size() * 2);
  for (u8 c : b) {
    s += kHex[c >> 4];
    s += kHex[c & 15];
  }
  return s;
}

std::string ReprValue(const Value& value);

// Python's repr of a decoded Field (a dataclass): Field(tag='UID', type=0, value=5, extra=None).
std::string ReprField(const Field& f) {
  std::string extra = "None";
  if (const auto* list = f.value.Get<ListValue>()) extra = std::to_string(list->element);
  else if (const auto* map = f.value.Get<MapValue>()) extra = "(" + std::to_string(map->key) + ", " + std::to_string(map->value) + ")";
  else if (const auto* u = f.value.Get<UnionValue>()) extra = std::to_string(u->member);
  return "Field(tag=" + Quote(f.tag.Str(), false) + ", type=" + std::to_string(static_cast<int>(f.type)) +
         ", value=" + ReprValue(f.value) + ", extra=" + extra + ")";
}

std::string ReprFields(const Fields& fields) {
  std::string s = "[";
  for (std::size_t i = 0; i < fields.size(); ++i) {
    if (i) s += ", ";
    s += ReprField(fields[i]);
  }
  return s + "]";
}

std::string ReprValue(const Value& value) {
  struct V {
    std::string operator()(i64 n) const { return std::to_string(n); }
    std::string operator()(const std::string& s) const { return Quote(s, false); }
    std::string operator()(const Blob& b) const { return Quote(std::string_view(reinterpret_cast<const char*>(b.data()), b.size()), true); }
    std::string operator()(const Fields& f) const { return ReprFields(f); }
    std::string operator()(const ListValue& l) const {
      std::string s = "[";
      for (std::size_t i = 0; i < l.items.size(); ++i) {
        if (i) s += ", ";
        s += ReprValue(l.items[i]);
      }
      return s + "]";
    }
    std::string operator()(const MapValue& m) const {
      std::string s = "[";
      for (std::size_t i = 0; i + 1 < m.items.size(); i += 2) {
        if (i) s += ", ";
        s += "(" + ReprValue(m.items[i]) + ", " + ReprValue(m.items[i + 1]) + ")";
      }
      return s + "]";
    }
    std::string operator()(const UnionValue& u) const { return u.inner.empty() ? "None" : ReprField(u.inner[0]); }
    std::string operator()(const std::vector<i64>& ints) const {
      std::string s = "[";
      for (std::size_t i = 0; i < ints.size(); ++i) {
        if (i) s += ", ";
        s += std::to_string(ints[i]);
      }
      return s + "]";
    }
    std::string operator()(const ObjectTypeValue& o) const { return "(" + std::to_string(o.component) + ", " + std::to_string(o.type) + ")"; }
    std::string operator()(const ObjectIdValue& o) const {
      return "(" + std::to_string(o.component) + ", " + std::to_string(o.type) + ", " + std::to_string(o.id) + ")";
    }
    std::string operator()(float f) const { return FloatRepr(f); }
    std::string operator()(const UnionElement& e) const {
      return "(" + std::to_string(e.member) + ", " + (e.member == kUnionUnset ? std::string("None") : ReprFields(e.fields)) + ")";
    }
  };
  return std::visit(V{}, value.v);
}

void DumpFields(const Fields& fields, int indent, std::vector<std::string>& lines) {
  const std::string pad(static_cast<std::size_t>(indent) * 2, ' ');
  for (const Field& f : fields) {
    const std::string tag = f.tag.Str();
    if (f.type == Type::Struct && f.value.Get<Fields>()) {
      lines.push_back(pad + tag + " struct");
      DumpFields(*f.value.Get<Fields>(), indent + 1, lines);
    } else if (f.type == Type::Union && f.value.Get<UnionValue>()) {
      const auto& u = *f.value.Get<UnionValue>();
      if (u.inner.empty()) {
        lines.push_back(pad + tag + " union (unset)");
      } else {
        lines.push_back(pad + tag + " union member " + std::to_string(u.member));
        DumpFields(u.inner, indent + 1, lines);
      }
    } else if (f.type == Type::List && f.value.Get<ListValue>() && f.value.Get<ListValue>()->element == kStructType) {
      const auto& list = *f.value.Get<ListValue>();
      lines.push_back(pad + tag + " list of " + std::to_string(list.items.size()) + " structs");
      for (std::size_t i = 0; i < list.items.size(); ++i) {
        const Fields* item = list.items[i].Get<Fields>();
        if (const auto* e = list.items[i].Get<UnionElement>()) {
          lines.push_back(pad + "  [" + std::to_string(i) + "] union member " + std::to_string(e->member));
          item = &e->fields;
        } else {
          lines.push_back(pad + "  [" + std::to_string(i) + "]");
        }
        if (item) DumpFields(*item, indent + 2, lines);
      }
    } else if (f.type == Type::Blob && f.value.Get<Blob>()) {
      lines.push_back(pad + tag + " blob " + HexOf(*f.value.Get<Blob>()));
    } else {
      lines.push_back(pad + tag + " " + std::string(TypeName(f.type)) + " " + ReprValue(f.value));
    }
  }
}

bool KnownType(Type t) { return static_cast<u8>(t) <= static_cast<u8>(Type::Float); }

}  // namespace

// --- public ----------------------------------------------------------------------------------

std::string_view TypeName(Type type) {
  switch (type) {
    case Type::Int: return "int";
    case Type::String: return "string";
    case Type::Blob: return "blob";
    case Type::Struct: return "struct";
    case Type::List: return "list";
    case Type::Map: return "map";
    case Type::Union: return "union";
    case Type::IntList: return "int list";
    case Type::ObjectType: return "object type";
    case Type::ObjectId: return "object id";
    case Type::Float: return "float";
  }
  return "unknown";
}

std::string Tag::Str() const {
  std::string s(4, ' ');
  for (int i = 0; i < 4; ++i) s[static_cast<std::size_t>(3 - i)] = static_cast<char>(((packed_ >> (6 * i)) & 0x3F) + 0x20);
  while (!s.empty() && s.back() == ' ') s.pop_back();
  return s;
}

bool IsUnionList(Tag tag) {
  static constexpr Tag kHnet = "HNET";
  return tag == kHnet;
}

Expected<Fields> Decode(std::span<const u8> data) {
  Reader reader(data);
  Fields fields;
  if (!reader.TopFields(fields)) return Expected<Fields>::Fail(reader.error());
  return fields;
}

void EncodeVarint(i64 value, Bytes& out) {
  const bool negative = value < 0;
  std::uint64_t magnitude = negative ? std::uint64_t{0} - static_cast<std::uint64_t>(value) : static_cast<std::uint64_t>(value);
  const u8 first = static_cast<u8>((magnitude & 0x3F) | (negative ? 0x40 : 0));
  magnitude >>= 6;
  out.push_back(static_cast<u8>(first | (magnitude ? 0x80 : 0)));
  while (magnitude) {
    const u8 b = static_cast<u8>(magnitude & 0x7F);
    magnitude >>= 7;
    out.push_back(static_cast<u8>(b | (magnitude ? 0x80 : 0)));
  }
}

void Encode(const Fields& fields, Bytes& out) {
  for (const Field& f : fields) {
    if (!KnownType(f.type)) BadValue("an unknown type");
  }
  EncodeFieldList(fields, out);
}

Bytes Encode(const Fields& fields) {
  Bytes out;
  Encode(fields, out);
  return out;
}

std::string Dump(const Fields& fields) {
  std::vector<std::string> lines;
  DumpFields(fields, 0, lines);
  std::string out;
  for (const auto& line : lines) {
    if (!out.empty()) out += '\n';
    out += line;
  }
  return out;
}

Field I(Tag tag, i64 value) { return {tag, Type::Int, Value(value)}; }
Field S(Tag tag, std::string value) { return {tag, Type::String, Value(std::move(value))}; }
Field B(Tag tag, Blob value) { return {tag, Type::Blob, Value(std::move(value))}; }
Field F(Tag tag, float value) { return {tag, Type::Float, Value(value)}; }
Field Struct(Tag tag, Fields fields) { return {tag, Type::Struct, Value(std::move(fields))}; }
Field IntList(Tag tag, std::vector<i64> values) { return {tag, Type::IntList, Value(std::move(values))}; }
Field ObjType(Tag tag, i64 component, i64 type) { return {tag, Type::ObjectType, Value(ObjectTypeValue{component, type})}; }
Field ObjId(Tag tag, i64 component, i64 type, i64 id) { return {tag, Type::ObjectId, Value(ObjectIdValue{component, type, id})}; }

Field List(Tag tag, Type element, std::vector<Value> items) {
  return {tag, Type::List, Value(ListValue{static_cast<u8>(element), std::move(items)})};
}
Field Ints(Tag tag, const std::vector<i64>& values) {
  std::vector<Value> items;
  items.reserve(values.size());
  for (i64 v : values) items.emplace_back(v);
  return List(tag, Type::Int, std::move(items));
}
Field Strings(Tag tag, const std::vector<std::string>& values) {
  std::vector<Value> items;
  items.reserve(values.size());
  for (const auto& v : values) items.emplace_back(v);
  return List(tag, Type::String, std::move(items));
}
Field Structs(Tag tag, std::vector<Fields> values) {
  std::vector<Value> items;
  items.reserve(values.size());
  for (auto& v : values) items.emplace_back(std::move(v));
  return List(tag, Type::Struct, std::move(items));
}
Field Map(Tag tag, Type key, Type value, std::vector<std::pair<Value, Value>> entries) {
  MapValue map{static_cast<u8>(key), static_cast<u8>(value), {}};
  map.items.reserve(entries.size() * 2);
  for (auto& [k, v] : entries) {
    map.items.push_back(std::move(k));
    map.items.push_back(std::move(v));
  }
  return {tag, Type::Map, Value(std::move(map))};
}
Field Union(Tag tag, u8 member, Field inner) {
  UnionValue u;
  u.member = member;
  u.inner.push_back(std::move(inner));
  return {tag, Type::Union, Value(std::move(u))};
}
Field UnionUnset(Tag tag) { return {tag, Type::Union, Value(UnionValue{})}; }

const Field* Find(const Fields& fields, Tag tag) {
  for (const Field& f : fields) {
    if (f.tag == tag) return &f;
  }
  return nullptr;
}

i64 Int(const Fields& fields, Tag tag, i64 fallback) {
  const Field* f = Find(fields, tag);
  const i64* v = f ? f->value.Get<i64>() : nullptr;
  return v ? *v : fallback;
}

std::string Str(const Fields& fields, Tag tag, std::string fallback) {
  const Field* f = Find(fields, tag);
  const std::string* v = f ? f->value.Get<std::string>() : nullptr;
  return v ? *v : std::move(fallback);
}

}  // namespace nhllegacy::hut::tdf
