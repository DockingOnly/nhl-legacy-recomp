// nhllegacy - the local HUT server: from a request's frame to the frames that answer it.

#pragma once

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "blaze.h"
#include "common.h"
#include "session.h"

namespace nhllegacy::hut {

// Blaze errors, code << 16 | component; a reply's header holds the upper half. Many errors make
// the game drop the connection (sub_82F8F368): 0x40010000 (system), 0x40050000 (timeout),
// 0x80040000, 0x80060000, 0x800E0000, and CardHouse's database error 0x012C0864. Never send those.
inline constexpr u32 kErrComponentNotFound = 0x40020000;  // clean on HUT ONLINE SEASONS (run b1)
inline constexpr u32 kErrCommandNotFound = 0x40030000;

struct Reply {
  Fields fields;
  u32 error = 0;  // not 0: an error reply, `fields` as its body

  Reply() = default;
  Reply(Fields f) : fields(std::move(f)) {}
  static Reply Error(u32 error) {
    Reply r;
    r.error = error;
    return r;
  }
};

using Handler = std::function<Reply(Session&, const Fields& request)>;

class Dispatcher {
 public:
  explicit Dispatcher(LogFn log = {}) : log_(std::move(log)) {}

  // Adding a command again replaces it.
  void Add(u16 component, u16 command, std::string name, Handler handler);
  bool Has(u16 component, u16 command) const { return handlers_.contains({component, command}); }
  // What answers a request nothing was added for. Unless set: kErrComponentNotFound. An empty
  // reply crashes several screens (docs/hut/tour.md), so it is never the default.
  using Fallback = std::function<Reply(Session&, const blaze::Header&, const Fields& request)>;
  void SetFallback(Fallback fallback) { fallback_ = std::move(fallback); }

  // The frames to send: the reply, then the session's queued notifications. A body that doesn't
  // decode, or a handler that throws, gets an error reply and a log line.
  std::vector<blaze::Bytes> Handle(Session& session, const blaze::Frame& request);

  // "card house deckInfo" for the log; the number for a command without a name.
  std::string Describe(u16 component, u16 command) const;

 private:
  struct Entry {
    std::string name;
    Handler handler;
  };
  void Log(LogLevel level, const std::string& text) const {
    if (log_) log_(level, text);
  }

  std::map<std::pair<u16, u16>, Entry> handlers_;
  Fallback fallback_;
  LogFn log_;
};

}  // namespace nhllegacy::hut
