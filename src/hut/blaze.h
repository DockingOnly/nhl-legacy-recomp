// nhllegacy - the local HUT server: Blaze framing.
//
// Every Blaze message is a 12-byte header and a TDF body (src/hut/tdf.h), as server/nhl_server.py
// frames it:
//
//   bytes  0-1   body length, low 16 bits
//   bytes  2-3   component
//   bytes  4-5   command
//   bytes  6-7   error code (a reply's) or the message number
//   bytes  8-9   the type: the message type in the top nibble (0 request, 1 reply, 2 notification,
//                3 error reply), the user index below it, then flag bits (0x10 and up) and the
//                top 4 bits of the message id
//   bytes 10-11  message id (low 16 bits)
//
// A body of 64 KB or more has the flag 0x10 in the type field and two more header bytes after the
// 12: the length's high 16 bits (bytes 12-13). The game's own decoder does the same (docs/hut/
// framing.md), up to at least 512 KiB. The other flag bits (0x20, 0x80: metadata the game's
// decoder skips) are refused here: the game never sends them.
//
// Plain C++23, no SDK headers.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "tdf.h"

namespace nhllegacy::hut::blaze {

using tdf::Bytes;
using tdf::u8;
using u16 = std::uint16_t;
using u32 = std::uint32_t;

inline constexpr std::size_t kHeaderSize = 12;
inline constexpr std::size_t kExtendedHeaderSize = 14;  // with the length's high 16 bits

// Message types, as the type field's top nibble written out (the values nhl_server.py uses).
inline constexpr u16 kRequest = 0x0000;
inline constexpr u16 kReply = 0x1000;
inline constexpr u16 kNotify = 0x2000;
inline constexpr u16 kErrorReply = 0x3000;
inline constexpr u16 kMessageTypeMask = 0xF000;

// The type field's flag: the header has two more bytes, the body length's high 16 bits.
inline constexpr u16 kExtendedLength = 0x0010;
inline constexpr u16 kFlagBits = 0x00F0;  // every flag bit of the type field

// The largest body a FrameReader takes unless told otherwise. The game takes at least 512 KiB.
inline constexpr std::size_t kDefaultMaxBody = 1u << 20;

// Components, numbered as nhl_server.py has them.
inline constexpr u16 kAuthentication = 0x1;
inline constexpr u16 kGameManager = 0x4;
inline constexpr u16 kRedirector = 0x5;
inline constexpr u16 kPlaygroups = 0x6;
inline constexpr u16 kStats = 0x7;
inline constexpr u16 kUtil = 0x9;
inline constexpr u16 kCensusData = 0xA;
inline constexpr u16 kClubs = 0xB;
inline constexpr u16 kGameReportingLegacy = 0xC;
inline constexpr u16 kMail = 0xE;
inline constexpr u16 kMessaging = 0xF;
inline constexpr u16 kLocker = 0x14;
inline constexpr u16 kRooms = 0x15;
inline constexpr u16 kCommerceInfo = 0x18;
inline constexpr u16 kAssociationLists = 0x19;
inline constexpr u16 kGpsContentController = 0x1B;
inline constexpr u16 kGameReporting = 0x1C;
inline constexpr u16 kUserSessions = 0x7802;
inline constexpr u16 kSportsCups = 0x815;
inline constexpr u16 kSportsSeasons = 0x816;
inline constexpr u16 kCardHouse = 0x864;  // Hockey Ultimate Team
inline constexpr u16 kNhlClubs = 0x88D;
inline constexpr u16 kOsdkSettings = 0x8C9;
inline constexpr u16 kDynamicMessaging = 0x8CA;
inline constexpr u16 kTicker = 0x8D6;  // answered, but not in preAuth's list (blaze.cpp)
inline constexpr u16 kOsdkWebOfferSurvey = 0x8CB;
inline constexpr u16 kOsdkArena = 0x8CC;
inline constexpr u16 kOsdkSeasonalPlay = 0x8D1;
inline constexpr u16 kOsdkOnlinePass = 0x8DC;
inline constexpr u16 kOsdkDigitalDownloadPreview = 0x8DE;
inline constexpr u16 kOsdkTournaments = 0x8DF;

// The component's name as the Python server logs it, or "component 0x..." for one it doesn't know.
std::string ComponentName(u16 component);
// True for the components the Python server lists in preAuth (the ones above).
bool IsKnownComponent(u16 component);
// "request", "reply", "notification", "error" or "type 0x...", from the type field.
std::string MessageTypeName(u16 type);

// A frame's header. `type` is the type field as the wire has it, except that kExtendedLength
// is not in it (`extended` says the header had the two extra bytes).
struct Header {
  u32 length = 0;  // the body's length
  u16 component = 0;
  u16 command = 0;
  u16 error = 0;
  u16 type = kRequest;
  u16 id = 0;
  bool extended = false;
};

struct Frame {
  Header header;
  Bytes body;
};

// Appends the frame: the header, with the length taken from the body (the header's own `length`
// is ignored), and the body. A body over 65535 bytes, or a header that asks for it
// (`extended`), gets the extended header. Throws std::length_error for a body of 4 GiB or more.
void EncodeFrame(const Header& header, std::span<const u8> body, Bytes& out);
Bytes EncodeFrame(const Header& header, std::span<const u8> body);

// Frames out of a byte stream that arrives in any pieces.
//
//   reader.Feed(chunk);
//   while (auto frame = reader.Next()) { ... }
//   if (reader.failed()) { close the connection }
//
// A header that claims a body over the cap (or uses flags that aren't understood) puts the reader
// in its error state at once, before the body arrives; it stays there and makes no more frames.
class FrameReader {
 public:
  explicit FrameReader(std::size_t max_body = kDefaultMaxBody) : max_body_(max_body) {}

  void Feed(std::span<const u8> data);
  std::optional<Frame> Next();

  bool failed() const { return !error_.empty(); }
  const std::string& error() const { return error_; }
  // Bytes held that don't make a whole frame yet.
  std::size_t buffered() const { return buffer_.size() - start_; }

 private:
  Bytes buffer_;
  std::size_t start_ = 0;  // the first byte not yet consumed
  std::size_t max_body_;
  std::string error_;
};

}  // namespace nhllegacy::hut::blaze
