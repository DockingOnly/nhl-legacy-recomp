// The TDF codec's tests: Python-made vectors, every wire type, the decoder's limits.

#include <cstdint>
#include <limits>
#include <string>

#include "check.h"
#include "tdf.h"
#include "vectors.inc"

using namespace nhllegacy::hut::tdf;
using hut_test::FromHex;
using hut_test::Hex;

namespace {

// n structs inside each other, as tests/hut/make_vectors.py builds them.
Bytes Depth(int n) {
  Bytes out;
  for (int k = 0; k < n; ++k) {
    for (u8 b : {u8{0x8c}, u8{0x78}, u8{0x90}, u8{3}}) out.push_back(b);  // "DEEP", struct
  }
  out.insert(out.end(), static_cast<std::size_t>(n), 0);
  return out;
}

Bytes Raw(std::string_view tag, u8 kind, const Bytes& payload) {
  Bytes out;
  const u32 packed = Tag::Make(tag).packed();
  out.push_back(static_cast<u8>(packed >> 16));
  out.push_back(static_cast<u8>(packed >> 8));
  out.push_back(static_cast<u8>(packed));
  out.push_back(kind);
  out.insert(out.end(), payload.begin(), payload.end());
  return out;
}

Bytes Varint(i64 v) {
  Bytes out;
  EncodeVarint(v, out);
  return out;
}

std::string DecodeError(const Bytes& data) {
  auto r = Decode(data);
  return r ? std::string() : r.error();
}

}  // namespace

TEST(tag_packs_like_python) {
  CHECK_EQ(Tag("UID").packed(), 0xD69900u);
  CHECK_EQ(Tag("HNET").packed(), 0xA2E974u);
  CHECK_EQ(Tag("BOT_").packed(), 0x8AFD3Fu);
  CHECK_EQ(Tag("A").packed(), 0x840000u);
  CHECK_EQ(Tag("UID").Str(), std::string("UID"));
  CHECK_EQ(Tag("BOT_").Str(), std::string("BOT_"));
  CHECK_EQ(Tag().Str(), std::string());
  CHECK(Tag::Make("uid") == Tag("UID"));         // upper-cased
  CHECK(Tag::Make("UIDXY") == Tag("UIDX"));      // cut to four characters
  CHECK(Tag("UID") < Tag("UIDA"));               // orders like the four-character text
  CHECK(Tag("AAAA") < Tag("UID"));
  CHECK(Tag("ZZZZ") > Tag("UID"));
  CHECK(Tag::FromPacked(Tag("HNET").packed()) == Tag("HNET"));
}

TEST(varint_bytes) {
  CHECK_EQ(Varint(0), FromHex("00"));
  CHECK_EQ(Varint(1), FromHex("01"));
  CHECK_EQ(Varint(-1), FromHex("41"));
  CHECK_EQ(Varint(63), FromHex("3f"));
  CHECK_EQ(Varint(64), FromHex("8001"));
  CHECK_EQ(Varint(-64), FromHex("c001"));
  CHECK_EQ(Varint(1000), FromHex("a80f"));
  CHECK_EQ(Varint(std::numeric_limits<i64>::max()), FromHex("bfffffffffffffffff01"));
  CHECK_EQ(Varint(std::numeric_limits<i64>::min()), FromHex("c08080808080808080 02"));
}

TEST(varint_round_trips_every_size) {
  std::vector<i64> values = {0, 1, -1, 63, 64, -63, -64, 8191, 8192, -8192, 1 << 20, -(1 << 20)};
  for (int shift = 6; shift < 63; ++shift) {
    const i64 base = i64{1} << shift;
    for (i64 d : {-1, 0, 1}) {
      values.push_back(base + d);
      values.push_back(-(base + d));
    }
  }
  values.push_back(std::numeric_limits<i64>::max());
  values.push_back(std::numeric_limits<i64>::min());
  for (i64 v : values) {
    Fields in{I("N", v)};
    auto out = Decode(Encode(in));
    CHECK(out.ok());
    if (!out) continue;
    CHECK_EQ(out->size(), std::size_t{1});
    CHECK_EQ(Int(*out, "N", 12345), v);
  }
}

