// Blaze framing tests: the header's bytes, frames split across reads, the 64 KB extension, the
// size cap and the error state.

#include <string>

#include "blaze.h"
#include "check.h"

using namespace nhllegacy::hut::blaze;
using hut_test::FromHex;
using hut_test::Hex;

namespace {

Bytes Body(std::size_t n) {
  Bytes b(n);
  for (std::size_t i = 0; i < n; ++i) b[i] = static_cast<u8>(i * 7 + 1);
  return b;
}

}  // namespace

TEST(header_bytes_match_the_python_server) {
  // tdf.encode_packet(9, 2, b"", type=0x1000, id=1)
  Header h;
  h.component = kUtil;
  h.command = 2;
  h.type = kReply;
  h.id = 1;
  CHECK_EQ(EncodeFrame(h, {}), FromHex("000000090002000010000001"));
  // A body, an error code and a notification.
  Header n;
  n.component = kUserSessions;
  n.command = 0x14;
  n.error = 0x0203;
  n.type = kNotify;
  n.id = 0xBEEF;
  const Bytes body = {1, 2, 3};
  CHECK_EQ(Hex(EncodeFrame(n, body)), std::string("0003780200140203" "2000beef" "010203"));
}

TEST(a_frame_reads_back) {
  Header h;
  h.component = kCardHouse;
  h.command = 0x191;
  h.type = kErrorReply;
  h.id = 77;
  h.error = 5;
  FrameReader r;
  const Bytes wire = EncodeFrame(h, Body(300));
  r.Feed(wire);
  auto f = r.Next();
  CHECK(f.has_value());
  if (!f) return;
  CHECK_EQ(f->header.length, 300u);
  CHECK_EQ(f->header.component, kCardHouse);
  CHECK_EQ(f->header.command, u16{0x191});
  CHECK_EQ(f->header.error, u16{5});
  CHECK_EQ(f->header.type, kErrorReply);
  CHECK_EQ(f->header.id, u16{77});
  CHECK(!f->header.extended);
  CHECK_EQ(f->body, Body(300));
  CHECK(!r.Next().has_value());
  CHECK_EQ(r.buffered(), std::size_t{0});
  CHECK(!r.failed());
}

TEST(frames_split_at_every_byte) {
  Bytes wire;
  Header a, b;
  a.component = kUtil;
  a.command = 1;
  a.type = kRequest;
  a.id = 1;
  b.component = kAuthentication;
  b.command = 0xAA;
  b.type = kRequest;
  b.id = 2;
  EncodeFrame(a, Body(40), wire);
  EncodeFrame(b, {}, wire);
  EncodeFrame(a, Body(1), wire);

  for (std::size_t first = 0; first <= wire.size(); ++first) {
    FrameReader r;
    std::vector<Frame> frames;
    const auto drain = [&] {
      while (auto f = r.Next()) frames.push_back(std::move(*f));
    };
    r.Feed(std::span<const u8>(wire.data(), first));
    drain();
    r.Feed(std::span<const u8>(wire.data() + first, wire.size() - first));
    drain();
    CHECK_EQ(frames.size(), std::size_t{3});
    if (frames.size() != 3) continue;
    CHECK_EQ(frames[0].body, Body(40));
    CHECK_EQ(frames[1].header.command, u16{0xAA});
    CHECK_EQ(frames[1].body.size(), std::size_t{0});
    CHECK_EQ(frames[2].body, Body(1));
    CHECK_EQ(r.buffered(), std::size_t{0});
  }
  // One byte at a time.
  FrameReader r;
  int count = 0;
  for (u8 byte : wire) {
    r.Feed(std::span<const u8>(&byte, 1));
    while (r.Next()) ++count;
  }
  CHECK_EQ(count, 3);
  CHECK(!r.failed());
}

TEST(several_frames_in_one_read) {
  Bytes wire;
  Header h;
  for (int k = 0; k < 500; ++k) {
    h.id = static_cast<u16>(k);
    EncodeFrame(h, Body(static_cast<std::size_t>(k % 50)), wire);
  }
  FrameReader r;
  r.Feed(wire);
  for (int k = 0; k < 500; ++k) {
    auto f = r.Next();
    CHECK(f.has_value());
    if (!f) return;
    CHECK_EQ(f->header.id, static_cast<u16>(k));
    CHECK_EQ(f->body.size(), static_cast<std::size_t>(k % 50));
  }
  CHECK(!r.Next().has_value());
  CHECK_EQ(r.buffered(), std::size_t{0});
}

