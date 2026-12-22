#include "dispatch.h"

#include <exception>
#include <format>

namespace nhllegacy::hut {

void Dispatcher::Add(u16 component, u16 command, std::string name, Handler handler) {
  handlers_[{component, command}] = {std::move(name), std::move(handler)};
}

std::string Dispatcher::Describe(u16 component, u16 command) const {
  const auto it = handlers_.find({component, command});
  return std::format("{} {}", blaze::ComponentName(component),
                     it != handlers_.end() ? it->second.name : std::format("command {:#x}", command));
}

std::vector<blaze::Bytes> Dispatcher::Handle(Session& session, const blaze::Frame& request) {
  const blaze::Header& in = request.header;
  session.notifications.clear();
  const auto encode = [&](const Reply& reply) {
    std::vector<blaze::Bytes> out;
    blaze::Header header;
    header.component = in.component;
    header.command = in.command;
    header.id = in.id;
    header.type = reply.error ? blaze::kErrorReply : blaze::kReply;
    header.error = static_cast<u16>(reply.error >> 16);
    out.push_back(blaze::EncodeFrame(header, tdf::Encode(reply.fields)));
    for (const Notification& n : session.notifications) {
      blaze::Header notice;
      notice.component = n.component;
      notice.command = n.command;
      notice.type = blaze::kNotify;
      out.push_back(blaze::EncodeFrame(notice, tdf::Encode(n.fields)));
    }
    session.notifications.clear();
    return out;
  };

  try {
    const auto fields = tdf::Decode(request.body);
    if (!fields) {
      Log(LogLevel::kWarning, std::format("hut: {}: {}", Describe(in.component, in.command), fields.error()));
      return encode(Reply::Error(kErrComponentNotFound));
    }
    if (const auto it = handlers_.find({in.component, in.command}); it != handlers_.end()) {
      return encode(it->second.handler(session, *fields));
    }
    return encode(fallback_ ? fallback_(session, in, *fields) : Reply::Error(kErrComponentNotFound));
  } catch (const std::exception& e) {
    // The handler's, or the encoder's for a reply whose value doesn't fit its field.
    Log(LogLevel::kError, std::format("hut: {} failed: {}", Describe(in.component, in.command), e.what()));
  }
  session.notifications.clear();
  return encode(Reply::Error(kErrComponentNotFound));
}

}  // namespace nhllegacy::hut