TEST(vectors_decode_dump_and_encode_like_python) {
  for (const Vector& v : kVectors) {
    const Bytes body = FromHex(v.hex);
    auto fields = Decode(body);
    CHECK_MSG(fields.ok(), std::string(v.name) + ": " + fields.error());
    if (!fields) continue;
    CHECK_EQ(Dump(*fields), std::string(v.dump));  // the structure tdf.dump shows
    CHECK_EQ(Encode(*fields), body);               // byte for byte
  }
}

TEST(vectors_cover_every_wire_type) {
  // Which types turn up in the vectors' decoded fields (a field or a list element's type).
  bool seen[11] = {};
  for (const Vector& v : kVectors) {
    auto fields = Decode(FromHex(v.hex));
    CHECK(fields.ok());
    if (!fields) continue;
    for (const Field& f : *fields) seen[static_cast<int>(f.type)] = true;
  }
  for (int t = 0; t <= 10; ++t) CHECK_MSG(seen[t], "wire type " + std::to_string(t) + " is not in the vectors");
}

TEST(error_vectors_fail_with_pythons_messages) {
  for (const ErrorVector& v : kErrorVectors) {
    const std::string error = DecodeError(FromHex(v.hex));
    CHECK_EQ(error, std::string(v.message));
  }
}

TEST(depth_limit_is_32_structs) {
  CHECK(Decode(Depth(32)).ok());
  CHECK_EQ(DecodeError(Depth(33)), std::string("TDF nested too deep"));
  CHECK_EQ(DecodeError(Depth(100)), std::string("TDF nested too deep"));
  // A list adds a level, and so does each struct in it: 16 list/struct pairs deep is the limit.
  Bytes deep = Raw("L", static_cast<u8>(Type::List), {});
  for (int k = 0; k < 40; ++k) deep.insert(deep.end(), {static_cast<u8>(Type::List), 1});
  CHECK_EQ(DecodeError(deep), std::string("TDF nested too deep"));
}

TEST(decoder_stops_early_data_cleanly) {
  const Bytes good = FromHex(kVectors[0].hex);
  for (std::size_t n = 0; n + 1 < good.size(); ++n) {
    // Every prefix either decodes (it ended between fields) or says why not; none crash.
    auto r = Decode(std::span<const u8>(good.data(), n));
    if (!r) CHECK(!r.error().empty());
  }
  CHECK_EQ(DecodeError(FromHex("d69900")), std::string("TDF ends early"));
  CHECK_EQ(DecodeError(FromHex("d6")), std::string("TDF ends early"));
}

TEST(integers_are_signed_64_bit) {
  const auto field = [](const Bytes& payload) { return Raw("N", 0, payload); };
  // The extremes round trip.
  for (i64 v : {std::numeric_limits<i64>::max(), std::numeric_limits<i64>::min()}) {
    auto r = Decode(field(Varint(v)));
    CHECK(r.ok());
    if (r) CHECK_EQ(Int(*r, "N"), v);
  }
  // 2^63 positive, and anything wider, doesn't fit (tdf.py reads up to 69 bits; the game's
  // integers are 64-bit).
  Bytes two63 = FromHex("80808080808080808002");  // magnitude 2^63, positive
  CHECK_EQ(DecodeError(field(two63)), std::string("TDF integer too large"));
  Bytes wide = FromHex("bfffffffffffffffff7f");  // 69 bits set
  CHECK_EQ(DecodeError(field(wide)), std::string("TDF integer too large"));
  // Ten bytes is the most an integer may take.
  CHECK_EQ(DecodeError(field(FromHex("80808080808080808080 01"))), std::string("TDF integer too long"));
  // A leading zero byte pattern (non-minimal) still reads.
  auto padded = Decode(field(FromHex("8100")));
  CHECK(padded.ok());
  if (padded) CHECK_EQ(Int(*padded, "N"), 1);
}

TEST(counts_larger_than_the_data_are_refused) {
  CHECK_EQ(DecodeError(Raw("L", 4, {0, 0x80, 0x80, 0x01})), std::string("TDF count 8192 with 0 bytes left"));
  CHECK_EQ(DecodeError(Raw("S", 1, Varint(1000))), std::string("TDF count 1000 with 0 bytes left"));
  CHECK_EQ(DecodeError(Raw("S", 1, Varint(-5))), std::string("TDF count -5 with 0 bytes left"));
  // A huge claimed count in a tiny packet costs nothing: no allocation of that size is made.
  CHECK_EQ(DecodeError(Raw("M", 5, {0, 0, 0xff, 0xff, 0xff, 0xff, 0x0f})).substr(0, 9), std::string("TDF count"));
}