TEST(bodies_over_64_kb_use_the_extended_header) {
  Header h;
  h.component = kCardHouse;
  h.command = 0x12D;
  h.type = kReply;
  h.id = 9;
  for (std::size_t size : {std::size_t{0xFFFF}, std::size_t{0x10000}, std::size_t{70000}, std::size_t{300000}}) {
    const Bytes body = Body(size);
    const Bytes wire = EncodeFrame(h, body);
    const bool big = size > 0xFFFF;
    CHECK_EQ(wire.size(), size + (big ? kExtendedHeaderSize : kHeaderSize));
    CHECK_EQ(wire[8] & 0x00, 0);
    CHECK_EQ(static_cast<bool>(wire[9] & 0x10), big);  // the flag, in the type field's low byte
    if (big) {
      CHECK_EQ(wire[0], static_cast<u8>(size & 0xFF00 ? (size >> 8) & 0xFF : 0));
      CHECK_EQ(wire[12], static_cast<u8>(size >> 24));  // the length's high 16 bits
      CHECK_EQ(wire[13], static_cast<u8>(size >> 16));
    }
    FrameReader r;
    // Split mid-header, mid-extension and mid-body.
    for (std::size_t cut : {std::size_t{5}, std::size_t{13}, std::size_t{20}}) {
      FrameReader s;
      s.Feed(std::span<const u8>(wire.data(), cut));
      CHECK(!s.Next().has_value());
      s.Feed(std::span<const u8>(wire.data() + cut, wire.size() - cut));
      auto f = s.Next();
      CHECK(f.has_value());
      if (!f) continue;
      CHECK_EQ(f->header.length, static_cast<u32>(size));
      CHECK_EQ(f->header.extended, big);
      CHECK_EQ(f->header.type, kReply);  // the flag is not part of the type
      CHECK_EQ(f->body, body);
      // And it frames again to the same bytes.
      CHECK_EQ(EncodeFrame(f->header, f->body), wire);
    }
  }
}

TEST(the_extended_flag_can_be_asked_for_on_a_small_body) {
  Header h;
  h.type = kReply;
  h.extended = true;
  const Bytes wire = EncodeFrame(h, Body(3));
  CHECK_EQ(wire.size(), kExtendedHeaderSize + 3);
  FrameReader r;
  r.Feed(wire);
  auto f = r.Next();
  CHECK(f.has_value());
  if (f) {
    CHECK(f->header.extended);
    CHECK_EQ(f->header.length, 3u);
  }
}

TEST(a_frame_over_the_cap_fails_before_its_body_arrives) {
  FrameReader r(1000);
  Header h;
  const Bytes wire = EncodeFrame(h, Body(5000));
  r.Feed(std::span<const u8>(wire.data(), kHeaderSize));
  CHECK(!r.Next().has_value());
  CHECK(r.failed());
  CHECK(!r.error().empty());
  // It stays failed and makes no more frames, even from good data.
  r.Feed(EncodeFrame(h, Body(3)));
  CHECK(!r.Next().has_value());
  CHECK(r.failed());
  // Exactly the cap is fine.
  FrameReader ok(1000);
  ok.Feed(EncodeFrame(h, Body(1000)));
  CHECK(ok.Next().has_value());
  CHECK(!ok.failed());
  // An extended length over the cap, claimed in the header alone.
  FrameReader big;
  big.Feed(FromHex("0000 0001 0002 0000 0010 0001 ffff"));  // 0xFFFF0000 bytes
  CHECK(!big.Next().has_value());
  CHECK(big.failed());
}

TEST(unsupported_flags_fail) {
  for (const char* hex : {"000000010002000000200001", "000000010002000000800001", "0000000100020000 0040 0001"}) {
    FrameReader r;
    r.Feed(FromHex(hex));
    CHECK(!r.Next().has_value());
    CHECK_MSG(r.failed(), hex);
  }
}

TEST(a_partial_header_waits) {
  FrameReader r;
  r.Feed(FromHex("000000010002"));
  CHECK(!r.Next().has_value());
  CHECK(!r.failed());
  CHECK_EQ(r.buffered(), std::size_t{6});
}

TEST(names) {
  CHECK_EQ(ComponentName(kUtil), std::string("util"));
  CHECK_EQ(ComponentName(kCardHouse), std::string("card house"));
  CHECK_EQ(ComponentName(0x1234), std::string("component 0x1234"));
  CHECK(IsKnownComponent(kUserSessions));
  CHECK(!IsKnownComponent(0x1234));
  CHECK_EQ(MessageTypeName(kRequest), std::string("request"));
  CHECK_EQ(MessageTypeName(kReply | 0x0001), std::string("reply"));
  CHECK_EQ(MessageTypeName(kNotify), std::string("notification"));
  CHECK_EQ(MessageTypeName(kErrorReply), std::string("error"));
  CHECK_EQ(MessageTypeName(0x5000), std::string("type 0x5000"));
}
