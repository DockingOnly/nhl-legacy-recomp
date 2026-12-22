// nhllegacy - the local HUT server: every request no other file answers.
//
// The commands below get an empty reply: the game asked each of them in the recorded sessions
// (tests/hut/golden) and went on with an empty one. Everything else gets ERR_COMPONENT_NOT_FOUND.
// An empty reply to a command nobody has looked at crashes the game (Sports Seasons and Sports Cups
// on HUT ONLINE SEASONS, docs/hut/tour.md), so a new line here needs a run that shows it is safe.

#include <format>
#include <memory>
#include <set>
#include <string>
#include <utility>

#include "register.h"

namespace nhllegacy::hut {

namespace {

struct EmptyReply {
  u16 component, command;
  const char* name;
};
// The names are ours where the executable's haven't been read ("command 0x..." says so).
constexpr EmptyReply kEmptyReplies[] = {
    {blaze::kAuthentication, 0x1E, "command 0x1e"},
    {blaze::kStats, 0x3, "command 0x3"},
    {blaze::kStats, 0xF, "command 0xf"},
    {blaze::kUtil, 0x5, "getTelemetryServer"},
    {blaze::kCensusData, 0x1, "command 0x1"},
    {blaze::kMessaging, 0x2, "command 0x2"},
    {blaze::kRooms, 0xA, "command 0xa"},
    {blaze::kAssociationLists, 0x6, "command 0x6"},
    {blaze::kUserSessions, 0x8, "command 0x8"},
    {blaze::kUserSessions, 0x14, "command 0x14"},
    {blaze::kOsdkWebOfferSurvey, 0x70, "command 0x70"},
    {blaze::kOsdkOnlinePass, 0x3, "command 0x3"},
};

}  // namespace

void RegisterUnserved(Dispatcher& d, HutContext& ctx) {
  for (const EmptyReply& e : kEmptyReplies) {
    if (!d.Has(e.component, e.command)) {
      d.Add(e.component, e.command, e.name, [](Session&, const Fields&) -> Reply { return Fields{}; });
    }
  }
  // One log line per command, however often the game asks.
  auto seen = std::make_shared<std::set<std::pair<u16, u16>>>();
  d.SetFallback([&d, &ctx, seen](Session&, const blaze::Header& header, const Fields&) {
    if (seen->emplace(header.component, header.command).second) {
      ctx.Log(LogLevel::kWarning, std::format("hut: {} isn't served; the game gets error {:#x}",
                                              d.Describe(header.component, header.command), kErrComponentNotFound));
    }
    return Reply::Error(kErrComponentNotFound);
  });
}

}  // namespace nhllegacy::hut