TEST(strings_keep_their_bytes_and_lose_trailing_nuls) {
  auto r = Decode(Raw("S", 1, FromHex("0461620000")));  // "ab" and two NULs
  CHECK(r.ok());
  if (r) CHECK_EQ(Str(*r, "S"), std::string("ab"));
  auto empty = Decode(Raw("S", 1, FromHex("00")));  // length 0, no NUL
  CHECK(empty.ok());
  if (empty) CHECK_EQ(Str(*empty, "S", "x"), std::string());
  const std::string utf8 = "h\xc3\xa9llo";
  Fields f{S("S", utf8)};
  auto back = Decode(Encode(f));
  CHECK(back.ok());
  if (back) CHECK_EQ(Str(*back, "S"), utf8);
}

TEST(encoder_writes_members_in_tag_order) {
  Fields sorted{I("AAA", 1), I("BBB", 2), Struct("CCC", {I("XX", 1), S("YY", "y")})};
  Fields shuffled{Struct("CCC", {S("YY", "y"), I("XX", 1)}), I("BBB", 2), I("AAA", 1)};
  CHECK_EQ(Encode(shuffled), Encode(sorted));
  // The order is by the tag's text, and the sort is stable for equal tags.
  Fields twice{I("B", 1), I("A", 2), I("B", 3)};
  auto back = Decode(Encode(twice));
  CHECK(back.ok());
  if (back) {
    CHECK_EQ(back->size(), std::size_t{3});
    CHECK_EQ((*back)[0].tag.Str(), std::string("A"));
    CHECK_EQ(*(*back)[1].value.Get<i64>(), i64{1});
    CHECK_EQ(*(*back)[2].value.Get<i64>(), i64{3});
  }
  // Inside lists of structs and union elements as well.
  Fields lists{Structs("LST", {{I("B", 1), I("A", 2)}, {}})};
  auto lb = Decode(Encode(lists));
  CHECK(lb.ok());
  if (lb) CHECK_EQ(Dump(*lb), std::string("LST list of 2 structs\n  [0]\n    A int 2\n    B int 1\n  [1]"));
}

TEST(builders_make_what_python_makes) {
  // tdf.py's encode of the same fields (hex from Python).
  CHECK_EQ(Encode({I("STIM", 1700000000)}), FromHex("cf4a6d0080c49fd50c"));
  Fields reply{S("ASRC", "303107"), Ints("CIDS", {1, 4, 5}),
               Struct("CONF", {Map("CONF", Type::String, Type::String, {{"a", "b"}})}),
               S("INST", "nhl-2016-xbl2"), ObjId("OB", 1, 2, 3)};
  CHECK_EQ(Encode(reply), FromHex("873ca30107333033313037008e99330400030104058efba6038efba60501010102610002620000"
                                  "a6ecf4010e6e686c2d323031362d78626c3200be200009010203"));
  Fields redirect{Union("ADDR", 0, Struct("VALU", {S("HOST", "127.0.0.1"), I("IP", 2130706433), I("PORT", 10041)})),
                  I("SECU", 0), I("XDNS", 0)};
  CHECK_EQ(Encode(redirect), FromHex("8649320600da1b3503a2fcf4010a3132372e302e302e3100a7000000818080f00fc2fcb400"
                                     "b99c0100ce58f50000e24bb30000"));
}

TEST(unions_and_union_lists) {
  Fields f{UnionUnset("U1"), Union("U2", 3, I("NUM", 7))};
  auto back = Decode(Encode(f));
  CHECK(back.ok());
  if (!back) return;
  CHECK_EQ(Dump(*back), std::string("U1 union (unset)\nU2 union member 3\n  NUM int 7"));
  // HNET is a list of unions: each element is the member byte, then that member's struct.
  Value e0{UnionElement{0, {Struct("VALU", {I("IP", 1), I("PORT", 2)})}}};
  Value e1{UnionElement{kUnionUnset, {}}};
  Fields list{List("HNET", Type::Struct, {e0, e1})};
  const Bytes wire = Encode(list);
  auto lb = Decode(wire);
  CHECK(lb.ok());
  if (lb) CHECK_EQ(Dump(*lb), std::string("HNET list of 2 structs\n  [0] union member 0\n    VALU struct\n      IP int 1\n"
                                          "      PORT int 2\n  [1] union member 127"));
  // The same elements under another tag are plain structs: the member byte would be read as a
  // field tag, and the list doesn't decode.
  Bytes other = wire;
  other[0] = 0x8c;  // some other tag
  other[1] = 0x78;
  other[2] = 0x90;
  CHECK(!Decode(other).ok());
}

