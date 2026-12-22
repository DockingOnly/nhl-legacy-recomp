// nhllegacy - the local HUT server: Blaze framing. See blaze.h.

#include "blaze.h"

#include <cstdio>
#include <limits>
#include <stdexcept>

namespace nhllegacy::hut::blaze {

namespace {

struct ComponentEntry {
  u16 id;
  const char* name;
};

// The names nhl_server.py logs.
constexpr ComponentEntry kComponents[] = {
    {kAuthentication, "authentication"},
    {kGameManager, "game manager"},
    {kRedirector, "redirector"},
    {kPlaygroups, "playgroups"},
    {kStats, "stats"},
    {kUtil, "util"},
    {kCensusData, "census data"},
    {kClubs, "clubs"},
    {kGameReportingLegacy, "game reporting (legacy)"},
    {kMessaging, "messaging"},
    {kRooms, "rooms"},
    {kAssociationLists, "association lists"},
    {kGameReporting, "game reporting"},
    {kUserSessions, "user sessions"},
    {kOsdkSettings, "OSDK settings"},
    {kMail, "mail"},
    {kLocker, "locker"},
    {kCommerceInfo, "commerce info"},
    {kGpsContentController, "GPS content controller"},
    {kSportsCups, "sports cups"},
    {kSportsSeasons, "sports seasons"},
    {kCardHouse, "card house"},
    {kNhlClubs, "NHL clubs"},
    {kDynamicMessaging, "OSDK dynamic messaging"},
    {kTicker, "OSDK ticker"},
    {kOsdkWebOfferSurvey, "OSDK web offer survey"},
    {kOsdkArena, "OSDK arena"},
    {kOsdkSeasonalPlay, "OSDK seasonal play"},
    {kOsdkOnlinePass, "OSDK online pass"},
    {kOsdkDigitalDownloadPreview, "OSDK digital download preview"},
    {kOsdkTournaments, "OSDK tournaments"},
};

u16 Be16(const u8* p) { return static_cast<u16>((p[0] << 8) | p[1]); }

void Put16(Bytes& out, u16 v) {
  out.push_back(static_cast<u8>(v >> 8));
  out.push_back(static_cast<u8>(v));
}

std::string Hex(unsigned v) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "0x%x", v);
  return buf;
}

}  // namespace

std::string ComponentName(u16 component) {
  for (const auto& e : kComponents) {
    if (e.id == component) return e.name;
  }
  return "component " + Hex(component);
}

bool IsKnownComponent(u16 component) {
  for (const auto& e : kComponents) {
    if (e.id == component) return true;
  }
  return false;
}

std::string MessageTypeName(u16 type) {
  switch (type & kMessageTypeMask) {
    case kRequest: return "request";
    case kReply: return "reply";
    case kNotify: return "notification";
    case kErrorReply: return "error";
  }
  return "type " + Hex(type & kMessageTypeMask);
}

void EncodeFrame(const Header& header, std::span<const u8> body, Bytes& out) {
  if (body.size() > std::numeric_limits<u32>::max()) throw std::length_error("a Blaze body of 4 GiB or more");
  const u32 length = static_cast<u32>(body.size());
  const bool extended = header.extended || (header.type & kExtendedLength) != 0 || length > 0xFFFF;
  const u16 type = static_cast<u16>(extended ? (header.type | kExtendedLength) : (header.type & ~kExtendedLength));
  out.reserve(out.size() + kExtendedHeaderSize + body.size());
  Put16(out, static_cast<u16>(length & 0xFFFF));
  Put16(out, header.component);
  Put16(out, header.command);
  Put16(out, header.error);
  Put16(out, type);
  Put16(out, header.id);
  if (extended) Put16(out, static_cast<u16>(length >> 16));
  out.insert(out.end(), body.begin(), body.end());
}

Bytes EncodeFrame(const Header& header, std::span<const u8> body) {
  Bytes out;
  EncodeFrame(header, body, out);
  return out;
}

void FrameReader::Feed(std::span<const u8> data) {
  if (failed()) return;
  buffer_.insert(buffer_.end(), data.begin(), data.end());
}

std::optional<Frame> FrameReader::Next() {
  if (failed()) return std::nullopt;
  const u8* p = buffer_.data() + start_;
  const std::size_t have = buffered();
  if (have < kHeaderSize) return std::nullopt;

  const u16 raw_type = Be16(p + 8);
  if (raw_type & kFlagBits & ~kExtendedLength) {
    error_ = "unsupported frame flags " + Hex(raw_type & kFlagBits);
    return std::nullopt;
  }
  const bool extended = (raw_type & kExtendedLength) != 0;
  const std::size_t header_size = extended ? kExtendedHeaderSize : kHeaderSize;
  if (have < header_size) return std::nullopt;

  const u32 length = Be16(p) | (extended ? (u32{Be16(p + 12)} << 16) : 0);
  if (length > max_body_) {
    error_ = "frame body of " + std::to_string(length) + " bytes is over the limit of " + std::to_string(max_body_);
    return std::nullopt;
  }
  if (have - header_size < length) return std::nullopt;

  Frame frame;
  frame.header.length = length;
  frame.header.component = Be16(p + 2);
  frame.header.command = Be16(p + 4);
  frame.header.error = Be16(p + 6);
  frame.header.type = static_cast<u16>(raw_type & ~kExtendedLength);
  frame.header.id = Be16(p + 10);
  frame.header.extended = extended;
  frame.body.assign(p + header_size, p + header_size + length);

  start_ += header_size + length;
  if (start_ == buffer_.size()) {
    buffer_.clear();
    start_ = 0;
  } else if (start_ >= 4096 && start_ * 2 >= buffer_.size()) {
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(start_));
    start_ = 0;
  }
  return frame;
}

}  // namespace nhllegacy::hut::blaze