TEST(find_and_read_members) {
  Fields f{I("NUM", 5), S("TXT", "hi"), Struct("IN", {I("DEEP", 9)})};
  CHECK(Find(f, "NUM") != nullptr);
  CHECK(Find(f, "NOPE") == nullptr);
  CHECK_EQ(Int(f, "NUM"), i64{5});
  CHECK_EQ(Int(f, "TXT", -1), i64{-1});  // another type: the default
  CHECK_EQ(Int(f, "NOPE", 7), i64{7});
  CHECK_EQ(Str(f, "TXT"), std::string("hi"));
  CHECK_EQ(Str(f, "NUM", "d"), std::string("d"));
  CHECK_EQ(Int(*Find(f, "IN")->value.Get<Fields>(), "DEEP"), i64{9});
}

TEST(encoder_refuses_a_value_that_is_not_its_type) {
  bool threw = false;
  try {
    Field bad{"X", Type::String, Value(i64{5})};
    Encode(Fields{bad});
  } catch (const std::logic_error&) {
    threw = true;
  }
  CHECK(threw);
  threw = false;
  try {
    Encode(Fields{Field{"X", static_cast<Type>(77), Value(i64{5})}});
  } catch (const std::logic_error&) {
    threw = true;
  }
  CHECK(threw);
}

TEST(floats_round_trip) {
  Fields f{F("FA", 1.5f), F("FB", -0.1f), F("FC", 0.0f)};
  auto back = Decode(Encode(f));
  CHECK(back.ok());
  if (!back) return;
  CHECK_EQ(Dump(*back), std::string("FA float 1.5\nFB float -0.10000000149011612\nFC float 0.0"));
}

TEST(a_big_reply_passes_64_kb) {
  // deckInfo with a few hundred cards of ~37 members: past the 16-bit frame length.
  std::vector<Fields> cards;
  for (int c = 0; c < 600; ++c) {
    Fields card;
    for (int m = 0; m < 37; ++m) {
      char name[5] = {'C', static_cast<char>('A' + m / 26), static_cast<char>('A' + m % 26), 'X', 0};
      card.push_back(I(Tag::Make(name), c * 1000 + m));
    }
    cards.push_back(std::move(card));
  }
  const Bytes wire = Encode({Structs("UCDL", std::move(cards))});
  CHECK(wire.size() > 0xFFFF);
  auto back = Decode(wire);
  CHECK(back.ok());
  if (back) CHECK_EQ(Encode(*back), wire);
}

TEST(random_bytes_never_crash_the_decoder) {
  // A fixed-seed shower of random and mutated packets: the decoder answers or refuses, in
  // bounded time, and what it accepts it can dump and encode (if it can be encoded at all).
  std::uint64_t state = 0x9E3779B97F4A7C15ull;
  const auto next = [&] {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
  };
  int accepted = 0;
  for (int round = 0; round < 20000; ++round) {
    Bytes data;
    if (round % 2 == 0) {
      data.resize(next() % 64);
      for (auto& b : data) b = static_cast<u8>(next());
    } else {
      data = FromHex(kVectors[next() % (sizeof kVectors / sizeof kVectors[0])].hex);
      for (int m = 0; m < 1 + static_cast<int>(next() % 4) && !data.empty(); ++m) data[next() % data.size()] = static_cast<u8>(next());
      if (next() % 4 == 0 && !data.empty()) data.resize(next() % data.size());
    }
    auto r = Decode(data);
    if (!r) {
      CHECK(!r.error().empty());
      continue;
    }
    ++accepted;
    (void)Dump(*r);
    try {
      (void)Encode(*r);
    } catch (const std::logic_error&) {
      CHECK_MSG(false, "an accepted packet can't be encoded: " + Hex(data));
    }
  }
  CHECK(accepted > 0);
}
